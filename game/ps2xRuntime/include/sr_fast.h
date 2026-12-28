// The short way between two routines of the translated game: no trip through the runtime while nothing is due.
#pragma once
#include "ps2_runtime_macros.h"
#include "ps2_runtime.h"
#include "ps2_syscalls.h"
#include "ps2_stubs.h"
#include <ps2_recompiled_functions.h>
#include <ps2_recompiled_stubs.h>
#include <atomic>

struct alignas(64) SrState
{
    uint64_t cycle = 0;                 // the console's clock
    uint64_t quiet = 0;                 // nothing is due before this moment
    std::atomic<bool> attention{false}; // somebody asked for the scheduler
    bool unwinding = false;             // the game's code is going back to the scheduler half way
    uint32_t depth = 0;                 // calls nested on this program's own stack
    uint32_t tail = 0;                  // a routine ended by jumping to this one
    uint32_t callCost = 8, loopCost = 32; // what a call and a turn of a loop take on the console's clock
};
extern SrState g_sr;
constexpr uint32_t kSrTableBase = 0x100008u; // checked against the real table at start-up
constexpr uint32_t kSrMaxDepth = 1024u;

PS2_OUT_OF_LINE bool srCallSlow(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime, uint32_t target, uint32_t back);
PS2_OUT_OF_LINE bool srAfterCall(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime, uint32_t target, uint32_t back);
PS2_OUT_OF_LINE bool srLoopSlow(PS2Runtime *runtime);

static PS2_ALWAYS_INLINE bool srCall(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime, uint32_t target, uint32_t back)
{
    const uint64_t now = g_sr.cycle + g_sr.callCost;
    const auto routine = g_ps2RecompiledFunctionTable[(target - kSrTableBase) >> 2];
    if (now < g_sr.quiet && !g_sr.attention.load(std::memory_order_relaxed) && routine != nullptr && g_sr.depth < kSrMaxDepth) [[likely]]
    {
        g_sr.cycle = now;
        ctx->pc = target;
        ++g_sr.depth;
        routine(rdram, ctx, runtime);
        --g_sr.depth;
        if (ctx->pc == back && !g_sr.unwinding) [[likely]]
            return true;
        return srAfterCall(rdram, ctx, runtime, target, back);
    }
    return srCallSlow(rdram, ctx, runtime, target, back);
}

// The address comes from a register: it may be anything.
PS2_OUT_OF_LINE bool srCallAny(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime, uint32_t target, uint32_t back);

static PS2_ALWAYS_INLINE bool srLoop(R5900Context *, PS2Runtime *runtime)
{
    const uint64_t now = g_sr.cycle + g_sr.loopCost;
    if (now < g_sr.quiet && !g_sr.attention.load(std::memory_order_relaxed)) [[likely]]
    {
        g_sr.cycle = now;
        return false;
    }
    return srLoopSlow(runtime);
}

// Registers saved on the stack and brought back: in two halves, as the last write to a register is nearly
// always one half, and the processor waits when it has to join a fresh half to an old one.
// The game never puts a stack anywhere but in RAM (srStackCheck watches it), so these ask nothing.
#define SR_AT(addr, type) (*reinterpret_cast<type *>(sr_ram + static_cast<size_t>(static_cast<uint32_t>(addr) & PS2_RAM_MASK)))
#define SR_AT16(addr) (sr_ram + static_cast<size_t>(static_cast<uint32_t>(addr) & (PS2_RAM_MASK & ~0xFu)))
#define SR_SP(offset) (GPR_U32(ctx, 29) + (offset))
#define SR_SPREAD8(offset) SR_AT(SR_SP(offset), const uint8_t)
#define SR_SPREAD16(offset) SR_AT(SR_SP(offset), const uint16_t)
#define SR_SPREAD32(offset) SR_AT(SR_SP(offset), const uint32_t)
#define SR_SPREAD64(offset) SR_AT(SR_SP(offset), const uint64_t)
#define SR_SPREAD128(offset) _mm_load_si128(reinterpret_cast<const __m128i *>(SR_AT16(SR_SP(offset))))
#define SR_SPWRITE8(offset, value) SR_AT(SR_SP(offset), uint8_t) = static_cast<uint8_t>(value)
#define SR_SPWRITE16(offset, value) SR_AT(SR_SP(offset), uint16_t) = static_cast<uint16_t>(value)
#define SR_SPWRITE32(offset, value) SR_AT(SR_SP(offset), uint32_t) = static_cast<uint32_t>(value)
#define SR_SPWRITE64(offset, value) SR_AT(SR_SP(offset), uint64_t) = static_cast<uint64_t>(value)
#define SR_SPWRITE128(offset, value) _mm_store_si128(reinterpret_cast<__m128i *>(SR_AT16(SR_SP(offset))), value)
static PS2_ALWAYS_INLINE void srCopyHalves(uint64_t *__restrict to, const uint64_t *__restrict from)
{
    const uint64_t low = from[0], high = from[1];
    to[0] = low;
    to[1] = high;
}
#define SR_SAVE(offset, reg) srCopyHalves(reinterpret_cast<uint64_t *>(SR_AT16(SR_SP(offset))), reinterpret_cast<const uint64_t *>(&ctx->r[reg]))
#define SR_RESTORE(offset, reg) srCopyHalves(reinterpret_cast<uint64_t *>(&ctx->r[reg]), reinterpret_cast<const uint64_t *>(SR_AT16(SR_SP(offset))))
#ifndef SR_RESTRICT
#define SR_RESTRICT __restrict
#endif
// The game's memory and its registers never overlap: said once, the compiler keeps registers at hand.
#define SR_BEGIN uint8_t *SR_RESTRICT const sr_ram = rdram;

#define SR_CALL(target, back) srCall(rdram, ctx, runtime, target, back)
#define SR_CALLR(target, back) srCallAny(rdram, ctx, runtime, target, back)
#define SR_COUNT (static_cast<uint32_t>(g_sr.cycle))

#ifdef SR_GENERATED
#undef READ8
#undef READ16
#undef READ32
#undef READ64
#undef READ128
#undef WRITE8
#undef WRITE16
#undef WRITE32
#undef WRITE64
#undef WRITE128
static PS2_ALWAYS_INLINE uint8_t srRead8(uint8_t *SR_RESTRICT ram, uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime, uint32_t addr)
{
    if (addr >= PS2_RAM_SIZE) [[unlikely]]
        return Ps2SlowRead8(rdram, ctx, runtime, addr);
    return *reinterpret_cast<const uint8_t *>(ram + static_cast<size_t>(addr));
}
static PS2_ALWAYS_INLINE void srWrite8(uint8_t *SR_RESTRICT ram, uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime, uint32_t addr, uint8_t value)
{
    if (addr >= PS2_RAM_SIZE) [[unlikely]]
        return Ps2SlowWrite8(rdram, ctx, runtime, addr, value);
    *reinterpret_cast<uint8_t *>(ram + static_cast<size_t>(addr)) = value;
}
#define READ8(addr) srRead8(sr_ram, rdram, ctx, runtime, static_cast<uint32_t>(addr))
#define WRITE8(addr, value) srWrite8(sr_ram, rdram, ctx, runtime, static_cast<uint32_t>(addr), static_cast<uint8_t>(value))
static PS2_ALWAYS_INLINE uint16_t srRead16(uint8_t *SR_RESTRICT ram, uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime, uint32_t addr)
{
    if (addr >= PS2_RAM_SIZE) [[unlikely]]
        return Ps2SlowRead16(rdram, ctx, runtime, addr);
    return *reinterpret_cast<const uint16_t *>(ram + static_cast<size_t>(addr));
}
static PS2_ALWAYS_INLINE void srWrite16(uint8_t *SR_RESTRICT ram, uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime, uint32_t addr, uint16_t value)
{
    if (addr >= PS2_RAM_SIZE) [[unlikely]]
        return Ps2SlowWrite16(rdram, ctx, runtime, addr, value);
    *reinterpret_cast<uint16_t *>(ram + static_cast<size_t>(addr)) = value;
}
#define READ16(addr) srRead16(sr_ram, rdram, ctx, runtime, static_cast<uint32_t>(addr))
#define WRITE16(addr, value) srWrite16(sr_ram, rdram, ctx, runtime, static_cast<uint32_t>(addr), static_cast<uint16_t>(value))
static PS2_ALWAYS_INLINE uint32_t srRead32(uint8_t *SR_RESTRICT ram, uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime, uint32_t addr)
{
    if (addr >= PS2_RAM_SIZE) [[unlikely]]
        return Ps2SlowRead32(rdram, ctx, runtime, addr);
    return *reinterpret_cast<const uint32_t *>(ram + static_cast<size_t>(addr));
}
static PS2_ALWAYS_INLINE void srWrite32(uint8_t *SR_RESTRICT ram, uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime, uint32_t addr, uint32_t value)
{
    if (addr >= PS2_RAM_SIZE) [[unlikely]]
        return Ps2SlowWrite32(rdram, ctx, runtime, addr, value);
    *reinterpret_cast<uint32_t *>(ram + static_cast<size_t>(addr)) = value;
}
#define READ32(addr) srRead32(sr_ram, rdram, ctx, runtime, static_cast<uint32_t>(addr))
#define WRITE32(addr, value) srWrite32(sr_ram, rdram, ctx, runtime, static_cast<uint32_t>(addr), static_cast<uint32_t>(value))
static PS2_ALWAYS_INLINE uint64_t srRead64(uint8_t *SR_RESTRICT ram, uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime, uint32_t addr)
{
    if (addr >= PS2_RAM_SIZE) [[unlikely]]
        return Ps2SlowRead64(rdram, ctx, runtime, addr);
    return *reinterpret_cast<const uint64_t *>(ram + static_cast<size_t>(addr));
}
static PS2_ALWAYS_INLINE void srWrite64(uint8_t *SR_RESTRICT ram, uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime, uint32_t addr, uint64_t value)
{
    if (addr >= PS2_RAM_SIZE) [[unlikely]]
        return Ps2SlowWrite64(rdram, ctx, runtime, addr, value);
    *reinterpret_cast<uint64_t *>(ram + static_cast<size_t>(addr)) = value;
}
#define READ64(addr) srRead64(sr_ram, rdram, ctx, runtime, static_cast<uint32_t>(addr))
#define WRITE64(addr, value) srWrite64(sr_ram, rdram, ctx, runtime, static_cast<uint32_t>(addr), static_cast<uint64_t>(value))
#define READ128(addr) Ps2GuestRead128(sr_ram, ctx, runtime, static_cast<uint32_t>(addr))
#define WRITE128(addr, value) Ps2GuestWrite128(sr_ram, ctx, runtime, static_cast<uint32_t>(addr), (value))
#endif
