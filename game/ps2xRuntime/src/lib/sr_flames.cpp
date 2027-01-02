#include "sr_flames.h"
#include "sr_config.h"
#include "sr_garage.h"
#include "sr_physics.h"
#include "sr_view.h"
#include "../../../../pgs/parallel-gs/gs/sr_weather_data.hpp"
#include <chrono>
#include <thread>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

bool srRacing();
namespace
{
    uint8_t *g_ram = nullptr;
    uint32_t word(uint32_t a) { uint32_t v; std::memcpy(&v, g_ram + (a & 0x7FFFFFCu), 4); return v; }
    float real(uint32_t a) { const uint32_t w = word(a); float v; std::memcpy(&v, &w, 4); return std::isfinite(v) ? v : 0.0f; }
    uint8_t byte(uint32_t a) { return g_ram[a & 0x7FFFFFFu]; }

    struct V { float x = 0.0f, y = 0.0f, z = 0.0f; };
    V operator+(V a, V b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
    V operator-(V a, V b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
    V operator*(V a, float k) { return {a.x * k, a.y * k, a.z * k}; }
    float dot(V a, V b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
    float length(V a) { return std::sqrt(dot(a, a)); }
    V unit(V a) { const float l = length(a); return l > 1e-6f ? a * (1.0f / l) : V{0.0f, 0.0f, 1.0f}; }
    V vec(uint32_t a) { return {real(a), real(a + 4u), real(a + 8u)}; }
    float mix(float a, float b, float t) { return a + (b - a) * t; }
    float near01(float x) { return std::clamp(x, 0.0f, 1.0f); }
    void ease(float &now, float to, float dt, float up, float down) { now += (to - now) * (1.0f - std::exp(-dt / (to > now ? up : down))); }

    // Where the car was: x, y and z are the ways of its own space, with its scale.
#include "sr_v2.inl"
    struct Pose
    {
        float time = 0.0f;
        V at, x, y, z, going, wheel[2];
        V middle() const { return at + unit(y) * 0.4475f; } // of the car
        V point(V c) const { return at + x * c.x + y * c.y + z * c.z; }
    };
    Pose between(const Pose &a, const Pose &b, float t)
    {
        const auto m = [t](V p, V q) { return p + (q - p) * t; };
        Pose r;
        r.time = mix(a.time, b.time, t);
        r.at = m(a.at, b.at); r.x = m(a.x, b.x); r.y = m(a.y, b.y); r.z = m(a.z, b.z); r.going = m(a.going, b.going);
        r.wheel[0] = m(a.wheel[0], b.wheel[0]); r.wheel[1] = m(a.wheel[1], b.wheel[1]);
        return r;
    }

    constexpr int Kept = 64, MaxNozzles = 6;
    struct Fire
    {
        uint32_t car = 0u;
        bool own = false;
        float last = 0.0f, seen = 0.0f;     // times of the game
        float brake = 0.0f, power = 0.0f, boost = 0.0f, kick = 0.0f, pop = 0.0f, popIn = -1.0f, ground = 0.0f, onGround = 1.0f;
        float step = 0.0f;
        float gone = 0.0f, rolled = 0.0f;   // how far the gas and the car have gone, metres
        bool boosting = false, pushing = false;
        int nozzles = 0;
        V nozzle[MaxNozzles];
        float wide[MaxNozzles] = {};
        Pose past[Kept];
        int newest = -1, count = 0;
        float seed = 0.0f;
        uint32_t node = 0u; bool away = false; // where it hangs in the scene; hidden, as the camera is inside it

        const Pose &back(int i) const { return past[(newest - i + Kept * 2) % Kept]; }
        Pose at(float ago) const // ago < 0: what comes
        {
            const Pose &now = back(0);
            if (count < 2)
                return now;
            if (ago <= 0.0f)
                return between(back(1), now, 1.0f - ago / std::max(now.time - back(1).time, 1e-3f));
            const float when = now.time - ago;
            for (int i = 1; i < count; ++i)
                if (back(i).time <= when)
                {
                    const float wide = back(i - 1).time - back(i).time;
                    return between(back(i), back(i - 1), wide > 1e-6f ? (when - back(i).time) / wide : 1.0f);
                }
            return back(count - 1);
        }
    };
    Fire g_fires[12]; // as many as there are cars: with eight places the twelve of a race alone threw each other out, every picture
    float g_now = 0.0f;
    std::atomic<int> g_missed{100}; // pictures without the weather's drawing

    void hide(uint32_t node)
    {
        if (node < 0x100000u || node >= 0x8000000u)
            return;
        g_ram[(node + 0xC4u) & 0x7FFFFFFu] |= 1u;
    }
    bool boosts(uint32_t body)
    {
        const uint32_t kind = word(body + 0x41Cu);
        return (kind != 0u && kind < 4u) || word(body + 0x4E4u) != 0u;
    }
    // The picture shows a car where its node stands now, and is seen from where the camera stands now: measured, to the millimetre. Until 3.1.2 both were thought to be
    // one step further; with steady pictures that is the same for all and nobody sees it, with uneven ones everything that is ours trembled around the cars.
    float lead(const Fire &f) { static const bool old = std::getenv("SR_OLDSTEPS") != nullptr; return old && f.count > 1 ? std::max(f.back(0).time - f.back(1).time, 1e-3f) : 0.0f; }

    Fire *of(uint32_t car, bool make)
    {
        Fire *oldest = &g_fires[0];
        for (Fire &f : g_fires)
        {
            if (f.car == car)
                return &f;
            if (f.seen < oldest->seen)
                oldest = &f;
        }
        if (!make)
            return nullptr;
        *oldest = Fire{};
        oldest->car = car;
        oldest->seed = std::fmod(static_cast<float>(car >> 4) * 0.618f, 37.0f);
        return oldest;
    }
    // Fire is never still: some slow and some fast shaking, another one for every nozzle.
    float shake(float t, float seed)
    {
        return 0.42f * std::sin(t * 23.0f + seed * 5.1f) * std::sin(t * 9.7f + seed) + 0.33f * std::sin(t * 57.0f + seed * 2.3f) + 0.25f * std::sin(t * 101.0f + seed * 7.7f) * std::sin(t * 31.0f);
    }
}

namespace srflames
{
    bool ours()
    {
        static const bool off = std::getenv("SR_OLDFIRE") != nullptr;
        return !off && srcfg::get().modern && srRacing() && g_missed.load(std::memory_order_relaxed) < 30;
    }

    void drawn(bool yes)
    {
        g_missed.store(yes ? 0 : std::min(g_missed.load(std::memory_order_relaxed) + 1, 1000), std::memory_order_relaxed);
    }

    bool take(uint8_t *rdram, uint32_t it, float time)
    {
        g_ram = rdram;
        const uint32_t car = word(it + 0x14u), body = word(car + 0x7Cu), node = word(it + 0xCu), list = word(it + 0x68u);
        if (!srRacing() || node < 0x100000u || body < 0x100000u)
            return false;
        Fire &f = *of(car, true);
        const bool own = (byte(car + 0x4B0u) & 0x40u) != 0u;
        static const bool full = std::getenv("SR_BOOSTS") != nullptr; // tests: always one ready
        if (full && own)
        {
            const uint32_t two = 2u;
            std::memcpy(rdram + ((word(car + 0x1A4u) + 0x58u) & 0x7FFFFFCu), &two, 4);
        }
        static const bool fragile = std::getenv("SR_FRAGILE") != nullptr; // tests: the next blow blows a car up
        if (fragile)
        {
            const uint32_t health = (word(car + 0x1A4u) + 0x64u) & 0x7FFFFFCu;
            const float little = std::min(real(health), 0.002f);
            std::memcpy(rdram + health, &little, 4);
        }
        const float dt = time - f.last;
        if (dt < 0.0f || dt > 0.5f)
            f.count = 0, f.boost = f.kick = f.pop = 0.0f;
        f.last = f.seen = time;
        f.node = node;
        g_now = time;
        f.own = own;

        // The way it stands. Its three ways follow each other, four numbers each.
        Pose p;
        const float scale = real(node + 0xACu);
        p.time = time;
        p.at = vec(node + 0xA0u);
        p.x = vec(node + 0x70u) * scale;
        p.y = vec(node + 0x80u) * scale;
        p.z = vec(node + 0x90u) * scale;
        // This is already where the car will be drawn: its own place, 0x88, and its wheels are a step behind that.
        const V place = vec(car + 0x88u), middle = p.middle();
        if (f.count == 0 || dt > 1e-5f)
            f.step = dt;
        p.going = vec(car + 0x60u);
        p.wheel[0] = middle + (vec(car + 0xDCu) - place);
        p.wheel[1] = middle + (vec(car + 0xE8u) - place);
        if (f.count > 0 && length(p.at - f.back(0).at) > 8.0f + 150.0f * std::clamp(p.time - f.back(0).time, 0.0f, 0.1f)) // (a fast car goes more than eight metres between two pictures of a slow computer)
            f.count = 0; // put somewhere else
        if (f.count == 0 || dt > 1e-5f)
        {
            f.newest = (f.newest + 1) % Kept;
            f.past[f.newest] = p;
            f.count = std::min(f.count + 1, Kept);
        }
        else
            f.past[f.newest] = p;

        f.nozzles = static_cast<int>(std::min<uint32_t>(word(it + 0x64u), MaxNozzles));
        for (int i = 0; i < f.nozzles; ++i)
        {
            const uint32_t g = word(list + static_cast<uint32_t>(i) * 4u);
            f.nozzle[i] = vec(g + 8u);
            f.wide[i] = real(g + 0x20u) * scale;
        }

        // How hard it burns.
        const float step = std::clamp(dt, 0.0f, 0.05f), pedal = real(car + 0x440u), fast = length(p.going);
        const bool on = byte(word(body + 0x8B4u) + 4u) != 0u, boosting = boosts(body), pushing = pedal > 0.1f;
        ease(f.power, !on ? 0.0f : pushing ? 1.0f : pedal < -0.1f ? 0.05f : 0.16f, step, 0.11f, 0.20f);
        ease(f.boost, boosting ? 1.0f : 0.0f, step, 0.05f, 0.32f);
        if (boosting && !f.boosting)
            f.kick = 1.0f; // it bursts out, then settles
        f.kick *= std::exp(-step / 0.24f);
        ease(f.brake, (srphysics::brakes(car) > 0.12f || pedal < -0.1f) && fast > 9.0f ? 1.0f : 0.0f, step, 0.05f, 0.22f);
        // Fuel that is left burns behind the car when the foot leaves the pedal.
        if (f.pushing && !pushing && f.power > 0.7f && fast > 15.0f)
            f.popIn = 0.07f;
        if (f.popIn > 0.0f && (f.popIn -= step) <= 0.0f)
        {
            f.pop = f.pop > 0.0f || f.power < 0.3f ? 0.6f : 1.0f;
            f.popIn = f.pop > 0.9f ? 0.16f : -1.0f;
        }
        f.pop *= std::exp(-step / 0.075f);
        f.boosting = boosting;
        f.pushing = pushing;
        int down = 0;
        for (uint32_t i = 0; i < 4u; ++i)
            down += byte(body + 0x7A4u + i) != 0u;
        ease(f.onGround, down >= 2 ? 1.0f : 0.0f, step, 0.03f, 0.03f);
        ease(f.ground, boosting && fast > 12.0f ? 1.0f : 0.0f, step, 0.06f, 0.22f);
        f.gone = std::fmod(f.gone + step * (9.0f + 14.0f * f.power + 16.0f * f.boost), 512.0f);
        f.rolled = std::fmod(f.rolled + step * fast, 512.0f);

        static const bool told = std::getenv("SR_FLAMELOG") != nullptr;
        static int n = 0;
        if (told && own && ++n % 12 == 0)
        {
            const V a = p.point(f.nozzle[0]);
            const V fwd = unit((vec(car + 0xC4u) + vec(car + 0xD0u)) - (vec(car + 0xDCu) + vec(car + 0xE8u)));
            std::fprintf(stderr, "[flame] t %.3f dt %.4f pedal %.0f boosting %d left %.2f power %.2f boost %.2f kick %.2f pop %.2f wheels %d speed %.1f nozzle %.2f behind %.2f up, out %.2f ours %d\n", time, dt, pedal, boosting, real(body + 0x530u), f.power, f.boost, f.kick, f.pop, down, fast, dot(place - a, fwd), dot(a - place, vec(car + 0xF4u)), dot(unit(p.z), fwd), ours());
        }
        if (!ours())
            return false;
        hide(word(it + 0x10u));
        hide(word(it + 0x50u));
        hide(word(it + 0x38u));
        return true;
    }

    bool wheels(uint8_t *rdram, uint32_t it)
    {
        g_ram = rdram;
        const uint32_t nodes = word(it + 0x74u);
        static uint32_t hidden[16] = {};
        const auto slot = [&]() -> uint32_t * { for (uint32_t &h : hidden) if (h == it || h == 0u) return &h; return nullptr; }();
        const bool take = ours() && nodes >= 0x100000u && slot;
        if (!take && !(slot && *slot == it))
            return false;
        for (uint32_t i = 0; i < 4u; ++i)
        {
            const uint32_t node = word(nodes + i * 4u);
            if (node < 0x100000u || node >= 0x8000000u)
                continue;
            if (take)
                hide(node);
            else
                g_ram[(node + 0xC4u) & 0x7FFFFFFu] &= 0xFEu;
        }
        *slot = take ? it : 0u;
        return false; // it still remembers the way, so that the game's own can come back at any time
    }

    bool place(uint32_t car, float (&out)[3])
    {
        const Fire *f = of(car, false);
        if (!f || f->count < 2 || g_now - f->seen > 0.05f)
            return false;
        const V at = f->at(-lead(*f)).middle();
        out[0] = at.x; out[1] = at.y; out[2] = at.z;
        return true;
    }

    // Right behind mine at the start, or after a blow, the camera came to stand inside the car of somebody else: the whole screen was
    // the inside of its paint. Such a car is not drawn until the camera is out of it again.
    // With two players on one screen both halves show the same cars: it goes only while the other player does not see it, behind their
    // back or far away.
    void inside(uint8_t *rdram, const float (&eyes)[2][3], const float (&dirs)[2][3], uint32_t count)
    {
        g_ram = rdram;
        static const int slow = std::getenv("SR_TESTSLOW") ? std::atoi(std::getenv("SR_TESTSLOW")) : 0; if (slow) { static uint32_t n = 0; n = n * 1103515245u + 12345u; std::this_thread::sleep_for(std::chrono::milliseconds(slow / 2 + int((n >> 16) % uint32_t(slow + 1)))); } // tests: a computer that makes fewer pictures, unevenly
        static const bool old = std::getenv("SR_OLDINSIDE") != nullptr, alone = std::getenv("SR_OLDSPLIT") != nullptr, tell = std::getenv("SR_TELLINSIDE") != nullptr; // tests
        // A car that comes by at 130 m/s is through the camera in two or three pictures, and hidden only from the one after that in which it was
        // found there: the whole screen was dark for a moment. Where it is going to be in the next pictures counts too.
        static const bool late = std::getenv("SR_OLDAHEAD") != nullptr; // tests
        static V eyeWas[2], eyeGoes[2]; static float clockWas = 0.0f, slowest = 0.02f; const float gone = g_now - clockWas;
        if (gone > 0.0005f) { slowest = std::clamp(std::max(gone, slowest * 0.97f), 0.006f, 0.05f); for (uint32_t k = 0; k < count && k < 2u; ++k) { const V e{eyes[k][0], eyes[k][1], eyes[k][2]}, v = (e - eyeWas[k]) * (1.0f / gone); eyeGoes[k] = gone < 0.2f && length(v) < 260.0f ? v : V{}; eyeWas[k] = e; } clockWas = g_now; }
        const float ahead = late ? 0.0f : slowest * 3.2f;
        if (static const float each = std::getenv("SR_TESTPASS") ? float(std::atof(std::getenv("SR_TESTPASS"))) : 0.0f; each > 0.0f && g_now > 5.0f) // tests: every so many seconds one of the others goes right through the camera, much faster than it
        {
            static float next = 0.0f; static size_t who = 0;
            if (g_now > next)
            {
                next = g_now + each; const V look = unit(V{dirs[0][0], dirs[0][1], dirs[0][2]}), e{eyes[0][0], eyes[0][1], eyes[0][2]};
                for (size_t i = 0; i < std::size(g_fires); ++i) { Fire &f = g_fires[who++ % std::size(g_fires)]; if (!f.car || f.own || f.count < 2) continue; static const char *const only = std::getenv("SR_TESTPASSCAR"); if (only && (f.car == 0x14ec7a0u) != (*only == '1')) continue; const uint32_t body = word(word(f.car + 0x7Cu) + 0x754u); if (body < 0x100000u || body >= 0x8000000u) continue;
                    const V at = e - look * 15.0f + V{0.0f, -0.5f, 0.0f}, goes = eyeGoes[0] + look * 110.0f; const auto put = [&](uint32_t a, V v) { std::memcpy(g_ram + (a & 0x7FFFFFCu), &v, 12); }; put(body + 0x98u, at); put(body + 0xE8u, goes); std::fprintf(stderr, "[pass] car %x thrown through the camera at %.2f\n", f.car, g_now); break; }
            }
        }
        for (Fire &f : g_fires)
        {
            if (!f.car || f.own || f.node < 0x100000u || f.node >= 0x8000000u) continue;
            bool in = false;
            if ((count == 1u || (count == 2u && !alone)) && !old && f.count >= 1 && g_now - f.seen < 0.1f)
            {
                bool seen = false;
                const Pose p = f.at(-lead(f));
                static const float wide = std::getenv("SR_TESTINSIDE") ? static_cast<float>(std::atof(std::getenv("SR_TESTINSIDE"))) : 0.0f; // tests: so many metres round the car count as inside
                const float more = (f.away ? 0.35f : 0.0f) + wide;
                for (uint32_t k = 0; k < count; ++k)
                {
                const V rel = V{eyes[k][0], eyes[k][1], eyes[k][2]} - p.middle();
                const V ax = unit(p.x), ay = unit(p.y), az = unit(p.z), meets = k < 2u ? eyeGoes[k] - f.back(0).going : V{}; const int parts = std::clamp(int(length(meets) * ahead) + 1, 1, 24);
                bool here = false; for (int i = 0; i <= parts && !here; ++i) { const V r = rel + meets * (ahead * float(i) / float(parts)); here = std::fabs(dot(r, ax)) < 1.75f + more && std::fabs(dot(r, az)) < 3.1f + more && std::fabs(dot(r, ay) - 0.60f) < 1.80f + more; } // (what is nearer than the glass of the camera is seen from inside too)
                in = in || here; seen = seen || (!here && dot(rel, V{dirs[k][0], dirs[k][1], dirs[k][2]}) < 3.0f && length(rel) < (f.away ? 40.0f : 45.0f));
                }
                in = in && !seen;
            }
            static double said = 0.0; static int lines = 0;
            if (const V near8 = f.count ? V{eyes[0][0], eyes[0][1], eyes[0][2]} - f.back(0).at : V{99.0f, 0.0f, 0.0f}; tell && length(near8) < 9.0f && lines < 40 && std::abs(g_now - said) > 0.25) { said = g_now; ++lines; const Pose p = f.at(0.0f); const V rel = V{eyes[0][0], eyes[0][1], eyes[0][2]} - p.middle(); std::fprintf(stderr, "[inside] car %x node %x flags %x one %d count %d now %.3f seen %.2f ago, eye beside %.2f, above %.2f, along %.2f\n", f.car, f.node, word(f.node + 0xC4u), int(count == 1u), f.count, g_now, g_now - f.seen, dot(rel, unit(p.x)), dot(rel, unit(p.y)), dot(rel, unit(p.z))); }
            if (static const bool near9 = std::getenv("SR_TELLNEAR") != nullptr; near9 && f.count >= 2 && g_now - f.seen < 0.1f) // tests: who is round the camera, every picture, and whether that one was drawn
            {
                const Pose p = f.at(0.0f); const V r = V{eyes[0][0], eyes[0][1], eyes[0][2]} - p.middle(); const float a = dot(r, unit(p.x)), b = dot(r, unit(p.y)), c = dot(r, unit(p.z));
                if (std::fabs(a) < 4.0f && std::fabs(b) < 3.5f && std::fabs(c) < 7.0f) std::fprintf(stderr, "[near] %.3f car %x beside %.2f above %.2f along %.2f, meets at %.0f, was %s, now %s\n", g_now, f.car, a, b, c, length(eyeGoes[0] - f.back(0).going), f.away ? "hidden" : "SHOWN", in ? "hidden" : "shown");
                if (std::fabs(a) < 4.0f && std::fabs(b) < 3.5f && std::fabs(c) < 7.0f) { const uint32_t body = word(word(f.car + 0x7Cu) + 0x754u), root9 = word(f.car + 0xACu); const V m = p.middle(), pl = vec(f.car + 0x88u), bo = body >= 0x100000u && body < 0x8000000u ? vec(body + 0x98u) : V{}, rt = root9 >= 0x100000u && root9 < 0x8000000u ? vec(root9 + 0xA0u) : V{}, nd = vec(f.node + 0xA0u);
                    std::fprintf(stderr, "[where] eye %.1f %.1f %.1f; drawn %.1f %.1f %.1f; place %.1f %.1f %.1f; body %.1f %.1f %.1f; node %x %.1f %.1f %.1f; root %x %.1f %.1f %.1f flags %x\n", eyes[0][0], eyes[0][1], eyes[0][2], m.x, m.y, m.z, pl.x, pl.y, pl.z, bo.x, bo.y, bo.z, f.node, nd.x, nd.y, nd.z, root9, rt.x, rt.y, rt.z, word(root9 + 0xC4u)); }
            }
            if (static const bool parts9 = std::getenv("SR_TELLPARTS") != nullptr; parts9 && f.car == 0x14ec7a0u && f.count && length(V{eyes[0][0], eyes[0][1], eyes[0][2]} - f.back(0).at) < 8.0f) // tests: everything of the scene that stands round the camera
            {
                static int turn9 = 0; if (turn9++ % 3 == 0) { const V e{eyes[0][0], eyes[0][1], eyes[0][2]}; const uint32_t kinds[2] = {word(f.node), word(word(f.car + 0xACu))}; std::fprintf(stderr, "[parts] %.3f kinds %x %x\n", g_now, kinds[0], kinds[1]);
                    for (uint32_t a = 0x1000000u; a < 0x1F00000u; a += 16u) if (const uint32_t w = word(a); w == kinds[0] || w == kinds[1]) { const V at = vec(a + 0xA0u); const float gap = length(at - e); if (gap < 3.6f) std::fprintf(stderr, "[parts]   %x kind %x flags %x gap %.2f parent %x %x %x %x\n", a, w, word(a + 0xC4u), gap, word(a + 4u), word(a + 8u), word(a + 12u), word(a + 16u)); } }
            }
            const uint32_t root = word(f.car + 0xACu); // the whole car: what the game itself looks its pieces up in when one breaks
            if (in) hide(root);
            else if (f.away && root >= 0x100000u && root < 0x8000000u) g_ram[(root + 0xC4u) & 0x7FFFFFFu] &= 0xFEu;
            if (tell && in && !f.away)
            {
                std::fprintf(stderr, "[inside] root %x kind %x flags %x, node %x kind %x; names %s %s %s\n", root, word(root), word(root + 0xC4u), f.node, word(f.node), reinterpret_cast<const char *>(g_ram + 0x5BFD32u), reinterpret_cast<const char *>(g_ram + 0x5BFD3Cu), reinterpret_cast<const char *>(g_ram + 0x5BFD46u));
                for (uint32_t k = 0; k < 0x120u; k += 32u) { std::fprintf(stderr, "[inside]  +%03x", k); for (uint32_t j = 0; j < 32u; j += 4u) std::fprintf(stderr, " %08x", word(root + k + j)); std::fprintf(stderr, "\n"); }
            }
            if (tell && in != f.away) std::fprintf(stderr, in ? "[inside] the camera is in a car: hidden, %.1f and %.1f m away\n" : "[inside] out of it: shown, %.1f and %.1f m away\n", length(V{eyes[0][0], eyes[0][1], eyes[0][2]} - f.back(0).at), length(V{eyes[1][0], eyes[1][1], eyes[1][2]} - f.back(0).at));
            f.away = in;
        }
    }

    bool fill(ParallelGS::WeatherData &d, const uint32_t *cars)
    {
        uint32_t fires = 0u;
        // Which of the cars is a new version: it alone has its nozzles there. Its glass and its base shine in another way.
        d.fires[3] = 0u;
        std::memset(d.led, 0, sizeof d.led); std::memset(d.streak, 0, sizeof d.streak);
        static const bool none = std::getenv("SR_NOSTREAK") != nullptr; const bool plain = none || std::min(srcfg::get().detail, srview::details()) < 50u; // tests; and where the card has to be spared
        for (const Fire &f : g_fires)
        {
            const Look *look = nullptr; float best = 1.0f;
            if (f.car) for (const Look &l : kLooks) if (l.nozzles == f.nozzles)
            {
                const float near = std::abs(std::abs(f.nozzle[0].x) - l.nozzle[0]) / 0.02f + std::abs(f.nozzle[0].z - l.nozzle[2]) / 0.05f + (l.car ? std::abs(f.nozzle[0].y - l.nozzle[1]) / 0.03f : 0.0f);
                if (near < best) best = near, look = &l;
            }
            if (look) for (uint32_t i = 0; i < d.place2[3] && i < 12u; ++i) if (cars[i] == f.car) { d.fires[3] |= 1u << i; for (int k = 0; k < 3; ++k) d.dome[i][k] = look->glass[k], d.domeSize[i][k] = look->size[k]; d.dome[i][3] = look->glass[3];
                static const float reach[25][2] = {{1.44f, 1.40f}, {1.53f, 1.61f}, {1.44f, 1.73f}, {1.30f, 1.54f}, {1.31f, 1.40f}, {1.39f, 1.41f}, {1.39f, 1.40f}, {1.55f, 1.45f}, {1.60f, 1.44f}, {1.53f, 1.68f}, {1.42f, 1.75f}, {1.27f, 1.40f}, {1.28f, 1.51f}, {1.91f, 2.09f}, {1.48f, 1.73f}, {1.35f, 1.97f}, {1.32f, 1.40f}, {1.41f, 1.41f}, {1.39f, 1.60f}, {1.44f, 1.84f}, {1.75f, 1.76f}, {1.37f, 1.54f}, {1.53f, 1.61f}, {1.50f, 1.71f}, {1.62f, 1.89f}}; // half of its width and its height above the middle of the wheels: more than the old cars have
                if (look->car >= 0 && look->car < 25) d.domeSize[i][3] = std::floor(reach[look->car][0] * 100.0f + 0.5f) + reach[look->car][1] * 0.1f;
                if (plain || f.count < 2 || g_now - f.seen > 0.05f || f.away) continue;
                float own[3] = {kLed[look->car][0], kLed[look->car][1], kLed[look->car][2]}; srgarage::lights(look->car, own);
                for (int k = 0; k < 3; ++k) d.led[i][k] = own[k] * std::sqrt(own[k]); // deeper than the lamp itself
                d.led[i][3] = (1.0f + 0.30f * f.boost) * f.onGround;
                const float ahead = lead(f), life = 0.20f + 0.06f * f.boost, fast = near01((length(f.back(0).going) - 9.0f) / 20.0f);
                const auto rear = [&](float ago, float low) { const Pose p = f.at(ago); return p.middle() + unit(p.z) * 2.25f - unit(p.y) * low; };
                const V now = rear(-ahead, 0.12f), half = rear(life * 0.5f - ahead, 0.34f), end = rear(life - ahead, 0.42f); if (length(end - now) < 1.0f) continue;
                const V *const at[3] = {&now, &half, &end}; const float much[3] = {f.brake * fast, f.boost * fast, 0.60f};
                for (int k = 0; k < 3; ++k) d.streak[i][k][0] = at[k]->x, d.streak[i][k][1] = at[k]->y, d.streak[i][k][2] = at[k]->z, d.streak[i][k][3] = much[k]; }
        }
        const auto put = [](float (&out)[4], V v, float w) { out[0] = v.x; out[1] = v.y; out[2] = v.z; out[3] = w; };
        const uint32_t room = static_cast<uint32_t>(std::size(d.fire));
        // The player's first, then the others from the nearest.
        const V eye{d.view[0].position[0], d.view[0].position[1], d.view[0].position[2]}, eye2{d.view[1].position[0], d.view[1].position[1], d.view[1].position[2]};
        const auto away = [&](const Fire &f) { const float a = length(f.back(0).at - eye); return d.place2[2] > 1u ? std::min(a, length(f.back(0).at - eye2)) : a; };
        const Fire *order[12];
        int many = 0;
        for (const Fire &f : g_fires)
            if (f.car && f.count > 1 && g_now - f.seen < 0.05f && f.seen <= g_now)
                order[many++] = &f;
        std::sort(order, order + many, [&](const Fire *a, const Fire *b) { return away(*a) < away(*b); });
        for (int k = 0; k < many; ++k)
        {
            const Fire &f = *order[k];
            const float far = away(f);
            if (far > 420.0f || (f.power < 0.01f && f.boost < 0.01f && f.pop < 0.01f))
                continue;
            const float ahead = lead(f);
            const Pose next = f.at(-ahead);
            int which = -1;
            for (int i = 0; i < static_cast<int>(d.place2[3]); ++i)
                if (cars[i] == f.car)
                    which = i;
            if (which < 0)
                continue;
            const V behind = unit(next.z), up = unit(next.y);
            const float fast = length(next.going), t = g_now;
            // Far away the nozzles of a car are one flame.
            const bool one = far > 45.0f || f.nozzles < 2;
            V centre;
            float wide = 0.0f;
            for (int i = 0; i < f.nozzles; ++i)
                centre = centre + f.nozzle[i] * (1.0f / static_cast<float>(f.nozzles)), wide += f.wide[i] * f.wide[i];
            const int jets = f.nozzles == 0 ? 0 : one ? 1 : f.nozzles;
            V glow;
            float lit = 0.0f;
            for (int i = 0; i < jets && fires < room; ++i)
            {
                const V c = one ? centre : f.nozzle[i];
                const float hole = std::clamp(one ? std::sqrt(wide) : f.wide[i], 0.05f, 0.26f), seed = f.seed + static_cast<float>(i) * 3.7f, move = shake(t, seed);
                const float size = std::clamp(hole / 0.085f, 0.75f, 1.7f);
                float reach = (mix(0.36f, 1.15f, f.power) * mix(0.85f, 1.10f, near01(fast / 80.0f)) + 2.0f * f.boost + 1.15f * f.kick * f.boost + 0.75f * f.pop) * size;
                reach *= 1.0f + 0.13f * move;
                // The gas goes on the way the car was going when it left; the car turns, brakes or spins and it does not.
                const float life = 0.075f + 0.055f * f.boost + 0.02f * f.pop, out = reach / life;
                const V from = next.point(c) + behind * 0.09f; // the lip of the pipe reaches a little further
                const auto gas = [&](float ago)
                {
                    const Pose was = f.at(ago);
                    V to = was.point(c) + was.going * (ago * 0.985f) + unit(was.z) * (out * ago);
                    to = to + V{0.0f, 1.0f, 0.0f} * (0.5f * 22.0f * near01(1.0f - fast / 30.0f) * ago * ago);
                    // Measured from the newest place, then moved to where the next picture has the nozzle.
                    const V rel = to - f.back(0).point(c), along = behind * dot(rel, behind);
                    // It bends in a turn, but softly: thrown against a wall the car stops at once and the fire stood out at its side.
                    V side = (rel - along) * 1.15f;
                    const float most = 0.40f * reach * (ago / life);
                    side = side * (1.0f / (1.0f + length(side) / std::max(most, 1e-4f)));
                    return from + along + side;
                };
                const V half = gas(life * 0.5f), end = gas(life);
                // The fire of somebody else who goes by right over the camera filled the screen for one picture: it goes out as it comes that near.
                float clear = 1.0f;
                static const bool blinds = std::getenv("SR_OLDNEARFIRE") != nullptr; // tests
                if (!f.own && !blinds && far < 30.0f)
                {
                    const auto gap = [&](V e, V p, V q) { const V w = q - p; const float k = near01(dot(e - p, w) / std::max(dot(w, w), 1e-4f)); return length(e - (p + w * k)); };
                    float least = std::min(gap(eye, from, half), gap(eye, half, end));
                    if (d.place2[2] > 1u) least = std::min({least, gap(eye2, from, half), gap(eye2, half, end)});
                    clear = near01((least - 1.3f) / 2.2f); clear = clear * clear * (3.0f - 2.0f * clear);
                    if (clear < 0.02f) continue;
                }
                auto &o = d.fire[fires++];
                put(o.a, from, hole * (0.95f + 0.22f * f.boost + 0.20f * f.kick + 0.9f * f.pop) * (1.0f + 0.06f * move));
                put(o.b, half, clear * std::min(1.35f, 0.42f + 0.50f * f.power + 0.35f * f.boost + 0.30f * f.pop) * (1.0f + 0.08f * move));
                put(o.c, end, near01(f.boost + 0.35f * f.kick));
                o.d[0] = f.gone * (0.9f + 0.05f * static_cast<float>(i)); o.d[1] = seed; o.d[2] = 0.0f; o.d[3] = f.pop;
                glow = glow + (from + half) * 0.5f;
                lit = std::max(lit, (0.16f * f.power + 0.85f * f.boost + 0.45f * f.kick + 0.65f * f.pop) * (1.0f + 0.16f * move) * std::min(size, 1.25f));
            }
            if (jets > 0)
                put(d.flare[which], glow * (1.0f / static_cast<float>(jets)) + up * 0.05f, lit);
            // Fire on the track behind the wheels while the turbo burns.
            const float hot = f.ground * f.onGround;
            for (int i = 0; i < 2 && hot > 0.02f && fires < room; ++i)
            {
                const float life = 0.20f * mix(0.35f, 1.0f, f.ground);
                const V low = up * -0.02f;
                const V from = f.at(-ahead).wheel[i] + low, half = f.at(life * 0.5f - ahead).wheel[i] + low, end = f.at(life - ahead).wheel[i] + low;
                if (length(end - from) < 0.8f)
                    continue;
                auto &o = d.fire[fires++];
                put(o.a, from, 0.17f);
                put(o.b, half, hot);
                put(o.c, end, f.boost);
                o.d[0] = f.rolled; o.d[1] = f.seed + 11.0f + static_cast<float>(i) * 5.0f; o.d[2] = 1.0f;
                // up, in one number each
                put(d.fireUp[fires - 1u], up, 0.0f);
            }
        }
        d.fires[0] = fires;
        static const char *parts = std::getenv("SR_FIREPARTS"); // tests: leaves parts out, to see what each costs
        d.fires[1] = parts ? static_cast<uint32_t>(std::atoi(parts)) : 0u;
        return fires > 0u || (d.fires[3] != 0u && !plain);
    }
}
