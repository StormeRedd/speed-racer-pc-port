#include <array>
#include "sr_lobby.h"
#include "sr_online.h"
#include "sr_space.h"
#include "sr_zone.h"
#include "sr_weather.h"
#include "sr_jumps.h"
#include "sr_glass.h"
#include "sr_fall.h"
#include "sr_thunder.h"
#include "sr_crash.h"
#include "sr_records.h"
#include "sr_drops.h"
#include "sr_view.h"
#include "sr_flames.h"
#include "gs/sr_gpu.h"
#include "sr_config.h"
#include "sr_mods.h"
#include "sr_physics.h"
#include "sr_vifthread.h"
#include "runtime/ps2_memory.h"
#include "../../../../pgs/parallel-gs/gs/sr_weather_data.hpp"
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <random>
#include <string>
#include <vector>

bool srRacing();
bool srRaceShown();
bool srRaceOn();
uint32_t srRaces();
int srPlayers();

void srWhoWrites(const void *at); // sr_fall.cpp
namespace
{
    bool oldSteps() { static const bool o = std::getenv("SR_OLDSTEPS") != nullptr; return o; } // tests, to compare
    bool stands() { return srcfg::paused() && !srlobby::racing(); } // the settings are open, and the game waits for them
    using Clock = std::chrono::steady_clock;
    using Data = ParallelGS::WeatherData; using ParallelGS::kCars;
    constexpr float kDamp = 0.24f; // how wet a track gets below snow
    std::atomic<bool> g_races{false}; // a race is on, and its results are not
    std::atomic<float> g_howls{0.0f}; // the wind of a race in the snow
    std::atomic<float> g_heard{0.0f}; // for the sound: how strong the rain is
    std::atomic<uint32_t> g_splashes{0u}; // blows that threw water, and how hard the last one was
    std::atomic<float> g_splash{0.0f};
    std::atomic<uint32_t> g_crashes{0u}; // blows of metal, how hard the last one was, and what rubs along something now
    std::atomic<float> g_crash{0.0f}, g_scrape{0.0f}, g_jolt{0.0f};
    std::atomic<bool> g_white{false}; // what lies on the track is snow
    std::atomic<float> g_under{0.0f}, g_wash{0.0f}, g_fast{0.0f}; // a roof, water below the wheels, speed

    struct V { float x = 0.0f, y = 0.0f, z = 0.0f; };
    V operator+(V a, V b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
    V operator-(V a, V b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
    V operator*(V a, float k) { return {a.x * k, a.y * k, a.z * k}; }
    float dot(V a, V b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
    V cross(V a, V b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
    float length(V a) { return std::sqrt(dot(a, a)); }
    V unit(V a) { const float l = length(a); return l > 1e-6f ? a * (1.0f / l) : V{0.0f, 1.0f, 0.0f}; }
    void put(float (&out)[4], V v, float w) { out[0] = v.x; out[1] = v.y; out[2] = v.z; out[3] = w; }
    float towards(float now, float to, float step) { return now < to ? std::min(to, now + step) : std::max(to, now - step); }

    const uint8_t *g_mem = nullptr;
    std::atomic<float> g_wetness{0.0f};
    std::atomic<uint32_t> g_blown{0u}; // a car that blew up since the last picture
    uint32_t word(uint32_t a) { uint32_t v = 0u; if (a >= 0x100000u && a < 0x8000000u - 4u) std::memcpy(&v, g_mem + (a & ~3u), 4); return v; }
    float real(uint32_t a) { const uint32_t w = word(a); float v; std::memcpy(&v, &w, 4); return std::isfinite(v) ? v : 0.0f; }
    V vec(uint32_t a) { return {real(a), real(a + 4u), real(a + 8u)}; }

    // The borders of the track. The game keeps them as strips (count of points, address): pairs of points, left and right, each with how far along
    // its strip it is, from 0 to 1. A straight between two strips has none: it is drawn from the end of one to the start of the next.
    struct Pair { V left, right; float at = 0.0f; bool on = true, air = false; };
    std::vector<Pair> g_road;
    int spaceAt(int track);
    void findRoad()
    {
        g_road.clear();
        const auto good = [](V v) { return std::fabs(v.x) < 20000.0f && std::fabs(v.y) < 20000.0f && std::fabs(v.z) < 20000.0f; };
        std::vector<std::vector<Pair>> strips; std::vector<uint32_t> known;
        for (uint32_t a = 0x100000u; a < 0x7FFFFF0u; a += 4u)
        {
            uint32_t n, p; std::memcpy(&n, g_mem + a, 4);
            if (n < 6u || n > 4000u || (n & 1u)) continue;
            std::memcpy(&p, g_mem + a + 4u, 4);
            if (p < 0x100000u || (p & 15u) || p + n * 16u >= 0x8000000u || std::fabs(real(p + 12u) - real(p + 28u)) > 1e-5f || real(p + n * 16u - 4u) > 1.02f || std::find(known.begin(), known.end(), p) != known.end()) continue;
            std::vector<Pair> strip; float before = -1e-4f; bool fits = true;
            for (uint32_t k = 0; fits && k < n / 2u; ++k)
            {
                Pair one; one.left = vec(p + k * 32u); one.right = vec(p + k * 32u + 16u); const float w = real(p + k * 32u + 12u), wide = length(one.right - one.left);
                fits = good(one.left) && good(one.right) && std::fabs(real(p + k * 32u + 28u) - w) < 1e-5f && w > before && wide > 8.0f && wide < 70.0f;
                if (fits && !strip.empty()) { const float step = length((one.left + one.right) * 0.5f - (strip.back().left + strip.back().right) * 0.5f); fits = step > 4.0f && step < 45.0f; }
                before = w; strip.push_back(one);
            }
            if (fits) { strips.push_back(strip); known.push_back(p); }
        }
        const auto middle = [](const Pair &p) { return (p.left + p.right) * 0.5f; };
        // The same order for everybody: where a strip lies in memory is another place in every copy of the game.
        const auto key = [](const std::vector<Pair> &s) { return std::array<float, 6>{s.front().left.x, s.front().left.z, s.front().left.y, s.back().left.x, s.back().left.z, s.back().left.y}; };
        std::sort(strips.begin(), strips.end(), [&](const auto &a, const auto &b) { return key(a) < key(b); });
        strips.erase(std::unique(strips.begin(), strips.end(), [&](const auto &a, const auto &b) { return key(a) == key(b); }), strips.end());
        size_t left = strips.size(), now = 0; bool chain = true; float metres = 0.0f;
        std::vector<bool> used(strips.size(), false);
        const auto add = [&](Pair p)
        {
            // Every chain counts from a number of its own, so that one strip more or less somewhere else changes nothing here.
            const float step = chain ? 0.0f : length(middle(p) - middle(g_road.back())), from = std::floor(std::fabs(p.left.x * 3.7f + p.left.z * 7.3f + p.left.y * 1.9f) * 0.05f);
            p.at = chain ? (from - 500.0f * std::floor(from / 500.0f)) * 20.0f : g_road.back().at + step;
            metres += step; chain = false; g_road.push_back(p);
        };
        // From the end of one strip to the start of the next, when both point along the way between them.
        const auto bridge = [&](size_t from, size_t to)
        {
            const auto &a = strips[from], &b = strips[to]; const V gap = middle(b.front()) - middle(a.back()); const float far = length(gap);
            if (far < 1.0f) return 1; if (far > 600.0f) return 0;
            const float straight = far < 45.0f ? 0.80f : 0.985f;
            return dot(unit(gap), unit(middle(a.back()) - middle(a[a.size() - 2]))) > straight && dot(unit(gap), unit(middle(b[1]) - middle(b[0]))) > straight ? 2 : 0;
        };
        const auto cross_over = [&](size_t from, size_t to)
        {
            const Pair a = strips[from].back(), b = strips[to].front(); const float far = length(middle(b) - middle(a)); const int n = std::max(1, static_cast<int>(far / 20.0f));
            for (int k = 1; k < n; ++k) { const float t = float(k) / float(n); Pair p; p.left = a.left + (b.left - a.left) * t; p.right = a.right + (b.right - a.right) * t; p.air = far > 90.0f; add(p); }
        };
        while (left)
        {
            size_t first = strips.size();
            for (size_t k = 0; k < strips.size() && first == strips.size(); ++k) // one that no other leads to, or else any
            {
                if (used[k]) continue;
                bool led = false; for (size_t j = 0; j < strips.size() && !led; ++j) led = j != k && !used[j] && bridge(j, k) != 0;
                if (!led) first = k;
            }
            if (first == strips.size()) for (first = 0; used[first];) ++first;
            chain = true;
            for (now = first;;)
            {
                used[now] = true; --left;
                for (const Pair &p : strips[now]) add(p);
                size_t next = strips.size(); int how = 0;
                for (size_t k = 0; k < strips.size() && how == 0; ++k)
                    if (!used[k] || k == first) if ((how = bridge(now, k)) != 0) next = k;
                if (how) cross_over(now, next);
                if (!how || used[next]) { if (how) add(strips[next].front()); g_road.back().on = false; break; }
                now = next;
            }
        }
        // A strip that lies in another one (the same stretch, kept twice) goes: it took the room of what is further on, and every place had two answers.
        size_t gone = 0;
        if (spaceAt(srmods::track()) == 0)
        {
            const size_t all = g_road.size(); std::vector<bool> twice(all, false), drop(all, false); // the piece from this pair to the next; the pair
            const auto lies_in = [&](V p, V way, size_t before) {
                for (size_t j = 0; j + 1 < before; ++j)
                {
                    if (!g_road[j].on || twice[j]) continue;
                    const V a = middle(g_road[j]), b = middle(g_road[j + 1]), d = b - a, to = p - a; if (dot(to, to) > 2500.0f || std::fabs(dot(unit(d), way)) < 0.90f) continue;
                    const float t = dot(to, d) / std::max(dot(d, d), 0.01f); if (t < -0.02f || t > 1.02f) continue;
                    const V side = (g_road[j].right - g_road[j].left) * (1.0f - t) + (g_road[j + 1].right - g_road[j + 1].left) * t, off = to - d * t; const float half = length(side) * 0.5f, across = dot(off, unit(side));
                    if (std::fabs(across) < half * 0.55f && length(off - unit(side) * across) < 1.6f) return true;
                }
                return false; };
            size_t begins = 0;
            for (size_t k = 0; k + 1 < all; ++k)
            {
                if (!g_road[k].on) { begins = k + 1; continue; }
                const V a = middle(g_road[k]), b = middle(g_road[k + 1]), way = unit(b - a);
                twice[k] = begins > 0 && lies_in(a, way, begins) && lies_in(b, way, begins);
            }
            for (size_t k = 0; k < all; ++k) drop[k] = (k + 1 == all || twice[k] || !g_road[k].on) && (k == 0 || twice[k - 1] || !g_road[k - 1].on) && ((k + 1 < all && twice[k]) || (k > 0 && twice[k - 1]));
            std::vector<Pair> kept; for (size_t k = 0; k < all; ++k) { if (drop[k]) { ++gone; continue; } Pair p = g_road[k]; if (twice[k]) p.on = false; kept.push_back(p); }
            g_road.swap(kept);
        }
        if (gone) std::fprintf(stderr, "[road] %zu pairs lay in others\n", gone);
        std::fprintf(stderr, "[road] %zu strips, %zu pairs, %.0f m\n", strips.size(), g_road.size(), metres);
    }
    // Where on the track a place is: metres along it, across it; which way the track goes there.
    bool onRoad(V p, float &at, float &x, float &wide, V &way)
    {
        float best = 6.0f;
        for (size_t k = 0; k + 1 < g_road.size(); ++k)
        {
            const Pair &m = g_road[k], &n = g_road[k + 1];
            if (!m.on) continue;
            const V a = (m.left + m.right) * 0.5f, b = (n.left + n.right) * 0.5f, d = b - a, to = p - a;
            if (dot(to, to) > 1300.0f) continue;
            const float t = std::clamp(dot(to, d) / std::max(dot(d, d), 0.01f), 0.0f, 1.0f);
            const V side = (m.right - m.left) * (1.0f - t) + (n.right - n.left) * t, off = to - d * t; const float half = length(side) * 0.5f, across = dot(off, unit(side)), gap = length(off - unit(side) * std::clamp(across, -half, half)), away = off.y < 0.0f ? std::max(gap * 0.1f, gap - 0.45f * half) : gap; // a hollow road lies deep under the line between its borders
            if (best > 5.9f ? away < best : away < best - 0.6f || (away < best + 0.6f && m.at < at)) { best = away; at = m.at + (n.at - m.at) * t; x = across; wide = half; way = d; }
        }
        return best < 6.0f;
    }

    // The game's own effects of the world (Gamebryo nodes, found by their names): sparks where a car rubs along something, and what flies when cars meet.
    // The place of the node is where the game last let them out.
    struct Effect { uint32_t node = 0u, from = 0u; V was; bool hidden = false; };
    Effect g_gameSparks, g_gameHits; float g_effectsIn = 0.0f;
    void hideEffect(uint8_t *ram, Effect &e, bool yes)
    {
        if (!e.node || word(e.node) != 0x5E2DF0u || yes == e.hidden) return;
        uint8_t &flags = ram[(e.node + 0xC4u) & 0x7FFFFFFu];
        flags = yes ? flags | 1u : flags & ~1u; e.hidden = yes;
    }
    void findEffects()
    {
        const auto named = [](const char *name) -> uint32_t
        {
            const size_t n = std::strlen(name) + 1u;
            for (uint32_t a = 0x600000u; a < 0x7FFFF00u; a += 4u)
                if (word(a) == 0x5E2DF0u)
                    if (const uint32_t text = word(a + 8u); text >= 0x600000u && text < 0x7FFFF00u && std::memcmp(g_mem + text, name, n) == 0) return a;
            return 0u;
        };
        g_gameSparks = g_gameHits = {};
        g_gameSparks.node = named("sparks_node"); g_gameSparks.from = named("sparks_emitter_node");
        g_gameHits.node = named("collision_particles_node"); g_gameHits.from = named("collision_particles_emitter_node");
        std::fprintf(stderr, "[hits] sparks %x from %x, hits %x from %x\n", g_gameSparks.node, g_gameSparks.from, g_gameHits.node, g_gameHits.from);
    }

    // One race: how the weather is meant to go. Seconds count from the moment the cars leave.
    struct Plan
    {
        float begins = 1e9f, ends = 1e9f; // of the rain
        float strong = 0.8f;
        float haze = 0.0f;                // clouds that pass without raining
        bool wetFromStart = false;
        bool snow = false;                // it falls as snow
        float blue = 0.0f;                // a clear day in place of the painted sky
        V sun{0.4f, 0.7f, 0.5f};          // or the moon
        float night = 0.0f;               // a race of a track by day that is run at night
        float stars = 0.0f;               // the sky of a night in place of the painted one
        float fog = 0.0f, fogBegins = -100.0f, fogEnds = 1e9f;
        int air = 0, airThen = 0; float turns = 1e9f; // the Grand Prix Space: 0 clear, 1 dust of stars, 2 the storm of the sun, 3 the weather of the place; what comes after it, and when
    };
    struct Camera { V position, dir, up; bool valid = false; };
    // The lightnings of a race are known from its start, so that they are the same for everybody who is in it.
    struct Strike { float at = 0.0f, x = 0.0f, z = 0.0f, high = 520.0f, seed = 0.0f, strong = 1.0f, turn = 0.0f, far = 900.0f; bool across = false, ahead = false; int strokes = 1; float when[3] = {}, hard[3] = {}; };

    struct State
    {
        std::mt19937 dice{std::random_device{}()};
        Plan plan;
        std::string mode;
        float hurry = 0.0f; // seconds left in which the sky follows a choice made while playing
        bool racing = false, left = false;
        uint32_t races = 0u, same = 0u; // the race this sky is of
        float race = 0.0f, time = 0.0f;
        float snow = 0.0f, lies = 0.0f, driftX = 0.0f, driftY = 0.0f, driftZ = 0.0f, blows = 0.0f, heaps = 0.0f, sought = 0.0f; // how much of what falls is snow, how much of it lies, where the wind took it
        float cover = 0.0f, rain = 0.0f, wet = 0.0f, pools = 0.0f, flash = 0.0f, sinceFlash = 1000.0f;
        std::vector<Strike> strikes; size_t next = 0; // still to come: from next on
        Strike strike; float line = 0.0f, branches = 0.0f, reach = 0.0f; // the last one: how bright its line and its branches are, how far down it is
        float air[4] = {}; // how much there is of each of them now
        float blue = 0.0f, night = 0.0f, stars = 0.0f, fog = 0.0f, cloudX = 0.0f, cloudZ = 0.0f, windTurn = 0.0f, windFast = 3.0f, pace = 1.0f / 120.0f;
        V cars[kCars];
        std::vector<std::pair<float, float>> passed[kCars]; // along and across the track
        float slid[kCars] = {}, soaks[kCars] = {}, runsDown[kCars] = {}, runsOver[kCars] = {}; V leans[kCars]; // ... how much has gathered on it, how far that has run down its sides and over its top; which way down is for it
        V was[kCars]; // how each car was going
        float hitAt[kCars][4] = {}, hitGo[kCars][4] = {}, hitWay[kCars][4] = {}, hitLast[kCars] = {}, lens = 0.0f;
        struct Struck { V at, go, from; float when = -100.0f, hard = 0.0f, tag = 0.0f; } struck[12]; // blows of metal, one after the other
        struct Rift { float x = 0.0f, begun = -100.0f, ended = -100.0f, gone = 0.0f, press = 0.0f, deep = 0.0f, home = 0.0f, closed = 0.0f, burst = 99.0f, knocked = -100.0f, hard = 0.0f; uint32_t level = 0u; bool on = false; } rift[kCars]; // the fourth boost in a row, for each car
        float saidLast[kCars] = {}, saidHard[kCars] = {}, struckLast[kCars] = {}, struckHard[kCars] = {}, rubs[kCars] = {}; V rubsFrom[kCars]; // where it touches, from the middle of the car
         int struckNext = 0, struckNumber = 0;
        int still = 0;
        V blastAt[4], blastGo[4];
        float blastAge[4] = {-1.0f, -1.0f, -1.0f, -1.0f}, blastSeed[4] = {};
        int blastNext = 0;
        float number = 0.0f, under = 0.0f; // of the race; a roof over the player
        bool inside = false; // the whole track is below one roof: the rain stays outside
        Camera before[2];
        V pull[2], went[2]; // how each camera is pushed about, for what lies on its lens
        V speed[2], rides[2]; float slip[2] = {1.0f, 1.0f}; // how far the rain has come along with each camera; how much of its speed is seen in the drops
        Clock::time_point last = Clock::now();
        float roll(float a, float b) { return std::uniform_real_distribution<float>(a, b)(dice); }
    } g;

    // What suits each track: how often it is run at night, and how often under a blue sky; the painted one has the rest.
    struct Place { bool dark; float night, blue; };
    Place placeOf(int track)
    {
        switch (track)
        {
        case 1: return {true, 0.45f, 0.0f};    // Thunderhead, a town at night already: now and then with stars above it
        case 2: return {false, 0.24f, 0.46f};  // Onuris, the desert
        case 3: return {false, 0.24f, 0.62f};  // Fuji, by the sea
        case 4: return {false, 0.34f, 0.30f};  // Aurora, below a dome of glass
        case 5: return {true, 0.45f, 0.0f};    // Grand Prix, a town in the evening
        case 6: return {false, 0.26f, 0.34f};  // Skorost
        default: return {false, 0.22f, 0.52f};
        }
    }
    // The four places of the Grand Prix Space: 1 the belt of stones, 2 the world of ice, 3 the temple of the sun, 4 the black hole.
    int spaceAt(int track) { return track >= 7 && track <= 10 ? track - 6 : 0; }
    bool isDry(const std::string &mode) { return mode == "sol" || mode == "nublado" || mode == "noite" || mode == "neblina" || mode == "nunca"; }
    bool isSnow(const std::string &mode) { return mode == "neve" || mode == "noiteneve" || mode == "nevasca"; }
    // How often what falls there is snow: never in the desert, most of all among the mountains.
    float snowAt(int track) { return track == 2 || track == 4 ? 0.0f : track == 6 ? 0.55f : track == 3 ? 0.40f : 0.30f; }
    bool isWet(const std::string &mode) { return mode == "sempre" || mode == "neblinachuva" || mode == "noitechuva" || isSnow(mode); }
    // What a choice of the launcher asks of the light and of the fog.
    void lightOf(const std::string &mode, float sort)
    {
        const Place place = placeOf(srmods::track());
        g.plan.blue = g.plan.night = g.plan.stars = 0.0f;
        const bool night = mode == "noite" || mode == "noitechuva" || mode == "noiteneve" || (mode == "auto" && sort < place.night); // who asks for clouds or rain has the night as a choice of its own
        if (night)
        {
            g.plan.night = place.dark ? 0.38f : 1.0f;
            g.plan.blue = g.plan.stars = 1.0f;
        }
        else if (mode == "sol")
            g.plan.blue = 1.0f;
        else if (mode != "nunca" && sort < place.night + place.blue)
            g.plan.blue = 1.0f;
        g.plan.fog = 0.0f, g.plan.fogBegins = -100.0f, g.plan.fogEnds = 1e9f;
        if (mode == "neblina" || mode == "neblinachuva")
            g.plan.fog = mode == "neblina" ? 1.0f : 0.72f;
        else if (mode == "nevasca")
            g.plan.fog = 0.62f;
    }

    void planStrikes(uint32_t seed)
    {
        std::mt19937 dice(seed);
        const auto any = [&](float a, float b) { return a + (b - a) * (float(dice() & 0xFFFFFFu) / 16777216.0f); };
        static const char *const often = std::getenv("SR_STORM"); // tests: a lightning every so many seconds
        const float storm = std::clamp((g.plan.strong - 0.62f) / 0.38f, 0.0f, 1.0f);
        g.strikes.clear(); g.next = 0;
        for (float at = any(5.0f, 14.0f); at < 1500.0f && g.strikes.size() < 400u;)
        {
            Strike k; k.at = at;
            k.turn = any(0.0f, 6.283f); k.far = 280.0f + 2100.0f * std::pow(any(0.0f, 1.0f), 1.25f);
            k.x = std::cos(k.turn) * k.far; k.z = std::sin(k.turn) * k.far;
            k.high = any(430.0f, 620.0f); k.seed = any(1.0f, 99.0f); k.strong = any(0.65f, 1.0f);
            k.across = any(0.0f, 1.0f) < 0.22f; k.ahead = any(0.0f, 1.0f) < 0.65f;
            const float many = any(0.0f, 1.0f); k.strokes = many < 0.35f ? 1 : many < 0.75f ? 2 : 3; // never more than three: hard on the eyes
            float when = 0.0f; for (int i = 0; i < 3; ++i) { k.when[i] = when; k.hard[i] = i ? any(0.45f, 0.85f) : 1.0f; when += any(0.11f, 0.24f); }
            g.strikes.push_back(k);
            at += often ? static_cast<float>(std::atof(often)) : (27.0f - 15.0f * storm) * any(0.55f, 1.5f) * (sronline::dice() ? 0.72f : 1.0f); // with others they fall anywhere around the track, not only where one looks
        }
    }
    // Its light, and its sound on the way: every computer sees and hears it from where its own player is.
    void strike(const Strike &k)
    {
        g.strike = k; g.sinceFlash = 0.0f;
        const Camera &me = g.before[0];
        static const bool test = std::getenv("SR_BOLTAHEAD") != nullptr;
        if ((k.ahead && !sronline::dice()) || test) // alone: most of them where the player looks
        {
            const float way = std::atan2(me.dir.z, me.dir.x) + (k.turn / 6.283f - 0.5f) * (test ? 0.5f : 1.15f);
            g.strike.x = me.position.x + std::cos(way) * k.far; g.strike.z = me.position.z + std::sin(way) * k.far;
        }
        const V to = V{g.strike.x, 0.0f, g.strike.z} - V{me.position.x, 0.0f, me.position.z};
        srthunder::Strike heard; heard.distance = length(to); heard.side = std::clamp(dot(unit(to), unit(cross(me.dir, me.up))), -1.0f, 1.0f);
        heard.seed = k.seed; heard.strong = k.strong; heard.across = k.across; heard.strokes = k.strokes;
        std::copy(std::begin(k.when), std::end(k.when), heard.at); std::copy(std::begin(k.hard), std::end(k.hard), heard.hard);
        srthunder::strike(heard);
        static const bool told = std::getenv("SR_STORM") != nullptr || std::getenv("SR_RAINTIME") != nullptr;
        if (told)
            std::fprintf(stderr, "[weather] lightning %zu at %.3f s, clock %.3f: x %.1f z %.1f, %s, %d strokes, %.0f m from me at %.0f %.0f\n", g.next, k.at, sronline::since(), g.strike.x, g.strike.z, k.across ? "in the clouds" : "to the ground", k.strokes, heard.distance, me.position.x, me.position.z);
    }

    void newRace(const std::string &mode)
    {
        g.plan = {};
        if (const uint32_t same = sronline::dice()) // with others: the same sky for all
        {
            g.dice.seed(same); g.time = 0.0f;
            for (float &h : g.hitLast) h = -100.0f;
        }
        g.number += 1.0f;
        g.race = 0.0f;
        g.left = false;
        if (const char *text = std::getenv("SR_SAMEWEATHER")) // tests: every race draws the same weather
            g.dice.seed(static_cast<unsigned>(std::atoi(text))), g.time = 0.0f;
        g.still = 0;
        g.windTurn = g.roll(0.0f, 6.283f);
        g.windFast = g.roll(1.5f, 5.0f);
        g.plan.strong = g.roll(0.55f, 1.0f);
        g.cloudX = g.roll(0.0f, 50.0f);
        g.lens = 0.0f; srglass::clear(); for (V &p : g.pull) p = {};
        for (auto &h : g.hitAt) h[3] = -100.0f;
        for (auto &s : g.struck) s.when = -100.0f;
        for (float &s : g.struckLast) s = -100.0f;
        for (auto &r : g.rift) r = {};
        for (float &s : g.saidLast) s = -100.0f;
        for (float &r : g.rubs) r = 0.0f;
        g_effectsIn = 1.0f; g_gameSparks = g_gameHits = {};
        g.cloudZ = g.roll(0.0f, 50.0f);
        const float luck = g.roll(0.0f, 1.0f), turn = g.roll(0.0f, 6.283f), high = g.roll(0.48f, 0.95f);
        g.plan.sun = {std::cos(turn) * std::cos(high), std::sin(high), std::sin(turn) * std::cos(high)};
        // The painted sky of a track is part of it: it stays now and then, and always where the track is lit for the night.
        lightOf(mode, g.roll(0.0f, 1.0f));
        if (isWet(mode))
        {
            g.plan.begins = -100.0f;
            g.plan.wetFromStart = true;
        }
        else if (mode == "nublado")
            g.plan.haze = g.roll(0.82f, 1.0f);
        else if (mode == "neblina")
            g.plan.haze = g.roll(-0.2f, 0.6f);
        else if (isDry(mode))
            g.plan.haze = mode == "nunca" ? 0.0f : g.roll(-0.3f, 0.10f);
        else if (luck < 0.28f) // a dry race, now and then with some clouds
            g.plan.haze = g.roll(-0.3f, 0.30f);
        else if (luck < 0.42f)
            g.plan.haze = g.roll(0.82f, 1.0f);
        else if (luck < 0.60f) // the race begins in the rain
        {
            g.plan.begins = -100.0f;
            g.plan.wetFromStart = true;
        }
        else // it comes little by little in the middle, and then stays
        {
            g.plan.begins = g.roll(28.0f, 75.0f);
        }
        if (mode == "auto" && g.roll(0.0f, 1.0f) < 0.30f)
        {
            // Fog: there from the start and lifting later, or creeping in; it is thinner when it rains too.
            g.plan.fog = g.roll(0.55f, 1.0f) * (g.plan.begins < 1000.0f ? 0.75f : 1.0f);
            if (g.roll(0.0f, 1.0f) < 0.6f)
                g.plan.fogEnds = g.roll(40.0f, 140.0f);
            else
                g.plan.fogBegins = g.roll(15.0f, 60.0f);
        }
        const float white = g.roll(0.0f, 1.0f), gale = g.roll(9.0f, 13.0f);
        g.plan.snow = isSnow(mode) || (mode == "auto" && g.plan.begins < 1000.0f && white < snowAt(srmods::track()));
        if (const char *text = std::getenv("SR_SNOW")) // tests: 1 snow, 2 a snowstorm, 0 none
            g.plan.snow = std::atoi(text) > 0, g.windFast = std::atoi(text) > 1 ? gale : g.windFast;
        if (mode == "nevasca")
            g.windFast = gale, g.plan.strong = 1.0f;
        else if (g.plan.snow)
            g.plan.strong = std::max(g.plan.strong, 0.62f), g.windFast *= 0.8f;
        if (const int place = spaceAt(srmods::track())) // out there: no clouds, no rain, no night; a sky and a sun of its own
        {
            static const V suns[] = {{}, {-0.42f, 0.86f, -0.40f}, {0.62f, 0.50f, -0.50f}, {-0.45f, 0.50f, -0.55f}, {0.30f, 0.72f, 0.30f}};
            const V &at = suns[place]; const float l = std::sqrt(at.x * at.x + at.y * at.y + at.z * at.z);
            g.plan.sun = {at.x / l, at.y / l, at.z / l};
            g.plan.begins = 1000000.0f, g.plan.ends = 1000001.0f, g.plan.wetFromStart = g.plan.snow = false;
            g.plan.haze = g.plan.fog = g.plan.night = g.plan.stars = 0.0f, g.plan.blue = 1.0f;
            const float which = g.roll(0.0f, 1.0f), later = g.roll(0.0f, 1.0f), when = g.roll(45.0f, 130.0f), other = g.roll(0.0f, 1.0f);
            const auto draw = [](float x) { return x < 0.20f ? 0 : x < 0.42f ? 1 : x < 0.62f ? 2 : 3; };
            const int asked = mode == "limpo" ? 0 : mode == "poeira" ? 1 : mode == "solar" ? 2 : mode == "proprio" ? 3 : -1;
            g.plan.air = g.plan.airThen = asked >= 0 ? asked : draw(which);
            if (asked < 0 && later < 0.55f) g.plan.airThen = (g.plan.air + 1 + int(other * 2.999f)) % 4, g.plan.turns = when;
            if (const char *text = std::getenv("SR_AIR")) g.plan.air = g.plan.airThen = std::atoi(text) & 3; // tests
            for (int i = 0; i < 4; ++i) g.air[i] = i == g.plan.air ? 1.0f : 0.0f;
            std::fprintf(stderr, "[weather] out there: %d, then %d at %.0f s\n", g.plan.air, g.plan.airThen, g.plan.turns);
        }
        static const char *forced = std::getenv("SR_SUN"); // tests: "blue,way,height" (the last two in degrees)
        if (forced)
        {
            float way = 40.0f, up = 38.0f;
            std::sscanf(forced, "%f,%f,%f", &g.plan.blue, &way, &up);
            way *= 0.0174533f, up *= 0.0174533f;
            g.plan.sun = {std::cos(way) * std::cos(up), std::sin(up), std::sin(way) * std::cos(up)};
        }
        if (const char *text = std::getenv("SR_NIGHT"))
            g.plan.night = static_cast<float>(std::atof(text)), g.plan.stars = g.plan.night > 0.0f ? 1.0f : 0.0f;
        if (const char *text = std::getenv("SR_HAZE")) // tests: how many clouds a dry day has
            g.plan.haze = static_cast<float>(std::atof(text));
        if (const char *text = std::getenv("SR_FOG"))
            g.plan.fog = static_cast<float>(std::atof(text));
        g.blue = g.plan.blue;
        g.night = g.plan.night;
        g.stars = g.plan.stars;
        g.fog = g.plan.fogBegins < 0.0f ? g.plan.fog : 0.0f;
        if (const char *text = std::getenv("SR_RAINPLAN")) // tests: "begins,ends,strong"
            std::sscanf(text, "%f,%f,%f", &g.plan.begins, &g.plan.ends, &g.plan.strong), g.plan.wetFromStart = g.plan.begins < 0.0f;
        if (spaceAt(srmods::track())) // whoever asks for it, a test too: out there no water falls, lies on the road or runs over the glass
            g.plan.begins = 1000000.0f, g.plan.ends = 1000001.0f, g.plan.wetFromStart = g.plan.snow = false, g.plan.haze = g.plan.fog = g.plan.night = g.plan.stars = 0.0f;
        const float full = g.plan.wetFromStart ? 1.0f : 0.0f;
        g.cover = std::max(std::max(full, std::clamp(g.plan.haze, 0.0f, 1.0f)), g.fog > 0.0f ? 0.55f + 0.42f * g.plan.fog : 0.0f);
        g.inside = srmods::track() == 4; // Aurora, below its dome
        g.rain = full * g.plan.strong;
        g.snow = g.plan.snow ? 1.0f : 0.0f;
        g.sought = 0.0f; g_road.clear();
        g.heaps = std::floor(gale * 200.0f); // where they are: the same for everybody in this race, others in the next one
        g.lies = g.plan.snow && !g.inside ? full * 0.80f : 0.0f;
        g.wet = g.inside ? 0.0f : g.plan.snow ? full * kDamp : full;
        g.pools = g.plan.snow ? 0.0f : g.wet * 0.8f;
        g.under = g.inside ? 1.0f : 0.0f;
        g.flash = 0.0f;
        g.sinceFlash = 1000.0f;
        g.line = g.branches = 0.0f;
        planStrikes(sronline::dice() ? sronline::dice() ^ 0x5A17C3u : uint32_t(g.dice()));
        if (g.plan.snow) std::fprintf(stderr, "[weather] it falls as snow, heaps %.0f, wind %.1f to %.2f\n", g.heaps, g.windFast, g.windTurn);
        std::fprintf(stderr, "[weather] rain from %.0f s to %.0f s of the race, strength %.2f, clouds %.2f, real sky %.0f night %.2f stars %.0f fog %.2f from %.0f to %.0f track %d\n", g.plan.begins, g.plan.ends, g.plan.strong, g.plan.haze, g.plan.blue, g.plan.night, g.plan.stars, g.plan.fog, g.plan.fogBegins, g.plan.fogEnds, srmods::track());
    }

    void go(float dt, bool late = false) // late: what I was not there for
    {
        g.time += dt;
        if (g.left)
            g.race += dt;
        g.hurry = std::max(0.0f, g.hurry - dt);
        for (int i = 0; i < 4; ++i) g.air[i] = towards(g.air[i], i == (g.race >= g.plan.turns ? g.plan.airThen : g.plan.air) ? 1.0f : 0.0f, dt / 9.0f);
        static const float often4 = std::getenv("SR_TOUR") ? 40.0f : 4.0f;
        const float quick = g.hurry > 0.0f ? dt * often4 : dt;
        // Clouds come some time before the first drops, and go after the last ones.
        const bool raining = g.race >= g.plan.begins && g.race < g.plan.ends;
        const bool clouding = g.race >= g.plan.begins - 26.0f && g.race < g.plan.ends;
        // Fog comes with a closed sky, and the sky opens after it has gone.
        const bool foggy = g.plan.fog > 0.0f && g.race > g.plan.fogBegins - 14.0f && g.race < g.plan.fogEnds + 14.0f;
        const float cover = clouding ? 1.0f : std::max(std::clamp(g.plan.haze, 0.0f, 1.0f), foggy ? 0.55f + 0.42f * g.plan.fog : 0.0f);
        g.cover = towards(g.cover, cover, quick / (cover > g.cover ? 24.0f : 30.0f));
        const bool shared = sronline::dice() != 0u; const float clock = shared ? g.race : g.time; // with others: the time of the race, the same for all
        const float gust = 0.86f + 0.14f * std::sin(clock * 0.37f) * std::sin(clock * 0.23f + 1.0f);
        // Rain and snow never fall together: the one stops before the other begins.
        if (g.rain < 0.004f) g.snow = g.plan.snow ? 1.0f : 0.0f;
        const bool other = g.plan.snow != (g.snow > 0.5f);
        g.rain = towards(g.rain, raining && !other && g.cover > 0.8f ? g.plan.strong * gust : 0.0f, quick / (other ? 5.0f : g.rain < 0.25f ? 26.0f : 14.0f)); // a few drops first;
        g.blue = towards(g.blue, g.plan.blue, dt / 4.0f);
        g.night = towards(g.night, g.plan.night, dt / 6.0f);
        g.stars = towards(g.stars, g.plan.stars, dt / 5.0f);
        g.fog = towards(g.fog, g.race > g.plan.fogBegins && g.race < g.plan.fogEnds ? g.plan.fog : 0.0f, quick / 32.0f);
        const bool white = g.snow > 0.5f;
        // Snow comes to lie little by little, and melts slowly; rain takes it away much faster.
        g.lies = std::clamp(g.lies + (g.rain > 0.03f ? white ? quick * g.rain / 70.0f : -dt * g.rain / 14.0f : -dt / 120.0f), 0.0f, 1.0f);
        g.wet = std::clamp(g.wet + (g.rain > 0.03f && !(white && g.wet > kDamp) ? dt * g.rain / 8.0f : -dt / 45.0f), 0.0f, white ? std::max(kDamp, g.wet) : 1.0f);
        const float hard = g.windFast * (0.75f + 0.45f * std::sin(clock * 0.31f) * std::sin(clock * 0.17f + 2.0f));
        g.blows = hard;
        g.driftX = std::fmod(g.driftX + dt * std::cos(g.windTurn) * hard, 4160.0f); // of 13, 32 and 80 m: it starts again without a jump
        g.driftZ = std::fmod(g.driftZ + dt * std::sin(g.windTurn) * hard, 4160.0f);
        g.driftY = std::fmod(g.driftY + dt * 1.35f, 83200.0f);
        g.pools = std::clamp(g.pools + (g.rain > 0.15f && !white ? dt * g.rain / 24.0f : -dt / 55.0f), 0.0f, 0.55f + 0.45f * g.plan.strong);
        if (spaceAt(srmods::track())) g.rain = g.wet = g.pools = g.lies = g.snow = g.cover = g.fog = 0.0f;
        const float drifts = shared && !g.left ? 0.0f : dt * 0.012f * (1.0f + g.cover); // (while the others are waited for the clouds stand)
        g.cloudX += std::cos(g.windTurn) * drifts;
        g.cloudZ += std::sin(g.windTurn) * drifts;
        g.sinceFlash += dt;
        if (g.inside) g.wet = g.pools = g.lies = 0.0f;
        const bool storming = !g.plan.snow && g.race > g.plan.begins + 9.0f && g.race < g.plan.ends && (g.plan.strong > 0.62f || std::getenv("SR_STORM"));
        for (; g.next < g.strikes.size() && g.strikes[g.next].at <= g.race; ++g.next)
            if (storming && !late && g.race - g.strikes[g.next].at < 0.6f)
                strike(g.strikes[g.next]);
        // First its way is felt out, faint, from the clouds down; then the line is there, and beats again through the same way.
        constexpr float kFeels = 0.055f;
        g.flash = g.line = g.branches = 0.0f; g.reach = 1.0f;
        static const char *const held = std::getenv("SR_BOLTHOLD"); // tests: every lightning stays as it is after so many seconds
        if (held)
            g.sinceFlash = std::min(g.sinceFlash, static_cast<float>(std::atof(held)));
        if (g.sinceFlash < 1.6f)
        {
            const float t = g.sinceFlash - kFeels; const Strike &k = g.strike; const Camera &me = g.before[0];
            const float far = length(V{k.x, 0.0f, k.z} - V{me.position.x, 0.0f, me.position.z}), near = std::clamp(std::pow(800.0f / std::max(far, 100.0f), 0.55f), 0.42f, 1.25f) * k.strong;
            if (t < 0.0f)
                g.reach = std::max(0.02f, g.sinceFlash / kFeels), g.line = 0.10f, g.branches = 0.26f;
            else
                for (int i = 0; i < k.strokes; ++i)
                    if (const float a = t - k.when[i]; a >= 0.0f)
                    {
                        g.flash += 0.50f * near * k.hard[i] * (0.80f * std::exp(-a / 0.060f) + 0.20f * std::exp(-a / 0.24f));
                        g.line += k.hard[i] * (std::exp(-a / 0.062f) + 0.10f * std::exp(-a / 0.20f));
                        if (i == 0) g.branches = std::exp(-a / 0.075f);
                    }
            g.flash = std::min(g.flash, 0.85f);
            if (g.inside)
                g.flash *= 0.24f, g.line = g.branches = 0.0f; // below a dome only a little of it comes in, through the panes
        }
        g.lens = std::max(0.0f, g.lens - dt / 1.6f);
    }

    void send(const Data *data)
    {
        if (static const char *const to = std::getenv("SR_DUMPLIGHT"); to && data && g.race > 8.0f) // tests: all the numbers of the light, once, eight seconds into the race
        {
            static bool done = false;
            if (!done) if (FILE *f = std::fopen(to, "wb")) { done = true; std::fwrite(data, sizeof(*data), 1, f); std::fclose(f); }
        }
        const uint8_t *from = reinterpret_cast<const uint8_t *>(data);
        if (!srvif::on())
        {
            srgpu::weather(data, data ? sizeof(*data) : 0u);
            return;
        }
        srvif::Job job;
        job.kind = srvif::Job::Kind::Weather;
        job.data = srvif::buffer();
        job.data.assign(from, from + (data ? sizeof(*data) : 0u));
        srvif::post(std::move(job));
    }

    // The cameras of the players. What turns them (SRVehicleCameraUpdater, one in the whole game) keeps a list with one for each
    // player. It stands somewhere else in the memory in every look and language, so it is looked for by what it is, once a race,
    // and asked at every picture whether it still is that. (Until 27/12 the camera was taken from a place that was right only by
    // luck: with other menus or another language the weather was missing on that computer alone.)
    uint32_t g_turner = 0; int g_seek = 0; // where it stands; pictures until it is looked for again
    uint32_t cameras(uint32_t turner, uint32_t (&at)[2])
    {
        if (!turner || word(turner) != 0x5E71F0u) return 0u;
        const uint32_t count = word(turner + 0x10u); uint32_t n = 0;
        if (count < 1u || count > 2u) return 0u;
        for (uint32_t node = word(turner + 0x18u); node && n < count; node = word(node + 4u))
        {
            const uint32_t one = word(node + 0xCu);
            if ((n == 0u && word(node + 8u) != turner + 0x18u) || word(one) != 0x5E1F60u || real(one + 0x120u) < 0.3f || real(one + 0x124u) < 1000.0f) return 0u; // its list, a camera, how high the picture is for its width, how far one sees
            at[n++] = one;
        }
        return n == count ? n : 0u;
    }
    uint32_t cameras(uint32_t (&at)[2])
    {
        if (const uint32_t n = cameras(g_turner, at)) return n;
        g_turner = 0;
        if (g_seek-- > 0) return 0u;
        g_seek = 12;
        const uint32_t used = word(word(0x5ED744u) + 4u), last = word(used + 0x14u); // the camera the game drew with last: of two that fit, the one that has it
        for (uint32_t a = 0x680000u; a < 0x7FFFF00u; a += 4u)
            if (uint32_t two[2] = {}; word(a) == 0x5E71F0u)
                if (const uint32_t n = cameras(a, two); n && (!g_turner || two[0] == last || (n > 1u && two[1] == last))) g_turner = a;
        const uint32_t n = cameras(g_turner, at);
        static int missed = 0; missed = n ? 0 : missed + 1;
        static const bool tells = std::getenv("SR_TELLWEATHER") != nullptr;
        if (tells && missed == 20) for (uint32_t a = 0x680000u; a < 0x7FFFF00u; a += 4u) if (word(a) == 0x5E71F0u) for (uint32_t node = word(a + 0x18u), k = 0; node && k < 3u; node = word(node + 4u), ++k) std::fprintf(stderr, "[weather] at %x: %u in the list, one at %x: %x %x %x %x, kind %x, %.2f %.0f\n", a, word(a + 0x10u), node, word(node), word(node + 4u), word(node + 8u), word(node + 12u), word(word(node + 12u)), real(word(node + 12u) + 0x120u), real(word(node + 12u) + 0x124u));
        if (n || missed == 20) std::fprintf(stderr, n ? "[weather] %u cameras, turned by %x\n" : "[weather] NO CAMERA: no weather can be drawn\n", n, g_turner);
        return n;
    }

    V g_saidEye{}; // tests
    bool camera(uint32_t at, Data::View &out, int which, float dt)
    {
        if (word(at) != 0x5E1F60u)
            return false;
        Camera now;
        now.position = vec(at + 0x60u);
        now.dir = unit(vec(at + 0x70u));
        now.up = unit(vec(at + 0x80u));
        now.valid = true;
        const Camera was = g.before[which].valid ? g.before[which] : now;
        g.before[which] = now;
        // Tests: a photo by itself wherever the road is turned over.
        if (static const char *const turnedOver = std::getenv("SR_TURNEDSHOT"), *const ask = std::getenv("SR_SHOTASK"); turnedOver && ask && which == 0 && g.race > 1.0f)
        {
            static float last = -9.0f; static int n = 0;
            if (now.up.y < 0.35f && std::fabs(g.race - last) > (now.up.y < -0.3f ? 0.45f : 0.9f) && n < 40)
            {
                last = g.race;
                std::fprintf(stderr, "[turned] photo %d at %.1f s: up %.2f %.2f %.2f, look %.2f %.2f %.2f, rain %.2f\n", ++n, g.race, now.up.x, now.up.y, now.up.z, now.dir.x, now.dir.y, now.dir.z, g.wet);
                if (std::FILE *f = std::fopen(ask, "wb")) { std::fprintf(f, "%s_%d.png", turnedOver, n); std::fclose(f); }
            }
        }
        // The next picture is drawn from a little further on.
        const V moved = now.position - was.position, turned = now.dir - was.dir, leaned = now.up - was.up;
        // How far it may go in one picture depends on how long the picture took. (Six metres for the camera and three for a car were fixed numbers: with 30 pictures a second a fast car goes
        // five or more, its place was then no longer guessed while the camera's still was, and its shade, its paint and the snow around it stood beside it and flickered.)
        const bool jump = length(moved) > std::max(6.0f, oldSteps() ? 0.0f : 330.0f * dt) || length(turned) > std::max(0.2f, oldSteps() ? 0.0f : 9.0f * dt) || length(leaned) > std::max(0.2f, oldSteps() ? 0.0f : 9.0f * dt);
        const V speed = jump ? V{} : moved * (1.0f / std::max(dt, 1e-3f));
        g.speed[which] = jump ? V{} : g.speed[which] + (speed - g.speed[which]) * 0.25f;
        const bool there = !oldSteps() || jump; // it is seen from exactly where the camera stands now (see lead() in sr_flames.cpp)
        const V position = there ? now.position : now.position + moved, dir = unit(there ? now.dir : now.dir + turned), up0 = there ? now.up : now.up + leaned;
        const V right = unit(cross(dir, up0)), up = cross(right, dir);
        if (static const bool tell = std::getenv("SR_GUESS") != nullptr; tell && which == 0) // tests: how far from where it was drawn did we think the picture was seen from
        {
            static V said{}, saidDir{}; static float sum = 0.0f, worst = 0.0f, go = 0.0f; static int n = 0, bad = 0;
            const float off = length(said - now.position); if (off < 30.0f) { sum += off; worst = std::max(worst, off); go += length(moved); ++n; bad += off > 0.5f; }
            if (n >= 100) { std::fprintf(stderr, "[guess] %d pictures: off by %.2f m, worst %.2f, more than half a metre %d times; it goes %.2f m a picture, %.1f ms\n", n, sum / n, worst, bad, go / n, dt * 1000.0f); sum = worst = go = 0.0f; n = bad = 0; }
            said = position; saidDir = dir; g_saidEye = position;
        }
        put(out.position, position, 1.0f);
        put(out.right, right, 0.0f);
        put(out.up, up, 0.0f);
        static float gone[2] = {}; if (!jump) gone[which & 1] += length(moved); if (g.race < 1.0f) gone[which & 1] = 0.0f; // how far it has come
        put(out.dir, dir, gone[which & 1]);
        for (uint32_t i = 0; i < 4u; ++i)
            out.frustum[i] = real(at + 0x110u + i * 4u);
        out.port[0] = real(at + 0x134u);
        out.port[2] = real(at + 0x138u);
        out.port[1] = 1.0f - real(at + 0x13Cu);
        out.port[3] = 1.0f - real(at + 0x140u);
        put(out.speed, g.speed[which], g.under); // and how closed the place is
        // At 350 km/h every drop would fly out of the middle of the picture, and nothing would be seen to fall. The rain comes along
        // for a part of the way: the drops go by as they do at a hundred, however fast it is.
        {
            static const char *const often = std::getenv("SR_SLIP"); // tests
            // (No more than a dozen metres each second, so that everywhere, also on a wall or below the top of a loop, it is seen to fall from the sky and not along the track.)
            const float slip = 1.0f / (1.0f + length(g.speed[which]) / (often ? static_cast<float>(std::atof(often)) : 11.0f)); V &r = g.rides[which];
            g.slip[which] = slip;
            if (!jump) r = r + (now.position - was.position) * (1.0f - slip);
            r = {std::fmod(r.x, 4160.0f), std::fmod(r.y, 4160.0f), std::fmod(r.z, 4160.0f)}; // of 13, 32 and 80 m, like the wind
        }
        return out.frustum[1] > out.frustum[0] && out.frustum[2] > out.frustum[3] && out.port[2] > out.port[0] && out.port[3] > out.port[1];
    }
}

namespace { struct Down { std::atomic<uint32_t> car{0u}; std::atomic<float> hard{0.0f}; } g_down[8]; float landed(uint32_t car) { for (Down &d : g_down) if (d.car.load(std::memory_order_acquire) == car) { const float h = d.hard.load(std::memory_order_relaxed); d.car.store(0u, std::memory_order_release); return h; } return 0.0f; } }
namespace srweather
{
    std::mutex g_tagLock; Tag g_tags[8]; int g_tagCount = 0;
    void lands(uint32_t car, float hard) { for (Down &d : g_down) { uint32_t none = 0u; if (d.car.load(std::memory_order_acquire) == car) return; if (d.car.compare_exchange_strong(none, 1u)) { d.hard.store(hard, std::memory_order_relaxed); d.car.store(car, std::memory_order_release); return; } } }
float raceClock() { return g.race; }
    bool lookNow(float (&p)[9]) { uint32_t at[2] = {}; if (!cameras(g_turner, at)) return false; for (uint32_t k = 0; k < 9u; ++k) p[k] = real(at[0] + 0x60u + 16u * (k / 3u) + 4u * (k % 3u)); return true; } // tests: where it stands, where it looks, its up
    bool eyeNow(float (&p)[3]) { uint32_t at[2] = {}; if (!cameras(g_turner, at)) return false; for (uint32_t k = 0; k < 3u; ++k) p[k] = real(at[0] + 0x60u + 4u * k); return true; } // tests
    int tags(Tag (&all)[8]) { std::lock_guard<std::mutex> hold(g_tagLock); std::copy(std::begin(g_tags), std::end(g_tags), std::begin(all)); return g_tagCount; }

    // Rain is a great many small drops, not a hiss: each is a short grain of noise, dull where it falls on asphalt, and the
    // near ones ring for a moment. Below them only a low murmur stays the same all the time. It makes room for the game: the
    // louder the engine and the music are, the softer it gets. Thunder comes some time after its light: a crack when it is
    // near, then many blows one over the other that lose their high part as they roll away.
    static std::atomic<int> g_taste{0};
    void taste(int what) { g_taste.store(what, std::memory_order_relaxed); }
    bool heard() { return (g_races.load(std::memory_order_relaxed) && srRaceOn()) || g_taste.load(std::memory_order_relaxed) != 0; }

    void sound(float *stereo, unsigned frames)
    {
        const int tries = g_taste.load(std::memory_order_relaxed);
        const bool still = tries == 0 && srcfg::paused() && !srlobby::racing(); // nobody tells the wheels and the rain that the game stands still
        constexpr float rate = 48000.0f;
        static uint32_t dice = 0x2545F491u;
        static float level = 0.0f, under = 0.0f, wash = 0.0f, pitch = 0.0f;
        static float soft[2] = {}, low[2] = {}, high[2] = {}, mid[2] = {}, deep[2] = {}, deeper[2] = {}, road[2] = {}, road2[2] = {}, swell[3] = {};
        static float falls1[2] = {}, falls2[2] = {}, muffled[2] = {}, grain[2] = {}, fine[2] = {}, dull[2] = {}, bed[2] = {}, bed2[2] = {}, engine = 0.0f, rainAt = 1.0f, snowAt2 = 1.0f, white = 0.0f, soaked = 0.0f;
        const auto &set = srcfg::get();
        const float rainTo = static_cast<float>(set.rainSound) / 100.0f, snowTo = static_cast<float>(set.snowSound) / 100.0f, whiteTo = tries == 2 || (tries == 0 && g_white.load(std::memory_order_relaxed)) ? 1.0f : 0.0f, own = static_cast<float>(set.gameSound) / 100.0f; // blows are sounds of the game
        const float soakedTo = std::clamp(g_wetness.load(std::memory_order_relaxed) * 4.0f, 0.0f, 1.0f); // in the rain and in the snow the blows and the grinding belong to it, too
        static std::vector<float> rolls;
        const auto noise = [&] { dice ^= dice << 13; dice ^= dice >> 17; dice ^= dice << 5; return static_cast<float>(static_cast<int32_t>(dice)) / 2147483648.0f; };
        const auto part = [&] { return noise() * 0.5f + 0.5f; };
        const float want = tries == 1 ? 0.85f : still ? 0.0f : g_heard.load(std::memory_order_relaxed); const float roof = g_under.load(std::memory_order_relaxed);
        const float wantWash = tries == 1 ? 0.7f : tries == 2 ? 0.25f : still ? 0.0f : g_wash.load(std::memory_order_relaxed), fast = tries ? 0.9f : g_fast.load(std::memory_order_relaxed);
        static uint32_t splashes = 0u;
        static float splash = 0.0f, spray = 0.0f;
        if (const uint32_t n = g_splashes.load(std::memory_order_acquire); n != splashes)
        {
            splashes = n;
            splash = std::max(splash, g_splash.load(std::memory_order_relaxed));
        }
        const bool thunders = srthunder::heard();
        const float wantHowl = tries == 2 ? 0.75f : still ? 0.0f : g_howls.load(std::memory_order_relaxed);
        static float howl = 0.0f, blow[2][3] = {}, moan = 0.0f;
        // Metal on metal, softly under the game's own sound.
        static uint32_t crashes = 0u;
        static float metalNow = 1.0f;
        const float wantScrape = still || tries ? 0.0f : g_scrape.load(std::memory_order_relaxed);
        if (const uint32_t n = g_crashes.load(std::memory_order_acquire); n != crashes)
        {
            crashes = n;
            const float hard = g_crash.load(std::memory_order_relaxed);
            srcrash::blow(hard, 0.5f + 0.35f * noise());
        }
        srcrash::rub(wantScrape);
        if (!srcrash::heard() && want < 0.002f && level < 0.002f && wantWash < 0.002f && wash < 0.002f && !thunders && splash < 0.002f && wantHowl < 0.002f && howl < 0.002f)
            return;
        if (thunders) { rolls.assign(size_t(frames) * 2u, 0.0f); srthunder::mix(rolls.data(), frames); }
        for (unsigned i = 0; i < frames; ++i)
        {
            level += (want - level) * (tries ? 0.0003f : 0.00005f);
            under += (roof - under) * 0.00015f; // below a roof the drops stay outside, and the roof drums
            rainAt += (rainTo - rainAt) * 0.0008f; snowAt2 += (snowTo - snowAt2) * 0.0008f; white += (whiteTo - white) * 0.0002f; soaked += (soakedTo - soaked) * 0.0001f;
            const float theirs = rainAt + (snowAt2 - rainAt) * white, metalAt = own * (1.0f + (theirs - 1.0f) * soaked); metalNow = metalAt; // rain or snow, what this race has
            const float loud = std::max(std::fabs(stereo[i * 2u]), std::fabs(stereo[i * 2u + 1u]));
            engine += (loud - engine) * (loud > engine ? 0.0006f : 0.00006f);
            const float room = 1.0f / (1.0f + 0.9f * engine);
            wash += (wantWash - wash) * 0.0002f;
            pitch += (fast - pitch) * 0.0002f;
            for (int k = 0; k < 3; ++k)
                swell[k] += (noise() - swell[k]) * (0.00009f + 0.00006f * k);
            const float gust = 1.0f + std::clamp(swell[0] * 34.0f, -0.35f, 0.45f), gust2 = 1.0f + std::clamp(swell[1] * 34.0f, -0.35f, 0.45f);
            howl += (wantHowl - howl) * 0.00005f;
            moan += (swell[2] * 34.0f - moan) * 0.0002f; // its tone goes up and down with the gusts
            const float tone3 = 0.030f + 0.020f * std::clamp(moan + 0.3f, 0.0f, 1.4f);
            const float open = 1.0f - 0.80f * under, drum = 1.0f + 1.1f * under;
            float fell[2] = {}; // the drops that fall near
            // The recorded rain, when it is there; otherwise the calculated one. Its highest part goes, a hiss is no rain; below a roof only a dull rest of it is left.
            float took[2] = {}; const bool recorded = level > 0.002f && srrecords::rain(level, pitch, took[0], took[1]);
            if (recorded) { const float door = 0.52f - 0.43f * under; for (int c = 0; c < 2; ++c) { falls1[c] += (took[c] - falls1[c]) * door; falls2[c] += (falls1[c] - falls2[c]) * door; } }
            else srdrops::next(level, pitch, under, fell[0], fell[1]);
            splash *= 0.99990f; // gone in a fifth of a second, its fine part a little later
            spray += (splash - spray) * 0.0025f;
            for (int c = 0; c < 2; ++c)
            {
                const float n = noise(), m = noise();
                soft[c] += (n - soft[c]) * 0.55f;
                low[c] += (soft[c] - low[c]) * 0.55f;   // below about 6 kHz, softly
                high[c] += (low[c] - high[c]) * 0.16f;  // and what is below about 1.3 kHz of it
                mid[c] += (n - mid[c]) * 0.085f;        // below about 650 Hz
                deep[c] += (mid[c] - deep[c]) * 0.022f; // below about 170 Hz
                deeper[c] += (deep[c] - deeper[c]) * 0.004f;
                const float tone = 0.030f + 0.030f * pitch; // the wheels: a deep wash, not a hiss
                road[c] += (m - road[c]) * (tone * 2.2f);
                road2[c] += (road[c] - road2[c]) * (tone * 0.42f);
                // The drops on the asphalt: every one lets a little noise through for about a thousandth of a second.
                if (part() < level * (900.0f + 500.0f * pitch) / rate) { const float big = part(); grain[c] += (0.35f + 2.3f * big * big * big) * gust; }
                grain[c] *= 0.9790f;
                fine[c] += (n * grain[c] - fine[c]) * 0.24f; dull[c] += (fine[c] - dull[c]) * 0.24f; // below about 2 kHz, twice
                bed[c] += (n - bed[c]) * 0.075f; bed2[c] += (bed[c] - bed2[c]) * 0.075f; // the murmur: below about 550 Hz, twice
                float rain = dull[c] * 0.040f * open + (bed2[c] - deep[c] * 0.55f) * 0.040f * gust2 * drum + (deep[c] - deeper[c]) * 0.045f * drum * drum;
                if (recorded) rain = falls2[c] * 0.36f * (1.0f - 0.45f * under) * (0.7f + 0.3f * gust) + ((bed2[c] - deep[c] * 0.55f) * 0.030f * gust2 + (deep[c] - deeper[c]) * 0.080f) * under; // and the roof drums
                rain = std::sqrt(level) * (rain * (1.0f + 0.20f * pitch) + fell[c] * 0.30f * open) * room * 1.9f;
                const float wheels = wash * (road[c] - road2[c]) * 0.026f * room;
                const float wet = spray * ((low[c] - high[c]) * 0.20f + (mid[c] - deep[c]) * 0.60f);
                float air = 0.0f;
                if (howl > 0.0005f)
                {
                    // Wind: noise through a narrow door that moves; two of them, so that it never sounds like a whistle.
                    float *const q = blow[c];
                    q[0] += tone3 * (n * 0.5f - q[0] - 0.55f * q[1]); q[1] += tone3 * q[0];
                    q[2] += (q[0] - q[2]) * 0.10f;
                    air = howl * (q[2] * 0.48f * gust * open + (deep[c] - deeper[c]) * 0.30f * gust2) * room;
                }
                const float open_roll = thunders ? rolls[i * 2u + static_cast<unsigned>(c)] : 0.0f;
                muffled[c] += (open_roll - muffled[c]) * 0.030f; // below a roof only its deep part comes in
                const float roll = open_roll + (muffled[c] * 0.95f - open_roll) * under;
                stereo[i * 2u + c] += (rain + roll) * rainAt + air * snowAt2 + (wheels + wet) * theirs;
            }
        }
        srcrash::mix(stereo, frames, metalNow * 0.42f);
    }

    std::atomic<float> g_ownStorm{0.0f}; float ownStorm() { return g_ownStorm.load(std::memory_order_relaxed); }
    float wet() { return g_wetness.load(std::memory_order_relaxed); }
    float jolt() { return g_jolt.load(std::memory_order_relaxed); }

    namespace { struct Sent { V eye, car; }; std::vector<Sent> g_sent; std::vector<uint8_t> g_all; V g_lastEye{}, g_lastCar{}; } // tests
    namespace
    {
        std::vector<V> g_eyes; constexpr int kWays = 6; V g_cand[kWays][8]{}; uint32_t g_candCount = 0u; // tests: where could a car have been drawn?
        void candidates(int from)
        {
            const uint32_t race = word(word(0x5ED460u) + 0x30u), cars = word(race + 0x140u), list = word(cars + 0x10u); g_candCount = std::min(word(cars + 0xCu), 8u);
            for (uint32_t i = 0; i < g_candCount; ++i) { const uint32_t car = word(list + i * 4u), body = word(word(car + 0x7Cu) + 0x754u), root = word(car + 0xACu); g_cand[from][i] = vec(car + 0x88u); g_cand[from + 1][i] = vec(body + 0x98u); g_cand[from + 2][i] = root >= 0x100000u && root < 0x8000000u ? vec(root + 0xA0u) : V{}; }
        }
    }
    void seen(const float (&at)[3]) { if (g_eyes.size() < 20000u) g_eyes.push_back({at[0], at[1], at[2]}); }
    void drawing()
    {
        static const bool tell = std::getenv("SR_GUESS") != nullptr; if (!tell || !g_mem || !g.racing || !g_turner || g_sent.size() > 400u) return;
        uint32_t at[2] = {}; if (!cameras(g_turner, at)) return;
        const uint32_t race = word(word(0x5ED460u) + 0x30u), cars = word(race + 0x140u), list = word(cars + 0x10u); if (g_sent.empty()) candidates(3); g_sent.push_back({vec(at[0] + 0x60u), vec(word(list) + 0x88u)});
        static int n = 0; if (std::getenv("SR_SEEKEYE") && g.race > 9.0f && ++n % 90 == 0 && n < 700) g_all.assign(g_mem, g_mem + 0x8000000u);
    }
    void picture(const uint8_t *ram)
    {
        if (static const bool who = std::getenv("SR_WHOWRITES") != nullptr; who && ram && g_turner && g.race > 9.0f) // tests
            if (static bool set = false; !set) { uint32_t at[2] = {}; if (cameras(g_turner, at)) { set = true; std::fprintf(stderr, "[wrote] the camera is %x\n", at[0]); srWhoWrites(ram + ((at[0] + 0x60u) & 0x7FFFFFCu)); } }
        if (static const bool tell = std::getenv("SR_GUESS") != nullptr; tell && ram && !g_sent.empty())
        {
            srvif::sync("test"); // all of it is drawn
            {
                uint32_t at[2] = {}; static int n = 0, near8[3] = {}, none = 0; static float sum[3] = {};
                if (cameras(g_turner, at))
                {
                    const V next = vec(at[0] + 0x60u), from[3] = {g_sent[0].eye, g_saidEye, next};
                    // the place most of it is seen from
                    V best{}; int most = 0; for (size_t i = 0; i < g_eyes.size(); i += 1 + g_eyes.size() / 60) { if (length(g_eyes[i] - next) > 25.0f) continue; int same = 0; for (const V &e : g_eyes) same += length(e - g_eyes[i]) < 0.03f; if (same > most) most = same, best = g_eyes[i]; }
                    if (most > 5) { for (int k = 0; k < 3; ++k) sum[k] += length(best - from[k]); ++n; } else ++none;
                    if (n + none >= 100) { std::fprintf(stderr, "[guess] %d pictures (%d without): %zu things drawn, %d of them seen from one place; that is %.3f m from the camera in the memory, %.3f from our guess, %.3f from the next camera\n", n, none, g_eyes.size(), most, sum[0] / std::max(n, 1), sum[1] / std::max(n, 1), sum[2] / std::max(n, 1)); n = none = 0; sum[0] = sum[1] = sum[2] = 0.0f; }
                }
                if (static int shown = 0; cameras(g_turner, at) && g.race > 8.0f && length(g_sent[0].eye - vec(at[0] + 0x60u)) > 1.0f && ++shown % 40 == 0 && shown < 500)
                {
                    const V next = vec(at[0] + 0x60u), from[3] = {g_sent[0].eye, next, g_saidEye}; int many[3] = {}, first[3] = {-1, -1, -1}, last[3] = {-1, -1, -1};
                    for (size_t i = 0; i < g_eyes.size(); ++i) for (int k = 0; k < 3; ++k) if (length(g_eyes[i] - from[k]) < 0.06f) { ++many[k]; if (first[k] < 0) first[k] = int(i); last[k] = int(i); }
                    std::fprintf(stderr, "[guess] of %zu: camera in the memory %d (%d to %d), next %d (%d to %d), guess %d (%d to %d); the step is %.2f m\n", g_eyes.size(), many[0], first[0], last[0], many[1], first[1], last[1], many[2], first[2], last[2], length(next - from[0]));
                }
                if (static int times = 0; cameras(g_turner, at) && g.race > 8.0f && ++times % 50 == 0 && times < 700)
                {
                    const char *const names[kWays] = {"place before", "body before", "node before", "place at sending", "body at sending", "node at sending"};
                    for (int w = 0; w < kWays; ++w)
                    {
                        int good[8] = {}; for (const V &e : g_eyes) { const float l = length(e); if (l < 2.0f || l > 60.0f) continue; for (uint32_t i = 0; i < g_candCount; ++i) good[i] += std::fabs(l - length(g_sent[0].eye - g_cand[w][i])) < 0.012f; }
                        std::fprintf(stderr, "[cars] %-16s things that fit, car by car: %d %d %d %d %d %d %d %d; own car %.2f m from the camera\n", names[w], good[0], good[1], good[2], good[3], good[4], good[5], good[6], good[7], length(g_sent[0].eye - g_cand[w][0]));
                    }
                }
                g_eyes.clear(); candidates(0);
            }
            uint32_t at[2] = {}; static int n = 0, firstEye = 0, firstCar = 0, many = 0, late = 0;
            if (g_mem && g_turner && cameras(g_turner, at))
            {
                const uint32_t race = word(word(0x5ED460u) + 0x30u), cars = word(race + 0x140u), list = word(cars + 0x10u); const V eye = vec(at[0] + 0x60u), car = vec(word(list) + 0x88u); int e = 0, c = 0;
                for (size_t i = 0; i < g_sent.size(); ++i) { if (length(g_sent[i].eye - eye) > 1e-4f) e = int(i) + 1; if (length(g_sent[i].car - car) > 1e-4f) c = int(i) + 1; }
                firstEye += e; firstCar += c; many += int(g_sent.size()); late = std::max(late, e); if (++n == 100) { std::fprintf(stderr, "[guess] sent %.1f pieces a picture; the camera stood from piece %.1f on (at most %d), the car from %.1f on\n", many / 100.0, firstEye / 100.0, late, firstCar / 100.0); n = firstEye = firstCar = many = late = 0; }
            }
            if (!g_all.empty() && cameras(g_turner, at))
            {
                const uint32_t race = word(word(0x5ED460u) + 0x30u), cars = word(race + 0x140u), list = word(cars + 0x10u); const V eye = vec(at[0] + 0x60u), car = vec(word(list) + 0x88u);
                std::fprintf(stderr, "[seek] when it was sent the camera stood %.3f m from the one before and %.3f from the next (%.3f between them); the car %.3f and %.3f\n", length(g_sent[0].eye - g_lastEye), length(g_sent[0].eye - eye), length(eye - g_lastEye), length(g_sent[0].car - g_lastCar), length(g_sent[0].car - car));
                int found = 0; for (size_t a = 0x100000u; a + 12u <= g_all.size() && found < 24; a += 4u) { V q; std::memcpy(&q, g_all.data() + a, 12u); uint32_t u[3]; std::memcpy(u, &q, 12u); if ((u[0] & 0x7F800000u) == 0x7F800000u || (u[1] & 0x7F800000u) == 0x7F800000u || (u[2] & 0x7F800000u) == 0x7F800000u) continue; const bool e = std::fabs(q.x - eye.x) < 0.004f && std::fabs(q.y - eye.y) < 0.004f && std::fabs(q.z - eye.z) < 0.004f, c = std::fabs(q.x - car.x) < 0.004f && std::fabs(q.y - car.y) < 0.004f && std::fabs(q.z - car.z) < 0.004f; if (e || c) { ++found; std::fprintf(stderr, "[seek]   %s at %zx (camera %x, car %x)\n", e ? "the next camera" : "the next car", a, at[0], word(list)); } }
                g_all.clear();
            }
            if (cameras(g_turner, at)) { const uint32_t race = word(word(0x5ED460u) + 0x30u), cars = word(race + 0x140u), list = word(cars + 0x10u); g_lastEye = vec(at[0] + 0x60u); g_lastCar = vec(word(list) + 0x88u); }
            g_sent.clear();
        }
        g_mem = ram;
        const auto now = Clock::now();
        const float dt = std::clamp(std::chrono::duration<float>(now - g.last).count(), 0.0f, 0.1f);
        g.last = now;
        std::string mode = srfall::without(srfall::Weather) ? "nunca" : srlobby::weather(spaceAt(srmods::track()) ? srcfg::get().spaceAir : srcfg::get().rain);
        if (static const char *const tour = std::getenv("SR_TOUR"); tour && ram && srRacing()) // tests: "9:sol,nublado,..." one weather after the other in one race
        {
            const float each = std::max(1.0f, static_cast<float>(std::atof(tour))); std::vector<std::string> all(1);
            for (const char *c = std::strchr(tour, ':'); c && *++c;) if (*c == ',') all.emplace_back(); else all.back() += *c;
            const size_t now8 = static_cast<size_t>(std::max(0.0f, g.race - 3.0f) / each); mode = all[std::min(now8, all.size() - 1)];
            static float shot = -1.0f; static const char *const to = std::getenv("SR_TOURSHOT"), *const ask = std::getenv("SR_SHOTASK");
            const float in = std::fmod(std::max(0.0f, g.race - 3.0f), each) / each; const float key = static_cast<float>(now8) + (in > 0.94f ? 0.9f : in > 0.72f ? 0.5f : -1.0f);
            if (to && ask && now8 < all.size() && key >= static_cast<float>(now8) && key != shot) { shot = key; if (std::FILE *f = std::fopen(ask, "wb")) { std::fprintf(f, "%s_%02zu%s_%s.png", to, now8, in > 0.94f ? "b" : "a", mode.c_str()); std::fclose(f); } }
        }
        const bool racing = ram && srRacing() && srRaceShown(), wanted = racing && srgpu::on();
        // This runs only while a race is drawn, never in the menus: that it is another race has to be asked for.
        const uint32_t races = srRaces(), same = sronline::dice();
        if (racing && (!g.racing || races != g.races || (same && same != g.same)))
        {
            g_turner = 0; g_seek = 0;
            g.races = races; g.same = same;
            g.before[0].valid = g.before[1].valid = false;
            newRace(mode);
        }
        else if (racing && mode != g.mode) // chosen while playing: the sky changes from now on
        {
            g.hurry = 25.0f;
            const bool rains = isWet(mode), dry = isDry(mode);
            if (rains || dry)
                lightOf(mode, g.roll(0.0f, 1.0f));
            if (rains)
                g.plan.snow = isSnow(mode), g.windFast = mode == "nevasca" ? 11.0f : std::min(g.windFast, 5.0f), g.plan.strong = mode == "nevasca" ? 1.0f : g.plan.strong;
            if (rains)
                g.plan.begins = std::min(g.plan.begins, g.race), g.plan.ends = 1e9f;
            else if (dry)
                g.plan.begins = g.plan.ends = 1e9f, g.plan.haze = mode == "nublado" ? 0.92f : 0.0f;
            g.left = g.left || rains || dry;
            if (spaceAt(srmods::track()) && mode != "auto")
                g.plan.air = g.plan.airThen = mode == "limpo" ? 0 : mode == "poeira" ? 1 : mode == "solar" ? 2 : 3, g.plan.turns = 1e9f, g.plan.begins = 1000000.0f, g.plan.ends = 1000001.0f, g.plan.haze = 0.0f;
        }
        g.mode = mode;
        g.racing = racing;
        g_races.store(racing && !srlobby::finished(), std::memory_order_relaxed);
        g_wetness.store(wanted ? std::max(g.wet, 0.75f * g.lies) : 0.0f, std::memory_order_relaxed);
        if (racing) { uint32_t seen8[2] = {}; const uint32_t people8 = cameras(seen8); if (people8) { float at8[2][3] = {}, to8[2][3] = {}; for (uint32_t k = 0; k < people8 && k < 2u; ++k) { const V e = vec(seen8[k] + 0x60u), w = unit(vec(seen8[k] + 0x70u)); at8[k][0] = e.x; at8[k][1] = e.y; at8[k][2] = e.z; to8[k][0] = w.x; to8[k][1] = w.y; to8[k][2] = w.z; } srflames::inside(const_cast<uint8_t *>(ram), at8, to8, people8); } }
        if (!wanted)
        {
            if (racing)
                srflames::drawn(false);
            g_heard.store(0.0f, std::memory_order_relaxed);
            g_wash.store(0.0f, std::memory_order_relaxed);
            g_scrape.store(0.0f, std::memory_order_relaxed); g_jolt.store(0.0f, std::memory_order_relaxed);
            g_howls.store(0.0f, std::memory_order_relaxed); // the wind of the snow stayed behind in the menus
            srzone::now(0.0f, 99.0f, 99.0f, 0.0f, 0.0f, 0.0f, 99.0f, 0.0f); // and so did the air before the car
            g.before[0].valid = g.before[1].valid = false;
            static bool sent = false;
            if (sent)
                send(nullptr);
            sent = false;
            return;
        }
        const uint32_t race = word(word(0x5ED460u) + 0x30u), cars = word(race + 0x140u), count = std::min(word(cars + 0xCu), uint32_t(kCars)), list = word(cars + 0x10u);
        Data d = {};
        V above[kCars] = {};
        bool moving = false;
        bool shows = false; // smoke, lamps or sparks that need the drawing also in a dry race
        float quick = 0.0f; // the fastest of the players
        g.pace += (dt - g.pace) * 0.05f;
        // Where the game lets its sparks out, somebody rubs along something: ours come from there, and its own are not drawn.
        const int amount = static_cast<int>(srcfg::get().impact);
        if (g_effectsIn > 0.0f && (g_effectsIn -= dt) <= 0.0f)
        {
            findEffects();
            g_gameSparks.was = vec(g_gameSparks.from + 0xA0u);
        }
        hideEffect(const_cast<uint8_t *>(g_mem), g_gameSparks, amount > 0 && srflames::ours()); hideEffect(const_cast<uint8_t *>(g_mem), g_gameHits, amount > 0 && srflames::ours());
        for (float &r : g.rubs) r = std::max(0.0f, r - dt / 0.11f);
        g_jolt.store(g_jolt.load(std::memory_order_relaxed) * std::exp(-dt * 6.5f), std::memory_order_relaxed);
        {
            float near = 0.0f;
            for (uint32_t i = 0; i < count; ++i)
                if (g.rubs[i] > 0.0f)
                {
                    const uint32_t car = word(list + i * 4u);
                    near = std::max(near, g.rubs[i] * ((g_mem[(car + 0x4B0u) & 0x7FFFFFFu] & 0x40u) ? 1.0f : 0.7f * std::clamp(1.0f - length(vec(car + 0x88u) - g.before[0].position) / 35.0f, 0.0f, 1.0f)));
                }
            g_scrape.store(near, std::memory_order_relaxed);
        }
        if (g_gameSparks.from && amount > 0)
        {
            const V now = vec(g_gameSparks.from + 0xA0u);
            if (length(now - g_gameSparks.was) > 0.002f)
            {
                uint32_t which = kCars; float best = 4.5f;
                for (uint32_t i = 0; i < count; ++i)
                    if (const float far = length(vec(word(list + i * 4u) + 0x88u) - now); far < best) best = far, which = i;
                if (which < uint32_t(kCars))
                {
                    const float fast = length(vec(word(list + which * 4u) + 0x60u));
                    g.rubs[which] = std::max(g.rubs[which], std::clamp(fast / 45.0f, 0.15f, 1.0f)); g.rubsFrom[which] = now - vec(word(list + which * 4u) + 0x88u);
                }
            }
            g_gameSparks.was = now;
        }
        for (uint32_t i = 0; i < count; ++i)
        {
            const uint32_t car = word(list + i * 4u);
            const V at = vec(car + 0x88u), going = vec(car + 0x60u), up = unit(vec(car + 0xF4u));
            moving = moving || length(at - g.cars[i]) > 1e-4f;
            if (length(going) > 4.0f && length(at - g.cars[i]) > 0.01f)
                g.left = true;
            const V moved = at - g.cars[i]; const float most = oldSteps() ? 0.0f : std::max(length(going), length(g.was[i])) * dt * 1.7f + 1.0f;
            V step = length(moved) < std::max(3.0f, most) ? moved : V{};
            if (!oldSteps()) // the place the game keeps for it is one step behind where it is drawn: the drawn one is in its node, or in its body when it has none
            {
                float now3[3]; V drawnAt = at + step;
                if (srflames::place(car, now3)) drawnAt = V{now3[0], now3[1], now3[2]};
                else if (const uint32_t body = word(word(car + 0x7Cu) + 0x754u); body >= 0x100000u && body < 0x8000000u) drawnAt = vec(body + 0x98u);
                if (const float far = length(drawnAt - at); far < std::max(3.0f, most)) step = drawnAt - at;
            }
            above[i] = at + step + up * 1.7f;
            // A blow: it goes another way all at once. The water on it does not.
            const V push = going - g.was[i];
            const V old = g.was[i];
            g.was[i] = going;
            float blow = length(moved) < std::max(6.0f, most) && g.left && !stands() ? length(push) : 0.0f;
            V to = push;
            static const char *fake = std::getenv("SR_HITS"); // tests: a blow for the first car every so many seconds, left and right in turns
            if (fake && (g_mem[(car + 0x4B0u) & 0x7FFFFFFu] & 0x40u) && g.time - g.hitLast[i] > static_cast<float>(std::atof(fake)))
            {
                static bool turn = false;
                turn = !turn;
                to = unit(cross(up, going + V{0.0f, 0.0f, 0.01f})) * (turn ? 9.0f : -9.0f);
                blow = 9.0f;
            }
            // Pushed forward: the plates on the track do that too; it is a blow only with another car right there.
            if (!fake && blow > 0.0f && dot(push, going) > 0.75f * blow * length(going))
            {
                bool beside = false;
                for (uint32_t j = 0; j < count; ++j)
                    beside = beside || (j != i && length(vec(word(list + j * 4u) + 0x88u) - at) < 5.0f);
                if (!beside)
                    blow = 0.0f;
            }
            // In the air over a hole its speed changes all the time, and the slower the computer the more of it from one picture to the next: that threw sparks and thumped as at a wall where there was nothing.
            static const bool oldBlows = std::getenv("SR_OLDBLOWS") != nullptr, tellBlows = std::getenv("SR_TELLBLOWS") != nullptr; // tests
            bool flew = false; const float seemed = blow;
            // Nor is a bend a blow: with few pictures a second the speed turns a long way from one to the next (5 to 6 g in the fast curves of the space tracks).
            if (!fake && !oldBlows) blow = std::max(0.0f, blow - 62.0f * std::max(0.0f, dt - 1.0f / 60.0f));
            if (float by[3]; !fake && !sronline::theirs(car) && srjumps::struck(car, by)) { flew = true; if (!oldBlows) to = V{by[0], by[1], by[2]}, blow = length(to); }
            if (tellBlows && !sronline::theirs(car) && (blow > 2.6f || seemed > 2.6f) && std::fabs(dot(unit(to), up)) < 0.80f)
                std::fprintf(stderr, "[blow] %.2f car %u%s%s: %.1f m/s, seemed %.1f, %.0f ms, at %.0f m/s\n", g.time, i, (g_mem[(car + 0x4B0u) & 0x7FFFFFFu] & 0x40u) ? " (own)" : "", flew ? " in the air" : "", blow, seemed, dt * 1000.0f, length(going));
            // A car of somebody else follows what it is told, in small jerks. Who drives it says when something struck it.
            if (sronline::theirs(car))
            {
                float told2 = 0.0f, side2[3] = {};
                blow = sronline::struck(g_mem, car, told2, side2) ? told2 : 0.0f;
                if (blow > 0.0f) to = V{side2[0], side2[1], side2[2]} * -1.0f;
            }
            else if (blow > 2.6f && blow < 90.0f && sronline::on() && (g.time - g.saidLast[i] > 0.14f || blow > g.saidHard[i] * 1.35f))
            {
                const V from = unit(to) * -1.0f; const float side2[3] = {from.x, from.y, from.z};
                if (std::fabs(dot(from, up)) < 0.80f)
                    sronline::strikes(g_mem, car, blow, side2), g.saidLast[i] = g.time, g.saidHard[i] = blow;
            }
            if (blow > 2.2f && blow < 90.0f && (g.time - g.hitLast[i] > 0.25f || (blow - 2.2f) / 11.0f > g.hitWay[i][3] * 1.3f))
            {
                const float hard = std::min(1.0f, 0.12f + (blow - 2.2f) / 11.0f) * std::min(1.0f, std::max(g.wet, g.lies) * 1.4f);
                const V from = unit(to) * -1.0f, side = unit(cross(up, going + V{0.0f, 0.0f, 0.01f}));
                const float a = std::fabs(dot(from, side)), b = std::fabs(dot(from, up));
                put(g.hitAt[i], at + from * (2.1f - 1.2f * a - 1.7f * b * (1.0f - a)), g.time);
                put(g.hitGo[i], old, hard);
                put(g.hitWay[i], from, std::min(1.0f, std::max(0.0f, (blow - 2.8f) / 12.0f))); // sparks
                g.hitLast[i] = g.time;
                const bool own = (g_mem[(car + 0x4B0u) & 0x7FFFFFFu] & 0x40u) != 0u;
                if (own && g.wet > 0.05f && g.snow < 0.5f)
                    g.lens = std::max(g.lens, hard);
                const float gone = length(at - g.before[0].position), heard = hard * (own ? 1.0f : std::clamp(1.0f - gone / 60.0f, 0.0f, 1.0f));
                if (heard > 0.05f)
                {
                    g_splash.store(heard, std::memory_order_relaxed);
                    g_splashes.fetch_add(1u, std::memory_order_release);
                }
                static const bool told = std::getenv("SR_RAINTIME") != nullptr || fake;
                if (told)
                    std::fprintf(stderr, "[weather] blow %.1f m/s on car %u, water %.2f\n", blow, i, hard);
            }
            if (const float down = landed(car); down > 0.0f && g.time - g.struckLast[i] > 0.25f) // it comes down after a flight: dust and sparks under it, a thump, a jolt
            {
                const bool own = (g_mem[(car + 0x4B0u) & 0x7FFFFFFu] & 0x40u) != 0u;
                if (amount > 0) for (int k = 0; k < 2; ++k)
                {
                    const V beside = unit(cross(up, going + V{0.0f, 0.0f, 0.01f})); State::Struck &s = g.struck[g.struckNext]; g.struckNext = (g.struckNext + 1) % 12;
                    s.at = at - up * 0.48f + beside * (k ? 0.85f : -0.85f); s.go = going; s.from = unit(up * -1.0f + beside * (k ? -0.8f : 0.8f)); s.when = g.time; s.hard = down; s.tag = static_cast<float>(i + 16u * static_cast<uint32_t>(++g.struckNumber & 1023));
                }
                g.struckLast[i] = g.time; g.struckHard[i] = down;
                const float gone = length(at - g.before[0].position), heard = down * 0.55f * (own ? 1.0f : 0.8f * std::clamp(1.0f - gone / 45.0f, 0.0f, 1.0f));
                if (heard > 0.05f) { g_crash.store(heard, std::memory_order_relaxed); g_crashes.fetch_add(1u, std::memory_order_release); }
                if (own && amount > 60) g_jolt.store(std::max(g_jolt.load(std::memory_order_relaxed), down * 0.8f), std::memory_order_relaxed);
            }
            if (amount > 0 && blow > 2.6f && blow < 90.0f)
            {
                const float hard = std::clamp((blow - 2.0f) / 13.0f, 0.06f, 1.0f);
                if (g.time - g.struckLast[i] > 0.14f || hard > g.struckHard[i] * 1.35f)
                {
                    const V from = unit(to) * -1.0f, side = unit(cross(up, going + V{0.0f, 0.0f, 0.01f}));
                    const float a = std::fabs(dot(from, side)), b = std::fabs(dot(from, up));
                    if (b < 0.80f) // from below it is the track after a jump
                    {
                        State::Struck &s = g.struck[g.struckNext];
                        g.struckNext = (g.struckNext + 1) % 12;
                        s.at = at + step + from * (2.1f - 1.2f * a - 1.7f * b * (1.0f - a)); s.go = old * 0.35f + going * 0.65f; s.from = from;
                        s.when = g.time; s.hard = hard; s.tag = static_cast<float>(i + 16u * static_cast<uint32_t>(++g.struckNumber & 1023));
                        g.struckLast[i] = g.time; g.struckHard[i] = hard;
                        const bool own = (g_mem[(car + 0x4B0u) & 0x7FFFFFFu] & 0x40u) != 0u;
                        const float gone = length(at - g.before[0].position), heard = hard * (own ? 1.0f : 0.8f * std::clamp(1.0f - gone / 45.0f, 0.0f, 1.0f));
                        if (heard > 0.05f)
                        {
                            g_crash.store(heard, std::memory_order_relaxed);
                            g_crashes.fetch_add(1u, std::memory_order_release);
                        }
                        if (own && amount > 60 && hard > 0.22f)
                            g_jolt.store(std::max(g_jolt.load(std::memory_order_relaxed), hard), std::memory_order_relaxed);
                    }
                }
            }
            static const bool scrapes = std::getenv("SR_GRINDLOG") != nullptr;
            if (scrapes && (g_mem[(car + 0x4B0u) & 0x7FFFFFFu] & 0x40u) && dt > 0.0f)
            {
                const V side = unit(cross(up, going + V{0.0f, 0.0f, 0.01f}));
                const V p1 = vec(g_gameSparks.from + 0xA0u) - at, p2 = vec(g_gameHits.from + 0xA0u) - at;
                std::fprintf(stderr, "[from] %.3f sparks %.2f %.2f %.2f far %.1f | hits far %.1f\n", g.time, dot(p1, side), dot(p1, unit(going)), dot(p1, up), length(p1), length(p2));
                std::fprintf(stderr, "[grind] %.3f dt %.4f speed %.1f push side %.2f ahead %.2f up %.2f\n", g.time, dt, length(going), dot(push, side) / dt, dot(push, unit(going)) / dt, dot(push, up) / dt);
            }
            {
                // Four boosts in a row: the car goes through the barrier, and comes back when they are spent. The three before press the air more and more;
                // with the fourth the vapour closes around it, and then it breaks.
                State::Rift &r = g.rift[i];
                const uint32_t body = word(car + 0x7Cu), level = body && srcfg::get().rift > 0u && real(body + 0x530u) > 0.05f ? word(body + 0x41Cu) : 0u;
                const bool on = level == 4u;
                if (on != r.on) { if (on) r.gone = 0.0f, r.begun = g.time; else if (r.x > 0.05f) r.ended = g.time; r.on = on; }
                if (level > r.level && length(going) > 25.0f) r.knocked = g.time, r.hard = (level == 1u ? 0.35f : level == 2u ? 0.55f : 0.80f) * static_cast<float>(srcfg::get().rift) / 100.0f;
                r.level = level;
                static const char *still = std::getenv("SR_RIFTAT"); // tests: always this many seconds after the fourth began
                constexpr float closes = 0.90f;
                const float since = still && on ? static_cast<float>(std::atof(still)) : g.time - r.begun, left = still && on ? 14.0f - since : body ? real(body + 0x530u) : 0.0f, burst = since - closes;
                const float option = 0.5f + 0.5f * static_cast<float>(srcfg::get().rift) / 100.0f;
                const float home = on ? std::clamp((2.6f - left) / 2.6f, 0.0f, 1.0f) : 0.0f, most = (0.70f + 0.30f * std::clamp((3.4f - burst) / 2.0f, 0.0f, 1.0f)) * (1.0f - 0.45f * home);
                const float want = on && burst >= 0.0f ? most * option : 0.0f;
                r.x += std::clamp(want - r.x, -dt / 0.45f, dt / 0.10f);
                const float hold = length(going) > 25.0f ? 1.0f : 0.0f, press = (on ? burst < 0.0f ? 1.0f : 0.0f : level == 1u ? 0.26f : level == 2u ? 0.54f : level == 3u ? 0.84f : 0.0f) * option * hold;
                r.press += std::clamp(press - r.press, -dt / (on ? 0.12f : 0.5f), dt / 0.7f);
                r.deep += std::clamp((on && burst >= 0.0f ? std::clamp((burst - 0.4f) / 4.6f, 0.0f, 1.0f) : 0.0f) - r.deep, -dt / 0.4f, dt / 0.4f);
                r.home = home; r.closed = on && burst < 0.0f ? std::clamp(since / closes, 0.0f, 1.0f) : 0.0f; r.burst = on && burst < 0.0f ? 99.0f : std::min(burst, 99.0f);
                if (still && on) r.x = want, r.press = press, r.deep = std::clamp((burst - 0.4f) / 4.6f, 0.0f, 1.0f);
                r.gone = std::fmod(r.gone + dt * std::max(length(going), 40.0f), 20000.0f);
                d.barrier[i][0] = r.x; d.barrier[i][1] = r.burst; d.barrier[i][2] = std::min(g.time - r.ended, 99.0f); d.barrier[i][3] = r.press;
                shows = shows || r.x > 0.002f || r.press > 0.01f || g.time - r.ended < 0.9f || g.time - r.knocked < 1.0f;
            }
            put(d.grind[i], at + step + g.rubsFrom[i], g.rubs[i]);
            shows = shows || g.rubs[i] > 0.02f || g.time - g.struckLast[i] < 1.3f;
            g.cars[i] = at;
            const V front = (vec(car + 0xC4u) + vec(car + 0xD0u)) * 0.5f, back = (vec(car + 0xDCu) + vec(car + 0xE8u)) * 0.5f;
            const float fast = length(going);
            V forward = front - back; // the wheels of the far cars are not moved by the game
            if (length((front + back) * 0.5f - at) > 2.0f || length(forward) < 0.5f)
                forward = fast > 1.0f ? going : V{0.0f, 0.0f, 1.0f};
            // The places of its wheels are now and then those of two different moments: its smoke and its lamps then pointed to the side for one picture, a pale band
            // across the whole track; and while it stands they point to the back. The body of the car in the game's physics always knows which way it looks.
            if (const uint32_t phys = word(car + 0x7Cu); phys >= 0x100000u && phys < 0x8000000u)
                if (const uint32_t body = word(phys + 0x754u); body >= 0x100000u && body < 0x8000000u)
                    if (const V looks = V{real(body + 0xB0u), real(body + 0xC0u), real(body + 0xD0u)} * -1.0f; std::fabs(length(looks) - 1.0f) < 0.02f)
                    {
                        static const bool tell = std::getenv("SR_TELLWHEELS") != nullptr, old = std::getenv("SR_OLDWHEELS") != nullptr; // tests
                        static int told = 0; if (const float same = dot(unit(forward), looks); tell && same < 0.94f && told < 200) ++told, std::fprintf(stderr, "[wheels] %.2f car %u: the wheels say %.0f degrees off, %.1f m/s\n", g.time, i, std::acos(std::clamp(same, -1.0f, 1.0f)) * 57.3f, fast);
                        if (!old) forward = looks;
                    }
            if (static const bool tell = std::getenv("SR_TELLBODY") != nullptr; tell) // tests: the same from the body of the car
                if (static int n = 0; ++n % 7 == 0 && n < 42000)
                    if (const uint32_t phys = word(car + 0x7Cu), body = word(phys + 0x754u); body)
                    {
                        const V a = vec(body + 0xA8u), b = vec(body + 0xB8u), c = vec(body + 0xC8u), w = unit(forward), l = vec(phys + 0x190u);
                        const auto in = [&](V v) { return V{a.x * v.x + b.x * v.y + c.x * v.z, a.y * v.x + b.y * v.y + c.y * v.z, a.z * v.x + b.z * v.y + c.z * v.z}; };
                        const V wi = in(w), li = in(l), ui = in(up);
                        std::fprintf(stderr, "[body] %.2f car %u fast %.1f wheels %.2f %.2f %.2f looks %.2f %.2f %.2f up %.2f %.2f %.2f\n", g.time, i, fast, wi.x, wi.y, wi.z, li.x, li.y, li.z, ui.x, ui.y, ui.z);
                    }
            forward = forward - up * dot(forward, up);
            float shown[3];
            const bool known = srflames::place(car, shown); // drawn a step ahead of the place the game keeps for it
            put(d.car[i].position, known ? V{shown[0], shown[1], shown[2]} : at + step * (oldSteps() ? 2.0f : 1.0f), fast);
            if (g_mem[(car + 0x4B0u) & 0x7FFFFFFu] & 0x40u)
                quick = std::max(quick, fast);
            g.slid[i] = std::fmod(g.slid[i] + (stands() ? 0.0f : dt) * (0.015f + 2.4f * std::pow(std::min(fast / 60.0f, 1.4f), 1.5f)), 520.0f);
            {
                // Drops gather while it stands or creeps, a few each second; at speed the wind drives them off to the back, the large ones first.
                const float drizzle = g.rain * (1.0f - g.snow), falling = drizzle * ((g_mem[(car + 0x4B0u) & 0x7FFFFFFu] & 0x40u) ? 1.0f - g.under : 1.0f), calm = std::clamp(1.0f - (fast - 2.0f) / 14.0f, 0.0f, 1.0f), wind8 = std::clamp((fast - 9.0f) / 45.0f, 0.0f, 1.6f);
                float &much = g.soaks[i];
                if (length(moved) > 6.0f) much = 0.16f * g.wet;
                if (!stands())
                {
                    const float rest = 0.13f * std::clamp(drizzle * 1.6f, 0.0f, 1.0f); // in the rain a few are always there
                    much += dt * falling * calm * 0.060f * (1.15f - much);
                    much += (rest - much) * (1.0f - std::exp(-dt * (wind8 * 0.85f + (falling < 0.02f ? 0.035f : 0.0f))));
                    // Down, as the car feels it: on a wall and upside down too, and what pushes it when it speeds up or brakes.
                    V feels = V{0.0f, -9.8f, 0.0f} - (length(push) < 3.0f && dt > 0.002f ? push * (1.0f / dt) : V{}) * 0.35f;
                    g.leans[i] = g.leans[i] + (feels * (1.0f / 9.8f) - g.leans[i]) * (1.0f - std::exp(-dt * 3.0f));
                    g.runsDown[i] = std::fmod(g.runsDown[i] - dt * 0.055f * dot(g.leans[i], up) * calm + 520.0f, 520.0f);
                    g.runsOver[i] = std::fmod(g.runsOver[i] - dt * 0.040f * dot(g.leans[i], unit(forward)) * calm + 520.0f, 520.0f);
                }
                put(d.water[i], {std::clamp(much, 0.0f, 1.0f), g.runsDown[i], g.runsOver[i]}, 0.0f);
            }
            put(d.car[i].forward, unit(forward), (g_mem[(car + 0x4B0u) & 0x7FFFFFFu] & 0x40u) ? 1.0f + g.slid[i] : -1.0f - g.slid[i]);
            put(d.extra[i], {srphysics::smoke(car), srphysics::brakes(car), 0.0f}, 0.0f);
            shows = shows || d.extra[i][0] > 0.02f || d.extra[i][1] > 0.02f ;
            put(d.car[i].up, up, std::clamp((fast - 12.0f) / 45.0f, 0.0f, 1.0f) * std::max(g.wet * std::min(1.0f, 0.35f + g.pools), 0.85f * g.lies));
        }
        static const bool behind = std::getenv("SR_BEHIND") != nullptr; // tests: a car drives close behind mine, for its lamps
        if (behind)
            for (uint32_t i = 0; i < count; ++i)
                if (g_mem[(word(list + i * 4u) + 0x4B0u) & 0x7FFFFFFu] & 0x40u)
                {
                    auto &o = d.car[i ? 0u : 1u]; const auto &m = d.car[i]; o = m;
                    for (int c = 0; c < 3; ++c) o.position[c] = m.position[c] - 9.0f * m.forward[c];
                    o.position[0] += 3.5f * m.forward[2]; o.position[2] -= 3.5f * m.forward[0];
                }
        // Everything stands still after the start: the game is paused, and so is the rain.
        g.still = moving ? 0 : g.still + 1;
        const double common = sronline::since(); // with others: the clock of all, also for who comes in later
        const bool stopped = common < 0.0 && (stands() || (g.left && g.still > 10));
        if (!stopped)
        {
            if (common > 0.0)
            {
                g.left = true;
                float due = static_cast<float>(common) - g.race;
                if (due > 1.0f)
                    std::fprintf(stderr, "[weather] %.1f s of this race were without me\n", due);
                for (; due > 0.25f; due -= 0.1f)
                    go(0.1f, true);
                go(std::max(due, 0.0f));
            }
            else
                go(dt);
            for (float &age : g.blastAge)
                if (age >= 0.0f && (age += dt) > 4.8f)
                    age = -1.0f;
        }
        // Cars that the game has just blown up.
        for (uint32_t car = g_blown.exchange(0u); car != 0u; car = 0u)
        {
            const int i = g.blastNext;
            g.blastNext = (i + 1) % 4;
            g.blastAt[i] = vec(car + 0x88u);
            g.blastGo[i] = vec(car + 0x60u);
            g.blastAge[i] = 0.0f;
            g.blastSeed[i] = g.roll(0.0f, 60.0f);
        }
        g.under += ((g.inside ? 1.0f : std::clamp(srgpu::weatherCover(), 0.0f, 1.0f)) - g.under) * (1.0f - std::exp(-std::min(dt, 0.1f) / 0.11f)); // it stops and comes back softly
        g_under.store(g.under, std::memory_order_relaxed);
        static const bool roofs = std::getenv("SR_ROOFS") != nullptr; // tests: tell when a closed place begins and ends
        static bool closed = false;
        if (roofs && closed != (closed ? g.under > 0.10f : g.under > 0.85f))
        {
            closed = !closed;
            std::fprintf(stderr, closed ? "[weather] in a closed place at %.1f s\n" : "[weather] below the open sky at %.1f s\n", g.race);
        }
        g_fast.store(std::min(quick / 60.0f, 1.3f), std::memory_order_relaxed);
        g_wash.store(stopped ? 0.0f : (g.snow > 0.5f ? 0.30f * g.lies : g.wet) * std::clamp((quick - 6.0f) / 50.0f, 0.0f, 1.2f), std::memory_order_relaxed);
        if (stopped)
            g_scrape.store(0.0f, std::memory_order_relaxed); // a car that stood still against the wall went on grinding
        g_white.store(g.snow > 0.5f, std::memory_order_relaxed);
        g_heard.store(stopped ? 0.0f : g.rain * (1.0f - g.snow), std::memory_order_relaxed);
        g_howls.store(stopped ? 0.0f : g.rain * g.snow * std::min(1.0f, 0.25f + g.blows / 12.0f), std::memory_order_relaxed);

        uint32_t seen[2] = {}; const uint32_t people = cameras(seen), view = seen[0];
        uint32_t views = people && camera(seen[0], d.view[0], 0, g.pace) ? 1u : 0u;
        if (views && people > 1u && d.view[0].port[3] < 0.75f)
            views += camera(seen[1], d.view[1], 1, g.pace) ? 1u : 0u;
        bool burning = false;
        for (const float age : g.blastAge)
            burning = burning || age >= 0.0f;
        uint32_t addresses[kCars] = {};
        for (uint32_t i = 0; i < count; ++i)
            addresses[i] = word(list + i * 4u);
        {
            Tag now[8]; int n = 0; const Data::View &e = d.view[0];
            const auto along = [](const V &v, const float *w) { return v.x * w[0] + v.y * w[1] + v.z * w[2]; };
            for (uint32_t i = 0; i < count && views == 1u && n < 8; ++i)
            {
                const V from = above[i] - V{e.position[0], e.position[1], e.position[2]}; const float deep = along(from, e.dir);
                if (deep < 2.0f) continue;
                const float x = (along(from, e.right) / deep - e.frustum[0]) / (e.frustum[1] - e.frustum[0]), y = (e.frustum[2] - along(from, e.up) / deep) / (e.frustum[2] - e.frustum[3]);
                if (x > -0.05f && x < 1.05f && y > -0.1f && y < 1.05f) now[n++] = {addresses[i], e.port[0] + x * (e.port[2] - e.port[0]), e.port[1] + y * (e.port[3] - e.port[1]), length(from)};
            }
            std::lock_guard<std::mutex> hold(g_tagLock); std::copy(now, now + n, g_tags); g_tagCount = n;
        }
        d.place2[2] = views;
        d.place2[3] = count;
        shows = srflames::fill(d, addresses) || shows;
        {
            const uint32_t detail = std::min(srcfg::get().detail, srview::details());
            d.real[0] = d.real[1] = detail >= 50u ? 1.0f : 0.0f; d.real[2] = d.real[3] = detail >= 100u ? 1.0f : 0.0f; d.track[0] = srmods::track() == 1 ? 2.0f : srmods::track() == 5 ? 1.0f : 0.0f;
            static const char *const real = std::getenv("SR_REAL"); // tests: "paint,shade,ground,vivid"
            if (real)
                std::sscanf(real, "%f,%f,%f,%f", &d.real[0], &d.real[1], &d.real[2], &d.real[3]);
        }
        const float any = burning || shows || d.real[0] + d.real[1] + d.real[2] + d.real[3] > 0.0f ? 1.0f : std::max(std::max(std::max(g.cover, g.lies), g.wet), std::max(std::max(g.rain, g.fog), g.blue));
        static const bool telling = std::getenv("SR_TELLWEATHER") != nullptr; static int counted = 0; // tests
        if (telling && ++counted % 120 == 0) std::fprintf(stderr, "[weather] views %u any %.2f camera at %x and %x rain %.2f race %.1f\n", views, any, view, seen[1], g.rain, g.race);
        static bool sent = false;
        if (!views || any < 0.002f)
        {
            srflames::drawn(views != 0u);
            if (sent)
                send(nullptr);
            sent = false;
            return;
        }
        srflames::drawn(true);
        const float state[4] = {g.cover, g.inside ? 0.0f : g.rain, g.wet, g.pools};
        const float more[4] = {g.time, std::min(1.0f, g.rain * 1.1f) * (1.0f - 0.65f * g.snow) * (1.0f - g.under) + 5.0f * g.lens, g.flash, (1.0f - 0.20f * g.cover * (1.0f - 0.6f * g.night)) * (1.0f - (0.54f - 0.24f * g.cover) * g.night)}; // clouds at night give back the light of the place
        const float width = (d.view[0].frustum[1] - d.view[0].frustum[0]) / (d.view[0].frustum[2] - d.view[0].frustum[3]) * (d.view[0].port[3] - d.view[0].port[1]);
        const float cloud[4] = {g.cloudX, g.cloudZ, 0.08f * g.cover + (0.34f + 0.36f * g.snow) * g.rain, width * 960.0f / 1280.0f};
        std::memcpy(d.state, state, sizeof(state));
        std::memcpy(d.more, more, sizeof(more));
        std::memcpy(d.cloud, cloud, sizeof(cloud));
        d.track[1] = g.snow; d.track[2] = g.lies; d.track[3] = g.heaps;
        const bool out = spaceAt(srmods::track()) != 0;
        if ((g.snow > 0.5f || g.lies > 0.01f || out) && g_road.empty() && (g.sought -= dt) <= 0.0f)
        {
            findRoad(), g.sought = 2.0f;
            if (out && !g_road.empty())
            {
                std::vector<srspace::Pair> way; way.reserve(g_road.size());
                for (const Pair &p : g_road) way.push_back({{p.left.x, p.left.y, p.left.z}, {p.right.x, p.right.y, p.right.z}, p.air || !p.on});
                srspace::road(std::move(way));
            }
        }
        srspace::clock(g.race);
        if (out && !g_road.empty())
        {
            // On the tracks out there the shader asks what is road and what is ground, as far as the road shines: what lies before each camera, and a little behind.
            uint32_t n = 0; const size_t all = g_road.size(), room = std::min<size_t>(32u / std::max(views, 1u), all);
            for (uint32_t v = 0; v < views; ++v)
            {
                const V eye{d.view[v].position[0], d.view[v].position[1], d.view[v].position[2]}, look{d.view[v].dir[0], d.view[v].dir[1], d.view[v].dir[2]};
                const auto middle = [&](size_t k) { return (g_road[k].left + g_road[k].right) * 0.5f; };
                size_t best = 0; float near = 1e18f;
                for (size_t k = 0; k < all; ++k) { const V to = middle(k) - eye; const float far = dot(to, to); if (far < near) near = far, best = k; }
                const bool ahead = dot(middle((best + 1) % all) - middle(best), look) >= 0.0f;
                size_t k = (best + all - std::min(ahead ? size_t(3) : room - 4, all - 1)) % all;
                for (size_t i = 0; i < room; ++i, k = (k + 1) % all, ++n) put(d.road[n * 2u], g_road[k].left, g_road[k].at), put(d.road[n * 2u + 1u], g_road[k].right, g_road[k].on ? 1.0f : 0.0f);
                if (n) d.road[n * 2u - 1u][3] = 0.0f;
            }
            d.roads[0] = n; d.roads[1] = 1000u;
        }
        else if (g.lies > 0.01f && !g_road.empty())
        {
            // What is near each camera, in its order along the track.
            uint32_t n = 0; const uint32_t room = 32u / std::max(views, 1u);
            for (uint32_t v = 0; v < views; ++v)
            {
                const V eye{d.view[v].position[0], d.view[v].position[1], d.view[v].position[2]}, look{d.view[v].dir[0], d.view[v].dir[1], d.view[v].dir[2]};
                float reach = 165.0f; uint32_t many = 0;
                const auto near = [&](const Pair &p) { const V to = (p.left + p.right) * 0.5f - eye; return dot(to, to) < reach * reach && dot(to, look) > -45.0f; };
                for (; reach > 40.0f; reach -= 12.0f) { many = 0; for (const Pair &p : g_road) many += near(p); if (many <= room) break; }
                size_t last = ~size_t(0);
                for (size_t k = 0; k < g_road.size() && n < 32u; ++k)
                {
                    if (!near(g_road[k])) continue;
                    if (n && last + 1u != k) d.road[n * 2u - 1u][3] = 0.0f;
                    put(d.road[n * 2u], g_road[k].left, g_road[k].at); put(d.road[n * 2u + 1u], g_road[k].right, g_road[k].on ? 1.0f : 0.0f); ++n; last = k;
                }
                if (n) d.road[n * 2u - 1u][3] = 0.0f;
            }
            d.roads[0] = n; d.roads[1] = 1000u;
            for (uint32_t i = 0; i < count; ++i)
            {
                float at, x, wide; V way;
                if (!onRoad({d.car[i].position[0], d.car[i].position[1], d.car[i].position[2]}, at, x, wide, way)) continue;
                d.extra[i][2] = dot(way, {d.car[i].forward[0], d.car[i].forward[1], d.car[i].forward[2]}) < 0.0f ? -std::max(at, 0.01f) : std::max(at, 0.01f); d.extra[i][3] = x;
                // Where it drove just before.
                auto &old = g.passed[i];
                if (old.empty() || std::fabs(old.back().first - at) > 40.0f) old.assign(1, {at, x});
                if (std::fabs(old.back().first - at) > 1.5f) old.push_back({at, x});
                if (old.size() > 60u) old.erase(old.begin(), old.begin() + 20);
                static const float back[4] = {8.0f, 18.0f, 32.0f, 50.0f};
                for (int k = 0; k < 4; ++k)
                {
                    d.trail[i][k] = old.front().second;
                    for (size_t j = old.size(); j-- > 0;)
                        if (std::fabs(at - old[j].first) >= back[k]) { d.trail[i][k] = old[j].second; break; }
                }
                d.roads[1] = static_cast<uint32_t>(wide * 100.0f);
            }
        }
        put(d.drift, {g.driftX, g.driftY, g.driftZ}, g.blows);
        for (int i = 0; i < 2; ++i) put(d.rides[i], g.rides[i], g.slip[i]);
        if (const char *text = std::getenv("SR_WEATHER")) // tests: "clouds,rain,wet,pools"
            std::sscanf(text, "%f,%f,%f,%f", &d.state[0], &d.state[1], &d.state[2], &d.state[3]);
        static const char *look = std::getenv("SR_WEATHERLOOK"); // tests: 1 distance, 2 slopes, 3 places on the ground
        d.view[1].right[3] = g.number;
        d.view[0].right[3] = look ? static_cast<float>(std::atoi(look)) : 0.0f;
        put(d.strike, {g.strike.x, g.strike.high, g.strike.z}, g.line);
        put(d.strike2, {g.strike.seed, g.strike.across ? 1.0f : 0.0f, g.reach}, g.branches);
        const float wind[4] = {std::cos(g.windTurn) * g.blows, 0.0f, std::sin(g.windTurn) * g.blows, 1.0f / 62.0f};
        std::memcpy(d.wind, wind, sizeof(wind));
        put(d.sun, g.plan.sun, g.blue);
        d.space[0] = float(spaceAt(srmods::track())), d.space[1] = d.space[2] = d.space[3] = 0.0f; g_ownStorm.store(d.space[0] > 0.5f ? g.air[3] : 0.0f, std::memory_order_relaxed);
        { static float told = -1.0f; static double at = 0.0; if (d.space[0] != told || g.time > at) { told = d.space[0]; at = g.time + 20.0; if (std::getenv("SR_SPACELOG")) std::fprintf(stderr, "[weather] place %.0f track %d sun %.2f %.2f %.2f blue %.2f air %.2f %.2f %.2f %.2f\n", d.space[0], srmods::track(), d.sun[0], d.sun[1], d.sun[2], d.sun[3], g.air[0], g.air[1], g.air[2], g.air[3]); } }
        if (d.space[0] > 0.5f)
        {
            const auto &o = srcfg::get();
            d.space[1] = g.air[3], d.space[2] = g.air[2], d.space[3] = o.starDust ? std::max({g.air[1], 0.35f * g.air[2], (d.space[0] < 1.5f ? 0.95f : d.space[0] > 3.5f ? 0.80f : 0.35f) * g.air[3]}) : 0.0f; // sand, and the gas by the hole, come in whole walls
        }
        {
            srspace::Rock all[24]; const Data::View &e = d.view[0];
            const int n = srspace::rocks({e.position[0], e.position[1], e.position[2]}, {e.dir[0], e.dir[1], e.dir[2]}, all, 24);
            for (int i = 0; i < n; ++i)
            {
                const srspace::Rock &r = all[i]; const auto to = [](float *o, srspace::P p, float w) { o[0] = p.x, o[1] = p.y, o[2] = p.z, o[3] = w; };
                to(d.stone[i], r.at, r.size); to(d.stoneTo[i], r.to, r.age); to(d.stoneWay[i], r.from, r.seed); to(d.stoneUp[i], r.up, r.lands ? 1.0f : 0.0f);
            }
            d.stones[0] = float(n); d.stones[1] = srspace::pulled(); d.stones[2] = srspace::floating() ? 1.0f : 0.0f; d.stones[3] = d.space[0] < 0.5f ? 0.0f : (srcfg::get().dustCloud ? 0.9f * (1.0f - g.air[0]) : 0.0f) - (srcfg::get().sunFlash ? 0.0f : 2.0f);
        }
        d.night[0] = g.night;
        d.night[1] = std::min(1.0f, std::max(g.night * 1.6f, g.fog * 0.28f));
        d.night[2] = g.fog;
        d.night[3] = g.stars;
        for (int i = 0; i < 4; ++i)
        {
            put(d.blastAt[i], g.blastAt[i], g.blastAge[i]);
            put(d.blastGo[i], g.blastGo[i], g.blastSeed[i]);
        }
        // Whose car each view follows: the one of whoever plays here, or the nearest.
        for (uint32_t v = 0; v < 2u; ++v)
        {
            const V eye{d.view[v].position[0], d.view[v].position[1], d.view[v].position[2]};
            int who = -1; float least = 1e9f;
            for (uint32_t i = 0; i < count; ++i)
            {
                const float far = length(V{d.car[i].position[0], d.car[i].position[1], d.car[i].position[2]} - eye) - ((g_mem[(word(list + i * 4u) + 0x4B0u) & 0x7FFFFFFu] & 0x40u) ? 1000.0f : 0.0f);
                if (far < least) least = far, who = static_cast<int>(i);
            }
            d.rift[v][2] = d.rift[v][1] = d.knock[v][0] = 99.0f;
            if (who < 0 || d.view[v].position[3] < 0.5f) continue;
            const State::Rift &r = g.rift[who];
            const V way = length(vec(word(list + static_cast<uint32_t>(who) * 4u) + 0x60u)) > 5.0f ? unit(vec(word(list + static_cast<uint32_t>(who) * 4u) + 0x60u)) : V{d.car[who].forward[0], d.car[who].forward[1], d.car[who].forward[2]};
            d.rift[v][0] = r.x; d.rift[v][1] = r.burst; d.rift[v][2] = std::min(g.time - r.ended, 99.0f); d.rift[v][3] = r.gone;
            d.stage[v][0] = r.press; d.stage[v][1] = r.deep; d.stage[v][2] = r.home; d.stage[v][3] = r.closed;
            d.knock[v][0] = std::min(g.time - r.knocked, 99.0f); d.knock[v][1] = r.hard;
            put(d.riftWay[v], way, static_cast<float>(who));
            if (v == 0u) srzone::now(r.x, r.burst, g.time - r.ended, r.press, r.closed, r.home, g.time - r.knocked, r.hard);
        }
        d.roads[2] = std::min(srcfg::get().impact, srview::details() < 100 ? 50u : 100u);
        for (int k = 0; k < 12; ++k) // the newest first
        {
            const State::Struck &s = g.struck[(g.struckNext + 11 - k) % 12];
            if (g.time - s.when > 1.25f) break;
            put(d.struckAt[k], s.at, g.time - s.when); put(d.struckGo[k], s.go, s.hard); put(d.struckWay[k], s.from, s.tag);
            d.roads[3] = static_cast<uint32_t>(k + 1);
        }
        std::memcpy(d.hitAt, g.hitAt, sizeof(d.hitAt));
        std::memcpy(d.hitGo, g.hitGo, sizeof(d.hitGo));
        std::memcpy(d.hitWay, g.hitWay, sizeof(d.hitWay));
        d.place2[2] = views;
        d.place2[3] = count;
        {
            // The lens: what falls on it, and where it runs to.
            static const char *const glass = std::getenv("SR_GLASS"); // tests: per cent
            const float amount = static_cast<float>(glass ? std::atoi(glass) : static_cast<int>(srcfg::get().lens)) * 0.01f; uint32_t n = 0; float ice = 0.0f;
            const bool holds = common < 0.0 && (stands() || (g.left && g.still > 10));
            for (uint32_t v = 0; v < views; ++v)
            {
                const Data::View &e = d.view[v]; const V right{e.right[0], e.right[1], e.right[2]}, up{e.up[0], e.up[1], e.up[2]}, look{e.dir[0], e.dir[1], e.dir[2]}, eye{e.position[0], e.position[1], e.position[2]};
                srglass::Air a; a.wide = (e.frustum[1] - e.frustum[0]) / (e.frustum[2] - e.frustum[3]); a.amount = amount; a.rain = d.state[1]; a.snow = g.snow; a.storm = g.blows > 7.0f; a.roof = g.under;
                const V push = (g.speed[v] - g.went[v]) * (1.0f / std::max(dt, 0.004f)); g.went[v] = g.speed[v];
                const float hard = length(push); if (hard < 400.0f) g.pull[v] = g.pull[v] + (push * (hard > 22.0f ? 22.0f / hard : 1.0f) - g.pull[v]) * (1.0f - std::exp(-dt * 7.0f));
                const V falls = V{0.0f, -1.0f, 0.0f} - g.pull[v] * (1.0f / 9.8f); // on the glass everything lags behind
                a.side = dot(falls, right); a.down = -dot(falls, up); a.fast = std::max(0.0f, dot(g.speed[v], look));
                for (uint32_t i = 0; i < count; ++i) // the wheels of those ahead
                {
                    const V to = V{d.car[i].position[0], d.car[i].position[1], d.car[i].position[2]} - eye; const float ahead = dot(to, look), beside = length(to - look * ahead);
                    const bool own = g_mem[(word(list + i * 4u) + 0x4B0u) & 0x7FFFFFFu] & 0x40u;
                    if (!own && ahead > 2.0f && ahead < 26.0f && beside < 5.0f) a.spray = std::max(a.spray, std::min(1.0f, d.car[i].up[3]) * (1.0f - ahead / 26.0f) * (1.0f - beside / 5.0f));
                }
                a.splash = std::min(1.0f, g.lens);
                srglass::step(static_cast<int>(v), a, holds ? 0.0f : dt); if (amount > 0.0f) n += srglass::beads(static_cast<int>(v), d.bead + n, 1000u / views, e.port); ice = std::max(ice, srglass::ice(static_cast<int>(v)));
            }
            d.lens[0] = d.lens[1] = 1.0f; d.lens[2] = static_cast<float>(n); d.lens[3] = amount > 0.0f ? ice : 0.0f;
            static const char *const cost = std::getenv("SR_GLASSCOST"); // tests: seen and not seen in turns, so many seconds each
            if (cost && static_cast<int>(g.time / static_cast<float>(std::atof(cost))) % 2) d.lens[2] = d.lens[3] = 0.0f;
        }
        d.size[0] = 1280.0f;
        d.size[1] = 960.0f;
        d.size[2] = 1.0f / 1280.0f;
        d.size[3] = 1.0f / 960.0f;
        send(&d);
        sent = true;
        static int each = 0;
        if (++each % 600 == 0)
            std::fprintf(stderr, "[weather] at %.0f s: clouds %.2f rain %.2f wet %.2f pools %.2f roof %.2f; on the lens %d, ice %.2f\n", g.race, g.cover, g.rain, g.wet, g.pools, g.under, static_cast<int>(d.lens[2]), d.lens[3]);
    }
}

// The game calls this as it blows a car up (0x4CA2A0): what it draws and the sound come from the object at "it".
int srExploded(const uint8_t *rdram, uint32_t it)
{
    const auto word = [&](uint32_t a) { uint32_t v; std::memcpy(&v, rdram + (a & 0x7FFFFFCu), 4); return v; };
    const auto real = [&](uint32_t a) { float v; const uint32_t w = word(a); std::memcpy(&v, &w, 4); return v; };
    const uint32_t car = word(it + 0xCu);
    static const bool told = std::getenv("SR_RAINTIME") != nullptr;
    if (told)
        std::fprintf(stderr, "[boom] object %x kind %x car %x last %.2f now %.2f\n", it, word(it), car, real(it + 0x20u), real(0x5ECBF4u));
    if (real(it + 0x20u) + 1.5f <= real(0x5ECBF4u))
    {
        g_blown.store(car, std::memory_order_relaxed);
        srphysics::blast(real(car + 0x88u), real(car + 0x8Cu), real(car + 0x90u));
    }
    static const char *parts = std::getenv("SR_BOOMPARTS"); // tests: what the game still draws
    return srflames::ours() ? parts ? std::atoi(parts) : 7 : 0;
}
