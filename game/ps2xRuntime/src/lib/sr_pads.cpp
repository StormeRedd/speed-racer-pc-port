#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include "sr_pads.h"
#include "sr_config.h"
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cmath>
#include <mutex>
#include <sstream>
#include <thread>
#include <vector>

int srPlayers(); // speed_racer.cpp
extern "C" bool IsKeyDown(int key); // raylib
namespace
{
    struct Sdl
    {
        bool (*init)(uint32_t);
        void (*quit)(uint32_t);
        bool (*hint)(const char *, const char *);
        void (*update)();
        uint32_t *(*list)(int *);
        void (*free)(void *);
        void *(*open)(uint32_t);
        void (*close)(void *);
        int (*player)(void *);
        const char *(*name)(void *);
        bool (*button)(void *, int);
        int16_t (*axis)(void *, int);
        bool (*rumble)(void *, uint16_t, uint16_t, uint32_t);
        int (*type)(void *);
    } sdl = {};
    constexpr uint32_t kGamepad = 0x2000u;
    // SDL_GamepadButton in order, as in the launcher
    const char *const kButtons[] = {"FaceSouth", "FaceEast", "FaceWest", "FaceNorth", "Back", "", "Start", "LeftStick", "RightStick",
                                    "LeftShoulder", "RightShoulder", "DPadUp", "DPadDown", "DPadLeft", "DPadRight"};
    const char *const kAxes[] = {"LeftX", "LeftY", "RightX", "RightY", "LeftTrigger", "RightTrigger"};
    constexpr int kPads = 16;
    struct State { bool connected, xbox; bool buttons[15]; float axes[6]; };
    struct Pad { uint32_t id; void *handle; int index; bool xbox; };

    std::thread g_thread;
    std::atomic<bool> g_on{false}, g_stop{false};
    std::mutex g_lock;
    State g_state[kPads] = {};
    std::atomic<int> g_last{-1};           // the controller touched or plugged in last
    std::atomic<uint32_t> g_touches{0u};   // how many times that happened
    std::atomic<int> g_owner[2] = {-2, -2}; // two players: what each chose their driver with
    std::atomic<uint32_t> g_rumble[kPads] = {}; // large | small << 8 | 1 << 31 once used

    // Tests, SR_FAKEPADS="20:+ps5 24:ps5.0 28:+xbox 30:xbox.0 34:-ps5": controllers that SDL makes up are plugged in, pressed
    // (button by its number, for a fifth of a second) and taken away, so many seconds after the start. "#88:ps5.0": each time
    // the key with that number is pressed.
    struct Fake
    {
        struct Desc { uint32_t version; uint16_t type, pad, vendor, product, axes, buttons, balls, hats, touchpads, sensors, pad2[2]; uint32_t buttonMask, axisMask; const char *name; const void *more[11]; };
        struct Step { double at; std::string what; bool done; int key = 0; };
        struct Made { std::string name; uint32_t id; void *open; double up; int button; };
        std::vector<Step> steps;
        std::vector<Made> made;
        std::chrono::steady_clock::time_point start = std::chrono::steady_clock::now();
        uint32_t (*attach)(const Desc *) = nullptr;
        bool (*detach)(uint32_t) = nullptr;
        void *(*open)(uint32_t) = nullptr;
        bool (*set)(void *, int, bool) = nullptr;
        bool (*bend)(void *, int, int16_t) = nullptr; // "ps5.105": trigger or stick number 5 all the way, for three seconds
        Fake()
        {
            const char *text = std::getenv("SR_FAKEPADS");
            HMODULE library = GetModuleHandleW(L"SDL3.dll");
            if (!text || !library)
                return;
            attach = reinterpret_cast<decltype(attach)>(reinterpret_cast<void *>(GetProcAddress(library, "SDL_AttachVirtualJoystick")));
            detach = reinterpret_cast<decltype(detach)>(reinterpret_cast<void *>(GetProcAddress(library, "SDL_DetachVirtualJoystick")));
            open = reinterpret_cast<decltype(open)>(reinterpret_cast<void *>(GetProcAddress(library, "SDL_OpenJoystick")));
            set = reinterpret_cast<decltype(set)>(reinterpret_cast<void *>(GetProcAddress(library, "SDL_SetJoystickVirtualButton")));
            bend = reinterpret_cast<decltype(bend)>(reinterpret_cast<void *>(GetProcAddress(library, "SDL_SetJoystickVirtualAxis")));
            std::istringstream words(text);
            for (std::string word; words >> word;)
                if (const size_t colon = word.find(':'); colon != std::string::npos)
                    steps.push_back({word[0] == '#' ? 0.0 : std::atof(word.c_str()), word.substr(colon + 1), false, word[0] == '#' ? std::atoi(word.c_str() + 1) : 0});
        }
        void run()
        {
            const double now = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
            for (Made &m : made)
                if (m.up > 0.0 && now > m.up)
                {
                    if (m.button >= 100)
                        bend(m.open, m.button - 100, m.button >= 104 ? -32768 : 0);
                    else
                        set(m.open, m.button, false);
                    m.up = 0.0;
                }
            for (Step &s : steps)
            {
                if (s.key)
                {
                    const bool down = IsKeyDown(s.key), was = s.done;
                    s.done = down;
                    if (!down || was)
                        continue;
                }
                else if (s.done || now < s.at)
                    continue;
                s.done = true;
                const size_t dot = s.what.find('.');
                const std::string name = s.what[0] == '+' || s.what[0] == '-' ? s.what.substr(1) : s.what.substr(0, dot);
                const auto it = std::find_if(made.begin(), made.end(), [&](const Made &m) { return m.name == name; });
                if (s.what[0] == '+')
                {
                    static_assert(sizeof(Desc) == 136);
                    Desc d = {};
                    d.version = sizeof(d);
                    d.type = 1;
                    d.vendor = name == "xbox" ? 0x045E : 0x054C;
                    d.product = name == "xbox" ? 0x02EA : 0x0CE6;
                    d.axes = 6;
                    d.buttons = 15;
                    d.name = name == "xbox" ? "Xbox One Controller" : "DualSense Wireless Controller";
                    const uint32_t id = attach(&d);
                    std::fprintf(stderr, "[fake] %.1f plugged %s id=%u\n", now, name.c_str(), id);
                    if (id)
                        made.push_back({name, id, open(id), 0.0, 0});
                }
                else if (it == made.end())
                    continue;
                else if (s.what[0] == '-')
                {
                    detach(it->id);
                    made.erase(it);
                    std::fprintf(stderr, "[fake] %.1f unplugged %s\n", now, name.c_str());
                }
                else
                {
                    it->button = std::atoi(s.what.c_str() + dot + 1);
                    it->up = now + (it->button >= 100 ? 3.0 : 0.2);
                    if (it->button >= 100)
                        bend(it->open, it->button - 100, 32767);
                    else
                        set(it->open, it->button, true);
                    std::fprintf(stderr, "[fake] %.1f %s\n", now, s.what.c_str());
                }
            }
        }
    };

    void loop()
    {
        SetThreadDescription(GetCurrentThread(), L"Controllers");
        sdl.hint("SDL_JOYSTICK_ALLOW_BACKGROUND_EVENTS", "1");
        sdl.hint("SDL_JOYSTICK_THREAD", "1");
        if (!sdl.init(kGamepad))
        {
            g_on = false;
            return;
        }
        std::vector<Pad> pads;
        uint32_t sent[kPads] = {};
        const auto touched = [](int index) { g_last = index; ++g_touches; };
        State before[kPads] = {};
        auto renewed = std::chrono::steady_clock::now();
        static Fake fake;
        while (!g_stop)
        {
            if (!fake.steps.empty())
                fake.run();
            sdl.update();
            int count = 0;
            uint32_t *ids = sdl.list(&count);
            if (!fake.steps.empty()) // the real ones stay out of the test
                count = static_cast<int>(std::remove_if(ids, ids + count, [&](uint32_t id) { return std::none_of(fake.made.begin(), fake.made.end(), [&](const Fake::Made &m) { return m.id == id; }); }) - ids);
            for (size_t i = pads.size(); i-- > 0;)
                if (std::find(ids, ids + count, pads[i].id) == ids + count)
                {
                    sdl.close(pads[i].handle);
                    pads.erase(pads.begin() + static_cast<std::ptrdiff_t>(i));
                }
            for (int i = 0; i < count; ++i)
            {
                if (std::any_of(pads.begin(), pads.end(), [&](const Pad &p) { return p.id == ids[i]; }))
                    continue;
                void *handle = sdl.open(ids[i]);
                if (!handle)
                    continue;
                const auto used = [&](int n) { return n < 0 || n >= kPads || std::any_of(pads.begin(), pads.end(), [&](const Pad &p) { return p.index == n; }); };
                int index = sdl.player(handle);
                for (int n = 0; used(index) && n < kPads; ++n)
                    index = n;
                if (used(index))
                {
                    sdl.close(handle);
                    continue;
                }
                const int type = sdl.type ? sdl.type(handle) : 0;
                const char *name = sdl.name(handle) ? sdl.name(handle) : "?";
                pads.push_back({ids[i], handle, index, type < 4 || type > 6}); // 4 to 6: PlayStation 3, 4 and 5
                sent[index] = 0u;
                std::fprintf(stderr, "[pads] %d: %s (%s)\n", index, name, pads.back().xbox ? "Xbox" : "PlayStation");
                touched(index);
            }
            if (ids)
                sdl.free(ids);

            State now[kPads] = {};
            for (const Pad &p : pads)
            {
                State &s = now[p.index];
                s.connected = true;
                s.xbox = p.xbox;
                for (int b = 0; b < 15; ++b)
                    s.buttons[b] = sdl.button(p.handle, b);
                for (int a = 0; a < 6; ++a)
                    s.axes[a] = std::max(-1.0f, sdl.axis(p.handle, a) / 32767.0f);
                const State &old = before[p.index];
                bool press = false;
                for (int b = 0; b < 15; ++b)
                    press = press || (s.buttons[b] && !old.buttons[b]);
                for (int a = 0; a < 6; ++a)
                    press = press || (std::fabs(s.axes[a]) > 0.5f && std::fabs(old.axes[a]) <= 0.5f);
                if (press)
                    touched(p.index);
            }
            std::memcpy(before, now, sizeof(now));
            {
                std::lock_guard<std::mutex> lock(g_lock);
                std::memcpy(g_state, now, sizeof(now));
            }
            // SDL stops a vibration by itself after the time given: renewed twice a second while it lasts.
            const auto t = std::chrono::steady_clock::now();
            const bool renew = t - renewed > std::chrono::milliseconds(500);
            if (renew)
                renewed = t;
            for (const Pad &p : pads)
            {
                const uint32_t wanted = srcfg::paused() ? 0u : g_rumble[p.index].load();
                if (wanted != sent[p.index] || (renew && wanted != 0u))
                {
                    sdl.rumble(p.handle, static_cast<uint16_t>((wanted & 0xFFu) * 257u), static_cast<uint16_t>((wanted >> 8) & 1u ? 0xC000u : 0u), wanted ? 1000u : 0u);
                    sent[p.index] = wanted;
                }
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(3));
        }
        for (const Pad &p : pads)
        {
            sdl.rumble(p.handle, 0u, 0u, 0u);
            sdl.close(p.handle);
        }
        sdl.quit(kGamepad);
    }
}

namespace srpads
{
    bool start()
    {
        if (g_on)
            return true;
        HMODULE library = LoadLibraryW((srcfg::home() / L"SDL3.dll").c_str());
        if (!library)
            return false;
        const auto get = [&](auto &target, const char *name)
        {
            target = reinterpret_cast<std::remove_reference_t<decltype(target)>>(reinterpret_cast<void *>(GetProcAddress(library, name)));
            return target != nullptr;
        };
        if (!get(sdl.init, "SDL_Init") || !get(sdl.quit, "SDL_QuitSubSystem") || !get(sdl.hint, "SDL_SetHint") || !get(sdl.update, "SDL_UpdateGamepads") ||
            !get(sdl.list, "SDL_GetGamepads") || !get(sdl.free, "SDL_free") || !get(sdl.open, "SDL_OpenGamepad") || !get(sdl.close, "SDL_CloseGamepad") ||
            !get(sdl.player, "SDL_GetGamepadPlayerIndex") || !get(sdl.name, "SDL_GetGamepadName") || !get(sdl.button, "SDL_GetGamepadButton") ||
            !get(sdl.axis, "SDL_GetGamepadAxis") || !get(sdl.rumble, "SDL_RumbleGamepad"))
            return false;
        get(sdl.type, "SDL_GetGamepadType");
        g_stop = false;
        g_on = true;
        g_thread = std::thread(loop);
        return true;
    }

    void stop()
    {
        if (!g_thread.joinable())
            return;
        g_stop = true;
        g_thread.join();
        g_on = false;
    }

    bool on() { return g_on; }

    bool connected(int index)
    {
        std::lock_guard<std::mutex> lock(g_lock);
        return index >= 0 && index < kPads && g_state[index].connected;
    }

    int count() { return kPads; }

    void claim(int port, int device)
    {
        if (port >= 0 && port < 2 && g_owner[port].exchange(device) != device && device != kNothing)
            std::fprintf(stderr, "[pads] player %d plays with %s %d\n", port + 1, device == kKeyboard ? "the keyboard" : "controller", device);
    }

    // g_lock is held
    static int share(int port)
    {
        const auto here = [](int n) { return n == kKeyboard || (n >= 0 && n < kPads && g_state[n].connected); };
        const auto other = [&](int but) { for (int n = 0; n < kPads; ++n) if (n != but && here(n)) return n; return kNothing; };
        int one = g_owner[0], two = g_owner[1];
        if (!here(one)) one = kNothing; // unplugged, or not chosen yet
        if (!here(two)) two = kNothing;
        if (one == two && one != kNothing) // one person chose for both
        {
            if (one == kKeyboard || other(one) != kNothing) two = kNothing;
            else one = kKeyboard;
        }
        if (one == kNothing && two == kNothing)
        {
            const int first = here(srcfg::get().pad) && srcfg::get().pad >= 0 ? srcfg::get().pad : other(kNothing);
            one = other(first) != kNothing ? first : kKeyboard; // a single controller is player 2's
        }
        if (two == kNothing)
            two = other(one) != kNothing ? other(one) : one != kKeyboard ? kKeyboard : kNothing;
        if (one == kNothing)
            one = other(two) != kNothing ? other(two) : two != kKeyboard ? kKeyboard : kNothing;
        return port == 0 ? one : two;
    }

    int owned(int port)
    {
        std::lock_guard<std::mutex> lock(g_lock);
        return share(port);
    }

    int player(int port)
    {
        static std::atomic<int> first{-1};
        const int chosen = srcfg::get().pad;
        std::lock_guard<std::mutex> lock(g_lock);
        const auto here = [](int n) { return n >= 0 && n < kPads && g_state[n].connected; };
        const auto any = [&](int but) { for (int n = 0; n < kPads; ++n) if (n != but && here(n)) return n; return -1; };
        if (srPlayers() >= 2)
            return std::max(-1, share(port));
        if (port == 0)
        {
            static bool begun = false;
            const int last = g_last;
            int now = first;
            if (begun && here(last))
                now = last;
            else if (!here(now))
                now = here(chosen) ? chosen : any(-1);
            begun = begun || here(now);
            first = now;
            return now;
        }
        return any(first);
    }

    Device device(bool focused, bool keyboard)
    {
        static Device now = Device::Keyboard;
        static int from = -1;
        static uint32_t seen = 0u;
        const uint32_t touches = g_touches;
        const int last = g_last;
        std::lock_guard<std::mutex> lock(g_lock);
        const auto kind = [](int n) { return g_state[n].xbox ? Device::Xbox : Device::PlayStation; };
        const auto here = [](int n) { return n >= 0 && n < kPads && g_state[n].connected; };
        if (touches != seen && here(last))
        {
            seen = touches;
            if (focused || from < 0)
            {
                now = kind(last);
                from = last;
            }
        }
        else if (keyboard)
            now = Device::Keyboard;
        else if (now != Device::Keyboard && !here(from)) // unplugged
        {
            now = Device::Keyboard;
            from = -1;
            for (int n = 0; n < kPads; ++n)
                if (here(n))
                {
                    now = kind(n);
                    from = n;
                    break;
                }
        }
        return now;
    }

    Device kind(int owned)
    {
        std::lock_guard<std::mutex> lock(g_lock);
        return owned < 0 || owned >= kPads ? Device::Keyboard : g_state[owned].xbox ? Device::Xbox : Device::PlayStation;
    }

    float value(int index, const std::string &name)
    {
        if (index < 0 || index >= kPads || name.empty() || srcfg::paused())
            return 0.0f; // with the settings open the buttons are theirs, also when the race goes on
        std::lock_guard<std::mutex> lock(g_lock);
        const State &s = g_state[index];
        if (name[0] == '+' || name[0] == '-')
        {
            for (int a = 0; a < 6; ++a)
                if (name.compare(1, std::string::npos, kAxes[a]) == 0)
                    return std::max(0.0f, name[0] == '+' ? s.axes[a] : -s.axes[a]);
            return 0.0f;
        }
        for (int b = 0; b < 15; ++b)
            if (name == kButtons[b])
                return s.buttons[b] ? 1.0f : 0.0f;
        return 0.0f;
    }

    void rumble(int index, uint8_t large, bool small)
    {
        if (index >= 0 && index < kPads)
            g_rumble[index].store(static_cast<uint32_t>(large) | (small ? 0x100u : 0u));
    }
}
