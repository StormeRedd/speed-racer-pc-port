#include "sr_voice.h"
#include "sr_voice_code.h"
#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
// The same library that plays the sounds of the game, once more and only for this file: it also knows microphones.
#define MA_API static
#define MA_NO_DECODING
#define MA_NO_ENCODING
#define MA_NO_GENERATION
#define MA_NO_RESOURCE_MANAGER
#define MA_NO_NODE_GRAPH
#define MA_NO_ENGINE
#define MA_ENABLE_ONLY_SPECIFIC_BACKENDS
#define MA_ENABLE_WASAPI
#define MINIAUDIO_IMPLEMENTATION
#pragma warning(push, 0)
#pragma warning(disable : 4505)
#include "external/miniaudio.h"
#pragma warning(pop)
#include <atomic>
#include <chrono>
#include <complex>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <deque>
#include <mutex>
#include <thread>
namespace
{
    using namespace srvoicecode;
    using sronline::Address;
    constexpr int kSeats = 8;
#pragma pack(push, 1)
    struct Head
    {
        char mark[4] = {'S', 'R', 'V', 'C'}; uint8_t version = 1, kind = 0, flags = 0, count = 0; // kind: 0 I am here, 1 sound; flags: 1 my microphone is on, 2 these are the last words; count: pieces, the newest first
        uint32_t room = 0; uint16_t number = 0; uint8_t lost = 0, spare = 0;                      // lost: how much of the other's voice does not arrive here, percent
    };
#pragma pack(pop)
    static_assert(sizeof(Head) == 16 && sizeof(Coded) == 3 + kBytes);
    double now() { return sronline::now(); }
    float loudness(const float *x, int n) { double s = 0.0; for (int i = 0; i < n; ++i) s += double(x[i]) * x[i]; return 10.0f * std::log10(float(s / n) + 1e-10f); }

    // --- what is heard: one of the others
    struct Speaker
    {
        struct Slot { bool there = false; uint16_t number = 0; Coded piece; } slots[32];
        Decoder decoder; bool alive = false, started = false, hasEnd = false, rises = false; uint16_t next = 0, high = 0, end = 0; bool played = false; uint16_t last = 0;
        int target = 2, missed = 0; double firstAt = 0.0, lateAt = 0.0, loudAt = -9.0, seenAt = -9.0; float lost = 0.0f; bool mic = false; int lostThere = 0;
        float past[kFrame] = {}, now_[kFrame] = {}; int at = kFrame, period = 0, turn = 0; float gain = 1.0f, fading = 1.0f;
        static int ahead(uint16_t a, uint16_t b) { return int16_t(uint16_t(a - b)); }
        void put(uint16_t number, const Coded &piece, bool ends, double t)
        {
            if (played && ahead(number, last) <= 0 && ahead(number, last) > -64) return; // was heard already, or came too late
            if (!alive || ahead(number, next) > 24 || ahead(number, next) < -24) { alive = true; started = false; hasEnd = false; missed = 0; next = high = number; firstAt = t; for (Slot &s : slots) s.there = false; }
            else if (ahead(number, next) < 0) { if (started) return; next = number; }
            if (ahead(number, high) > 0) high = number;
            if (ends) { hasEnd = true; end = number; } else if (hasEnd && ahead(number, end) > 0) hasEnd = false;
            Slot &s = slots[number % 32]; s.there = true; s.number = number; s.piece = piece;
        }
        // A piece is missing: the last sound goes on for a moment and fades, which the ear takes for the voice itself.
        void bridge(float *out, float from, float to)
        {
            if (!period)
            {
                float best = 0.0f; period = 128; for (int lag = 40; lag <= 280; ++lag) { double a = 0.0, b = 1e-9; for (int i = kFrame - 320; i < kFrame; ++i) { a += double(past[i]) * past[i - lag]; b += double(past[i - lag]) * past[i - lag]; } const float q = a > 0.0 ? float(a / std::sqrt(b)) : 0.0f; if (q > best) best = q, period = lag; }
                turn = 0;
            }
            for (int i = 0; i < kFrame; ++i) { out[i] = held[kFrame - period + turn] * (from + (to - from) * float(i) / kFrame); if (++turn >= period) turn = 0; }
        }
        float held[kFrame] = {};
        bool make(double t) // the next 40 ms
        {
            if (!alive) return false;
            const int waits = ahead(high, next) + 1;
            if (!started) { if (waits < target && !hasEnd && t - firstAt < 0.04 * target + 0.02) return false; started = rises = true; if (static int said = 0; ++said <= 60) std::fprintf(stderr, "[voice] one is heard from %.3f, %d waiting of %d, lost %.0f%%\n", now(), waits, target, lost); }
            const auto gap = [&] { if (!missed) std::memcpy(held, past, sizeof held), period = 0; static const float by[4] = {1.0f, 0.55f, 0.2f, 0.0f}; const int m = std::min(missed, 3); bridge(now_, by[m], m < 3 ? by[m + 1] : 0.0f); ++missed; };
            const Slot &s = slots[next % 32];
            if (waits > 0 && s.there && s.number == next)
            {
                decoder.frame(s.piece, now_);
                if (missed) { float tail[kFrame]; const float g = missed == 1 ? 0.55f : missed == 2 ? 0.2f : 0.0f; bridge(tail, g, g); for (int i = 0; i < 96; ++i) { const float k = float(i) / 96; now_[i] = tail[i] * (1.0f - k) + now_[i] * k; } }
                if (rises) for (int i = 0; i < 48; ++i) now_[i] *= float(i) / 48;
                rises = false; missed = 0; period = 0; lost *= 0.985f; slots[next % 32].there = false; last = next; played = true; ++next;
                const float loud = loudness(now_, kFrame); if (loud > -52.0f) loudAt = t;
                if (waits > target + 6 || (waits > target + 2 && loud < -42.0f)) { ++next; ++last; } // it had to wait somewhere: back to the present
            }
            else if (waits > 0) { lost = lost * 0.985f + 1.5f; gap(); last = next; played = true; ++next; }
            else
            {
                if (hasEnd && ahead(next, end) > 0) { alive = false; missed = 0; return false; }
                if (!missed) { target = std::min(6, target + 1); lateAt = t; }
                if (missed >= 4) { alive = false; missed = 0; return false; }
                gap();
            }
            if (t - lateAt > 12.0 && target > 2) { --target; lateAt = t; }
            std::memcpy(past, now_, sizeof past); at = 0; return true;
        }
    };

    // --- what the microphone brings, before it leaves: without the hum of the room and as loud as everybody else
    class Cleaner
    {
        static constexpr int N = 512, H = 256;
        std::vector<float> m_in = std::vector<float>(N, 0.0f), m_out = std::vector<float>(N, 0.0f), m_window = std::vector<float>(N), m_smooth = std::vector<float>(H + 1, 0.0f), m_low[2] = {std::vector<float>(H + 1, 1e9f), std::vector<float>(H + 1, 1e9f)}, m_gain = std::vector<float>(H + 1, 1.0f), m_was = std::vector<float>(H + 1, 0.0f);
        std::vector<std::complex<float>> m_turns = std::vector<std::complex<float>>(H); int m_fill = 0, m_count = 0; float m_x1 = 0, m_x2 = 0, m_y1 = 0, m_y2 = 0;
        void turn(std::vector<std::complex<float>> &a, bool back) const
        {
            for (int i = 1, j = 0; i < N; ++i) { int bit = N >> 1; for (; j & bit; bit >>= 1) j ^= bit; j ^= bit; if (i < j) std::swap(a[size_t(i)], a[size_t(j)]); }
            for (int len = 2; len <= N; len <<= 1) for (int i = 0; i < N; i += len) for (int k = 0; k < len / 2; ++k) { const auto w = back ? std::conj(m_turns[size_t(k * (N / len))]) : m_turns[size_t(k * (N / len))]; const auto u = a[size_t(i + k)], v = a[size_t(i + k + len / 2)] * w; a[size_t(i + k)] = u + v; a[size_t(i + k + len / 2)] = u - v; }
        }
    public:
        Cleaner() { for (int i = 0; i < N; ++i) m_window[size_t(i)] = std::sqrt(0.5f - 0.5f * std::cos(6.2831853f * float(i) / N)); for (int i = 0; i < H; ++i) m_turns[size_t(i)] = std::polar(1.0f, -6.2831853f * float(i) / N); }
        void feed(float x, std::vector<float> &out)
        {
            // Below 85 Hz there is no voice: steps, the table, the wind of a fan.
            const float y = 0.97667f * x - 1.95334f * m_x1 + 0.97667f * m_x2 + 1.95280f * m_y1 - 0.95389f * m_y2; m_x2 = m_x1; m_x1 = x; m_y2 = m_y1; m_y1 = y;
            m_in[size_t(H + m_fill)] = y; if (++m_fill < H) return;
            m_fill = 0; std::vector<std::complex<float>> f(N); for (int i = 0; i < N; ++i) f[size_t(i)] = m_in[size_t(i)] * m_window[size_t(i)];
            turn(f, false); const bool turns = ++m_count % 45 == 0;
            for (int k = 0; k <= H; ++k)
            {
                const size_t i = size_t(k); const float p = std::norm(f[i]); m_smooth[i] = m_count == 1 ? p : m_smooth[i] * 0.82f + p * 0.18f;
                m_low[1][i] = std::min(m_low[1][i], m_smooth[i]); const float noise = std::min(m_low[0][i], m_low[1][i]) * 1.9f + 1e-9f; if (turns) m_low[0][i] = m_low[1][i], m_low[1][i] = m_smooth[i];
                const float over = p / noise, clean = 0.95f * m_gain[i] * m_gain[i] * m_was[i] + 0.05f * std::max(over - 1.0f, 0.0f); m_was[i] = std::min(over, 1e4f);
                m_gain[i] = std::max(clean / (1.0f + clean), 0.16f); if (m_count < 20) m_gain[i] = std::max(m_gain[i], 1.0f - 0.04f * float(m_count));
            }
            for (int k = 0; k <= H; ++k) { f[size_t(k)] *= m_gain[size_t(k)]; if (k && k < H) f[size_t(N - k)] = std::conj(f[size_t(k)]); }
            turn(f, true); for (int i = 0; i < N; ++i) m_out[size_t(i)] += f[size_t(i)].real() / N * m_window[size_t(i)];
            for (int i = 0; i < H; ++i) out.push_back(m_out[size_t(i)]);
            for (int i = 0; i < H; ++i) m_out[size_t(i)] = m_out[size_t(H + i)], m_out[size_t(H + i)] = 0.0f, m_in[size_t(i)] = m_in[size_t(H + i)];
        }
    };

    struct All
    {
        std::mutex lock; std::condition_variable wake; bool running = false;
        srvoice::Choice choice; uint32_t room = 0; int me = -1; std::array<Address, kSeats> seats{}; bool testing = false;
        std::vector<std::string> mics, outs; Speaker speakers[kSeats]; float volume = 1.0f;
        std::mutex inLock; std::vector<float> in; double cameAt = 0.0;
        std::atomic<bool> pressed{false}, speaking{false}, outStopped{false}, micStopped{false}; std::atomic<float> level{0.0f}; std::atomic<srvoice::State> micState{srvoice::State::Off}, outState{srvoice::State::Off};
    };
    All &g = *new All; // is never taken away: the threads of the sound card may still run when the game ends

    void play(float *out, int n)
    {
        std::fill(out, out + n, 0.0f); std::lock_guard<std::mutex> hold(g.lock); const double t = now();
        for (Speaker &s : g.speakers)
        {
            for (int i = 0; i < n;)
            {
                if (s.at >= kFrame && !s.make(t)) break;
                const int m = std::min(n - i, kFrame - s.at); const float gain = s.gain * g.volume; for (int k = 0; k < m; ++k) out[i + k] += s.now_[s.at + k] * gain;
                s.at += m; i += m;
            }
        }
        for (int i = 0; i < n; ++i) if (const float a = std::fabs(out[i]); a > 0.75f) out[i] = std::copysign(0.75f + 0.24f * std::tanh((a - 0.75f) / 0.24f), out[i]);
    }
    void heardMic(const float *x, int n) { { std::lock_guard<std::mutex> hold(g.inLock); if (g.in.size() < size_t(kRate)) g.in.insert(g.in.end(), x, x + n); g.cameAt = now(); } g.wake.notify_one(); }

    // --- the thread that listens to the microphone and speaks to the others
    class Worker
    {
        ma_context m_context{}; bool m_ready = false; ma_device m_mic{}, m_out{}; bool m_micOpen = false, m_outOpen = false; std::string m_micName, m_outName; double m_micAgain = 0.0, m_outAgain = 0.0, m_looked = -99.0, m_here = 0.0, m_openedAt = 0.0;
        Cleaner m_cleaner; Encoder m_encoder; std::vector<float> m_clean; float m_floor = -60.0f, m_gain = 1.0f, m_before[kFrame] = {}; bool m_hasBefore = false, m_sending = false; double m_loudAt = -9.0, m_pressedAt = -9.0; uint16_t m_number = 0; Coded m_last; bool m_hasLast = false;
        // Tests: a file speaks instead of a microphone, and what would be heard goes into another; no device of the computer is touched.
        std::vector<float> m_fake; double m_fakeFrom = 0.0, m_fakeAt = 0.0, m_playAt = 0.0; size_t m_fakeNext = 0; bool m_testing = false; std::FILE *m_record = nullptr;

        void look()
        {
            if (m_testing) { std::lock_guard<std::mutex> hold(g.lock); g.mics = {"Microfone (Fone USB)", "Microfone interno"}; g.outs = {"Fone USB", "Caixas de som"}; return; }
            ma_device_info *outs = nullptr, *mics = nullptr; ma_uint32 a = 0, b = 0; if (ma_context_get_devices(&m_context, &outs, &a, &mics, &b) != MA_SUCCESS) return;
            std::lock_guard<std::mutex> hold(g.lock); g.mics.clear(); g.outs.clear(); for (ma_uint32 i = 0; i < b; ++i) g.mics.push_back(mics[i].name); for (ma_uint32 i = 0; i < a; ++i) g.outs.push_back(outs[i].name);
        }
        bool open(ma_device &device, bool mic, const std::string &name)
        {
            ma_device_info *outs = nullptr, *mics = nullptr; ma_uint32 a = 0, b = 0; ma_device_id id{}; bool found = false;
            if (!name.empty() && ma_context_get_devices(&m_context, &outs, &a, &mics, &b) == MA_SUCCESS) { const ma_device_info *const list = mic ? mics : outs; for (ma_uint32 i = 0; i < (mic ? b : a) && !found; ++i) if (name == list[i].name) id = list[i].id, found = true; } // one that is not there any more: the one of Windows
            ma_device_config c = ma_device_config_init(mic ? ma_device_type_capture : ma_device_type_playback); c.sampleRate = kRate; c.periodSizeInMilliseconds = 10; c.periods = 3;
            c.playback.format = c.capture.format = ma_format_f32; c.playback.channels = 2; c.capture.channels = 1; if (found) (mic ? c.capture.pDeviceID : c.playback.pDeviceID) = &id;
            c.dataCallback = mic ? +[](ma_device *, void *, const void *in, ma_uint32 n) { heardMic(static_cast<const float *>(in), int(n)); }
                                 : +[](ma_device *, void *out, const void *, ma_uint32 n) { float one[512]; float *to = static_cast<float *>(out); while (n) { const int m = int(std::min<ma_uint32>(n, 512)); play(one, m); for (int i = 0; i < m; ++i) *to++ = one[i], *to++ = one[i]; n -= ma_uint32(m); } };
            c.notificationCallback = mic ? +[](const ma_device_notification *n) { if (n->type == ma_device_notification_type_stopped) g.micStopped = true; } : +[](const ma_device_notification *n) { if (n->type == ma_device_notification_type_stopped) g.outStopped = true; };
            const ma_result r = ma_device_init(&m_context, &c, &device); if (r == MA_SUCCESS && ma_device_start(&device) == MA_SUCCESS) { (mic ? g.micState : g.outState) = srvoice::State::Good; (mic ? g.micStopped : g.outStopped) = false; std::fprintf(stderr, "[voice] %s open, %u Hz inside\n", mic ? "microphone" : "output", mic ? device.capture.internalSampleRate : device.playback.internalSampleRate); return true; }
            if (r == MA_SUCCESS) ma_device_uninit(&device);
            (mic ? g.micState : g.outState) = r == MA_ACCESS_DENIED ? srvoice::State::Blocked : srvoice::State::Missing; std::fprintf(stderr, "[voice] %s does not open (%d)\n", mic ? "microphone" : "output", int(r)); return false;
        }
        void close(bool mic) { bool &is = mic ? m_micOpen : m_outOpen; if (is && !m_testing) ma_device_uninit(mic ? &m_mic : &m_out); is = false; (mic ? g.micState : g.outState) = srvoice::State::Off; }
        void devices(const srvoice::Choice &c, bool needMic, bool needOut, double t)
        {
            if (m_micOpen && (!needMic || m_micName != c.mic || g.micStopped)) { const bool died = g.micStopped; close(true); if (died) m_micAgain = t + 1.0; std::fprintf(stderr, "[voice] microphone closed\n"); }
            if (m_outOpen && (!needOut || m_outName != c.out || g.outStopped)) { const bool died = g.outStopped; close(false); if (died) m_outAgain = t + 1.0; }
            if (!needMic && !m_micOpen) g.micState = srvoice::State::Off;
            if (needMic && !m_micOpen && (t >= m_micAgain || m_micName != c.mic)) { if (g.micState == srvoice::State::Off) g.micState = srvoice::State::Opening; m_micName = c.mic; m_micAgain = t + 3.0; m_openedAt = t; { std::lock_guard<std::mutex> hold(g.inLock); g.in.clear(); } if (m_testing) { m_micOpen = true; g.micState = srvoice::State::Good; m_fakeFrom = t; m_fakeNext = 0; m_fakeAt = t; } else m_micOpen = open(m_mic, true, c.mic); m_cleaner = {}; m_encoder.reset(); m_clean.clear(); m_floor = -60.0f; m_gain = 1.0f; m_hasBefore = m_hasLast = false; }
            if (needOut && !m_outOpen && (t >= m_outAgain || m_outName != c.out)) { m_outName = c.out; m_outAgain = t + 3.0; if (m_testing) { m_outOpen = true; g.outState = srvoice::State::Good; m_playAt = t; } else m_outOpen = open(m_out, false, c.out); }
        }
        void fakes(double t)
        {
            if (m_micOpen && !m_fake.empty()) { float x[160]; while (t - m_fakeAt >= 0.01) { for (float &v : x) { v = m_fake[m_fakeNext]; m_fakeNext = (m_fakeNext + 1) % m_fake.size(); } heardMic(x, 160); m_fakeAt += 0.01; } }
            if (m_outOpen) { float x[160]; while (t - m_playAt >= 0.01) { play(x, 160); if (m_record) std::fwrite(x, 4, 160, m_record); m_playAt += 0.01; } if (m_record) std::fflush(m_record); }
        }
        void send(const float *x, bool ends)
        {
            Coded piece; m_encoder.frame(x, piece); ++m_number;
            char all[sizeof(Head) + 2 * sizeof(Coded)]; Head h; h.kind = 1; h.number = m_number; h.flags = uint8_t(1 | (ends ? 2 : 0)); std::array<Address, kSeats> seats; int me; int lost[kSeats];
            { std::lock_guard<std::mutex> hold(g.lock); seats = g.seats; me = g.me; h.room = g.room; for (int i = 0; i < kSeats; ++i) lost[i] = g.speakers[i].lostThere; }
            for (int i = 0; i < kSeats; ++i)
            {
                if (i == me || !seats[size_t(i)].port) continue;
                const bool twice = lost[i] >= 2 && m_hasLast; h.count = twice ? 2 : 1; std::memcpy(all, &h, sizeof h); std::memcpy(all + sizeof h, &piece, sizeof piece); if (twice) std::memcpy(all + sizeof h + sizeof piece, &m_last, sizeof m_last); // where much is lost, each piece goes twice
                sronline::send(seats[size_t(i)], all, sizeof h + size_t(h.count) * sizeof piece);
            }
            m_last = piece; m_hasLast = true;
        }
        void frame(float *x, bool always, bool room, double t)
        {
            // Speak or not: while the key is held (and a moment longer, as the finger is quicker than the word), or when the voice stands out of the room's noise.
            const float loud = loudness(x, kFrame); float top = -100.0f; for (int k = 0; k < 4; ++k) top = std::max(top, loudness(x + 160 * k, 160));
            m_floor = loud < m_floor ? m_floor + (loud - m_floor) * 0.3f : m_floor + 0.06f; m_floor = std::clamp(m_floor, -90.0f, -35.0f);
            const bool voice = top > std::max(-50.0f, m_floor + 12.0f); if (voice) m_loudAt = t; if (g.pressed) m_pressedAt = t;
            const bool open = room && (always ? voice || t - m_loudAt < 0.40 : t - m_pressedAt < 0.22);
            if (voice) { const float want = std::clamp(std::pow(10.0f, (-20.0f - loud) / 20.0f), 0.5f, 8.0f); m_gain += (want - m_gain) * (want < m_gain ? 0.20f : 0.05f); }
            float peak = 0.0f; for (int i = 0; i < kFrame; ++i) peak = std::max(peak, std::fabs(x[i])); if (peak * m_gain > 0.9f) m_gain = 0.9f / peak;
            static thread_local float was = 1.0f; for (int i = 0; i < kFrame; ++i) x[i] *= was + (m_gain - was) * float(i) / kFrame; was = m_gain;
            if (open)
            {
                if (!m_sending) { m_encoder.reset(); m_hasLast = false; if (always && m_hasBefore) { for (int i = 0; i < 160; ++i) m_before[i] *= float(i) / 160; send(m_before, false); } else for (int i = 0; i < 80; ++i) x[i] *= float(i) / 80; if (static int said = 0; ++said <= 40) std::fprintf(stderr, "[voice] I speak at %.3f\n", now()); }
                m_sending = true; send(x, false);
            }
            else if (m_sending) { m_sending = false; for (int i = 0; i < kFrame; ++i) x[i] *= std::max(0.0f, 1.0f - float(i) / 320); send(x, true); m_hasBefore = false; g.speaking = false; return; }
            g.speaking = m_sending; std::memcpy(m_before, x, sizeof m_before); m_hasBefore = true;
        }
    public:
        void run()
        {
            SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_ABOVE_NORMAL);
            if (const wchar_t *const file = _wgetenv(L"SR_FAKEMIC"))
            {
                m_testing = true; if (std::FILE *const f = _wfopen(file, L"rb")) { std::fseek(f, 44, SEEK_SET); int16_t s[1024]; for (size_t n; (n = std::fread(s, 2, 1024, f)) > 0;) for (size_t i = 0; i < n; ++i) m_fake.push_back(float(s[i]) / 32768.0f); std::fclose(f); }
                if (const wchar_t *const to = _wgetenv(L"SR_VOICEREC")) m_record = _wfopen(to, L"wb");
            }
            ma_context_config config = ma_context_config_init(); if (!m_testing) m_ready = ma_context_init(nullptr, 0, &config, &m_context) == MA_SUCCESS; else m_ready = true;
            for (;;)
            {
                srvoice::Choice c; uint32_t room; bool testing; int me; std::array<Address, kSeats> seats;
                { std::unique_lock<std::mutex> hold(g.lock); g.wake.wait_for(hold, std::chrono::milliseconds(m_micOpen || m_testing ? 10 : 60)); c = g.choice; room = g.room; testing = g.testing; me = g.me; seats = g.seats; }
                const double t = now(); if (!m_ready) { g.micState = g.outState = srvoice::State::Missing; continue; }
                if (testing && t - m_looked > 2.5) { m_looked = t; look(); }
                int others = 0; for (int i = 0; i < kSeats; ++i) others += i != me && seats[size_t(i)].port != 0; if (!room) others = 0;
                devices(c, c.on && c.mic != "-" && (testing || others), c.on && others, t); if (m_testing) fakes(t);
                if (m_micOpen && !m_testing) { double came; { std::lock_guard<std::mutex> hold(g.inLock); came = g.cameAt; } if (t - std::max(came, m_openedAt) > 4.0) g.micStopped = true; } // it says nothing at all: it was pulled out
                std::vector<float> in; { std::lock_guard<std::mutex> hold(g.inLock); in.swap(g.in); }
                if (!m_micOpen) { m_sending = false; g.speaking = false; g.level = g.level * 0.8f; }
                else if (!in.empty())
                {
                    const float loud = loudness(in.data(), int(in.size())), bar = std::clamp((loud + 62.0f) / 56.0f, 0.0f, 1.0f); g.level = bar > g.level ? bar : g.level + (bar - g.level) * 0.12f;
                    for (const float x : in) m_cleaner.feed(x, m_clean);
                    while (m_clean.size() >= size_t(kFrame)) { float x[kFrame]; std::copy_n(m_clean.begin(), kFrame, x); m_clean.erase(m_clean.begin(), m_clean.begin() + kFrame); frame(x, c.always, others > 0, t); }
                }
                if (others && c.on && t - m_here > 1.5)
                {
                    m_here = t; Head h; h.room = room; h.flags = uint8_t(c.mic != "-" ? 1 : 0); int lost[kSeats]; { std::lock_guard<std::mutex> hold(g.lock); for (int i = 0; i < kSeats; ++i) lost[i] = int(std::min(100.0f, g.speakers[i].lost)); }
                    for (int i = 0; i < kSeats; ++i) if (i != me && seats[size_t(i)].port) { h.lost = uint8_t(lost[i]); sronline::send(seats[size_t(i)], &h, sizeof h); }
                }
            }
        }
    };
}
namespace srvoice
{
void want(const Choice &choice) { std::lock_guard<std::mutex> hold(g.lock); g.choice = choice; g.volume = std::pow(float(std::clamp(choice.volume, 0, 100)) / 70.0f, 1.6f); }
void tick(uint32_t room, int me, const std::array<Address, 8> &seats, const std::array<float, 8> &gains, bool pressed, bool testing)
{
    if (!room && !testing && !g.running) return;
    bool begin = false; g.pressed = pressed;
    {
        std::lock_guard<std::mutex> hold(g.lock); if (!g.running) begin = g.running = true;
        for (int i = 0; i < kSeats; ++i) { if (room != g.room || !(seats[size_t(i)] == g.seats[size_t(i)])) g.speakers[i] = {}; g.speakers[i].gain = gains[size_t(i)]; }
        g.room = room; g.me = me; g.seats = seats; g.testing = testing;
    }
    if (begin) std::thread([] { static Worker &w = *new Worker; w.run(); }).detach();
}
bool talks(int seat) { std::lock_guard<std::mutex> hold(g.lock); return seat >= 0 && seat < kSeats && g.speakers[seat].gain > 0.0f && now() - g.speakers[seat].loudAt < 0.30; }
bool hasMic(int seat) { std::lock_guard<std::mutex> hold(g.lock); return seat >= 0 && seat < kSeats && g.speakers[seat].mic && now() - g.speakers[seat].seenAt < 6.0; }
bool speaking() { return g.speaking; }
float level() { return g.level; }
std::vector<std::string> mics() { std::lock_guard<std::mutex> hold(g.lock); return g.mics; }
std::vector<std::string> outs() { std::lock_guard<std::mutex> hold(g.lock); return g.outs; }
State mic() { return g.micState; }
State out() { return g.outState; }
void came(const Address &from, const char *data, int size)
{
    Head h; if (size < int(sizeof h)) return; std::memcpy(&h, data, sizeof h); if (h.version != 1) return;
    std::lock_guard<std::mutex> hold(g.lock); if (!g.room || h.room != g.room || !g.choice.on) return;
    for (int i = 0; i < kSeats; ++i)
    {
        if (i == g.me || !(g.seats[size_t(i)] == from)) continue;
        Speaker &s = g.speakers[i]; const double t = now(); s.seenAt = t; s.mic = (h.flags & 1) != 0; if (h.kind == 0) { s.lostThere = h.lost; return; }
        if (h.kind != 1 || h.count < 1 || h.count > 2 || size != int(sizeof h + h.count * sizeof(Coded)) || s.gain <= 0.0f) return;
        for (int k = h.count - 1; k >= 0; --k) { Coded piece; std::memcpy(&piece, data + sizeof h + size_t(k) * sizeof piece, sizeof piece); s.put(uint16_t(h.number - k), piece, k == 0 && (h.flags & 2), t); }
        return;
    }
}
}
