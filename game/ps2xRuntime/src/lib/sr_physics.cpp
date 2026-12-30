// Speed Racer port: what the improved handling adds to the game's own physics (an ODE world; one body for each car).
// The game works out engine, springs, grip and contacts; this adds brakes that bite, weight that moves forward and back,
// less grip on a wet track, and cars that are turned by where they are struck. Nothing here runs with the original handling.
#include "sr_physics.h"
#include "sr_motor.h"
#include "sr_lobby.h"
#include "sr_config.h"
#include "sr_weather.h"
#include "sr_online.h"
#include <algorithm>
#include <atomic>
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
        uint32_t word(uint32_t a) const { uint32_t v; std::memcpy(&v, at + (a & 0x3FFFFFCu), 4); return v; }
        float real(uint32_t a) const { float v; std::memcpy(&v, at + (a & 0x3FFFFFCu), 4); return v; }
        uint8_t byte(uint32_t a) const { return at[a & 0x3FFFFFFu]; }
        V vec(uint32_t a) const { return {real(a), real(a + 4u), real(a + 8u)}; }
        void put(uint32_t a, float v) const { std::memcpy(at + (a & 0x3FFFFFCu), &v, 4); }
        void add(uint32_t a, V v) const { put(a, real(a) + v.x), put(a + 4u, real(a + 4u) + v.y), put(a + 8u, real(a + 8u) + v.z); }
    };
    // Of the game's car.
    enum : uint32_t { SPEED = 0x15Cu, PLACE = 0x88u, UP = 0x170u, RIGHT = 0x180u, FORWARD = 0x190u, GOING = 0x1A0u, MASS = 0x570u, SIDE_GRIP = 0x624u, DRIVER = 0x750u, BODY = 0x754u, WHEELS = 0x7A4u };
    // Of a body of ODE.
    enum : uint32_t { INERTIA = 0x34u, GOES = 0xE8u, TURNING = 0xF8u, FORCE = 0x108u, TORQUE = 0x118u };

    // Of the driver, who is also the car of the race's list.
    enum : uint32_t { PEDAL = 0x440u, KIND = 0x4B0u };

    struct Car
    {
        uint32_t car = 0u;
        V going, struck;
        float brake = 0.0f, pull = 0.0f, side = 0.0f, grip = 0.0f, set = 0.0f, rest = 1.0f, dizzy = 0.0f;
        uint32_t blast = 0u;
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
}

namespace srphysics
{
    float smoke(uint32_t car) { for (int i = 0; i < 8; ++i) if (g_cars[i].car == car) return g_smoke[i].load(std::memory_order_relaxed); return 0.0f; }
    float brakes(uint32_t car) { for (int i = 0; i < 8; ++i) if (g_cars[i].car == car) return g_brake[i].load(std::memory_order_relaxed); return 0.0f; }
    void blast(float x, float y, float z) { g_blastAt = {x, y, z}; g_blasts.fetch_add(1u, std::memory_order_release); }
}

// The game calls this for each body in every step (0x33DA10), when its new speed is known and before it is moved.
// Two cars pressed into each other can make the sum of the contacts run away: one of them then goes at millions of m/s and is
// gone for a moment. Nothing here is ever faster than some 200 m/s, so such a body keeps the speed it had before.
void srBodyMoves(uint8_t *rdram, uint32_t body)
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

    // Lamps and tyres are drawn with either handling.
    c.brake = towards(c.brake, pedal < -0.05f && along > 1.5f ? -pedal : 0.0f, dt / 0.09f);
    g_brake[i].store(c.brake, std::memory_order_relaxed);
    const float rubs = held * (1.0f - std::min(wet * 2.0f, 1.0f)) * std::max(better ? c.brake * std::clamp((along - 22.0f) / 45.0f, 0.0f, 1.0f) : 0.0f, std::clamp((std::fabs(across) - 7.0f) / 14.0f, 0.0f, 1.0f));
    g_smoke[i].store(towards(g_smoke[i].load(std::memory_order_relaxed), rubs, dt / (rubs > 0.0f ? 0.12f : 0.45f)), std::memory_order_relaxed);

    { const V place = ram.vec(car + PLACE); srmotor::step(rdram, dt, car, pedal, along, across, held, c.brake, {place.x, place.y, place.z}, {going.x, going.y, going.z}, {right.x, right.y, right.z}); }

    // Tests: everything the game knows of a car, now and then.
    static std::FILE *const look = std::getenv("SR_ATLOOK") ? std::fopen(std::getenv("SR_ATLOOK"), "wb") : nullptr;
    if (static int n = 0; look && ++n % 61 == 0) { const uint32_t head[4] = {uint32_t(i), at, car, body}; std::fwrite(head, 4, 4, look); std::fwrite(rdram + (at & 0x3FFFFFFu), 1, 0x900, look); std::fwrite(rdram + (body & 0x3FFFFFFu), 1, 0x200, look); std::fwrite(rdram + (car & 0x3FFFFFFu), 1, 0x600, look); std::fflush(look); }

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
    // A wet track holds less at the sides.
    if (own)
    {
        const float now = ram.real(at + SIDE_GRIP);
        if (std::fabs(now - c.set) > 0.5f) // the game has given it another one
            c.grip = now;
        c.set = c.grip * (1.0f - 0.30f * wet);
        ram.put(at + SIDE_GRIP, c.set);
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
        const float yaw = std::clamp(dot(turn, up) / ram.real(body + INERTIA + 0x14u) * share, -1.5f, 1.5f);
        const float roll = std::clamp(dot(turn, fwd) / std::max(ram.real(body + INERTIA + 0x28u), 20.0f) * share * 0.35f, -1.1f, 1.1f);
        const float nose = std::clamp(dot(turn, right) / ram.real(body + INERTIA) * share, -0.6f, 0.6f);
        ram.add(body + TURNING, up * yaw + fwd * roll + right * nose);
        const float lost = std::clamp((hit - 5.0f) * 0.008f, 0.0f, 0.12f);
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
