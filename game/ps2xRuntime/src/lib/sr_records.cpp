#include "sr_records.h"
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <string>
#include <thread>
extern "C" int stb_vorbis_decode_memory(const unsigned char *mem, int len, int *channels, int *sample_rate, short **output); // comes with raylib

namespace
{
    using namespace srrecords;
    struct Loop { std::vector<int16_t> wave; size_t count = 0; float gain = 0.0f, rate = 22050.0f; double at = 0.0; }; // two channels, half the rate: a rain needs nothing above 9 kHz
    struct All { std::vector<Clip> kinds[kKinds]; Loop rains[4]; bool rain = false; };
    std::atomic<All *> g_all{nullptr}; std::atomic<bool> g_begun{false};

    struct Heard { std::vector<short> wave; int channels = 0, rate = 0; size_t count = 0; };
    bool read(const std::filesystem::path &file, Heard &out)
    {
        std::FILE *const f = _wfopen(file.c_str(), L"rb"); if (!f) return false;
        std::vector<unsigned char> data, some(65536); for (size_t n; (n = std::fread(some.data(), 1, some.size(), f)) > 0 && data.size() < (8u << 20);) data.insert(data.end(), some.begin(), some.begin() + std::ptrdiff_t(n));
        std::fclose(f); short *wave = nullptr; const int n = stb_vorbis_decode_memory(data.data(), int(data.size()), &out.channels, &out.rate, &wave);
        const bool good = n > 2048 && wave && out.channels >= 1 && out.channels <= 2 && out.rate >= 8000 && out.rate <= 96000;
        if (good) { out.count = size_t(n); out.wave.assign(wave, wave + size_t(n) * size_t(out.channels)); }
        std::free(wave); return good;
    }
    bool clip(const std::filesystem::path &file, Clip &out)
    {
        Heard h; if (!read(file, h)) return false;
        std::vector<float> w(h.count); float peak = 0.0f; for (size_t i = 0; i < h.count; ++i) { float v = 0.0f; for (int c = 0; c < h.channels; ++c) v += float(h.wave[i * size_t(h.channels) + size_t(c)]); w[i] = v / (32768.0f * float(h.channels)); peak = std::max(peak, std::fabs(w[i])); }
        if (peak < 0.01f) return false;
        size_t from = 0; while (from < w.size() && std::fabs(w[from]) < 0.05f * peak) ++from; // the hand that comes near is not part of it
        from = from > size_t(h.rate / 400) ? from - size_t(h.rate / 400) : 0; w.erase(w.begin(), w.begin() + std::ptrdiff_t(from)); if (w.size() < 1024) return false;
        const size_t step = size_t(h.rate / 100); float most = 1e-6f; for (size_t i = 0; i + step < w.size(); i += step / 2) { double s = 0.0; for (size_t k = 0; k < step; ++k) s += double(w[i + k]) * w[i + k]; most = std::max(most, float(std::sqrt(s / double(step)))); }
        const float gain = 0.25f / most; for (float &v : w) v *= gain;
        for (size_t i = 0; i < 48; ++i) { w[i] *= float(i) / 48; w[w.size() - 1 - i] *= float(i) / 48; }
        out.wave = std::move(w); out.rate = float(h.rate); return true;
    }
    bool loop(const std::filesystem::path &file, Loop &out)
    {
        Heard h; if (!read(file, h) || h.channels != 2) return false;
        // Half as many steps, with what does not fit into them taken away first; the end goes on at the beginning.
        constexpr int kTaps = 31; float door[kTaps]; float sum = 0.0f; for (int k = 0; k < kTaps; ++k) { const float t = float(k - kTaps / 2), x = 3.14159265f * t * 0.44f; door[k] = (t == 0.0f ? 1.0f : std::sin(x) / x) * (0.54f + 0.46f * std::cos(6.2831853f * t / float(kTaps - 1))); sum += door[k]; }
        out.count = h.count / 2; out.wave.resize(out.count * 2); out.rate = float(h.rate) * 0.5f; double all = 0.0;
        for (size_t i = 0; i < out.count; ++i) for (int c = 0; c < 2; ++c)
        {
            float v = 0.0f; for (int k = 0; k < kTaps; ++k) { const size_t at = (i * 2 + h.count + size_t(k) - size_t(kTaps / 2)) % h.count; v += float(h.wave[at * 2 + size_t(c)]) * door[k]; }
            v /= sum; out.wave[i * 2 + size_t(c)] = int16_t(std::clamp(v, -32767.0f, 32767.0f)); all += double(v) * v;
        }
        out.gain = 0.05f / std::max(1e-5f, float(std::sqrt(all / double(out.count * 2)) / 32768.0)) / 32768.0f; return true; // all four equally loud; how loud it is comes from the weather
    }
}

namespace srrecords
{
    void load(const std::filesystem::path &folder)
    {
        if (std::getenv("SR_OLDSOUND") || g_begun.exchange(true)) return;
        std::thread([folder] {
            auto all = std::make_unique<All>();
            static const char *const names[kKinds] = {"toque", "pancada", "amassa", "queda", "raspa"};
            for (int k = 0; k < kKinds; ++k) for (int i = 1; i <= 16; ++i) { Clip c; if (clip(folder / (std::string(names[k]) + std::to_string(i) + ".ogg"), c)) all->kinds[k].push_back(std::move(c)); }
            all->rain = true; for (int i = 0; i < 4; ++i) all->rain = loop(folder / ("chuva" + std::to_string(i + 1) + ".ogg"), all->rains[i]) && all->rain;
            bool whole = true; size_t clips = 0; for (const auto &k : all->kinds) { whole = whole && k.size() >= 2; clips += k.size(); }
            if (!whole) for (auto &k : all->kinds) k.clear();
            std::fprintf(stderr, "[sound] %zu recordings of metal, rain %d\n", whole ? clips : size_t(0), int(all->rain));
            g_all.store(all.release(), std::memory_order_release);
        }).detach();
    }
    bool ready() { const All *const a = g_all.load(std::memory_order_acquire); return a && !a->kinds[0].empty(); }
    const std::vector<Clip> &clips(Kind kind) { return g_all.load(std::memory_order_acquire)->kinds[kind]; }

    bool rain(float level, float fast, float &left, float &right)
    {
        All *const a = g_all.load(std::memory_order_acquire); if (!a || !a->rain) return false;
        // From single drops to a downpour: two neighbours at a time, one going as the other comes.
        const float place = std::clamp((level - 0.12f) / 0.76f, 0.0f, 1.0f) * 3.0f; const int low = std::min(2, int(place)); const float part = place - float(low);
        const float much[2] = {std::sqrt(1.0f - part), std::sqrt(part)}; left = right = 0.0f;
        for (int k = 0; k < 2; ++k)
        {
            Loop &l = a->rains[low + k]; l.at += double(l.rate) / 48000.0 * (1.0 + 0.10 * double(fast)); if (l.at >= double(l.count)) l.at -= double(l.count); // one drives into it: more drops in the same time
            if (much[k] < 0.004f) continue;
            const size_t i = size_t(l.at), n = l.count; const float t = float(l.at - double(i)); const int16_t *const w = l.wave.data(); const size_t p[4] = {(i + n - 1) % n, i % n, (i + 1) % n, (i + 2) % n};
            float v[2]; for (size_t c = 0; c < 2; ++c) { const float y0 = w[p[0] * 2 + c], y1 = w[p[1] * 2 + c], y2 = w[p[2] * 2 + c], y3 = w[p[3] * 2 + c]; v[c] = y1 + 0.5f * t * (y2 - y0 + t * (2.0f * y0 - 5.0f * y1 + 4.0f * y2 - y3 + t * (3.0f * (y1 - y2) + y3 - y0))); }
            left += v[0] * l.gain * much[k]; right += v[1] * l.gain * much[k];
        }
        return true;
    }
}
