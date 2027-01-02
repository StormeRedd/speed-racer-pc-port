#include "sr_space.h"
#include "sr_calls.h"
#include "sr_mods.h"
#include "sr_online.h"
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <mutex>

namespace
{
    using V = srspace::P;
    V operator+(V a, V b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
    V operator-(V a, V b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
    V operator*(V a, float k) { return {a.x * k, a.y * k, a.z * k}; }
    float dot(V a, V b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
    V cross(V a, V b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
    float length(V a) { return std::sqrt(dot(a, a)); }
    V unit(V a) { const float l = length(a); return l > 1e-5f ? a * (1.0f / l) : V{0.0f, 1.0f, 0.0f}; }
#include "sr_space_places.inl"
    const V kHole{4085.43f, -150.0f, 1858.73f};
    constexpr float kEvery = 6.4f, kFalls = 2.3f, kLies = 3.05f, kWhole = 2.15f; // seconds: from one stone of a place to its next; in the air; until nothing is left of it; whole on the road (then it goes to pieces: sr_stones.h)
    constexpr int kStep = 3;                                    // pairs of the road for each place

    struct Course { std::vector<srspace::Pair> pairs; std::vector<bool> fire; };
    std::shared_ptr<const Course> g_course; std::mutex g_lock;
    std::atomic<float> g_time{0.0f}, g_pulled{0.0f}; std::atomic<bool> g_floats{false}, g_rains{false};
    std::atomic<uint32_t> g_loose[8];
    std::atomic<uint64_t> g_broken[16]; std::atomic<float> g_brokenWhen[16]; std::atomic<uint32_t> g_brokenAt{0u}; // stones that a car has run into, here
    std::shared_ptr<const Course> course() { std::lock_guard<std::mutex> hold(g_lock); return g_course; }

    float chance(uint32_t a, uint32_t b, uint32_t c) // the same number for everybody
    {
        uint32_t h = a * 0x9E3779B1u ^ (b + 0x7F4A7C15u) * 0x85EBCA6Bu ^ (c + 11u) * 0xC2B2AE35u;
        h ^= h >> 15; h *= 0x2C1B3C6Du; h ^= h >> 12; h *= 0x297A2D39u; h ^= h >> 15;
        return float(h >> 8) / 16777216.0f;
    }
    // The stone of a place at this time: kind 0 comes down on the road, 1 to 3 beside it and never lands.
    bool rock(const Course &c, int place, int kind, float t, srspace::Rock &r, uint32_t &turn)
    {
        const int n = int(c.pairs.size()), k = place * kStep;
        if (k + 1 >= n || !c.fire[size_t(k)] || (kind == 0 && c.pairs[size_t(k)].air)) return false;
        const uint32_t who = uint32_t(place) * 4u + uint32_t(kind);
        const float shifted = t + chance(who, 0u, 1u) * kEvery + kEvery; turn = uint32_t(shifted / kEvery);
        r.age = shifted - float(turn) * kEvery - kFalls;
        if (r.age > (kind ? 1.4f : kLies)) return false;
        const auto &a = c.pairs[size_t(k)], &b = c.pairs[size_t(k + 1)];
        const V a_ = a.left, b_ = a.right, over = a.right - a.left, way = unit((b.left + b.right) - (a.left + a.right)); V up = unit(cross(over, way)); const V side = unit(over);
        if (const V outer = c.pairs[size_t(k)].left; (void)outer, up.y < 0.0f) up = up * -1.0f;
        const float x = chance(who, turn, 2u), size = chance(who, turn, 3u);
        r.seed = chance(who, turn, 4u) * 64.0f; r.up = up; r.lands = kind == 0;
        if (kind == 0) { r.to = a.left + over * (0.09f + 0.82f * x); r.size = 1.9f + 2.5f * size * size; }
        else { const float out = 34.0f + 190.0f * x; r.to = (a.left + a.right) * 0.5f + side * (kind & 1 ? out : -out) + way * (57.0f * size); r.size = 2.5f + 7.0f * size * size; }
        r.from = unit(up + side * (chance(who, turn, 5u) * 0.9f - 0.45f) + way * (chance(who, turn, 6u) * 0.7f - 0.1f));
        // It falls: slower high up, faster and faster. Where it strikes it is thrown up once more, rolls on the way it came, and comes to rest. (Until 1/1/2027 it came at one speed and
        // stood still at once: it seemed to hang there.)
        if (r.age < 0.0f || kind)
        {
            const float back = -r.age, hard = 158.0f, pull = 30.0f; r.at = r.to + r.from * (hard * back - 0.5f * pull * back * std::min(back, hard / pull)) + up * (r.size * 0.30f * (kind ? 0.0f : 1.0f));
        }
        else
        {
            const V came = r.from * -1.0f, flat = came - up * dot(came, up); const float half = length(over) * 0.5f, a = r.age, first = 0.34f + 0.05f * r.size, second = 0.55f * first;
            const float hop = a < first ? 4.0f * a * (first - a) / (first * first) * r.size * 0.95f : a < first + second ? 4.0f * (a - first) * (first + second - a) / (second * second) * r.size * 0.24f : 0.0f;
            V rolls = unit(flat) * (length(flat) * (5.0f + 2.2f * r.size) * (1.0f - std::exp(-2.3f * a))); const float beside = dot(r.to - (a_ + b_) * 0.5f, side), runs = dot(rolls, side);
            rolls = rolls + side * (std::clamp(beside + runs, -half + r.size, half - r.size) - beside - runs); // it stays on the road
            r.at = r.to + rolls + up * (r.size * 0.30f + hop);
        }
        return true;
    }
    uint64_t name(int place, uint32_t turn) { return uint64_t(uint32_t(place) + 1u) << 32 | turn; }
    float broken(uint64_t which) { for (size_t k = 0; k < 16; ++k) if (g_broken[k].load(std::memory_order_acquire) == which) return g_brokenWhen[k].load(std::memory_order_relaxed); return -1.0f; } // when, or -1
    void breaks(uint64_t which, float t) { if (broken(which) >= 0.0f) return; const size_t k = g_brokenAt.fetch_add(1u) % 16u; g_brokenWhen[k].store(t, std::memory_order_relaxed); g_broken[k].store(which, std::memory_order_release); }

    struct Ram
    {
        uint8_t *at;
        uint32_t word(uint32_t a) const { uint32_t v; std::memcpy(&v, at + (a & 0x7FFFFFCu), 4); return v; }
        float real(uint32_t a) const { float v; std::memcpy(&v, at + (a & 0x7FFFFFCu), 4); return v; }
        V vec(uint32_t a) const { return {real(a), real(a + 4u), real(a + 8u)}; }
        void put(uint32_t a, float v) const { std::memcpy(at + (a & 0x7FFFFFCu), &v, 4); }
        void put(uint32_t a, V v) const { put(a, v.x), put(a + 4u, v.y), put(a + 8u, v.z); }
        void word(uint32_t a, uint32_t v) const { std::memcpy(at + (a & 0x7FFFFFCu), &v, 4); }
    };
    enum : uint32_t { PLACE = 0x88u, UP = 0x170u, RIGHT = 0x180u, FORWARD = 0x190u, METER = 0x1A4u, STATE = 0x1A8u, HEALTH = 0x64u, GOES = 0xE8u, TURNING = 0xF8u };
    struct Car
    {
        uint32_t car = 0u; int near = -1; uint64_t hit = 0u;
        float still = -8.0f, taken = -1.0f, before = 0.0f; int floats = -1; float along = 0.0f; uint32_t rings = 0u;
    };
    Car g_cars[8];
    Car &carOf(uint32_t car)
    {
        for (Car &c : g_cars) if (c.car == car) return c;
        for (Car &c : g_cars) if (c.car == 0u) { c = {}; c.car = car; return c; }
        for (Car &c : g_cars) c = {}; // other cars than before: a new race
        g_cars[0].car = car; return g_cars[0];
    }
    void hurt(const Ram &ram, uint32_t car, float by)
    {
        const uint32_t meter = ram.word(car + METER); const float left = ram.real(meter + HEALTH) - by;
        if (left > 0.0f) srcalls::set(0x4E4F10u, meter, left);
        else { ram.put(meter + HEALTH, 0.0f); srcalls::ask(0x4B8DB0u, car, 0u); }
    }
}

namespace srspace
{
    void road(std::vector<Pair> pairs)
    {
        auto c = std::make_shared<Course>(); c->pairs = std::move(pairs); c->fire.assign(c->pairs.size(), false); int many = 0;
        if (srmods::track() == 10)
            for (size_t k = 0; k < c->pairs.size(); ++k)
            {
                const V p = (c->pairs[k].left + c->pairs[k].right) * 0.5f; bool on = false;
                for (const V &f : kFire) on = on || dot(p - f, p - f) < 150.0f * 150.0f;
                c->fire[k] = on; many += on;
            }
        std::fprintf(stderr, "[space] road of %zu pairs, %d over the ring of fire\n", c->pairs.size(), many);
        std::lock_guard<std::mutex> hold(g_lock); g_course = std::move(c);
    }
    void seen(uint8_t *rdram, uint32_t car) // a car that another computer drives: what it runs into there goes to pieces here as well
    {
        if (srmods::track() != 10) return;
        const auto c = course(); if (!c || c->pairs.size() < 8) return;
        static std::atomic<int> nears[8]; static std::atomic<uint32_t> whose[8]; size_t slot = 0; while (slot < 7 && whose[slot].load(std::memory_order_relaxed) != car && whose[slot].load(std::memory_order_relaxed) != 0u) ++slot;
        if (whose[slot].load(std::memory_order_relaxed) != car) { whose[slot].store(car, std::memory_order_relaxed); nears[slot].store(-1, std::memory_order_relaxed); }
        const Ram ram{rdram}; const V p = ram.vec(car + PLACE); const int n = int(c->pairs.size()); int near = nears[slot].load(std::memory_order_relaxed);
        const auto away = [&](int k) { const V d = (c->pairs[size_t(k)].left + c->pairs[size_t(k)].right) * 0.5f - p; return dot(d, d); };
        if (near < 0 || near >= n || away(near) > 120.0f * 120.0f) { float least = 1e18f; for (int k = 0; k < n; ++k) if (const float d = away(k); d < least) least = d, near = k; }
        else for (int k = 0; k < 6; ++k) { const int f = (near + 1) % n, b = (near + n - 1) % n; const float d = away(near); if (away(f) < d) near = f; else if (away(b) < d) near = b; else break; }
        nears[slot].store(near, std::memory_order_relaxed);
        if (!c->fire[size_t(near)]) return;
        const float t = g_time.load(std::memory_order_relaxed);
        for (int place = std::max(0, near / kStep - 1); place <= near / kStep + 1; ++place)
        {
            Rock r; uint32_t turn; if (!rock(*c, place, 0, t, r, turn) || r.age < 0.0f || r.age > kWhole) continue;
            if (length(p - r.at) < r.size * 0.85f + 1.9f) breaks(name(place, turn), t);
        }
    }
    void clock(float seconds) { g_time.store(seconds, std::memory_order_relaxed); }
    int rocks(P eye, P look, Rock *out, int room)
    {
        const auto c = course(); if (!c || srmods::track() != 10) return 0;
        const float t = g_time.load(std::memory_order_relaxed); struct One { float far; Rock r; float need = 0.0f; }; std::vector<One> all; const int n = int(c->pairs.size()) / kStep;
        // Over a hundred of them are on their way where the road winds: the card draws so many, and which ones may not change from one picture to the next. (Until now the nearest
        // ones were taken, and each new one put out another: they flickered.) What comes down on the road ahead is always there. Of the others each has a number of its own,
        // and how high it may be changes slowly; who is near that limit is small.
        static std::atomic<float> limit{0.4f}; const float most = limit.load(std::memory_order_relaxed); int here = 0; float least = 1e18f;
        for (int p = 0; p < n; ++p) { const V d = (c->pairs[size_t(p * kStep)].left + c->pairs[size_t(p * kStep)].right) * 0.5f - eye; if (const float l = dot(d, d); l < least) least = l, here = p; }
        for (int p = 0; p < n; ++p)
        {
            if (!c->fire[size_t(p * kStep)]) continue;
            const V to = c->pairs[size_t(p * kStep)].left - eye; const float far2 = dot(to, to); if (far2 > 960.0f * 960.0f || dot(to, look) < -60.0f) continue;
            const float far = std::sqrt(far2), before = std::clamp(1.0f + dot(to, look) / 60.0f, 0.0f, 1.0f), off = float(std::abs(p - here));
            for (int kind = 0; kind < 4; ++kind)
            {
                One o; uint32_t turn; if (!rock(*c, p, kind, t, o.r, turn)) continue;
                if (const float when = kind == 0 ? broken(name(p, turn)) : -1.0f; when >= 0.0f) { o.r.age = std::max(o.r.age, kWhole + std::max(t - when, 0.0f)); if (o.r.age > kLies) continue; } // struck: it goes to pieces at once
                const float number = chance(uint32_t(p) * 4u + uint32_t(kind), turn, 7u) * (0.35f + far * 0.0016f), chosen = std::clamp((most - number) / (0.25f * most), 0.0f, 1.0f), road = kind ? 0.0f : std::clamp((15.0f - off) * 0.33f, 0.0f, 1.0f);
                const float end = kind ? 760.0f : 950.0f, seen = std::clamp((end - far) / 240.0f, 0.0f, 1.0f) * (kind ? std::clamp((1.4f - o.r.age) / 0.35f, 0.0f, 1.0f) * before : 1.0f) * std::max(chosen, road);
                if (seen < 0.03f) continue;
                o.r.size *= seen * (2.0f - seen); o.far = far; o.need = std::max(chosen, road); all.push_back(o);
            }
        }
        limit.store(std::clamp(int(all.size()) > room - 3 ? most * 0.985f : int(all.size()) < room - 6 ? most * 1.005f : most, 0.01f, 1.2f), std::memory_order_relaxed);
        if (int(all.size()) > room) std::partial_sort(all.begin(), all.begin() + room, all.end(), [](const One &a, const One &b) { return a.need > b.need; }); // the smallest go
        const size_t many = std::min(all.size(), size_t(room)); std::sort(all.begin(), all.begin() + ptrdiff_t(many), [](const One &a, const One &b) { return a.far < b.far; });
        static const bool tell = std::getenv("SR_SPACELOG") != nullptr; if (tell) { static int calls = 0, over = 0; over += int(all.size()) > room; if (++calls % 400 == 0) { std::fprintf(stderr, "[space] stones now: %zu, too many in %d of 400 pictures, limit %.3f\n", all.size(), over, most); over = 0; } }
        for (size_t k = 0; k < many; ++k) out[k] = all[k].r;
        return int(many);
    }
    bool loose(uint32_t at) { for (const auto &l : g_loose) if (at && l.load(std::memory_order_relaxed) == at) return true; return false; }
    // Tests (SR_TESTWAY): the middle of the road so many metres ahead of this place. way: 1 or -1, as the pairs run or against them, found again when the car was moved.
    bool line(P at_, P ahead_, float far, P &to)
    {
        static int near = -1, way = 1; static V was{}; const V at{at_.x, at_.y, at_.z}, ahead{ahead_.x, ahead_.y, ahead_.z}; const auto c = course(); if (!c || c->pairs.size() < 8) return false;
        const int n = int(c->pairs.size()); const auto mid = [&](int k) { const auto &p = c->pairs[size_t((k % n + n) % n)]; return (p.left + p.right) * 0.5f; }; const auto away = [&](int k) { const V d = mid(k) - at; return dot(d, d); };
        if (near < 0 || near >= n || length(at - was) > 60.0f || away(near) > 90.0f * 90.0f) { float least = 1e18f; for (int k = 0; k < n; ++k) if (const float d = away(k); d < least) least = d, near = k; way = dot(mid(near + 1) - mid(near - 1), ahead) >= 0.0f ? 1 : -1; }
        else for (int i = 0; i < 12; ++i) { const float d = away(near); if (away(near + 1) < d) near = (near + 1) % n; else if (away(near - 1) < d) near = (near + n - 1) % n; else break; }
        was = at; V p = mid(near); int k = near; float left = far; while (left > 0.0f) { const V q = mid(k + way); const float l = length(q - p); if (l > 400.0f || l < 0.01f) break; if (l >= left) { p = p + (q - p) * (left / l); break; } left -= l; p = q; k += way; }
        to = {p.x, p.y, p.z}; return true;
    }
    float pulled() { return srmods::track() == 10 ? g_pulled.load(std::memory_order_relaxed) : 0.0f; }
    bool raining() { return srmods::track() == 10 && g_rains.load(std::memory_order_relaxed); }
    bool floating() { return srmods::track() == 10 && g_floats.load(std::memory_order_relaxed); }

    void drive(uint8_t *rdram, float dt, uint32_t at, uint32_t car, uint32_t body, bool own)
    {
        const Ram ram{rdram};
        if (static const float back = std::getenv("SR_TESTBACK") ? float(std::atof(std::getenv("SR_TESTBACK"))) : 0.0f; back > 0.0f && own) // tests: the own car is put back at this second of the race
        {
            static bool done = false; const float now = g_time.load(std::memory_order_relaxed);
            if (!done && now > back && now < back + 5.0f) { done = true; std::fprintf(stderr, "[space] test: back on the road at %.1f s\n", now); srcalls::ask(0x4BDD00u, car); }
        }
        if (static const char *const to = std::getenv("SR_TESTWAY"); to && own) // tests: "second,part of the lap,second,part...": the own car is put there, by the game's own way of putting it back
        {
            static std::vector<std::pair<float, float>> all; static bool read = false; static size_t next = 0; static uint32_t first = 0u;
            if (!first && ram.word(car + 0x19Cu)) first = ram.word(ram.word(car + 0x19Cu) + 0x6Cu); // the parts of the lap are told from the start
            if (!read) { read = true; for (const char *c = to; c && *c;) { float s = 0.0f, w = 0.0f; if (std::sscanf(c, "%f,%f", &s, &w) != 2) break; all.push_back({s, w}); c = std::strchr(c, ','); if (c) c = std::strchr(c + 1, ','); if (c) ++c; } }
            if (next < all.size() && g_time.load(std::memory_order_relaxed) > all[next].first && ram.word(car + STATE) == 2u)
            {
                const auto after = [&](uint32_t p) -> uint32_t {
                    const uint32_t list = ram.word(p + 0x148u) == 1u ? p + 0x14Cu : p + 0x15Cu, n = std::min(ram.word(list + 8u), 8u), at2 = ram.word(list + 12u);
                    for (uint32_t i = 0; i < n; ++i) { const uint32_t j = ram.word(at2 + 4u * i), w = j ? ram.word(j + 0x18u) : 0u; if (w && (ram.word(w + 0x24u) & 0xFFu)) return ram.word(j + 8u); }
                    return 0u; };
                std::vector<uint32_t> way; for (uint32_t p = ram.word(ram.word(car + 0x19Cu) + 0x6Cu); p && way.size() < 2000u && (way.empty() || p != way.front()); p = after(p)) way.push_back(p);
                for (size_t k = 1; k < way.size(); ++k) if (way[k] == first) { std::rotate(way.begin(), way.begin() + std::ptrdiff_t(k), way.end()); break; }
                const float f = all[next].second >= 2.0f ? all[next].second - 2.0f : all[next].second * float(way.size()); /* from 2 on: the piece itself */ const size_t k = std::min(size_t(f), way.empty() ? size_t(0) : way.size() - 1);
                std::fprintf(stderr, "[space] test: %zu pieces, to piece %zu (%.3f of the lap)\n", way.size(), k, all[next].second); ++next;
                if (way.size() > 1) { ram.word(car + 0x454u, way[k]); ram.put(car + 0x45Cu, 0.3f); srcalls::ask(0x4BDD00u, car); }
            }
        }
        if (srmods::track() < 7) return;
        {
            // Whoever gets no further for some seconds, turned round on a climb or held by a wall, is put back on the road. (A player only while he drives.)
            struct Stuck { uint32_t car = 0u; float way = 0.0f, since = 0.0f; }; static Stuck all[8]; Stuck *one = nullptr;
            for (Stuck &k : all) if (k.car == car) one = &k;
            if (!one) for (Stuck &k : all) if (k.car == 0u) { one = &k; break; }
            if (!one) { for (Stuck &k : all) k = {}; one = all; }
            const float way = ram.real(car + 0x488u); const bool races = ram.word(car + STATE) == 2u && g_time.load(std::memory_order_relaxed) > 8.0f;
            if (one->car != car || !races || std::fabs(way - one->way) > 0.0004f) *one = {car, way, 0.0f}; // also where the game has put it further back
            else if (!own || std::fabs(ram.real(car + 0x440u)) > 0.3f) one->since += dt;
            if (one->since > (own ? 6.5f : 5.0f))
            {
                const V p = ram.vec(car + PLACE); std::fprintf(stderr, "[space] a car got no further at %.0f %.0f %.0f, way %.4f: back on the road\n", p.x, p.y, p.z, way);
                one->since = -6.0f; srcalls::ask(0x4BDD00u, car);
            }
        }
        if (srmods::track() != 10) return;
        Car &m = carOf(car); const size_t slot = size_t(&m - g_cars);
        const V p = ram.vec(car + PLACE), up = ram.vec(at + UP), right = ram.vec(at + RIGHT), fwd = ram.vec(at + FORWARD), goes = ram.vec(body + GOES);
        const float t = g_time.load(std::memory_order_relaxed), along = dot(goes, fwd); const bool runs = ram.word(car + STATE) == 2u;
        static const bool told = std::getenv("SR_SPACELOG") != nullptr;

        // ---- the hole pulls at who stands still: slowly over the road at first, and whoever does not drive off is gone
        if (!runs) { m.still = -5.0f; if (m.taken >= 0.0f) { m.taken = -1.0f; g_loose[slot].store(0u); } if (own) g_pulled.store(0.0f), g_floats.store(false); }
        else if (own)
        {
            static const float slow = 3.0f, waits = 5.0f, holds = 9.0f; const bool tries = std::fabs(ram.real(car + 0x440u)) > 0.15f; // whoever steps on the pedal gets away, at any speed
            if (m.taken < 0.0f) m.still = std::fabs(along) < slow && !tries && t > 6.0f ? m.still + dt : std::max(std::min(m.still, 0.0f), m.still - 12.0f * dt);
            const V to = kHole - p, way = unit(to);
            if (m.taken >= 0.0f)
            {
                m.taken += dt; const float fast = 14.0f + 62.0f * m.taken * m.taken;
                ram.put(body + GOES, goes * std::exp(-2.6f * dt) + way * (fast * (1.0f - std::exp(-2.6f * dt)))); ram.put(body + TURNING, unit(right + fwd * 0.5f + up * 0.3f) * (1.1f + 1.8f * m.taken));
                if (m.taken > 2.7f && m.before == 0.0f) { m.before = 1.0f; srcalls::ask(0x4B8DB0u, car, 0u); std::fprintf(stderr, "[space] the hole has taken a car\n"); }
            }
            else if (m.still > waits && !tries)
            {
                const float hard = std::clamp((m.still - waits) / holds, 0.0f, 1.0f); const V aside = to - up * dot(to, up);
                // It is drawn over the road and its speed is left alone: pushed at, the standing car counted as sliding, and whoever stepped on the pedal then
                // went straight into the edge of the road instead of off.
                const uint32_t place = body + 0x98u; const V is = ram.vec(place);
                ram.put(place, is + unit(aside) * ((0.10f + 0.75f * hard * hard) * dt));
                if (m.still > waits + holds) { m.taken = 0.0f; m.before = 0.0f; g_loose[slot].store(at); if (told) std::fprintf(stderr, "[space] it lifts off at %.1f s\n", t); }
            }
            g_pulled.store(m.taken >= 0.0f ? 1.0f : std::clamp((m.still - waits) / holds, 0.0f, 0.99f), std::memory_order_relaxed);
            if (m.taken >= 0.0f) return;
        }
        if (!runs) return;

        // ---- afloat between two roads: rings that push
        int over = -1; float share = 0.0f;
        for (int k = 0; k < int(std::size(kFloat)); ++k)
        {
            const V a = kFloat[k][0], b = kFloat[k][1], line = b - a; const float f = dot(p - a, line) / dot(line, line); const V off = p - (a + line * f);
            if (f > 0.02f && f < 0.98f && length(off) < 260.0f) over = k, share = f;
        }
        if (own) g_floats.store(over >= 0, std::memory_order_relaxed);
        if (over < 0) m.floats = -1, m.rings = 0u;
        else
        {
            m.floats = over;
            for (size_t k = 0; k < std::size(kRing); ++k)
            {
                const V rel = p - kRing[k]; const float far = length(rel);
                if (far < 15.5f && !(m.rings & (1u << k)))
                {
                    m.rings |= 1u << k; const float more = std::clamp(205.0f - along, 0.0f, 16.0f); ram.put(body + GOES, goes + fwd * more);
                    if (own) { ram.word(at + 0x41Cu, 1u); srcalls::ask(0x4D85A0u, at); }
                    if (told) std::fprintf(stderr, "[space] ring %zu at %.1f s, %.0f m/s, %.1f m from its middle\n", k, t, along, far);
                }
            }
        }

        // ---- the stones over the ring of fire
        const auto c = course(); if (!c || c->pairs.size() < 8) return;
        const int n = int(c->pairs.size()); const auto away = [&](int k) { const V d = (c->pairs[size_t(k)].left + c->pairs[size_t(k)].right) * 0.5f - p; return dot(d, d); };
        if (m.near < 0 || m.near >= n || away(m.near) > 120.0f * 120.0f) { float least = 1e18f; for (int k = 0; k < n; ++k) if (const float d = away(k); d < least) least = d, m.near = k; }
        else for (int k = 0; k < 6; ++k) { const int f = (m.near + 1) % n, b = (m.near + n - 1) % n; const float d = away(m.near); if (away(f) < d) m.near = f; else if (away(b) < d) m.near = b; else break; }
        if (own) { const int on = dot((c->pairs[size_t((m.near + 1) % n)].left + c->pairs[size_t((m.near + 1) % n)].right) - (c->pairs[size_t(m.near)].left + c->pairs[size_t(m.near)].right), fwd) > 0.0f ? 20 : -20; g_rains.store(c->fire[size_t(m.near)] || c->fire[size_t((m.near + on + n) % n)], std::memory_order_relaxed); }
        if (!c->fire[size_t(m.near)]) return;
        for (int place = std::max(0, m.near / kStep - 1); place <= m.near / kStep + 1; ++place)
        {
            Rock r; uint32_t turn; if (!rock(*c, place, 0, t, r, turn) || r.age < 0.0f || r.age > kWhole) continue;
            const uint64_t which = name(place, turn); if (m.hit == which || broken(which) >= 0.0f) continue;
            const V rel = p - r.at; const float far = length(rel); const V flat = rel - up * dot(rel, up); const float hard = r.size / 4.4f;
            if (far < r.size * 0.85f + 1.9f)
            {
                m.hit = which; breaks(which, t); if (!own && chance(uint32_t(place), turn, 40u + uint32_t(slot)) > 0.30f) continue; // the computer's cars only lose time to some of them
                const float turns = dot(flat, right) > 0.0f ? 1.0f : -1.0f;
                ram.put(body + GOES, goes - fwd * (along * (0.30f + 0.25f * hard)) + right * (turns * (4.0f + 4.0f * hard)) + up * (3.0f + 2.5f * hard)); ram.put(body + TURNING, ram.vec(body + TURNING) + up * (turns * 1.3f) + fwd * (-turns * 0.9f));
                hurt(ram, car, (r.age < 0.2f ? 0.16f : 0.09f) + 0.10f * hard);
                if (told) std::fprintf(stderr, "[space] car %zu ran into a stone of %.1f m at %.1f s, %.0f m/s\n", slot, r.size, t, along);
            }
            else if (r.age < 0.10f && far < 15.0f)
            {
                m.hit = which; const float push = (1.0f - far / 15.0f) * (6.0f + 5.0f * hard); ram.put(body + GOES, goes + unit(flat) * push + up * (push * 0.35f));
            }
        }
    }
}
