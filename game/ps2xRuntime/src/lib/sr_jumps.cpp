// See sr_jumps.h.
#include "sr_jumps.h"
#include "sr_calls.h"
#include "sr_mods.h"
#include "sr_weather.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
namespace
{
    struct V { float x = 0.0f, y = 0.0f, z = 0.0f; };
    V operator+(V a, V b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
    V operator-(V a, V b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
    V operator*(V a, float f) { return {a.x * f, a.y * f, a.z * f}; }
    float dot(V a, V b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
    V cross(V a, V b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
    float length(V a) { return std::sqrt(dot(a, a)); }
    V unit(V a) { const float l = length(a); return l > 1e-6f ? a * (1.0f / l) : V{}; }
    V turned(V a, V round, float by) { const float c = std::cos(by), s = std::sin(by); return a * c + cross(round, a) * s + round * (dot(round, a) * (1.0f - c)); }
    struct Ram
    {
        uint8_t *at;
        uint32_t word(uint32_t a) const { uint32_t v; std::memcpy(&v, at + (a & 0x7FFFFFCu), 4); return v; }
        void word(uint32_t a, uint32_t v) const { std::memcpy(at + (a & 0x7FFFFFCu), &v, 4); }
        float real(uint32_t a) const { float v; std::memcpy(&v, at + (a & 0x7FFFFFCu), 4); return v; }
        uint8_t byte(uint32_t a) const { return at[a & 0x7FFFFFFu]; }
        V vec(uint32_t a) const { return {real(a), real(a + 4u), real(a + 8u)}; }
        void put(uint32_t a, float v) const { std::memcpy(at + (a & 0x7FFFFFCu), &v, 4); }
        void put(uint32_t a, V v) const { put(a, v.x), put(a + 4u, v.y), put(a + 8u, v.z); }
    };
    enum : uint32_t { PLACE = 0x88u, STATE = 0x1A8u, STEER = 0x444u, UP = 0x170u, FORWARD = 0x190u, BODY = 0x754u, WHEELS = 0x7A4u, GOES = 0xE8u, TURNING = 0xF8u, MIDDLE = 0x98u };
    // Turns a body of ODE as it stands: its quaternion (w first) and its three rows.
    void turnBody(const Ram &ram, uint32_t body, V axis, float by)
    {
        const float h = by * 0.5f, s = std::sin(h); const float a[4] = {std::cos(h), axis.x * s, axis.y * s, axis.z * s}, b[4] = {ram.real(body + 0xD8u), ram.real(body + 0xDCu), ram.real(body + 0xE0u), ram.real(body + 0xE4u)};
        float q[4] = {a[0] * b[0] - a[1] * b[1] - a[2] * b[2] - a[3] * b[3], a[0] * b[1] + a[1] * b[0] + a[2] * b[3] - a[3] * b[2], a[0] * b[2] - a[1] * b[3] + a[2] * b[0] + a[3] * b[1], a[0] * b[3] + a[1] * b[2] - a[2] * b[1] + a[3] * b[0]};
        const float l = std::sqrt(q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3]); if (!(l > 0.5f && l < 2.0f)) return;
        for (float &v : q) v /= l;
        const float w = q[0], x = q[1], y = q[2], z = q[3], m[3][3] = {{1 - 2 * (y * y + z * z), 2 * (x * y - w * z), 2 * (x * z + w * y)}, {2 * (x * y + w * z), 1 - 2 * (x * x + z * z), 2 * (y * z - w * x)}, {2 * (x * z - w * y), 2 * (y * z + w * x), 1 - 2 * (x * x + y * y)}};
        for (uint32_t k = 0; k < 4u; ++k) ram.put(body + 0xD8u + 4u * k, q[k]);
        for (uint32_t k = 0; k < 9u; ++k) ram.put(body + 0xA8u + 16u * (k / 3u) + 4u * (k % 3u), m[k / 3u][k % 3u]);
    }
    struct Line { const float (*p)[6]; int n; };
#include "sr_jumps_places.inl"
#include "sr_space_places.inl"
    constexpr int kEdge = 6; // that many points of road before and after the hole
    struct Ring { float way, side; };
    struct Jump { Line line; V middle; float round = 0.0f, length = 0.0f; float at[140]; int rings = 0; Ring ring[9]; }; // rings: the cars float over this one and go through them (Black Hole)
    Jump g_jumps[16]; int g_many = -1, g_track = 0;
    V place(const Jump &j, int k) { const float *p = j.line.p[std::clamp(k, 0, j.line.n - 1)]; return {p[0], p[1], p[2]}; }
    V above(const Jump &j, int k) { const float *p = j.line.p[std::clamp(k, 0, j.line.n - 1)]; return {p[3], p[4], p[5]}; }
    V point(const Jump &j, float way, V &up, V &ahead);
    bool along(const Jump &j, V p, float &way, V &off, int &near);
    void read()
    {
        const int t = srmods::track(); if (t == g_track && g_many >= 0) return;
        g_track = t; g_many = 0; const Line *l = nullptr; int n = 0;
        if (t == 7) l = kJumps7, n = int(std::size(kJumps7)); else if (t == 8) l = kJumps8, n = int(std::size(kJumps8)); else if (t == 9) l = kJumps9, n = int(std::size(kJumps9)); else if (t == 10) l = kJumps10, n = int(std::size(kJumps10));
        for (int k = 0; k < n && k < int(std::size(g_jumps)); ++k)
        {
            Jump &j = g_jumps[g_many++]; j.line = l[k]; float w = 0.0f; V mid{};
            for (int i = 0; i < j.line.n; ++i) { if (i) w += length(place(j, i) - place(j, i - 1)); if (i < int(std::size(j.at))) j.at[i] = w; mid = mid + place(j, i) * (1.0f / float(j.line.n)); }
            j.middle = mid; j.length = w; j.round = 0.0f; for (int i = 0; i < j.line.n; ++i) j.round = std::max(j.round, length(place(j, i) - mid));
            j.rings = 0; if (t == 10 && w > 600.0f) for (const V &r : kRing)
            {
                float way = 0.0f; V off, up, ahead; int near = 0; if (j.rings >= int(std::size(j.ring)) || !along(j, r, way, off, near) || length(off) > 40.0f) continue;
                point(j, way, up, ahead); j.ring[j.rings++] = {way, dot(off, unit(cross(up, ahead)))};
            }
        }
    }
    // Where a place stands along a jump's line: metres from its first point, and how far beside and above it. False: nowhere near.
    bool along(const Jump &j, V p, float &way, V &off, int &near)
    {
        if (length(p - j.middle) > j.round + 90.0f) return false;
        float least = 1e18f; near = 0; for (int i = 0; i < j.line.n; ++i) if (const V d = place(j, i) - p; dot(d, d) < least) least = dot(d, d), near = i;
        if (least > 130.0f * 130.0f) return false;
        const V t = unit(place(j, near + 1) - place(j, near - 1)); const float f = dot(p - place(j, near), t); way = j.at[near] + f; off = p - place(j, near) - t * f;
        if ((near == 0 && f < 0.0f) || (near == j.line.n - 1 && f > 0.0f)) return false;
        return true;
    }
    V point(const Jump &j, float way, V &up, V &ahead)
    {
        int k = 0; while (k < j.line.n - 2 && j.at[k + 1] < way) ++k;
        const float f = std::clamp((way - j.at[k]) / std::max(j.at[k + 1] - j.at[k], 0.01f), 0.0f, 1.0f); const V a = place(j, k), b = place(j, k + 1);
        up = unit(above(j, k) * (1.0f - f) + above(j, k + 1) * f); ahead = unit(unit(b - place(j, k - (k > 0))) * (1.0f - f) + unit(place(j, k + 2) - a) * f); return a + (b - a) * f;
    }
    // How far beside the middle the rings stand there: from one to the next without a corner.
    float beside(const Jump &j, float way)
    {
        float w0 = j.at[kEdge], s0 = 0.0f;
        for (int k = 0; k <= j.rings; ++k)
        {
            const float w1 = k < j.rings ? j.ring[k].way : j.at[j.line.n - 1 - kEdge], s1 = k < j.rings ? j.ring[k].side : 0.0f;
            if (way < w1) { const float f = std::clamp((way - w0) / std::max(w1 - w0, 1.0f), 0.0f, 1.0f); return s0 + (s1 - s0) * f * f * (3.0f - 2.0f * f); }
            w0 = w1, s0 = s1;
        }
        return 0.0f;
    }
    struct Flight
    {
        uint32_t car = 0u, body = 0u; int jump = -1, way = 1; bool lands = false, there = false; // there: above the other road already
        float t = 0.0f, whole = 1.0f, began = 0.0f, side = 0.0f, lean = 0.0f, last = 0.0f, rolls = 0.0f, since = 0.0f, fast = 0.0f;
        float slide = 0.0f, slides = 0.0f, nose = 0.0f, noses = 0.0f, swing = 0.0f, swings = 0.0f, bank = 0.0f, banks = 0.0f; // what the player does with it: metres to the left, nose down, nose to the left, leaning to the left; and how fast each goes
        V blow; float ended = 9.0f, met = 0.0f; // what something from outside did to its speed, for the sparks and the thump; how long ago it came down
        V was; V drift; int again = 0; float first = 0.0f, lately = 0.0f; // what of its speed is the player's own; how often its way was worked out anew; how long the first was to take
        V swayed; bool sways = false; // where the player's hand had put it beside its way, a step before
        V from, goes, goal, ends, ahead0, up0, ahead1, up1, set;
    };
    Flight g_flights[16];
    void plan(Flight &f, const Jump &j, V p, V v, float off)
    {
        // It comes down a little behind the edge of the other road, as far beside its middle as it is now, and along that road: a curve that leaves as the car goes now and ends as the
        // road there runs, a little into it. With the speed it has, and what it wins by falling.
        V up, ahead; const float to = f.way > 0 ? j.at[j.line.n - 1 - kEdge] + 22.0f : j.at[kEdge] - 22.0f; const V b = point(j, to, up, ahead); ahead = ahead * float(f.way);
        f.up1 = up; f.ahead1 = ahead; const V right = unit(cross(up, ahead)); f.goal = b + right * std::clamp(off, -8.5f, 8.5f) + up * 0.58f;
        const float left = std::max(f.way > 0 ? to - f.began : f.began - to, length(f.goal - p)), low = 42.0f; if (length(v) < low) v = unit(length(v) > 6.0f ? v : f.ahead0) * low;
        const float fast = length(v), drop = p.y - f.goal.y, end = std::clamp(std::sqrt(std::max(fast * fast + 2.0f * 9.0f * drop, 0.0f)), std::min(fast * 0.72f, 58.0f), std::max(fast, 128.0f));
        f.from = p; f.goes = v; f.ends = ahead * end - up * std::min(3.5f + 0.02f * end, 6.0f); f.whole = std::max(left / (0.5f * (fast + end)), 0.25f); f.t = 0.0f;
    }
    V placeAt(const Flight &f, float t) { const float s = std::clamp(t / f.whole, 0.0f, 1.0f), s2 = s * s, s3 = s2 * s; return f.from * (2.0f * s3 - 3.0f * s2 + 1.0f) + f.goes * ((s3 - 2.0f * s2 + s) * f.whole) + f.goal * (3.0f * s2 - 2.0f * s3) + f.ends * ((s3 - s2) * f.whole); }
    V speedAt(const Flight &f, float t) { const float s = std::clamp(t / f.whole, 0.0f, 1.0f), s2 = s * s; return (f.from - f.goal) * ((6.0f * s2 - 6.0f * s) / f.whole) + f.goes * (3.0f * s2 - 4.0f * s + 1.0f) + f.ends * (3.0f * s2 - 2.0f * s); }
}
namespace
{
    // In the air the player has the car in hand: left and right swing the nose, lean it and push it aside; nose down it falls sooner and faster, nose up it floats longer.
    // Everything has its weight: it starts slowly, goes on a little after the stick is let go and comes to rest by itself.
    void hands(Flight &f, float dt, float steer, float pitch, float s)
    {
        const auto spring = [dt](float &at, float &goes, float to, float quick, float damp) { goes += ((to - at) * quick * quick - goes * 2.0f * damp * quick) * dt; at += goes * dt; };
        // In the last second before the other road the car turns to lie as that road lies, over its middle part: whoever holds the stick to the end still comes down on four wheels.
        const float left = f.whole - f.t, takes = std::clamp(f.since / 0.25f, 0.0f, 1.0f), n = 1.0f - std::clamp((left - 0.40f) / 0.85f, 0.0f, 1.0f), near_ = n * n * (3.0f - 2.0f * n);
        spring(f.swing, f.swings, steer * 0.42f * takes * (1.0f - 0.88f * near_), 4.2f + 3.0f * near_, 0.62f + 0.28f * near_);
        spring(f.bank, f.banks, steer * 0.58f * takes * (1.0f - 0.95f * near_), 5.0f + 3.0f * near_, 0.58f + 0.32f * near_);
        spring(f.nose, f.noses, pitch * 0.36f * takes * (1.0f - 0.92f * near_), 3.6f + 3.6f * near_, 0.66f + 0.24f * near_);
        f.slides += (steer * 24.0f * takes * (1.0f - near_) - f.slides * (1.5f + 3.5f * near_)) * dt; f.slide += f.slides * dt;
        const float room = 5.0f + 6.5f * std::clamp((left - 0.45f) / 1.6f, 0.0f, 1.0f), most = room - f.side, least = -room - f.side; (void)s;
        if (f.slide > most) f.slide += (most - f.slide) * std::min(1.0f, dt * 5.0f), f.slides = std::min(f.slides, 0.0f);
        if (f.slide < least) f.slide += (least - f.slide) * std::min(1.0f, dt * 5.0f), f.slides = std::max(f.slides, 0.0f);
    }
}
bool srjumps::hole(const uint8_t *rdram, uint32_t shape)
{
    static const bool old = std::getenv("SR_OLDJUMPS") != nullptr; // tests
    if (old || srmods::track() < 7) return false;
    read(); const Ram ram{const_cast<uint8_t *>(rdram)}; const uint32_t body = ram.word(shape + 0xCu);
    const V p = body ? ram.vec(body + MIDDLE) : V{(ram.real(shape + 0x28u) + ram.real(shape + 0x2Cu)) * 0.5f, (ram.real(shape + 0x30u) + ram.real(shape + 0x34u)) * 0.5f, (ram.real(shape + 0x38u) + ram.real(shape + 0x3Cu)) * 0.5f};
    for (int k = 0; k < g_many; ++k)
    {
        float way = 0.0f; V off; int near = 0; const Jump &j = g_jumps[k];
        // Only right at the jump's own line: other stretches of road pass 55 m from one (temple 6.5 and 32.9 km, belt 14.6 to 16 km, ice 10 km), and cars fell through them.
        if (along(j, p, way, off, near) && way > j.at[kEdge] && way < j.at[j.line.n - 1 - kEdge] && dot(off, off) < 40.0f * 40.0f) return true;
    }
    return false;
}
// Two things that touch: a car that flies over a hole goes past whatever stands still there. Only another car, a loose stone or the other road stops it: the flight is the player's.
bool srjumps::passes(const uint8_t *rdram, uint32_t one, uint32_t two)
{
    static const bool old = std::getenv("SR_OLDWALLS") != nullptr, tell = std::getenv("SR_TELLJUMPS") != nullptr; // tests
    if (srmods::track() < 7) return false;
    const Ram ram{const_cast<uint8_t *>(rdram)}; const uint32_t a = ram.word(one + 0xCu), b = ram.word(two + 0xCu);
    if (a && b) // two that move: another car or a loose stone (not the wide balls by which the game knows who is near)
        for (Flight &f : g_flights)
            if (f.car && f.jump >= 0 && f.body && (f.body == a || f.body == b)) { const uint32_t o = f.body == a ? two : one; if (ram.real(o + 0x2Cu) - ram.real(o + 0x28u) < 30.0f) f.met = 0.15f; }
    if ((a != 0u) == (b != 0u)) return false;
    for (const Flight &f : g_flights)
    {
        if (f.car == 0u || f.jump < 0 || f.there || f.body == 0u || (f.body != a && f.body != b)) continue;
        if (tell) if (static uint32_t was = 0u; was != (a ? two : one)) { const uint32_t o = was = a ? two : one; std::fprintf(stderr, "[air] car %x touches what stands still at %.2f of %.2f: kind %u, %.0f to %.0f, %.0f to %.0f, %.0f to %.0f%s\n", f.car, f.t, f.whole, ram.word(o), ram.real(o + 0x28u), ram.real(o + 0x2Cu), ram.real(o + 0x30u), ram.real(o + 0x34u), ram.real(o + 0x38u), ram.real(o + 0x3Cu), old ? "" : ": goes past"); }
        return !old;
    }
    return false;
}
bool srjumps::struck(uint32_t car, float by[3])
{
    for (Flight &f : g_flights)
        if (f.car == car && (f.jump >= 0 || f.ended < 0.30f)) { by[0] = f.blow.x, by[1] = f.blow.y, by[2] = f.blow.z; f.blow = V{}; return true; }
    return false;
}
bool srjumps::flying(uint32_t car) { for (const Flight &f : g_flights) if (f.car == car && f.jump >= 0) return true; return false; }
void srjumps::fly(uint8_t *rdram, float dt, uint32_t at, uint32_t car, bool own)
{
    static const bool old = std::getenv("SR_OLDJUMPS") != nullptr, tell = std::getenv("SR_TELLJUMPS") != nullptr; // tests
    if (old || srmods::track() < 7) return;
    read(); const Ram ram{rdram}; const uint32_t body = ram.word(at + BODY); if (!body) return;
    Flight *f = nullptr; for (Flight &k : g_flights) if (k.car == car) f = &k;
    if (!f) for (Flight &k : g_flights) if (k.car == 0u || k.jump < 0) { f = &k; *f = {}; f->car = car; break; }
    if (!f) return;
    if (f->jump < 0) f->ended += dt;
    if (ram.word(car + STATE) != 2u) { f->jump = -1; return; }
    const V p = ram.vec(body + MIDDLE), v = ram.vec(body + GOES), up = ram.vec(at + UP), ahead = ram.vec(at + FORWARD);
    int wheels = 0; for (uint32_t k = 0; k < 4u; ++k) wheels += ram.byte(at + WHEELS + k) != 0u;
    if (f->jump >= 0 && (f->jump >= g_many || length(p - f->from) > g_jumps[f->jump].length * 1.6f + 200.0f)) f->jump = -1; // put somewhere else
    if (f->jump >= 0 && f->since > 0.0f && length(p - f->was) > 8.0f + 400.0f * dt) f->jump = -1; // the game has put it back on the road: that flight is over
    f->was = p; f->body = body;
    if (f->jump < 0)
    {
        for (int k = 0; k < g_many && f->jump < 0; ++k)
        {
            const Jump &j = g_jumps[k]; float way = 0.0f; V off; int near = 0;
            if (!along(j, p, way, off, near) || way <= j.at[kEdge] || way >= j.at[j.line.n - 1 - kEdge] || length(off) > 30.0f) continue;
            V u, a; point(j, way, u, a); *f = {}; f->car = car; f->body = body; f->jump = k; f->was = p; const float runs = dot(v, a); f->way = (std::fabs(runs) > 4.0f ? runs : dot(ahead, a)) >= 0.0f ? 1 : -1; f->began = way;
            f->ahead0 = unit(length(v) > 15.0f ? v : ahead); f->up0 = unit(up - f->ahead0 * dot(up, f->ahead0)); const V right = unit(cross(u, a * float(f->way)));
            const bool slow = length(v) < 42.0f; plan(*f, j, p, v + up * (slow ? 0.0f : 1.6f), dot(off, right));
            f->side = dot(off, unit(cross(u, a))); f->fast = std::max(length(v), 70.0f); // (along the line, whichever way it is driven)
            if (j.rings == 0) f->side = std::clamp(dot(off, right), -8.0f, 8.0f);
            f->last = ram.real(car + STEER); if (slow) { ram.word(at + 0x41Cu, 1u); srcalls::ask(0x4D85A0u, at); } // whoever comes too slowly is helped over by the turbo
            if (tell) std::fprintf(stderr, "[jump] car %x%s leaves the road at jump %d, %.0f m/s, %.1f beside: %.2f s in the air, %.0f m down, comes down with %.0f m/s\n", car, own ? " (own)" : "", k, length(v), dot(off, right), f->whole, p.y - f->goal.y, length(f->ends));
        }
        if (f->jump < 0) return;
    }
    const Jump &j = g_jumps[f->jump]; float way = 0.0f; V off; int near = 0;
    const bool by = along(j, p, way, off, near), over = by && (f->way > 0 ? way >= j.at[j.line.n - 1 - kEdge] : way <= j.at[kEdge]);
    // Its own way bends all the time, and that is no blow: only what is not as it was left a step before.
    // The air and the brake take some of it in every step, more with long steps (few pictures a second) and at great speed: that is none either.
    V knock{};
    if (f->since > 0.05f && !over)
    {
        const V d = v - f->set, to = unit(f->set); const float along_ = dot(d, to), takes = dt * (40.0f + 0.0045f * dot(f->set, f->set));
        knock = d - to * along_ + to * (along_ > 0.0f ? along_ : std::min(along_ + takes, 0.0f));
        // Nor is what holds it to a road: the game presses its cars down by the square of their speed, in the air too (9 m/s in one step of 50 ms at 380 km/h).
        if (const float down = dot(knock, up); down < 0.0f) knock = knock + up * (std::min(down + dt * (30.0f + 0.020f * dot(f->set, f->set)), 0.0f) - down);
        if (f->met > 0.0f && length(knock) > 2.6f + 60.0f * dt && length(knock) > length(f->blow)) f->blow = knock;
        if (tell && own && length(knock) > 2.6f + 60.0f * dt) std::fprintf(stderr, "[air] knocked at %.2f of %.2f by %.1f %.1f %.1f m/s in a step of %.0f ms, pedal %.2f, %s\n", f->t, f->whole, knock.x, knock.y, knock.z, dt * 1000.0f, ram.real(car + 0x440u), f->met > 0.0f ? "something loose is there" : "nothing is there");
    }
    f->met = std::max(0.0f, f->met - dt);
    f->there = over; f->t += dt; f->since += dt; if (f->first == 0.0f) f->first = f->whole;
    // No flight goes on for much longer than it was to take: whoever still hangs in the air then is put back on the road, as after a fall.
    if (j.rings == 0 && !over && f->since > f->first * 1.5f + 2.0f) { if (tell || own) std::fprintf(stderr, "[jump] car %x hung in the air for %.1f s: back on the road\n", car, f->since); f->jump = -1; srcalls::ask(0x4BDD00u, car); return; }
    if (over && wheels >= 1 && f->since > 0.3f) srweather::lands(car, std::clamp(0.16f + length(v) * 0.0011f + std::fabs(dot(v, f->up1)) * 0.02f, 0.16f, 0.60f));
    if ((over && wheels >= 2) || (f->lands && f->t > f->whole + 0.8f) || f->since > 40.0f)
    {
        if (tell) std::fprintf(stderr, "[jump] car %x%s is down after %.2f s, %d wheels, %.0f m/s, %.1f beside, upright %.3f, falling %.1f, nose %.2f way %.2f along the road\n", car, own ? " (own)" : "", f->since, wheels, length(v), dot(off, unit(cross(f->up1, f->ahead1))), dot(up, f->up1), dot(v, f->up1), dot(ahead, f->ahead1), dot(unit(v), f->ahead1));
        f->jump = -1; f->ended = 0.0f; return;
    }
    // Afloat: it follows the line of the rings, the steering moves it to one side or the other, and a push from a ring or from another car stays with it.
    if (j.rings > 0)
    {
        if (over) { if (!f->lands) f->lands = true, f->t = f->whole; }
        else if (by)
        {
            V u, a, u2, a2; point(j, way, u, a); const float go = float(f->way), steer = std::clamp(ram.real(car + STEER), -1.0f, 1.0f), push = length(v) - length(f->set);
            if (tell && own && std::fabs(push) > 3.0f) std::fprintf(stderr, "[afloat] %.2f s: pushed by %.1f m/s, %.1f beside, %.1f above, side %.1f\n", f->since, push, dot(off, unit(cross(u, a))), dot(off, u), f->side);
            if (f->since > 0.05f && (push > 3.0f || push < -22.0f)) f->fast = std::clamp(f->fast + push, 60.0f, 205.0f);
            const float begins = j.at[kEdge], ends = j.at[j.line.n - 1 - kEdge], left = f->way > 0 ? ends - way : way - begins, gone = f->way > 0 ? way - begins : ends - way;
            if (own) f->lean += (steer - f->lean) * std::min(1.0f, dt * 3.0f);
            // (Its own side is told from the middle of the road, so it is the same one for both directions; what the steering calls left is the car's.)
            f->side = std::clamp(f->side + (own ? steer * go * 17.0f * dt : 0.0f), -17.0f, 17.0f); const float room = 8.5f + 8.5f * std::clamp((left - 90.0f) / 120.0f, 0.0f, 1.0f); if (std::fabs(f->side) > room) f->side += (std::clamp(f->side, -room, room) - f->side) * std::min(1.0f, dt * 2.5f);
            if (own && std::fabs(steer) < 0.15f) f->side -= f->side * std::min(1.0f, dt * 0.55f); // left alone it comes back to the middle
            const float look = std::clamp(f->fast * 0.42f, 26.0f, 70.0f), to = way + go * look; point(j, to, u2, a2);
            const float high = 0.58f + 2.7f * std::clamp(std::min(gone, left) / 90.0f, 0.0f, 1.0f), rings = beside(j, to) * (own ? 0.72f : 0.55f + 0.09f * float(car / 16u % 5u));
            const V q = point(j, to, u2, a2) + u2 * high + unit(cross(u2, a2)) * std::clamp(f->side + rings, -room, room), way_ = unit(q - p);
            f->set = way_ * f->fast; ram.put(body + GOES, f->set); f->t = f->whole * std::clamp(gone / std::max(ends - begins, 1.0f), 0.0f, 0.99f);
            f->ahead0 = f->ahead1 = way_; f->up0 = f->up1 = unit(u - way_ * dot(u, way_));
        }
    }
    else
    {
    // The way it takes. Pushed by a ring or by another car it finds a new one from there.
    const V should = f->set;
    const auto mate = [&] { float least = 999.0f; for (const Flight &k : g_flights) if (k.car && k.car != car && k.jump >= 0) least = std::min(least, length(k.was - p)); return least; };
    if (!over && !f->lands && f->since > 0.05f && length(knock) > 7.0f + 60.0f * dt && f->whole - f->t > 1.0f && (f->since > 0.30f || mate() < 8.0f))
    {
        const V right = unit(cross(f->up1, f->ahead1)); f->began = by ? way : f->began; const V a0 = f->ahead0, u0 = f->up0;
        if (tell && own) std::fprintf(stderr, "[air] pushed at %.2f of %.2f: goes %.1f %.1f %.1f, was to go %.1f %.1f %.1f, the nearest flying car %.1f m away\n", f->t, f->whole, v.x, v.y, v.z, should.x, should.y, should.z, mate());
        // The new way begins where the car is, so what the player had moved it is in it already, and only its own speed goes on: counted once more every time, a raised nose carried it up into the sky.
        const float done = f->t, far_ = dot(off, right); plan(*f, j, p, v - f->drift, far_); (void)a0, (void)u0; f->ahead0 = ahead; f->up0 = unit(up - ahead * dot(up, ahead)); f->rolls = 0.0f; /* and it turns from how it lies now */ f->side = std::clamp(far_, -11.0f, 11.0f); f->slide = f->slides = 0.0f; f->sways = false; f->drift = V{}; ++f->again; f->lately = done;
    }
    if (f->t < f->whole)
    {
        const float s_ = std::clamp(f->t / f->whole, 0.0f, 1.0f); V sway{}; float quick = 1.0f; V drift{};
        if (own)
        {
            static const char *const test = std::getenv("SR_TESTHANDS"); // tests: 'steer,pitch' held in every flight, and 'x' steers from side to side
            float st = std::clamp(ram.real(car + STEER), -1.0f, 1.0f), pi = std::clamp(-ram.real(car + 0x450u), -1.0f, 1.0f); if (ram.real(car + 0x440u) < -0.3f) pi = -1.0f; const bool struck = f->again > 2; // thrown about: the car finds its way down alone
            if (test) { st = float(std::atof(test)); if (const char *c = std::strchr(test, ',')) pi = float(std::atof(c + 1)); if (std::strchr(test, 'x')) st = std::sin(f->since * 2.4f); }
            if (struck) st = pi = 0.0f;
            hands(*f, dt, st, pi, s_); quick = 1.0f + 0.34f * f->nose;
            V upNow = f->up0 * (1.0f - s_) + f->up1 * s_; if (length(upNow) < 0.35f) upNow = up; const V aheadNow = unit(speedAt(*f, f->t)); upNow = unit(upNow - aheadNow * dot(upNow, aheadNow));
            const float bow = std::min(f->whole * 1.5f, 4.0f) * -f->nose / 0.36f * 4.0f * s_ * (1.0f - s_); // (and its way bends down or up in between, and comes back to the road)
            sway = unit(cross(upNow, aheadNow)) * f->slide + upNow * bow; if (f->sways && dt > 0.0f) { drift = (sway - f->swayed) * (1.0f / dt); if (length(drift) > 26.0f) drift = unit(drift) * 26.0f; } f->drift = drift; f->swayed = sway, f->sways = true;
        }
        f->t += dt * (quick - 1.0f);
        const V q = placeAt(*f, f->t) + sway; V pull = (q - p) * 5.0f; if (length(pull) > 22.0f) pull = unit(pull) * 22.0f;
        // Steering only leans it and moves it a few metres to the side.
        const float steer = own ? std::clamp(ram.real(car + STEER), -1.0f, 1.0f) : 0.0f; f->lean += (steer - f->lean) * std::min(1.0f, dt * 3.0f);
        f->set = speedAt(*f, f->t) * quick + drift + pull; ram.put(body + GOES, f->set);
    }
    else f->lands = true;
    }
    if (ram.byte(at + 0x4A1u) || ram.byte(at + 0x4A3u) || ram.byte(at + 0x4A4u)) return; // it spins or rolls: the game turns it
    // How it lies in the air: the nose comes down later than its way does, and before the other road it lies as that road does.
    const float s = std::clamp(f->t / f->whole, 0.0f, 1.0f), late = std::pow(s, 1.45f), e = late * late * (3.0f - 2.0f * late);
    V nose = unit(f->ahead0 * (1.0f - e) + f->ahead1 * e); const V u0 = unit(f->up0 - nose * dot(f->up0, nose)), u1 = unit(f->up1 - nose * dot(f->up1, nose));
    float round = std::atan2(dot(cross(u0, u1), nose), dot(u0, u1)); if (std::fabs(round) > 2.6f) { if (f->rolls == 0.0f) f->rolls = round > 0.0f ? 1.0f : -1.0f; if (round * f->rolls < 0.0f) round += f->rolls * 6.2831853f; }
    const float live = std::sin(s * 3.14159f), seed = float(car % 97u); V lies = turned(u0, nose, round * e + live * ((j.rings > 0 ? 0.42f : 0.20f) * f->lean + 0.030f * std::sin(f->since * 1.9f + seed)));
    { const V side = unit(cross(lies, nose)); nose = turned(nose, side, live * (-0.055f + 0.018f * std::sin(f->since * 1.3f + seed * 2.0f))); lies = unit(lies - nose * dot(lies, nose)); }
    if (own && j.rings == 0 && !f->lands)
    {
        const V side = unit(cross(lies, nose)); nose = turned(nose, lies, f->swing); nose = turned(nose, side, f->nose); lies = unit(lies - nose * dot(lies, nose)); lies = turned(lies, nose, -f->bank); // the nose, then how it leans into the curve
    }
    const V side0 = unit(cross(up, ahead)), side1 = unit(cross(lies, nose)); V w = (cross(ahead, nose) + cross(up, lies) + cross(side0, side1)) * 0.5f * 7.0f; const float most = 4.5f; if (length(w) > most) w = unit(w) * most;
    if (tell && own) if (static float next = 0.0f; f->since < 0.05f || f->since > next) { next = f->since + 0.4f; const V is = ram.vec(body + TURNING); std::fprintf(stderr, "[air] %.2f of %.2f: nose at its place %.2f, way %.2f, up %.2f, steer %.2f; it turned %.2f %.2f %.2f, now %.2f %.2f %.2f; flags %u %u %u %u\n", f->t, f->whole, dot(ahead, nose), dot(unit(v), nose), dot(up, lies), f->lean, is.x, is.y, is.z, w.x, w.y, w.z, ram.byte(at + 0x48Eu), ram.byte(at + 0x490u), ram.byte(at + 0x491u), ram.byte(at + 0x4A1u)); }
    // (The game writes how fast it turns about its own up again in every step, from the steering: so that part is done here, by turning the body itself.)
    const float about = dot(w, up); ram.put(body + TURNING, w - up * about); turnBody(ram, body, up, std::clamp(about, -3.0f, 3.0f) * dt);
}
