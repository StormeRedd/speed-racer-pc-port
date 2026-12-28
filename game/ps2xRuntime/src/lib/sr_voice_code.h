#pragma once
// How a voice travels: 16000 samples a second, four bits each (IMA ADPCM). The high tones are raised before and lowered after, so that
// what the four bits lose lies under the voice and not beside it as a hiss; and the sender looks ahead for the numbers that lose least.
// Every packet begins by itself: one that is lost takes nothing else with it.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
namespace srvoicecode
{
    constexpr int kRate = 16000, kFrame = 640, kBytes = kFrame / 2; // 40 ms
    constexpr float kRaise = 0.72f, kScale = 17000.0f;
    inline const int *steps()
    {
        static const std::array<int, 89> all = [] { std::array<int, 89> a{}; double s = 7.0; for (int &v : a) { v = int(s); s = std::max(s * 1.1, double(v) + 1.0); } a[88] = 32767; return a; }();
        return all.data();
    }
    struct State { int value = 0, index = 0; };
    inline int after(int index, int n) { static const int by[8] = {-1, -1, -1, -1, 2, 4, 6, 8}; return std::clamp(index + by[n & 7], 0, 88); }
    inline int moved(const State &s, int n) { const int step = steps()[s.index]; const int d = (step * (2 * (n & 7) + 1)) >> 3; return std::clamp(s.value + ((n & 8) ? -d : d), -32768, 32767); }
#pragma pack(push, 1)
    struct Coded { int16_t value = 0; uint8_t index = 0; uint8_t data[kBytes] = {}; };
#pragma pack(pop)

    class Encoder
    {
    public:
        void reset() { *this = Encoder(); }
        void frame(const float *in, Coded &out)
        {
            constexpr int kWays = 10;
            struct Way { State s; float cost = 0.0f; int from = 0, n = 0; };
            static thread_local std::array<std::array<std::array<uint8_t, 2>, kWays>, kFrame> back;
            std::array<Way, kWays> ways{}; int count = 1; ways[0].s = m_state;
            out.value = int16_t(m_state.value); out.index = uint8_t(m_state.index);
            for (int i = 0; i < kFrame; ++i)
            {
                const float want = std::clamp((in[i] - kRaise * m_before) * kScale, -32000.0f, 32000.0f); m_before = in[i];
                std::array<Way, kWays * 4> next; int many = 0;
                for (int w = 0; w < count; ++w)
                {
                    const State s = ways[size_t(w)].s; const float d = want - float(s.value); const int sign = d < 0.0f ? 8 : 0, best = std::clamp(int(std::fabs(d) * 4.0f / float(steps()[s.index])), 0, 7);
                    const int tries[4] = {sign | best, sign | std::max(best - 1, 0), sign | std::min(best + 1, 7), best == 0 ? sign ^ 8 : -1};
                    for (int t = 0; t < 4; ++t)
                    {
                        const int n = tries[t]; if (n < 0 || (t && n == tries[0])) continue;
                        Way one; one.s.value = moved(s, n); one.s.index = after(s.index, n); const float e = want - float(one.s.value); one.cost = ways[size_t(w)].cost + e * e; one.from = w; one.n = n;
                        bool same = false; for (int k = 0; k < many; ++k) if (next[size_t(k)].s.value == one.s.value && next[size_t(k)].s.index == one.s.index) { if (one.cost < next[size_t(k)].cost) next[size_t(k)] = one; same = true; break; }
                        if (!same) next[size_t(many++)] = one;
                    }
                }
                const int keep = std::min(many, kWays); std::partial_sort(next.begin(), next.begin() + keep, next.begin() + many, [](const Way &a, const Way &b) { return a.cost < b.cost; });
                for (int k = 0; k < keep; ++k) { ways[size_t(k)] = next[size_t(k)]; back[size_t(i)][size_t(k)] = {uint8_t(ways[size_t(k)].from), uint8_t(ways[size_t(k)].n)}; }
                count = keep;
            }
            m_state = ways[0].s; int at = 0;
            for (int i = kFrame - 1; i >= 0; --i) { const auto &b = back[size_t(i)][size_t(at)]; if (i & 1) out.data[i / 2] = uint8_t(b[1] << 4); else out.data[i / 2] |= b[1]; at = b[0]; }
        }
    private:
        State m_state; float m_before = 0.0f;
    };
    class Decoder
    {
    public:
        void frame(const Coded &in, float *out)
        {
            State s{in.value, std::min<int>(in.index, 88)};
            for (int i = 0; i < kFrame; ++i) { const int n = (i & 1) ? in.data[i / 2] >> 4 : in.data[i / 2] & 15; const int v = moved(s, n); s.index = after(s.index, n); s.value = v; m_low = float(v) / kScale + kRaise * m_low; out[i] = m_low; }
        }
    private:
        float m_low = 0.0f;
    };
}
