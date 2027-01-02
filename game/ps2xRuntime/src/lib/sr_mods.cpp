#include "sr_mods.h"
#include "sr_config.h"
#include "sr_disc.h"
#include "gs/sr_gpu.h"
#include <algorithm>
#include <array>
#include <atomic>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <map>
#include <mutex>

extern "C" unsigned char *DecompressData(const unsigned char *data, int bytes, int *made); // raylib
extern "C" void MemFree(void *data);

namespace
{
    using Bytes = std::vector<uint8_t>;
    uint32_t r32(const uint8_t *p) { uint32_t v; std::memcpy(&v, p, 4); return v; }
    uint16_t r16(const uint8_t *p) { uint16_t v; std::memcpy(&v, p, 2); return v; }
    void w32(Bytes &o, uint32_t v) { for (int i = 0; i < 4; ++i) o.push_back(uint8_t(v >> (8 * i))); }
    void w16(Bytes &o, uint32_t v) { o.push_back(uint8_t(v)); o.push_back(uint8_t(v >> 8)); }

    uint32_t crc(const Bytes &d)
    {
        static const std::vector<uint32_t> table = [] {
            std::vector<uint32_t> t(256);
            for (uint32_t i = 0; i < 256; ++i)
            {
                uint32_t c = i;
                for (int k = 0; k < 8; ++k)
                    c = c & 1 ? 0xEDB88320u ^ (c >> 1) : c >> 1;
                t[i] = c;
            }
            return t;
        }();
        uint32_t c = ~0u;
        for (const uint8_t b : d)
            c = table[(c ^ b) & 255] ^ (c >> 8);
        return ~c;
    }

    // The game only knows packed files: the plainest kind of packing, blocks kept as they are.
    Bytes wrap(const Bytes &d)
    {
        Bytes o;
        size_t at = 0;
        do
        {
            const size_t n = std::min<size_t>(65535, d.size() - at);
            o.push_back(at + n == d.size() ? 1 : 0);
            w16(o, uint32_t(n));
            w16(o, ~uint32_t(n));
            o.insert(o.end(), d.begin() + at, d.begin() + at + n);
            at += n;
        } while (at < d.size());
        return o;
    }

    size_t wrapped(size_t n) { return n + 5u * std::max<size_t>(1u, (n + 65534u) / 65535u); } // how long that gets

    std::string lower(std::string s)
    {
        for (char &c : s)
            c = char(c >= 'A' && c <= 'Z' ? c + 32 : c);
        return s;
    }

    struct Zip
    {
        srdisc::Part part;
        uint64_t index = 0;  // where the list of files begins
        Bytes list;
        std::vector<size_t> at; // each entry of the list
        bool read(const std::string &name)
        {
            if (!srdisc::part(name, part))
                return false;
            std::FILE *f = srdisc::openStream(part.image);
            if (!f)
                return false;
            uint8_t end[22];
            bool ok = _fseeki64(f, int64_t(part.offset + part.size - 22), SEEK_SET) == 0 && std::fread(end, 1, 22, f) == 22 && r32(end) == 0x06054B50u;
            if (ok)
            {
                index = r32(end + 16);
                list.resize(r32(end + 12));
                ok = index + list.size() + 22 == part.size && _fseeki64(f, int64_t(part.offset + index), SEEK_SET) == 0 && std::fread(list.data(), 1, list.size(), f) == list.size();
            }
            std::fclose(f);
            for (size_t p = 0; ok && p + 46 <= list.size() && r32(list.data() + p) == 0x02014B50u; p += 46 + r16(list.data() + p + 28) + r16(list.data() + p + 30) + r16(list.data() + p + 32))
                at.push_back(p);
            return ok && !at.empty();
        }
        std::string name(size_t p) const { return std::string(reinterpret_cast<const char *>(list.data()) + p + 46, r16(list.data() + p + 28)); }
    };

    // The person's own files, unpacked.
    struct Originals
    {
        const Zip &zip;
        std::map<std::string, size_t> places;
        std::FILE *disc;
        explicit Originals(const Zip &z) : zip(z), disc(srdisc::openStream(z.part.image))
        {
            for (const size_t p : zip.at)
                places[lower(zip.name(p))] = p;
        }
        ~Originals() { if (disc) std::fclose(disc); }
        Originals(const Originals &) = delete;
        Originals &operator=(const Originals &) = delete;
        Bytes operator()(const std::string &name) const
        {
            const auto it = places.find(name);
            if (it == places.end() || !disc)
                return {};
            const uint8_t *e = zip.list.data() + it->second;
            const uint32_t packed = r32(e + 20), kind = r16(e + 10);
            uint8_t head[30];
            const uint64_t place = zip.part.offset + r32(e + 42);
            if (_fseeki64(disc, int64_t(place), SEEK_SET) != 0 || std::fread(head, 1, 30, disc) != 30 || r32(head) != 0x04034B50u || packed > (64u << 20))
                return {};
            Bytes data(packed);
            if (_fseeki64(disc, int64_t(place + 30 + r16(head + 26) + r16(head + 28)), SEEK_SET) != 0 || std::fread(data.data(), 1, packed, disc) != packed || kind == 0)
                return data;
            int made = 0;
            unsigned char *plain = DecompressData(data.data(), int(packed), &made);
            Bytes o(plain, plain + (plain ? made : 0));
            MemFree(plain);
            return o;
        }
    };

    // telas.dat: the changed screens as steps over the person's own files, so that it holds nothing of the game.
    // Every file is checked before and after; one that does not fit leaves everything as the game made it.
    bool patch(const Zip &zip, const std::filesystem::path &path, std::map<std::string, Bytes> &all_files)
    {
        std::map<std::string, Bytes> files;
        std::FILE *f = srdisc::openStream(path);
        if (!f)
            return false;
        std::error_code error;
        Bytes d(size_t(std::filesystem::file_size(path, error)));
        const bool all = !error && std::fread(d.data(), 1, d.size(), f) == d.size();
        std::fclose(f);
        size_t at = 0;
        bool good = all && d.size() > 12 && std::memcmp(d.data(), "SRTELAS1", 8) == 0;
        const auto number = [&]() -> uint32_t { if (!good || at + 4 > d.size()) { good = false; return 0; } at += 4; return r32(d.data() + at - 4); };
        const auto words = [&]() -> std::string {
            if (!good || at + 2 > d.size()) { good = false; return {}; }
            const size_t n = r16(d.data() + at);
            at += 2;
            if (at + n > d.size()) { good = false; return {}; }
            at += n;
            return std::string(reinterpret_cast<const char *>(d.data()) + at - n, n);
        };
        const Originals original(zip);
        at = 8;
        for (uint32_t left = number(); good && left > 0; --left)
        {
            const std::string name = words(), from = words();
            const uint32_t sumBefore = number(), before = number(), sumAfter = number(), after = number(), steps = number();
            Bytes old; // "one|two": the two of them, one after the other
            for (size_t a = 0; !from.empty() && a <= from.size();) { const size_t b = std::min(from.find('|', a), from.size()); const Bytes part = original(from.substr(a, b - a)); old.insert(old.end(), part.begin(), part.end()); a = b + 1; }
            Bytes now;
            good = good && old.size() == before && crc(old) == sumBefore && after < (16u << 20);
            for (uint32_t i = 0; good && i < steps; ++i)
            {
                const uint32_t place = number(), n = number();
                const bool fresh = place == ~0u;
                good = good && now.size() + n <= after && (fresh ? at + n <= d.size() : uint64_t(place) + n <= old.size());
                if (!good)
                    break;
                const uint8_t *source = fresh ? d.data() + at : old.data() + place;
                now.insert(now.end(), source, source + n);
                at += fresh ? n : 0;
            }
            good = good && now.size() == after && crc(now) == sumAfter;
            if (good)
                files[name] = std::move(now);
            else
                std::fprintf(stderr, "[mods] %s does not fit this disc\n", name.c_str());
        }
        if (good)
            for (auto &[name, data] : files)
                all_files[name] = std::move(data);
        return good;
    }

    // The race panel is described by windows with a place each. Those of the left and of the right side are put far out of
    // the screen, a mark for the drawing (GSInterface::place_panel), which brings them back to the real edge of the screen.
    bool toEdges(Bytes &d)
    {
        static const char *const kLeft[] = {"/Pos3", "/CarFuPoints", "/TimeTrial", "/SplitTimes", "/PortraitLeft"}, *const kRight[] = {"/LapCounter", "/Speedo3", "/PortraitRight"};
        const auto fits = [&](size_t at, size_t n) { return at + n <= d.size(); };
        const auto text = [&](size_t at, size_t most) { size_t n = 0; while (n < most && d[at + n]) ++n; return std::string(reinterpret_cast<const char *>(d.data()) + at, n); };
        if (!fits(0, 0x28) || r32(d.data() + 0x20) != d.size() - 0x26)
            return false;
        const size_t count = r16(d.data() + 0x26);
        size_t at = 0x28;
        if (!fits(at, count * 208))
            return false;
        std::vector<int> side(count, 0);
        for (size_t i = 0; i < count; ++i)
        {
            const std::string name = text(at + i * 208, 128);
            const auto ends = [&](const char *with) { const size_t n = std::strlen(with); return name.size() > n && name.compare(name.size() - n, n, with) == 0; };
            for (const char *with : kLeft)
                side[i] = ends(with) ? -1 : side[i];
            for (const char *with : kRight)
                side[i] = ends(with) ? 1 : side[i];
        }
        Bytes o(d.begin(), d.begin() + at + count * 208);
        at += count * 208;
        const auto copy = [&](size_t n) { if (!fits(at, n)) return false; o.insert(o.end(), d.begin() + at, d.begin() + at + n); at += n; return true; };
        const auto props = [&](int where) {
            if (!fits(at, 6))
                return false;
            const size_t n = r16(d.data() + at + 4);
            if (!copy(6))
                return false;
            for (size_t i = 0; i < n; ++i)
            {
                if (!fits(at, 76))
                    return false;
                const std::string name = text(at, 64);
                const size_t length = r16(d.data() + at + 74);
                if (!fits(at + 76, length + 2))
                    return false;
                std::string value(reinterpret_cast<const char *>(d.data()) + at + 76, length);
                if (where && name == "relative_position")
                {
                    char *rest = nullptr;
                    const double x = std::strtod(value.c_str(), &rest);
                    char moved[32];
                    std::snprintf(moved, sizeof(moved), "%g", x + where * 1500.0);
                    value = moved + std::string(rest);
                }
                o.insert(o.end(), d.begin() + at, d.begin() + at + 74);
                w16(o, uint32_t(value.size()));
                o.insert(o.end(), value.begin(), value.end());
                at += 76 + length;
                if (!copy(2))
                    return false;
            }
            return true;
        };
        for (size_t i = 0; i < count; ++i)
        {
            if (!copy(2) || !props(side[i]) || !fits(at, 6))
                return false;
            const size_t widgets = r16(d.data() + at + 4);
            if (!copy(6))
                return false;
            for (size_t k = 0; k < widgets; ++k)
                if (!copy(106) || !props(0) || !copy(2))
                    return false;
            if (!copy(2))
                return false;
        }
        if (!copy(d.size() - at))
            return false;
        const uint32_t size = uint32_t(o.size() - 0x26);
        std::memcpy(o.data() + 0x20, &size, 4);
        d = std::move(o);
        return true;
    }

    // espaco.dat: the tracks in space. They are some 200 MB, and only the one that is driven is needed: taken into memory with the rest they made the game
    // open later and took that memory from everybody. Here only the list is read; the files are put together from the disk as the game asks for them, out of
    // what is ours and the few pieces that come from the person's own disc.
    struct Space
    {
        struct Step { uint32_t to, n; uint64_t from; bool own; }; // "own": out of "taken", the pieces of the person's disc
        struct One { std::vector<std::string> names; uint32_t sum = 0u, plain = 0u; uint64_t at = 0u; Bytes head; std::vector<Step> steps; uint64_t size() const { return head.size() + wrapped(plain); } };
        std::vector<One> all;
        Bytes taken;
        uint64_t size = 0u;
        std::FILE *file = nullptr;
        std::mutex lock;

        bool open(const Zip &zip, const std::filesystem::path &path, bool screens)
        {
            std::FILE *f = srdisc::openStream(path);
            if (!f) return false;
            std::error_code error; const uint64_t whole = std::filesystem::file_size(path, error);
            uint8_t start[20];
            bool good = !error && std::fread(start, 1, 20, f) == 20 && std::memcmp(start, "SRESPAC1", 8) == 0 && r32(start + 8) < (16u << 20);
            Bytes d(good ? r32(start + 8) : 0u);
            uint64_t length = 0u; std::memcpy(&length, start + 12, 8);
            good = good && length == whole && std::fread(d.data(), 1, d.size(), f) == d.size(); // (a file that came only in part is not used)
            size_t at = 0;
            const auto number = [&]() -> uint32_t { if (!good || at + 4 > d.size()) { good = false; return 0u; } at += 4; return r32(d.data() + at - 4); };
            const auto words = [&]() -> std::string { const uint32_t n = number(); if (!good || at + n > d.size()) { good = false; return {}; } at += n; return std::string(reinterpret_cast<const char *>(d.data()) + at - n, n); };
            const Originals original(zip);
            std::map<std::string, std::pair<Bytes, uint32_t>> olds;
            for (uint32_t left = number(); good && left > 0u; --left)
            {
                One o;
                for (uint32_t n = number(); good && n > 0u; --n) o.names.push_back(words());
                const std::string from = words();
                if (!from.empty() && !olds.count(from)) { Bytes b = original(from); const uint32_t s = crc(b); olds[from] = {std::move(b), s}; }
                static const std::pair<Bytes, uint32_t> none; const auto &[old, sumOld] = from.empty() ? none : olds[from];
                const uint32_t before = number(), was = number(); o.sum = number(); o.plain = number();
                good = good && (from.empty() || (old.size() == was && sumOld == before));
                uint32_t to = 0u;
                for (uint32_t n = number(); good && n > 0u; --n)
                {
                    const uint32_t place = number(), many = number(), lo = place == ~0u ? number() : 0u, hi = place == ~0u ? number() : 0u;
                    Step s{to, many, uint64_t(lo) | uint64_t(hi) << 32, place != ~0u};
                    good = good && many <= o.plain - to && (s.own ? uint64_t(place) + many <= old.size() : s.from + many <= whole);
                    if (!good) break;
                    if (s.own) { s.from = taken.size(); taken.insert(taken.end(), old.begin() + place, old.begin() + place + many); }
                    o.steps.push_back(s); to += many;
                }
                good = good && to == o.plain && !o.names.empty();
                if (good && (screens || o.names[0].find("/menudefs/") == std::string::npos)) all.push_back(std::move(o)); // the menus as the game made them know nothing of these tracks
            }
            if (!good) { std::fprintf(stderr, "[mods] the tracks in space do not fit: %s\n", length != whole ? "the file is not whole" : "this disc is another one"); std::fclose(f); all.clear(); taken.clear(); return false; }
            file = f;
            for (One &o : all)
            {
                const std::string &name = o.names[0]; Bytes &h = o.head;
                w32(h, 0x04034B50u); w16(h, 20); w16(h, 0); w16(h, 8); w16(h, 33772); w16(h, 14616); w32(h, o.sum); w32(h, uint32_t(wrapped(o.plain))); w32(h, o.plain); w16(h, uint32_t(name.size())); w16(h, 0);
                h.insert(h.end(), name.begin(), name.end());
                o.at = size; size += o.size();
            }
            return true;
        }
        void plain(const One &o, uint32_t at, uint8_t *out, size_t n) // with the lock
        {
            auto s = std::upper_bound(o.steps.begin(), o.steps.end(), at, [](uint32_t a, const Step &b) { return a < b.to; }); --s;
            for (; n != 0u && s != o.steps.end(); ++s)
            {
                const uint32_t in = at - s->to; const size_t k = std::min<size_t>(n, s->n - in);
                if (s->own) std::memcpy(out, taken.data() + s->from + in, k);
                else if (_fseeki64(file, int64_t(s->from + in), SEEK_SET) != 0 || std::fread(out, 1, k, file) != k) { static bool told = false; if (!told) std::fprintf(stderr, "[mods] the tracks in space could not be read\n"); told = true; std::memset(out, 0, k); }
                out += k; at += uint32_t(k); n -= k;
            }
        }
        void read(uint64_t at, uint8_t *out, size_t n)
        {
            std::lock_guard<std::mutex> hold(lock);
            auto o = std::upper_bound(all.begin(), all.end(), at, [](uint64_t a, const One &b) { return a < b.at; }); --o;
            for (; n != 0u && o != all.end(); ++o)
            {
                uint64_t in = at - o->at;
                while (n != 0u && in < o->size())
                {
                    size_t k;
                    if (in < o->head.size()) { k = std::min<size_t>(n, o->head.size() - size_t(in)); std::memcpy(out, o->head.data() + in, k); }
                    else
                    {
                        const uint64_t w = in - o->head.size(); const uint32_t block = uint32_t(w / 65540u), inside = uint32_t(w % 65540u), first = block * 65535u, many = std::min<uint32_t>(65535u, o->plain - first);
                        if (inside < 5u) { const uint8_t h[5] = {uint8_t(first + many == o->plain), uint8_t(many), uint8_t(many >> 8), uint8_t(~many), uint8_t(~many >> 8)}; k = std::min<size_t>(n, 5u - inside); std::memcpy(out, h + inside, k); }
                        else { k = std::min<size_t>(n, many - (inside - 5u)); plain(*o, first + inside - 5u, out, k); }
                    }
                    out += k; in += k; at += k; n -= k;
                }
            }
        }
    };

    void build(const Zip &zip, std::map<std::string, Bytes> &files, srmods::Tail &tail, const Space &space)
    {
        struct Entry { std::string key; Bytes bytes; };
        std::vector<Entry> all;
        for (const size_t p : zip.at)
        {
            const size_t n = 46 + r16(zip.list.data() + p + 28) + r16(zip.list.data() + p + 30) + r16(zip.list.data() + p + 32);
            const std::string key = lower(zip.name(p));
            if (!files.count(key) && std::none_of(space.all.begin(), space.all.end(), [&](const Space::One &o) { return std::find(o.names.begin(), o.names.end(), key) != o.names.end(); }))
                all.push_back({key, Bytes(zip.list.begin() + p, zip.list.begin() + p + n)});
        }
        tail.from = zip.index; tail.mid = space.size;
        for (const Space::One &s : space.all)
            for (const std::string &name : s.names)
            {
                Bytes o;
                w32(o, 0x02014B50u); w16(o, 20); w16(o, 20); w16(o, 0); w16(o, 8); w16(o, 33772); w16(o, 14616);
                w32(o, s.sum); w32(o, uint32_t(wrapped(s.plain))); w32(o, s.plain); w16(o, uint32_t(name.size())); w16(o, 0);
                w16(o, 0); w16(o, 0); w16(o, 0); w32(o, 0x81B60000u); w32(o, uint32_t(tail.from + s.at));
                o.insert(o.end(), name.begin(), name.end());
                all.insert(std::lower_bound(all.begin(), all.end(), name, [](const Entry &e, const std::string &k) { return e.key < k; }), {name, std::move(o)});
            }
        const uint64_t base = tail.from + tail.mid;
        std::vector<std::pair<const Bytes *, uint32_t>> ways; // a track in space has one way for all its lengths: the same file under several names, kept once
        for (const auto &[name, data] : files)
        {
            const bool way = name.find("/geo/") != std::string::npos; uint32_t same = 0;
            if (way) for (const auto &[other, at] : ways) if (*other == data) { same = at; break; }
            const Bytes packed = same ? Bytes() : wrap(data);
            const uint32_t sum = crc(data), where = same ? same : uint32_t(base + tail.bytes.size()), size = same ? uint32_t(wrapped(data.size())) : uint32_t(packed.size());
            if (way && !same) ways.push_back({&data, where});
            const auto common = [&](Bytes &o) {
                w16(o, 20); w16(o, 0); w16(o, 8); w16(o, 33772); w16(o, 14616);
                w32(o, sum); w32(o, size); w32(o, uint32_t(data.size())); w16(o, uint32_t(name.size())); w16(o, 0);
            };
            if (!same)
            {
                w32(tail.bytes, 0x04034B50u);
                common(tail.bytes);
                tail.bytes.insert(tail.bytes.end(), name.begin(), name.end());
                tail.bytes.insert(tail.bytes.end(), packed.begin(), packed.end());
            }
            Bytes o;
            w32(o, 0x02014B50u);
            w16(o, 20);
            common(o);
            w16(o, 0); w16(o, 0); w16(o, 0); w32(o, 0x81B60000u); w32(o, where);
            o.insert(o.end(), name.begin(), name.end());
            const auto place = std::lower_bound(all.begin(), all.end(), name, [](const Entry &e, const std::string &k) { return e.key < k; });
            all.insert(place, {name, std::move(o)});
        }
        const uint32_t start = uint32_t(base + tail.bytes.size());
        for (const Entry &e : all)
            tail.bytes.insert(tail.bytes.end(), e.bytes.begin(), e.bytes.end());
        const uint32_t length = uint32_t(base + tail.bytes.size()) - start;
        w32(tail.bytes, 0x06054B50u);
        w16(tail.bytes, 0); w16(tail.bytes, 0); w16(tail.bytes, uint32_t(all.size())); w16(tail.bytes, uint32_t(all.size()));
        w32(tail.bytes, length); w32(tail.bytes, start); w16(tail.bytes, 0);
        tail.size = base + tail.bytes.size();
    }
}

namespace
{
    struct Mods
    {
        srdisc::Part part;
        std::string zipName, mapName;
        srmods::Tail zip, map;
        Space space;
        struct Kind { std::string name; Bytes data[3]; size_t at = 0; int car = 0; }; // the third: the new one as the other drivers have it, with fewer points
        std::vector<Kind> kinds;
        std::vector<Kind> cars; // the cars that have another version: the two of each file, as long as the longer one
        bool on = false; std::array<uint8_t, 25> newer{}; // which of the three
        // Which car a file is of: its folder has the number the makers gave it.
        static int carOf(const std::string &name)
        {
            static constexpr int folder[25] = {1, 2, 3, 4, 5, 12, 6, 7, 8, 13, 10, 14, 11, 17, 19, 15, 20, 21, 22, 23, 18, 16, 24, 9, 25};
            const size_t at = name.find("/models/v"); if (at == std::string::npos) return -1; const int n = std::atoi(name.c_str() + at + 9);
            for (int i = 0; i < 25; ++i) if (folder[i] == n) return i;
            return -1;
        }

        Mods()
        {
            zipName = srdisc::find("DATA/PS2.ZIP");
            mapName = srdisc::find("DISK.MAP");
            Zip original;
            if (zipName.empty() || !original.read(zipName))
                return;
            std::map<std::string, Bytes> files;
            const auto whole = [&](const wchar_t *folder)
            {
                std::error_code error;
                for (const auto &item : std::filesystem::recursive_directory_iterator(folder, error))
                    if (item.is_regular_file() && item.path().extension() != L".dds") // (its pictures are read from there by themselves)
                    {
                        std::FILE *f = srdisc::openStream(item.path());
                        Bytes data(size_t(item.file_size()));
                        if (f && std::fread(data.data(), 1, data.size(), f) == data.size())
                            files[lower(std::filesystem::relative(item.path(), folder).generic_string())] = std::move(data);
                        if (f)
                            std::fclose(f);
                    }
            };
            if (const wchar_t *folder = _wgetenv(L"SR_MOD_DIR")) // whole files, for trying things out
                whole(folder);
            else
            {
                patch(original, srcfg::home() / L"moderno" / (srcfg::get().modern ? L"telas.dat" : L"classico.dat"), files); // classico.dat: only the line Online of the main menu
            }
            if (const wchar_t *folder = _wgetenv(L"SR_MOD_PLUS")) // the same, on top of the screens
                whole(folder);
            else if (!_wgetenv(L"SR_MOD_DIR") && space.open(original, srcfg::home() / L"moderno" / L"espaco.dat", srcfg::get().modern))
                for (const Space::One &o : space.all) for (const std::string &name : o.names) files.erase(name);
            // Both kinds of handling are kept, each file as long as the longer of the two: which one the game reads can change between races.
            std::map<std::string, Bytes> better;
            const bool known = patch(original, srcfg::home() / L"moderno" / L"fisica.dat", better);
            std::fprintf(stderr, "[mods] physics %s\n", known && srcfg::get().physics ? "on" : "off");
            if (known)
            {
                const Originals first(original);
                for (auto &[name, data] : better)
                {
                    if (files.count(name)) continue;
                    Bytes was = first(name);
                    if (was.empty() || data.size() > 60000 || was.size() > 60000) continue;
                    const size_t n = std::max(was.size(), data.size());
                    was.resize(n, uint8_t('\n')); data.resize(n, uint8_t('\n'));
                    files[name] = srcfg::get().physics ? data : was;
                    kinds.push_back({name, {std::move(was), std::move(data)}, 0});
                }
            }
            for (const wchar_t *const dat : {L"mach6v2.dat", L"carros-v2.dat"})
            {
                std::map<std::string, Bytes> other; if (!patch(original, srcfg::home() / L"moderno" / dat, other)) continue;
                const Originals first(original);
                for (auto &[name, data] : other)
                {
                    const int car = carOf(name); Bytes was = files.count(name) ? files[name] : first(name);
                    if (was.empty() || car < 0) continue;
                    const size_t n = std::max(was.size(), data.size());
                    was.resize(n, 0); data.resize(n, 0);
                    files[name] = was;
                    cars.push_back({name, {std::move(was), std::move(data), {}}, 0, car});
                }
            }
            if (std::map<std::string, Bytes> other; patch(original, srcfg::home() / L"moderno" / L"carros-v2-outros.dat", other))
                for (Kind &k : cars)
                {
                    const auto found = other.find(k.name); if (found == other.end()) continue;
                    const size_t n = std::max(k.data[0].size(), found->second.size()); k.data[2] = std::move(found->second);
                    for (Bytes &d : k.data) d.resize(n, 0);
                    files[k.name] = k.data[0];
                }
            if (srgpu::on())
            {
                int moved = 0;
                const Originals own(original);
                for (const char *screen : {"game_hud", "game_hud_portraits", "game_hud_multiplayer_horiz"})
                    for (const char *shape : {"_16x9.xds", "_4x3.xds"})
                    {
                        const std::string name = std::string("ps2_ps2/ui/menudefs/") + screen + shape;
                        const auto given = files.find(name);
                        Bytes data = given != files.end() ? given->second : own(name);
                        if (!data.empty() && toEdges(data))
                        {
                            files[name] = std::move(data);
                            ++moved;
                        }
                    }
                std::fprintf(stderr, "[mods] %d panels go to the edges\n", moved);
            }
            if (files.empty() && space.all.empty())
                return;
            build(original, files, zip, space);
            for (Kind &k : kinds) // where each one lies in the new part
            {
                const Bytes &d = k.data[srcfg::get().physics ? 1 : 0];
                const auto found = std::search(zip.bytes.begin(), zip.bytes.end(), d.begin(), d.end());
                k.at = found == zip.bytes.end() ? 0 : size_t(found - zip.bytes.begin());
            }
            for (Kind &k : cars) // these are longer than one block of the packing: the place of the first, which is enough. The name stands right before it
            {
                const Bytes &d = k.data[0]; const size_t n = std::min<size_t>(d.size(), 65535u); const Bytes name(k.name.begin(), k.name.end());
                const auto found = std::search(zip.bytes.begin(), zip.bytes.end(), std::boyer_moore_horspool_searcher(name.begin(), name.end())); const size_t at = size_t(found - zip.bytes.begin()) + k.name.size() + 5u;
                k.at = found != zip.bytes.end() && at + n <= zip.bytes.size() && std::equal(d.begin(), d.begin() + ptrdiff_t(n), zip.bytes.begin() + ptrdiff_t(at)) ? at : 0;
            }
            std::erase_if(cars, [](const Kind &k) { return !k.at; });
            part = original.part;
            on = correctMap();
            std::fprintf(stderr, "[mods] %zu files changed, %zu KB, tracks in space %zu files, %zu KB from the disk, %s\n", files.size(), zip.bytes.size() >> 10, space.all.size(), size_t(space.size >> 10), on ? "on" : "NOT USED: this disc is another one");
        }

        // "\DATA\PS2.ZIP;1",first,last,count,bytes;
        bool correctMap()
        {
            Bytes text;
            if (!srdisc::readAll("DISK.MAP", text))
                return false;
            std::string s(text.begin(), text.end());
            const std::string name = "PS2.ZIP;1\",";
            const size_t at = s.find(name), end = at == std::string::npos ? at : s.find(';', at + name.size());
            if (end == std::string::npos)
                return false;
            const uint64_t first = std::strtoull(s.c_str() + at + name.size(), nullptr, 10), count = (zip.size + 2047) / 2048;
            if (first * 2048 != part.offset || zip.size > 0x7FFFFFFFull)
                return false;
            s.replace(at + name.size(), end - at - name.size(), std::to_string(srmods::kFar) + "," + std::to_string(srmods::kFar + count - 1) + "," + std::to_string(count) + "," + std::to_string(zip.size));
            map.bytes.assign(s.begin(), s.end());
            map.size = map.bytes.size();
            return true;
        }
    };

    Mods &mods()
    {
        static Mods m;
        return m;
    }
}

namespace srmods
{
    const Tail *tailFor(const std::string &name)
    {
        const Mods &m = mods();
        return !m.on || name.empty() ? nullptr : name == m.zipName ? &m.zip : name == m.mapName ? &m.map : nullptr;
    }

    void tail(const Tail &t, uint64_t at, void *out, size_t bytes)
    {
        uint8_t *to = static_cast<uint8_t *>(out); const uint64_t base = t.from + t.mid;
        if (at < base) { const size_t n = size_t(std::min<uint64_t>(bytes, base - at)); mods().space.read(at - t.from, to, n); to += n; at += n; bytes -= n; }
        if (bytes) std::memcpy(to, t.bytes.data() + (at - base), bytes);
    }

    void physics(bool better)
    {
        Mods &m = mods();
        int n = 0;
        if (m.on)
            for (const Mods::Kind &k : m.kinds)
                if (k.at) { std::copy(k.data[better].begin(), k.data[better].end(), m.zip.bytes.begin() + k.at); ++n; }
        std::fprintf(stderr, "[mods] physics %s for the next race, %d cars\n", better ? "improved" : "original", n);
    }

    // The other version of a car. The game asks for the file of a car when a race is loaded: whoever drives it then decides which of the two it gets.
    static std::mutex g_carLock;
    static std::atomic<int (*)(int)> g_asks{nullptr};
    bool versions(int car) { const Mods &m = mods(); if (!m.on) return false; for (const Mods::Kind &k : m.cars) if (k.car == car) return true; return false; }
    void asks(int (*newer)(int)) { g_asks = newer; }
    bool newer(int car) { return car >= 0 && car < 25 && mods().newer[size_t(car)] != 0; }
    static void turn(Mods &m, int car, int newer) // with the lock
    {
        if (m.newer[size_t(car)] == newer) return;
        m.newer[size_t(car)] = uint8_t(newer);
        for (const Mods::Kind &k : m.cars)
        {
            if (k.car != car) continue;
            const Bytes &d = k.data[newer == 2 && k.data[2].empty() ? 1 : newer];
            for (size_t from = 0, to = k.at; from < d.size(); from += 65535u, to += 65535u + 5u)
                std::memcpy(m.zip.bytes.data() + to, d.data() + from, std::min<size_t>(65535u, d.size() - from));
        }
        std::fprintf(stderr, "[mods] car %d: %s version\n", car, newer == 2 ? "the new, as others see it," : newer ? "the new" : "the first");
    }

    bool atFar(uint32_t sector) { const Mods &m = mods(); return m.on && sector >= kFar && sector < kFar + (m.zip.size + 2047u) / 2048u; }
    uint64_t placeOf(uint32_t sector) { return mods().part.offset + uint64_t(sector - kFar) * 2048u; }

    uint64_t packageStart()
    {
        static const uint64_t start = [] {
            srdisc::Part part;
            const std::string name = srdisc::find("DATA/PS2.ZIP");
            return !name.empty() && srdisc::part(name, part) ? part.offset : uint64_t(0);
        }();
        return start;
    }

    static std::atomic<int> g_track{0};
    int track() { return g_track.load(std::memory_order_relaxed); }
    void seen(uint64_t place, size_t bytes)
    {
        struct Range { uint64_t from, to; int track; };
        static const std::vector<Range> ranges = []
        {
            std::vector<Range> out;
            // With what we add: a track of our own is one of those files. Only what each track has for itself tells it apart, its way and
            // its ground: the tracks in space take a lamp and a few other things from the first one.
            Zip own;
            const std::string name = srdisc::find("DATA/PS2.ZIP");
            if (name.empty())
                return out;
            if (const Mods &m = mods(); m.on) // the list as the game gets it
            {
                const auto &all = m.zip.bytes; const size_t n = all.size(); own.part = m.part;
                if (n < 22 || r32(all.data() + n - 22) != 0x06054B50u) return out;
                const uint64_t index = r32(all.data() + n - 6) - m.zip.from - m.zip.mid, long_ = r32(all.data() + n - 10);
                if (index + long_ > n) return out;
                own.list.assign(all.begin() + ptrdiff_t(index), all.begin() + ptrdiff_t(index + long_));
                for (size_t p = 0; p + 46 <= own.list.size() && r32(own.list.data() + p) == 0x02014B50u; p += 46 + r16(own.list.data() + p + 28) + r16(own.list.data() + p + 30) + r16(own.list.data() + p + 32))
                    own.at.push_back(p);
            }
            else if (!own.read(name))
                return out;
            const Zip &zip = own;
            for (const size_t p : zip.at)
            {
                const std::string n = lower(zip.name(p));
                const size_t at = n.find("tracks/t");
                if (at == std::string::npos || at + 11 >= n.size() || n[at + 10] != '/' || !std::isdigit(static_cast<unsigned char>(n[at + 8])) || !std::isdigit(static_cast<unsigned char>(n[at + 9])))
                    continue;
                const int which = (n[at + 8] - '0') * 10 + n[at + 9] - '0';
                if (which < 1 || which > 10 || (n.compare(at + 11, 4, "geo/") != 0 && n.compare(at + 11, 7, n.substr(at + 7, 3) + ".xds") != 0) || (n.size() > 4 && n.compare(n.size() - 4, 4, ".trk") == 0))
                    continue;
                const uint8_t *e = zip.list.data() + p;
                const uint64_t from = zip.part.offset + r32(e + 42);
                out.push_back({from, from + 30 + n.size() + r32(e + 20), which});
            }
            return out;
        }();
        uint64_t most = 4096u; // less is only the end of a neighbour
        int which = 0;
        for (const Range &r : ranges)
        {
            const uint64_t from = std::max(place, r.from), to = std::min(place + bytes, r.to);
            if (r.from >= place + 2048u) continue; // it asked for what begins in its first sector: a file that only follows in the same piece is not the one (the Ice Planet was taken for the Asteroid Belt, and got its storm of sand)
            if (to > from && to - from >= most && 2u * (to - from) >= std::min<uint64_t>(bytes, r.to - r.from)) // the game reads pieces of 64 KB: a file nearby comes along with a part of itself
                most = to - from, which = r.track;
        }
        if (which != 0 && g_track.exchange(which, std::memory_order_relaxed) != which)
            std::fprintf(stderr, "[mods] track %d (read %llu + %zu)\n", which, static_cast<unsigned long long>(place), bytes);
    }

    bool read(uint64_t place, uint8_t *out, size_t bytes)
    {
        Mods &m = mods();
        if (!m.on || place < m.part.offset || place >= m.part.offset + m.zip.size)
            return false;
        const uint64_t offset = place - m.part.offset;
        const size_t wanted = bytes;
        bytes = size_t(std::min<uint64_t>(bytes, m.zip.size - offset));
        const size_t first = size_t(std::min<uint64_t>(bytes, offset < m.zip.from ? m.zip.from - offset : 0u));
        if (first)
        {
            static std::mutex lock;
            static std::FILE *file = srdisc::openStream(m.part.image);
            std::lock_guard<std::mutex> held(lock);
            if (!file || _fseeki64(file, int64_t(place), SEEK_SET) != 0 || std::fread(out, 1, first, file) != first)
                return false;
        }
        std::unique_lock<std::mutex> held(g_carLock, std::defer_lock);
        if (bytes > first && !m.cars.empty())
        {
            held.lock();
            const uint64_t from = offset + first - std::min(offset + first, m.zip.from + m.zip.mid), to = offset + bytes - std::min(offset + bytes, m.zip.from + m.zip.mid);
            for (const Mods::Kind &k : m.cars)
                if (k.at >= from && k.at < to) { if (const auto newer = g_asks.load()) turn(m, k.car, newer(k.car)); }
        }
        if (bytes > first)
            tail(m.zip, offset + first, out + first, bytes - first);
        std::memset(out + bytes, 0, wanted - bytes);
        return true;
    }
}
