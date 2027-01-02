#include "sr_songs.h"
#include "sr_config.h"
#include "sr_lobby.h"
#include "sr_weather.h"
#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>
#ifndef QOA_NO_STDIO
#define QOA_NO_STDIO
#endif
#include "external/qoa.h" // the library that opens the window brings the decoder itself

namespace
{
    struct Song
    {
        std::vector<unsigned char> file; qoa_desc desc{}; unsigned first = 0; size_t place = 0; int number = 0;
        std::vector<short> frame; unsigned has = 0, at = 0; uint64_t gone = 0;
        bool opens()
        {
            first = qoa_decode_header(file.data(), int(file.size()), &desc);
            if (!first || desc.channels != 2 || desc.samplerate != 48000 || desc.samples < 48000) return false;
            frame.resize(QOA_FRAME_LEN * 2u); place = first; return true;
        }
        void begin(double seconds)
        {
            const uint64_t frames = std::min<uint64_t>(uint64_t(std::max(0.0, seconds) * 48000.0), desc.samples - 1) / QOA_FRAME_LEN;
            place = first + size_t(frames) * qoa_max_frame_size(&desc); if (place >= file.size()) place = first;
            has = at = 0;
        }
        bool next(float &l, float &r)
        {
            if (at >= has)
            {
                if (place + 8 >= file.size()) place = first; // and round again: its end runs into its beginning
                unsigned n = 0; const unsigned used = qoa_decode_frame(file.data() + place, unsigned(file.size() - place), &desc, frame.data(), &n);
                if (!used || !n) { place = first; has = at = 0; l = r = 0.0f; return false; }
                place += used; has = n; at = 0;
            }
            l = float(frame[at * 2u]) / 32768.0f, r = float(frame[at * 2u + 1u]) / 32768.0f; ++at; return true;
        }
    };
    std::mutex g_lock; std::condition_variable g_call;
    std::shared_ptr<Song> g_ready;              // read from the disc, not yet heard
    int g_read = 0;                             // what the reader was asked for last
    std::atomic<int> g_race{0}, g_taste{0}; std::atomic<long long> g_tasted{0};
    long long ticks() { return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count(); }
    void reader()
    {
        int have = 0;
        for (;;)
        {
            int n; { std::unique_lock<std::mutex> hold(g_lock); g_call.wait(hold, [&] { return g_read != have; }); n = have = g_read; }
            if (n < 1 || n > srsongs::kSongs) continue;
            std::ifstream in(srcfg::home() / L"moderno" / L"musicas" / (std::to_wstring(n) + L".qoa"), std::ios::binary);
            auto song = std::make_shared<Song>(); song->file.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()); song->number = n;
            const bool fine = song->file.size() > 64 && song->opens();
            std::fprintf(stderr, "[songs] %d: %zu KB%s\n", n, song->file.size() / 1024, fine ? "" : ", cannot be played");
            std::lock_guard<std::mutex> hold(g_lock); if (g_read == n) g_ready = fine ? song : nullptr;
        }
    }
    void ask(int n)
    {
        static std::once_flag once; std::call_once(once, [] { std::thread(reader).detach(); });
        { std::lock_guard<std::mutex> hold(g_lock); if (g_read == n) return; g_read = n; g_ready = nullptr; }
        g_call.notify_one();
    }
}
namespace srsongs
{
const char *name(int n) { static const char *const all[] = {"", "Turbo Heart", "Neon Asphalt", "Thunder Lane", "Zero Gravity", "Final Lap"}; return all[std::clamp(n, 0, kSongs)]; }
void race(int n) { if (const char *text = std::getenv("SR_SONG")) n = std::atoi(text); g_race = std::clamp(n, 0, kSongs); if (g_race) ask(g_race); }
void listen(int n) { if (n < 1 || n > kSongs) { g_taste = 0; return; } g_taste = n; g_tasted = ticks(); ask(n); }
void fill(float *out, float *left, unsigned frames)
{
    static std::shared_ptr<Song> now; static float heard = 0.0f, game = 1.0f; static bool raced = false; static float loud = 0.56f; // as loud as the music of the game itself (measured)
    const int step = srlobby::step(), taste = ticks() - g_tasted < 400 ? g_taste.load() : 0; const int race = g_race;
    const bool runs = race > 0 && (step == 4 || step == 5); // racing, and its results
    if (!runs) raced = false; else if (srweather::heard()) raced = true;
    const int want = runs ? (raced ? race : 0) : taste;
    if (want && (!now || now->number != want) && heard < 0.002f)
        if (std::unique_lock<std::mutex> hold(g_lock, std::try_to_lock); hold && g_ready && g_ready->number == want)
            { now = g_ready; now->begin(runs ? 0.0 : 36.0); if (runs) std::fprintf(stderr, "[songs] %s begins\n", name(want)); }
    static bool was = false; // each race from the beginning, even with the song that was heard last
    const bool ours = want && now && now->number == want;
    if (ours && !was && heard < 0.002f) now->begin(runs ? 0.0 : 36.0);
    was = ours;
    // The music of the game goes only when ours is there: without its file the race keeps it.
    bool there = false; if (runs) { std::unique_lock<std::mutex> hold(g_lock, std::try_to_lock); there = ours || (hold ? g_ready && g_ready->number == race : game < 0.5f); }
    const float to = ours ? 1.0f : 0.0f, gameTo = (runs && there) || ours ? 0.0f : 1.0f;
    for (unsigned i = 0; i < frames; ++i)
    {
        heard += (to - heard) * (to > heard ? (runs ? 0.0012f : 0.0003f) : 0.00012f); game += (gameTo - game) * (gameTo < game ? 0.0006f : 0.00006f);
        float l = 0.0f, r = 0.0f; if (now && heard > 0.0005f) now->next(l, r);
        out[i * 2u] = l * heard * loud, out[i * 2u + 1u] = r * heard * loud; left[i] = game;
    }
}
}
