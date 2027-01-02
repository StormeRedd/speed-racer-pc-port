#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <tlhelp32.h>
#include <intrin.h>
#include <io.h>
#include "sr_fall.h"
#include "sr_config.h"
#include "sr_online.h"
#include "sr_mods.h"
#include "gs/sr_gpu.h"
#include <algorithm>
#include <atomic>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <map>
#include <string>
#include <thread>

namespace
{
    constexpr int kScheme = 3; // one more when what is left out by now is worth trying again
    std::atomic<bool> g_on{false}, g_early{true}, g_fell{false};
    std::atomic<unsigned> g_pictures{0u};
    std::atomic<ULONGLONG> g_beat{0u}; // the last sign of life of the game itself; the window goes on without it
    unsigned g_off = 0u;
    unsigned g_guess = 0u;   // of these nobody knows whether they were to blame: after a good opening they are tried again, once
    unsigned g_tried = 0u;   // these have been tried again; when it falls once more they stay out
    unsigned g_sure = 0u;    // these were named by the fall itself, or it went on falling without everything else
    int g_times = 0;
    ULONGLONG g_since = 0u;
    wchar_t g_file[1024] = {};

    HANDLE out()
    {
        const intptr_t h = _get_osfhandle(_fileno(stderr));
        return h == -1 || h == -2 ? INVALID_HANDLE_VALUE : reinterpret_cast<HANDLE>(h);
    }
    // Straight to the file: whoever fell may be holding the lock of stderr.
    void say(const char *format, ...)
    {
        char text[600];
        va_list va;
        va_start(va, format);
        int n = std::vsnprintf(text, sizeof(text), format, va);
        va_end(va);
        n = std::min<int>(n, sizeof(text) - 1);
        DWORD done = 0;
        if (n > 0 && out() != INVALID_HANDLE_VALUE)
            WriteFile(out(), text, static_cast<DWORD>(n), &done, nullptr);
    }

    int g_good = 0, g_wait = 4; // how often it opened well without the parts left out, and after how many times they are tried again
    char g_version[24] = "?"; // of the game, as it was sent out
    void write(const char *state, const char *why)
    {
        char text[760];
        const int n = std::snprintf(text, sizeof(text), "versao=%s\r\nesquema=%d\r\ndesligado=%u\r\nsuspeita=%u\r\ntentado=%u\r\ncerteza=%u\r\nbons=%d\r\nespera=%d\r\nestado=%s\r\nvezes=%d\r\ncedo=%d\r\nmotivo=%s\r\n", g_version, kScheme, g_off, g_guess, g_tried, g_sure, g_good, g_wait, state, g_times, g_early.load() ? 1 : 0, why);
        const HANDLE f = CreateFileW(g_file, GENERIC_WRITE, FILE_SHARE_READ, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (f == INVALID_HANDLE_VALUE)
            return;
        DWORD done = 0;
        WriteFile(f, text, static_cast<DWORD>(std::min<int>(n, sizeof(text) - 1)), &done, nullptr);
        CloseHandle(f);
    }

    // "driver.dll+0x1234"
    void place(DWORD64 at, char *text, size_t bytes)
    {
        HMODULE module = nullptr;
        char name[MAX_PATH] = "?";
        if (at && GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, reinterpret_cast<const char *>(at), &module) && module)
        {
            char path[MAX_PATH] = {};
            GetModuleFileNameA(module, path, MAX_PATH - 1);
            const char *last = std::strrchr(path, '\\');
            std::snprintf(name, sizeof(name), "%s", last ? last + 1 : path);
        }
        std::snprintf(text, bytes, "%s+0x%llx", name, static_cast<unsigned long long>(at - reinterpret_cast<DWORD64>(module)));
    }

    bool step(CONTEXT &c)
    {
        __try
        {
            DWORD64 base = 0, frame = 0;
            void *data = nullptr;
            RUNTIME_FUNCTION *const f = c.Rip ? RtlLookupFunctionEntry(c.Rip, &base, nullptr) : nullptr;
            if (f)
                RtlVirtualUnwind(UNW_FLAG_NHANDLER, base, c.Rip, f, &c, &data, &frame, nullptr);
            else
            {
                c.Rip = *reinterpret_cast<const DWORD64 *>(c.Rsp);
                c.Rsp += 8;
            }
            return c.Rip != 0;
        }
        __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
    }

    int walk(CONTEXT c, DWORD64 *places, int most)
    {
        int n = 0;
        for (places[n++] = c.Rip; n < most && step(c);)
            places[n++] = c.Rip;
        return n;
    }

    void list(const DWORD64 *places, int n)
    {
        char one[200];
        for (int i = 0; i < n; ++i)
        {
            place(places[i], one, sizeof(one));
            say("[fall]   %s\r\n", one);
        }
    }

    LONG WINAPI fell(EXCEPTION_POINTERS *e)
    {
        if (g_fell.exchange(true))
            return EXCEPTION_CONTINUE_SEARCH;
        const DWORD code = e->ExceptionRecord->ExceptionCode, me = GetCurrentThreadId();
        char at[200], doing[400] = {}, why[660];
        place(reinterpret_cast<DWORD64>(e->ExceptionRecord->ExceptionAddress), at, sizeof(at));
        const bool preparing = srgpu::doing(doing, sizeof(doing), me);
        std::snprintf(why, sizeof(why), "%08lX %s%s%s", code, at, preparing ? " preparando " : "", preparing ? doing : "");
        if (g_on) // falling while it closes is no reason to open it another way
            write("caiu", why);
        say("[fall] the game fell %.1f s after it began, %u pictures shown: %s\r\n", (GetTickCount64() - g_since) / 1000.0, g_pictures.load(), why);
        if (code == EXCEPTION_ACCESS_VIOLATION && e->ExceptionRecord->NumberParameters >= 2)
            say("[fall] %s 0x%llx\r\n", e->ExceptionRecord->ExceptionInformation[0] == 1 ? "writing at" : e->ExceptionRecord->ExceptionInformation[0] == 8 ? "running at" : "reading at", static_cast<unsigned long long>(e->ExceptionRecord->ExceptionInformation[1]));
        if (srgpu::doing(doing, sizeof(doing), 0))
            say("[fall] being prepared by the card just now: %s\r\n", doing);
        DWORD64 places[40];
        list(places, walk(*e->ContextRecord, places, 40));
        say("[fall] end\r\n");
        return EXCEPTION_CONTINUE_SEARCH; // Windows writes it down too
    }

    // The game stopped without falling: where every thread is.
    void everybody()
    {
        const HANDLE all = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
        if (all == INVALID_HANDLE_VALUE)
            return;
        THREADENTRY32 t = {sizeof(t)};
        for (BOOL more = Thread32First(all, &t); more; more = Thread32Next(all, &t))
        {
            if (t.th32OwnerProcessID != GetCurrentProcessId() || t.th32ThreadID == GetCurrentThreadId())
                continue;
            const HANDLE h = OpenThread(THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT | THREAD_QUERY_INFORMATION, FALSE, t.th32ThreadID);
            if (!h)
                continue;
            CONTEXT c = {};
            c.ContextFlags = CONTEXT_FULL;
            DWORD64 places[14];
            int n = 0;
            if (SuspendThread(h) != static_cast<DWORD>(-1))
            {
                if (GetThreadContext(h, &c))
                    n = walk(c, places, 14);
                ResumeThread(h);
            }
            CloseHandle(h);
            say("[fall] thread %lu\r\n", t.th32ThreadID);
            list(places, n);
        }
        CloseHandle(all);
    }

    void watch()
    {
        unsigned before = ~0u;
        for (int still = 0; g_on && g_early; Sleep(1000))
        {
            const unsigned now = g_pictures.load();
            still = now == before && !srcfg::paused() ? still + 1 : 0; // (the settings hold the game)
            before = now;
            if (now >= 600u && GetTickCount64() - g_since > 20000u)
            {
                g_early = false;
                g_times = 0;
                if (!g_fell)
                    write("bem", "");
                break;
            }
            if (still == 15)
            {
                char doing[400];
                say("[fall] no new picture for 15 s, %u shown so far\r\n", now);
                if (srgpu::doing(doing, sizeof(doing), 0))
                    say("[fall] being prepared by the card just now: %s\r\n", doing);
                everybody();
                say("[fall] end\r\n");
            }
        }
        // It opened well. A game that stops in the middle of a race leaves its window alive and says nothing: this does.
        bool stands = false;
        for (int told = 0; g_on; Sleep(1000))
        {
            const float still = srfall::still();
            if (srcfg::paused())
                g_beat = GetTickCount64();
            else if (!stands && still > 12.0f && told < 4)
            {
                stands = true;
                ++told;
                char doing[400];
                say("[fall] the game stands still: no new picture for %.0f s, %u shown so far\r\n", still, g_pictures.load());
                if (srgpu::doing(doing, sizeof(doing), 0))
                    say("[fall] being prepared by the card just now: %s\r\n", doing);
                everybody();
                say("[fall] end\r\n");
            }
            else if (stands && still < 2.0f)
            {
                stands = false;
                say("[fall] it goes on\r\n");
            }
        }
    }

    bool has(const std::string &text, const char *part) { return text.find(part) != std::string::npos; }

    // Which part to leave out, from what was written when it fell.
    unsigned suspect(const std::string &why, bool early)
    {
        std::string w = why;
        std::transform(w.begin(), w.end(), w.begin(), [](unsigned char c) { return static_cast<char>(c >= 'A' && c <= 'Z' ? c + 32 : c); });
        unsigned part = 0u;
        if (has(w, "preparando"))
            part = has(w, "wshade") || has(w, "wspace") || has(w, "wread") || has(w, "wwrite") || has(w, "drops") ? unsigned(srfall::Weather) : unsigned(srfall::Prepare);
        else if (has(w, "atio6axx") || has(w, "atig6pxx") || has(w, "atioglxx") || has(w, "opengl32") || has(w, "nvoglv64") || has(w, "icd64"))
            part = srfall::Share;
        g_sure |= part & srfall::Weather;
        if (early && (part == 0u || (g_off & part) == part))
        {
            if ((g_off & 15u) == 15u) g_sure |= srfall::Weather;
            // One step after the other. The weather is the last of all: without it one drives in another race than the others.
            const unsigned guess = (g_off & 3u) != 3u ? 3u : (g_off & 7u) != 7u ? 7u : 15u;
            g_guess |= guess & ~(g_off | part | g_tried); // (without the first two nobody sees a difference, but a seventh of the pictures is gone)
            part |= guess;
        }
        return part;
    }
}

namespace srfall
{
    bool without(Part part)
    {
        // In space the same program draws the sky and the light of the place: without it one drove before a black nothing. There it stays, unless it is surely what the driver falls with.
        if (part == Weather && !(g_sure & Weather))
            if (const int track = srmods::track(); track >= 7 && track <= 10) return false;
        return (g_off & part) != 0u;
    }

    void again() { if (g_on) SetUnhandledExceptionFilter(fell); }

    void start()
    {
        g_since = GetTickCount64();
        ULONG room = 65536u;
        SetThreadStackGuarantee(&room);
        std::error_code error;
        std::filesystem::create_directories(srcfg::beside(L"cache"), error);
        const wchar_t *const own = _wgetenv(L"SR_FALLFILE"); // tests: many copies at once
        const std::filesystem::path file = own ? std::filesystem::path(own) : srcfg::beside(L"cache/abertura.txt");
        std::wcsncpy(g_file, file.c_str(), 1023);
        std::map<std::string, std::string> last;
        {
            std::ifstream f(file);
            for (std::string line; std::getline(f, line);)
                if (const size_t equal = line.find('='); equal != std::string::npos)
                {
                    while (!line.empty() && line.back() == '\r')
                        line.pop_back();
                    last[line.substr(0, equal)] = line.substr(equal + 1u);
                }
        }
        std::string version = "?";
        {
            std::ifstream f(srcfg::beside(L"atualizar.txt"));
            for (std::string line; std::getline(f, line);)
                if (line.rfind("Versao = ", 0) == 0)
                    version = line.substr(9, line.find('\r') == std::string::npos ? std::string::npos : line.find('\r') - 9);
        }
        std::snprintf(g_version, sizeof(g_version), "%s", version.c_str());
        // Another version: what the one before found out about this computer may be just what was mended. A part that had been switched off after a fall, and a quality chosen
        // for slower drawing, would otherwise stay and hide the correction.
        const bool other = last["versao"] != version && !last["esquema"].empty();
        if (other)
        {
            std::fprintf(stderr, "[safe] another version than the last time (%s, now %s): everything is tried again\n", last["versao"].empty() ? "older" : last["versao"].c_str(), version.c_str());
            last["esquema"].clear();
            // Only what can be found out again: nobody's settings, saves or photo are in there.
            for (const wchar_t *const old : {L"cache/nitidez.txt", L"cache/placa.bin", L"cache/placa.txt", L"cache/analise.txt"})
                std::filesystem::remove(srcfg::beside(old), error);
        }
        if (std::atoi(last["esquema"].c_str()) == 1) // of the versions before: the textures and the weather were given up too soon, and for good
            g_guess = g_off = static_cast<unsigned>(std::atoi(last["desligado"].c_str())) & 3u;
        if (std::atoi(last["esquema"].c_str()) == kScheme)
        {
            g_off = static_cast<unsigned>(std::atoi(last["desligado"].c_str())) & 15u;
            g_guess = static_cast<unsigned>(std::atoi(last["suspeita"].c_str())) & g_off;
            g_tried = static_cast<unsigned>(std::atoi(last["tentado"].c_str())) & 15u;
            g_sure = static_cast<unsigned>(std::atoi(last["certeza"].c_str())) & g_off;
            const std::string &state = last["estado"];
            g_good = std::max(0, std::atoi(last["bons"].c_str())); g_wait = std::clamp(std::atoi(last["espera"].c_str()), 4, 64);
            const unsigned before = g_off;
            g_times = std::atoi(last["vezes"].c_str());
            if (state == "caiu")
                g_off |= suspect(last["motivo"], last["cedo"] != "0");
            else if (state == "abrindo" && ++g_times >= 2) // ended twice in a row while opening, and nobody knows why: a frozen game that had to be stopped
                g_off |= suspect("", true), g_times = 0;
            else if (state != "abrindo")
            {
                g_times = 0;
                if (g_guess) { g_off &= ~g_guess; g_tried |= g_guess; g_guess = 0u; std::fprintf(stderr, "[safe] it opened well: what was only suspected is tried again\n"); }
                // Nothing is given up for good: a game that somebody stopped twice while it was opening stayed without its weather and its new textures forever. A computer that really falls with them is asked ever less often.
                else if (g_off && ++g_good >= g_wait) { std::fprintf(stderr, "[safe] it opened well %d times: everything is tried again\n", g_good); g_off = g_sure = 0u; g_good = 0; g_wait = std::min(g_wait * 2, 64); }
            }
            if (g_off & ~before) g_good = 0;
        }
        g_on = true;
        SetUnhandledExceptionFilter(fell);
        write("abrindo", "");
        int regs[4] = {};
        char cpu[64] = {};
        for (int i = 0; i < 3; ++i)
        {
            __cpuid(regs, static_cast<int>(0x80000002u) + i);
            std::memcpy(cpu + i * 16, regs, 16);
        }
        for (size_t n = std::strlen(cpu); n && cpu[n - 1] == ' ';)
            cpu[--n] = 0;
        MEMORYSTATUSEX memory = {sizeof(memory)};
        GlobalMemoryStatusEx(&memory);
        std::fprintf(stderr, "[pc] version %s, %s, %llu MB\n", version.c_str(), cpu, static_cast<unsigned long long>(memory.ullTotalPhys >> 20));
        if (!last["motivo"].empty())
            std::fprintf(stderr, "[safe] the last time it fell: %s\n", last["motivo"].c_str());
        if (g_off)
            std::fprintf(stderr, "[safe] opening without:%s%s%s%s\n", g_off & Share ? " the picture staying on the card;" : "", g_off & Prepare ? " preparing ahead;" : "", g_off & Textures ? " new textures;" : "", g_off & Weather ? " weather;" : "");
        if (g_off & Share)
            _wputenv_s(L"SR_NOSHARE", L"1");
        if (g_off & Prepare)
            _wputenv_s(L"PGS_SKIP_COMPILATION_TASKS", L"1");
        if (g_off & g_sure & Weather)
            _wputenv_s(L"SR_NOWEATHER", L"1");
        std::thread(watch).detach();
    }

    void picture()
    {
        const unsigned now = g_pictures.fetch_add(1u, std::memory_order_relaxed);
        g_beat.store(GetTickCount64(), std::memory_order_relaxed);
        static const char *const test = std::getenv("SR_TESTFALL"); // tests: falls, freezes or gives up on purpose
        if (!test || now < 40u)
            return;
        if (std::strcmp(test, "window") == 0)
            *static_cast<volatile int *>(nullptr) = 1;
        if (std::strcmp(test, "freeze") == 0)
            Sleep(INFINITE);
        if (std::strcmp(test, "race") == 0 && sronline::since() > 6.0) // in the middle of a race with others
            Sleep(INFINITE);
        if (std::strcmp(test, "fast") == 0)
            __fastfail(7);
    }

    void alive() { g_beat.store(GetTickCount64(), std::memory_order_relaxed); }
    float still()
    {
        const ULONGLONG last = g_beat.load(std::memory_order_relaxed), now = GetTickCount64();
        return !g_on || !last || srcfg::paused() || now <= last ? 0.0f : static_cast<float>(now - last) / 1000.0f;
    }
    void leaving()
    {
        if (!g_on.exchange(false) || g_fell)
            return;
        g_times = 0;
        write(g_early ? "fechou" : "bem", "");
    }
}

// Tests: which function of the game writes a place of its memory (the processor's own watch, on this thread).
namespace
{
    LONG CALLBACK wrote(EXCEPTION_POINTERS *e)
    {
        static int kinds = 0; static uintptr_t seen[24] = {};
        if (e->ExceptionRecord->ExceptionCode == 0xE0535257u)
        {
            e->ContextRecord->ContextFlags |= CONTEXT_DEBUG_REGISTERS;
            e->ContextRecord->Dr0 = e->ExceptionRecord->ExceptionInformation[0]; e->ContextRecord->Dr7 = 0x000D0001u; e->ContextRecord->Dr6 = 0;
            return EXCEPTION_CONTINUE_EXECUTION;
        }
        if (e->ExceptionRecord->ExceptionCode != EXCEPTION_SINGLE_STEP || !(e->ContextRecord->Dr6 & 1u)) return EXCEPTION_CONTINUE_SEARCH;
        e->ContextRecord->Dr6 = 0;
        const uintptr_t at = e->ContextRecord->Rip, base = reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
        bool known = false; for (int i = 0; i < kinds; ++i) known = known || seen[i] == at;
        if (!known && kinds < 24)
        {
            seen[kinds++] = at; void *up[16] = {}; const int n = RtlCaptureStackBackTrace(0, 16, up, nullptr);
            std::fprintf(stderr, "[wrote] %llx from", static_cast<unsigned long long>(at - base + 0x140000000ull));
            for (int i = 0; i < n; ++i) std::fprintf(stderr, " %llx", static_cast<unsigned long long>(reinterpret_cast<uintptr_t>(up[i]) - base + 0x140000000ull));
            std::fprintf(stderr, "\n");
        }
        return EXCEPTION_CONTINUE_EXECUTION;
    }
}
void srWhoWrites(const void *at)
{
    static const bool once = AddVectoredExceptionHandler(1, wrote) != nullptr; (void)once;
    const ULONG_PTR a[1] = {reinterpret_cast<ULONG_PTR>(at)};
    RaiseException(0xE0535257u, 0, 1, a);
}
