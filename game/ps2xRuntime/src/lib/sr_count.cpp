#include "sr_count.h"
#include "sr_config.h"
#include "sr_paint.h"
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
using namespace srpaint;
namespace
{
    std::atomic<float> g_time{-1.0f};  // of the countdown, by the game's own clock; below 0: none
    std::atomic<bool> g_wanted{false}, g_still{false};
    uint32_t g_whose = 0; int g_stood = 0;
    const bool both = std::getenv("SR_COUNTBOTH") != nullptr; // tests: the game's own beside the new one
    constexpr float kBeat[4] = {0.0f, 1.0f, 2.0f, 3.0f}, kOver = 3.9f;
    constexpr Color kStrong[4] = {{255, 52, 44, 255}, {255, 146, 26, 255}, {255, 212, 40, 255}, {52, 230, 104, 255}};
    Color seen(Color c, float a) { c.a = static_cast<unsigned char>(float(c.a) * std::clamp(a, 0.0f, 1.0f)); return c; }
    void slash(float x, float y, float w, float h, Color c) { const float d = h * 0.2f; shape({{x + d * 0.5f, y - h * 0.5f}, {x + w + d * 0.5f, y - h * 0.5f}, {x + w - d * 0.5f, y + h * 0.5f}, {x - d * 0.5f, y + h * 0.5f}}, c); }
    void lamps(float cx, float cy, int lit, bool green, float a, float flash) // like the lights over the line
    {
        plate(cx - 172, cy - 48, 325, 96, seen({16, 19, 30, 236}, a), seen({104, 112, 136, 255}, a), 0.2f);
        for (int i = 0; i < 3; ++i)
        {
            const float x = cx + float(i - 1) * 100.0f; const bool on = green || i < lit; const Color c = green ? Color{60, 240, 110, 255} : Color{255, 44, 34, 255};
            if (on) disc(x, cy, 42.0f + 10.0f * (i == lit - 1 || green ? flash : 0.0f), seen(c, 0.20f * a));
            disc(x, cy, 33, seen({8, 9, 14, 255}, a), seen({122, 130, 150, 255}, a), 3);
            disc(x, cy, 27, seen(on ? c : Color{46, 16, 18, 255}, a));
            if (on) { disc(x, cy, 16, seen({255, 255, 255, 120}, a)); disc(x, cy, 9, seen({255, 255, 255, 200}, a)); }
            else disc(x - 8, cy - 10, 7, seen({255, 255, 255, 34}, a));
        }
    }
}
// By the game (its race screen, 0x42A7A0, 0x42AD90, 0x42A660).
void srCountSoon() { g_wanted = true; g_time = -1.0f; }
bool srCountStart(uint32_t screen) // true: the game shows its own numbers
{
    const srcfg::Settings &s = srcfg::get();
    const bool mine = s.modern && numbers();
    std::fprintf(stderr, "[count] begins, %s\n", mine ? "modern" : "of the game");
    if (!mine) return true;
    g_whose = screen; g_stood = 0; g_still = false; g_time = 0.0f;
    return both;
}
void srCountStep(uint32_t screen, float step)
{
    const float t = g_time;
    if (t < 0.0f || screen != g_whose) return;
    g_stood = step > 0.0f ? 0 : g_stood + 1; g_still = g_stood > 3; // the game waits: its own menu is over the race
    g_time = t + step > kOver ? -1.0f : t + step;
}
void srCountStop(uint32_t screen) { if (screen == g_whose) g_time = -1.0f; }

namespace srcount
{
void draw(int width, int height)
{
    if (g_wanted.exchange(false)) wantNumbers(true);
    takeNumbers();
    const float t = g_time;
    if (t < 0.0f || g_still) return; // the numbers stay: a race that starts again counts at once
    int k = 0; while (k < 3 && t >= kBeat[k + 1]) ++k;
    const float u = t - kBeat[k], cx = 960.0f, cy = 456.0f; const bool go = k == 3; const Color c = kStrong[k];
    const float in = std::clamp(u / 0.17f, 0.0f, 1.0f), back = (1.0f - in) * (1.0f - in) * (1.0f - in), out = go ? std::clamp((u - 0.42f) / 0.34f, 0.0f, 1.0f) : std::clamp((u - 0.86f) / 0.14f, 0.0f, 1.0f);
    const float settle = u > 0.17f && u < 0.37f ? 0.045f * std::sin((u - 0.17f) / 0.20f * 3.14159f) : 0.0f;
    const float size = (1.0f + 1.25f * back - settle) * (go ? 1.0f + 0.5f * out * out : 1.0f - 0.25f * out), a = std::clamp(u / 0.06f, 0.0f, 1.0f) * (1.0f - out);
    begin(width, height);
    // The lights at the top stay from 3 to GO.
    const float all = std::clamp(t / 0.18f, 0.0f, 1.0f) * (go ? 1.0f - std::clamp((u - 0.5f) / 0.25f, 0.0f, 1.0f) : 1.0f), drop = (1.0f - std::clamp(t / 0.22f, 0.0f, 1.0f)) * -120.0f;
    lamps(cx, 96.0f + drop, go ? 3 : k + 1, go, all, std::clamp(1.0f - u / 0.4f, 0.0f, 1.0f));
    if (!go)
    {
        // A ring that empties until the next number.
        const float r = 268.0f + 90.0f * back; const float left = std::clamp(1.0f - u, 0.0f, 1.0f);
        disc(cx, cy, r, seen({12, 14, 24, 96}, a));
        ring(cx, cy, r - 40.0f, 7.0f, 0.0f, 1.0f, seen({255, 255, 255, 40}, a), 60);
        ring(cx, cy, r - 40.0f, 7.0f, 1.0f - left, 1.0f, seen(c, a), 60);
        strokes(cx, cy, r, -150.0f * back + 26.0f * u, c, a);
    }
    else
    {
        const float w = std::clamp(u / 0.5f, 0.0f, 1.0f), e = 1.0f - (1.0f - w) * (1.0f - w), r = 180.0f + 620.0f * e;
        for (int i = 0; i < 6; ++i) arc(cx, cy, r, 26.0f * (1.0f - w) + 3.0f, float(i) * 60.0f, float(i) * 60.0f + 60.0f, seen(c, 0.75f * (1.0f - w)));
        disc(cx, cy, 316.0f * size, seen({12, 14, 24, 80}, a)); strokes(cx, cy, 316.0f * size, -170.0f * back + 40.0f * u, c, a);
    }
    // Strokes that fly to both sides at each beat.
    const float f = std::clamp(u / (go ? 0.55f : 0.42f), 0.0f, 1.0f), fly = 1.0f - (1.0f - f) * (1.0f - f) * (1.0f - f), fade = (1.0f - f) * (1.0f - f);
    for (int i = 0; i < 4; ++i)
    {
        const float way = (go ? 420.0f : 300.0f) + fly * (go ? 560.0f : 260.0f) + float(i) * (go ? 74.0f : 46.0f), w = (go ? 46.0f : 26.0f) - float(i) * 6.0f, h = (go ? 320.0f : 210.0f) - float(i) * 44.0f;
        slash(cx + way, cy, w, h, seen(i & 1 ? Color{255, 255, 255, 220} : c, fade * 0.9f)); slash(cx - way - w, cy, w, h, seen(i & 1 ? Color{255, 255, 255, 220} : c, fade * 0.9f));
    }
    const float cap = go ? 226.0f : 280.0f;
    if (back > 0.02f) { number(k, cx, cy, cap * size * 1.28f, a * 0.14f); number(k, cx, cy, cap * size * 1.13f, a * 0.26f); }
    number(k, cx, cy, cap * size, a);
    if (both) { char words[40]; std::snprintf(words, sizeof words, "%.2f", t); text(300, 300, words, 60, kWhite, Plain, 'l', true); }
    end();
}
}
