#include "sr_zone.h"
#include "sr_config.h"
#include "sr_flames.h"
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

namespace
{
    std::atomic<float> g_strength{0.0f}, g_jolt{0.0f}, g_pressed{0.0f}, g_closed{0.0f}, g_home{0.0f}, g_hard{0.0f}; std::atomic<uint32_t> g_knocks{0u};
    std::atomic<uint32_t> g_begun{0u}, g_ended{0u};
    uint32_t word(const uint8_t *ram, uint32_t a) { uint32_t v = 0u; if (a >= 0x100000u && a < 0x7FFFFFCu) std::memcpy(&v, ram + (a & ~3u), 4); return v; }
    float real(const uint8_t *ram, uint32_t a) { const uint32_t v = word(ram, a); float f; std::memcpy(&f, &v, 4); return f; }
    void put(uint8_t *ram, uint32_t a, float f) { if (a >= 0x100000u && a < 0x7FFFFFCu) std::memcpy(ram + (a & ~3u), &f, 4); }

    // The game takes the scenery away while the fourth boost lasts, and draws white lines in its place.
    struct Scene { uint32_t race = 0u; int wait = 0; std::vector<uint32_t> scenery; uint32_t lines = 0u; bool held = false; } g_scene;
    void find(const uint8_t *ram)
    {
        g_scene.scenery.clear(); g_scene.lines = 0u;
        for (uint32_t a = 0x600000u; a < 0x7FFFF00u; a += 4u)
            if (word(ram, a) == 0x5E2DF0u)
                if (const uint32_t text = word(ram, a + 8u); text >= 0x600000u && text < 0x7FFFF00u)
                {
                    if (std::memcmp(ram + text, "SceneNode", 10) == 0 && !(ram[a + 0xC4u] & 1u)) g_scene.scenery.push_back(a);
                    else if (std::memcmp(ram + text, "speed_lines", 12) == 0) g_scene.lines = a;
                }
        std::fprintf(stderr, "[zone] %zu parts of the scenery, lines %x\n", g_scene.scenery.size(), g_scene.lines);
    }
}

namespace srzone
{
    void now(float strength, float since, float ended, float pressed, float closed, float home, float knocked, float hard)
    {
        static bool on = false;
        const bool is = since < ended && strength > 0.02f;
        if (is != on) { on = is; (is ? g_begun : g_ended).fetch_add(1u, std::memory_order_release); }
        g_strength.store(strength, std::memory_order_relaxed); g_pressed.store(pressed, std::memory_order_relaxed); g_closed.store(closed, std::memory_order_relaxed); g_home.store(home, std::memory_order_relaxed);
        static float last = 99.0f; if (knocked < last && knocked < 0.5f) { g_hard.store(hard, std::memory_order_relaxed); g_knocks.fetch_add(1u, std::memory_order_release); } last = knocked;
        const float burst = since >= 0.0f && since < 1.0f ? 0.85f * std::exp(-since * 4.5f) * std::min(1.0f, strength * 2.0f) : 0.0f; // before it the car only trembles
        g_jolt.store(srcfg::get().rift >= 100u ? std::max(burst, std::max(0.0f, pressed - 0.45f) * 0.12f + closed * 0.10f + (knocked < 0.8f ? 0.30f * hard * std::exp(-knocked * 6.0f) : 0.0f)) : 0.0f, std::memory_order_relaxed);
    }
    float strength() { return g_strength.load(std::memory_order_relaxed); }
    float jolt() { return g_jolt.load(std::memory_order_relaxed); }
    void sound(float *stereo, unsigned frames)
    {
        constexpr float rate = 48000.0f, turn = 6.2831853f;
        static uint32_t dice = 0x1B873593u, begun = 0u, ended = 0u, knocks = 0u; static float beat = 99.0f, beats = 0.0f, drum = 0.0f;
        static float shut = 0.0f, since = 99.0f, after = 99.0f, phase = 0.0f, phase2 = 0.0f, press = 0.0f, shutting = 0.0f, whine = 0.0f, bow[2][2] = {}, low[2][2] = {}, crack[2] = {}, rush[2][2] = {}, air[2][2] = {}, thud = 0.0f;
        const auto noise = [&] { dice ^= dice << 13; dice ^= dice >> 17; dice ^= dice << 5; return static_cast<float>(static_cast<int32_t>(dice)) / 2147483648.0f; };
        const float own = static_cast<float>(srcfg::get().gameSound) / 100.0f, want = strength(), pressed = g_pressed.load(std::memory_order_relaxed), closed = g_closed.load(std::memory_order_relaxed), home = g_home.load(std::memory_order_relaxed);
        if (const uint32_t n = g_begun.load(std::memory_order_acquire); n != begun) begun = n, since = 0.0f, after = 99.0f, phase = 0.0f;
        if (const uint32_t n = g_ended.load(std::memory_order_acquire); n != ended) ended = n, after = 0.0f, phase2 = 0.0f;
        if (const uint32_t n = g_knocks.load(std::memory_order_acquire); n != knocks) knocks = n, beat = 0.0f, drum = 0.0f, beats = g_hard.load(std::memory_order_relaxed);
        if (beat > 0.8f && want < 0.003f && shut < 0.003f && since > 3.0f && after > 2.0f && pressed < 0.01f && press < 0.003f) return;
        for (unsigned i = 0; i < frames; ++i)
        {
            shut += (want - shut) * (want > shut ? 0.0009f : 0.00022f);
            press += (pressed - press) * 0.00012f; shutting += (closed - shutting) * 0.0006f;
            since = std::min(since + 1.0f / rate, 99.0f); after = std::min(after + 1.0f / rate, 99.0f);
            // The world is far away at first, then it comes nearer again, for the music of this moment is to be heard.
            const float open = std::clamp((since - 0.5f) / 3.5f, 0.0f, 1.0f), cut = 1.0f - std::exp(-turn * (420.0f + 3400.0f * open * open) / rate), far = std::max(shut * (0.94f - 0.34f * open) * (1.0f - 0.6f * home), shutting * 0.9f); // it holds its breath before the burst
            float out[2];
            for (int c = 0; c < 2; ++c)
            {
                const float in = stereo[i * 2u + c];
                low[c][0] += (in - low[c][0]) * cut; low[c][1] += (low[c][0] - low[c][1]) * cut;
                out[c] = in + (low[c][1] * 1.12f - in) * std::clamp(far, 0.0f, 1.0f);
            }
            const float heardGame[2] = {out[0], out[1]}; // what is added from here on goes at the volume of the game
            if ((beat += 1.0f / rate) < 0.8f) { drum += turn * (38.0f + 46.0f * std::exp(-beat * 16.0f)) / rate; const float d = std::sin(drum) * 0.30f * beats * std::exp(-beat * 7.0f) * std::min(1.0f, beat * 300.0f); out[0] += d; out[1] += d; }
            if (press > 0.003f)
            {
                // The air before the car: a wind that is pressed, thinner and higher the more it is, and a tone that climbs under it.
                whine = std::fmod(whine + turn * (58.0f + 70.0f * press * press + 60.0f * shutting) / rate, turn);
                for (int c = 0; c < 2; ++c)
                {
                    const float f = 2.0f * std::sin(3.14159f * (420.0f + 1500.0f * press * press + 1300.0f * shutting) / rate);
                    bow[c][0] += f * bow[c][1]; bow[c][1] += f * (noise() - bow[c][0] - 0.38f * bow[c][1]);
                    out[c] += bow[c][1] * 0.050f * press * press * (1.0f + shutting) + (std::sin(whine) + 0.4f * std::sin(whine * 2.0f)) * 0.055f * press * press;
                }
            }
            if (since < 3.0f)
            {
                // The blow: a deep one that falls, the crack of the air, and what comes back from around.
                phase += turn * (30.0f + 58.0f * std::exp(-since * 7.0f)) / rate;
                const float deep = std::sin(phase) * 0.52f * std::exp(-since * 2.6f) * std::min(1.0f, since * 250.0f);
                const float sharp = std::exp(-since * 26.0f) * 0.42f + std::exp(-std::fabs(since - 0.17f) * 22.0f) * 0.20f + std::exp(-since * 2.4f) * 0.05f;
                for (int c = 0; c < 2; ++c)
                {
                    crack[c] += (noise() - crack[c]) * (0.06f + 0.36f * std::exp(-since * 14.0f));
                    // and the air that rushes past, higher and higher until it is gone
                    const float f = 2.0f * std::sin(3.14159f * (350.0f + 1900.0f * std::min(since, 1.4f)) / rate), pass = std::sin(std::min(since / 1.5f, 1.0f) * 3.14159f);
                    rush[c][0] += f * rush[c][1]; rush[c][1] += f * (noise() - rush[c][0] - 0.55f * rush[c][1]);
                    out[c] += deep + crack[c] * sharp + rush[c][1] * 0.085f * pass * pass;
                }
            }
            if (shut > 0.003f || after < 1.5f)
            {
                // Between the times there is only a breath of air that turns around the car.
                static float slow = 0.0f; slow = std::fmod(slow + turn * 0.23f / rate, turn);
                for (int c = 0; c < 2; ++c)
                {
                    const float f = 2.0f * std::sin(3.14159f * (520.0f + 260.0f * std::sin(slow + c * 1.9f)) / rate);
                    air[c][0] += f * air[c][1]; air[c][1] += f * (noise() - air[c][0] - 0.30f * air[c][1]);
                    out[c] += air[c][1] * 0.030f * shut;
                }
                // Time beats slower here: two deep strokes for each wave that leaves the car (sr_weather_write.comp has the same 0.92 s).
                if (since > 0.9f && shut > 0.003f)
                {
                    static float heart = 0.0f; const float p = std::fmod(since, 0.92f), q = p < 0.24f ? p : p - 0.24f, size = p < 0.24f ? 1.0f : 0.62f;
                    heart = std::fmod(heart + turn * (41.0f + 26.0f * std::exp(-q * 20.0f)) / rate, turn);
                    const float stroke = (std::sin(heart) + 0.35f * std::sin(heart * 2.0f)) * size * std::exp(-q * 11.0f) * std::min(1.0f, q * 160.0f) * 0.24f * shut * std::min(1.0f, (since - 0.9f) * 1.5f) * (1.0f - 0.7f * home);
                    out[0] += stroke; out[1] += stroke;
                }
            }
            if (after < 1.2f)
            {
                // Back again: one soft blow.
                phase2 += turn * (44.0f + 40.0f * std::exp(-after * 9.0f)) / rate;
                thud += (noise() - thud) * 0.05f;
                const float back = std::exp(-after * 5.5f) * std::min(1.0f, after * 120.0f);
                for (int c = 0; c < 2; ++c) out[c] += (std::sin(phase2) * 0.26f + thud * 0.30f) * back;
            }
            for (int c = 0; c < 2; ++c) stereo[i * 2u + c] = heardGame[c] + (out[c] - heardGame[c]) * own;
        }
    }
    Sound heard() { return {strength(), g_begun.load(std::memory_order_acquire), g_ended.load(std::memory_order_acquire)}; }
}

// The game is about to finish a picture: how it colours, blurs and leaves traces of the last ones stands at "at" (0x8C bytes, the first word: which of it is on).
void srPicture(uint8_t *ram, uint32_t at)
{
    static const bool told = std::getenv("SR_PICTURELOG") != nullptr;
    const uint32_t race = word(ram, word(ram, 0x5ED460u) + 0x30u), list = word(ram, word(ram, race + 0x140u) + 0x10u), car = word(ram, list), body = word(ram, car + 0x7Cu);
    if (told)
    {
        static std::string before; std::string now;
        for (uint32_t i = 0; i < 0x90u; i += 4u) { char t[24]; if (i < 0x10u || i == 124u) std::snprintf(t, sizeof t, " %x", word(ram, at + i)); else std::snprintf(t, sizeof t, " %.2f", real(ram, at + i)); now += t; }
        if (now != before) std::fprintf(stderr, "[picture] at %x level %u left %.2f 4A1 %u 4A5 %u:%s\n", at, word(ram, body + 0x41Cu), real(ram, body + 0x530u), ram[(body + 0x4A1u) & 0x7FFFFFFu], ram[(body + 0x4A5u) & 0x7FFFFFFu], now.c_str());
        before = now;
    }
    if (!list || !body) return;
    if (race != g_scene.race) g_scene = {}, g_scene.race = race;
    if (srcfg::get().rift == 0u || !srflames::ours()) return;
    if (g_scene.wait < 60 && ++g_scene.wait == 60) find(ram);
    // The own car, or the first one that has it.
    bool zone = false;
    for (uint32_t i = 0, n = std::min(word(ram, word(ram, race + 0x140u) + 0xCu), 8u); i < n; ++i)
    {
        const uint32_t c = word(ram, list + i * 4u), b = word(ram, c + 0x7Cu);
        zone = zone || ((ram[(c + 0x4B0u) & 0x7FFFFFFu] & 0x40u) && word(ram, b + 0x41Cu) == 4u);
    }
    if (zone || g_scene.held)
    {
        for (const uint32_t a : g_scene.scenery) if (word(ram, a) == 0x5E2DF0u) ram[a + 0xC4u] &= uint8_t(~1u);
        if (g_scene.lines && word(ram, g_scene.lines) == 0x5E2DF0u) ram[g_scene.lines + 0xC4u] |= 1u;
        g_scene.held = zone;
    }
    // Its own way to show speed: acid colours, a white picture, and the last pictures, panel and all, drawn again and again. Ours takes their place.
    const float away = zone ? 1.0f : 0.5f;
    const auto calm = [&](uint32_t o, float rest) { const float v = real(ram, at + o); if (v > rest) put(ram, at + o, v + (rest - v) * away); };
    calm(0x14u, 0.10f); calm(0x5Cu, 0.55f); calm(0x60u, 0.18f); calm(0x74u, 0.20f); calm(0x78u, 0.22f); calm(0x84u, 0.27f); calm(0x88u, 0.40f);
    // (the brightness: three colours that rise together as it begins and ends)
    static float least = 9.0f; static uint32_t of = 0u;
    const float light = real(ram, at + 0x18u);
    if (of != race) of = race, least = 9.0f;
    if (light > 0.05f) least = std::min(least, light);
    if (light > least + 0.02f)
        for (uint32_t i = 0; i < 3u; ++i) put(ram, at + 0x18u + i * 4u, real(ram, at + 0x18u + i * 4u) - (light - least) * away);
}
