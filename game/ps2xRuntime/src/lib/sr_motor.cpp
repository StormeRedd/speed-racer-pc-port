#include "sr_motor.h"
#include "sr_calls.h"
#include "sr_config.h"
#include "sr_garage.h"
#include "sr_paint.h"
#include "sr_mods.h"
#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>
int srPlayers(); // speed_racer.cpp
extern "C" int stb_vorbis_decode_memory(const unsigned char *mem, int len, int *channels, int *sample_rate, short **output); // comes with raylib

namespace
{
    constexpr int kSlots = 8, kLoops = 6, kCars = 25;
    constexpr float kRate = 48000.0f;
    struct Clip { std::vector<int16_t> wave; uint32_t count = 0; }; // two channels, 48 kHz
    using Shared = std::shared_ptr<Clip>;
    struct Set // what one car needs
    {
        float rev[kLoops] = {}; float cycles[kLoops] = {}; int gears = 7; float level = 1.0f, whine = 1.0f; bool valve = true;
        Shared engine[kLoops], turbo, fire, light, cut, skid, brake, blow, hum; // hum: its electric heart; it may be missing
    };
    struct Common { Shared pop[6], regen, air; };
    std::atomic<Set *> g_sets[kCars]; std::atomic<Common *> g_common{nullptr}; std::atomic<uint32_t> g_wanted{0}; std::atomic<bool> g_works{false};
    std::filesystem::path g_home;
    std::atomic<float> g_foot[2];

    // What the game's thread tells the sound card's.
    struct Slot
    {
        std::atomic<uint32_t> car{0}, muted{0}; std::atomic<int> who{-1}; std::atomic<int64_t> seen{0}; std::atomic<bool> own{false}, on{false};
        std::atomic<float> rev{0.0f}, load{0.0f}, speed{0.0f}, boost{0.0f}, brake{0.0f}, slip{0.0f}, x{0.0f}, y{0.0f}, z{0.0f}, vx{0.0f}, vy{0.0f}, vz{0.0f}, rx{1.0f}, ry{0.0f}, rz{0.0f};
        std::atomic<uint32_t> lights{0}, cuts{0}, pops{0}, blows{0}, shifts{0};
        // of the game's thread alone
        int gear = 0; float turns = 0.0f, shift = 0.0f, popIn = 0.0f, spool = 0.0f, power = 0.0f, crackle = 0.0f, wave = 0.0f; int popLeft = 0; bool boosting = false, pushing = false; uint32_t dice = 0x9E3779B9u;
    };
    Slot g_slot[kSlots];
    constexpr auto R = std::memory_order_relaxed;
    int64_t millis() { return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count(); }

    Shared read(const std::string &name)
    {
        std::FILE *const f = _wfopen((g_home / (name + ".ogg")).c_str(), L"rb"); if (!f) return {};
        std::vector<unsigned char> data, some(65536); for (size_t n; (n = std::fread(some.data(), 1, some.size(), f)) > 0 && data.size() < (4u << 20);) data.insert(data.end(), some.begin(), some.begin() + std::ptrdiff_t(n));
        std::fclose(f); short *wave = nullptr; int channels = 0, rate = 0; const int n = stb_vorbis_decode_memory(data.data(), int(data.size()), &channels, &rate, &wave); Shared out;
        if (n > 2048 && wave && channels == 2 && rate == 48000) { out = std::make_shared<Clip>(); out->count = uint32_t(n); out->wave.assign(wave, wave + size_t(n) * 2u); }
        std::free(wave); return out;
    }
    // One line for each car: number, gears, how loud the engine and the turbo are, 1 if its turbo lets the air go, the sounds of its turbo, fire, tyres, brakes and valve, then turns and cycles of its engine's six pieces.
    bool make(int car)
    {
        std::FILE *const f = _wfopen((g_home / L"motores.txt").c_str(), L"rb"); if (!f) return false;
        static std::mutex lock; static std::vector<std::pair<std::string, std::weak_ptr<Clip>>> had;
        const auto get = [&](const std::string &name) { std::lock_guard<std::mutex> hold(lock); for (auto &h : had) if (h.first == name) { if (auto c = h.second.lock()) return c; h.second = {}; auto c = read(name); h.second = c; return c; } auto c = read(name); had.emplace_back(name, c); return c; };
        auto set = std::make_unique<Set>(); bool found = false; char line[512];
        while (!found && std::fgets(line, sizeof line, f))
        {
            int n = -1, valve = 1, at = 0; char turbo[16] = {}, fire[8] = {}, skid[8] = {}, brake[8] = {}, blow[8] = {};
            if (std::sscanf(line, "%d %d %f %f %d %15s %7s %7s %7s %7s%n", &n, &set->gears, &set->level, &set->whine, &valve, turbo, fire, skid, brake, blow, &at) != 10 || n != car) continue;
            const char *p = line + at; int used = 0, k = 0; for (; k < kLoops && std::sscanf(p, "%f %f%n", &set->rev[k], &set->cycles[k], &used) == 2; ++k) p += used;
            if (k != kLoops) break;
            found = true; set->valve = valve != 0; set->gears = std::clamp(set->gears, 1, 9);
            char name[32]; for (k = 0; k < kLoops; ++k) { std::snprintf(name, sizeof name, "m%02d_%d", car, k); found = (set->engine[k] = get(name)) != nullptr && found; }
            set->turbo = get(std::string("t_") + turbo); set->fire = get(std::string("f_") + fire); set->light = get(std::string("i_") + fire); set->cut = get(std::string("c_") + fire);
            set->skid = get(std::string("d_") + skid); set->brake = get(std::string("b_") + brake); set->blow = get(std::string("v_") + blow);
            std::snprintf(name, sizeof name, "e_%02d", car); set->hum = get(name);
            found = found && set->turbo && set->fire && set->light && set->cut && set->skid && set->brake && set->blow;
        }
        std::fclose(f); if (!found) return false;
        if (!g_common.load(std::memory_order_acquire))
        {
            auto all = std::make_unique<Common>(); bool good = true; for (int i = 0; i < 6; ++i) good = (all->pop[i] = get("p_" + std::to_string(i))) != nullptr && good;
            all->regen = get("r_0"); all->air = get("a_0"); if (!good || !all->regen || !all->air) return false;
            g_common.store(all.release(), std::memory_order_release);
        }
        g_sets[car].store(set.release(), std::memory_order_release); std::fprintf(stderr, "[motor] car %d has its own sounds\n", car); return true;
    }
    void want(int car)
    {
        static uint32_t missing = 0u; // those without files are not tried again
        if (car < 0 || car >= kCars || g_sets[car].load(R) || (missing >> car & 1u)) return;
        g_wanted.fetch_or(1u << car, std::memory_order_release);
        if (!g_works.exchange(true, std::memory_order_acq_rel))
            std::thread([] {
                for (uint32_t w; (w = g_wanted.load(std::memory_order_acquire)) != 0u;)
                    for (int k = 0; k < kCars; ++k) if (w >> k & 1u) { if (!g_sets[k].load(R) && !make(k)) { missing |= 1u << k; std::fprintf(stderr, "[motor] no sounds for car %d\n", k); } g_wanted.fetch_and(~(1u << k), std::memory_order_acq_rel); }
                g_works.store(false, std::memory_order_release);
            }).detach();
    }
    Slot *slotOf(uint32_t car, bool make_)
    {
        for (Slot &s : g_slot) if (s.car.load(R) == car) return &s;
        if (!make_) return nullptr;
        Slot *oldest = &g_slot[0]; for (Slot &s : g_slot) if (s.seen.load(R) < oldest->seen.load(R)) oldest = &s;
        oldest->who.store(-1, R); oldest->muted.store(0u, R); oldest->gear = 0; oldest->turns = oldest->shift = oldest->popIn = oldest->spool = oldest->power = oldest->crackle = 0.0f; oldest->popLeft = 0; oldest->boosting = oldest->pushing = false;
        oldest->boost.store(0.0f, R); oldest->dice = car * 2654435761u | 1u; oldest->car.store(car, std::memory_order_release); return oldest;
    }
}

namespace srmotor
{
    void home(const std::filesystem::path &folder) { g_home = folder; }
    void foot(int port, float down) { if (port >= 0 && port < 2) g_foot[port].store(down, R); }
    bool takes(uint32_t car)
    {
        static const bool off = std::getenv("SR_OLDMOTOR") != nullptr; if (off) return false;
        const Slot *const s = slotOf(car, false); const int who = s ? s->who.load(R) : -1; return who >= 0 && who < kCars && g_sets[who].load(std::memory_order_acquire) != nullptr;
    }
    void step(uint8_t *rdram, float dt, uint32_t car, float pedal, float along, float across, float held, float brake, const float (&place)[3], const float (&going)[3], const float (&right)[3])
    {
        const auto word = [&](uint32_t a) { uint32_t v; std::memcpy(&v, rdram + (a & 0x7FFFFFCu), 4); return v; };
        const auto real = [&](uint32_t a) { float v; std::memcpy(&v, rdram + (a & 0x7FFFFFCu), 4); return v; };
        const auto octet = [&](uint32_t a) { return rdram[a & 0x7FFFFFFu]; };
        Slot &s = *slotOf(car, true); const int64_t now = millis();
        const bool fresh = now - s.seen.load(R) > 400; s.seen.store(now, R);
        static uint32_t steps = 0u; if (fresh || (++steps & 63u) < 8u) // who drives it: the car carries its name
        {
            const uint8_t *const n = rdram + ((car + 0x30u) & 0x7FFFFFFu); char name[32] = {}; const uint32_t text = n[0] & 1u ? word(car + 0x38u) : car + 0x31u;
            if (text >= 0x100000u && text < 0x8000000u) std::memcpy(name, rdram + (text & 0x7FFFFFFu), 31);
            static std::string last; if (last.size() < 200u && last.find(std::string(name) + " ") == std::string::npos) { last += std::string(name) + " "; std::fprintf(stderr, "[motor] a car is called %s\n", name); }
            int count = 0, who = -1; const srpaint::Pilot *const all = srpaint::pilots(count); for (int i = 0; i < count && who < 0; ++i) if (_stricmp(all[i].car.c_str(), name) == 0) who = i;
            const bool newer = who >= 0 && srgarage::versions(who) && srmods::newer(who);
            if (newer) want(who); if (s.who.load(R) != (newer ? who : -1)) { s.who.store(newer ? who : -1, R); s.muted.store(0u, R); }
        }
        const uint32_t body = word(car + 0x7Cu), engine = word(body + 0x8B4u); const bool own = (octet(car + 0x4B0u) & 0x40u) != 0u, on = octet(engine + 4u) != 0u;
        // The game's own engine goes on without being heard, for it is made only once.
        if (takes(car)) if (const uint32_t sound = word(car + 0x174u); sound >= 0x100000u && sound < 0x8000000u) if (const uint32_t event = word(sound + 0xD0u); event && s.muted.load(R) != event) { s.muted.store(event, R); srcalls::set(0x5495C0u, event, 0.0f); }

        const uint32_t kind = word(body + 0x41Cu); const bool boosting = (kind != 0u && kind < 4u) || word(body + 0x4E4u) != 0u, pushing = pedal > 0.1f; const float fast = std::max(0.0f, along), dts = std::clamp(dt, 0.0f, 0.05f);
        const auto dice = [&] { s.dice ^= s.dice << 13; s.dice ^= s.dice >> 17; s.dice ^= s.dice << 5; return float(s.dice >> 8) / 16777216.0f; };
        const Set *const set = s.who.load(R) >= 0 ? g_sets[s.who.load(R)].load(std::memory_order_acquire) : nullptr;
        // A gearbox: its gears lie closer together the higher they are, the last one ends a little above what the car can do.
        const int gears = set ? set->gears : 7; const float top = 118.0f; const auto end = [&](int g) { return top * std::pow(float(g + 1) / float(gears), 0.86f); };
        float want_; bool revs = false;
        if (!on) want_ = 0.0f;
        else if (fast < 3.0f && held > 0.4f) { s.gear = 0; const float foot_ = own && srPlayers() < 2 ? std::max(pedal, g_foot[0].load(R)) : pedal; s.wave = std::fmod(s.wave + dts, 100.0f); want_ = foot_ > 0.1f ? (0.30f + 0.38f * foot_) + 0.05f * std::sin(s.wave * 4.1f) + 0.03f * std::sin(s.wave * 9.7f) : 0.0f; revs = foot_ > 0.1f; } // standing: it only revs, also while it waits for the start
        else
        {
            if (s.shift <= 0.0f)
            {
                if (s.gear < gears - 1 && fast > end(s.gear) * 0.97f) { ++s.gear; s.shift = 0.085f; s.shifts.fetch_add(1u, R); }
                else if (s.gear > 0 && fast < end(s.gear - 1) * (pushing ? 0.80f : 0.74f)) { --s.gear; s.shift = 0.070f; }
            }
            want_ = std::clamp(0.10f + 0.90f * fast / end(s.gear), 0.0f, 1.06f);
            if (held < 0.3f && pushing) want_ = std::min(want_ + 0.12f, 1.08f); // in the air nothing holds it
            if (boosting) want_ = std::min(want_ + 0.05f, 1.08f);
        }
        s.shift -= dts; const float follow = fast < 3.0f ? (want_ > s.turns ? 0.16f : 0.34f) : s.shift > 0.0f ? 0.035f : 0.05f; s.turns += (want_ - s.turns) * (1.0f - std::exp(-dts / follow));
        const float loadTo = !on ? 0.0f : s.shift > 0.0f ? 0.25f : boosting ? 1.0f : pushing ? 0.55f + 0.45f * std::min(1.0f, pedal) : revs ? 0.60f : 0.12f; s.power += (loadTo - s.power) * (1.0f - std::exp(-dts / (loadTo > s.power ? 0.045f : 0.07f)));
        const float spoolTo = on && (pushing || boosting || revs) ? std::min(1.0f, 0.25f + 0.85f * s.turns) : 0.0f; const float before = s.spool; s.spool += (spoolTo - s.spool) * (1.0f - std::exp(-dts / (spoolTo > s.spool ? 0.42f : 0.25f)));
        // The foot leaves the pedal: the pressure is let go, and what is left of the fuel burns in the pipes, in time with the flames that are drawn (sr_flames).
        if (s.pushing && !pushing && !boosting && on)
        {
            if (before > 0.62f) s.blows.fetch_add(1u, R);
            if (s.power > 0.5f && fast > 15.0f) { s.popIn = 0.07f; s.popLeft = 2; s.crackle = 0.30f + 0.5f * dice(); }
        }
        if (s.popLeft > 0 && (s.popIn -= dts) <= 0.0f) { s.pops.fetch_add(1u, R); s.popIn = 0.16f; --s.popLeft; }
        if (s.crackle > 0.0f && !pushing && (s.crackle -= dts) <= 0.0f && s.turns > 0.55f) { s.pops.fetch_add(1u, R); if (dice() < 0.45f) s.crackle = 0.10f + 0.35f * dice(); }
        if (pushing) s.crackle = 0.0f;
        if (boosting && !s.boosting) s.lights.fetch_add(1u, R); if (!boosting && s.boosting) s.cuts.fetch_add(1u, R);
        s.pushing = pushing; s.boosting = boosting;
        const float slide = std::clamp((std::fabs(across) - 4.5f) / 13.0f, 0.0f, 1.0f), locks = brake * std::clamp((fast - 20.0f) / 40.0f, 0.0f, 1.0f) * 0.62f;
        s.rev.store(s.turns, R); s.load.store(s.power, R); s.speed.store(fast, R); s.boost.store(boosting ? 1.0f : 0.0f, R); s.brake.store(brake * std::clamp(fast / 12.0f, 0.0f, 1.0f), R); s.slip.store(held * std::max(slide, locks), R);
        s.x.store(place[0], R); s.y.store(place[1], R); s.z.store(place[2], R); s.vx.store(going[0], R); s.vy.store(going[1], R); s.vz.store(going[2], R); s.rx.store(right[0], R); s.ry.store(right[1], R); s.rz.store(right[2], R); s.own.store(own, R); s.on.store(on, R);
        static const bool told = std::getenv("SR_MOTORLOG") != nullptr; static double clock = 0.0; if (told && own) { clock += dt; static int n = 0; if (++n % 6 == 0) std::fprintf(stderr, "[motor] %.2f who %d kmh %.0f across %.1f held %.2f pedal %.2f brake %.2f boost %d gear %d rev %.2f load %.2f game %.0f of %.0f on %d takes %d\n", clock, s.who.load(R), along * 3.6f, across, held, pedal, brake, int(boosting), s.gear + 1, s.turns, s.power, real(engine + 0xCu), real(engine + 0x38u), int(on), int(takes(car))); }
    }

    namespace
    {
        struct Shot { const Clip *clip = nullptr; double at = 0.0; float rate = 1.0f, gain = 0.0f; int slot = 0; };
        struct Voice // of one car, the sound card's own
        {
            uint32_t car = 0u, lights = 0u, cuts = 0u, pops = 0u, blows = 0u, shifts = 0u; double cycle = 0.0, turbo = 0.0, fire = 0.0, skid = 0.0, brake = 0.0, regen = 0.0, air = 0.0, hum = 0.0;
            float seen = 0.0f, turns = 0.0f, load = 0.0f, spool = 0.0f, flame = 0.0f, kick = 0.0f, slip = 0.0f, stop = 0.0f, fast = 0.0f, left = 0.0f, right = 0.0f, bend = 1.0f, soft[2][2] = {}, far[2] = {}, cut = 1.0f, weight[kLoops] = {};
        };
        void at(const Clip &c, double where, bool fine, float (&out)[2])
        {
            const uint32_t n = c.count, i = uint32_t(where) % n; const float t = float(where - std::floor(where)); const int16_t *const w = c.wave.data(); const uint32_t b = i + 1u < n ? i + 1u : i + 1u - n;
            if (!fine) { for (int k = 0; k < 2; ++k) out[k] = (float(w[i * 2u + k]) + t * float(w[b * 2u + k] - w[i * 2u + k])) * (1.0f / 32768.0f); return; }
            const uint32_t a = i ? i - 1u : n - 1u, d = b + 1u < n ? b + 1u : 0u;
            for (int k = 0; k < 2; ++k) { const float y0 = w[a * 2u + k], y1 = w[i * 2u + k], y2 = w[b * 2u + k], y3 = w[d * 2u + k]; out[k] = (y1 + 0.5f * t * (y2 - y0 + t * (2.0f * y0 - 5.0f * y1 + 4.0f * y2 - y3 + t * (3.0f * (y1 - y2) + y3 - y0)))) * (1.0f / 32768.0f); }
        }
        void on(double &where, double by, const Clip &c) { where += by; if (where >= double(c.count)) where -= double(c.count); }
    }

    void mix(float *stereo, unsigned frames)
    {
        static Voice voice[kSlots]; static Shot shots[24]; static float loud = 0.0f; static uint32_t dice = 0x51ED270Bu; static std::vector<float> bus;
        const Common *const common = g_common.load(std::memory_order_acquire); if (!common) return;
        const auto any = [&] { dice ^= dice << 13; dice ^= dice >> 17; dice ^= dice << 5; return float(dice >> 8) / 16777216.0f; };
        const int64_t now = millis(); static const bool off = std::getenv("SR_OLDMOTOR") != nullptr; if (off) return; const float loudTo = float(srcfg::get().gameSound) / 100.0f /* beside the music and the blows of the game */ * 0.42f; bool some = false; bus.resize(size_t(frames) * 2u);
        // One hears from the own car, or from between the two of a divided screen.
        int owns = 0; float ear[3] = {}, move[3] = {}, side[3] = {1.0f, 0.0f, 0.0f}; for (const Slot &s : g_slot) if (s.own.load(R) && now - s.seen.load(R) < 250) { if (!owns) side[0] = s.rx.load(R), side[1] = s.ry.load(R), side[2] = s.rz.load(R); ear[0] += s.x.load(R); ear[1] += s.y.load(R); ear[2] += s.z.load(R); move[0] += s.vx.load(R); move[1] += s.vy.load(R); move[2] += s.vz.load(R); ++owns; }
        if (owns > 1) for (int k = 0; k < 3; ++k) ear[k] /= float(owns), move[k] /= float(owns);
        const auto shoot = [&](const Clip *c, int slot, float gain, float rate) { Shot *best = &shots[0]; for (Shot &o : shots) { if (!o.clip) { best = &o; break; } if (o.at > best->at) best = &o; } *best = {c, 0.0, rate, gain, slot}; };
        for (int n = 0; n < kSlots; ++n)
        {
            Slot &s = g_slot[n]; Voice &v = voice[n]; const uint32_t car = s.car.load(std::memory_order_acquire); const int who = s.who.load(R); const Set *const set = who >= 0 && who < kCars ? g_sets[who].load(std::memory_order_acquire) : nullptr;
            const uint32_t told[5] = {s.lights.load(R), s.cuts.load(R), s.pops.load(R), s.blows.load(R), s.shifts.load(R)};
            if (v.car != car) { v = {}; v.car = car; v.lights = told[0]; v.cuts = told[1]; v.pops = told[2]; v.blows = told[3]; v.shifts = told[4]; }
            const bool alive = car && set && now - s.seen.load(R) < 250, own = s.own.load(R); const float seenTo = alive ? 1.0f : 0.0f;
            if ((!alive && v.seen < 0.001f) || !set) { v.seen = 0.0f; v.lights = told[0]; v.cuts = told[1]; v.pops = told[2]; v.blows = told[3]; v.shifts = told[4]; continue; }
            // Where it is heard: near, far, to which side, and higher as it comes than as it goes.
            float leftTo = 1.0f, rightTo = 1.0f, bendTo = 1.0f, cutTo = 1.0f;
            if (own) leftTo = rightTo = owns > 1 ? 0.74f : 1.0f;
            else
            {
                const float d[3] = {s.x.load(R) - ear[0], s.y.load(R) - ear[1], s.z.load(R) - ear[2]}, far = std::sqrt(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]), one = 1.0f / std::max(far, 0.5f);
                const float pan = std::clamp((d[0] * side[0] + d[1] * side[1] + d[2] * side[2]) / std::max(far, 5.0f), -1.0f, 1.0f), away = ((s.vx.load(R) - move[0]) * d[0] + (s.vy.load(R) - move[1]) * d[1] + (s.vz.load(R) - move[2]) * d[2]) * one;
                const float gain = 0.62f / (1.0f + std::pow(far / 11.0f, 1.5f)) * std::clamp((150.0f - far) / 40.0f, 0.0f, 1.0f); leftTo = gain * std::sqrt(0.5f - 0.42f * pan) * 1.41f; rightTo = gain * std::sqrt(0.5f + 0.42f * pan) * 1.41f;
                bendTo = std::clamp(340.0f / (340.0f + away), 0.75f, 1.35f); cutTo = std::clamp(1.0f / (1.0f + far / 45.0f), 0.12f, 1.0f); // the high ones do not get as far
            }
            if (v.seen < 0.001f) { v.left = leftTo; v.right = rightTo; v.bend = bendTo; v.cut = cutTo; v.turns = s.rev.load(R); }
            if (told[0] != v.lights) { v.lights = told[0]; v.kick = 0.45f; shoot(set->light.get(), n, 0.66f, 0.97f + 0.06f * any()); }
            if (told[1] != v.cuts) { v.cuts = told[1]; shoot(set->cut.get(), n, 0.42f, 0.95f + 0.10f * any()); }
            if (told[2] != v.pops) { v.pops = told[2]; shoot(common->pop[int(any() * 5.99f)].get(), n, 0.34f + 0.16f * any(), 0.80f + 0.35f * any()); }
            if (told[3] != v.blows) { v.blows = told[3]; if (set->valve) shoot(set->blow.get(), n, 0.30f, 0.94f + 0.12f * any()); }
            if (told[4] != v.shifts) { v.shifts = told[4]; if (s.load.load(R) > 0.2f) shoot(common->pop[int(any() * 5.99f)].get(), n, 0.16f, 0.65f + 0.10f * any()); }
            const float turnsTo = s.rev.load(R), loadTo = s.load.load(R), boostTo = s.boost.load(R), slipTo = s.slip.load(R), stopTo = s.brake.load(R), fastTo = s.speed.load(R), spoolTo = loadTo > 0.3f ? std::min(1.0f, 0.2f + 0.85f * turnsTo) : 0.0f; const bool fine = own;
            const float smooth = 1.0f - std::exp(-1.0f / (0.016f * kRate)), slow = 1.0f - std::exp(-1.0f / (0.05f * kRate)), spoolBy = 1.0f - std::exp(-1.0f / ((spoolTo > v.spool ? 0.38f : 0.22f) * kRate)), flameBy = 1.0f - std::exp(-1.0f / ((boostTo > v.flame ? 0.24f : 0.30f) * kRate)), seenBy = 1.0f - std::exp(-1.0f / ((seenTo > v.seen ? 0.12f : 0.05f) * kRate));
            // The two pieces of the engine nearest to its turns, both at the same place of the crank, so that they never work against each other.
            int low = 0; float part = 0.0f, turning = 0.0f;
            for (unsigned i = 0; i < frames; ++i)
            {
                v.seen += (seenTo - v.seen) * seenBy; v.turns += (turnsTo - v.turns) * smooth; v.load += (loadTo - v.load) * smooth; v.spool += (spoolTo - v.spool) * spoolBy; v.flame += (boostTo - v.flame) * flameBy; v.kick *= 0.999915f; v.slip += (slipTo - v.slip) * slow; v.stop += (stopTo - v.stop) * slow; v.fast += (fastTo - v.fast) * slow;
                v.left += (leftTo - v.left) * smooth; v.right += (rightTo - v.right) * smooth; v.bend += (bendTo - v.bend) * slow; v.cut += (cutTo - v.cut) * slow;
                if ((i & 15u) == 0u) { turning = set->rev[0] + (set->rev[kLoops - 1] - set->rev[0]) * v.turns; low = 0; while (low < kLoops - 2 && turning > set->rev[low + 1]) ++low; part = std::clamp(std::log(std::max(turning, 100.0f) / set->rev[low]) / std::log(set->rev[low + 1] / set->rev[low]), 0.0f, 1.0f); }
                v.cycle += double(turning / 120.0f * v.bend / kRate);
                float out[2] = {0.0f, 0.0f}, w[2];
                for (int k = 0; k < 2; ++k)
                {
                    const float much = k ? part : 1.0f - part; if (much < 0.002f) continue; const Clip &c = *set->engine[low + k]; const double cycles = set->cycles[low + k], where = std::fmod(v.cycle, cycles) / cycles * double(c.count); at(c, where, fine, w);
                    out[0] += w[0] * much; out[1] += w[1] * much;
                }
                // With the foot off the pedal it only turns along: softer and duller.
                const float open = 0.10f + 0.90f * v.load, strong = (0.40f + 0.60f * v.load) * (0.80f + 0.30f * v.turns) * set->level * (set->hum ? 0.90f : 1.25f);
                for (int k = 0; k < 2; ++k) { v.soft[k][0] += (out[k] - v.soft[k][0]) * open * 0.72f; v.soft[k][1] += (v.soft[k][0] - v.soft[k][1]) * (0.35f + 0.65f * open); out[k] = v.soft[k][1] * strong; }
                if (set->hum) // it rises with the speed, not with the gears; the foot off the pedal takes most of it away
                {
                    const float quick = std::min(v.fast / 110.0f, 1.15f), g = (0.30f + 0.70f * v.load) * (0.40f + 0.60f * std::min(1.0f, 0.25f * v.turns + quick)) * (0.90f - 0.34f * std::min(v.flame, 1.0f)); const Clip &c = *set->hum;
                    on(v.hum, double((0.68f + 0.36f * quick + 0.04f * v.load) * v.bend), c); at(c, v.hum, fine, w); out[0] += w[0] * g; out[1] += w[1] * g;
                }
                if (v.spool > 0.02f) { const Clip &c = *set->turbo; on(v.turbo, double((0.72f + 0.34f * v.spool + 0.14f * v.flame) * v.bend), c); at(c, v.turbo, fine, w); const float g = set->whine * v.spool * v.spool * (0.20f + 0.26f * v.flame); out[0] += w[0] * g; out[1] += w[1] * g; }
                if (v.flame > 0.004f) { const Clip &c = *set->fire; on(v.fire, double((0.92f + 0.10f * v.kick + 0.05f * v.turns) * v.bend), c); at(c, v.fire, fine, w); const float g = v.flame * (1.10f + 0.40f * v.kick); out[0] += w[0] * g; out[1] += w[1] * g; }
                if (v.slip > 0.01f) { const Clip &c = *set->skid; on(v.skid, double((0.86f + 0.16f * v.slip + 0.10f * std::min(v.fast / 80.0f, 1.0f)) * v.bend), c); at(c, v.skid, fine, w); const float g = std::sqrt(v.slip) * v.slip * 0.80f; out[0] += w[0] * g; out[1] += w[1] * g; }
                if (v.stop > 0.01f)
                {
                    const float quick = std::min(v.fast / 80.0f, 1.0f); const Clip &c = *set->brake; on(v.brake, double((0.70f + 0.45f * quick) * v.bend), c); at(c, v.brake, fine, w); float g = v.stop * (0.25f + 0.45f * quick); out[0] += w[0] * g; out[1] += w[1] * g;
                    const Clip &q = *common->regen; on(v.regen, double((0.30f + 1.05f * quick) * v.bend), q); at(q, v.regen, fine, w); g = v.stop * std::sqrt(quick) * 0.46f; out[0] += w[0] * g; out[1] += w[1] * g;
                }
                if (own && v.fast > 25.0f) { const float quick = std::clamp((v.fast - 25.0f) / 90.0f, 0.0f, 1.0f); const Clip &c = *common->air; on(v.air, double(0.8f + 0.6f * quick), c); at(c, v.air, false, w); const float g = quick * 0.34f; out[0] += w[0] * g; out[1] += w[1] * g; }
                bus[i * 2u] = out[0] * v.seen; bus[i * 2u + 1u] = out[1] * v.seen;
            }
            for (Shot &o : shots) if (o.clip && o.slot == n)
            {
                float w[2]; for (unsigned i = 0; i < frames; ++i) { at(*o.clip, o.at, false, w); bus[i * 2u] += w[0] * o.gain * v.seen; bus[i * 2u + 1u] += w[1] * o.gain * v.seen; o.at += double(o.rate * v.bend); if (o.at >= double(o.clip->count - 2u)) { o.clip = nullptr; break; } }
            }
            const bool dull = !own; some = true;
            for (unsigned i = 0; i < frames; ++i)
            {
                loud += (loudTo - loud) * 0.0008f; float a = bus[i * 2u], b = bus[i * 2u + 1u];
                if (dull) { v.far[0] += (a - v.far[0]) * v.cut; v.far[1] += (b - v.far[1]) * v.cut; const float mid = (v.far[0] + v.far[1]) * 0.5f; a = v.far[0] * 0.4f + mid * 0.6f; b = v.far[1] * 0.4f + mid * 0.6f; } // from afar it is one point
                stereo[i * 2u] += a * v.left * loud; stereo[i * 2u + 1u] += b * v.right * loud;
            }
        }
        if (!some) { loud = loudTo; for (Shot &o : shots) o.clip = nullptr; }
    }
}

bool srQuietCar(uint32_t car) { return srmotor::takes(car); } // where the game begins the sounds of the turbo and of the tyres (0x4B8CD0, 0x4BD4FC)
