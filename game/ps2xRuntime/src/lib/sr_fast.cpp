#include "sr_fast.h"
#include "runtime/ee_scheduler.h"
#include <iostream>

SrState g_sr;

namespace
{
    PS2Runtime::RecompiledFunction routineAt(uint32_t address)
    {
        if ((address & 3u) != 0u || address < g_ps2RecompiledFunctionTableBase || address >= g_ps2RecompiledFunctionTableEnd)
            return nullptr;
        return g_ps2RecompiledFunctionTable[(address - g_ps2RecompiledFunctionTableBase) >> 2];
    }

    const bool g_tableChecked = []
    {
        if (g_ps2RecompiledFunctionTableBase != kSrTableBase)
        {
            std::cerr << "[fast] the table of routines starts somewhere else" << std::endl;
            std::abort();
        }
        return true;
    }();
}

uint64_t g_srCalls[4]{}; // slow calls, routines that ended in another one, returns to the scheduler, device accesses

bool srCallSlow(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime, uint32_t target, uint32_t back)
{
    ++g_srCalls[0];
    return runtime->dispatchGuestBranch(rdram, ctx, target, ctx->pc, back, PS2Runtime::GuestBranchKind::DirectCall, "JAL");
}

bool srCallAny(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime, uint32_t target, uint32_t back)
{
    if (routineAt(target) == nullptr)
        return srCallSlow(rdram, ctx, runtime, target, back);
    return srCall(rdram, ctx, runtime, target, back);
}

// The routine called did not come straight back. It may have ended by jumping to another routine, which then
// returns for it: that one is run from here, instead of going all the way back to the scheduler. Everything
// the game knows is in ctx, so it does not matter from where it goes on.
bool srAfterCall(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime, uint32_t target, uint32_t back)
{
    uint32_t entry = target;
    for (;;)
    {
        const uint32_t pc = ctx->pc;
        if (g_sr.unwinding || pc == 0u)
        {
            ++g_srCalls[2];
            return false;
        }
        if (pc == back)
            return true;
        if (pc == entry && g_sr.tail != pc)
        {
            // One of this program's own replacements, which leave the counter alone.
            ctx->pc = entry == target ? back : getRegU32(ctx, 31);
            entry = 0u;
            continue;
        }
        g_sr.tail = 0u;
        entry = pc;
        const auto routine = routineAt(pc);
        if (routine == nullptr || g_sr.depth >= kSrMaxDepth || runtime->eeCheckpointDue(g_sr.callCost))
        {
            g_sr.unwinding = true;
            return false;
        }
        ++g_srCalls[1];
        ++g_sr.depth;
        routine(rdram, ctx, runtime);
        --g_sr.depth;
    }
}

bool srLoopSlow(PS2Runtime *runtime)
{
    return runtime->eeCheckpointDue(g_sr.loopCost);
}

namespace
{
    PS2_ALWAYS_INLINE bool isClockRegister(uint32_t addr)
    {
        return (addr & 0x1FFFE000u) == 0x10000000u || (addr & 0x1FFFF000u) == 0x10002000u; // timers and the video unit
    }
    PS2_ALWAYS_INLINE uint8_t *scratch(PS2Runtime *runtime, uint32_t addr, uint32_t bytes)
    {
        const uint32_t at = addr - PS2_SCRATCHPAD_BASE;
        return at <= PS2_SCRATCHPAD_SIZE - bytes ? runtime->memory().getScratchpad() + at : nullptr;
    }
}

#define SR_SLOW(BITS, TYPE, LOADS, STORES)                                                                              \
    TYPE Ps2SlowRead##BITS(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime, uint32_t addr)                       \
    {                                                                                                                   \
        const uint32_t at = BITS == 128 ? addr & ~15u : addr;                                                           \
        if (const uint8_t *p = scratch(runtime, at, BITS / 8u))                                                         \
            return LOADS;                                                                                               \
        if (!Ps2IsSpecialAddress(addr))                                                                                 \
            return Ps2FastRead##BITS(rdram, addr);                                                                      \
        ++g_srCalls[3];                                                                                                 \
        if (isClockRegister(addr))                                                                                      \
            runtime->eeScheduler().flushTimers();                                                                       \
        return runtime->Load##BITS(rdram, ctx, addr);                                                                   \
    }                                                                                                                   \
    void Ps2SlowWrite##BITS(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime, uint32_t addr, TYPE value)          \
    {                                                                                                                   \
        const uint32_t at = BITS == 128 ? addr & ~15u : addr;                                                           \
        if (uint8_t *p = scratch(runtime, at, BITS / 8u))                                                               \
        {                                                                                                               \
            STORES;                                                                                                     \
            return;                                                                                                     \
        }                                                                                                               \
        if (!Ps2IsSpecialAddress(addr))                                                                                 \
        {                                                                                                               \
            Ps2FastWrite##BITS(rdram, addr, value);                                                                     \
            return;                                                                                                     \
        }                                                                                                               \
        ++g_srCalls[3];                                                                                                 \
        if (isClockRegister(addr))                                                                                      \
            runtime->eeScheduler().flushTimers();                                                                       \
        runtime->Store##BITS(rdram, ctx, addr, value);                                                                  \
    }
#define SR_SLOW_PLAIN(BITS, TYPE) SR_SLOW(BITS, TYPE, *reinterpret_cast<const TYPE *>(p), *reinterpret_cast<TYPE *>(p) = value)
SR_SLOW_PLAIN(8, uint8_t)
SR_SLOW_PLAIN(16, uint16_t)
SR_SLOW_PLAIN(32, uint32_t)
SR_SLOW_PLAIN(64, uint64_t)
SR_SLOW(128, __m128i, _mm_loadu_si128(reinterpret_cast<const __m128i *>(p)), _mm_storeu_si128(reinterpret_cast<__m128i *>(p), value))
