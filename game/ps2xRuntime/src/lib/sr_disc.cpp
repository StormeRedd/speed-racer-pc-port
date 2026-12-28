#include "sr_disc.h"
#include <algorithm>
#include <cstring>
#include <chrono>
#include <cstdlib>
#include <map>
#include <thread>
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

namespace
{
    struct Item { uint64_t offset, size; std::string name; };
    std::filesystem::path g_image;
    std::map<std::string, Item> g_items; // by name in small letters

    std::string key(std::string_view path)
    {
        std::string k;
        for (char c : path)
        {
            if (c == ';')
                break; // version number
            c = c == '\\' ? '/' : c;
            if (c == '/' && (k.empty() || k.back() == '/'))
                continue;
            k += static_cast<char>(c >= 'A' && c <= 'Z' ? c + 32 : c);
        }
        while (!k.empty() && (k.back() == '/' || k.back() == '.'))
            k.pop_back();
        while (k.rfind("./", 0) == 0)
            k.erase(0, 2);
        return k;
    }

    uint32_t le32(const uint8_t *p) { uint32_t v; std::memcpy(&v, p, 4); return v; }

    void folder(std::FILE *f, uint32_t sector, uint32_t bytes, const std::string &prefix, int depth)
    {
        if (depth > 12 || bytes == 0u || bytes > (16u << 20))
            return;
        std::vector<uint8_t> d(bytes);
        if (_fseeki64(f, static_cast<int64_t>(sector) * 2048, SEEK_SET) != 0 || std::fread(d.data(), 1, d.size(), f) != d.size())
            return;
        for (size_t at = 0; at + 33u < d.size();)
        {
            const uint8_t length = d[at];
            if (length == 0u)
            {
                at = (at / 2048u + 1u) * 2048u; // entries do not cross sectors
                continue;
            }
            const uint8_t nameLength = d[at + 32u];
            if (length < 34u || at + length > d.size() || 33u + nameLength > length)
                return;
            std::string name(reinterpret_cast<const char *>(d.data() + at + 33u), nameLength);
            const bool directory = (d[at + 25u] & 2u) != 0u;
            const uint32_t lba = le32(d.data() + at + 2u), size = le32(d.data() + at + 10u);
            at += length;
            if (nameLength == 1u && (name[0] == 0 || name[0] == 1))
                continue;
            name = name.substr(0, name.find(';'));
            if (!name.empty() && name.back() == '.')
                name.pop_back();
            if (directory)
                folder(f, lba, size, prefix + name + "/", depth + 1);
            else
                g_items[key(prefix + name)] = {static_cast<uint64_t>(lba) * 2048u, size, prefix + name};
        }
    }
}

namespace srdisc
{
    Watch::~Watch()
    {
        static const bool told = std::getenv("SR_PACE") != nullptr;
        if (const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - since).count(); told && ms > 2.0)
            std::fprintf(stderr, "[slow] %s %llu bytes: %.1f ms\n", what, bytes, ms);
    }

    std::FILE *openStream(const std::filesystem::path &path)
    {
#if defined(_WIN32)
        return ::_wfopen(path.c_str(), L"rb");
#else
        return std::fopen(path.c_str(), "rb");
#endif
    }

    bool open(const std::filesystem::path &image)
    {
        g_items.clear();
        g_image.clear();
        std::FILE *f = openStream(image);
        if (!f)
            return false;
        uint8_t volume[2048] = {};
        const bool ok = _fseeki64(f, 16 * 2048, SEEK_SET) == 0 && std::fread(volume, 1, sizeof(volume), f) == sizeof(volume) && std::memcmp(volume + 1, "CD001", 5) == 0;
        if (ok)
            folder(f, le32(volume + 156 + 2), le32(volume + 156 + 10), "", 0);
        std::fclose(f);
        if (g_items.empty())
            return false;
        g_image = image;
        return true;
    }

    bool isOpen() { return !g_items.empty(); }

    // Speeches and music are read in the middle of a race, and a common hard disk takes 10 to 30 ms for each: the picture stops. Read once
    // before, with less right to the disk than anybody else, they stay in the memory Windows has no other use for.
    void warm()
    {
        std::vector<Item> wanted;
        for (const char *name : {"DATA/PS2_PS2/SOUNDS/SPEECH.FSB", "DATA/PS2_PS2/SOUNDS/MUSIC.FSB", "DATA/PS2.ZIP"})
            if (const auto it = g_items.find(key(name)); it != g_items.end())
                wanted.push_back(it->second);
        if (wanted.empty() || std::getenv("SR_NOWARM"))
            return;
        std::thread([wanted, image = g_image] {
            std::this_thread::sleep_for(std::chrono::seconds(6)); // the game itself is loading
            const HANDLE f = CreateFileW(image.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
            if (f == INVALID_HANDLE_VALUE)
                return;
            FILE_IO_PRIORITY_HINT_INFO low = {IoPriorityHintLow};
            SetFileInformationByHandle(f, FileIoPriorityHintInfo, &low, sizeof(low));
            SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_LOWEST);
            const auto since = std::chrono::steady_clock::now();
            std::vector<uint8_t> part(1u << 20);
            uint64_t all = 0u;
            for (const Item &item : wanted)
            {
                LARGE_INTEGER at;
                at.QuadPart = static_cast<LONGLONG>(item.offset);
                if (!SetFilePointerEx(f, at, nullptr, FILE_BEGIN))
                    break;
                for (uint64_t left = item.size; left != 0u;)
                {
                    DWORD got = 0u;
                    if (!ReadFile(f, part.data(), static_cast<DWORD>(std::min<uint64_t>(left, part.size())), &got, nullptr) || got == 0u)
                        break;
                    left -= got;
                    all += got;
                }
            }
            CloseHandle(f);
            std::fprintf(stderr, "[disc] %llu MB read ahead in %.1f s\n", static_cast<unsigned long long>(all >> 20), std::chrono::duration<double>(std::chrono::steady_clock::now() - since).count());
        }).detach();
    }

    std::string find(std::string_view path)
    {
        const auto it = g_items.find(key(path));
        if (it == g_items.end())
            return {};
        return g_image.string() + "|" + std::to_string(it->second.offset) + "|" + std::to_string(it->second.size);
    }

    bool part(const std::string &name, Part &out)
    {
        const size_t second = name.rfind('|');
        const size_t first = second == std::string::npos || second == 0u ? std::string::npos : name.rfind('|', second - 1u);
        if (first == std::string::npos)
            return false;
        out.image = g_image; // the text of the path may have lost letters this computer's code page lacks
        out.offset = std::strtoull(name.c_str() + first + 1u, nullptr, 10);
        out.size = std::strtoull(name.c_str() + second + 1u, nullptr, 10);
        return !g_image.empty();
    }

    std::vector<std::string> files()
    {
        std::vector<std::string> out;
        for (const auto &[k, item] : g_items)
            out.push_back(item.name);
        return out;
    }

    bool readAll(std::string_view path, std::vector<uint8_t> &out)
    {
        const auto it = g_items.find(key(path));
        if (it == g_items.end())
            return false;
        std::FILE *f = openStream(g_image);
        if (!f)
            return false;
        out.resize(static_cast<size_t>(it->second.size));
        const bool ok = _fseeki64(f, static_cast<int64_t>(it->second.offset), SEEK_SET) == 0 && std::fread(out.data(), 1, out.size(), f) == out.size();
        std::fclose(f);
        return ok;
    }
}
