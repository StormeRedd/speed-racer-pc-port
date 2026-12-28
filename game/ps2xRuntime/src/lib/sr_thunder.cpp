#include "sr_thunder.h"
#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <deque>
#include <mutex>
#include <random>
#include <thread>
#include <vector>

// A lightning heats kilometres of air at once. Every piece of its line gives a short blow; the near ones are heard first and
// sharp, the far ones later, weaker and without their high part. All those blows one after the other are the clap and the roll.
namespace
{
    using Clock = std::chrono::steady_clock;
    constexpr float kRate = 48000.0f, kSpeed = 343.0f;
    struct Sound { std::vector<float> stereo; Clock::time_point due; int64_t at = -1; }; // at: frames that are gone; -1: not begun
    std::array<std::atomic<Sound *>, 4> g_new{}, g_old{};
    std::atomic<int> g_heard{0};
    std::mutex g_lock; std::condition_variable g_call; std::deque<std::pair<srthunder::Strike, Clock::time_point>> g_asked; bool g_runs = false;

    void blow(std::vector<float> &out, float at, float hard, float length) // like an N: up at once, down through nothing, back at once
    {
        const int from = int(at * kRate), n = std::max(8, int(length * kRate)), edge = std::max(2, n / 14);
        if (from < 0 || from + n >= int(out.size())) return;
        for (int i = 0; i < n; ++i)
        {
            const float t = float(i) / float(n - 1), ends = std::min(1.0f, float(std::min(i, n - 1 - i)) / float(edge));
            out[size_t(from + i)] += hard * (1.0f - 2.0f * t) * ends;
        }
    }

    Sound *make(const srthunder::Strike &s, Clock::time_point when)
    {
        std::mt19937 dice(uint32_t(s.seed * 1000.0f) + 77u);
        const auto any = [&](float a, float b) { return a + (b - a) * (float(dice() & 0xFFFFFFu) / 16777216.0f); };
        const float D = std::max(s.distance, 90.0f), first = D / kSpeed;
        // The pieces: down to the ground, its branches, and the long way inside the clouds.
        struct Piece { float when, hard, length, side; }; std::vector<Piece> pieces;
        const auto piece = [&](float along, float aside, float high, float size)
        {
            const float r = std::sqrt((D + along) * (D + along) + aside * aside + high * high);
            pieces.push_back({r / kSpeed, size * any(0.25f, 1.0f) / std::pow(r, 0.85f), 0.0035f + 0.000006f * r + 0.004f * any(0.0f, 1.0f), aside / std::max(r, 1.0f)});
        };
        float x = 0.0f, z = 0.0f, h = 0.0f;
        if (!s.across)
            for (int i = 0; i < 150; ++i) { piece(x, z, h, i < 60 ? 1.5f : 1.0f); h += 5.0f; x += any(-4.5f, 4.5f); z += any(-4.5f, 4.5f); }
        else h = any(480.0f, 700.0f);
        for (int b = 0; b < 5 && !s.across; ++b) { float bx = any(-60.0f, 60.0f), bz = any(-60.0f, 60.0f), bh = any(80.0f, 700.0f); const float wx = any(-6.0f, 6.0f), wz = any(-6.0f, 6.0f); for (int i = 0; i < 22; ++i) { piece(bx, bz, bh, 0.42f); bx += wx + any(-3.0f, 3.0f); bz += wz + any(-3.0f, 3.0f); bh = std::max(20.0f, bh - 5.0f); } }
        const float turn = any(0.0f, 6.283f), run = any(9.0f, 15.0f); const int inside = s.across ? 330 : 240;
        for (int i = 0; i < inside; ++i) { piece(x, z, h, s.across ? 1.0f : 0.80f); x += std::cos(turn) * run + any(-9.0f, 9.0f); z += std::sin(turn) * run + any(-9.0f, 9.0f); h += any(-7.0f, 7.0f); }
        float last = 0.0f, nearest = 1e9f; for (const Piece &p : pieces) last = std::max(last, p.when), nearest = std::min(nearest, p.when);
        const float seconds = std::min(last - nearest + 3.6f, 13.0f);
        std::vector<float> dry[2]; for (auto &d : dry) d.assign(size_t(seconds * kRate), 0.0f);
        for (int k = 0; k < std::clamp(s.strokes, 1, 3); ++k)
            for (size_t i = 0; i < pieces.size(); ++i)
            {
                const Piece &p = pieces[i];
                if (k > 0 && (i % 2u) != 0u) continue; // the later strokes use the open way, with fewer pieces
                const float t = p.when - nearest + s.at[k], hard = p.hard * s.hard[k], pan = std::clamp(s.side * 0.75f + p.side * 0.6f, -0.9f, 0.9f), late = 0.0006f * pan;
                blow(dry[0], t + std::max(0.0f, late), hard * std::sqrt(0.5f * (1.0f - pan * 0.6f)), p.length);
                blow(dry[1], t + std::max(0.0f, -late), hard * std::sqrt(0.5f * (1.0f + pan * 0.6f)), p.length);
            }
        auto *const out = new Sound; out->stereo.assign(dry[0].size() * 2u, 0.0f);
        const size_t frames = dry[0].size();
        static const float echo[2][4] = {{0.113f, 0.271f, 0.467f, 0.803f}, {0.137f, 0.241f, 0.523f, 0.887f}}, back[4] = {0.34f, 0.29f, 0.24f, 0.17f};
        float peak = 1e-6f, crackle = 0.0f;
        for (int c = 0; c < 2; ++c)
        {
            float a = 0, b = 0, low = 0, e1 = 0, e2 = 0, slow = 0, n1 = 0; const std::vector<float> &d = dry[c];
            for (size_t i = 0; i < frames; ++i)
            {
                // The air keeps the high part: the further, the more of it.
                const float t = float(i) / kRate, r = D + kSpeed * t, cut = std::clamp(7200.0f * std::exp(-r / 720.0f) + 9000.0f / (1.0f + r * 0.045f), 70.0f, 7000.0f), k = 1.0f - std::exp(-6.28318f * cut / kRate);
                float in = d[i];
                a += (in - a) * k; b += (a - b) * k;
                // The ground and the houses give it back, darker each time.
                float room = 0.0f; for (int q = 0; q < 4; ++q) { const size_t was = size_t(echo[c][q] * kRate); if (i >= was) room += back[q] * d[i - was]; }
                e1 += (room - e1) * k * 0.45f; e2 += (e1 - e2) * k * 0.45f;
                // Between the blows the air is never still.
                const float force = std::fabs(b); slow += (force - slow) * (force > slow ? 0.004f : 0.00010f);
                n1 += (any(-1.0f, 1.0f) - n1) * std::min(0.5f, k * 0.45f);
                float v = b + e2 * 1.15f + n1 * slow * 1.6f;
                low += (v - low) * 0.0036f; v -= low; // nothing below what is heard
                v *= std::min(1.0f, float(i) / 60.0f) * std::min(1.0f, float(frames - i) / (kRate * 1.8f));
                out->stereo[i * 2u + size_t(c)] = v; peak = std::max(peak, std::fabs(v));
            }
        }
        // Near ones are loud, far ones a murmur; the body is lifted and the first clap leans over, as in a recording.
        const float loud = std::clamp(0.95f * std::pow(330.0f / std::max(D, 330.0f), 0.62f), 0.20f, 0.95f) * (0.75f + 0.25f * s.strong);
        for (float &v : out->stereo) { const float q = v / peak * 3.4f; v = std::tanh(q) * loud * 0.80f; }
        (void)crackle;
        out->due = when + std::chrono::microseconds(int64_t(first * 1e6f));
        return out;
    }

    void work()
    {
        for (;;)
        {
            std::pair<srthunder::Strike, Clock::time_point> one;
            { std::unique_lock<std::mutex> hold(g_lock); g_call.wait(hold, [] { return !g_asked.empty(); }); one = g_asked.front(); g_asked.pop_front(); }
            for (auto &o : g_old) delete o.exchange(nullptr);
            const auto began = Clock::now(); Sound *made = make(one.first, one.second);
            static const bool told = std::getenv("SR_STORM") != nullptr || std::getenv("SR_RAINTIME") != nullptr;
            if (told) std::fprintf(stderr, "[thunder] %.0f m, %.2f s after the light, %.1f s long, made in %.0f ms\n", one.first.distance, one.first.distance / kSpeed, float(made->stereo.size()) / 96000.0f, std::chrono::duration<double>(Clock::now() - began).count() * 1000.0);
            for (auto &n : g_new) { Sound *none = nullptr; if (n.compare_exchange_strong(none, made)) { made = nullptr; break; } }
            if (made) { delete made; g_heard.fetch_sub(1); } // four of them roll already
        }
    }
}

namespace srthunder
{
    void strike(const Strike &s)
    {
        std::lock_guard<std::mutex> hold(g_lock);
        if (!g_runs) { g_runs = true; std::thread(work).detach(); }
        g_heard.fetch_add(1); g_asked.push_back({s, Clock::now()}); g_call.notify_one();
    }
    bool heard() { return g_heard.load(std::memory_order_relaxed) > 0; }
    void mix(float *stereo, unsigned frames)
    {
        const auto now = Clock::now();
        for (auto &n : g_new)
        {
            Sound *const s = n.load(std::memory_order_acquire);
            if (!s) continue;
            unsigned from = 0;
            if (s->at < 0)
            {
                const double wait = std::chrono::duration<double>(s->due - now).count() * kRate;
                if (wait >= double(frames)) continue;
                from = unsigned(std::max(0.0, wait)); s->at = 0;
            }
            const int64_t all = int64_t(s->stereo.size() / 2u);
            for (unsigned i = from; i < frames && s->at < all; ++i, ++s->at) { stereo[i * 2u] += s->stereo[size_t(s->at) * 2u]; stereo[i * 2u + 1u] += s->stereo[size_t(s->at) * 2u + 1u]; }
            if (s->at >= all) { n.store(nullptr, std::memory_order_release); for (auto &o : g_old) { Sound *none = nullptr; if (o.compare_exchange_strong(none, s)) break; } g_heard.fetch_sub(1); }
        }
    }
}
