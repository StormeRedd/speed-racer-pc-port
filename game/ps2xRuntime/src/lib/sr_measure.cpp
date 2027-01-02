#include "sr_measure.h"
#include "sr_load.h"
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <dxgi.h>
#include <intrin.h>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <string>
#include <thread>
#include <vector>
#include "../../../../pgs/srgpu/srgpu.h"

namespace
{
    using Clock = std::chrono::steady_clock;
    double since(Clock::time_point t) { return std::chrono::duration<double>(Clock::now() - t).count(); }
    std::string g_card;
    void listen(const char *text)
    {
        // "[gpu] drawing on <name>, 8 samples"
        if (const char *at = std::strstr(text, "drawing on "))
            if (const char *end = std::strrchr(text, ','))
                g_card.assign(at + 11, end);
    }

    // The packets of one picture, as the game sends them.
    class Packets
    {
    public:
        std::vector<uint64_t> data;
        void tag(uint64_t loops, uint32_t format, uint32_t count, uint64_t regs) { data.push_back(loops | 0x8000ull | (uint64_t(format) << 58) | (uint64_t(count & 15u) << 60)); data.push_back(regs); }
        void set(std::initializer_list<std::pair<uint32_t, uint64_t>> all)
        {
            tag(all.size(), 0u, 1u, 0xEull);
            for (const auto &one : all) { data.push_back(one.second); data.push_back(one.first); }
        }
        void corner(float s, float t, uint32_t r, uint32_t g, uint32_t b, uint32_t a, float x, float y, uint32_t z, bool draw)
        {
            uint32_t v[12] = {};
            const float q = 1.0f;
            std::memcpy(&v[0], &s, 4); std::memcpy(&v[1], &t, 4); std::memcpy(&v[2], &q, 4);
            v[4] = r; v[5] = g; v[6] = b; v[7] = a;
            v[8] = static_cast<uint32_t>((x + 1728.0f) * 16.0f); v[9] = static_cast<uint32_t>((y + 1824.0f) * 16.0f); v[10] = z; v[11] = draw ? 0u : 0x8000u;
            const size_t at = data.size();
            data.resize(at + 6);
            std::memcpy(&data[at], v, 48);
        }
    };
    constexpr uint64_t kCorner = 0x512ull; // ST, RGBAQ, XYZ2
    constexpr uint32_t kTexture = 0x2800u, kCopy = 0x2300u;
    uint64_t texture(uint32_t base, uint32_t wide, uint32_t w, uint32_t h) { return uint64_t(base) | (uint64_t(wide) << 14) | (uint64_t(w) << 26) | (uint64_t(h) << 30) | (1ull << 34); }

    void begin(Packets &p)
    {
        // A picture of noise with some large forms, 256 x 256.
        p.set({{0x50u, (uint64_t(kTexture) << 32) | (4ull << 48)}, {0x51u, 0ull}, {0x52u, 256ull | (256ull << 32)}, {0x53u, 0ull}});
        p.tag(16384u, 2u, 0u, 0ull);
        uint32_t seed = 7u;
        for (uint32_t i = 0; i < 32768u; ++i)
        {
            uint64_t two = 0;
            for (int k = 0; k < 2; ++k)
            {
                seed = seed * 1664525u + 1013904223u;
                const uint32_t x = (i * 2u + k) & 255u, y = (i * 2u + k) >> 8, c = 90u + ((x / 32u + y / 32u) & 1u) * 70u + ((seed >> 24) & 31u);
                two |= uint64_t(c | ((c * 3u / 4u) << 8) | ((c / 2u) << 16) | 0x80000000u) << (k * 32);
            }
            p.data.push_back(two);
        }
    }

    void picture(Packets &p, uint32_t number)
    {
        const float turn = static_cast<float>(number) * 0.05f;
        const uint64_t frame = 10ull << 16, clear = 6ull;
        p.set({{0x4Cu, frame}, {0x4Eu, 140ull}, {0x18u, (1728ull << 4) | (1824ull << 36)}, {0x40u, (639ull << 16) | (447ull << 48)}, {0x47u, 0x30000ull}, {0x1Au, 1ull}, {0x42u, 0x44ull}, {0x08u, 0ull},
               {0x46u, 1ull}, {0x00u, clear}, {0x01u, 0x3F80000080402010ull}, {0x05u, (1728ull << 4) | (1824ull << 20)}, {0x05u, ((1728ull + 640u) << 4) | ((1824ull + 448u) << 20)},
               {0x47u, 0x50000ull}, {0x14u, 0x60ull}});
        // The road, the walls and the cars: many small corners, each layer nearer than the last; then glass and smoke, larger and seen through.
        for (int layer = 0; layer < 9; ++layer)
        {
            const bool glass = layer >= 3;
            const int across = glass ? 24 : 120, down = glass ? 17 : 84;
            p.set({{0x06u, texture(kTexture, 4u, 8u, 8u)}, {0x00u, 4ull | (1ull << 3) | (1ull << 4) | (glass ? 1ull << 6 : 0ull)}});
            for (int y = 0; y < down; ++y)
            {
                p.tag(static_cast<uint64_t>(across + 1) * 2u, 0u, 3u, kCorner);
                for (int x = 0; x <= across; ++x)
                    for (int k = 0; k < 2; ++k)
                    {
                        const float px = 640.0f * static_cast<float>(x) / static_cast<float>(across), py = 448.0f * static_cast<float>(y + k) / static_cast<float>(down);
                        const float wave = std::sin(px * 0.021f + turn + static_cast<float>(layer)) * 3.0f;
                        p.corner((px + turn * 40.0f) * 0.011f * static_cast<float>(1 + layer), (py + wave) * 0.013f, 100u + static_cast<uint32_t>(x & 31), 128u, 110u, glass ? 48u : 128u, px, std::clamp(py + wave, 0.0f, 448.0f),
                                 100000u * static_cast<uint32_t>(layer + 1) + static_cast<uint32_t>(y * 60 + x), x > 0 || k > 1);
                    }
            }
            if (layer == 2 || layer == 5 || layer == 8) // the effects take the picture made so far, smaller, and lay it over itself
            {
                const uint64_t sprite = 6ull | (1ull << 4);
                const auto whole = [&](float s, float t, float w, float h, uint32_t a) {
                    p.tag(2u, 0u, 3u, kCorner);
                    p.corner(0.0f, 0.0f, 128u, 128u, 128u, a, 0.0f, 0.0f, 4000000u, true);
                    p.corner(s, t, 128u, 128u, 128u, a, w, h, 4000000u, true); };
                p.set({{0x4Cu, uint64_t(kCopy >> 5) | (10ull << 16)}, {0x4Eu, 140ull | (1ull << 32)}, {0x06u, texture(0u, 10u, 10u, 9u)}, {0x00u, sprite}});
                whole(640.0f / 1024.0f, 448.0f / 512.0f, 320.0f, 224.0f, 128u);
                p.set({{0x4Cu, frame}, {0x06u, texture(kCopy, 10u, 10u, 9u)}, {0x00u, sprite | (1ull << 6)}});
                whole(320.0f / 1024.0f, 224.0f / 512.0f, 640.0f, 448.0f, 40u);
                p.set({{0x4Eu, 140ull}});
            }
        }
    }

    // How long one thread takes for a piece of work like the game's: small sums, jumps that depend on them, memory here and there.
    double processor(int rounds = 6)
    {
        std::vector<uint32_t> memory(1u << 20);
        for (uint32_t i = 0; i < memory.size(); ++i)
            memory[i] = i * 2654435761u;
        double best = 1e9;
        volatile uint32_t keep = 0;
        for (int round = 0; round < rounds; ++round)
        {
            const auto t0 = Clock::now();
            uint32_t a = 1u + static_cast<uint32_t>(round), sum = 0u;
            float f = 1.0f;
            for (uint32_t i = 0; i < 4000000u; ++i)
            {
                a = a * 1664525u + 1013904223u;
                const uint32_t v = memory[(a >> 12) & 0xFFFFFu];
                if (v & 64u) sum += v ^ a; else f = f * 0.999f + static_cast<float>(v & 255u);
                memory[(a >> 9) & 0xFFFFFu] = sum;
            }
            keep = sum + static_cast<uint32_t>(f);
            best = std::min(best, since(t0));
        }
        return best * 1000.0;
    }

    // How many times the work of one thread all of them together do, at most eight: the race needs the game, the drawing, the sound and the card's driver at once.
    double together()
    {
        DWORD_PTR mine = 0, all = 0;
        int threads = static_cast<int>(std::thread::hardware_concurrency());
        if (GetProcessAffinityMask(GetCurrentProcess(), &mine, &all)) { threads = 0; for (; mine; mine &= mine - 1) ++threads; }
        const auto work = [](double seconds) { // blocks of small sums that keep the whole core busy
            std::vector<uint32_t> memory(1u << 15);
            for (uint32_t i = 0; i < memory.size(); ++i) memory[i] = i * 2654435761u;
            uint32_t a = 1u, sum = 0u; double done = 0.0; volatile uint32_t keep = 0;
            for (const auto t0 = Clock::now(); since(t0) < seconds; done += 1.0)
                for (uint32_t i = 0; i < 20000u; ++i) { a = a * 1664525u + 1013904223u; const uint32_t v = memory[a >> 17]; if (v & 64u) sum += v ^ a; else sum = (sum << 3) + v; memory[(a >> 9) & 0x7FFFu] = sum; }
            keep = sum;
            return done / seconds; };
        double one = 0.0;
        for (int i = 0; i < 3; ++i) one = std::max(one, work(0.06));
        const int n = std::clamp(threads, 1, 8);
        std::vector<double> each(static_cast<size_t>(n));
        std::vector<std::thread> crew;
        for (double &d : each) crew.emplace_back([&d, &work] { d = work(0.3); });
        double sum = 0.0;
        for (std::thread &t : crew) t.join();
        for (const double d : each) sum += d;
        return sum / std::max(1.0, one);
    }

    std::string name()
    {
        int regs[4] = {};
        char text[49] = {};
        for (int i = 0; i < 3; ++i)
        {
            __cpuid(regs, static_cast<int>(0x80000002u) + i);
            std::memcpy(text + i * 16, regs, 16);
        }
        std::string s = text;
        s.erase(0, std::min(s.find_first_not_of(' '), s.size()));
        while (!s.empty() && s.back() == ' ') s.pop_back();
        return s;
    }
}

namespace srmeasure
{
    namespace
    {
        // The card Windows itself uses, for the computers where Vulkan shows none. Nothing for the picture Windows makes without a driver.
        std::string windowsCard(unsigned &maker)
        {
            std::string found;
            const HMODULE dxgi = LoadLibraryW(L"dxgi.dll");
            const auto create = dxgi ? reinterpret_cast<HRESULT(WINAPI *)(REFIID, void **)>(GetProcAddress(dxgi, "CreateDXGIFactory1")) : nullptr;
            static const GUID kFactory1 = {0x770aae78, 0xf26f, 0x4dba, {0xa8, 0x29, 0x25, 0x3c, 0x83, 0xd1, 0xb3, 0x87}};
            IDXGIFactory1 *factory = nullptr;
            if (!create || FAILED(create(kFactory1, reinterpret_cast<void **>(&factory))))
                return found;
            IDXGIAdapter1 *adapter = nullptr;
            SIZE_T most = 0;
            for (UINT i = 0; factory->EnumAdapters1(i, &adapter) == S_OK; ++i)
            {
                DXGI_ADAPTER_DESC1 d = {};
                adapter->GetDesc1(&d);
                adapter->Release();
                if ((d.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) || d.VendorId == 0x1414u || (!found.empty() && d.DedicatedVideoMemory <= most))
                    continue;
                char named[256] = {};
                WideCharToMultiByte(CP_UTF8, 0, d.Description, -1, named, 255, nullptr, nullptr);
                found = named;
                maker = d.VendorId;
                most = d.DedicatedVideoMemory;
            }
            factory->Release();
            return found;
        }
    }

    int card()
    {
        wchar_t self[1024] = {};
        GetModuleFileNameW(nullptr, self, 1024);
        const std::filesystem::path home = std::filesystem::path(self).parent_path();
        const HMODULE library = LoadLibraryW((home / L"srgpu.dll").c_str());
        const auto start = library ? reinterpret_cast<decltype(&srgpu_start)>(GetProcAddress(library, "srgpu_start")) : nullptr;
        SrGpuOptions o = {};
        o.structSize = sizeof(o);
        o.superSampling = o.highResolution = 1u;
        o.log = listen;
        const bool serves = start && start(&o) != 0;
        unsigned maker = 0;
        const std::string name = windowsCard(maker);
        std::error_code error;
        std::filesystem::create_directories(home / L"cache", error);
        std::FILE *file = _wfopen((home / L"cache" / L"placa.txt").c_str(), L"wb");
        if (!file)
            return 3;
        std::fprintf(file, "serve=%d\nplaca=%s\nfabricante=%s\npronto=1\n", serves ? 1 : 0, serves && !g_card.empty() ? g_card.c_str() : name.c_str(),
                     maker == 0x8086u ? "Intel" : maker == 0x10DEu ? "NVIDIA" : maker == 0x1002u ? "AMD" : "");
        std::fclose(file);
        return serves ? 0 : 4;
    }

    int run()
    {
        wchar_t self[1024] = {};
        GetModuleFileNameW(nullptr, self, 1024);
        const std::filesystem::path home = std::filesystem::path(self).parent_path();
        std::error_code error;
        std::filesystem::create_directories(home / L"cache", error);
        std::FILE *file = _wfopen((home / L"cache" / L"analise.txt").c_str(), L"wb");
        if (!file)
            return 3;
        // First of all: is anything else at work? Then what follows would say less than this computer can do.
        srload::Numbers others = srload::now();
        for (int i = 0; i < 26 && others.processor < 0.0f; ++i) { std::this_thread::sleep_for(std::chrono::milliseconds(100)); others = srload::now(); }
        srload::stop();
        std::fprintf(file, "ocupado=%.0f\nplacaocupada=%.0f\n", std::max(0.0f, others.processor), std::max(0.0f, others.card));
        SetPriorityClass(GetCurrentProcess(), HIGH_PRIORITY_CLASS);
        std::fprintf(file, "processador=%s\nnucleos=%u\ncpu=%.2f\n", name().c_str(), std::thread::hardware_concurrency(), processor());
        std::fprintf(file, "juntos=%.2f\n", together());
        MEMORYSTATUSEX memory = {sizeof(memory)};
        GlobalMemoryStatusEx(&memory);
        std::fprintf(file, "memoria=%llu\nlivre=%llu\n", static_cast<unsigned long long>(memory.ullTotalPhys >> 20), static_cast<unsigned long long>(memory.ullAvailPhys >> 20));
        SYSTEM_POWER_STATUS power = {};
        if (GetSystemPowerStatus(&power))
            std::fprintf(file, "bateria=%d\n", power.ACLineStatus == 0 ? 1 : 0);
        DEVMODEW now = {}, one = {};
        now.dmSize = one.dmSize = sizeof(DEVMODEW);
        if (EnumDisplaySettingsW(nullptr, ENUM_CURRENT_SETTINGS, &now))
        {
            DWORD most = now.dmDisplayFrequency;
            for (DWORD i = 0; EnumDisplaySettingsW(nullptr, i, &one); ++i)
                if (one.dmPelsWidth == now.dmPelsWidth && one.dmPelsHeight == now.dmPelsHeight)
                    most = std::max(most, one.dmDisplayFrequency);
            std::fprintf(file, "tela=%lux%lu\nhz=%lu\nhzmaximo=%lu\n", now.dmPelsWidth, now.dmPelsHeight, now.dmDisplayFrequency, most);
        }
        std::fflush(file);

        const HMODULE library = LoadLibraryW((home / L"srgpu.dll").c_str());
        const auto start = library ? reinterpret_cast<decltype(&srgpu_start)>(GetProcAddress(library, "srgpu_start")) : nullptr;
        const auto gif = library ? reinterpret_cast<decltype(&srgpu_gif)>(GetProcAddress(library, "srgpu_gif")) : nullptr;
        const auto vsync = library ? reinterpret_cast<decltype(&srgpu_vsync)>(GetProcAddress(library, "srgpu_vsync")) : nullptr;
        const auto configure = library ? reinterpret_cast<decltype(&srgpu_configure)>(GetProcAddress(library, "srgpu_configure")) : nullptr;
        SrGpuOptions o = {};
        o.structSize = sizeof(o);
        o.superSampling = 8u;
        o.highResolution = o.sampledTextures = o.antiBlur = 1u;
        o.log = listen;
        if (!start || !gif || !vsync || !configure || !start(&o))
        {
            unsigned maker = 0;
            const std::string named = windowsCard(maker);
            std::fprintf(file, "placa=%s\nfabricante=%s\nerro=placa\npronto=1\n", named.c_str(), maker == 0x8086u ? "Intel" : "");
            std::fclose(file);
            return 4;
        }
        std::fprintf(file, "placa=%s\n", g_card.c_str());
        unsigned long long video = 0;
        if (const HMODULE dxgi = LoadLibraryW(L"dxgi.dll"))
            if (const auto create = reinterpret_cast<HRESULT(WINAPI *)(REFIID, void **)>(GetProcAddress(dxgi, "CreateDXGIFactory1")))
            {
                IDXGIFactory1 *factory = nullptr;
                static const GUID kFactory1 = {0x770aae78, 0xf26f, 0x4dba, {0xa8, 0x29, 0x25, 0x3c, 0x83, 0xd1, 0xb3, 0x87}};
                IDXGIAdapter1 *adapter = nullptr;
                if (SUCCEEDED(create(kFactory1, reinterpret_cast<void **>(&factory))))
                    for (UINT i = 0; factory->EnumAdapters1(i, &adapter) == S_OK; ++i)
                    {
                        DXGI_ADAPTER_DESC1 d = {};
                        adapter->GetDesc1(&d);
                        char named[256] = {};
                        WideCharToMultiByte(CP_UTF8, 0, d.Description, -1, named, 255, nullptr, nullptr);
                        adapter->Release();
                        if (g_card.rfind(named, 0) == 0 || std::string(named).rfind(g_card, 0) == 0)
                        {
                            video = static_cast<unsigned long long>(d.DedicatedVideoMemory >> 20);
                            std::fprintf(file, "video=%llu\n", video);
                            break;
                        }
                    }
            }
        std::fflush(file);

        // What the game itself writes into these registers for its 640 x 448 picture.
        static const uint64_t kShown[15] = {0x8023ull, 0x4100ull, 1ull, 0ull, 0ull, 0ull, 0ull, 0x1400ull, 0x1DE9FF0182227Cull, 0x1400ull, 0x1DE9FF0182227Cull, 0ull, 0ull, 0ull, 0ull};
        std::vector<Packets> pictures(8);
        Packets first;
        begin(first);
        gif(0u, first.data.data(), static_cast<uint32_t>(first.data.size() * 8u));
        for (uint32_t i = 0; i < pictures.size(); ++i)
            picture(pictures[i], i);
        uint32_t number = 0;
        const auto draw = [&](double seconds) {
            const auto t0 = Clock::now();
            uint32_t made = 0;
            double gone = 0.0;
            while ((gone = since(t0)) < seconds || made < 3u)
            {
                const auto &p = pictures[number++ % pictures.size()].data;
                gif(0u, p.data(), static_cast<uint32_t>(p.size() * 8u));
                vsync(kShown, number & 1u);
                ++made;
                if (gone > 4.0) break; // a card this slow has said enough
            }
            return gone * 1000.0 / static_cast<double>(made); };
        draw(0.9); // the card wakes up and gets its programs ready
        // The best of several short looks: other programs, and a card that slows down when it has little to do, only make it longer.
        double best[4] = {1e9, 1e9, 1e9, 1e9};
        for (int round = 0; round < 2; ++round)
            for (int k = 0; k < 4; ++k)
            {
                configure(8u >> k, 1u, 1u);
                draw(0.10);
                for (int look = 0; look < 3; ++look)
                    best[k] = std::min(best[k], draw(0.12));
            }
        for (int k = 0; k < 4; ++k)
            std::fprintf(file, "quadro%u=%.2f\n", 8u >> k, best[k]);
        std::fflush(file);
        if (video >= 5500ull && best[0] < 14.0) // only a card that could ever use it
        {
            double most = 1e9;
            configure(16u, 1u, 1u);
            draw(0.15);
            for (int look = 0; look < 4; ++look) most = std::min(most, draw(0.12));
            std::fprintf(file, "quadro16=%.2f\n", most);
        }
        std::fprintf(file, "pronto=1\n");
        std::fclose(file);
        return 0;
    }
}
#endif
