#include "../sr_fall.h"
#include "sr_gpu.h"
#include "../sr_config.h"
#include "../sr_view.h"
#include "runtime/ps2_memory.h"
#include <chrono>
#include <cstdio>
#include <cstdlib>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#endif
#include "../../../../../pgs/srgpu/srgpu.h"

namespace
{
    struct Library
    {
        decltype(&srgpu_start) start;
        decltype(&srgpu_stop) stop;
        decltype(&srgpu_gif) gif;
        decltype(&srgpu_register) reg;
        decltype(&srgpu_vsync) vsync;
        decltype(&srgpu_read_transfer) read;
        decltype(&srgpu_lock_frame) lock;
        decltype(&srgpu_unlock_frame) unlock;
        decltype(&srgpu_stats) stats;
        decltype(&srgpu_configure) configure;
        decltype(&srgpu_use_textures) textures;
        decltype(&srgpu_will_read) willRead;
        decltype(&srgpu_reflect) reflect;
        decltype(&srgpu_buttons) buttons;
        decltype(&srgpu_paint) paint;
        decltype(&srgpu_panel) panel;
        decltype(&srgpu_weather) weather;
        decltype(&srgpu_weather_cover) weatherCover;
        decltype(&srgpu_share) share;
        decltype(&srgpu_shared_handle) handle;
        decltype(&srgpu_doing) doing;
        decltype(&srgpu_notes) notes;
    } g_lib = {};
    bool g_on = false;

    uint32_t number(const char *name, uint32_t other)
    {
        const char *text = std::getenv(name);
        return text ? static_cast<uint32_t>(std::atoi(text)) : other;
    }
    void logLine(const char *text) { std::fputs(text, stderr); }
}

namespace srgpu
{
    bool on() { return g_on; }
    void notes(const char *path) { if (g_on && g_lib.notes) g_lib.notes(path); } // tests

    bool start()
    {
        if (g_on || std::getenv("SR_CPU"))
            return g_on;
        HMODULE module = LoadLibraryW((srcfg::home() / L"srgpu.dll").c_str());
        if (!module)
            return false;
        const auto get = [&](auto &target, const char *name)
        {
            target = reinterpret_cast<std::remove_reference_t<decltype(target)>>(reinterpret_cast<void *>(GetProcAddress(module, name)));
            return target != nullptr;
        };
        if (!get(g_lib.start, "srgpu_start") || !get(g_lib.stop, "srgpu_stop") || !get(g_lib.gif, "srgpu_gif") || !get(g_lib.reg, "srgpu_register") ||
            !get(g_lib.vsync, "srgpu_vsync") || !get(g_lib.read, "srgpu_read_transfer") || !get(g_lib.lock, "srgpu_lock_frame") ||
            !get(g_lib.unlock, "srgpu_unlock_frame") || !get(g_lib.stats, "srgpu_stats") || !get(g_lib.configure, "srgpu_configure") ||
            !get(g_lib.textures, "srgpu_use_textures"))
            return false;
        get(g_lib.willRead, "srgpu_will_read");
        get(g_lib.reflect, "srgpu_reflect");
        get(g_lib.buttons, "srgpu_buttons");
        get(g_lib.paint, "srgpu_paint");
        get(g_lib.panel, "srgpu_panel");
        get(g_lib.weather, "srgpu_weather");
        get(g_lib.weatherCover, "srgpu_weather_cover");
        get(g_lib.share, "srgpu_share");
        get(g_lib.handle, "srgpu_shared_handle");
        get(g_lib.doing, "srgpu_doing");
        get(g_lib.notes, "srgpu_notes");
        SrGpuOptions o = {};
        o.structSize = sizeof(o);
        o.superSampling = number("SR_SS", srview::samples());
        o.highResolution = number("SR_HIGHRES", 1u);
        o.sampledTextures = number("SR_SSTEX", srcfg::get().sharpTextures ? 1u : 0u);
        o.promoteBackbuffer = number("SR_PROMOTE", 0u);
        o.antiBlur = number("SR_ANTIBLUR", 1u);
        o.log = logLine;
        o.textures = srcfg::get().textures.c_str();
        o.textureDump = srcfg::get().textureDump.c_str();
        o.useTextures = (srcfg::get().replaceTextures ? 1u : 0u) | (srcfg::get().lean ? 2u : 0u);
        g_on = g_lib.start(&o) != 0;
        reflect(srcfg::get().reflect);
        return g_on;
    }

    void stop()
    {
        if (g_on)
            g_lib.stop();
        g_on = false;
    }

    void gif(const uint8_t *data, uint32_t bytes) { g_lib.gif(0u, data, bytes); }
    void reg(uint32_t address, uint64_t value) { g_lib.reg(address, value); }

    void vsync(const uint64_t privileged[15], uint32_t field)
    {
        g_lib.vsync(privileged, field);
        static int told = std::getenv("SR_PRIVLOG") ? 900 : 0;
        if (told && --told == 0)
            for (int i = 0; i < 15; ++i)
                std::fprintf(stderr, "[priv] 0x%llxull%s", static_cast<unsigned long long>(privileged[i]), i < 14 ? ", " : "\n");
        static const bool log = std::getenv("PS2X_PERF_LOG") != nullptr;
        static auto last = std::chrono::steady_clock::now();
        static SrGpuStats before = {};
        const auto now = std::chrono::steady_clock::now();
        const double seconds = std::chrono::duration<double>(now - last).count();
        if (log && seconds >= 3.0)
        {
            SrGpuStats s = {};
            g_lib.stats(&s);
            std::fprintf(stderr, "[gpu] frames/s=%.1f stream=%.1f MB/s thread busy=%.0f%% game waited=%.0f%%\n", (s.frames - before.frames) / seconds,
                         (s.gifBytes - before.gifBytes) / seconds / 1e6, (s.busyNanos - before.busyNanos) / seconds / 1e7, (s.producerWaitNanos - before.producerWaitNanos) / seconds / 1e7);
            before = s;
            last = now;
        }
    }

    Load load()
    {
        SrGpuStats s = {};
        if (g_on)
            g_lib.stats(&s);
        return {s.cardUsed, s.cardRoom, s.textureBytes, s.busyNanos, s.producerWaitNanos};
    }

    uint32_t readTransfer(uint8_t *out, uint32_t bytes) { return g_lib.read(out, bytes); }

    void configure(uint32_t samples, bool highResolution, bool sharpTextures)
    {
        if (g_on)
            g_lib.configure(samples, highResolution, sharpTextures);
    }

    void useTextures(bool use, bool small)
    {
        if (g_on)
            g_lib.textures((use ? 1u : 0u) | (small ? 2u : 0u));
    }

    void reflect(uint32_t percent)
    {
        if (g_on && g_lib.reflect)
            g_lib.reflect(percent);
    }
    void paint(const uint64_t *names, uint32_t count, const uint8_t *rgba, uint32_t side, bool dull, uint32_t faces)
    {
        if (g_on && g_lib.paint)
            g_lib.paint(names, count, rgba, side, dull ? 1u : 0u, faces);
    }
    void buttons(const wchar_t *folder)
    {
        if (g_on && g_lib.buttons)
            g_lib.buttons(folder);
    }
    void panel(float squeeze, float shape)
    {
        if (g_on && g_lib.panel)
            g_lib.panel(squeeze, shape);
    }
    void weather(const void *data, uint32_t bytes)
    {
        if (g_on && g_lib.weather)
            srfall::without(srfall::Weather) ? g_lib.weather(nullptr, 0u) : g_lib.weather(data, bytes);
    }
    bool doing(char *text, uint32_t bytes, uint32_t thread) { return g_lib.doing && g_lib.doing(text, bytes, thread) != 0; }
    float weatherCover() { return g_on && g_lib.weatherCover ? g_lib.weatherCover() : 0.0f; }
    void willRead(uint64_t offset, uint32_t bytes)
    {
        if (g_on && g_lib.willRead)
            g_lib.willRead(offset, bytes);
    }
    bool lockFrame(Frame &out)
    {
        SrGpuFrame f = {};
        if (!g_on || !g_lib.lock(&f))
            return false;
        out = {f.pixels, f.width, f.height, f.modeWidth, f.modeHeight, f.id, f.shared, f.sharedBytes};
        return true;
    }
    void unlockFrame() { g_lib.unlock(); }
    bool share(const uint8_t *uuid) { return g_on && g_lib.share && g_lib.handle && g_lib.share(uuid) != 0; }
    void *sharedHandle(uint64_t shared) { return g_on && g_lib.handle ? g_lib.handle(shared) : nullptr; }
}
