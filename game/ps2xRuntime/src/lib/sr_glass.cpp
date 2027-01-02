// The lens of the camera (sr_glass.h). Lengths are parts of the height of the view: the glass is some 12 cm high, so a drop of 3 mm is 0.025.
#include "sr_glass.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <random>
#include <vector>

namespace
{
    enum Kind { Water, Way, Flake };
    struct Drop
    {
        float x = 0.0f, y = 0.0f, vx = 0.0f, vy = 0.0f, r = 0.01f;
        float age = 0.0f, life = 5.0f, seed = 0.0f;
        float wobble = 0.0f, beat = 0.0f;       // it trembles when it lands and when it takes in another
        float gone = 0.0f, nextWay = 0.0f, nextBead = 0.0f; // of its run
        float melted = 0.0f;                    // of a flake
        Kind kind = Water;
        bool runs = false, dead = false;
    };
    struct Trace { float x, y, turn, r, length, age; };
    struct Glass
    {
        std::vector<Drop> drops, left; std::vector<Trace> traces;
        float due = 0.0f, ice = 0.0f, splash = 0.0f, wide = 1.33f; std::mt19937 dice{20260101u};
        float roll(float a, float b) { return a + (b - a) * static_cast<float>(dice() >> 8) / 16777216.0f; }
    } g_glass[2];

    float smooth(float a, float b, float x) { x = std::clamp((x - a) / (b - a), 0.0f, 1.0f); return x * x * (3.0f - 2.0f * x); }
    uint32_t place(float v) { return static_cast<uint32_t>(std::clamp((v + 0.25f) / 1.5f, 0.0f, 1.0f) * 65535.0f + 0.5f); }
    uint32_t half(float v)
    {
        uint32_t u; std::memcpy(&u, &v, 4); const uint32_t sign = (u >> 16) & 0x8000u; const int e = static_cast<int>((u >> 23) & 255u) - 112;
        if (e <= 0) return sign;
        if (e >= 31) return sign | 0x7BFFu;
        return sign | (static_cast<uint32_t>(e) << 10) | ((u >> 13) & 0x3FFu);
    }
    // The middle of the view stays clearer, so that the way can be seen.
    bool lands(Glass &g, float x, float y, float wide, bool snow)
    {
        const float dx = (x / wide - 0.5f) * 1.5f, dy = y - 0.52f; if (snow) return g.roll(0.0f, 1.0f) < smooth(0.26f, 0.66f, std::sqrt(dx * dx + dy * dy)); // white hides more than water does
        return g.roll(0.0f, 1.0f) < 0.14f + 0.86f * smooth(0.14f, 0.58f, std::sqrt(dx * dx + dy * dy));
    }
    void arrive(Glass &g, const srglass::Air &a, bool small)
    {
        Drop d;
        for (int k = 0; k < 6; ++k) { d.x = g.roll(-0.01f, a.wide + 0.01f); d.y = g.roll(-0.01f, 1.01f); if (lands(g, d.x, d.y, a.wide, a.snow > 0.5f)) break; if (k == 5) return; }
        d.seed = g.roll(0.0f, 1.0f); const float size = g.roll(0.0f, 1.0f), more = 0.85f + 0.15f * std::min(a.amount, 1.6f);
        if (a.snow > 0.5f)
        {
            d.kind = Flake; d.r = (0.008f + 0.017f * size * size) * more; d.life = g.roll(2.2f, 4.6f) * (0.8f + 12.0f * d.r) * (a.storm ? 1.3f : 1.0f);
            g.drops.push_back(d); return;
        }
        d.r = (small || size < 0.52f ? g.roll(0.0026f, 0.0060f) : size < 0.88f ? g.roll(0.0070f, 0.0130f) : g.roll(0.0140f, 0.0225f)) * more;
        d.life = d.r < 0.0062f ? g.roll(2.5f, 7.0f) : g.roll(6.0f, 13.0f); d.wobble = 1.0f; d.nextWay = 0.01f; d.nextBead = g.roll(0.02f, 0.05f);
        // A large one bursts a little: small ones all around it.
        for (int k = d.r > 0.0110f ? 3 + static_cast<int>(size * 3.0f) : 0; k > 0; --k)
        {
            Drop s = d; const float turn = g.roll(0.0f, 6.2832f), far = d.r * g.roll(1.5f, 3.2f);
            s.x += std::cos(turn) * far; s.y += std::sin(turn) * far; s.r = d.r * g.roll(0.10f, 0.24f); s.life = g.roll(0.8f, 3.0f); s.seed = g.roll(0.0f, 1.0f); g.drops.push_back(s);
        }
        g.drops.push_back(d);
    }
}

namespace srglass
{
    void clear() { for (Glass &g : g_glass) { g.drops.clear(); g.traces.clear(); g.due = g.ice = g.splash = 0.0f; } }
    float ice(int view) { return g_glass[view & 1].ice; }

    void step(int view, const Air &a, float dt)
    {
        Glass &g = g_glass[view & 1];
        dt = std::clamp(dt, 0.0f, 0.05f); g.wide = a.wide;
        const float open = 1.0f - std::clamp(a.roof, 0.0f, 1.0f), rush = std::clamp(a.fast / 70.0f, 0.0f, 1.3f);
        if (a.amount <= 0.0f) { clear(); return; }
        const float sprays = a.snow > 0.5f ? 7.0f : 26.0f;
        // What comes at the glass: more of it the faster the camera goes into it.
        const float falls = a.rain * open, count = (falls * (a.snow > 0.5f ? 4.5f + 6.5f * rush : 10.0f + 22.0f * rush) + a.spray * (0.3f + 0.7f * open) * sprays) * a.amount;
        g.due = std::min(g.due + count * dt, 12.0f);
        const float sprayed = count > 0.0f ? a.spray * sprays * a.amount / count : 0.0f;
        for (; g.due >= 1.0f; g.due -= 1.0f)
            if (g.drops.size() < 420u) arrive(g, a, g.roll(0.0f, 1.0f) < sprayed);
        if (a.splash > g.splash + 0.15f) for (int k = static_cast<int>((a.snow > 0.5f ? 9.0f : 26.0f) * a.splash * a.amount); k > 0; --k) arrive(g, a, k % 5 != 0);
        g.splash = a.splash;
        g.ice += ((a.snow > 0.5f ? falls * (a.storm ? 0.85f : 0.42f) * std::min(a.amount, 1.3f) : 0.0f) - g.ice) * (1.0f - std::exp(-dt / (a.snow > 0.5f && falls > 0.05f ? 16.0f : 5.0f)));

        for (Drop &d : g.drops)
        {
            d.age += dt; d.wobble *= std::exp(-dt * 5.5f); d.beat += dt * 46.0f / (1.0f + d.r * 60.0f);
            // The air strikes the middle of the glass and goes outwards over it.
            const float outX = d.x - a.wide * 0.5f, outY = d.y - 0.46f, wind = 2.6f * rush * rush, px = a.side + outX * wind, py = a.down + outY * wind;
            if (d.kind == Flake)
            {
                d.melted += dt / d.life * (1.0f + 1.6f * (1.0f - open));
                const float slide = 0.012f + 0.13f * d.melted * d.melted + 0.045f * rush * (0.4f + d.melted); // it holds on, and lets go as it melts
                d.x += px * slide * dt; d.y += py * slide * dt;
                if (d.melted >= 1.0f) d.dead = true; // nothing is left of it: snow never turns into drops here
                continue;
            }
            // It holds on by its rim and is pulled by its weight: a large one goes sooner. Once it runs, less is enough.
            const float pull = std::sqrt(px * px + py * py), uneven = 0.72f + 0.56f * (0.5f + 0.5f * std::sin(d.gone * 61.0f + d.seed * 40.0f)), size = d.r / 0.0125f;
            const float holds = 0.62f * uneven / std::max(size * size, 0.01f);
            d.runs = pull > holds * (d.runs ? 0.45f : 1.0f);
            float wantX = 0.0f, wantY = 0.0f;
            if (d.runs && pull > 1e-3f)
            {
                const float speed = std::min((pull - holds * 0.45f) * size * 0.24f, 1.5f), bend = 0.42f * std::sin(d.gone * 23.0f + d.seed * 90.0f) + 0.22f * std::sin(d.gone * 57.0f + d.seed * 31.0f);
                const float ux = px / pull, uy = py / pull; wantX = (ux - uy * bend) * speed; wantY = (uy + ux * bend) * speed;
            }
            const float follow = 1.0f - std::exp(-dt * (d.runs ? 7.0f : 16.0f)); d.vx += (wantX - d.vx) * follow; d.vy += (wantY - d.vy) * follow;
            const float going = std::sqrt(d.vx * d.vx + d.vy * d.vy), step = going * dt; d.x += d.vx * dt; d.y += d.vy * dt; d.gone += step;
            if (going > 0.02f && d.r > 0.0045f)
            {
                d.nextWay -= step;
                if (d.nextWay <= 0.0f) { d.nextWay = 0.018f; g.traces.push_back({d.x - d.vx / going * 0.006f, d.y - d.vy / going * 0.006f, std::atan2(-d.vx, d.vy), d.r * 0.62f, 0.0195f, 0.0f}); d.r *= 0.9943f; }
                d.nextBead -= step;
                if (d.nextBead <= 0.0f)
                {
                    d.nextBead = g.roll(0.016f, 0.075f); Drop s; s.r = d.r * g.roll(0.14f, 0.34f); s.x = d.x - d.vx / going * d.r * 1.9f + g.roll(-0.3f, 0.3f) * d.r; s.y = d.y - d.vy / going * d.r * 1.9f; s.seed = g.roll(0.0f, 1.0f);
                    s.life = g.roll(1.5f, 5.0f); s.beat = -1.0f; s.nextWay = 0.01f; s.nextBead = 0.05f; d.r = std::cbrt(std::max(d.r * d.r * d.r - s.r * s.r * s.r, 1e-9f)); // what it leaves behind it has no more
                    if (g.drops.size() + g.left.size() < 440u) g.left.push_back(s);
                }
            }
            // The air takes the small ones, and below a roof all of them go quickly.
            d.r -= dt * ((d.age > d.life ? 0.0040f : 0.00012f) + 0.0065f * (1.0f - open) + 0.0008f * rush);
            if (d.r < 0.0013f || d.x < -0.06f || d.x > a.wide + 0.06f || d.y < -0.08f || d.y > 1.08f) d.dead = true;
        }
        g.drops.insert(g.drops.end(), g.left.begin(), g.left.end()); g.left.clear();
        // Two that touch are one: the larger keeps its place and takes the other in.
        for (size_t i = 0; i < g.drops.size(); ++i)
        {
            Drop &d = g.drops[i];
            if (d.dead || d.kind != Water || d.r < 0.0040f) continue;
            for (size_t j = 0; j < g.drops.size(); ++j)
            {
                Drop &o = g.drops[j];
                if (j == i || o.dead || o.kind != Water || o.r > d.r || (o.r == d.r && j < i)) continue;
                const float dx = o.x - d.x, dy = o.y - d.y, near = (d.r + o.r) * (o.age < 0.25f && !d.runs ? 0.45f : 0.86f);
                if (dx * dx + dy * dy > near * near) continue;
                const float a3 = d.r * d.r * d.r, b3 = o.r * o.r * o.r, part = b3 / (a3 + b3);
                d.x += dx * part; d.y += dy * part; d.vx += (o.vx - d.vx) * part; d.vy += (o.vy - d.vy) * part; d.r = std::min(std::cbrt(a3 + b3), 0.029f);
                d.wobble = std::min(1.0f, d.wobble + 1.6f * part); d.life = std::max(d.life, d.age + 3.0f); o.dead = true;
            }
        }
        g.drops.erase(std::remove_if(g.drops.begin(), g.drops.end(), [](const Drop &d) { return d.dead; }), g.drops.end());
        for (Trace &t : g.traces) t.age += dt * (1.0f + 1.5f * (1.0f - open));
        g.traces.erase(std::remove_if(g.traces.begin(), g.traces.end(), [](const Trace &t) { return t.age > 1.1f; }), g.traces.end());
    }

    uint32_t beads(int view, uint32_t (*out)[4], uint32_t most, const float *port)
    {
        const Glass &g = g_glass[view & 1]; const float tall = port[3] - port[1]; uint32_t n = 0;
        // The height is the measure in the whole picture too; "wide" of the view is what the caller stepped it with.
        const float across = port[2] - port[0];
        const float wide = std::max(g.wide, 0.1f);
        const auto add = [&](float x, float y, float rx, float ry, float turn, float strong, float what, float seed) {
            if (n >= most) return;
            uint32_t *b = out[n++]; b[0] = place(port[0] + x / wide * across) | place(port[1] + y * tall) << 16; b[1] = half(rx * tall) | half(ry * tall) << 16; b[2] = half(turn) | half(strong) << 16; b[3] = half(what) | half(seed) << 16;
        };
        for (const Drop &d : g.drops)
        {
            if (d.kind == Flake) { const float come = std::min(1.0f, d.age / 0.05f); add(d.x, d.y, d.r * (1.25f - 0.25f * come), d.r * (1.25f - 0.25f * come), d.seed * 6.28f, std::max(0.02f, 1.0f - d.melted), 2.0f, d.seed); continue; }
            const float going = std::sqrt(d.vx * d.vx + d.vy * d.vy), turn = going > 0.01f ? std::atan2(-d.vx, d.vy) : 0.0f, longer = std::min(going * 0.55f, 0.75f), shake = d.wobble * 0.30f * std::sin(d.beat);
            const float flat = 1.0f + 0.9f * std::exp(-d.age * 26.0f) * (d.beat >= 0.0f ? 1.0f : 0.0f), rx = d.r * flat * (1.0f + shake) / std::sqrt(1.0f + longer), ry = d.r * flat * (1.0f - shake) * std::sqrt(1.0f + longer);
            add(d.x, d.y, rx, ry, turn, 1.0f, 0.0f, d.seed);
            if (going > 0.10f && d.r > 0.005f) // it is drawn out behind
            {
                const float ux = d.vx / going, uy = d.vy / going; add(d.x - ux * ry * 0.95f, d.y - uy * ry * 0.95f, rx * 0.66f, ry * 0.80f, turn, 0.85f, 0.0f, d.seed); add(d.x - ux * ry * 1.75f, d.y - uy * ry * 1.75f, rx * 0.38f, ry * 0.62f, turn, 0.75f, 0.0f, d.seed);
            }
            else if (d.r > 0.0058f) // no drop that lies still is quite round
            {
                const float a = d.seed * 6.2832f, b = a + 2.1f + d.seed; add(d.x + std::cos(a) * d.r * 0.62f, d.y + std::sin(a) * d.r * 0.62f, d.r * 0.58f, d.r * 0.58f, 0.0f, 0.55f, 0.0f, d.seed); add(d.x + std::cos(b) * d.r * 0.55f, d.y + std::sin(b) * d.r * 0.70f, d.r * 0.50f, d.r * 0.50f, 0.0f, 0.55f, 0.0f, d.seed);
            }
        }
        for (size_t i = g.traces.size(); i-- > 0;) { const Trace &t = g.traces[i]; const float left = 1.0f - t.age / 1.1f; add(t.x, t.y, t.r * (0.45f + 0.55f * left), t.length, t.turn, left * 0.9f, 1.0f, 0.0f); }
        return n;
    }
}
