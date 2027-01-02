#include "sr_view.h"
#include "sr_lobby.h"
#include "raylib.h"
#include "rlgl.h"
#include "gs/sr_gpu.h"
#include "sr_config.h"
#include "sr_window.h"
#include "sr_meter.h"
#include "sr_post.h"
#include "sr_zone.h"
#include "sr_pads.h"
#include "sr_weather.h"
#include "sr_online.h"
#include <vector>
#include <sstream>
#include <thread>
#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>

bool srRacing(); // speed_racer.cpp
int srPlayers();
float srSpeed();
extern std::atomic<uint32_t> g_shows;
uint32_t srRaces(); // speed_racer.cpp

// The graphics card's picture stays there when OpenGL can open what Vulkan made (GL_EXT_memory_object_win32): a copy inside
// the card instead of two trips through the computer's memory for every picture.
extern "C" __declspec(dllimport) void *__stdcall wglGetProcAddress(const char *name);
extern "C" { __declspec(dllimport) void __stdcall glGenTextures(int, unsigned *); __declspec(dllimport) void __stdcall glDeleteTextures(int, const unsigned *); __declspec(dllimport) void __stdcall glBindTexture(unsigned, unsigned); __declspec(dllimport) void __stdcall glTexImage2D(unsigned, int, int, int, int, int, unsigned, unsigned, const void *); __declspec(dllimport) void __stdcall glTexParameteri(unsigned, unsigned, int); __declspec(dllimport) void __stdcall glCopyTexSubImage2D(unsigned, int, int, int, int, int, int, int); __declspec(dllimport) void __stdcall glGetTexImage(unsigned, int, unsigned, unsigned, void *); __declspec(dllimport) void __stdcall glPixelStorei(unsigned, int); } // (tests: the watcher)
extern "C" __declspec(dllimport) int __stdcall CloseHandle(void *handle);
extern "C" __declspec(dllimport) void __stdcall glTexSubImage2D(unsigned, int, int, int, int, int, unsigned, unsigned, const void *);
extern "C" __declspec(dllimport) void __stdcall glBindTexture(unsigned, unsigned);
extern "C" __declspec(dllimport) unsigned __stdcall glGetError(void);
extern "C" __declspec(dllimport) const unsigned char *__stdcall glGetString(unsigned);
namespace
{
    struct Sharing
    {
        void (__stdcall *createMemory)(int, unsigned *) = nullptr;
        void (__stdcall *deleteMemory)(int, const unsigned *) = nullptr;
        void (__stdcall *memoryParameter)(unsigned, unsigned, const int *) = nullptr;
        void (__stdcall *importMemory)(unsigned, unsigned long long, unsigned, void *) = nullptr;
        void (__stdcall *getUuid)(unsigned, unsigned, unsigned char *) = nullptr;
        void (__stdcall *genBuffers)(int, unsigned *) = nullptr;
        void (__stdcall *deleteBuffers)(int, const unsigned *) = nullptr;
        void (__stdcall *bindBuffer)(unsigned, unsigned) = nullptr;
        void (__stdcall *bufferMemory)(unsigned, ptrdiff_t, unsigned, unsigned long long) = nullptr;
        struct Place { uint64_t number = 0; unsigned memory = 0, buffer = 0; } places[8];
        unsigned next = 0;
        bool on = false;

        template <typename T> bool get(T &f, const char *name) { f = reinterpret_cast<T>(wglGetProcAddress(name)); return f != nullptr; }

        void start()
        {
            unsigned char uuid[16] = {};
            static const bool off = std::getenv("SR_NOSHARE") != nullptr; // to compare
            on = !off && get(createMemory, "glCreateMemoryObjectsEXT") && get(deleteMemory, "glDeleteMemoryObjectsEXT") && get(memoryParameter, "glMemoryObjectParameterivEXT") &&
                 get(importMemory, "glImportMemoryWin32HandleEXT") && get(getUuid, "glGetUnsignedBytei_vEXT") && get(genBuffers, "glGenBuffers") && get(deleteBuffers, "glDeleteBuffers") &&
                 get(bindBuffer, "glBindBuffer") && get(bufferMemory, "glBufferStorageMemEXT");
            if (on)
            {
                while (glGetError()) {}
                getUuid(0x9597, 0, uuid); // GL_DEVICE_UUID_EXT
                on = glGetError() == 0 && srgpu::share(uuid);
            }
        }

        void drop(Place &p)
        {
            if (p.buffer)
                deleteBuffers(1, &p.buffer);
            if (p.memory)
                deleteMemory(1, &p.memory);
            p = {};
        }

        void stop()
        {
            for (Place &p : places)
                drop(p);
        }

        unsigned find(const srgpu::Frame &frame)
        {
            for (const Place &p : places)
                if (p.number == frame.shared)
                    return p.buffer;
            void *handle = srgpu::sharedHandle(frame.shared);
            if (!handle)
                return 0;
            Place &p = places[next];
            next = (next + 1) % 8;
            drop(p);
            while (glGetError()) {}
            createMemory(1, &p.memory);
            const int dedicated = 1;
            memoryParameter(p.memory, 0x9581, &dedicated); // GL_DEDICATED_MEMORY_OBJECT_EXT
            importMemory(p.memory, frame.sharedBytes, 0x9587, handle); // GL_HANDLE_TYPE_OPAQUE_WIN32_EXT
            genBuffers(1, &p.buffer);
            bindBuffer(0x88EC, p.buffer); // GL_PIXEL_UNPACK_BUFFER
            bufferMemory(0x88EC, static_cast<ptrdiff_t>(frame.sharedBytes), p.memory, 0);
            bindBuffer(0x88EC, 0);
            CloseHandle(handle);
            if (glGetError() != 0)
            {
                drop(p);
                return 0;
            }
            p.number = frame.shared;
            return p.buffer;
        }
    } g_sharing;
}

namespace
{
    using Clock = std::chrono::steady_clock;
    const srcfg::Settings *g_applied = nullptr;
}

// The game keeps the shape its camera has now (width / height) while it changes the zoom. What it reads
// back is what was given here the time before, so the console's own shape has to be remembered.
float srWideAspect(float now)
{
    static float own = 1.0f, given[4] = {};
    static int next = 0;
    bool ours = false;
    for (const float g : given)
        ours = ours || std::fabs(g - now) < 1e-4f * g;
    if (!ours)
        own = now;
    const float shape = own * srcfg::gameAspect() / (4.0f / 3.0f);
    if (given[(next + 3) & 3] != shape)
    {
        std::fprintf(stderr, "[view] camera shape %.4f, console %.4f, given %.4f\n", now, own, shape);
        given[next] = shape;
        next = (next + 1) & 3;
    }
    return shape;
}

namespace
{
    // The finest drawing the computer can keep at the chosen rate, also when a fineness was chosen by hand: what was chosen is the most
    // it draws. It only looks at races, where the rate matters, and goes back up when drawing less was no help (the graphics card was
    // not what held it).
    struct Fine
    {
        uint32_t now = 0u, before = 0u, shows = 0u;
        int slow = 0, windows = 0;
        float rateBefore = 0.0f, least = 0.0f, after = 0.0f;
        bool settled = false, kept = false, spared = false; // spared: the last step took the details of the track away, not the fineness
        Clock::time_point since{};
        uint32_t seen = 0u, crawled = 0u; // crawled: the race in which the last resort was tried
        int crawls = 0;
        uint32_t most = 0u;               // the details before the last resort; 0: this is no last resort
        float longest = 0.0f;             // between two pictures of this window
        Clock::time_point shown{};
    } g_fine;
    std::atomic<uint32_t> g_most{100u}; // how much of the details the computer can keep
    std::atomic<uint32_t> g_lighter{0u}; // the far scenery in simpler shapes

    // What the computer could keep is written down for two days: the next times the game begins with it, instead of finding it out
    // again in the first race (slower pictures for some seconds, then a small jump when the drawing changes).
    std::string fineKey(const srcfg::Settings &s)
    {
        const unsigned char *card = glGetString(0x1F01); // GL_RENDERER
        std::string key = card ? reinterpret_cast<const char *>(card) : "?";
        std::replace(key.begin(), key.end(), '|', ' ');
        return key + " " + std::to_string(s.rate) + " " + std::to_string(s.detail) + " " + std::to_string(s.reflect) + " " + std::to_string(s.automatic ? 0u : s.samples) + " " + std::to_string(s.first) + " 25"; // (25: what was found before that version may come from the stop at the start)
    }
    long long today() { return std::chrono::duration_cast<std::chrono::hours>(std::chrono::system_clock::now().time_since_epoch()).count() / 24; }
    void remember(const srcfg::Settings &s)
    {
        std::error_code error;
        std::filesystem::create_directories(srcfg::beside(L"cache"), error);
        std::ofstream(srcfg::beside(L"cache/nitidez.txt")) << fineKey(s) << '|' << g_fine.now << '|' << g_most.load() << '|' << today() << '|' << g_lighter.load() << '\n';
    }
    void recall(const srcfg::Settings &s)
    {
        std::ifstream file(srcfg::beside(L"cache/nitidez.txt"));
        std::string line, key;
        unsigned samples = 0u, details = 0u, far_ = 0u;
        long long day = 0;
        if (!s.automatic || std::getenv("SR_FIXED") || std::getenv("SR_AUTOFIRST") || !std::getline(file, line))
            return;
        const size_t bar = line.find('|');
        if (bar == std::string::npos || line.substr(0, bar) != fineKey(s) || std::sscanf(line.c_str() + bar, "|%u|%u|%lld|%u", &samples, &details, &day, &far_) < 3 ||
            today() - day > 2 || today() < day || (samples != 1u && samples != 2u && samples != 4u && samples != 8u && samples != 16u) || samples > s.samples || (details != 50u && details != 100u))
            return;
        std::fprintf(stderr, "[auto] as the last time: %u samples, details %u\n", samples, details);
        g_fine.now = samples;
        g_most = details; // (the drawing starts after this and asks for samples())
        g_lighter = std::min(far_, 2u);
    }

    // A race far below what was asked for leaves its reasons in the log: the card's memory, this computer, or the window.
    void tellSlow(float rate, float longest)
    {
        static Clock::time_point last{};
        static srgpu::Load before{};
        static uint64_t cpuBefore = 0, allBefore = 0, idleBefore = 0;
        static int times = 0;
        const auto now = Clock::now();
        const double seconds = std::chrono::duration<double>(now - last).count();
        const srgpu::Load load = srgpu::load();
        const srwin::Work work = srwin::work();
        if (seconds < 30.0 && times < 60) // (the first time there is nothing to compare with)
        {
            if (seconds < 8.0)
                return;
            ++times;
            std::fprintf(stderr, "[slow] %.1f pictures/s, longest %.0f ms, %u samples, details %u; card %llu of %llu MB, new textures %llu MB; drawing busy %.0f%%, game waited for it %.0f%%, game uses %.1f cores, whole PC %.0f%%, free memory %llu MB%s\n",
                         rate, longest * 1000.0f, g_fine.now, g_most.load(), static_cast<unsigned long long>(load.cardUsed >> 20), static_cast<unsigned long long>(load.cardRoom >> 20), static_cast<unsigned long long>(load.textures >> 20),
                         (load.busy - before.busy) / seconds / 1e7, (load.waited - before.waited) / seconds / 1e7, (work.mine - cpuBefore) / seconds / 1e7,
                         100.0 - 100.0 * static_cast<double>(work.idle - idleBefore) / std::max<double>(1.0, static_cast<double>(work.all - allBefore)), static_cast<unsigned long long>(work.freeMemory >> 20), work.hidden ? ", window minimised" : work.behind ? ", another window in front" : "");
        }
        last = now; before = load; cpuBefore = work.mine; allBefore = work.all; idleBefore = work.idle;
    }

    void keepRate(const srcfg::Settings &s, bool race)
    {
        Fine &f = g_fine;
        const auto now = Clock::now();
        static const bool fixed = std::getenv("SR_FIXED") != nullptr; // tests: whatever was chosen, as slow as it is
        // The race has to run: while it loads, waits for the others and counts 3, 2, 1 the pictures say nothing about the drawing.
        static Clock::time_point runs{}; static unsigned of = 0u;
        if (!race || of != srRaces() || (sronline::on() && !sronline::begun())) { runs = now; of = srRaces(); }
        const bool early = std::chrono::duration<float>(now - runs).count() < 7.0f;
        if (fixed || f.settled || !race || early || srcfg::paused() || !srgpu::on())
        {
            f.since = {};
            f.slow = f.crawls = 0;
            return;
        }
        if (f.now == 0u)
            f.now = s.samples;
        const uint32_t shows = g_shows.load();
        if (shows != f.seen || f.since == Clock::time_point{})
        {
            f.longest = f.since == Clock::time_point{} ? 0.0f : std::max(f.longest, std::chrono::duration<float>(now - f.shown).count());
            f.shown = now;
            f.seen = shows;
        }
        if (f.since == Clock::time_point{})
        {
            f.since = now;
            f.shows = shows;
            return;
        }
        const float seconds = std::chrono::duration<float>(now - f.since).count();
        if (seconds < 1.2f)
            return;
        const uint32_t made = shows - f.shows;
        const float rate = static_cast<float>(made) / seconds, wanted = static_cast<float>(s.rate), longest = f.longest;
        f.shows = shows;
        f.since = now;
        f.longest = 0.0f;
        if (seconds > 2.4f || made < 3u) // stopped or loading: says nothing about the drawing
        {
            f.crawls = 0;
            return;
        }
        // One stop among even pictures, as when the race begins or something is read: a lighter picture would not help.
        if (longest > 0.12f && static_cast<float>(made - 1u) / std::max(0.05f, seconds - longest) > 1.25f * rate)
        {
            f.slow = 0;
            return;
        }
        if (rate < 0.7f * wanted)
            tellSlow(rate, longest);
        if (!s.automatic) // chosen by the person: it stays as it is, race after race, however heavy it is
            return;
        // It crawls: all that can go goes at once, and comes back when that was not it.
        if (f.before == 0u && rate < 12.0f)
        {
            if (++f.crawls < 2 || f.crawled == srRaces() || (f.now <= 1u && g_most <= 50u))
                return;
            f.crawls = 0; f.crawled = srRaces();
            f.rateBefore = rate; f.before = f.now; f.windows = 0; f.after = 0.0f; f.spared = false;
            f.now = 1u; f.most = g_most; g_most = 50u;
            std::fprintf(stderr, "[auto] only %.0f pictures/s: 1 sample, details of the track off\n", rate);
            srgpu::configure(f.now, true, s.sharpTextures);
            return;
        }
        f.crawls = 0;
        if (f.before != 0u) // how it went with less; the first window still has the change in it
        {
            if (++f.windows < 3)
            {
                f.after = std::max(f.after, f.windows == 2 ? rate : 0.0f);
                return;
            }
            f.after = std::max(f.after, rate);
            const bool helped = f.after > f.rateBefore * (f.most ? 1.4f : 1.05f);
            std::fprintf(stderr, "[auto] %u samples, details %u: %.0f pictures/s, before %.0f, %s\n", f.now, g_most.load(), f.after, f.rateBefore, helped ? "stays" : "back up");
            if (!helped && f.spared)
                g_most = 100u, f.kept = true; // the details were not it: the fineness may still be
            else if (!helped)
            {
                f.now = f.before;
                f.settled = f.most == 0u;
                if (f.most)
                    g_most = f.most;
                srgpu::configure(f.now, true, s.sharpTextures);
                // The card was not it: then it is the processor, which makes the list of what has to be drawn. What is far away in simpler shapes, first a little, then more.
                if (const uint32_t l = g_lighter.load(); l < 2u) { g_lighter = l + 1u; f.settled = false; std::fprintf(stderr, "[auto] the processor holds it back: far scenery simpler, step %u\n", l + 1u); }
            }
            f.before = 0u; f.spared = false; f.slow = 0;
            if (!f.most) // (a crawl is of this moment: the next time the game begins as before)
                remember(s);
            f.most = 0u;
            return;
        }
        f.slow = rate < 0.93f * wanted ? f.slow + 1 : 0;
        f.least = f.slow == 1 ? rate : std::max(f.least, rate);
        if (f.slow < 2)
            return;
        f.slow = 0;
        f.rateBefore = f.least;
        f.windows = 0;
        f.after = 0.0f;
        const float short_ = f.least / wanted;
        if (f.now <= 4u && !f.kept && g_most == 100u && s.detail >= 100u && short_ > 0.78f) // the track without its details before a coarser picture
        {
            g_most = 50u; f.before = f.now; f.spared = true;
            std::fprintf(stderr, "[auto] %.0f pictures/s: details of the track off\n", f.least);
            return;
        }
        // Below two samples the picture is that of the old console: only when it would not even make 60 otherwise.
        const uint32_t floor_ = f.least < 57.0f ? 1u : 2u;
        if (f.now <= floor_)
        {
            f.settled = f.now == 1u; // with two it goes on looking: a heavier race may still need the last step
            return;
        }
        f.before = f.now;
        f.now = std::max(floor_, short_ < 0.45f ? f.now / 4u : short_ < 0.62f && f.now > 4u ? f.now / 4u : f.now / 2u);
        std::fprintf(stderr, "[auto] %.0f pictures/s: %u samples\n", f.least, f.now);
        srgpu::configure(f.now, true, s.sharpTextures);
    }
}

namespace srview
{
    uint32_t samples() { return g_fine.now ? g_fine.now : srcfg::get().samples; }
    uint32_t details() { return g_most.load(std::memory_order_relaxed); }
    uint32_t lighter()
    {
        static const char *t = std::getenv("SR_LIGHTER"); if (t) return uint32_t(std::atoi(t)); // tests
        if (srcfg::get().lean) return 2u; // far scenery in its simplest shapes: the processor makes the list of what is drawn
        return srcfg::get().automatic ? g_lighter.load(std::memory_order_relaxed) : 0u;
    }
    void start()
    {
        srwin::attach(GetWindowHandle());
        const srcfg::Settings &s = srcfg::get();
        srwin::place(s.shape == srcfg::Shape::Wide || s.shape == srcfg::Shape::Fill ? 16.0f / 9.0f : 4.0f / 3.0f);
        PollInputEvents();
        srpost::start();
        settings();
    }

    static std::string g_buttonsShown;
    // The buttons shown are those of what the player is using now. The launcher may have fixed them.
    static void buttons()
    {
        const srcfg::Settings &s = srcfg::get();
        bool key = false;
        static const bool testing = std::getenv("SR_FAKEPADS") != nullptr;
        const bool focused = testing || IsWindowFocused();
        for (int k = KEY_SPACE; focused && k <= KEY_KP_EQUAL && !key; ++k)
            key = (k <= KEY_GRAVE || k >= KEY_ESCAPE) && k != KEY_F1 && k != KEY_PRINT_SCREEN && k != KEY_LEFT_ALT && IsKeyPressed(k);
        static const bool alone = std::getenv("SR_NOPADS") != nullptr;
        srpads::Device device = alone ? srpads::Device::Keyboard : srpads::device(focused, key);
        // Two at once would change the pictures with every press: in their race they stay player 1's.
        if (srPlayers() >= 2 && srRacing())
            device = srpads::kind(srpads::owned(0));
        static const char *const kNames[] = {"teclado", "playstation", "xbox"};
        std::string kind = s.icons == "auto" ? kNames[static_cast<int>(device)] : s.icons;
        if (!s.modern && s.icons == "auto")
            kind = "original";
        std::string &shown = g_buttonsShown;
        static int renewed = 0; // the names on the keys may have been written again
        static const srcfg::Settings *read = nullptr;
        if (read && read != &s && kind == "teclado" && std::memcmp(read->keys, s.keys, sizeof(s.keys)) != 0)
        {
            ++renewed;
            shown.clear();
        }
        read = &s;
        if (kind == shown || !srgpu::on())
            return;
        shown = kind;
        std::fprintf(stderr, "[buttons] %s\n", kind.c_str());
        if (kind == "original")
            return srgpu::buttons(nullptr);
        std::wstring folder = (srcfg::home() / L"moderno" / L"botoes" / (kind == "teclado" ? "teclado-pronto" : kind)).wstring();
        if (kind == "teclado" && renewed)
            folder += L"|" + std::to_wstring(renewed);
        srgpu::buttons(folder.c_str());
    }

    // Waiting for the monitor. In a window Windows itself puts the pictures together and nothing can tear: waiting there would only
    // hold the game at the monitor's rate. Over the whole screen with V-Sync it is the same now (srwin::together), and a picture waits
    // for the refresh as long as the computer keeps up. One that does not would lose a quarter of its pictures by waiting for the next
    // refresh every time: it shows them as they come. (Until 3.1.2 a late one went straight to the monitor: with 33 pictures a second
    // all of them are late, and the screen was torn all the time though V-Sync was on.)
    static void sync(bool wanted)
    {
        using Interval = int(__stdcall *)(int);
        using Names = const char *(__stdcall *)();
        static const auto interval = reinterpret_cast<Interval>(wglGetProcAddress("wglSwapIntervalEXT"));
        static const auto names = reinterpret_cast<Names>(wglGetProcAddress("wglGetExtensionsStringEXT"));
        static const bool late = names && names() && std::strstr(names(), "WGL_EXT_swap_control_tear") != nullptr;
        static const int test = std::getenv("SR_SYNC") ? std::atoi(std::getenv("SR_SYNC")) : 99; // tests: -1 as until 3.1.2, 0 never; 1, 2, 3 also in a window, 3 with 180 Hz as if it had 60
        static const bool strict = std::getenv("SR_SYNCHARD") != nullptr; // tests: waits also when it does not keep up
        static bool was = false, keeps = true;
        static int told = 9, pictures = 0, bad = 0, good = 0, patience = 6;
        static auto since = Clock::now();
        const bool whole = srwin::screen() != srwin::Screen::Window;
        if (wanted != was)
        {
            was = wanted;
            if (wanted) SetWindowState(FLAG_VSYNC_HINT); else ClearWindowState(FLAG_VSYNC_HINT);
            told = 9; // (raylib sets its own)
        }
        srwin::together(wanted && test != -1);
        if (!interval) return;
        // Does it keep up? Looked at twice a second; each time waiting turned out to be too much it is tried again later than before.
        ++pictures;
        const float passed = std::chrono::duration<float>(Clock::now() - since).count();
        if (passed > 0.5f)
        {
            const float rate = static_cast<float>(pictures) / passed, most = static_cast<float>(srwin::refresh()) / static_cast<float>(test > 0 && test < 9 ? test : 1);
            const float goal = srcfg::get().rate ? std::min(most, static_cast<float>(srcfg::get().rate)) : most;
            bad = rate < goal * 0.93f ? bad + 1 : 0;
            good = rate > goal * 0.985f ? good + 1 : 0;
            pictures = 0;
            since = Clock::now();
            if (keeps && bad >= 2) { keeps = false; good = 0; }
            else if (!keeps && good >= patience) { keeps = true; bad = 0; patience = std::min(patience * 2, 60); }
        }
        const int wait = strict || keeps ? 1 : 0;
        const int now = test != 99 ? (test < 0 ? (late ? -1 : 1) : test * wait) : !wanted || !whole ? 0 : wait;
        if (now == told) return;
        const int took = interval(now);
        std::fprintf(stderr, "[screen] waits for the monitor: %s%s\n", now == 0 ? (wanted && whole ? "no, it does not keep up" : "no") : now < 0 ? "yes, late pictures at once" : "yes", took ? "" : " (refused)");
        told = now;
    }

    void settings()
    {
        buttons();
        // The launcher says when it wrote the file; without it the time of the file tells.
        static auto looked = Clock::now();
        static std::filesystem::file_time_type written = {};
        const auto now = Clock::now();
        bool again = srwin::takeReload();
        if (now - looked > std::chrono::milliseconds(700))
        {
            looked = now;
            std::error_code error;
            const auto time = std::filesystem::last_write_time(srcfg::home() / "config.ini", error);
            if (!error && time != written)
            {
                again = again || written != std::filesystem::file_time_type{};
                written = time;
            }
        }
        if (again)
            srcfg::load();
        static bool toggled = false; // changed with Alt+Enter: stays until the file says something else
        const srcfg::Settings &s = srcfg::get();
        const auto wanted = static_cast<srwin::Screen>(s.screen);
        const auto cursor = [] {
            if (srwin::screen() == srwin::Screen::Window)
                ShowCursor();
            else
                HideCursor();
        };
        if (srwin::takeToggle())
        {
            // Between the window and the way of filling the screen that was chosen.
            srwin::screen(srwin::screen() != srwin::Screen::Window ? srwin::Screen::Window : wanted != srwin::Screen::Window ? wanted : srwin::Screen::Full);
            cursor();
            toggled = true;
        }
        sync(srcfg::get().vsync);
        srcfg::windowSize(GetScreenWidth(), srwin::height(GetScreenHeight()));
        srwin::follow(s.followScreen ? std::max(s.rate, 60u) : 0u);
        static bool asked = false;
        if (!asked && srgpu::on())
        {
            asked = true;
            g_sharing.start();
        }
        {
            static float given = 0.0f;
            const float made = srcfg::wideLayout() ? 16.0f / 9.0f : 4.0f / 3.0f, panel = std::min(1.0f, made / srcfg::gameAspect());
            if (srgpu::on() && std::fabs(panel - given) > 1e-4f)
                srgpu::panel(given = panel, made * 448.0f / 640.0f);
        }
        if (&s == g_applied)
            return;
        const srcfg::Settings *old = g_applied;
        g_applied = &s;
        if (!old || old->screen != s.screen || !toggled)
        {
            srwin::screen(wanted);
            toggled = false;
        }
        SetMasterVolume(static_cast<float>(s.volume) / 100.0f);
        if (old && (old->samples != s.samples || old->automatic != s.automatic || old->sharpTextures != s.sharpTextures || old->rate != s.rate || old->detail != s.detail))
        {
            if (srview::samples() != s.samples || old->samples != s.samples || old->sharpTextures != s.sharpTextures)
                srgpu::configure(s.samples, true, s.sharpTextures);
            g_fine = {};
            g_most = 100u;
        }
        if (old && (old->replaceTextures != s.replaceTextures || (old->lean != 0u) != (s.lean != 0u)))
            srgpu::useTextures(s.replaceTextures, s.lean != 0u);
        if (old && old->reflect != s.reflect)
            srgpu::reflect(s.reflect);
        if (!old)
            recall(s);
        cursor();
    }

    void counted() { srmeter::counted(); }

    bool take(Texture &into, const srgpu::Frame &frame)
    {
        const unsigned buffer = g_sharing.find(frame);
        if (!buffer)
        {
            srgpu::share(nullptr);
            return false;
        }
        static const bool falls = std::getenv("SR_TESTFALL") && std::strcmp(std::getenv("SR_TESTFALL"), "opengl") == 0; // tests: the driver of OpenGL falls
        if (falls && frame.id > 12)
            glTexSubImage2D(0x0DE1, 0, 0, 0, 64, 64, 0x1908, 0x1401, reinterpret_cast<const void *>(0x10));
        rlDrawRenderBatchActive();
        g_sharing.bindBuffer(0x88EC, buffer);
        glBindTexture(0x0DE1, into.id);
        glTexSubImage2D(0x0DE1, 0, 0, 0, static_cast<int>(frame.width), static_cast<int>(frame.height), 0x1908, 0x1401, nullptr); // RGBA, bytes
        glBindTexture(0x0DE1, 0);
        g_sharing.bindBuffer(0x88EC, 0);
        return true;
    }

    void where(float (&r)[4])
    {
        const srcfg::Settings &s = srcfg::get(); const float W = static_cast<float>(GetScreenWidth()), H = static_cast<float>(srwin::height(GetScreenHeight())), shape = s.shape == srcfg::Shape::Stretch ? W / std::max(1.0f, H) : srcfg::gameAspect();
        r[2] = std::min(W, H * shape); r[3] = std::min(H, W / shape); r[0] = (W - r[2]) * 0.5f; r[1] = (H - r[3]) * 0.5f;
    }

    void draw(const Texture &image, unsigned width, unsigned height)
    {
        const srcfg::Settings &s = srcfg::get();
        const float screenWidth = static_cast<float>(GetScreenWidth()), screenHeight = static_cast<float>(srwin::height(GetScreenHeight()));
        const float shape = s.shape == srcfg::Shape::Stretch ? screenWidth / std::max(1.0f, screenHeight) : srcfg::gameAspect();
        const float w = std::min(screenWidth, screenHeight * shape), h = std::min(screenHeight, screenWidth / shape);
        const Rectangle from{0.0f, 0.0f, static_cast<float>(width), static_cast<float>(height)};
        srpost::shake(0.0f, 0.0f, 0.0f);
        if (const float hit = srRacing() ? std::max(srweather::jolt(), srzone::jolt()) : 0.0f; hit > 0.02f)
        {
            // A blow is felt: the picture gives way for a moment, never more than a hundredth of its height, and is only cut at its edges.
            const float t = static_cast<float>(std::fmod(GetTime(), 100.0)), most = 0.0075f * hit * hit;
            const float x = most * (std::sin(t * 83.0f) * 0.7f + std::sin(t * 131.0f + 1.7f) * 0.3f), y = most * (std::sin(t * 97.0f + 0.6f) * 0.7f + std::sin(t * 149.0f) * 0.3f);
            srpost::shake(most, x, y);
        }
        const Rectangle to{(screenWidth - w) * 0.5f, (screenHeight - h) * 0.5f, w, h};
        // Beyond "low", the picture is also enlarged along its outlines. Smoothing goes with it.
        const bool race = srRacing();
        {
            // The car alone reaches 60 to 80 metres a second, with the boost 85 to 118.
            static float flow = 0.0f;
            static const float forced = std::getenv("SR_WIND") ? static_cast<float>(std::atof(std::getenv("SR_WIND"))) : -1.0f; // tests
            const float v = forced >= 0.0f ? forced : srSpeed(), x = std::clamp((v - 62.0f) / 38.0f, 0.0f, 1.0f);
            static const bool told = std::getenv("SR_PACE") != nullptr;
            static int each = 0;
            if (told && race && ++each % 30 == 0)
                std::fprintf(stderr, "[wind] speed=%.1f strength=%.2f\n", v, x);
            flow = std::fmod(flow + GetFrameTime() * (0.35f + v * 0.011f), 1000.0f);
            srpost::speed(race || forced >= 0.0f ? x * (0.55f + 0.45f * x) * static_cast<float>(s.speed) / 100.0f : 0.0f, flow, w / h < 1.5f ? -w / h : w / h);
        }
        keepRate(s, race);
        srpost::draw(image, from, to, s.smooth, static_cast<float>(s.sharpen) / 100.0f, s.smooth >= 2, static_cast<float>(s.light) / 100.0f, race);
        if (s.fps && !srlobby::masks())
            srmeter::draw(s.fps);
    }

    // Tests: SR_WATCH=name looks at every picture of the race: what is there for a moment only, and then as it was before, is a fault. It keeps the picture before, the fault and the one after.
    void watch()
    {
        static const char *const name = std::getenv("SR_WATCH"); if (!name || !srRacing()) return;
        constexpr int kKept = 16, kLevel = 3, kX = 15, kY = 8; using Mip = void(__stdcall *)(unsigned); static const Mip mip = reinterpret_cast<Mip>(wglGetProcAddress("glGenerateMipmap")); if (!mip) return;
        static unsigned tex[kKept] = {}; static int w = 0, h = 0; static uint64_t n = 0; static std::array<std::array<std::array<float, 3>, kX * kY>, kKept> mean{}; static double last = 0.0; static int found = 0; static std::vector<uint8_t> small;
        rlDrawRenderBatchActive(); const int nw = GetRenderWidth(), nh = GetRenderHeight(); if (nw < 64 || nh < 64) return;
        if (nw != w || nh != h) { if (tex[0]) glDeleteTextures(kKept, tex); glGenTextures(kKept, tex); w = nw; h = nh; n = 0; for (unsigned t : tex) { glBindTexture(0x0DE1, t); glTexImage2D(0x0DE1, 0, 0x8051, w, h, 0, 0x1907, 0x1401, nullptr); glTexParameteri(0x0DE1, 0x2801, 0x2703); } }
        const int at = int(n % kKept); glBindTexture(0x0DE1, tex[at]); glCopyTexSubImage2D(0x0DE1, 0, 0, 0, 0, 0, w, h); mip(0x0DE1);
        const int sw = std::max(1, w >> kLevel), sh = std::max(1, h >> kLevel); small.resize(size_t(sw) * sh * 3); glPixelStorei(0x0D05, 1); glGetTexImage(0x0DE1, kLevel, 0x1907, 0x1401, small.data()); glBindTexture(0x0DE1, 0);
        auto &m = mean[size_t(at)]; for (auto &b : m) b = {}; std::array<int, kX * kY> many{};
        for (int y = 0; y < sh; ++y) for (int x = 0; x < sw; ++x) { const size_t b = size_t(y * kY / sh * kX + x * kX / sw); const uint8_t *const p = &small[(size_t(y) * sw + x) * 3]; for (int k = 0; k < 3; ++k) m[b][size_t(k)] += p[k]; ++many[b]; }
        for (size_t b = 0; b < m.size(); ++b) for (float &v : m[b]) v /= float(std::max(1, many[b]));
        const auto far = [&](size_t b, uint64_t i, uint64_t j) { float most = 0.0f; for (size_t k = 0; k < 3; ++k) most = std::max(most, std::fabs(mean[size_t(i % kKept)][b][k] - mean[size_t(j % kKept)][b][k])); return most; };
        static const float much = std::getenv("SR_WATCHMUCH") ? float(std::atof(std::getenv("SR_WATCHMUCH"))) : 34.0f; static const int least = std::getenv("SR_WATCHLEAST") ? std::atoi(std::getenv("SR_WATCHLEAST")) : 5;
        if (n > 12 && GetTime() - last > 0.6 && found < 80)
            for (uint64_t k = 1; k <= 8; ++k)
            {
                const uint64_t before = n - k - 1; int count = 0;
                for (size_t b = 0; b < m.size(); ++b) { float off = 1e9f; for (uint64_t i = before + 1; i < n; ++i) off = std::min({off, far(b, i, before), far(b, i, n)}); count += off > much && far(b, n, before) < off * 0.45f && far(b, before, before - 1) < off * 0.6f; /* (also while everything goes by) */  }
                if (count < least) continue;
                last = GetTime(); const int id = found++; const float clock = srweather::raceClock(); std::fprintf(stderr, "[watch] %d: %d of %d parts for %d pictures at %.2f s\n", id, count, kX * kY, int(k), clock);
                srgpu::notes((std::string(name) + "_" + std::to_string(id) + "_desenhos.txt").c_str()); const uint64_t which[3] = {before, before + 1, n}; std::vector<Image> all;
                for (uint64_t i : which) { Image one = GenImageColor(w, h, BLACK); ImageFormat(&one, PIXELFORMAT_UNCOMPRESSED_R8G8B8); glBindTexture(0x0DE1, tex[i % kKept]); glGetTexImage(0x0DE1, 0, 0x1907, 0x1401, one.data); all.push_back(one); } glBindTexture(0x0DE1, 0);
                std::thread([all, id, clock, count, k] { for (size_t i = 0; i < all.size(); ++i) { Image one = all[i]; ImageFlipVertical(&one); ExportImage(one, (std::string(name) + "_" + std::to_string(id) + "_" + std::string(1, char('a' + i)) + "_" + std::to_string(int(clock * 10.0f)) + "_" + std::to_string(count) + "x" + std::to_string(k) + ".png").c_str()); UnloadImage(one); } }).detach(); break;
            }
        glPixelStorei(0x0D05, 4); ++n;
    }

    void photo()
    {
        watch();
        // Tests: the finished picture, when somebody asks for it by leaving the wanted name in this file (works with the monitor off).
        // Tests: SR_BURST="name,pictures,second,second..": so many pictures, one right after the other, at those seconds of the race: does anything flicker?
        if (static const char *const burst = std::getenv("SR_BURST"); burst)
        {
            static std::string name; static std::vector<double> when; static int many = 0, taken = 0; static size_t at = 0; static double began = -1.0; static std::vector<Image> kept;
            if (name.empty()) { std::stringstream in(burst); std::string one; std::getline(in, name, ','); std::getline(in, one, ','); many = std::atoi(one.c_str()); while (std::getline(in, one, ',')) when.push_back(std::atof(one.c_str())); }
            if (srRacing() && began < 0.0) began = GetTime();
            if (began >= 0.0 && at < when.size() && (taken > 0 || srweather::raceClock() >= when[at]))
            {
                rlDrawRenderBatchActive(); kept.push_back(LoadImageFromScreen()); { float p[9] = {}; srweather::lookNow(p); std::fprintf(stderr, "[burst] %zu %d from %.3f %.3f %.3f look %.5f %.5f %.5f up %.5f %.5f %.5f\n", at, taken, p[0], p[1], p[2], p[3], p[4], p[5], p[6], p[7], p[8]); }
                if (++taken >= many)
                {
                    std::thread([all = std::move(kept), n = at] { for (size_t i = 0; i < all.size(); ++i) { ExportImage(all[i], (name + "_" + std::to_string(n) + "_" + std::to_string(i) + ".bmp").c_str()); UnloadImage(all[i]); } std::fprintf(stderr, "[burst] %zu written\n", n); }).detach();
                    kept.clear(); taken = 0; ++at;
                }
            }
        }
        static std::atomic<bool> saving{false};
        if (static const char *const ask = std::getenv("SR_SHOTASK"); ask && !saving)
            if (std::FILE *f = std::fopen(ask, "rb"))
            {
                char name[512] = {};
                const size_t n = std::fread(name, 1, sizeof name - 1, f);
                std::fclose(f);
                if (n > 4)
                {
                    rlDrawRenderBatchActive();
                    Image all = LoadImageFromScreen();
                    saving = true;
                    std::thread([all, path = std::string(name)] { ExportImage(all, path.c_str()); UnloadImage(all); std::remove(ask); saving = false; }).detach(); // the race goes on
                }
            }
    }

    void stop()
    {
        srwin::follow(0u);
        srmeter::stop();
        srpost::stop();
        g_sharing.stop();
    }
}
const char *srButtonKind() { return srview::g_buttonsShown.empty() ? "teclado" : srview::g_buttonsShown.c_str(); }
