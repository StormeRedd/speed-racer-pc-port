#include "sr_crash.h"
#include "sr_records.h"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <immintrin.h>

// A car's body is a thin plate: it has a great many tones close to each other, all of them short, and which ones are heard depends
// on where it is struck. When it gives way it does so in thousands of small cracks of very different size, thick at first and then
// ever rarer; every crack strikes the plate again. A heavy blow has a deep thump that one feels; pieces fall off and bounce.
// The same plate, struck again and again as it catches and lets go, is what grinds along a wall.
namespace
{
    constexpr float kRate = 48000.0f, kTurn = 6.2831853f;
    constexpr int kTones = 48;
    uint32_t g_dice = 0x9E3779B9u;
    float part() { g_dice ^= g_dice << 13; g_dice ^= g_dice >> 17; g_dice ^= g_dice << 5; return float(g_dice >> 8) * (1.0f / 16777216.0f); }
    float noise() { return part() * 2.0f - 1.0f; }

    struct Plate
    {
        alignas(32) float c1[kTones]{}, c2[kTones]{}, y1[kTones]{}, y2[kTones]{}, left[kTones]{}, right[kTones]{}, gain[kTones]{}, put[kTones]{};
        bool struck = false;

        void make(float low, float high, float ring, float side)
        {
            for (int k = 0; k < kTones; ++k)
            {
                const float u = (float(k) + part()) / float(kTones), tone = low * std::pow(high / low, std::pow(u, 0.86f)) * (0.97f + 0.06f * part());
                const float gone = ring * (0.55f + 0.9f * part()) / (1.0f + tone / 1500.0f) + 0.0030f; // the high ones are gone first
                const float r = std::exp(-1.0f / (kRate * gone)), w = kTurn * tone / kRate, at = std::clamp(side + 0.55f * (part() - 0.5f), 0.05f, 0.95f);
                c1[k] = 2.0f * r * std::cos(w); c2[k] = -r * r; y1[k] = y2[k] = put[k] = 0.0f;
                gain[k] = std::sin(w) * std::pow(low / tone, 0.02f) * (tone > 4200.0f ? 4200.0f / tone : 1.0f); left[k] = std::sqrt(1.0f - at); right[k] = std::sqrt(at);
            }
            struck = false;
        }
        // A strike at some place of it: every tone takes part in it more or less, and a slow, soft one leaves the high ones out.
        void strike(float hard, float up)
        {
            for (int k = 0; k < kTones; ++k) { const float g = noise(); put[k] += hard * gain[k] * g / (1.0f + float(k) * float(k) * up); }
            struck = true;
        }
        void next(float &l, float &r)
        {
            __m256 suml = _mm256_setzero_ps(), sumr = suml; const __m256 zero = suml;
            for (int k = 0; k < kTones; k += 8)
            {
                const __m256 a = _mm256_load_ps(y1 + k);
                __m256 y = _mm256_fmadd_ps(_mm256_load_ps(c1 + k), a, _mm256_mul_ps(_mm256_load_ps(c2 + k), _mm256_load_ps(y2 + k)));
                if (struck) { y = _mm256_add_ps(y, _mm256_load_ps(put + k)); _mm256_store_ps(put + k, zero); }
                _mm256_store_ps(y2 + k, a); _mm256_store_ps(y1 + k, y);
                suml = _mm256_fmadd_ps(y, _mm256_load_ps(left + k), suml); sumr = _mm256_fmadd_ps(y, _mm256_load_ps(right + k), sumr);
            }
            struck = false;
            const auto all = [](__m256 v) { const __m128 h = _mm_add_ps(_mm256_castps256_ps128(v), _mm256_extractf128_ps(v, 1)), q = _mm_add_ps(h, _mm_movehl_ps(h, h)); return _mm_cvtss_f32(_mm_add_ss(q, _mm_shuffle_ps(q, q, 1))); };
            l += all(suml); r += all(sumr);
        }
        void still() { for (int k = 0; k < kTones; ++k) if (std::fabs(y1[k]) + std::fabs(y2[k]) < 1e-9f) y1[k] = y2[k] = 0.0f; }
    };

    // One recording that is played: slower than it was made, so that a small sheet becomes the side of a car, and duller the further it goes.
    struct Voice
    {
        const srrecords::Clip *clip = nullptr; double at = 0.0, end = 0.0; float step = 1.0f, wait = 0.0f, left = 0.0f, right = 0.0f, cut = 0.5f, s1 = 0.0f, s2 = 0.0f, s3 = 0.0f, floor = 0.0f, window = 0.0f;
        void begin(const srrecords::Clip &c, float slow, float loud, float side, float after, float dull)
        {
            clip = &c; at = 0.0; step = slow * c.rate / kRate; end = double(c.wave.size()) - 3.0; wait = after; left = loud * std::sqrt(1.0f - side); right = loud * std::sqrt(side);
            cut = 1.0f - std::exp(-kTurn * dull / kRate); s1 = s2 = s3 = 0.0f; floor = 1.0f - std::exp(-kTurn * 45.0f / kRate); window = 0.0f;
        }
        void piece(double from, double length) { at = from; end = std::min(end, from + length); window = float(length); }
        bool next(float &l, float &r, float dt)
        {
            if (!clip) return false;
            if (wait > 0.0f) { wait -= dt; return true; }
            if (at >= end) { clip = nullptr; return false; }
            const size_t i = size_t(at); const float *const w = clip->wave.data(); const float t = float(at - double(i)), y0 = i ? w[i - 1] : 0.0f, y1 = w[i], y2 = w[i + 1], y3 = w[i + 2];
            float v = y1 + 0.5f * t * (y2 - y0 + t * (2.0f * y0 - 5.0f * y1 + 4.0f * y2 - y3 + t * (3.0f * (y1 - y2) + y3 - y0)));
            if (window > 0.0f) { const float u = 1.0f - float(end - at) / window; v *= 0.5f - 0.5f * std::cos(kTurn * std::clamp(u, 0.0f, 1.0f)); }
            s1 += (v - s1) * cut; s2 += (s1 - s2) * cut; s3 += (s2 - s3) * floor; v = s2 - s3; l += v * left; r += v * right; at += step; return true;
        }
    };
    int g_last[srrecords::kKinds][3]; bool g_first = true; // the last ones of each kind do not come again at once
    const srrecords::Clip &pick(srrecords::Kind kind)
    {
        if (g_first) { g_first = false; for (auto &k : g_last) for (int &v : k) v = -1; }
        const auto &all = srrecords::clips(kind); int n = 0; int *const last = g_last[kind]; const int keep = std::min(3, int(all.size()) - 1);
        for (int tries = 0; tries < 12; ++tries) { n = std::min(int(part() * float(all.size())), int(all.size()) - 1); bool again = false; for (int k = 0; k < keep; ++k) again = again || last[k] == n; if (!again) break; }
        last[2] = last[1]; last[1] = last[0]; last[0] = n; return all[size_t(n)];
    }

    struct Piece { float wait = 0.0f, gap = 0.0f, hard = 0.0f, c1[2]{}, c2[2]{}, y1[2]{}, y2[2]{}, left = 0.7f, right = 0.7f; int bounces = 0; };

    struct Blow
    {
        Plate plate; Piece pieces[14]; int count = 0;
        float hard = 0.0f, age = 0.0f, long_ = 0.1f, thick = 0.0f, up = 0.0f, life = 0.0f, side = 0.5f;
        float deep = 0.0f, tone = 0.0f, fall = 0.0f, crunch = 0.0f, n1[2]{}, n2[2]{}, n3[2]{}, cut = 0.2f, second = 0.0f;
        bool on = false, real = false; Voice voices[14]; int voicesNow = 0;

        void add(srrecords::Kind kind, float slow, float loud, float where, float after, float dull) { if (voicesNow < 14) voices[voicesNow++].begin(pick(kind), slow, loud, std::clamp(where, 0.04f, 0.96f), after, dull); }
        // From recordings: what is struck, what folds after it, what falls off. The heavier, the slower they run, the more of them and the lower.
        void record(float h, float at)
        {
            using namespace srrecords; voicesNow = 0; const auto about = [&](float wide) { return at + wide * (part() - 0.5f); };
            const float heavy = std::clamp((h - 0.25f) / 0.6f, 0.0f, 1.0f), size = 0.96f - 0.36f * h, dull = 3600.0f + 3600.0f * h;
            if (h < 0.34f) { add(Knock, size * (0.80f + 0.30f * part()), 0.55f + 0.5f * h, at, 0.0f, dull); if (part() < 0.7f) add(Knock, size * (0.62f + 0.25f * part()), 0.22f + 0.3f * h, about(0.3f), 0.010f + 0.05f * part(), dull * 0.7f); }
            else { add(Body, size * (0.82f + 0.30f * part()), 0.62f + 0.40f * h, at, 0.0f, dull); add(Knock, size * (0.66f + 0.30f * part()), 0.28f + 0.30f * h, about(0.3f), 0.004f * part(), dull); if (h > 0.55f) add(Body, size * (0.62f + 0.22f * part()), 0.55f * h, about(0.4f), 0.006f + 0.018f * part(), dull * 0.8f); }
            const int folds = h < 0.16f ? 0 : h < 0.34f ? int(part() * 1.6f) : 1 + int(heavy * 2.4f + part() * 0.9f); float when = 0.012f;
            for (int i = 0; i < folds; ++i) { add(Fold, size * (0.70f + 0.42f * part()), (0.22f + 0.42f * h) * (0.75f + 0.5f * part()) * (i ? 0.8f : 1.0f), about(0.5f), when, dull * (0.85f + 0.3f * part())); when += 0.035f + 0.11f * part(); }
            if (h > 0.30f && part() < 0.75f) add(h > 0.6f ? Body : Knock, size * (0.62f + 0.30f * part()), (0.30f + 0.25f * h) * (0.7f + 0.5f * part()), part(), 0.07f + 0.13f * part(), dull * 0.75f); // the other end of the car
            const int falls = h < 0.3f ? (part() < h ? 1 : 0) : 1 + int(heavy * 1.8f + part() * 0.8f); for (int i = 0; i < falls; ++i) add(Fall, 0.62f + 0.42f * part(), (0.05f + 0.13f * h) * (0.6f + 0.8f * part()), part(), 0.09f + 0.40f * part() * (0.5f + h) + 0.12f * float(i), 4200.0f + 1800.0f * part());
        }
        void begin(float h, float at)
        {
            hard = h; side = at; age = 0.0f; on = true; real = srrecords::ready();
            // Light ones knock on a panel; heavy ones take the frame along: deeper, longer, more of it gives way.
            plate.make(170.0f - 85.0f * h + 60.0f * part(), 3200.0f + 3000.0f * h + 1400.0f * part(), (0.055f + 0.090f * h) * (0.75f + 0.6f * part()), at);
            up = 0.0060f - 0.0056f * h; long_ = (0.018f + 0.135f * h) * (0.7f + 0.7f * part()); thick = (120.0f + 1500.0f * h) * (0.7f + 0.6f * part());
            tone = 0.0f; fall = 66.0f + 30.0f * part(); deep = h * h * 0.85f + h * 0.12f; crunch = 0.0f; cut = 0.13f + 0.21f * h;
            second = h > 0.30f && part() < 0.75f ? 0.045f + 0.11f * part() : 0.0f; // the other end of the car swings round and strikes, too
            n1[0] = n1[1] = n2[0] = n2[1] = n3[0] = n3[1] = 0.0f;
            plate.strike(0.24f * (0.35f + 0.65f * h), up);
            count = h > 0.25f ? std::min(14, int((h - 0.2f) * 17.0f * (0.5f + part()))) : 0; life = 0.35f + 0.5f * h;
            for (int i = 0; i < count; ++i)
            {
                Piece &p = pieces[i]; p = Piece{}; p.wait = 0.05f + 0.42f * part() * (0.4f + h); p.gap = 0.055f + 0.16f * part(); p.hard = (0.012f + 0.050f * part() * part()) * (0.4f + 0.6f * h); p.bounces = 2 + int(4.0f * part());
                const float base = 900.0f + 2600.0f * part() * part(), where = part(); p.left = std::sqrt(1.0f - where); p.right = std::sqrt(where);
                const float two[2] = {base, base * (1.47f + 0.9f * part())};
                for (int k = 0; k < 2; ++k) { const float r = std::exp(-1.0f / (kRate * (0.0025f + 0.009f * part()))); p.c1[k] = 2.0f * r * std::cos(kTurn * two[k] / kRate); p.c2[k] = -r * r; }
                life = std::max(life, p.wait + p.gap * 2.6f + 0.15f);
            }
            if (real) { count = 0; record(h, at); }
        }
        void next(float &l, float &r)
        {
            constexpr float dt = 1.0f / kRate;
            age += dt;
            if (real)
            {
                bool some = false; float a = 0.0f, b = 0.0f; for (int i = 0; i < voicesNow; ++i) some = voices[i].next(a, b, dt) || some;
                const float loud = 0.95f + 1.75f * hard; l += a * loud; r += b * loud;
                deep *= 0.99972f; tone += (fall * (0.55f + 0.9f * deep)) * dt; if (tone > 1.0f) tone -= 1.0f;
                const float thump = std::sin(kTurn * tone) * deep * std::min(1.0f, age * 420.0f) * 0.30f; l += thump; r += thump;
                if (!some && deep < 0.002f) on = false;
                return;
            }
            if (second > 0.0f && age > second) { plate.strike(0.30f * hard * (0.4f + 0.6f * part()), up * 1.6f); deep = std::max(deep, hard * hard * 0.35f); crunch += 0.5f * hard; second = 0.0f; }
            const float gives = std::exp(-age / long_);
            if (part() < thick * gives * dt)
            {
                const float u = part(), big = std::min(1.0f, 0.045f / (u * u * u + 0.045f)); // many small ones, now and then a great one
                plate.strike(big * (0.030f + 0.115f * hard) * (0.35f + 0.65f * gives), up * 0.7f); crunch += big * (0.10f + 0.55f * hard) * (0.3f + 0.7f * gives);
            }
            plate.next(l, r);
            // What tears and folds: rough, dull noise that comes with every crack and is gone with it.
            crunch *= 0.9955f; const float c = std::min(crunch, 1.4f);
            for (int s = 0; s < 2; ++s)
            {
                const float n = noise();
                n1[s] += (n - n1[s]) * cut; n2[s] += (n1[s] - n2[s]) * cut; n3[s] += (n2[s] - n3[s]) * 0.022f;
                (s ? r : l) += (n2[s] - n3[s]) * c * (0.55f + 0.35f * hard);
            }
            deep *= 0.99972f; tone += (fall * (0.55f + 0.9f * deep)) * dt; if (tone > 1.0f) tone -= 1.0f;
            const float thump = std::sin(kTurn * tone) * deep * std::min(1.0f, age * 420.0f) * 0.34f; l += thump; r += thump;
            for (int i = 0; i < count; ++i)
            {
                Piece &p = pieces[i]; float hit = 0.0f;
                if (p.bounces > 0 && (p.wait -= dt) < 0.0f) { hit = p.hard; p.wait = p.gap; p.gap *= 0.55f + 0.18f * part(); p.hard *= 0.45f + 0.25f * part(); --p.bounces; }
                float sum = 0.0f;
                for (int k = 0; k < 2; ++k) { const float y = p.c1[k] * p.y1[k] + p.c2[k] * p.y2[k] + hit * (k ? 0.35f : 0.6f) * 0.35f; p.y2[k] = p.y1[k]; p.y1[k] = y; sum += y; }
                l += sum * p.left; r += sum * p.right;
            }
            if (age > life) { l *= std::max(0.0f, 1.0f - (age - life) / 0.12f); r *= std::max(0.0f, 1.0f - (age - life) / 0.12f); if (age > life + 0.12f) on = false; }
        }
    };

    Blow g_blows[5]; int g_next = 0; Voice g_grains[12]; float g_grain = 0.0f;
    Plate g_wall; float g_want = 0.0f, g_rub = 0.0f, g_catch = 0.0f, g_pull = 1.0f, g_rough = 0.0f, g_slow = 0.0f, g_r1[2]{}, g_r2[2]{}, g_r3[2]{}; bool g_made = false;
    // The road, the walls and the stands give a little of it back.
    float g_back[2][4096]{}, g_dull[2]{}; unsigned g_at = 0; unsigned g_quiet = 1u << 30;
}

namespace srcrash
{
    void blow(float hard, float side)
    {
        hard = std::clamp(hard, 0.0f, 1.0f); if (hard < 0.02f) return;
        Blow *b = &g_blows[g_next++ % 5];
        for (Blow &o : g_blows) if (!o.on) { b = &o; break; }
        b->begin(hard, std::clamp(side, 0.0f, 1.0f)); g_quiet = 0;
    }

    void rub(float much) { g_want = std::clamp(much, 0.0f, 1.0f); if (g_want > 0.002f) g_quiet = 0; }
    bool heard() { return g_quiet < 9600u; }

    void mix(float *stereo, unsigned frames, float loud)
    {
        if (!heard()) return;
        for (unsigned i = 0; i < frames; ++i)
        {
            float l = 0.0f, r = 0.0f; bool some = false;
            for (Blow &b : g_blows) if (b.on) { b.next(l, r); some = true; }
            g_rub += (g_want - g_rub) * 0.0009f;
            if (g_rub > 0.002f)
            {
                some = true;
                if (!g_made) { g_wall.make(230.0f + 120.0f * part(), 3800.0f + 1200.0f * part(), 0.030f + 0.020f * part(), 0.5f); g_made = true; }
                // It is held, it bends, it lets go: never twice after the same time, and now slower, now faster.
                g_slow += (noise() - g_slow) * 0.00012f; const float mood = std::clamp(0.5f + g_slow * 45.0f, 0.0f, 1.0f);
                if (srrecords::ready())
                {
                    // Short pieces of recorded metal, one over the other, each from another place of it.
                    if ((g_grain -= 1.0f / kRate) < 0.0f)
                    {
                        g_grain = 0.012f + 0.040f * part() * (1.35f - mood); Voice *v = nullptr; for (Voice &o : g_grains) if (!o.clip) { v = &o; break; }
                        if (v)
                        {
                            const auto &c = pick(srrecords::Rub); const float big = part(), slow = (0.50f + 0.34f * mood) * (0.85f + 0.3f * part()); v->begin(c, slow, g_rub * (0.60f + 1.30f * big * big), 0.25f + 0.5f * part(), 0.0f, 2600.0f + 2600.0f * mood);
                            const double room = double(c.wave.size()) - 4.0, length = std::min(room, double(c.rate) * double(slow) * (0.06 + 0.13 * double(part()))); v->piece(double(part()) * (room - length), length);
                        }
                    }
                    for (Voice &v : g_grains) if (v.clip) v.next(l, r, 1.0f / kRate);
                }
                else
                {
                g_catch += g_pull * (55.0f + 190.0f * mood * mood) / kRate;
                if (g_catch > 1.0f) { g_catch = 0.0f; g_pull = 0.45f + 1.4f * part(); const float big = part(); g_wall.strike(g_rub * (0.010f + 0.055f * big * big * big), 0.0012f); g_rough = std::max(g_rough, 0.35f + 0.65f * big); }
                g_rough *= 0.9988f;
                g_wall.next(l, r);
                for (int s = 0; s < 2; ++s)
                {
                    g_r1[s] += (noise() - g_r1[s]) * (0.13f + 0.12f * mood); g_r2[s] += (g_r1[s] - g_r2[s]) * 0.22f; g_r3[s] += (g_r2[s] - g_r3[s]) * 0.030f;
                    (s ? r : l) += (g_r2[s] - g_r3[s]) * g_rub * (0.10f + 0.32f * g_rough);
                }
                }
            }
            else g_made = false;
            constexpr unsigned kMask = 4095u;
            const float la = g_back[0][(g_at - 541u) & kMask] * 0.20f + g_back[1][(g_at - 1423u) & kMask] * 0.15f + g_back[0][(g_at - 2917u) & kMask] * 0.10f, ra = g_back[1][(g_at - 659u) & kMask] * 0.20f + g_back[0][(g_at - 1637u) & kMask] * 0.15f + g_back[1][(g_at - 3271u) & kMask] * 0.10f;
            g_dull[0] += (la - g_dull[0]) * 0.28f; g_dull[1] += (ra - g_dull[1]) * 0.28f;
            g_back[0][g_at & kMask] = l + g_dull[1] * 0.35f; g_back[1][g_at & kMask] = r + g_dull[0] * 0.35f; ++g_at;
            l += g_dull[0]; r += g_dull[1];
            const auto press = [](float v) { return v / (1.0f + 0.55f * std::fabs(v)); }; // the loudest ones are pressed together, as an ear does
            stereo[i * 2u] += press(l) * loud; stereo[i * 2u + 1u] += press(r) * loud;
            g_quiet = some ? 0u : g_quiet + 1u;
        }
        for (Blow &b : g_blows) if (b.on) b.plate.still();
        g_wall.still();
    }
}
