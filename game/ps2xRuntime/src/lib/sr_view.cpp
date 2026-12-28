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
#include <thread>
#include <algorithm>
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
        std::ofstream(srcfg::beside(L"cache/nitidez.txt")) << fineKey(s) << '|' << g_fine.now << '|' << g_most.load() << '|' << today() << '\n';
    }
    void recall(const srcfg::Settings &s)
    {
        std::ifstream file(srcfg::beside(L"cache/nitidez.txt"));
        std::string line, key;
        unsigned samples = 0u, details = 0u;
        long long day = 0;
        if (!s.automatic || std::getenv("SR_FIXED") || std::getenv("SR_AUTOFIRST") || !std::getline(file, line))
            return;
        const size_t bar = line.find('|');
        if (bar == std::string::npos || line.substr(0, bar) != fineKey(s) || std::sscanf(line.c_str() + bar, "|%u|%u|%lld", &samples, &details, &day) != 3 ||
            today() - day > 2 || today() < day || (samples != 1u && samples != 2u && samples != 4u && samples != 8u && samples != 16u) || samples > s.samples || (details != 50u && details != 100u))
            return;
        std::fprintf(stderr, "[auto] as the last time: %u samples, details %u\n", samples, details);
        g_fine.now = samples;
        g_most = details; // (the drawing starts after this and asks for samples())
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
    // hold the game at the monitor's rate. Over the whole screen a picture that comes late is shown at once instead of at the next
    // refresh, or a computer that makes 110 of 120 would fall to 60.
    static void sync(bool wanted)
    {
        using Interval = int(__stdcall *)(int);
        using Names = const char *(__stdcall *)();
        static const auto interval = reinterpret_cast<Interval>(wglGetProcAddress("wglSwapIntervalEXT"));
        static const auto names = reinterpret_cast<Names>(wglGetProcAddress("wglGetExtensionsStringEXT"));
        static const bool late = names && names() && std::strstr(names(), "WGL_EXT_swap_control_tear") != nullptr;
        if (wanted) SetWindowState(FLAG_VSYNC_HINT); else ClearWindowState(FLAG_VSYNC_HINT);
        if (!interval) return;
        const int now = !wanted || srwin::screen() == srwin::Screen::Window ? 0 : late ? -1 : 1;
        static int told = 9;
        const int took = interval(now);
        if (now != told) std::fprintf(stderr, "[screen] waits for the monitor: %s%s\n", now == 0 ? "no" : now < 0 ? "yes, late pictures at once" : "yes", took ? "" : " (refused)");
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
            sync(s.vsync);
        }
        srcfg::windowSize(GetScreenWidth(), GetScreenHeight());
        srwin::follow(s.followScreen ? s.rate : 0u);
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
        sync(s.vsync);
        SetMasterVolume(static_cast<float>(s.volume) / 100.0f);
        if (old && (old->samples != s.samples || old->automatic != s.automatic || old->sharpTextures != s.sharpTextures || old->rate != s.rate || old->detail != s.detail))
        {
            if (srview::samples() != s.samples || old->samples != s.samples || old->sharpTextures != s.sharpTextures)
                srgpu::configure(s.samples, true, s.sharpTextures);
            g_fine = {};
            g_most = 100u;
        }
        if (old && old->replaceTextures != s.replaceTextures)
            srgpu::useTextures(s.replaceTextures);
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
        const srcfg::Settings &s = srcfg::get(); const float W = static_cast<float>(GetScreenWidth()), H = static_cast<float>(GetScreenHeight()), shape = s.shape == srcfg::Shape::Stretch ? W / std::max(1.0f, H) : srcfg::gameAspect();
        r[2] = std::min(W, H * shape); r[3] = std::min(H, W / shape); r[0] = (W - r[2]) * 0.5f; r[1] = (H - r[3]) * 0.5f;
    }

    void draw(const Texture &image, unsigned width, unsigned height)
    {
        const srcfg::Settings &s = srcfg::get();
        const float screenWidth = static_cast<float>(GetScreenWidth()), screenHeight = static_cast<float>(GetScreenHeight());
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

    void photo()
    {
        // Tests: the finished picture, when somebody asks for it by leaving the wanted name in this file (works with the monitor off).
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
