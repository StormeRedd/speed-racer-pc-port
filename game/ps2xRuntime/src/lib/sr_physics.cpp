// Speed Racer port: what the improved handling adds to the game's own physics (an ODE world; one body for each car).
// The game works out engine, springs, grip and contacts; this adds brakes that bite, weight that moves forward and back,
// less grip on a wet track, and cars that are turned by where they are struck. Nothing here runs with the original handling.
#include "sr_physics.h"
#include "sr_view.h"
#include "sr_calls.h"
#include "sr_jumps.h"
#include "sr_motor.h"
#include "sr_lobby.h"
#include "sr_config.h"
#include "sr_weather.h"
#include "sr_online.h"
#include "sr_space.h"
#include "sr_mods.h"
#include <map>
#include <algorithm>
#include <atomic>
#include <chrono>
#include <vector>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace
{
    struct V { float x = 0.0f, y = 0.0f, z = 0.0f; };
    V operator+(V a, V b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
    V operator-(V a, V b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
    V operator*(V a, float k) { return {a.x * k, a.y * k, a.z * k}; }
    float dot(V a, V b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
    V cross(V a, V b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
    float length(V a) { return std::sqrt(dot(a, a)); }
    float towards(float a, float b, float step) { return a < b ? std::min(a + step, b) : std::max(a - step, b); }

    struct Ram
    {
        uint8_t *at;
        uint32_t word(uint32_t a) const { uint32_t v; std::memcpy(&v, at + (a & 0x7FFFFFCu), 4); return v; }
        float real(uint32_t a) const { float v; std::memcpy(&v, at + (a & 0x7FFFFFCu), 4); return v; }
        uint8_t byte(uint32_t a) const { return at[a & 0x7FFFFFFu]; }
        V vec(uint32_t a) const { return {real(a), real(a + 4u), real(a + 8u)}; }
        void put(uint32_t a, float v) const { std::memcpy(at + (a & 0x7FFFFFCu), &v, 4); }
        void add(uint32_t a, V v) const { put(a, real(a) + v.x), put(a + 4u, real(a + 4u) + v.y), put(a + 8u, real(a + 8u) + v.z); }
    };
    // Of the game's car.
    enum : uint32_t { SPEED = 0x15Cu, PLACE = 0x88u, UP = 0x170u, RIGHT = 0x180u, FORWARD = 0x190u, GOING = 0x1A0u, MASS = 0x570u, SIDE_GRIP = 0x624u, DRIVER = 0x750u, BODY = 0x754u, WHEELS = 0x7A4u };
    // Of a body of ODE.
    enum : uint32_t { INERTIA = 0x34u, GOES = 0xE8u, TURNING = 0xF8u, FORCE = 0x108u, TORQUE = 0x118u };

    // Of the driver, who is also the car of the race's list.
    enum : uint32_t { PEDAL = 0x440u, STEER = 0x444u, KIND = 0x4B0u };

    struct Car
    {
        uint32_t car = 0u;
        V going, struck;
        float brake = 0.0f, pull = 0.0f, side = 0.0f, grip = 0.0f, set = 0.0f, rest = 1.0f, dizzy = 0.0f, hand = 0.0f, pressed = 0.0f, caught = 0.0f, asked = 0.0f, steered = 0.0f;
        uint32_t blast = 0u;
        float hit = 0.0f; V before; // tests: what became of a car that was struck by a move
        bool fresh = true;
    };
    Car g_cars[8];
    std::atomic<float> g_smoke[8], g_brake[8];
    std::atomic<uint32_t> g_blasts{0u};
    V g_blastAt;
    float g_tell = 0.0f, g_clock = 0.0f;

    int placeOf(uint32_t car)
    {
        for (int i = 0; i < 8; ++i)
            if (g_cars[i].car == car)
                return i;
        for (int i = 0; i < 8; ++i)
            if (g_cars[i].car == 0u)
            {
                g_cars[i] = {};
                g_cars[i].car = car;
                return i;
            }
        for (Car &c : g_cars) // other cars than before: a new race
            c = {};
        g_cars[0].car = car;
        return 0;
    }
    V unit(V a) { const float l = length(a); return l > 1e-5f ? a * (1.0f / l) : V{0.0f, 1.0f, 0.0f}; }

    // Where wheels have rolled: the road, as far as anybody has been there. One sample for each cube of 4 m.
    struct Rolled { V at, up; bool on = false; };
    constexpr float kCube = 4.0f;
    constexpr uint32_t kRolled = 1u << 17;
    std::vector<Rolled> g_rolled;
    int g_rolledOn = -1;
    uint32_t cubeOf(int x, int y, int z) { return ((uint32_t(x) * 73856093u) ^ (uint32_t(y) * 19349663u) ^ (uint32_t(z) * 83492791u)) & (kRolled - 1u); }
    int cubes(float v) { return int(std::floor(v / kCube)); }
    void rolls(V at, V up)
    {
        if (const int track = srmods::track(); track != g_rolledOn || g_rolled.empty()) { g_rolled.assign(kRolled, {}); g_rolledOn = track; }
        g_rolled[cubeOf(cubes(at.x), cubes(at.y), cubes(at.z))] = {at, up, true};
    }
    // How high above that road a place is; false where nobody has been. way: out of the road.
    bool above(V p, float &high, V &way)
    {
        if (g_rolled.empty()) return false;
        float much = 0.0f, sum = 0.0f, near2 = 1e9f; V ups{}, first{};
        const int x = cubes(p.x), y = cubes(p.y), z = cubes(p.z);
        for (int pass = 0; pass < 2; ++pass) // the nearest one says which road; only what lies as it does counts
            for (int i = -1; i < 2; ++i) for (int j = -1; j < 2; ++j) for (int k = -1; k < 2; ++k)
            {
                const Rolled &r = g_rolled[cubeOf(x + i, y + j, z + k)];
                if (!r.on) continue;
                const V to = p - r.at; const float far2 = dot(to, to);
                if (far2 > 49.0f) continue;
                if (pass == 0) { if (far2 < near2) { near2 = far2; first = r.up; } continue; }
                if (dot(r.up, first) < 0.85f) continue;
                const float w = 1.0f / (0.5f + far2); much += w; sum += w * dot(to, r.up); ups = ups + r.up * w;
            }
        if (!(much > 0.0f)) return false;
        high = sum / much; way = unit(ups); return true;
    }
}

namespace srphysics
{
    float smoke(uint32_t car) { for (int i = 0; i < 8; ++i) if (g_cars[i].car == car) return g_smoke[i].load(std::memory_order_relaxed); return 0.0f; }
    float brakes(uint32_t car) { for (int i = 0; i < 8; ++i) if (g_cars[i].car == car) return g_brake[i].load(std::memory_order_relaxed); return 0.0f; }
    void blast(float x, float y, float z) { if (static const bool told = std::getenv("SR_FORCES") != nullptr; told) std::fprintf(stderr, "[blow] a car breaks\n"); g_blastAt = {x, y, z}; g_blasts.fetch_add(1u, std::memory_order_release); }

    // The game gives whoever is struck by a move always the same little turn, whoever struck it, how fast and from where. Here the one who strikes gives away
    // a part of what it brings: the struck one goes off the way it was hit, the harder the faster the two met and the heavier the other, turns about the
    // place where it was hit and tips over to that side; the one who strikes feels it too.
    // While a car tumbles the game's camera could dip under the road for one picture: everything behind the road was seen. It is held above where cars have rolled.
    void camera(uint8_t *rdram, uint32_t cam)
    {
        const Ram ram{rdram};
        if (cam < 0x100000u || cam >= 0x8000000u) return;
        static const bool old = std::getenv("SR_OLDCAMERA") != nullptr, tell = std::getenv("SR_TELLCAMERA") != nullptr; // tests
        const V p = ram.vec(cam + 0x60u); float high = 0.0f; V way{};
        const bool known = above(p, high, way);
        constexpr float least = 0.75f, soft = 0.22f;
        float up = 0.0f;
        if (known && high > -4.0f && high < 2.5f) up = least + soft * std::log1p(std::exp((high - least) / soft)) - high;
        if (tell) { static int n = 0; if (++n < 60000) std::fprintf(stderr, "[camera] %x %.2f at %.2f %.2f %.2f high %.2f up %.2f\n", cam, double(std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count() % 1000000) * 0.001, p.x, p.y, p.z, known ? high : 99.0f, up); }
        if (old || up < 0.002f) return;
        const V q = p + way * up; ram.put(cam + 0x60u, q.x); ram.put(cam + 0x64u, q.y); ram.put(cam + 0x68u, q.z);
    }
    // Where the camera of the race is going to stand. When the own car breaks the game pulls it back and lifts it straight up, whatever is there: it went into the road, into walls and
    // into loops, and for two seconds one saw the world from inside. Now it goes back the way it has come, where nothing stands, and only a little higher over the road.
    struct Trail { uint32_t turner = 0u; V at[256]; int n = 0; float broke = -1.0f, high = 1.6f, near = 6.0f, gone = 0.0f; V up, over, spot, look; bool blown = false; };
    static Trail trails[2];
    // Tests: a photographer's camera. SR_PHOTO names a file, each line: from which second of the race, where it stands, what it looks at.
    struct Shot { float when; V at, to; };
    const Shot *shot()
    {
        static const std::vector<Shot> all = [] { std::vector<Shot> a; if (const char *n = std::getenv("SR_PHOTO")) if (std::FILE *f = std::fopen(n, "r")) { Shot s; while (std::fscanf(f, "%f %f %f %f %f %f %f", &s.when, &s.at.x, &s.at.y, &s.at.z, &s.to.x, &s.to.y, &s.to.z) == 7) a.push_back(s); std::fclose(f); } return a; }();
        if (all.empty()) return nullptr;
        const Shot *best = nullptr; const float now = float(srweather::raceClock()); for (const Shot &s : all) if (s.when <= now) best = &s; return best;
    }
    void over(uint8_t *rdram, uint32_t turner, uint32_t up) // in a loop the game turned the picture upside down after a crash
    {
        static const bool old = std::getenv("SR_OLDEYE") != nullptr;
        if (shot()) { const Ram ram{rdram}; ram.put(up, 0.0f); ram.put(up + 4u, 1.0f); ram.put(up + 8u, 0.0f); return; }
        for (const Trail &t : trails)
            if (!old && turner && t.turner == turner && t.broke >= 0.0f && length(t.over) > 0.5f) { const Ram ram{rdram}; ram.put(up, t.over.x); ram.put(up + 4u, t.over.y); ram.put(up + 8u, t.over.z); }
    }
    void eye(uint8_t *rdram, uint32_t turner, uint32_t place)
    {
        static const bool old = std::getenv("SR_OLDEYE") != nullptr, tell = std::getenv("SR_TELLCAMERA") != nullptr; // tests
        const Ram ram{rdram};
        if (old || place < 0x100000u || place >= 0x8000000u) return;
        if (const Shot *const s = shot())
        {
            ram.put(place, s->at.x); ram.put(place + 4u, s->at.y); ram.put(place + 8u, s->at.z);
            if (const uint32_t cam = ram.word(turner + 0x4Cu); cam >= 0x100000u && cam < 0x8000000u) ram.put(cam + 0x30u, s->to.x), ram.put(cam + 0x34u, s->to.y), ram.put(cam + 0x38u, s->to.z);
            return;
        }
        Trail &t = trails[0].turner == turner || trails[0].turner == 0u ? trails[0] : trails[1]; if (t.turner != turner) { t = {}; t.turner = turner; }
        static const auto first = std::chrono::steady_clock::now(); const float now = std::chrono::duration<float>(std::chrono::steady_clock::now() - first).count();
        V e = ram.vec(place); uint32_t car = 0u; float near = 1e9f;
        const uint32_t race = ram.word(ram.word(0x5ED460u) + 0x30u), cars = race >= 0x100000u && race < 0x8000000u ? ram.word(race + 0x140u) : 0u, list = cars >= 0x100000u && cars < 0x8000000u ? ram.word(cars + 0x10u) : 0u;
        for (uint32_t k = 0; list >= 0x100000u && list < 0x8000000u && k < 16u; ++k)
        {
            const uint32_t c = ram.word(list + 4u * k); if (c < 0x100000u || c >= 0x8000000u) break;
            if (!(ram.word(c + KIND) & 0x40u)) continue;
            if (const float l = length(ram.vec(c + PLACE) - e); l < near) near = l, car = c;
        }
        const uint32_t state = car ? ram.word(car + 0x1A8u) : 2u;
        if ((state != 4u && state != 0u) || near > 400.0f) // only a car that broke (4, then 0): past the finish (6) the game shows it with cameras of its own, and those came through for one picture at a time
        {
            t.broke = -1.0f;
            float high = 0.0f; V way{}; // above the road also when it goes over a crest or the car rolls
            if (above(e, high, way) && high > -4.0f && high < 2.5f)
                if (const float up = 0.75f + 0.22f * std::log1p(std::exp((high - 0.75f) / 0.22f)) - high; up > 0.002f) { e = e + way * up; ram.put(place, e.x); ram.put(place + 4u, e.y); ram.put(place + 8u, e.z); }
            if (t.n && length(t.at[(t.n - 1) % 256] - e) > 90.0f) t.n = 0; // put somewhere else
            if (!t.n || length(t.at[(t.n - 1) % 256] - e) > 0.4f) t.at[t.n++ % 256] = e; // where it has been
            return;
        }
        if (!t.n) return;
        V own = ram.vec(car + PLACE);
        if (t.broke < 0.0f)
        {
            const V up = ram.vec(ram.word(car + 0x7Cu) + UP), from = t.at[(t.n - 1) % 256] - own; t.broke = now; t.gone = 0.0f; t.spot = own; t.blown = false; t.over = ram.vec(ram.word(turner + 0x4Cu) + 0x3Cu); t.look = ram.vec(ram.word(turner + 0x4Cu) + 0x30u); t.up = length(up) > 0.5f ? up : V{0.0f, 1.0f, 0.0f};
            t.high = std::clamp(dot(from, t.up), 1.2f, 2.6f); t.near = std::clamp(length(from), 4.0f, 12.0f); if (tell) std::fprintf(stderr, "[eye] car %x breaks: %.1f behind it, %.1f over it\n", car, t.near, t.high);
        }
        // Where it blows up the camera stays behind: what the game still moves after that is no car any more.
        if (state == 4u) { t.spot = own; if (const V u = ram.vec(ram.word(car + 0x7Cu) + UP), m = t.up + (u - t.up) * 0.05f; length(u) > 0.5f && length(m) > 0.1f) t.up = unit(m); }
        else { if (!t.blown && length(own - t.spot) < 12.0f) t.spot = own; t.blown = true; own = t.spot; }
        if (const V m = t.over + (t.up - t.over) * 0.04f; length(m) > 0.1f) t.over = unit(m);
        // It goes on after the car, on the very way the car takes, and falls back a little.
        if (const V c = own + t.up * t.high; t.gone < 75.0f) if (const float l = length(c - t.at[(t.n - 1) % 256]); l > 0.4f && l < 40.0f) { t.at[t.n++ % 256] = c; t.gone += l; }
        const float since = now - t.broke; float back = t.near + (15.0f - t.near) * (1.0f - std::exp(-since * 1.5f)); V before = own + t.up * t.high, q = before;
        if (t.gone >= 75.0f) before = q = t.at[(t.n - 1) % 256];
        for (int k = 1; k <= std::min(t.n, 250) && back > 0.0f; ++k) { const V a = t.at[(t.n - k) % 256]; const float l = length(a - before); if (l >= back) { q = before + (a - before) * (back / std::max(l, 1e-3f)); back = 0.0f; } else back -= l, before = q = a; }
        float high = 0.0f; V way{}; if (above(q, high, way) && high > -4.0f && high < 6.0f) q = q + way * (1.2f * (1.0f - std::exp(-since * 1.2f)) + std::max(0.0f, 0.9f - high));
        ram.put(place, q.x); ram.put(place + 4u, q.y); ram.put(place + 8u, q.z);
        // And it looks at the car, then at the place where it has blown up: the game looked at the road under the camera, and one saw asphalt for two seconds.
        if (const uint32_t cam = ram.word(turner + 0x4Cu); cam >= 0x100000u && cam < 0x8000000u)
        {
            const V to = t.spot + t.up * 1.1f, way1 = to - q; const float far1 = length(way1);
            if (far1 > 2.0f) { t.look = t.look + (to - t.look) * (1.0f - std::exp(-since * 2.2f)); ram.put(cam + 0x30u, t.look.x); ram.put(cam + 0x34u, t.look.y); ram.put(cam + 0x38u, t.look.z); }
        }
        if (tell) { static int n = 0; if (++n % 12 == 0 && n < 6000) std::fprintf(stderr, "[eye] state %u, %.2f s: the game wants %.1f %.1f %.1f, it stands at %.1f %.1f %.1f, %.1f from the car\n", state, since, e.x, e.y, e.z, q.x, q.y, q.z, length(ram.vec(car + PLACE) - q)); }
    }
    void blow(uint8_t *rdram, uint32_t kind, uint32_t by, uint32_t on, float points)
    {
        static const bool old = std::getenv("SR_OLDBLOW") != nullptr; // tests, to compare
        if (old || !by || !on || by == on) return; // (with both kinds of physics: it was asked for, and it is the same for everybody in a room)
        const Ram ram{rdram};
        const uint32_t at1 = ram.word(by + 0x7Cu), at2 = ram.word(on + 0x7Cu);
        if (at1 < 0x100000u || at1 >= 0x8000000u || at2 < 0x100000u || at2 >= 0x8000000u || ram.word(on + 0x1A8u) != 2u) return;
        const uint32_t b1 = ram.word(at1 + BODY), b2 = ram.word(at2 + BODY);
        if (b1 < 0x100000u || b1 >= 0x8000000u || b2 < 0x100000u || b2 >= 0x8000000u) return;
        struct Way { float push, lift, spin; }; // m/s away, m/s off the ground, turns of its own
        static constexpr Way ways[10] = {{6.0f, 0.5f, 0.0f}, {3.5f, -1.5f, 0.0f}, {4.0f, 1.5f, 0.0f}, {5.0f, 0.5f, 1.3f}, {8.0f, 1.0f, 0.0f}, // shunted, smacked down, tail tossed, spun, bashed with the turbo
                                         {7.0f, 0.8f, 0.9f}, {6.5f, 0.6f, 1.2f}, {9.0f, 1.6f, 0.3f}, {5.0f, 0.5f, 0.0f}, {3.5f, 0.3f, 0.0f}}; // round house, spin attack, torpedo, -, hard hit
        const Way &w = ways[std::min(kind, 9u)];
        const V up = ram.vec(at2 + UP), right = ram.vec(at2 + RIGHT), fwd = ram.vec(at2 + FORWARD), v1 = ram.vec(b1 + GOES), v2 = ram.vec(b2 + GOES);
        V from = ram.vec(by + PLACE) - ram.vec(on + PLACE); from = from - up * dot(from, up);
        static const bool far = std::getenv("SR_TESTHITS") != nullptr || std::getenv("SR_TESTSTRUCK") != nullptr; // tests: the two may be anywhere, so each time another side is taken
        if (static int n = 0; far && length(from) > 9.0f) { static const float sides[6][2] = {{2.0f, 0.3f}, {-2.0f, 1.5f}, {0.2f, -4.0f}, {1.8f, -2.5f}, {-1.9f, -0.4f}, {0.4f, 4.0f}}; const float *s = sides[n++ % 6]; from = right * s[0] + fwd * s[1]; }
        if (length(from) > 12.0f) return;
        const V rel0 = v1 - v2, rel = rel0 - up * dot(rel0, up);
        const float meet = length(rel);
        // Away from the other, and on the way the other came when it came fast.
        const V n = unit(unit(from) * -1.0f + (meet > 2.0f && dot(rel, from) < 0.0f ? rel * (std::min(meet, 20.0f) / 20.0f / meet) : V{}));
        const float closing = std::clamp(dot(rel, n), 0.0f, 30.0f), strong = std::clamp(points / 200.0f, 0.6f, 1.4f);
        const float m1 = std::clamp(ram.real(at1 + MASS), 100.0f, 20000.0f), m2 = std::clamp(ram.real(at2 + MASS), 100.0f, 20000.0f), heavy = std::clamp(2.0f * m1 / (m1 + m2), 0.6f, 1.4f);
        const float gets = std::min((w.push * strong + 0.40f * closing) * heavy, 18.0f);
        const V goes = n * gets + up * (w.lift * strong);
        const float side1 = dot(ram.vec(b1 + TURNING), up), spin = w.spin * strong * (side1 > 0.0f ? -1.0f : side1 < 0.0f ? 1.0f : dot(from, right) > 0.0f ? 1.0f : -1.0f);
        const V arm = right * std::clamp(dot(from, right), -1.0f, 1.0f) + fwd * std::clamp(dot(from, fwd), -2.2f, 2.2f) + up * 0.30f, turn = cross(arm, n * (gets * m2));
        const float yaw = std::clamp(dot(turn, up) / std::max(ram.real(b2 + INERTIA + 0x14u), 20.0f) * 0.30f + spin, -2.6f, 2.6f);
        const float roll = std::clamp(dot(turn, fwd) / std::max(ram.real(b2 + INERTIA + 0x28u), 20.0f) * 0.15f, -1.0f, 1.0f);
        const float nose = std::clamp(dot(turn, right) / std::max(ram.real(b2 + INERTIA), 20.0f) * 0.20f, -0.7f, 0.7f);
        if (!sronline::theirs(on))
        {
            ram.add(b2 + GOES, goes); ram.add(b2 + TURNING, up * yaw + fwd * roll + right * nose);
            for (Car &c : g_cars) if (c.car == on) { c.going = c.going + goes; c.rest = 0.0f; c.hit = 1.5f; c.before = v2; }
        }
        if (!sronline::theirs(by) && length(ram.vec(by + PLACE) - ram.vec(on + PLACE)) < 9.0f)
        {
            const V back = n * (-std::min(0.25f * gets * m2 / m1, 4.0f));
            ram.add(b1 + GOES, back);
            for (Car &c : g_cars) if (c.car == by) { c.going = c.going + back; c.rest = 0.0f; }
        }
        static const bool told = std::getenv("SR_FORCES") != nullptr;
        if (told) std::fprintf(stderr, "[blow] kind %u, %.0f points, met at %.1f m/s, weighs %.0f on %.0f: %x goes %.1f to the right %.1f ahead %.1f up, turns %.2f rolls %.2f nose %.2f\n", kind, points, closing, m1, m2, on, dot(goes, right), dot(goes, fwd), dot(goes, up), yaw, roll, nose);
    }
}

// The game calls this for each body in every step (0x33DA10), when its new speed is known and before it is moved.
// Two cars pressed into each other can make the sum of the contacts run away: one of them then goes at millions of m/s and is
// gone for a moment. Nothing here is ever faster than some 200 m/s, so such a body keeps the speed it had before.
void srOnlineMoves(uint8_t *rdram, uint32_t body); // sr_online.cpp
static void keepsPace(uint8_t *rdram, uint32_t body);
void srBodyMoves(uint8_t *rdram, uint32_t body) { keepsPace(rdram, body); srOnlineMoves(rdram, body); }
static void keepsPace(uint8_t *rdram, uint32_t body)
{
    struct Kept { uint32_t body = 0u; V goes, turns; };
    static Kept kept[32]; static int next = 0, told = 0;
    const Ram ram{rdram};
    const V goes = ram.vec(body + GOES), turns = ram.vec(body + TURNING);
    Kept *k = nullptr;
    for (Kept &o : kept) if (o.body == body) { k = &o; break; }
    const float speed = length(goes), spin = length(turns);
    if (speed < 400.0f && spin < 250.0f) // false too when it is no number at all
    {
        if (!k) { k = &kept[next]; next = (next + 1) % 32; k->body = body; }
        k->goes = goes; k->turns = turns;
        return;
    }
    const V back = k ? k->goes : V{}, turn = k ? k->turns : V{};
    ram.put(body + GOES, back.x); ram.put(body + GOES + 4u, back.y); ram.put(body + GOES + 8u, back.z);
    ram.put(body + TURNING, turn.x); ram.put(body + TURNING + 4u, turn.y); ram.put(body + TURNING + 8u, turn.z);
    if (told < 40) { ++told; std::fprintf(stderr, "[body] %x would go at %.0f m/s and turn at %.0f: it keeps %.0f m/s\n", body, speed, spin, length(back)); }
}

// How far the road (and what stands by it) is drawn. The game writes 1000 over what each track's file says; with the wide camera of
// high speed that is only some 460 m, so the next stretch of road was made before the driver's eyes, in every map.
void srWhoWrites(const void *place); // tests
void srRoadFar(uint8_t *rdram)
{
    // The long tracks in space are run once round, as in a room: a second lap of the temple would take another eleven minutes. (A survival race online counts its own.)
    if (const Ram r{rdram}; srmods::track() >= 8 && !srlobby::racing()) if (const uint32_t mode = r.word(0x5ED7A4u); mode >= 0x100000u && mode < 0x7FFFF00u) if (const uint32_t laps = r.word(mode + 0x98u); laps > 1u && laps < 20u) { const uint32_t one = 1u; std::memcpy(rdram + ((mode + 0x98u) & 0x7FFFFFCu), &one, 4); }
    static const char *t = std::getenv("SR_ROADFAR"); static constexpr float reach[3] = {6000.0f, 4200.0f, 3000.0f}; const float far_ = t ? float(std::atof(t)) : reach[std::min(srview::lighter(), 2u)]; // tests
    const Ram ram{rdram}; const float is = ram.real(0x5ECAA0u);
    if (std::fabs(is - 1000.0f) < 0.5f || is == reach[0] || is == reach[1] || is == reach[2] || t) ram.put(0x5ECAA0u, far_);
}
void srRange(uint8_t *rdram, uint32_t data, uint32_t cam) // the game asks which shape of a part is to be seen from here, by how far it is
{
    const Ram ram{rdram};
    static const bool tell = std::getenv("SR_TELLRANGE") != nullptr; // tests
    static constexpr float times[3] = {1.0f, 1.35f, 1.8f}; static const char *const ask = std::getenv("SR_RANGE"); const float w = ask ? float(std::atof(ask)) : times[std::min(srview::lighter(), 2u)]; // the camera's own number for it
    if (srmods::track() >= 7 && std::fabs(ram.real(cam + 0x144u) - w) > 0.001f) ram.put(cam + 0x144u, w);
    // In the storm of ice nothing is seen beyond some three kilometres (all but a hundredth of it is the colour of the air): none of its shapes is drawn then.
    static const bool all = std::getenv("SR_OLDRANGE") != nullptr; // tests: to compare
    if (const uint32_t count = ram.word(data + 0x34u), list = ram.word(data + 0x38u); (srmods::track() == 8 || (srmods::track() > 6 && std::getenv("SR_SEES"))) && !all && count > 0u && count < 12u && list >= 0x100000u)
    {
        const uint32_t last = list + (count - 1u) * 0x10u + 0xCu, is = ram.word(last); const bool mine = (is & 0xFFu) == 0x5Au && ram.real(last) < 1e18f;
        if (mine || ram.real(last) >= 1e18f)
        {
            const float storm = srweather::ownStorm(), sees = std::getenv("SR_SEES") ? float(std::atof(std::getenv("SR_SEES"))) : storm < 0.5f ? 1e19f : 250.0f + 4.6f * (5200.0f + (620.0f - 5200.0f) * storm);
            uint32_t to = 0u; const float far_ = sees * (sees < 1e18f ? w : 1.0f); std::memcpy(&to, &far_, 4); if (sees < 1e18f) to = (to & ~0xFFu) | 0x5Au;
            if (to != is) { float back; std::memcpy(&back, &to, 4); ram.put(last, back); }
        }
    }
    if (!tell) return;
    static int n = 0; ++n; static auto last = std::chrono::steady_clock::now(); static int round = 0;
    if (std::chrono::steady_clock::now() - last > std::chrono::seconds(4)) { last = std::chrono::steady_clock::now(); ++round; std::fprintf(stderr, "[range] round %d: %d asked\n", round, n); n = 0; }
    if (round % 3 == 0 && n < 700) { const V d = ram.vec(data + 0x20u) - ram.vec(cam + 0xA0u); const uint32_t list = ram.word(data + 0x38u); std::fprintf(stderr, "[range] %x far %.0f ball %.0f times %.3f, %u:", data, length(d), ram.real(data + 0x2Cu), ram.real(cam + 0x144u), ram.word(data + 0x34u)); for (uint32_t k = 0; k < ram.word(data + 0x34u) && k < 4u; ++k) std::fprintf(stderr, " %.0f-%.0f (%.0f-%.0f)", ram.real(list + 16u * k + 8u), ram.real(list + 16u * k + 12u), ram.real(list + 16u * k), ram.real(list + 16u * k + 4u)); std::fprintf(stderr, " at %.0f %.0f %.0f\n", ram.real(data + 0x20u), ram.real(data + 0x24u), ram.real(data + 0x28u)); }
}
void srShapes(uint8_t *rdram, uint32_t node, uint32_t view) // a node that shows one of its shapes is about to ask for it
{
    static const bool tell = std::getenv("SR_TELLSHAPES") != nullptr; // tests
    if (!tell) return;
    const Ram ram{rdram}; const uint32_t data = ram.word(node + 0x120u), cam = ram.word(view + 0x10u); if (!data) return;
    static std::map<uint32_t, int> kinds; static auto last = std::chrono::steady_clock::now(); static int round = 0; ++kinds[ram.word(data)];
    if (ram.word(data) != 0x5e6680u && round % 3 == 1 && kinds[ram.word(data)] < 260)
    {
        std::fprintf(stderr, "[shapes] node %x kind %x asks %x, on %u, shows %d of %u, cam %x times %.2f:", node, ram.word(data), ram.word(ram.word(data) + 0x50u), ram.byte(node + 0x124u), int(ram.word(node + 0x104u)), ram.word(node + 0xD8u) >> 16, cam, ram.real(cam + 0x144u));
        for (uint32_t k = 4; k < 0x44u; k += 4u) { const float r = ram.real(data + k); if (std::fabs(r) > 1e-3f && std::fabs(r) < 1e7f) std::fprintf(stderr, " %.1f", r); else std::fprintf(stderr, " %x", ram.word(data + k)); }
        std::fprintf(stderr, "\n");
    }
    if (std::chrono::steady_clock::now() - last > std::chrono::seconds(4)) { last = std::chrono::steady_clock::now(); ++round; for (const auto &[k, n] : kinds) std::fprintf(stderr, "[shapes] round %d: kind %x asked %d\n", round, k, n); kinds.clear(); }
}
void srCommands(uint8_t *rdram, float dt, uint32_t at) // at the start of each step of a car (0x4E23F0)
{
    const Ram ram{rdram};
    const uint32_t car = ram.word(at + DRIVER);
    if (car == 0u) return;
    // The game's road holds a car with the head down only from 45 m/s on (downforce_gravity_max_speed 30, _min_speed 15: nothing below 30). Who was put back before a screw or a loop
    // of the planets, or had just been struck, was slower, fell off and was put back before it again, over and over. There the road holds at any speed while the wheels touch it.
    if (static const bool old = std::getenv("SR_OLDHOLD") != nullptr; !old) // tests
    {
        const bool space = srmods::track() >= 7; const float most = ram.real(at + 0x5BCu);
        if (space && most > 0.0f) ram.put(at + 0x5BCu, -1.0f), ram.put(at + 0x5C0u, -2.0f);
        else if (!space && most == -1.0f) ram.put(at + 0x5BCu, 30.0f), ram.put(at + 0x5C0u, 15.0f);
    }
    if (!sronline::theirs(car)) srjumps::fly(rdram, dt, at, car, (ram.byte(car + KIND) & 0x40u) != 0u);
    static const char *const breaks = std::getenv("SR_TESTBREAK"); // tests: "second,second,..": the own car breaks then; where it and its state are, until it drives again
    if (breaks && (ram.byte(car + KIND) & 0x40u))
    {
        static float clock = 0.0f, said = 0.0f; static size_t next = 0; static uint32_t was = 99u; const uint32_t state = ram.word(car + 0x1A8u); clock = clock > 0.0f || state == 2u ? clock + dt : 0.0f;
        const char *p = breaks; for (size_t k = 0; p && k < next; ++k) { p = std::strchr(p, ','); if (p) ++p; }
        if (p && *p && clock > float(std::atof(p)) && state == 2u) { ++next; std::fprintf(stderr, "[break] %.2f the own car breaks\n", clock); srcalls::ask(0x4B8DB0u, car, 0u); }
        if (state != was || (state != 2u && clock > said)) { const V p2 = ram.vec(car + PLACE); float e[3] = {}; srweather::eyeNow(e); float high = 99.0f; V way{}; const bool known = above({e[0], e[1], e[2]}, high, way); std::fprintf(stderr, "[break] %.2f state %u at %.2f %.2f %.2f, eye %.2f %.2f %.2f, %.2f above\n", clock, state, p2.x, p2.y, p2.z, e[0], e[1], e[2], known ? high : 99.0f); was = state; said = clock + 0.25f; }
    }
    static const bool air = std::getenv("SR_TELLAIR") != nullptr; // tests: where the own car's wheels leave the road and come back to it
    if (air && (ram.byte(car + KIND) & 0x40u))
    {
        static float clock = 0.0f, said = -9.0f; static int was = -1; clock += dt; int on = 0;
        if (static bool set = false; !set && clock > 9.0f && std::getenv("SR_WHORAY")) { set = true; srWhoWrites(rdram + ((at + uint32_t(std::atoi(std::getenv("SR_WHORAY")))) & 0x7FFFFFCu)); } for (uint32_t k = 0; k < 4u; ++k) on += ram.byte(at + 0x7A4u + k) ? 1 : 0;
        if ((on > 0) != (was > 0) || clock > said + 0.25f) { said = clock; was = on; const V p = ram.vec(car + PLACE), g = ram.vec(at + GOING), u = ram.vec(at + UP); std::fprintf(stderr, "[air] %.2f wheels %d rays %.2f %.2f %.2f %.2f at %.1f %.1f %.1f going %.1f %.1f %.1f up %.2f %.2f %.2f state %u 48b %u\n", clock, on, ram.real(at + 4u), ram.real(at + 8u), ram.real(at + 12u), ram.real(at + 16u), p.x, p.y, p.z, g.x, g.y, g.z, u.x, u.y, u.z, ram.word(car + 0x1A8u), ram.byte(at + 0x48Bu)); }
    }
    static const bool tell = std::getenv("SR_TELLCOMMANDS") != nullptr; // tests: each command as the game has it for the own car, and what the car does
    if (!tell || !(ram.byte(car + KIND) & 0x40u)) return;
    struct What { const char *name; uint32_t place; int how; }; // how: 0 a number of the car's commands, 1 a byte of them, 2 a byte of the car's body, 3 a word of it
    static constexpr What whats[] = {{"hand", 0x44Cu, 0}, {"blow side", 0x49Cu, 0}, {"jump ahead", 0x450u, 0}, {"jump side", 0x448u, 0}, {"spin", 0x4A4u, 0}, {"spin held", 0x4A8u, 0}, {"buttons", 0x4B1u, 1},
        {"SPINS", 0x4A3u, 2}, {"ROLLS", 0x4A1u, 2}, {"BLOW", 0x4A4u, 2}, {"JUMPS", 0x491u, 2}, {"AIR", 0x48Bu, 2}, {"WALL", 0x490u, 2}, {"TURBO", 0x41Cu, 3}};
    const V going = ram.vec(at + GOING);
    static float last[std::size(whats)] = {}, since = 0.0f; since += dt;
    for (size_t k = 0; k < std::size(whats); ++k)
    {
        const What &w = whats[k];
        const float now = w.how == 0 ? ram.real(car + w.place) : w.how == 1 ? float(ram.byte(car + w.place)) : w.how == 2 ? float(ram.byte(at + w.place)) : float(ram.word(at + w.place));
        if (std::fabs(now - last[k]) < 0.3f) continue;
        last[k] = now;
        std::fprintf(stderr, "[cmd] %.2f %s = %.2f, %.1f m/s, across %.1f, state %u\n", since, w.name, now, dot(going, ram.vec(at + FORWARD)), dot(going, ram.vec(at + RIGHT)), ram.word(car + 0x1A8u));
    }
}

// The game calls this once for each car in every step of its physics (0x4DE030), before the forces are used.
void srDriven(uint8_t *rdram, float dt, uint32_t at)
{
    const Ram ram{rdram};
    const uint32_t car = ram.word(at + DRIVER), body = ram.word(at + BODY);
    if (car == 0u || body == 0u || !(dt > 1e-5f))
        return;
    const int i = placeOf(car);
    Car &c = g_cars[i];
    const bool better = srlobby::better(srcfg::get().physics), own = (ram.byte(car + KIND) & 0x40u) != 0u;
    const float mass = ram.real(at + MASS), pedal = std::clamp(ram.real(car + PEDAL), -1.0f, 1.0f), wet = srweather::wet();
    const V up = ram.vec(at + UP), right = ram.vec(at + RIGHT), fwd = ram.vec(at + FORWARD), going = ram.vec(at + GOING);
    const float along = dot(going, fwd), across = dot(going, right);
    int floor = 0;
    for (uint32_t k = 0; k < 4u; ++k)
        floor += ram.byte(at + WHEELS + k) != 0u;
    const float held = static_cast<float>(floor) * 0.25f;

    // The hand brake. The game reads its button and keeps it in the car, but in the game that was sold nothing used it: it only turned the camera to the back (the
    // triangle, as on the PS2; the brake itself is on the left stick, pressed in: a short press by mistake while steering does nothing). It holds the wheels at the back: they let go of the road, the car comes round faster than the steering wheel alone would take it and hangs at some forty degrees,
    // and it loses some speed. Let go of it, and the tyres bite again: the car goes where its nose points.
    static const char *const handTest = std::getenv("SR_HANDTEST"); // tests: "second,steering,for so long,how,second,...": the own car; how: 1 hand brake, 2 the pedal let go and pressed again, 3 only steering
    if (handTest && own)
    {
        static float since = 0.0f; const float was = since; since = ram.word(car + 0x1A8u) == 2u ? since + dt : 0.0f; int on = 0; float turn = 0.0f, done = 0.0f;
        for (const char *p = handTest; p && *p;) { float s = 0.0f, w = 0.0f, l = 0.0f, h = 1.0f; if (std::sscanf(p, "%f,%f,%f,%f", &s, &w, &l, &h) != 4) break; if (since > s && since < s + l) on = int(h), turn = w, done = since - s; for (int k = 0; k < 4 && p; ++k) if ((p = std::strchr(p, ','))) ++p; }
        if (on) { ram.put(car + 0x44Cu, on == 1 ? 1.0f : 0.0f); ram.put(car + 0x444u, turn); ram.put(car + PEDAL, on == 2 && done < 0.25f ? 0.0f : 1.0f); }
        if (int(since * 10.0f) != int(was * 10.0f)) std::fprintf(stderr, "[hand] %.1f hand %.0f steer %.2f along %.1f across %.1f turning %.2f slide %d drift %d %.2f floor %d up %.2f\n", since, ram.real(car + 0x44Cu), ram.real(car + 0x444u), along, across, dot(ram.vec(body + TURNING), up), ram.byte(at + 0x48Eu), ram.byte(at + 0x48Fu), ram.real(at + 0x31Cu), floor, up.y);
    }
    c.pressed = ram.real(car + 0x44Cu) > 0.1f ? c.pressed + dt : 0.0f;
    c.hand = towards(c.hand, own && c.pressed > 0.12f && ram.word(car + 0x1A8u) == 2u && !sronline::theirs(car) ? std::clamp(ram.real(car + 0x44Cu), 0.0f, 1.0f) : 0.0f, dt / 0.10f);
    const bool steady = own && floor >= 2 && !c.fresh && ram.byte(at + 0x48Bu) == 0u && ram.byte(at + 0x490u) == 0u && ram.byte(at + 0x4A3u) == 0u; // not in the air, in a move, along a wall or in a spin
    if (own)
    {
        const float now = ram.real(car + STEER);
        if (now != c.steered) c.asked = now; // the player's (or the computer's) own, written once for each picture
        const V flat = going - up * dot(going, up); const float fast = length(flat), angle = fast > 4.0f ? std::atan2(-across * (c.asked < 0.0f ? -1.0f : 1.0f), std::fabs(along)) : 0.0f; // how far it hangs out already, into the corner
        if (c.hand > 0.01f && steady)
        {
            c.caught = 0.55f * c.hand;
            const float room = 1.0f - std::clamp((angle - 0.50f) / 0.28f, 0.0f, 1.0f), rolls = std::clamp((along - 5.0f) / 12.0f, 0.0f, 1.0f);
            c.steered = c.asked * (1.0f + c.hand * rolls * (1.1f * room - 0.9f * (1.0f - room)));
            const float slows = std::min(c.hand * held * (13.0f - 5.0f * std::min(std::fabs(c.asked), 1.0f) + 7.0f * std::clamp(fast / 85.0f, 0.0f, 1.2f) + 9.0f * std::max(pedal, 0.0f) * (1.0f - std::min(std::fabs(c.asked), 1.0f))) * (1.0f - 0.35f * wet), fast / dt * 0.5f);
            if (fast > 0.3f) ram.add(body + FORCE, unit(flat) * (-slows * mass));
        }
        else
        {
            c.steered = c.asked;
            if (c.caught > 0.0f && steady && along > 8.0f) // the tyres bite: what went sideways goes ahead
            {
                const float bite = std::min(std::fabs(across) / dt * 0.5f, 62.0f * held * (1.0f - 0.35f * wet)) * (across > 0.0f ? -1.0f : 1.0f);
                ram.add(body + FORCE, (right * bite + fwd * (std::fabs(bite) * 0.45f)) * mass);
            }
            c.caught = std::max(c.caught - dt, 0.0f);
        }
        ram.put(car + STEER, c.steered);
        // A wet track holds less at the sides, and wheels that stand still hold little.
        const float grip = ram.real(at + SIDE_GRIP);
        if (std::fabs(grip - c.set) > 0.5f && !c.fresh) // the game has given it another one
            c.grip = grip;
        if (!c.fresh) ram.put(at + SIDE_GRIP, c.set = c.grip * (better ? 1.0f - 0.30f * wet : 1.0f) * (1.0f - 0.5f * c.hand));
    }
    // Lamps and tyres are drawn with either handling.
    c.brake = towards(c.brake, (pedal < -0.05f && along > 1.5f) ? -pedal : 0.0f, dt / 0.09f);
    g_brake[i].store(std::max(c.brake, c.hand * std::clamp(along / 9.0f, 0.0f, 1.0f)), std::memory_order_relaxed);
    const float rubs = held * (1.0f - std::min(wet * 2.0f, 1.0f)) * std::max(std::max(better ? c.brake * std::clamp((along - 22.0f) / 45.0f, 0.0f, 1.0f) : 0.0f, c.hand * std::clamp((length(going) - 12.0f) / 30.0f, 0.0f, 1.0f)), std::clamp((std::fabs(across) - 7.0f) / 14.0f, 0.0f, 1.0f));
    g_smoke[i].store(towards(g_smoke[i].load(std::memory_order_relaxed), rubs, dt / (rubs > 0.0f ? 0.12f : 0.45f)), std::memory_order_relaxed);

    if (floor >= 3) rolls(ram.vec(car + PLACE), up);
    { const V place = ram.vec(car + PLACE); srmotor::step(rdram, dt, car, pedal, along, across, held, c.brake, {place.x, place.y, place.z}, {going.x, going.y, going.z}, {right.x, right.y, right.z}); }

    // Tests: everything the game knows of a car, now and then.
    static std::FILE *const look = std::getenv("SR_ATLOOK") ? std::fopen(std::getenv("SR_ATLOOK"), "wb") : nullptr;
    if (static int n = 0; look && ++n % 61 == 0) { const uint32_t head[4] = {uint32_t(i), at, car, body}; std::fwrite(head, 4, 4, look); std::fwrite(rdram + (at & 0x7FFFFFFu), 1, 0x900, look); std::fwrite(rdram + (body & 0x7FFFFFFu), 1, 0x200, look); std::fwrite(rdram + (car & 0x7FFFFFFu), 1, 0x600, look); std::fflush(look); }

    // Tests: how the car goes, with either handling.
    static const bool tells = std::getenv("SR_FORCES") != nullptr;
    if (tells && own && !c.fresh)
    {
        g_clock += dt;
        if (g_clock >= g_tell)
        {
            g_tell = g_clock + 0.2f;
            V slope;
            for (uint32_t k = 0; k < 4u; ++k)
                slope = slope + ram.vec(at + 0x34u + k * 0x10u) * 0.25f;
            std::fprintf(stderr, "[force] t %.2f along %.1f across %.1f pedal %.2f brake %.2f pull %.1f side %.1f nose %.1f roll %.1f deg grip %.0f wet %.2f wheels %d\n", g_clock, along, across, pedal, c.brake, c.pull, c.side,
                std::asin(std::clamp(dot(slope, fwd), -1.0f, 1.0f)) * 57.3f, std::asin(std::clamp(dot(slope, right), -1.0f, 1.0f)) * 57.3f, ram.real(at + SIDE_GRIP), wet, floor);
        }
    }

    if (c.hit > 0.0f && tells && !c.fresh)
    {
        const float was = c.hit; c.hit -= dt;
        for (const float when : {1.45f, 1.2f, 0.9f, 0.5f, 0.0f})
            if (was > when && c.hit <= when) std::fprintf(stderr, "[blow] %x after %.2f s: along %.1f across %.1f, turning %.2f, floor %d, upright %.2f\n", car, 1.5f - c.hit, along, across, dot(ram.vec(body + TURNING), up), floor, up.y);
    }

    const V push = c.fresh ? V{} : going - c.going;
    c.going = going;
    c.rest += dt;
    const uint32_t blasts = g_blasts.load(std::memory_order_acquire);
    if (c.fresh)
    {
        c.fresh = false;
        c.blast = blasts;
        c.grip = c.set = ram.real(at + SIDE_GRIP);
        return;
    }
    if (!sronline::theirs(car)) srspace::drive(rdram, dt, at, car, body, own); else srspace::seen(rdram, car);
    if (!better || sronline::theirs(car))
        return;
    const float blow = length(push);

    // Brakes that bite: more at speed, when the air presses the car onto the track; less where it is wet or while wheels hang in the air.
    // (The game's own brakes take 22 m/s2 off whatever the track is like: in the wet a part of that is given back.)
    if (c.brake > 0.0f)
    {
        const float fast = std::clamp(along / 85.0f, 0.0f, 1.2f);
        const float slows = std::min(c.brake * held * ((9.0f + 17.0f * std::pow(fast, 1.2f)) * (1.0f - 0.32f * wet) * (own ? 1.0f : 0.35f) - 6.5f * wet), along / dt * 0.5f);
        ram.add(body + FORCE, fwd * (-slows * mass));
    }
    // The weight goes forward on the brakes, back on the throttle and outwards in a corner; the springs of the game carry it.
    const float gain = std::min(1.0f, dt / 0.07f);
    c.pull += ((blow < 2.0f ? std::clamp(dot(push, fwd) / dt, -45.0f, 45.0f) : 0.0f) - c.pull) * gain;
    c.side += ((blow < 2.0f ? std::clamp(dot(push, right) / dt, -45.0f, 45.0f) : 0.0f) - c.side) * gain;
    if (floor >= 3)
    {
        const V force = fwd * (c.pull * mass * 0.62f) + right * (c.side * mass * 0.22f);
        ram.add(body + TORQUE, cross(up * -1.0f, force));
    }
    // Struck: the blow turns the car about the place where it came in, and takes some of its speed.
    // (What comes from below is the track after a jump, and is for the springs.)
    const V aside = push - up * dot(push, up);
    const float hit = length(aside);
    if (hit > 2.5f && blow < 70.0f && c.rest > 0.22f && std::fabs(along) + hit > 6.0f)
    {
        c.rest = 0.0f;
        const V from = unit(aside) * -1.0f, where = ram.vec(car + PLACE);
        float ahead = 1.5f; // a wall meets the nose first
        const uint32_t race = ram.word(ram.word(0x5ED460u) + 0x30u), cars = ram.word(race + 0x140u), count = std::min(ram.word(cars + 0xCu), 8u), list = ram.word(cars + 0x10u);
        for (uint32_t k = 0; k < count; ++k)
        {
            const uint32_t other = ram.word(list + k * 4u);
            const V rel = ram.vec(other + PLACE) - where;
            if (other != car && length(rel) < 6.5f)
                ahead = std::clamp(dot(rel, fwd) * 0.6f, -2.0f, 2.0f);
        }
        const V arm = right * std::clamp(dot(from, right) * 1.4f, -1.0f, 1.0f) + fwd * ahead + up * -0.25f;
        const V turn = cross(arm, aside * mass);
        const float share = own ? 0.34f : 0.26f;
        const float most = 1.5f + std::clamp((hit - 9.0f) * 0.09f, 0.0f, 1.4f); // a hard knock turns and tips it further
        const float yaw = std::clamp(dot(turn, up) / ram.real(body + INERTIA + 0x14u) * share, -most, most);
        const float roll = std::clamp(dot(turn, fwd) / std::max(ram.real(body + INERTIA + 0x28u), 20.0f) * share * 0.35f, -0.74f * most, 0.74f * most);
        const float nose = std::clamp(dot(turn, right) / ram.real(body + INERTIA) * share, -0.6f, 0.6f);
        ram.add(body + TURNING, up * yaw + fwd * roll + right * nose);
        const float lost = std::clamp((hit - 5.0f) * 0.009f, 0.0f, 0.18f);
        ram.add(body + GOES, fwd * (-along * lost));
        static const bool told = std::getenv("SR_FORCES") != nullptr;
        if (told)
            std::fprintf(stderr, "[force] car %d struck %.1f m/s, ahead %.1f: turns %.2f rolls %.2f nose %.2f, loses %.0f%%\n", i, hit, ahead, yaw, roll, nose, lost * 100.0f);
    }
    // A car that blows up throws the ones around it aside.
    if (blasts != c.blast)
    {
        c.blast = blasts;
        const V rel = ram.vec(car + PLACE) - g_blastAt;
        const float far = length(rel);
        if (far > 1.0f && far < 11.0f)
        {
            const float hard = 5.5f * (1.0f - far / 11.0f);
            ram.add(body + GOES, (rel - up * dot(rel, up)) * (hard / far) + up * (hard * 0.35f));
            ram.add(body + TURNING, fwd * (dot(rel, right) > 0.0f ? -0.5f : 0.5f) * (hard / 5.5f));
        }
    }
}
