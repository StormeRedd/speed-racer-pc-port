#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cwchar>
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <mmsystem.h>
#include <tlhelp32.h>
#pragma comment(lib, "winmm.lib")
#include "sr_window.h"
#include "sr_config.h"
#include <algorithm>
#include <atomic>

namespace
{
    HWND g_window = nullptr;
    WNDPROC g_before = nullptr;
    std::atomic<bool> g_reload{false}, g_toggle{false};
    srwin::Screen g_screen = srwin::Screen::Window;
    RECT g_rect = {};
    LONG_PTR g_style = 0;
    bool g_maximized = false;

    // The launcher opens its F1 window over the game, and Windows its own for pictures and recordings: that is not leaving it.
    bool ours(DWORD thread)
    {
        static const DWORD parent = [] {
            DWORD found = 0;
            const HANDLE all = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
            if (all == INVALID_HANDLE_VALUE)
                return found;
            PROCESSENTRY32W one = {sizeof(one)};
            for (BOOL more = Process32FirstW(all, &one); more; more = Process32NextW(all, &one))
                if (one.th32ProcessID == GetCurrentProcessId())
                    found = one.th32ParentProcessID;
            CloseHandle(all);
            return found;
        }();
        const HANDLE other = OpenThread(THREAD_QUERY_LIMITED_INFORMATION, FALSE, thread);
        const DWORD process = other ? GetProcessIdOfThread(other) : 0;
        if (other)
            CloseHandle(other);
        if (process == 0)
            return false;
        if (process == parent || process == GetCurrentProcessId())
            return true;
        wchar_t path[MAX_PATH * 2] = L"";
        DWORD size = MAX_PATH * 2;
        if (const HANDLE program = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, process))
        {
            if (!QueryFullProcessImageNameW(program, 0, path, &size))
                path[0] = 0;
            CloseHandle(program);
        }
        const wchar_t *slash = std::wcsrchr(path, L'\\'), *name = slash ? slash + 1 : path;
        for (const wchar_t *tool : {L"SnippingTool.exe", L"ScreenClippingHost.exe", L"ScreenSketch.exe", L"GameBar.exe"})
            if (_wcsicmp(name, tool) == 0)
                return true;
        return false;
    }

    LRESULT CALLBACK procedure(HWND h, UINT m, WPARAM w, LPARAM l)
    {
        if (m == srwin::kMessage)
        {
            if (w == 2)
                g_reload = true;
            else
                srcfg::pause(w == 1);
            return 1;
        }
        if (m == WM_ACTIVATEAPP && g_screen == srwin::Screen::Full)
        {
            if (w)
                SetWindowPos(h, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
            else if (!ours(static_cast<DWORD>(l)))
            {
                SetWindowPos(h, HWND_NOTOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
                PostMessageW(h, WM_SYSCOMMAND, SC_MINIMIZE, 0);
            }
        }
        if (m == WM_EXITSIZEMOVE)
        {
            // Tests that are watched: remember where it was put.
            RECT r = {};
            const char *shown = std::getenv("SR_SHOW");
            if (shown && std::strlen(shown) > 2 && GetWindowRect(h, &r))
                if (FILE *left = std::fopen(shown, "w"))
                {
                    std::fprintf(left, "%ld %ld\n", r.left, r.top);
                    std::fclose(left);
                }
        }
        const bool again = (l & 0x40000000) != 0;
        if ((m == WM_SYSKEYDOWN && w == VK_RETURN) || (m == WM_KEYDOWN && w == VK_F11))
        {
            if (!again)
                g_toggle = true;
            return 0; // Enter must not reach the game as Start
        }
        if (m == WM_SYSCHAR && w == VK_RETURN)
            return 0; // no beep
        // SR_PACE=1: which message of Windows held the picture up.
        static const bool told = std::getenv("SR_PACE") != nullptr;
        if (!told)
            return CallWindowProcW(g_before, h, m, w, l);
        const ULONGLONG began = GetTickCount64();
        const LRESULT answer = CallWindowProcW(g_before, h, m, w, l);
        if (const ULONGLONG took = GetTickCount64() - began; took > 30u)
            std::fprintf(stderr, "[held] message %04X (%llX) took %llu ms\n", m, static_cast<unsigned long long>(w), took);
        return answer;
    }

    bool g_together = false; // one line more than the monitor
    int g_high = 0;          // the monitor's height

    RECT monitor(bool work)
    {
        MONITORINFO info = {sizeof(info)};
        GetMonitorInfoW(MonitorFromWindow(g_window, MONITOR_DEFAULTTONEAREST), &info);
        return work ? info.rcWork : info.rcMonitor;
    }
}

namespace srwin
{
    void precise()
    {
        timeBeginPeriod(1);
        PROCESS_POWER_THROTTLING_STATE state = {};
        state.Version = PROCESS_POWER_THROTTLING_CURRENT_VERSION;
        state.ControlMask = PROCESS_POWER_THROTTLING_EXECUTION_SPEED | 0x4; // 4: ignore the timer resolution asked for
        SetProcessInformation(GetCurrentProcess(), ProcessPowerThrottling, &state, sizeof(state));
        SetPriorityClass(GetCurrentProcess(), ABOVE_NORMAL_PRIORITY_CLASS);
    }

    void attach(void *window)
    {
        g_window = static_cast<HWND>(window);
        if (!g_window)
            return;
        g_before = reinterpret_cast<WNDPROC>(SetWindowLongPtrW(g_window, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(procedure)));
    }

    void place(float shape)
    {
        if (!g_window)
            return;
        const RECT area = monitor(true);
        if (const char *tested = std::getenv("SR_WINDOW")) // tests: the shape of another monitor, "2.39", or its size, "3440x1440", behind the other windows
        {
            // Nobody takes it for the game: it says so and never takes the keyboard or the clicks.
            SetWindowTextW(g_window, L"Speed Racer - TESTE, fecha sozinho");
            // SR_SHOW=file: a window that whoever watches can drag, size and minimise; it opens again where it was left.
            const char *shown = std::getenv("SR_SHOW");
            SetWindowLongPtrW(g_window, GWL_EXSTYLE, GetWindowLongPtrW(g_window, GWL_EXSTYLE) | WS_EX_NOACTIVATE | (shown ? WS_EX_APPWINDOW : WS_EX_TRANSPARENT | WS_EX_LAYERED));
            if (!shown)
                SetLayeredWindowAttributes(g_window, 0, 255, LWA_ALPHA);
            if (const char *by = std::strchr(tested, 'x'))
            {
                RECT r = {0, 0, std::atoi(tested), std::atoi(by + 1)};
                AdjustWindowRectEx(&r, static_cast<DWORD>(GetWindowLongPtrW(g_window, GWL_STYLE)), FALSE, 0);
                const int w = r.right - r.left, h = r.bottom - r.top;
                if (!shown)
                    SetWindowPos(g_window, HWND_BOTTOM, area.right - 2, area.top, w, h, SWP_NOACTIVATE | SWP_NOSENDCHANGING);
                else
                {
                    int x = area.right - w, y = area.bottom - h;
                    if (FILE *left = std::fopen(shown, "r"))
                    {
                        int a = 0, b = 0;
                        const bool read = std::fscanf(left, "%d %d", &a, &b) == 2;
                        std::fclose(left);
                        const RECT title = {a + 60, b, a + w - 60, b + 30};
                        if (read && MonitorFromRect(&title, MONITOR_DEFAULTTONULL))
                            x = a, y = b;
                    }
                    SetWindowPos(g_window, HWND_TOPMOST, x, y, w, h, SWP_NOACTIVATE | SWP_NOSENDCHANGING);
                    SetWindowPos(g_window, HWND_NOTOPMOST, 0, 0, 0, 0, SWP_NOACTIVATE | SWP_NOMOVE | SWP_NOSIZE); // seen in front of the others, without taking the keyboard
                }
                return;
            }
            shape = static_cast<float>(std::atof(tested));
        }
        const float high = std::min(static_cast<float>(area.bottom - area.top) * 0.82f, static_cast<float>(area.right - area.left) * 0.9f / shape);
        RECT r = {0, 0, static_cast<LONG>(high * shape), static_cast<LONG>(high)};
        AdjustWindowRectEx(&r, static_cast<DWORD>(GetWindowLongPtrW(g_window, GWL_STYLE)), FALSE, 0);
        const int w = r.right - r.left, h = r.bottom - r.top;
        SetWindowPos(g_window, nullptr, (area.left + area.right - w) / 2, (area.top + area.bottom - h) / 2, w, h, SWP_NOZORDER | SWP_NOACTIVATE);
    }

    void screen(Screen wanted)
    {
        if (!g_window || wanted == g_screen)
            return;
        if (IsIconic(g_window))
            ShowWindow(g_window, SW_RESTORE);
        if (g_screen == Screen::Window)
        {
            g_maximized = IsZoomed(g_window) != FALSE;
            if (g_maximized)
                ShowWindow(g_window, SW_RESTORE);
            GetWindowRect(g_window, &g_rect);
            g_style = GetWindowLongPtrW(g_window, GWL_STYLE);
        }
        g_screen = wanted;
        if (wanted == Screen::Window)
        {
            SetWindowLongPtrW(g_window, GWL_STYLE, g_style);
            SetWindowPos(g_window, HWND_NOTOPMOST, g_rect.left, g_rect.top, g_rect.right - g_rect.left, g_rect.bottom - g_rect.top, SWP_FRAMECHANGED | SWP_NOOWNERZORDER);
            if (g_maximized)
                ShowWindow(g_window, SW_MAXIMIZE);
            return;
        }
        RECT r = monitor(false);
        g_high = r.bottom - r.top;
        r.bottom += g_together ? 1 : 0;
        SetWindowLongPtrW(g_window, GWL_STYLE, (GetWindowLongPtrW(g_window, GWL_STYLE) & ~static_cast<LONG_PTR>(WS_OVERLAPPEDWINDOW)) | WS_POPUP);
        const HWND front = GetForegroundWindow();
        const bool above = wanted == Screen::Full && (front == g_window || !front || ours(GetWindowThreadProcessId(front, nullptr)));
        SetWindowPos(g_window, above ? HWND_TOPMOST : HWND_NOTOPMOST, r.left, r.top, r.right - r.left, r.bottom - r.top, SWP_FRAMECHANGED | SWP_NOOWNERZORDER | (front == g_window ? 0 : SWP_NOACTIVATE));
        if (above && front && front != g_window) // the F1 window stays over the game
            SetWindowPos(front, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_ASYNCWINDOWPOS);
    }

    Screen screen() { return g_screen; }

    void together(bool wanted)
    {
        if (wanted == g_together || !g_window)
            return;
        g_together = wanted;
        if (g_screen == Screen::Window || IsIconic(g_window))
            return;
        const RECT r = monitor(false);
        g_high = r.bottom - r.top;
        SetWindowPos(g_window, nullptr, r.left, r.top, r.right - r.left, g_high + (wanted ? 1 : 0), SWP_NOZORDER | SWP_NOOWNERZORDER | SWP_NOACTIVATE);
    }

    int height(int whole) { return g_screen != Screen::Window && whole == g_high + 1 ? g_high : whole; }

    unsigned refresh()
    {
        static unsigned hz = 60u;
        static ULONGLONG asked = 0;
        if (const ULONGLONG now = GetTickCount64(); !asked || now - asked > 2000)
        {
            asked = now;
            MONITORINFOEXW info = {};
            info.cbSize = sizeof(info);
            DEVMODEW mode = {};
            mode.dmSize = sizeof(mode);
            if (g_window && GetMonitorInfoW(MonitorFromWindow(g_window, MONITOR_DEFAULTTONEAREST), &info) && EnumDisplaySettingsExW(info.szDevice, ENUM_CURRENT_SETTINGS, &mode, 0) && mode.dmDisplayFrequency > 1)
                hz = mode.dmDisplayFrequency;
        }
        return hz;
    }

    // 120 pictures on a monitor of 180 Hz stay now one refresh, now two: the race jerks although every picture was in time. While the
    // game fills the screen, the monitor gets the fastest rate that holds a whole number of refreshes for each picture. One that has
    // none of those but stands lower than the pictures (Windows leaves many at 60 Hz) gets its fastest. Windows itself gives the old
    // one back if the game ends in any way. Without borders other windows come and go in front: the rate stays until the game is
    // minimised, or the screen would go black at every change.
    void follow(unsigned rate)
    {
        static unsigned asked = 0u;
        static bool changed = false;
        static wchar_t device[CCHDEVICENAME] = L"";
        const HWND front = GetForegroundWindow();
        if (rate && (!front || !g_window))
            return; // between two windows: as it is
        const bool here = rate && !IsIconic(g_window) && (g_screen == Screen::Borderless || (g_screen == Screen::Full && (front == g_window || ours(GetWindowThreadProcessId(front, nullptr)))));
        const unsigned wanted = here ? rate : 0u;
        if (wanted == asked)
            return;
        asked = wanted;
        if (changed)
        {
            ChangeDisplaySettingsExW(device, nullptr, nullptr, 0, nullptr);
            changed = false;
            std::fprintf(stderr, "[screen] the monitor's own rate again\n");
        }
        MONITORINFOEXW info = {};
        info.cbSize = sizeof(info);
        DEVMODEW now = {}, best = {};
        now.dmSize = sizeof(now);
        if (!wanted || !GetMonitorInfoW(MonitorFromWindow(g_window, MONITOR_DEFAULTTONEAREST), &info) || !EnumDisplaySettingsExW(info.szDevice, ENUM_CURRENT_SETTINGS, &now, 0))
            return;
        const auto whole = [&](DWORD hz) {
            const DWORD times = (hz + wanted / 2u) / wanted, exact = times * wanted;
            return times >= 1u && (hz > exact ? hz - exact : exact - hz) <= 1u;
        };
        if (whole(now.dmDisplayFrequency))
            return;
        if (static const char *const as = std::getenv("SR_NOWHZ")) now.dmDisplayFrequency = static_cast<DWORD>(std::atoi(as)); // tests: a monitor left at 60
        DEVMODEW one = {}, fastest = {};
        one.dmSize = sizeof(one);
        static const DWORD most = std::getenv("SR_MOSTHZ") ? static_cast<DWORD>(std::atoi(std::getenv("SR_MOSTHZ"))) : 0u; // tests: a monitor that has nothing else
        for (DWORD i = 0; EnumDisplaySettingsExW(info.szDevice, i, &one, 0); ++i)
        {
            if (one.dmPelsWidth != now.dmPelsWidth || one.dmPelsHeight != now.dmPelsHeight || one.dmBitsPerPel != now.dmBitsPerPel || one.dmDisplayFlags != now.dmDisplayFlags ||
                (most && one.dmDisplayFrequency != most))
                continue;
            if (whole(one.dmDisplayFrequency) && one.dmDisplayFrequency > best.dmDisplayFrequency)
                best = one;
            if (one.dmDisplayFrequency > fastest.dmDisplayFrequency)
                fastest = one;
        }
        if (best.dmDisplayFrequency == 0u && now.dmDisplayFrequency + 1u < wanted && fastest.dmDisplayFrequency > now.dmDisplayFrequency + 1u)
            best = fastest;
        if (best.dmDisplayFrequency == 0u)
            return;
        best.dmFields = DM_PELSWIDTH | DM_PELSHEIGHT | DM_BITSPERPEL | DM_DISPLAYFREQUENCY;
        std::wcsncpy(device, info.szDevice, CCHDEVICENAME - 1);
        changed = ChangeDisplaySettingsExW(device, &best, nullptr, CDS_FULLSCREEN, nullptr) == DISP_CHANGE_SUCCESSFUL;
        std::fprintf(stderr, "[screen] %lu Hz, for %u pictures: %lu Hz%s\n", now.dmDisplayFrequency, wanted, best.dmDisplayFrequency, changed ? "" : ", refused");
    }

    Work work()
    {
        const auto whole = [](const FILETIME &t) { return (static_cast<unsigned long long>(t.dwHighDateTime) << 32) | t.dwLowDateTime; };
        Work w = {};
        FILETIME made, ended, kernel, user, idle;
        if (GetProcessTimes(GetCurrentProcess(), &made, &ended, &kernel, &user))
            w.mine = whole(kernel) + whole(user);
        if (GetSystemTimes(&idle, &kernel, &user))
            w.all = whole(kernel) + whole(user), w.idle = whole(idle); // (the kernel's holds the idle time)
        MEMORYSTATUSEX memory = {sizeof(memory)};
        if (GlobalMemoryStatusEx(&memory))
            w.freeMemory = memory.ullAvailPhys;
        w.hidden = g_window && IsIconic(g_window);
        w.behind = g_window && GetForegroundWindow() != g_window;
        return w;
    }

    bool takeReload() { return g_reload.exchange(false); }
    bool takeToggle() { return g_toggle.exchange(false); }
    void message(const wchar_t *text) { MessageBoxW(g_window, text, L"Speed Racer", MB_OK | MB_ICONWARNING | MB_SETFOREGROUND | MB_TOPMOST); }
}

// Laptops with two graphics cards: use the strong one (read by the NVIDIA and AMD drivers).
extern "C"
{
    __declspec(dllexport) unsigned long NvOptimusEnablement = 1;
    __declspec(dllexport) int AmdPowerXpressRequestHighPerformance = 1;
}
