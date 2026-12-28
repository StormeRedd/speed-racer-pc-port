#ifndef PS2_VU1_NATIVE_H
#define PS2_VU1_NATIVE_H
// The game's VU1 programs translated to C++ (ps2_vu1_native_code.cpp, written by vujit/gen.py).
// The timing of every instruction is already worked out there; ps2_vu1_fast.cpp runs the pieces.
#include <algorithm>
#include <cstdint>
#include <cstring>
#include <immintrin.h>
#include "ps2_vu1_open.h"
namespace srvu
{
    struct Run
    {
        VU1State *s;
        uint8_t *data;
        const uint8_t *code;
        const VU1Interpreter::XgkickPipeline *kick;
        void *engine;
        void (*catchUp)(Run &, uint32_t now, uint32_t quadword);
        uint32_t kickFrom, kickLen; // the part of the memory the packet being sent has yet to be read from
        bool kickChanged;           // something was written there: the packet may have another size now
        uint32_t (*waitKick)(Run &, uint32_t now);
        void (*startKick)(Run &, uint16_t address, uint32_t now);
        __m128 q, qn, p, pn0, pn1, i;
        uint32_t clip[5];
        uint32_t now, budget, pc, state, tail;
        int32_t backup, top, itop;
    };
    struct VfRem { uint8_t reg, lane, rem; };
    struct ViRem { uint8_t reg, rem; };
    struct InFlight // what is still on its way when a program is left
    {
        VfRem vf[24];
        uint8_t vfCount;
        ViRem vi[8];
        uint8_t viCount, q, p[2], pCount, efu, clip[4], clipCount, backup;
        uint16_t afterCall; // the same, two cycles later
        uint8_t callCommitsQ, callCommitsP;
    };
    struct Entry { uint16_t pc, state; uint32_t node; };
    struct Group
    {
        uint16_t start, end;
        bool (*run)(Run &, uint32_t node);
        const uint64_t *code;
        const Entry *entries;
        uint32_t entryCount;
    };
    struct Tables
    {
        const Group *groups;
        uint32_t groupCount;
        const InFlight *states;
        uint32_t stateCount;
        const uint16_t *patched;
        uint32_t patchedCount;
    };
    extern const Tables tables;

    // Exponent 255 is an ordinary large number on the VU.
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
    template <int Lane>
    __forceinline __m128 splat(__m128 v) { return _mm_shuffle_ps(v, v, Lane * 0x55); }
    __forceinline __m128 word(int32_t v) { return _mm_castsi128_ps(_mm_set1_epi32(v)); }
    __forceinline __m128 load(const uint8_t *d, uint32_t quadword) { return _mm_loadu_ps(reinterpret_cast<const float *>(d + ((quadword * 16u) & 0x3FFFu))); }
    template <int Lanes>
    __forceinline void store(uint8_t *d, uint32_t quadword, __m128 v)
    {
        float *at = reinterpret_cast<float *>(d + ((quadword * 16u) & 0x3FFFu));
        if constexpr (Lanes == 15)
            _mm_storeu_ps(at, v);
        else
            _mm_storeu_ps(at, _mm_blend_ps(_mm_loadu_ps(at), v, Lanes));
    }
    __forceinline int32_t loadInt(const uint8_t *d, uint32_t quadword, uint32_t lane)
    {
        int16_t v = 0;
        std::memcpy(&v, d + ((quadword * 16u) & 0x3FFFu) + lane * 4u, sizeof(v));
        return v;
    }
    template <int Lane>
    __forceinline int32_t lowHalf(__m128 v) { return static_cast<int16_t>(_mm_extract_epi16(_mm_castps_si128(v), Lane * 2)); }
    template <int Shift>
    __forceinline __m128 itof(__m128 v)
    {
        const __m128 r = _mm_cvtepi32_ps(_mm_castps_si128(v));
        if constexpr (Shift != 0)
            return _mm_mul_ps(r, _mm_set1_ps(1.0f / static_cast<float>(1 << Shift)));
        else
            return r;
    }
    template <int Shift>
    __forceinline __m128 ftoi(__m128 v)
    {
        v = _mm_mul_ps(v, _mm_set1_ps(static_cast<float>(1 << Shift)));
        const __m128 high = _mm_cmpge_ps(v, _mm_set1_ps(2147483648.0f));
        return _mm_blendv_ps(_mm_castsi128_ps(_mm_cvttps_epi32(v)), _mm_castsi128_ps(_mm_set1_epi32(0x7FFFFFFF)), high);
    }
    __forceinline uint32_t clipBits(__m128 value, __m128 limits)
    {
        static const uint8_t spread[8] = {0, 1, 4, 5, 16, 17, 20, 21};
        const uint32_t w = static_cast<uint32_t>(_mm_extract_epi32(_mm_castps_si128(limits), 3));
        const __m128i limit = _mm_set1_epi32((w & 0x7F800000u) != 0u ? static_cast<int>(w & 0x7FFFFFFFu) : 0x007FFFFF);
        const __m128i v = _mm_castps_si128(value);
        const int over = _mm_movemask_ps(_mm_castsi128_ps(_mm_cmpgt_epi32(v, limit)));
        const int under = _mm_movemask_ps(_mm_castsi128_ps(_mm_cmpgt_epi32(_mm_xor_si128(v, _mm_set1_epi32(static_cast<int>(0x80000000u))), limit)));
        return spread[over & 7] | (static_cast<uint32_t>(spread[under & 7]) << 1);
    }
    __forceinline __m128 divide(__m128 num, __m128 den)
    {
        num = norm(num);
        den = norm(den);
        const __m128 zero = _mm_cmpeq_ps(den, _mm_setzero_ps());
        const __m128 big = _mm_or_ps(_mm_and_ps(_mm_xor_ps(num, den), _mm_set1_ps(-0.0f)), _mm_castsi128_ps(_mm_set1_epi32(0x7F7FFFFF)));
        return _mm_blendv_ps(_mm_div_ps(num, den), big, zero);
    }
    __forceinline __m128 elength(__m128 v)
    {
        v = norm(v);
        return norm(_mm_sqrt_ps(_mm_dp_ps(v, v, 0x7F)));
    }
    __forceinline __m128 erlength(__m128 v)
    {
        const __m128 len = elength(v);
        return norm(_mm_blendv_ps(_mm_div_ps(_mm_set1_ps(1.0f), len), len, _mm_cmpeq_ps(len, _mm_setzero_ps())));
    }
    __forceinline __m128 esqrt(__m128 v)
    {
        v = norm(v);
        return norm(_mm_blendv_ps(v, _mm_sqrt_ps(v), _mm_cmpge_ps(v, _mm_setzero_ps())));
    }
    // Constants the game rewrites inside its programs are read from the program itself.
    __forceinline int32_t codeImm(const uint8_t *code, uint32_t pc)
    {
        uint32_t w = 0;
        std::memcpy(&w, code + pc * 8u, sizeof(w));
        return static_cast<int16_t>((w & 0x7FFu) | ((w >> 10) & 0x7800u));
    }
    __forceinline __m128 codeFloat(const uint8_t *code, uint32_t pc)
    {
        float v = 0.0f;
        std::memcpy(&v, code + pc * 8u, sizeof(v));
        return normZero(_mm_set1_ps(v));
    }
    // Before every store: only one that touches the packet still being sent has to know how far it got.
    __forceinline void beforeStore(Run &r, uint32_t now, uint32_t quadword)
    {
        if (((quadword * 16u - r.kickFrom) & 0x3FFFu) < r.kickLen)
            r.catchUp(r, now, quadword);
    }
    __forceinline uint32_t kickWait(Run &r, uint32_t now) { return r.kick->active ? r.waitKick(r, now) : 0u; }
    __forceinline void kickStart(Run &r, uint16_t address, uint32_t now) { r.startKick(r, address, now); }
}
#endif
