#include "sr_drops.h"
#include <algorithm>
#include <cmath>
#include <cstdint>

// A drop does not ring like a bell. On asphalt it is a tiny burst, dull or bright by its size and by how far away it is; in water
// a bubble of air closes behind it and sings for some thousandths of a second, its tone going up; on the car a panel answers, dull.
// They do not come evenly either: gusts throw them in handfuls. In light rain one hears single drops, in heavy rain a curtain.
namespace
{
    constexpr float kRate = 48000.0f, kTurn = 6.2831853f;
    uint32_t g_dice = 0x6C8E9CF5u;
    float part() { g_dice ^= g_dice << 13; g_dice ^= g_dice >> 17; g_dice ^= g_dice << 5; return float(g_dice >> 8) * (1.0f / 16777216.0f); }

    struct Drop
    {
        float left = 0.0f, right = 0.0f, burst = 0.0f, dies = 0.0f, low = 0.0f, band = 0.0f, tune = 0.1f, wide = 1.0f; // the burst: noise through a narrow door
        float song = 0.0f, fades = 0.0f, turn = 0.0f, step = 0.0f, rises = 0.0f, wait = 0.0f;                         // the bubble or the panel
        float second = 0.0f, turn2 = 0.0f, step2 = 0.0f; bool on = false;
    };
    Drop g_drops[96]; unsigned g_next = 0; float g_gust = 1.0f, g_goal = 1.0f, g_left = 0.0f; int g_hand = 0; float g_handSide = 0.5f, g_soft[4]{};

    void fall(float level, float fast, float under)
    {
        Drop &d = g_drops[g_next++ % 96u]; d = Drop{};
        const float u = part(), size = u * u * u, near = part() * part(), side = g_hand > 0 ? std::clamp(g_handSide + 0.3f * (part() - 0.5f), 0.0f, 1.0f) : part(), what = part();
        const float hard = (0.030f + 0.30f * size * (0.55f + 0.45f * level)) * (0.35f + 0.65f * near);
        d.left = std::sqrt(1.0f - side); d.right = std::sqrt(side); d.on = true;
        const float tone = (620.0f + 2300.0f * part() * (1.0f - 0.65f * size)) * (0.55f + 0.45f * near) * (1.0f - 0.5f * under);
        d.tune = 2.0f * std::sin(3.14159f * tone / kRate); d.wide = 0.75f + 0.7f * part(); d.burst = hard; d.dies = std::exp(-1.0f / (kRate * (0.0005f + 0.0028f * size + 0.0008f * part())));
        const float water = (0.10f + 0.16f * level) * (1.0f - 0.5f * fast) * (1.0f - under), body = 0.10f + 0.08f * fast;
        if (what < water)
        {
            const float f = 520.0f + 1500.0f * part() * part(), t = 0.0030f + 0.0085f * part();
            d.song = hard * (0.16f + 0.30f * part()); d.fades = std::exp(-1.0f / (kRate * t)); d.step = f / kRate; d.rises = 1.0f + (0.10f + 0.35f * part()) / (kRate * t); d.wait = kRate * (0.0012f + 0.005f * part()); d.burst *= 0.6f;
        }
        else if (what < water + body)
        {
            const float f = 190.0f + 430.0f * part(); d.song = hard * 0.55f; d.second = d.song * (0.25f + 0.45f * part()); d.fades = std::exp(-1.0f / (kRate * (0.0035f + 0.0075f * part())));
            d.step = f / kRate; d.step2 = d.step * (1.75f + 1.1f * part()); d.rises = 1.0f; d.burst *= 0.35f;
        }
    }
}

namespace srdrops
{
    void next(float level, float fast, float under, float &left, float &right)
    {
        if (level > 0.02f)
        {
            if ((g_left -= 1.0f / kRate) <= 0.0f) { g_left = 0.12f + 1.1f * part() * part(); g_goal = 0.45f + 1.35f * part() * (0.5f + 0.5f * part()); }
            g_gust += (g_goal - g_gust) * 0.00012f;
            if (part() < level * (260.0f + 950.0f * fast) * g_gust / kRate) { g_hand = 0; fall(level, fast, under); }
            if (g_hand == 0 && part() < level * 5.0f * g_gust / kRate) { g_hand = 4 + int(12.0f * part()); g_handSide = part(); } // a handful
            if (g_hand > 0 && part() < 420.0f / kRate) { fall(level, fast, under); --g_hand; }
        }
        float l = 0.0f, r = 0.0f;
        for (Drop &d : g_drops)
        {
            if (!d.on) continue;
            float v = 0.0f;
            if (d.burst > 1e-5f)
            {
                const float in = (part() * 2.0f - 1.0f) * d.burst; d.burst *= d.dies;
                d.low += d.tune * d.band; const float high = in - d.low - d.wide * d.band; d.band += d.tune * high; v = d.band * 2.2f;
            }
            else { d.low *= 0.99f; d.band *= 0.98f; }
            if (d.wait > 0.0f) d.wait -= 1.0f;
            else if (d.song > 1e-5f)
            {
                d.turn += d.step; if (d.turn > 1.0f) d.turn -= 1.0f; v += std::sin(kTurn * d.turn) * d.song; d.step *= d.rises;
                if (d.second > 0.0f) { d.turn2 += d.step2; if (d.turn2 > 1.0f) d.turn2 -= 1.0f; v += std::sin(kTurn * d.turn2) * d.second; d.second *= d.fades; }
                d.song *= d.fades;
            }
            l += v * d.left; r += v * d.right;
            if (d.burst <= 1e-5f && d.song <= 1e-5f && std::fabs(d.low) + std::fabs(d.band) < 1e-5f) d.on = false;
        }
        // Without the highest part: that would be a hiss.
        g_soft[0] += (l - g_soft[0]) * 0.40f; g_soft[1] += (g_soft[0] - g_soft[1]) * 0.55f; g_soft[2] += (r - g_soft[2]) * 0.40f; g_soft[3] += (g_soft[2] - g_soft[3]) * 0.55f;
        left += g_soft[1] * 1.75f; right += g_soft[3] * 1.75f;
    }
}
