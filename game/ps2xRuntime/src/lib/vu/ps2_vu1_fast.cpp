// Fast VU1 engine for Speed Racer: every instruction pair is decoded once into two handlers, the four
// lanes are computed together, and the hazards are a small scoreboard. Same results and cycle counts as
// the reference interpreter in ps2_vu1_core.cpp (SR_VUCHECK=1 runs both and compares them).
// The VU rounds the product before it adds: never merge the two.
#pragma float_control(precise, on)
#pragma fp_contract(off)
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <memory>
#include <vector>
#include <immintrin.h>
#include "ps2_vu1_open.h"
#include "runtime/gs/ps2_gif_arbiter.h"
#include "runtime/gs/gs_frontend.h"
#include "runtime/ps2_memory.h"
#include "ps2_vu1_detail.h"
#include "ps2_vu1_fast.h"
#include "ps2_vu1_native.h"

namespace
{
    using VU = VU1Interpreter;
    struct Fast;
    struct FastPair;
    using Handler = void (*)(Fast &, const FastPair &);

    struct alignas(16) FastPair
    {
        __m128i readMask[4];
        __m128 upperMask, lowerMask;   // lanes written (none for vf0)
        __m128i upperReady, lowerReady; // lanes whose ready time changes
        uint64_t raw;
        Handler upper, lower, upperPlain, upperFlags;
        uint32_t upperWord, lowerWord;
        int32_t imm;
        uint8_t read[4];
        uint8_t fs, ft, upperDst, upperDest;   // upper operands
        uint8_t ls, lt, lowerDst, lowerDest;   // lower VF operands
        uint8_t is, it, id;                    // lower VI operands
        uint8_t viRead0, viRead1, viWrite, viLatency;
        uint8_t reads, shadow, maxLatency;
        bool delaysBranch, reserved, usesFdiv, usesEfu, waitP, kick, endBits, readsMacStatus, valid;
    };

    struct FlagEvent
    {
        uint32_t ready, issue, mac, status, sticky, clip;
        bool writesMac, writesStatus, writesSticky, writesClip;
    };

    constexpr uint32_t kNever = 0xFFFFFFFFu;

    struct Fast
    {
        alignas(16) uint32_t vfReady[32][4];
        uint32_t viReady[16];
        VU *vu;
        VU1State *s;
        uint8_t *data;
        uint32_t dataMask;
        uint32_t now, nextScalar, pendingMax, kickAt;
        uint64_t base;
        unsigned hostCsr, vuCsr;
        FlagEvent ring[64];
        uint32_t head, tail;
        const uint8_t *code;
        uint64_t generation;
        bool haveCode, needFlags, fresh;
        uint32_t flagReaders;
        uint64_t pairsRun, programs, cyclesRun, nanos;
        FastPair pairs[2048];
    };

    Fast &fast()
    {
        static Fast *f = new Fast();
        return *f;
    }

    alignas(16) const uint32_t kLanes[16][4] = {
        {0, 0, 0, 0}, {0, 0, 0, ~0u}, {0, 0, ~0u, 0}, {0, 0, ~0u, ~0u}, {0, ~0u, 0, 0}, {0, ~0u, 0, ~0u}, {0, ~0u, ~0u, 0}, {0, ~0u, ~0u, ~0u}, {~0u, 0, 0, 0}, {~0u, 0, 0, ~0u}, {~0u, 0, ~0u, 0}, {~0u, 0, ~0u, ~0u}, {~0u, ~0u, 0, 0}, {~0u, ~0u, 0, ~0u}, {~0u, ~0u, ~0u, 0}, {~0u, ~0u, ~0u, ~0u}};
    const uint8_t kReverse[16] = {0, 8, 4, 12, 2, 10, 6, 14, 1, 9, 5, 13, 3, 11, 7, 15};
    const uint8_t kSpread[8] = {0, 1, 4, 5, 16, 17, 20, 21};

    __forceinline __m128 lanes(uint32_t dest) { return _mm_load_ps(reinterpret_cast<const float *>(kLanes[dest & 15u])); }

    // Exponent 255 is an ordinary large number on the VU; denormals are zero (DAZ does it for arithmetic).
    __forceinline __m128 norm(__m128 v)
    {
        const __m128i bits = _mm_castps_si128(v), exp = _mm_set1_epi32(0x7F800000);
        const __m128i big = _mm_cmpeq_epi32(_mm_and_si128(bits, exp), exp);
        const __m128i limit = _mm_or_si128(_mm_and_si128(bits, _mm_set1_epi32(static_cast<int>(0x80000000u))), _mm_set1_epi32(0x7F7FFFFF));
        return _mm_castsi128_ps(_mm_blendv_epi8(bits, limit, big));
    }

    __forceinline __m128 normZero(__m128 v)
    {
        v = norm(v);
        const __m128i bits = _mm_castps_si128(v);
        const __m128i tiny = _mm_cmpeq_epi32(_mm_and_si128(bits, _mm_set1_epi32(0x7F800000)), _mm_setzero_si128());
        return _mm_castsi128_ps(_mm_andnot_si128(_mm_and_si128(tiny, _mm_set1_epi32(0x7FFFFFFF)), bits));
    }

    __forceinline void blendStore(float *dst, __m128 value, __m128 mask) { _mm_storeu_ps(dst, _mm_blendv_ps(_mm_loadu_ps(dst), value, mask)); }

    void commitFlags(Fast &f, uint32_t upTo)
    {
        VU1State &s = *f.s;
        while (f.head != f.tail)
        {
            const FlagEvent &e = f.ring[f.head & 63u];
            if (e.ready > upTo)
                break;
            if (e.writesMac)
                s.mac = e.mac;
            if (e.writesStatus)
            {
                const uint32_t current = e.status & 0xFu;
                s.status = (s.status & 0xFF0u) | current | ((current | e.sticky) << 6);
            }
            if (e.writesSticky)
                s.status = (s.status & 0x03Fu) | (e.status & 0xFC0u);
            if (e.writesClip)
                s.clip = e.clip;
            ++f.head;
        }
    }

    __forceinline FlagEvent &pushFlag(Fast &f)
    {
        if (f.tail - f.head >= 64u)
            commitFlags(f, f.now);
        FlagEvent &e = f.ring[f.tail++ & 63u];
        e = {};
        e.issue = f.now;
        e.ready = f.now + 4u;
        return e;
    }

    void commitScalars(Fast &f)
    {
        VU &vu = *f.vu;
        VU1State &s = *f.s;
        const uint64_t cycle = f.base + f.now;
        if (vu.m_fdiv.valid && vu.m_fdiv.readyCycle <= cycle)
        {
            commitFlags(f, static_cast<uint32_t>(vu.m_fdiv.readyCycle - f.base));
            s.q = vu.m_fdiv.value;
            const uint32_t di = vu.m_fdiv.statusDi & 0x30u;
            s.status = (s.status & 0xFCFu) | di | (di << 6);
            vu.m_fdiv.valid = false;
        }
        for (int pass = 0; pass < 2; ++pass)
        {
            VU::ScalarPipelineEntry *first = nullptr;
            for (auto &e : vu.m_efu)
                if (e.valid && e.readyCycle <= cycle && (!first || e.readyCycle < first->readyCycle))
                    first = &e;
            if (!first)
                break;
            s.p = first->value;
            first->valid = false;
        }
        uint64_t next = ~0ull;
        if (vu.m_fdiv.valid)
            next = vu.m_fdiv.readyCycle;
        for (const auto &e : vu.m_efu)
            if (e.valid)
                next = std::min(next, e.readyCycle);
        f.nextScalar = next == ~0ull ? kNever : static_cast<uint32_t>(next - f.base);
    }

    // PATH1 takes one quadword every two cycles while the program keeps running.
    void catchUpKick(Fast &f, uint32_t to)
    {
        VU &vu = *f.vu;
        auto &k = vu.m_xgkick;
        if (!k.active)
            return;
        k.cycleCredit += to - f.kickAt;
        f.kickAt = to;
        while (k.active && k.cycleCredit >= 2u)
        {
            uint32_t count = 1u;
            if (k.currentTagEnd > k.copiedBytes)
                count = std::max(1u, std::min(k.cycleCredit / 2u, (k.currentTagEnd - k.copiedBytes) / 16u));
            if (k.copiedBytes > VU::XgkickPipeline::kBufferSize - count * 16u)
            {
                vu.m_cycle = f.base + to;
                vu.reportReservedInstruction(false, 0xFFFFFFFBu);
                k.active = false;
                return;
            }
            k.cycleCredit -= count * 2u;
            const uint32_t offset = k.copiedBytes;
            for (uint32_t n = 0; n < count; ++n)
                _mm_storeu_si128(reinterpret_cast<__m128i *>(k.packet.data() + offset + n * 16u),
                                 _mm_loadu_si128(reinterpret_cast<const __m128i *>(f.data + ((k.sourceAddress + offset + n * 16u) & f.dataMask))));
            k.copiedBytes += count * 16u;
            if (k.currentTagEnd == 0u)
            {
                uint64_t tag = 0;
                std::memcpy(&tag, k.packet.data() + offset, sizeof(tag));
                const uint64_t nloop = tag & 0x7FFFu;
                const uint32_t format = static_cast<uint32_t>((tag >> 58) & 3u);
                uint32_t nreg = static_cast<uint32_t>((tag >> 60) & 0xFu);
                nreg = nreg ? nreg : 16u;
                const uint64_t bytes = 16u + (format == 0u ? nloop * nreg * 16u : format == 1u ? ((nloop * nreg + 1u) & ~1ull) * 8u : nloop * 16u);
                if (bytes > VU::XgkickPipeline::kBufferSize - offset)
                {
                    vu.m_cycle = f.base + to;
                    vu.reportReservedInstruction(false, 0xFFFFFFFBu);
                    k.active = false;
                    return;
                }
                k.currentTagEnd = offset + static_cast<uint32_t>(bytes);
                k.currentTagEop = ((tag >> 15) & 1u) != 0u;
                if (k.currentTagEop)
                    k.totalBytes = k.currentTagEnd;
            }
            if (k.copiedBytes >= k.currentTagEnd)
            {
                if (k.currentTagEop)
                {
                    _mm_setcsr(f.hostCsr);
                    vu.finishXgkick();
                    _mm_setcsr(f.vuCsr);
                }
                else
                {
                    k.currentTagEnd = 0u;
                    k.currentTagEop = false;
                }
            }
        }
    }

    // Bytes of the packet that are still to be copied, as the memory stands now (0: cannot be told).
    uint32_t kickRemaining(const Fast &f)
    {
        const auto &k = f.vu->m_xgkick;
        if (!k.active)
            return 0u;
        uint32_t end = k.currentTagEnd;
        bool last = k.currentTagEnd != 0u && k.currentTagEop;
        if (end == 0u)
            end = k.copiedBytes;
        for (uint32_t tags = 0; !last; ++tags)
        {
            uint64_t tag = 0;
            std::memcpy(&tag, f.data + ((k.sourceAddress + end) & f.dataMask & ~15u), sizeof(tag));
            const uint64_t nloop = tag & 0x7FFFu;
            const uint32_t format = static_cast<uint32_t>((tag >> 58) & 3u);
            uint32_t nreg = static_cast<uint32_t>((tag >> 60) & 0xFu);
            nreg = nreg ? nreg : 16u;
            const uint64_t bytes = 16u + (format == 0u ? nloop * nreg * 16u : format == 1u ? ((nloop * nreg + 1u) & ~1ull) * 8u : nloop * 16u);
            if (tags == 4096u || bytes > VU::XgkickPipeline::kBufferSize - end)
                return 0u;
            end += static_cast<uint32_t>(bytes);
            last = ((tag >> 15) & 1u) != 0u;
        }
        return end - k.copiedBytes;
    }

    // Lets the packet finish; returns the cycle at which it is through.
    uint32_t finishKick(Fast &f, uint32_t now)
    {
        const auto &k = f.vu->m_xgkick;
        if (!k.active)
            return now;
        if (const uint32_t left = kickRemaining(f))
        {
            const uint32_t needed = left / 16u * 2u, at = f.kickAt + (needed > k.cycleCredit ? needed - k.cycleCredit : 0u);
            now = std::max(now, at);
        }
        catchUpKick(f, now);
        while (k.active)
            catchUpKick(f, ++now);
        return now;
    }

    // ---- upper ----------------------------------------------------------------------------------
    enum Kind { Add, Sub, Mul, MAdd, MSub };
    enum Source { BcX, BcY, BcZ, BcW, Full, SrcQ, SrcI, Cross };

    struct Classes { uint32_t z, s, u, o; };
    __forceinline Classes classify(__m256d v, uint32_t laneBits)
    {
        const __m256d mag = _mm256_andnot_pd(_mm256_set1_pd(-0.0), v);
        Classes c;
        c.z = static_cast<uint32_t>(_mm256_movemask_pd(_mm256_cmp_pd(mag, _mm256_setzero_pd(), _CMP_EQ_OQ)));
        c.s = static_cast<uint32_t>(_mm256_movemask_pd(v)) & laneBits;
        c.u = static_cast<uint32_t>(_mm256_movemask_pd(_mm256_cmp_pd(mag, _mm256_set1_pd(std::numeric_limits<float>::min()), _CMP_LT_OQ))) & ~c.z & laneBits;
        c.o = static_cast<uint32_t>(_mm256_movemask_pd(_mm256_cmp_pd(mag, _mm256_set1_pd(std::numeric_limits<float>::max()), _CMP_GT_OQ))) & laneBits;
        c.z = (c.z & laneBits) | c.u;
        return c;
    }
    __forceinline uint32_t anyOf(const Classes &c) { return (c.z ? 1u : 0u) | (c.s ? 2u : 0u) | (c.u ? 4u : 0u) | (c.o ? 8u : 0u); }

    template <Kind K, bool IsCross>
    void fmacFlags(Fast &f, const FastPair &p, __m128 a, __m128 b, __m128 acc)
    {
        if (p.upperDest == 0u)
            return;
        const uint32_t laneBits = kReverse[p.upperDest];
        const __m128i dazless = _mm_setzero_si128();
        (void)dazless;
        const __m256d da = _mm256_cvtps_pd(a), db = _mm256_cvtps_pd(b);
        __m256d exact;
        uint32_t sticky = 0u;
        if constexpr (K == Add)
            exact = _mm256_add_pd(da, db);
        else if constexpr (K == Sub)
            exact = _mm256_sub_pd(da, db);
        else
        {
            exact = _mm256_mul_pd(da, db);
            if constexpr (K != Mul)
            {
                sticky = anyOf(classify(exact, laneBits));
                exact = K == MAdd ? _mm256_add_pd(_mm256_cvtps_pd(acc), exact) : _mm256_sub_pd(_mm256_cvtps_pd(acc), exact);
            }
        }
        if constexpr (IsCross)
            exact = _mm256_blend_pd(exact, _mm256_setzero_pd(), 8);
        const Classes c = classify(exact, laneBits);
        FlagEvent &e = pushFlag(f);
        e.mac = kReverse[c.z] | (static_cast<uint32_t>(kReverse[c.s]) << 4) | (static_cast<uint32_t>(kReverse[c.u]) << 8) | (static_cast<uint32_t>(kReverse[c.o]) << 12);
        e.status = anyOf(c);
        e.sticky = sticky;
        e.writesMac = e.writesStatus = true;
    }

    template <Kind K, Source S, bool ToAcc, bool Flags>
    void fmac(Fast &f, const FastPair &p)
    {
        VU1State &s = *f.s;
        __m128 a = norm(_mm_loadu_ps(s.vf[p.fs])), b;
        if constexpr (S <= BcW)
            b = norm(_mm_set1_ps(s.vf[p.ft][S]));
        else if constexpr (S == SrcQ)
            b = norm(_mm_set1_ps(s.q));
        else if constexpr (S == SrcI)
            b = norm(_mm_set1_ps(s.i));
        else
            b = norm(_mm_loadu_ps(s.vf[p.ft]));
        if constexpr (S == Cross)
        {
            a = _mm_shuffle_ps(a, a, _MM_SHUFFLE(3, 0, 2, 1));
            b = _mm_shuffle_ps(b, b, _MM_SHUFFLE(3, 1, 0, 2));
        }
        __m128 acc = _mm_setzero_ps(), r;
        if constexpr (K == MAdd || K == MSub)
            acc = norm(_mm_loadu_ps(s.acc));
        if constexpr (K == Add)
            r = _mm_add_ps(a, b);
        else if constexpr (K == Sub)
            r = _mm_sub_ps(a, b);
        else if constexpr (K == Mul)
            r = _mm_mul_ps(a, b);
        else if constexpr (K == MAdd)
            r = _mm_add_ps(acc, _mm_mul_ps(a, b));
        else
            r = _mm_sub_ps(acc, _mm_mul_ps(a, b));
        if constexpr (S == Cross)
            r = _mm_blend_ps(r, _mm_setzero_ps(), 8);
        if constexpr (Flags)
            fmacFlags<K, S == Cross>(f, p, a, b, acc);
        blendStore(ToAcc ? s.acc : s.vf[p.upperDst], r, p.upperMask);
    }

    template <bool IsMax, Source S>
    void minMax(Fast &f, const FastPair &p)
    {
        VU1State &s = *f.s;
        const __m128 a = normZero(_mm_loadu_ps(s.vf[p.fs]));
        __m128 b;
        if constexpr (S <= BcW)
            b = _mm_set1_ps(s.vf[p.ft][S]);
        else if constexpr (S == SrcI)
            b = _mm_set1_ps(s.i);
        else
            b = _mm_loadu_ps(s.vf[p.ft]);
        b = normZero(b);
        blendStore(s.vf[p.upperDst], IsMax ? _mm_max_ps(a, b) : _mm_min_ps(a, b), p.upperMask);
    }

    template <int Shift>
    void itof(Fast &f, const FastPair &p)
    {
        VU1State &s = *f.s;
        __m128 r = _mm_cvtepi32_ps(_mm_loadu_si128(reinterpret_cast<const __m128i *>(s.vf[p.fs])));
        if constexpr (Shift != 0)
            r = _mm_mul_ps(r, _mm_set1_ps(1.0f / static_cast<float>(1 << Shift)));
        blendStore(s.vf[p.upperDst], r, p.upperMask);
    }

    template <int Shift>
    void ftoi(Fast &f, const FastPair &p)
    {
        VU1State &s = *f.s;
        const __m128 v = _mm_mul_ps(norm(_mm_loadu_ps(s.vf[p.fs])), _mm_set1_ps(static_cast<float>(1 << Shift)));
        const __m128 high = _mm_cmpge_ps(v, _mm_set1_ps(2147483648.0f));
        const __m128 r = _mm_blendv_ps(_mm_castsi128_ps(_mm_cvttps_epi32(v)), _mm_castsi128_ps(_mm_set1_epi32(0x7FFFFFFF)), high);
        blendStore(s.vf[p.upperDst], r, p.upperMask);
    }

    void upperAbs(Fast &f, const FastPair &p)
    {
        VU1State &s = *f.s;
        blendStore(s.vf[p.upperDst], _mm_andnot_ps(_mm_set1_ps(-0.0f), normZero(_mm_loadu_ps(s.vf[p.fs]))), p.upperMask);
    }

    void upperClip(Fast &f, const FastPair &p)
    {
        VU1State &s = *f.s;
        uint32_t w = 0u;
        std::memcpy(&w, &s.vf[p.ft][3], sizeof(w));
        const __m128i limit = _mm_set1_epi32((w & 0x7F800000u) != 0u ? static_cast<int>(w & 0x7FFFFFFFu) : 0x007FFFFF);
        const __m128i v = _mm_loadu_si128(reinterpret_cast<const __m128i *>(s.vf[p.fs]));
        const int over = _mm_movemask_ps(_mm_castsi128_ps(_mm_cmpgt_epi32(v, limit)));
        const int under = _mm_movemask_ps(_mm_castsi128_ps(_mm_cmpgt_epi32(_mm_xor_si128(v, _mm_set1_epi32(static_cast<int>(0x80000000u))), limit)));
        VU &vu = *f.vu;
        vu.m_workingClip = ((vu.m_workingClip << 6) | kSpread[over & 7] | (static_cast<uint32_t>(kSpread[under & 7]) << 1)) & 0xFFFFFFu;
        FlagEvent &e = pushFlag(f);
        e.clip = vu.m_workingClip;
        e.writesClip = true;
    }

    void nothing(Fast &, const FastPair &) {}

    // ---- lower ----------------------------------------------------------------------------------
    __forceinline uint8_t *at(Fast &f, uint32_t quadword) { return f.data + ((quadword * 16u) & f.dataMask); }
    __forceinline void load(Fast &f, const FastPair &p, uint32_t quadword) { blendStore(f.s->vf[p.lowerDst], _mm_loadu_ps(reinterpret_cast<const float *>(at(f, quadword))), p.lowerMask); }
    __forceinline void store(Fast &f, const FastPair &p, uint32_t quadword, __m128 value)
    {
        catchUpKick(f, f.now);
        blendStore(reinterpret_cast<float *>(at(f, quadword)), value, lanes(p.lowerDest));
    }
    __forceinline __m128 splat(int32_t v) { return _mm_castsi128_ps(_mm_set1_epi32(v)); }
    __forceinline void branch(Fast &f, const FastPair &p)
    {
        VU1State &s = *f.s;
        s.branchPending = true;
        s.branchTarget = (s.pc + 8u + static_cast<uint32_t>(p.imm * 8)) & 0x3FFFu;
        s.branchDelay = 1u;
    }

    void lq(Fast &f, const FastPair &p) { load(f, p, static_cast<uint32_t>(f.s->vi[p.is] + p.imm)); }
    void sq(Fast &f, const FastPair &p) { store(f, p, static_cast<uint32_t>(f.s->vi[p.it] + p.imm), _mm_loadu_ps(f.s->vf[p.ls])); }
    void lqi(Fast &f, const FastPair &p)
    {
        int32_t &vi = f.s->vi[p.is];
        load(f, p, static_cast<uint16_t>(vi));
        if (p.is)
            vi = static_cast<int16_t>(vi + 1);
    }
    void sqi(Fast &f, const FastPair &p)
    {
        int32_t &vi = f.s->vi[p.it];
        store(f, p, static_cast<uint16_t>(vi), _mm_loadu_ps(f.s->vf[p.ls]));
        if (p.it)
            vi = static_cast<int16_t>(vi + 1);
    }
    void lqd(Fast &f, const FastPair &p)
    {
        int32_t &vi = f.s->vi[p.is];
        if (p.is)
            vi = static_cast<int16_t>(vi - 1);
        load(f, p, static_cast<uint16_t>(vi));
    }
    void sqd(Fast &f, const FastPair &p)
    {
        int32_t &vi = f.s->vi[p.it];
        if (p.it)
            vi = static_cast<int16_t>(vi - 1);
        store(f, p, static_cast<uint16_t>(vi), _mm_loadu_ps(f.s->vf[p.ls]));
    }
    __forceinline void loadInt(Fast &f, const FastPair &p, uint32_t quadword)
    {
        const uint32_t d = p.lowerDest, lane = (d & 8u) ? 0u : (d & 4u) ? 1u : (d & 2u) ? 2u : 3u;
        int16_t v = 0;
        std::memcpy(&v, at(f, quadword) + lane * 4u, sizeof(v));
        if (p.it)
            f.s->vi[p.it] = v;
    }
    void ilw(Fast &f, const FastPair &p) { loadInt(f, p, static_cast<uint32_t>(f.s->vi[p.is] + p.imm)); }
    void ilwr(Fast &f, const FastPair &p) { loadInt(f, p, static_cast<uint16_t>(f.s->vi[p.is])); }
    void isw(Fast &f, const FastPair &p) { store(f, p, static_cast<uint32_t>(f.s->vi[p.is] + p.imm), splat(f.s->vi[p.it] & 0xFFFF)); }
    void iswr(Fast &f, const FastPair &p) { store(f, p, static_cast<uint16_t>(f.s->vi[p.is]), splat(f.s->vi[p.it] & 0xFFFF)); }
    void iaddImm(Fast &f, const FastPair &p)
    {
        if (p.it)
            f.s->vi[p.it] = static_cast<int16_t>(f.s->vi[p.is] + p.imm);
    }
    template <int Op>
    void ialu(Fast &f, const FastPair &p)
    {
        const int32_t a = f.s->vi[p.is], b = f.s->vi[p.it];
        if (p.id)
            f.s->vi[p.id] = Op == 0 ? static_cast<int16_t>(a + b) : Op == 1 ? static_cast<int16_t>(a - b) : Op == 2 ? (a & b) : (a | b);
    }
    void branchAlways(Fast &f, const FastPair &p)
    {
        if (p.it)
            f.s->vi[p.it] = static_cast<int32_t>((f.s->pc + 16u) / 8u);
        branch(f, p);
    }
    void jump(Fast &f, const FastPair &p)
    {
        VU1State &s = *f.s;
        const uint32_t target = (static_cast<uint32_t>(static_cast<uint16_t>(f.vu->readBranchVi(p.is))) * 8u) & 0x3FFFu;
        if (p.it)
            s.vi[p.it] = static_cast<int32_t>((s.pc + 16u) / 8u);
        s.branchPending = true;
        s.branchTarget = target;
        s.branchDelay = 1u;
    }
    template <int Op>
    void branchIf(Fast &f, const FastPair &p)
    {
        const int16_t a = static_cast<int16_t>(f.vu->readBranchVi(p.is));
        bool take;
        if constexpr (Op < 2)
        {
            const int16_t b = static_cast<int16_t>(f.vu->readBranchVi(p.it));
            take = Op == 0 ? a == b : a != b;
        }
        else
            take = Op == 2 ? a < 0 : Op == 3 ? a > 0 : Op == 4 ? a <= 0 : a >= 0;
        if (take)
            branch(f, p);
    }
    void move(Fast &f, const FastPair &p) { blendStore(f.s->vf[p.lowerDst], _mm_loadu_ps(f.s->vf[p.ls]), p.lowerMask); }
    void mr32(Fast &f, const FastPair &p)
    {
        const __m128 v = _mm_loadu_ps(f.s->vf[p.ls]);
        blendStore(f.s->vf[p.lowerDst], _mm_shuffle_ps(v, v, _MM_SHUFFLE(0, 3, 2, 1)), p.lowerMask);
    }
    void mtir(Fast &f, const FastPair &p)
    {
        int16_t v = 0;
        std::memcpy(&v, &f.s->vf[p.ls][p.lowerDest & 3u], sizeof(v));
        if (p.it)
            f.s->vi[p.it] = v;
    }
    void mfir(Fast &f, const FastPair &p) { blendStore(f.s->vf[p.lowerDst], splat(static_cast<int16_t>(f.s->vi[p.is])), p.lowerMask); }
    void loi(Fast &f, const FastPair &p)
    {
        float v = 0.0f;
        std::memcpy(&v, &p.lowerWord, sizeof(v));
        f.s->i = _mm_cvtss_f32(normZero(_mm_set_ss(v)));
    }
    void xtop(Fast &f, const FastPair &p)
    {
        if (p.it)
            f.s->vi[p.it] = static_cast<int32_t>(f.s->top & 0x3FFu);
    }
    void divide(Fast &f, const FastPair &p)
    {
        VU1State &s = *f.s;
        const float num = f.vu->normalizeOperand(s.vf[p.ls][p.lowerDest & 3u]);
        const float den = f.vu->normalizeOperand(s.vf[p.lt][(p.lowerDest >> 2) & 3u]);
        uint32_t di = 0u;
        float result;
        if (den == 0.0f)
        {
            di = num == 0.0f ? 0x10u : 0x20u;
            result = std::signbit(num) != std::signbit(den) ? -std::numeric_limits<float>::max() : std::numeric_limits<float>::max();
        }
        else
            result = _mm_cvtss_f32(_mm_div_ss(_mm_set_ss(num), _mm_set_ss(den)));
        f.vu->m_cycle = f.base + f.now;
        f.vu->queueQ(result, 7u, di);
        f.nextScalar = std::min(f.nextScalar, f.now + 7u);
    }
    void kick(Fast &f, const FastPair &p)
    {
        auto &k = f.vu->m_xgkick;
        k.sourceAddress = (static_cast<uint32_t>(static_cast<uint16_t>(f.s->vi[p.is])) * 16u) & f.dataMask;
        k.totalBytes = k.copiedBytes = k.currentTagEnd = 0u;
        k.cycleCredit = 1u;
        k.issueCycle = f.base + f.now;
        k.currentTagEop = false;
        k.active = true;
        f.kickAt = f.now;
    }
    void fcset(Fast &f, const FastPair &p)
    {
        f.vu->m_workingClip = p.lowerWord & 0xFFFFFFu;
        for (uint32_t n = f.head; n != f.tail; ++n)
            if (f.ring[n & 63u].issue == f.now)
                f.ring[n & 63u].writesClip = false;
        FlagEvent &e = pushFlag(f);
        e.clip = f.vu->m_workingClip;
        e.writesClip = true;
    }
    void fsset(Fast &f, const FastPair &p)
    {
        for (uint32_t n = f.head; n != f.tail; ++n)
            if (f.ring[n & 63u].issue == f.now)
                f.ring[n & 63u].writesStatus = false;
        FlagEvent &e = pushFlag(f);
        e.status = ((((p.lowerWord >> 21) & 1u) << 11) | (p.lowerWord & 0x7FFu)) & 0xFC0u;
        e.writesSticky = true;
    }
    // Everything rare goes through the reference implementation.
    void lowerReference(Fast &f, const FastPair &p)
    {
        VU1State &s = *f.s;
        commitFlags(f, f.now);
        f.vu->m_cycle = f.base + f.now;
        f.vu->execLower(p.lowerWord, f.data, f.dataMask + 1u, *f.vu->m_activeGs, f.vu->m_activeMemory, p.upperWord);
        s.vf[0][0] = s.vf[0][1] = s.vf[0][2] = 0.0f;
        s.vf[0][3] = 1.0f;
        f.nextScalar = 0u; // re-evaluated by commitScalars at the next pair
    }
    void lowerFlagRead(Fast &f, const FastPair &p)
    {
        commitFlags(f, f.now);
        f.vu->execLower(p.lowerWord, f.data, f.dataMask + 1u, *f.vu->m_activeGs, f.vu->m_activeMemory, p.upperWord);
    }

    // ---- decode ---------------------------------------------------------------------------------
    template <Kind K, Source S>
    void setFmac(FastPair &p, bool toAcc)
    {
        p.upperPlain = toAcc ? fmac<K, S, true, false> : fmac<K, S, false, false>;
        p.upperFlags = toAcc ? fmac<K, S, true, true> : fmac<K, S, false, true>;
    }
    template <Kind K>
    void setBroadcast(FastPair &p, uint32_t lane, bool toAcc)
    {
        if (lane == 0u) setFmac<K, BcX>(p, toAcc);
        else if (lane == 1u) setFmac<K, BcY>(p, toAcc);
        else if (lane == 2u) setFmac<K, BcZ>(p, toAcc);
        else setFmac<K, BcW>(p, toAcc);
    }

    void chooseUpper(FastPair &p)
    {
        const uint32_t u = p.upperWord;
        const uint32_t op = u & 0x3Fu;
        const bool special = op >= 0x3Cu;
        const uint32_t k = special ? ((u & 3u) | ((u >> 4) & 0x7Cu)) : op;
        p.upperPlain = p.upperFlags = nothing;
        if (k < 0x10u) // the same layout in both groups
        {
            if (k < 4u) setBroadcast<Add>(p, k & 3u, special);
            else if (k < 8u) setBroadcast<Sub>(p, k & 3u, special);
            else if (k < 12u) setBroadcast<MAdd>(p, k & 3u, special);
            else setBroadcast<MSub>(p, k & 3u, special);
            return;
        }
        if (k >= 0x18u && k <= 0x1Bu)
            return setBroadcast<Mul>(p, k & 3u, special);
        switch (k)
        {
        case 0x1C: return setFmac<Mul, SrcQ>(p, special);
        case 0x1E: return setFmac<Mul, SrcI>(p, special);
        case 0x20: return setFmac<Add, SrcQ>(p, special);
        case 0x21: return setFmac<MAdd, SrcQ>(p, special);
        case 0x22: return setFmac<Add, SrcI>(p, special);
        case 0x23: return setFmac<MAdd, SrcI>(p, special);
        case 0x24: return setFmac<Sub, SrcQ>(p, special);
        case 0x25: return setFmac<MSub, SrcQ>(p, special);
        case 0x26: return setFmac<Sub, SrcI>(p, special);
        case 0x27: return setFmac<MSub, SrcI>(p, special);
        case 0x28: return setFmac<Add, Full>(p, special);
        case 0x29: return setFmac<MAdd, Full>(p, special);
        case 0x2A: return setFmac<Mul, Full>(p, special);
        case 0x2C: return setFmac<Sub, Full>(p, special);
        case 0x2D: return setFmac<MSub, Full>(p, special);
        case 0x2E: return special ? setFmac<Mul, Cross>(p, true) : setFmac<MSub, Cross>(p, false);
        default: break;
        }
        Handler h = nothing;
        if (!special)
        {
            static const Handler maxBc[4] = {minMax<true, BcX>, minMax<true, BcY>, minMax<true, BcZ>, minMax<true, BcW>};
            static const Handler minBc[4] = {minMax<false, BcX>, minMax<false, BcY>, minMax<false, BcZ>, minMax<false, BcW>};
            if (k <= 0x13u) h = maxBc[k & 3u];
            else if (k <= 0x17u) h = minBc[k & 3u];
            else if (k == 0x1Du) h = minMax<true, SrcI>;
            else if (k == 0x1Fu) h = minMax<false, SrcI>;
            else if (k == 0x2Bu) h = minMax<true, Full>;
            else if (k == 0x2Fu) h = minMax<false, Full>;
        }
        else
        {
            switch (k)
            {
            case 0x10: h = itof<0>; break;
            case 0x11: h = itof<4>; break;
            case 0x12: h = itof<12>; break;
            case 0x13: h = itof<15>; break;
            case 0x14: h = ftoi<0>; break;
            case 0x15: h = ftoi<4>; break;
            case 0x16: h = ftoi<12>; break;
            case 0x17: h = ftoi<15>; break;
            case 0x1D: h = upperAbs; break;
            case 0x1F: h = upperClip; break;
            default: break;
            }
        }
        p.upperPlain = p.upperFlags = h;
    }

    void chooseLower(FastPair &p, bool immediate)
    {
        const uint32_t w = p.lowerWord;
        p.lower = nothing;
        if (immediate)
        {
            p.lower = loi;
            return;
        }
        if (w == 0u || w == 0x8000033Cu)
            return;
        p.ls = FS(w);
        p.lt = FT(w);
        p.is = VIS(w);
        p.it = VIT(w);
        p.id = VID(w);
        p.lowerDest = DEST(w);
        p.imm = IMM11(w);
        p.lower = lowerReference;
        const uint32_t op = (w >> 25) & 0x7Fu;
        switch (op)
        {
        case 0x00: p.lower = lq; return;
        case 0x01: p.lower = sq; return;
        case 0x04: p.lower = ilw; return;
        case 0x05: p.lower = isw; return;
        case 0x08:
        case 0x09:
            p.imm = static_cast<int16_t>((w & 0x7FFu) | ((w >> 10) & 0x7800u));
            if (op == 0x09)
                p.imm = -p.imm;
            p.lower = iaddImm;
            return;
        case 0x10: case 0x12: case 0x13: case 0x1C:
            p.lower = lowerFlagRead; return;
        case 0x14: case 0x16: case 0x17: case 0x18: case 0x1A: case 0x1B:
            p.readsMacStatus = true; p.lower = lowerFlagRead; return;
        case 0x11: p.lower = fcset; return;
        case 0x15: p.lower = fsset; return;
        case 0x20: p.it = 0; p.lower = branchAlways; return;
        case 0x21: p.lower = branchAlways; return;
        case 0x24: p.it = 0; p.lower = jump; return;
        case 0x25: p.lower = jump; return;
        case 0x28: p.lower = branchIf<0>; return;
        case 0x29: p.lower = branchIf<1>; return;
        case 0x2C: p.lower = branchIf<2>; return;
        case 0x2D: p.lower = branchIf<3>; return;
        case 0x2E: p.lower = branchIf<4>; return;
        case 0x2F: p.lower = branchIf<5>; return;
        case 0x40: break;
        default: return;
        }
        switch (w & 0x3Fu)
        {
        case 0x30: p.lower = ialu<0>; return;
        case 0x31: p.lower = ialu<1>; return;
        case 0x34: p.lower = ialu<2>; return;
        case 0x35: p.lower = ialu<3>; return;
        case 0x32:
            p.imm = static_cast<int32_t>(((w >> 6) & 0x1Fu) << 27) >> 27;
            p.lower = iaddImm;
            return;
        default: break;
        }
        if ((w & 0x3Fu) < 0x3Cu)
            return;
        switch ((w & 3u) | ((w >> 4) & 0x7Cu))
        {
        case 0x30: p.lower = move; return;
        case 0x31: p.lower = mr32; return;
        case 0x34: p.lower = lqi; return;
        case 0x35: p.lower = sqi; return;
        case 0x36: p.lower = lqd; return;
        case 0x37: p.lower = sqd; return;
        case 0x38: p.lower = divide; return;
        case 0x3B: case 0x7B: p.lower = nothing; return;
        case 0x3C: p.lower = mtir; return;
        case 0x3D: p.lower = mfir; return;
        case 0x3E: p.lower = ilwr; return;
        case 0x3F: p.lower = iswr; return;
        case 0x68: p.lower = xtop; return;
        case 0x6C: p.lower = kick; return;
        default: return;
        }
    }

    void decode(VU &vu, const uint8_t *code, uint32_t pc, FastPair &p)
    {
        const VU::DecodedInstructionPair d = vu.decodeInstructionPair(code, pc);
        std::memset(&p, 0, sizeof(p));
        std::memcpy(&p.raw, code + pc, sizeof(p.raw));
        p.valid = true;
        p.upperWord = d.upper;
        p.lowerWord = d.lower;
        p.fs = FS(d.upper);
        p.ft = FT(d.upper);
        p.upperDest = DEST(d.upper);
        p.reserved = d.upperUsage.reserved || d.lowerUsage.reserved;
        chooseUpper(p);
        chooseLower(p, d.iBit);
        p.upper = p.upperPlain;

        const VU::VfAccess uw = d.upperUsage.vfWrite, lw = d.lowerUsage.vfWrite;
        p.upperDst = uw.reg;
        p.upperMask = d.upperUsage.accWrite ? lanes(d.upperUsage.accWrite) : lanes(uw.reg ? uw.lanes : 0u);
        p.upperReady = _mm_castps_si128(lanes(uw.reg ? uw.lanes : 0u));
        p.lowerDst = lw.reg;
        p.lowerMask = lanes(lw.reg ? lw.lanes : 0u);
        p.lowerReady = _mm_castps_si128(lanes(lw.reg && d.suppressedLowerVf != lw.reg ? lw.lanes : 0u));
        p.shadow = d.upperVfShadowReg;

        for (const VU::InstructionUsage *usage : {&d.upperUsage, &d.lowerUsage})
            for (uint32_t n = 0; n < usage->vfReadCount; ++n)
                if (usage->vfRead[n].reg != 0u)
                {
                    p.read[p.reads] = usage->vfRead[n].reg;
                    p.readMask[p.reads++] = _mm_castps_si128(lanes(usage->vfRead[n].lanes));
                }
        for (uint32_t reg = 1; reg < 16u; ++reg)
        {
            if ((d.lowerUsage.viRead >> reg) & 1u)
                (p.viRead0 ? p.viRead1 : p.viRead0) = static_cast<uint8_t>(reg);
            if (((d.lowerUsage.viWrite >> reg) & 1u) && !p.viWrite)
                p.viWrite = static_cast<uint8_t>(reg);
        }
        p.viLatency = d.lowerUsage.viLatency ? d.lowerUsage.viLatency : d.lowerUsage.latency;
        p.delaysBranch = p.viWrite != 0u && d.lowerUsage.delaysNextBranchRead;
        p.usesFdiv = d.lowerUsage.pipeline == VU::PipelineFdiv || d.lowerUsage.waitQ;
        p.usesEfu = d.lowerUsage.pipeline == VU::PipelineEfu;
        p.waitP = d.lowerUsage.waitP;
        p.kick = d.lowerUsage.pipeline == VU::PipelineXgkick;
        p.endBits = d.eBit || d.dBit || d.tBit;
        const uint32_t op = d.upper & 0x3Fu, k = (d.upper & 3u) | ((d.upper >> 4) & 0x7Cu);
        if (!(op >= 0x3Cu && (k == 0x2Fu || k == 0x30u)))
            p.maxLatency = 4u;
        if (d.lowerUsage.pipeline == VU::PipelineFmac || lw.reg)
            p.maxLatency = 4u;
        if (p.viWrite)
            p.maxLatency = std::max(p.maxLatency, p.viLatency);
    }

    uint64_t g_refreshes = 0;
    // SR_VUDUMP=<folder>: keeps every different set of VU1 programs the game loads.
    void dumpCode(const uint8_t *code, uint32_t codeSize)
    {
        static const char *folder = std::getenv("SR_VUDUMP");
        if (!folder)
            return;
        static std::vector<uint64_t> seen;
        uint64_t hash = 1469598103934665603ull;
        for (uint32_t n = 0; n + 8u <= codeSize; n += 8u)
        {
            uint64_t w = 0;
            std::memcpy(&w, code + n, 8);
            hash = (hash ^ w) * 1099511628211ull;
            hash ^= hash >> 29;
        }
        if (std::find(seen.begin(), seen.end(), hash) != seen.end())
            return;
        seen.push_back(hash);
        char name[512];
        std::snprintf(name, sizeof(name), "%s/%02zu_%016llx.vu", folder, seen.size(), static_cast<unsigned long long>(hash));
        if (std::FILE *file = std::fopen(name, "wb"))
        {
            std::fwrite(code, 1, codeSize, file);
            std::fclose(file);
        }
    }

    void refresh(VU &vu, Fast &f, const uint8_t *code, uint32_t codeSize, uint64_t generation)
    {
        const uint32_t count = std::min<uint32_t>(codeSize / 8u, 2048u);
        uint32_t readers = 0u;
        ++g_refreshes;
        dumpCode(code, codeSize);
        for (uint32_t n = 0; n < count; ++n)
        {
            uint64_t raw = 0;
            std::memcpy(&raw, code + n * 8u, sizeof(raw));
            FastPair &p = f.pairs[n];
            if (!p.valid || p.raw != raw)
            {
                decode(vu, code, n * 8u, p);
                p.upper = f.needFlags ? p.upperFlags : p.upperPlain;
            }
            readers += p.readsMacStatus ? 1u : 0u;
        }
        const bool need = readers != 0u;
        if (need != f.needFlags)
            for (uint32_t n = 0; n < count; ++n)
                f.pairs[n].upper = need ? f.pairs[n].upperFlags : f.pairs[n].upperPlain;
        f.needFlags = need;
        f.flagReaders = readers;
        f.code = code;
        f.generation = generation;
        f.haveCode = true;
    }

    // ---- side by side check -----------------------------------------------------------------------
    std::vector<uint8_t> *g_packets = nullptr;
    const VU *g_reference = nullptr;
    bool checking()
    {
        static const bool on = std::getenv("SR_VUCHECK") != nullptr;
        return on;
    }
    // SR_VUCHECK=2 compares the translated programs with this file's own engine, bit by bit.
    bool sameEngine()
    {
        static const bool on = std::getenv("SR_VUCHECK") != nullptr && std::atoi(std::getenv("SR_VUCHECK")) == 2;
        return on;
    }
}

bool srVuCapture(const VU1Interpreter *vu, const uint8_t *packet, uint32_t size)
{
    if (g_packets)
        g_packets->insert(g_packets->end(), packet, packet + size);
    return vu == g_reference; // the reference run only records
}

bool srVuFastWanted(const VU1Interpreter *vu, const uint8_t *vuCode, PS2Memory *memory)
{
    static const bool off = std::getenv("SR_VUSLOW") != nullptr;
    return !off && vu != g_reference && vu->m_unit == VU1Interpreter::Unit::VU1 && memory != nullptr && vuCode == memory->getVU1Code();
}

void srVuFastReset(VU1Interpreter *vu)
{
    Fast &f = fast();
    std::memset(f.vfReady, 0, sizeof(f.vfReady));
    std::memset(f.viReady, 0, sizeof(f.viReady));
    f.base = vu->m_cycle;
    f.now = 0u;
    f.nextScalar = kNever;
    f.pendingMax = 0u;
    f.kickAt = 0u;
    f.head = f.tail = 0u;
    f.fresh = true;
    ++f.programs;
}

// ---- translated programs --------------------------------------------------------------------------
namespace
{
    constexpr uint32_t kCallList = 0x69Au;     // from here on the game writes a list of calls
    constexpr uint32_t kUnknownState = 0xFFFFu;
    struct Native
    {
        std::vector<std::vector<uint64_t>> masks;
        std::vector<uint64_t> checked;         // code generation each group was compared with
        std::vector<uint8_t> matches;
        std::array<std::vector<uint16_t>, 2048> at;
        uint64_t runs = 0, falls = 0;
        uint32_t why[8] = {};
        Native()
        {
            const srvu::Tables &t = srvu::tables;
            for (uint32_t g = 0; g < t.groupCount; ++g)
            {
                const srvu::Group &group = t.groups[g];
                std::vector<uint64_t> mask;
                for (uint32_t pc = group.start; pc < group.end; ++pc)
                {
                    uint64_t m = (group.code[pc - group.start] >> 63) ? 0xFFFFFFFF00000000ull : ~0ull;
                    for (uint32_t n = 0; n < t.patchedCount; ++n)
                        if (t.patched[n] == pc)
                            m &= ~0x01E007FFull; // the constant of the instruction
                    mask.push_back(m);
                    at[pc].push_back(static_cast<uint16_t>(g));
                }
                masks.push_back(std::move(mask));
            }
            checked.assign(t.groupCount, ~0ull);
            matches.assign(t.groupCount, 0);
        }
        bool loaded(uint32_t g, const uint8_t *code, uint64_t generation)
        {
            if (checked[g] == generation)
                return matches[g] != 0;
            checked[g] = generation;
            const srvu::Group &group = srvu::tables.groups[g];
            uint64_t bad = 0;
            const uint32_t count = group.end - group.start;
            for (uint32_t n = 0; n < count; ++n)
            {
                uint64_t word = 0;
                std::memcpy(&word, code + (group.start + n) * 8u, sizeof(word));
                bad |= (word ^ group.code[n]) & masks[g][n];
            }
            matches[g] = bad == 0;
            return matches[g] != 0;
        }
    };
    Native &native()
    {
        static Native *n = new Native();
        return *n;
    }
    bool g_interpretOnly = false;
    bool nativeWanted()
    {
        static const bool on = std::getenv("SR_VUINTERP") == nullptr;
        return on && !g_interpretOnly;
    }

    void kickRange(srvu::Run &r, const Fast &f)
    {
        const auto &k = f.vu->m_xgkick;
        const uint32_t left = kickRemaining(f);
        r.kickFrom = k.sourceAddress + k.copiedBytes;
        r.kickLen = !k.active ? 0u : left ? std::min(left, 0x4000u) : 0x4000u;
        r.kickChanged = false;
    }
    void nativeCatchUp(srvu::Run &r, uint32_t now, uint32_t quadword)
    {
        Fast &f = *static_cast<Fast *>(r.engine);
        if (r.kickChanged)
        {
            kickRange(r, f);
            if (((quadword * 16u - r.kickFrom) & 0x3FFFu) >= r.kickLen)
                return;
        }
        catchUpKick(f, now);
        r.kickLen = f.vu->m_xgkick.active ? 0x4000u : 0u;
        r.kickChanged = true;
    }
    uint32_t nativeWaitKick(srvu::Run &r, uint32_t now)
    {
        Fast &f = *static_cast<Fast *>(r.engine);
        const uint32_t t = finishKick(f, now);
        r.kickLen = 0u;
        return t - now;
    }
    void nativeStartKick(srvu::Run &r, uint16_t address, uint32_t now)
    {
        Fast &f = *static_cast<Fast *>(r.engine);
        auto &k = f.vu->m_xgkick;
        k.sourceAddress = (static_cast<uint32_t>(address) * 16u) & f.dataMask;
        k.totalBytes = k.copiedBytes = k.currentTagEnd = 0u;
        k.cycleCredit = 1u;
        k.issueCycle = f.base + now;
        k.currentTagEop = false;
        k.active = true;
        f.kickAt = now;
        kickRange(r, f);
    }

    // Everything in flight goes back to the scoreboard, so the ordinary engine can carry on from here.
    void leaveNative(Fast &f, const srvu::Run &r, uint32_t state)
    {
        VU &vu = *f.vu;
        VU1State &s = *f.s;
        const srvu::InFlight &w = srvu::tables.states[state];
        std::memset(f.vfReady, 0, sizeof(f.vfReady));
        std::memset(f.viReady, 0, sizeof(f.viReady));
        f.now = r.now;
        for (uint32_t n = 0; n < w.vfCount; ++n)
            f.vfReady[w.vf[n].reg][w.vf[n].lane] = f.now + w.vf[n].rem;
        for (uint32_t n = 0; n < w.viCount; ++n)
            f.viReady[w.vi[n].reg] = f.now + w.vi[n].rem;
        s.q = _mm_cvtss_f32(r.q);
        s.p = _mm_cvtss_f32(r.p);
        s.i = _mm_cvtss_f32(r.i);
        vu.m_fdiv.valid = w.q != 0u;
        vu.m_fdiv.readyCycle = f.base + f.now + w.q;
        vu.m_fdiv.value = _mm_cvtss_f32(r.qn);
        vu.m_fdiv.statusDi = 0u;
        uint32_t slot = 0;
        for (auto &e : vu.m_efu)
        {
            e.valid = slot < w.pCount;
            if (e.valid)
            {
                e.readyCycle = f.base + f.now + w.p[slot];
                e.value = _mm_cvtss_f32(slot ? r.pn1 : r.pn0);
            }
            ++slot;
        }
        vu.m_efuResourceReady = f.base + f.now + w.efu;
        s.clip = r.clip[w.clipCount];
        vu.m_workingClip = r.clip[0];
        f.head = f.tail = 0u;
        for (uint32_t n = w.clipCount; n-- > 0u;) // oldest first
        {
            FlagEvent &e = f.ring[f.tail++ & 63u];
            e = {};
            e.ready = f.now + w.clip[w.clipCount - 1u - n];
            e.issue = f.now - 1u;
            e.clip = r.clip[n];
            e.writesClip = true;
        }
        vu.m_viBranchBackupValid = w.backup != 0u;
        vu.m_viBranchBackupReg = w.backup;
        vu.m_viBranchBackupValue = r.backup;
        f.pendingMax = std::max(f.pendingMax, f.now + r.tail);
        f.nextScalar = 0u;
        s.pc = (r.pc & 0x7FFu) * 8u;
    }

    // Runs translated programs until the end (true) or until something unknown turns up (false).
    bool runNative(Fast &f, const uint8_t *code, uint64_t generation, uint32_t budget)
    {
        Native &n = native();
        VU1State &s = *f.s;
        const srvu::Tables &t = srvu::tables;
        srvu::Run r;
        r.s = &s;
        r.data = f.data;
        r.code = code;
        r.kick = &f.vu->m_xgkick;
        r.engine = &f;
        r.catchUp = nativeCatchUp;
        r.kickFrom = r.kickLen = 0u;
        r.kickChanged = false;
        r.waitKick = nativeWaitKick;
        r.startKick = nativeStartKick;
        r.q = r.qn = _mm_set1_ps(s.q);
        r.p = r.pn0 = r.pn1 = _mm_set1_ps(s.p);
        r.i = _mm_set1_ps(s.i);
        for (uint32_t &c : r.clip)
            c = s.clip;
        r.now = f.now;
        r.budget = budget;
        r.pc = (s.pc >> 3) & 0x7FFu;
        r.state = 0u;
        r.tail = 0u;
        r.backup = 0;
        r.top = static_cast<int32_t>(s.top & 0x3FFu);
        r.itop = static_cast<int32_t>(s.itop & 0x3FFu);
        ++n.runs;
        bool ended = false;
        uint32_t reason = 0;
        while (r.now < budget && !f.vu->m_stopRequested)
        {
            if (r.pc >= kCallList)
            {
                uint64_t pair[2] = {0, 0};
                if (r.pc < 0x7FEu)
                    std::memcpy(pair, code + r.pc * 8u, sizeof(pair));
                const uint32_t call = static_cast<uint32_t>(pair[0]);
                const srvu::InFlight &w = t.states[r.state];
                if ((pair[0] >> 32) != 0x2FFu || (call >> 16) != 0x420Fu || pair[1] != 0x000002FF8000033Cull || w.afterCall == kUnknownState)
                {
                    reason = 1;
                    break;
                }
                s.vi[15] = static_cast<int32_t>(r.pc + 2u);
                r.pc = (r.pc + 1u + static_cast<uint32_t>(static_cast<int32_t>((call & 0x7FFu) ^ 0x400u) - 0x400)) & 0x7FFu;
                r.now += 2u;
                if (w.callCommitsQ)
                    r.q = r.qn;
                for (uint32_t k = 0; k < w.callCommitsP; ++k)
                {
                    r.p = r.pn0;
                    r.pn0 = r.pn1;
                }
                r.state = w.afterCall;
                f.pairsRun += 2;
            }
            const srvu::Group *group = nullptr;
            for (uint16_t g : n.at[r.pc])
                if (n.loaded(g, code, generation))
                {
                    group = &t.groups[g];
                    break;
                }
            if (!group)
            {
                reason = 2;
                break;
            }
            const srvu::Entry *entry = group->entries, *last = entry + group->entryCount;
            while (entry != last && (entry->pc != r.pc || entry->state != r.state))
                ++entry;
            if (entry == last)
            {
                reason = 3;
                break;
            }
            if (group->run(r, entry->node))
            {
                ended = true;
                break;
            }
        }
        if (!ended)
        {
            ++n.falls;
            ++n.why[reason];
            static int shown = 0;
            if (shown < 12)
            {
                ++shown;
                std::fprintf(stderr, "[vu] left translated code: reason %u at %x state %u\n", reason, r.pc, r.state);
            }
        }
        leaveNative(f, r, r.state);
        return ended;
    }
}

static void runFast(VU1Interpreter &vu, uint8_t *vuCode, uint32_t codeSize, uint8_t *vuData, uint32_t dataSize, PS2Memory *memory, uint32_t maxCycles)
{
    Fast &f = fast();
    const uint64_t generation = memory->getVU1CodeGeneration();
    VU1State &s = vu.m_state;
    f.vu = &vu;
    f.s = &s;
    f.data = vuData;
    f.dataMask = dataSize - 1u;
    f.hostCsr = _mm_getcsr();
    f.vuCsr = (f.hostCsr & ~0x6000u) | 0x6000u | 0x8040u; // toward zero, no denormals
    _mm_setcsr(f.vuCsr);
    const uint32_t budget = f.now + maxCycles, started = f.now;
    uint64_t pairs = 0;
    bool ended = false;
    // Between programs nothing is in flight, so translated code can take over from the first instruction.
    if (nativeWanted() && dataSize == 0x4000u && f.fresh && !s.branchPending && !s.ebit && !s.haltAfterDelaySlot && !vu.m_xgkick.active)
        ended = runNative(f, vuCode, generation, budget);
    f.fresh = false;
    if (!ended && (!f.haveCode || f.code != vuCode || f.generation != generation))
        refresh(vu, f, vuCode, codeSize, generation);
    while (!ended && f.now < budget && !vu.m_stopRequested)
    {
        const uint32_t pc = s.pc & ~7u;
        if (pc + 8u > codeSize)
            break;
        const FastPair &p = f.pairs[pc >> 3];
        if (p.reserved)
        {
            vu.m_cycle = f.base + f.now;
            vu.reportReservedInstruction(true, p.upperWord);
            break;
        }

        // Wait for the operands.
        if (p.reads)
        {
            __m128i ready = _mm_and_si128(_mm_load_si128(reinterpret_cast<const __m128i *>(f.vfReady[p.read[0]])), p.readMask[0]);
            for (uint32_t n = 1; n < p.reads; ++n)
                ready = _mm_max_epu32(ready, _mm_and_si128(_mm_load_si128(reinterpret_cast<const __m128i *>(f.vfReady[p.read[n]])), p.readMask[n]));
            if (_mm_movemask_epi8(_mm_cmpgt_epi32(ready, _mm_set1_epi32(static_cast<int>(f.now)))))
            {
                ready = _mm_max_epu32(ready, _mm_shuffle_epi32(ready, _MM_SHUFFLE(1, 0, 3, 2)));
                ready = _mm_max_epu32(ready, _mm_shuffle_epi32(ready, _MM_SHUFFLE(2, 3, 0, 1)));
                f.now = static_cast<uint32_t>(_mm_cvtsi128_si32(ready));
            }
        }
        f.now = std::max(f.now, std::max(f.viReady[p.viRead0], f.viReady[p.viRead1]));
        if (p.usesFdiv | p.usesEfu | p.kick)
        {
            if (p.usesFdiv && vu.m_fdiv.valid)
                f.now = std::max(f.now, static_cast<uint32_t>(vu.m_fdiv.readyCycle - f.base));
            if (p.usesEfu && vu.m_efuResourceReady > f.base + f.now)
                f.now = static_cast<uint32_t>(vu.m_efuResourceReady - f.base);
            if (p.waitP)
                for (const auto &e : vu.m_efu)
                    if (e.valid)
                        f.now = std::max(f.now, static_cast<uint32_t>(e.readyCycle - f.base));
            if (p.kick)
            {
                catchUpKick(f, f.now);
                while (vu.m_xgkick.active && f.now < budget)
                    catchUpKick(f, ++f.now);
            }
        }
        if (f.now >= budget)
        {
            f.now = budget;
            break;
        }
        if (f.now >= f.nextScalar)
            commitScalars(f);

        const int32_t oldVi = s.vi[p.viWrite];
        if (p.shadow) // both halves read the registers as they were before the pair
        {
            float *reg = s.vf[p.shadow];
            const __m128 before = _mm_loadu_ps(reg);
            p.upper(f, p);
            const __m128 after = _mm_loadu_ps(reg);
            _mm_storeu_ps(reg, before);
            p.lower(f, p);
            _mm_storeu_ps(reg, after);
        }
        else
        {
            p.upper(f, p);
            p.lower(f, p);
        }
        vu.m_viBranchBackupValid = p.delaysBranch;
        vu.m_viBranchBackupReg = p.viWrite;
        vu.m_viBranchBackupValue = oldVi;

        const __m128i later = _mm_set1_epi32(static_cast<int>(f.now + 4u));
        __m128i *slot = reinterpret_cast<__m128i *>(f.vfReady[p.lowerDst]);
        _mm_store_si128(slot, _mm_blendv_epi8(_mm_load_si128(slot), later, p.lowerReady));
        slot = reinterpret_cast<__m128i *>(f.vfReady[p.upperDst]);
        _mm_store_si128(slot, _mm_blendv_epi8(_mm_load_si128(slot), later, p.upperReady));
        f.viReady[p.viWrite] = f.now + p.viLatency;
        f.viReady[0] = 0u;
        f.pendingMax = std::max(f.pendingMax, f.now + p.maxLatency);

        uint32_t next = pc + 8u;
        if (next >= codeSize)
            next = 0u;
        if (s.branchPending)
        {
            if (s.branchDelay == 0u)
            {
                next = s.branchTarget & 0x3FFFu;
                s.branchPending = false;
            }
            else
                --s.branchDelay;
        }
        s.pc = next;
        ++pairs;

        if (p.endBits | s.ebit | s.haltAfterDelaySlot)
        {
            const bool d = (p.upperWord & 0x10000000u) != 0u && s.dBitEnabled;
            const bool t = (p.upperWord & 0x08000000u) != 0u && s.tBitEnabled;
            const uint32_t op = (p.lowerWord >> 25) & 0x7Fu;
            const bool isBranch = (p.upperWord & 0x80000000u) == 0u && op >= 0x20u && op <= 0x2Fu;
            if (s.haltAfterDelaySlot)
            {
                s.stoppedByD = vu.m_pendingHaltD;
                s.stoppedByT = vu.m_pendingHaltT;
                ended = true;
            }
            else if (s.ebit)
                ended = true;
            else if ((d || t) && !isBranch)
            {
                s.stoppedByD = d;
                s.stoppedByT = t;
                ended = true;
            }
            else if ((p.upperWord & 0x40000000u) != 0u)
                s.ebit = true;
            else if (d || t)
            {
                s.haltAfterDelaySlot = true;
                vu.m_pendingHaltD = d;
                vu.m_pendingHaltT = t;
            }
        }
        ++f.now;
        if (ended)
            break;
    }

    if (ended)
    {
        f.now = finishKick(f, f.now);
        f.now = std::max(f.now, f.pendingMax);
        if (vu.m_fdiv.valid)
            f.now = std::max(f.now, static_cast<uint32_t>(vu.m_fdiv.readyCycle - f.base));
        for (const auto &e : vu.m_efu)
            if (e.valid)
                f.now = std::max(f.now, static_cast<uint32_t>(e.readyCycle - f.base));
        s.ebit = false;
        s.haltAfterDelaySlot = false;
        vu.m_pendingHaltD = false;
        vu.m_pendingHaltT = false;
        f.fresh = true;
    }
    else
        catchUpKick(f, f.now);
    commitScalars(f);
    commitFlags(f, f.now);
    vu.m_cycle = f.base + f.now;
    s.cycles = vu.m_cycle;
    f.pairsRun += pairs;
    f.cyclesRun += f.now - started;
    _mm_setcsr(f.hostCsr);
}

void srVuFastRun(VU1Interpreter *vu, uint8_t *vuCode, uint32_t codeSize, uint8_t *vuData, uint32_t dataSize, GS &gs, PS2Memory *memory, uint32_t maxCycles)
{
    static const bool stats = std::getenv("SR_VU") != nullptr;
    if (!stats && !checking())
        return runFast(*vu, vuCode, codeSize, vuData, dataSize, memory, maxCycles);

    using Clock = std::chrono::steady_clock;
    static uint64_t compared = 0, wrong = 0, rounding = 0;
    static std::unique_ptr<VU1Interpreter> reference;
    static std::vector<uint8_t> referenceData, packetsFast, packetsReference;
    if (checking())
    {
        if (!reference)
            reference = std::make_unique<VU1Interpreter>();
        *reference = *vu;
        referenceData.assign(vuData, vuData + dataSize);
        packetsFast.clear();
        packetsReference.clear();
        g_packets = &packetsFast;
        if (sameEngine())
        {
            Fast &f = fast();
            const uint32_t now = f.now, nextScalar = f.nextScalar, pendingMax = f.pendingMax, kickAt = f.kickAt;
            const uint64_t base = f.base;
            const bool fresh = f.fresh;
            g_packets = &packetsReference;
            g_reference = reference.get();
            g_interpretOnly = true;
            runFast(*reference, vuCode, codeSize, referenceData.data(), dataSize, memory, maxCycles);
            g_interpretOnly = false;
            g_reference = nullptr;
            g_packets = &packetsFast;
            std::memset(f.vfReady, 0, sizeof(f.vfReady));
            std::memset(f.viReady, 0, sizeof(f.viReady));
            f.now = now;
            f.nextScalar = nextScalar;
            f.pendingMax = pendingMax;
            f.kickAt = kickAt;
            f.base = base;
            f.fresh = fresh;
            f.head = f.tail = 0u;
        }
    }
    const uint32_t startPc = vu->m_state.pc;
    const auto t0 = Clock::now();
    runFast(*vu, vuCode, codeSize, vuData, dataSize, memory, maxCycles);
    Fast &f = fast();
    const auto t1 = Clock::now();
    f.nanos += static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(t1 - t0).count());
    if (checking())
    {
        g_packets = &packetsReference;
        g_reference = reference.get();
        if (!sameEngine())
            reference->run(vuCode, codeSize, referenceData.data(), dataSize, gs, memory, maxCycles);
        g_reference = nullptr;
        g_packets = nullptr;
        ++compared;
        VU1State &a = vu->m_state, &b = reference->m_state;
        char what[256] = "";
        const auto note = [&](const char *name, int index, uint32_t x, uint32_t y)
        {
            if (!what[0])
                std::snprintf(what, sizeof(what), "%s[%d] new=%08x old=%08x", name, index, x, y);
        };
        bool small = false;
        const auto words = [&](const char *name, const void *x, const void *y, uint32_t count)
        {
            for (uint32_t n = 0; n < count; ++n)
            {
                uint32_t p = 0, q = 0;
                std::memcpy(&p, static_cast<const uint8_t *>(x) + n * 4u, 4);
                std::memcpy(&q, static_cast<const uint8_t *>(y) + n * 4u, 4);
                if (p == q)
                    continue;
                const uint32_t mp = p & 0x7FFFFFFFu, mq = q & 0x7FFFFFFFu;
                if (sameEngine())
                    note(name, static_cast<int>(n), p, q);
                else if ((mp < 0x00800000u && mq < 0x00800000u) || ((p ^ q) < 0x80000000u && (mp > mq ? mp - mq : mq - mp) <= 1u))
                    small = true; // last bit or a denormal
                else
                    note(name, static_cast<int>(n), p, q);
            }
        };
        words("vf", a.vf, b.vf, 128);
        words("vi", a.vi, b.vi, 16);
        words("acc", a.acc, b.acc, 4);
        words("q", &a.q, &b.q, 1);
        words("p", &a.p, &b.p, 1);
        words("mem", vuData, referenceData.data(), dataSize / 4u);
        if (a.pc != b.pc) note("pc", 0, a.pc, b.pc);
        if (a.clip != b.clip) note("clip", 0, a.clip, b.clip);
        if (f.needFlags && a.mac != b.mac) note("mac", 0, a.mac, b.mac);
        if (f.needFlags && a.status != b.status) note("status", 0, a.status, b.status);
        if (a.cycles != b.cycles) note("cycles", 0, static_cast<uint32_t>(a.cycles), static_cast<uint32_t>(b.cycles));
        if (packetsFast.size() != packetsReference.size()) note("packetbytes", 0, static_cast<uint32_t>(packetsFast.size()), static_cast<uint32_t>(packetsReference.size()));
        else words("packet", packetsFast.data(), packetsReference.data(), static_cast<uint32_t>(packetsFast.size() / 4u));
        if (small)
            ++rounding;
        if (what[0] && ++wrong <= 12)
            std::fprintf(stderr, "[vucheck] DIFFERENT program=%llu start=%x %s\n", static_cast<unsigned long long>(f.programs), startPc, what);
        vu->m_cycle = b.cycles;
        f.base = vu->m_cycle - f.now;
    }
    static auto last = Clock::now();
    static uint64_t lastPairs = 0, lastPrograms = 0, lastNanos = 0, lastCycles = 0;
    if (t1 - last > std::chrono::seconds(3))
    {
        const double seconds = std::chrono::duration<double>(t1 - last).count();
        std::fprintf(stderr, "[vu] refresh/s=%.0f translated=%llu left=%llu (list %u, code %u, entry %u, budget %u)\n", g_refreshes / seconds, static_cast<unsigned long long>(native().runs), static_cast<unsigned long long>(native().falls), native().why[1], native().why[2], native().why[3], native().why[0]);
        g_refreshes = 0;
        std::fprintf(stderr, "[vu] programs/s=%.0f pairs/s=%.2fM cycles/s=%.2fM ns/pair=%.1f busy=%.1f%% flagReaders=%u compared=%llu wrong=%llu lastbit=%llu\n",
                     (f.programs - lastPrograms) / seconds, (f.pairsRun - lastPairs) / seconds / 1e6, (f.cyclesRun - lastCycles) / seconds / 1e6,
                     f.pairsRun > lastPairs ? static_cast<double>(f.nanos - lastNanos) / (f.pairsRun - lastPairs) : 0.0, (f.nanos - lastNanos) / seconds / 1e7, f.flagReaders,
                     static_cast<unsigned long long>(compared), static_cast<unsigned long long>(wrong), static_cast<unsigned long long>(rounding));
        last = t1;
        lastPairs = f.pairsRun;
        lastPrograms = f.programs;
        lastNanos = f.nanos;
        lastCycles = f.cyclesRun;
    }
}
