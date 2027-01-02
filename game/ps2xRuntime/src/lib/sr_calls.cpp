#include "sr_fast.h"
#include "sr_calls.h"
#include "sr_physics.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>

void srCarStep(uint8_t *rdram, float dt, uint32_t at);
void FUN_004e23f0_0x4e23f0(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime);

namespace
{
    constexpr uint32_t STEP = 0x4E23F0u;
    struct Call { uint32_t routine, a0, a1, kind; float points; int part; }; // part: 0 a plain call; 1 a blow to be made; 2 made, to be given
    std::deque<Call> g_calls;
    R5900Context g_saved;
    bool g_running = false, g_again = false;
    uint32_t g_back = 0u;

    uint32_t word(const uint8_t *rdram, uint32_t a) { uint32_t v; std::memcpy(&v, rdram + (a & 0x7FFFFFCu), 4); return v; }
    void put(uint8_t *rdram, uint32_t a, uint32_t v) { std::memcpy(rdram + (a & 0x7FFFFFCu), &v, 4); }

    // What makes each kind of blow (it asks the game for the memory).
    uint32_t maker(uint32_t kind)
    {
        switch (kind)
        {
        case 0: return 0x3E78E0u; case 1: return 0x3E7870u; case 3: return 0x3E7950u; case 4: return 0x3E7800u;
        case 5: return 0x3E7A30u; case 6: return 0x3E79C0u; case 7: return 0x3E7AA0u; case 9: return 0x3E7B10u;
        default: return 0u;
        }
    }
    void done(uint8_t *rdram, R5900Context *ctx)
    {
        Call &c = g_calls.front();
        if (c.part == 1)
        {
            const uint32_t blow = GPR_U32(ctx, 2);
            if (blow >= 0x100000u && blow < 0x8000000u)
            {
                uint32_t points; std::memcpy(&points, &c.points, 4);
                put(rdram, blow + 0xCu, points);
                srphysics::blow(rdram, c.kind, c.a0, c.a1, c.points);
                c = {word(rdram, word(rdram, blow) + 8u), blow, 0u, 0u, 0.0f, 2};
                return;
            }
        }
        g_calls.pop_front();
    }
    // False: the game's thread was put to sleep half way; it comes back at g_back.
    bool go(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        while (!g_calls.empty())
        {
            Call &c = g_calls.front();
            *ctx = g_saved;
            const uint32_t stack = (GPR_U32(&g_saved, 29) - 0x400u) & ~0xFu;
            SET_GPR_U32(ctx, 29, stack);
            SET_GPR_U32(ctx, 31, g_back);
            SET_GPR_U32(ctx, 4, c.a0);
            SET_GPR_U32(ctx, 5, c.a1);
            if (c.part == 0 && c.kind == 1u) ctx->f[12] = c.points;
            if (c.part == 1)
            {
                const uint32_t what = stack + 0x100u;
                uint32_t points; std::memcpy(&points, &c.points, 4);
                put(rdram, what, c.a0); put(rdram, what + 4u, c.a1); put(rdram, what + 8u, points);
                SET_GPR_U32(ctx, 4, what);
                c.routine = maker(c.kind);
            }
            if (c.routine < 0x100008u || c.routine >= 0x583000u) { g_calls.pop_front(); continue; }
            ctx->pc = c.routine;
            static const bool always = std::getenv("SR_PAUSECALLS") != nullptr; // tests: every one is put to sleep half way
            if (always) { g_sr.unwinding = true; return false; }
            if (!srCallAny(rdram, ctx, runtime, c.routine, g_back)) return false;
            done(rdram, ctx);
        }
        *ctx = g_saved;
        g_running = false;
        return true;
    }
    void back(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        static int times = 0;
        if (++times <= 3) std::fprintf(stderr, "[online] a call went on after a pause\n");
        done(rdram, ctx);
        if (!go(rdram, ctx, runtime)) return;
        g_again = true;
        ctx->pc = STEP;
        FUN_004e23f0_0x4e23f0(rdram, ctx, runtime);
    }
    void place() // an address of the table that the game does not use
    {
        for (uint32_t a = g_ps2RecompiledFunctionTableEnd - 4u; a > g_ps2RecompiledFunctionTableBase; a -= 4u)
            if (auto &slot = g_ps2RecompiledFunctionTable[(a - g_ps2RecompiledFunctionTableBase) >> 2]; slot == nullptr) { slot = back; g_back = a; break; }
        std::fprintf(stderr, "[online] calls come back at %x\n", g_back);
    }
}

namespace srcalls
{
    void ask(uint32_t routine, uint32_t a0, uint32_t a1) { if (g_calls.size() < 64u) g_calls.push_back({routine, a0, a1, 0u, 0.0f, 0}); }
    void set(uint32_t routine, uint32_t a0, float value) { if (g_calls.size() < 64u) g_calls.push_back({routine, a0, 0u, 1u, value, 0}); }
    void blow(uint32_t kind, uint32_t by, uint32_t on, float points) { if (g_calls.size() < 64u && maker(kind)) g_calls.push_back({0u, by, on, kind, points, 1}); }
    bool running() { return g_running && !g_calls.empty() && g_calls.front().part == 0; }
}

// At the beginning of every step of a car (0x4E23F0). False: go back to the scheduler, the step begins again later.
bool srCarStepped(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    if (g_again) { g_again = false; return true; }
    srCarStep(rdram, ctx->f[12], GPR_U32(ctx, 4));
    if (g_calls.empty() || g_running) return true;
    if (!g_back) place();
    if (!g_back) { g_calls.clear(); return true; }
    g_saved = *ctx; g_running = true;
    return go(rdram, ctx, runtime);
}
