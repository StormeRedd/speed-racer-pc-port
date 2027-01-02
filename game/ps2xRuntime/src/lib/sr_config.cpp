#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include "sr_config.h"
#include "sr_fall.h"
#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <vector>

namespace
{
    std::atomic<const srcfg::Settings *> g_now{nullptr};
    std::atomic<float> g_window{4.0f / 3.0f};
    std::atomic<bool> g_paused{false};

    struct Name { const char *id, *key, *button; };
    // The same names as the launcher's.
    const Name kInputs[srcfg::InputCount] = {
        {"Cross", "Space", "FaceSouth"}, {"Circle", "L", "FaceEast"}, {"Square", "J", "FaceWest"}, {"Triangle", "I", "FaceNorth"},
        {"L1", "Q", "LeftShoulder"}, {"R1", "S", "RightShoulder"}, {"L2", "E", "+LeftTrigger"}, {"R2", "W", "+RightTrigger"},
        {"L3", "Z", "LeftStick"}, {"R3", "C", "RightStick"}, {"Start", "Return", "Start"}, {"Select", "Backspace", "Back"},
        {"Up", "Up", "DPadUp"}, {"Down", "Down", "DPadDown"}, {"Left", "Left", "DPadLeft"}, {"Right", "Right", "DPadRight"},
        {"LUp", "", "-LeftY"}, {"LDown", "", "+LeftY"}, {"LLeft", "A", "-LeftX"}, {"LRight", "D", "+LeftX"},
        {"RUp", "T", "-RightY"}, {"RDown", "G", "+RightY"}, {"RLeft", "F", "-RightX"}, {"RRight", "H", "+RightX"}};

    int keyNumber(const std::string &k)
    {
        if (k.size() == 1u && ((k[0] >= 'A' && k[0] <= 'Z') || (k[0] >= '0' && k[0] <= '9')))
            return k[0]; // raylib uses the letters themselves
        static const std::map<std::string, int> others = {{"Up", 265}, {"Down", 264}, {"Left", 263}, {"Right", 262}, {"Return", 257}, {"Backspace", 259},
            {"Space", 32}, {"Tab", 258}, {"Shift", 340}, {"Control", 341}, {"Alt", 342}, {"Delete", 261}, {"Insert", 260}, {"Home", 268}, {"End", 269}, {"PageUp", 266}, {"PageDown", 267}};
        const auto it = others.find(k);
        return it == others.end() ? 0 : it->second;
    }

    std::wstring wide(const std::string &text)
    {
        const int n = MultiByteToWideChar(CP_UTF8, 0, text.c_str(), static_cast<int>(text.size()), nullptr, 0);
        std::wstring w(static_cast<size_t>(n), L'\0');
        MultiByteToWideChar(CP_UTF8, 0, text.c_str(), static_cast<int>(text.size()), w.data(), n);
        return w;
    }
}

namespace srcfg
{
    const std::filesystem::path &home()
    {
        static const std::filesystem::path folder = []
        {
            std::vector<wchar_t> name(32768);
            GetModuleFileNameW(nullptr, name.data(), static_cast<DWORD>(name.size()));
            return std::filesystem::path(name.data()).parent_path();
        }();
        return folder;
    }

    void load()
    {
        std::map<std::string, std::string> values; // "Video/Fxaa"
        const wchar_t *other = _wgetenv(L"SR_CONFIG"); // another file, for the tests
        if (std::FILE *f = _wfopen(other ? other : (home() / L"config.ini").c_str(), L"rb"))
        {
            std::string all, section;
            char part[4096];
            for (size_t n; (n = std::fread(part, 1, sizeof(part), f)) > 0u;)
                all.append(part, n);
            std::fclose(f);
            if (all.rfind("\xEF\xBB\xBF", 0) == 0)
                all.erase(0, 3);
            for (size_t at = 0; at < all.size();)
            {
                size_t end = all.find('\n', at);
                end = end == std::string::npos ? all.size() : end;
                std::string line = all.substr(at, end - at);
                at = end + 1u;
                while (!line.empty() && (line.back() == '\r' || line.back() == ' '))
                    line.pop_back();
                if (line.size() > 2u && line.front() == '[' && line.back() == ']')
                    section = line.substr(1, line.size() - 2u);
                else if (const size_t equal = line.find('='); equal != std::string::npos)
                {
                    std::string name = line.substr(0, equal), value = line.substr(equal + 1u);
                    while (!name.empty() && name.back() == ' ')
                        name.pop_back();
                    value.erase(0, std::min(value.find_first_not_of(' '), value.size()));
                    values[section + "/" + name] = value;
                }
            }
        }
        else if (g_now.load())
            return; // being rewritten just now: keep what there is
        const auto text = [&](const std::string &name, const char *other) { const auto it = values.find(name); return it == values.end() ? std::string(other) : it->second; };
        const auto on = [&](const char *name, bool other) { return text(name, other ? "true" : "false") == "true"; };
        const auto number = [&](const char *name, int other, int low, int high) { return std::clamp(std::atoi(text(name, std::to_string(other).c_str()).c_str()), low, high); };

        auto *s = new Settings;
        s->iso = wide(text("Jogo/Iso", ""));
        const std::string screen = text("Jogo/Tela", on("Jogo/TelaCheia", false) ? "cheia" : "janela"); // TelaCheia: launchers before 1.1
        s->screen = screen == "cheia" ? 2 : screen == "sembordas" ? 1 : 0;
        const std::string fps = text("Jogo/Fps", "false");
        s->fps = fps == "true" ? 1 : fps == "completo" ? 2 : 0;
        s->volume = number("Jogo/Volume", 100, 0, 100);
        s->gameSound = number("Jogo/SomJogo", 100, 0, 150);
        s->musicSound = number("Jogo/SomMusica", 100, 0, 150);
        s->rainSound = number("Jogo/SomChuva", 100, 0, 200);
        s->snowSound = number("Jogo/SomNeve", 100, 0, 200);
        s->vsync = on("Video/VSync", true);
        s->followScreen = on("Video/Monitor", true);
        s->smooth = number("Video/Serrilhado", 2, 0, 3);
        s->light = number("Video/Luzes", 60, 0, 100);
        s->sharpTextures = on("Video/TexturasNitidas", true);
        s->replaceTextures = on("Video/Texturas", true);
        s->speed = static_cast<uint32_t>(number("Video/Velocidade", 100, 0, 200));
        s->rate = text("Jogo/Quadros", "120") == "60" ? 60u : 120u;
        s->reflect = static_cast<uint32_t>(number("Video/Reflexo", 100, 0, 200));
        s->detail = static_cast<uint32_t>(number("Video/Detalhes", 100, 0, 100));
        s->rift = static_cast<uint32_t>(number("Video/Barreira", 100, 0, 100));
        s->impact = static_cast<uint32_t>(number("Video/Batidas", 100, 0, 100));
        s->rain = text("Video/Chuva", "auto");
        s->spaceAir = text("Video/Espaco", "proprio");
        s->starDust = on("Video/Poeira", true), s->sunFlash = on("Video/Clarao", true), s->dustCloud = on("Video/NuvemPoeira", false);
        s->lens = static_cast<uint32_t>(number("Video/Lente", 100, 0, 200));
        s->modern = text("Video/Visual", "moderno") != "classico";
        s->icons = text("Jogo/Icones", "auto");
        s->physics = text("Jogo/Fisica", "original") == "melhorada";
        s->unlocked = on("Jogo/Desbloquear", false);
        if (on("Video/Extrair", false))
            s->textureDump = (home() / L".." / L"texturas-extraidas").lexically_normal().wstring();
        if (srfall::without(srfall::Textures))
            s->replaceTextures = false;
        if (const auto packs = values.find("Video/Pacotes"); packs != values.end())
            s->textures = wide(packs->second);
        else // never chosen: everything in the folder beside the game
            for (const auto &folder : {home() / L".." / L"textura", home() / L"textura"})
            {
                std::error_code error;
                if (std::filesystem::is_directory(folder, error))
                    s->textures += (s->textures.empty() ? L"" : L"|") + folder.lexically_normal().wstring();
            }
        if (srfall::without(srfall::Textures))
            s->textures.clear(); // not even those of the panel
        if (!s->modern) // the classic look has nothing of the new panel
        {
            std::wstring kept;
            for (size_t at = 0, end; at < s->textures.size(); at = end + 1u)
            {
                end = std::min(s->textures.find(L'|', at), s->textures.size());
                const std::wstring one = s->textures.substr(at, end - at);
                if (!one.empty() && (one + L"\\").find(L"\\moderno\\") == std::wstring::npos)
                    kept += (kept.empty() ? L"" : L"|") + one;
            }
            s->textures = kept;
        }
        if (!srfall::without(srfall::Textures)) // the pictures of the tracks in space: they are part of the game, not a pack
        {
            const wchar_t *const plus = _wgetenv(L"SR_MOD_PLUS"); // tests
            const std::filesystem::path own = plus ? std::filesystem::path(plus) / L"altas" : home() / L"moderno" / L"espaco";
            std::error_code error;
            if (std::filesystem::is_directory(own, error))
                s->textures = own.lexically_normal().wstring() + (s->textures.empty() ? L"" : L"|") + s->textures;
        }
        s->sharpen = number("Video/Realce", 25, 0, 100);
        s->samples = static_cast<uint32_t>(number("Video/Amostras", 0, 0, 16));
        s->automatic = s->samples == 0u;
        if (s->automatic)
        {
            static const char *first = std::getenv("SR_AUTOFIRST"); // tests: begins with more than this computer can do
            s->first = static_cast<uint32_t>(number("Video/Comeco", 8, 1, 16)); // what "Analise minhas configurações" found this computer can do
            s->samples = first ? static_cast<uint32_t>(std::atoi(first)) : s->first;
        }
        // The mode for a weak computer. What the person chose before stays in the file and is back when the mode is turned off.
        if (const int lean = std::atoi(text("Video/Leve", "0").c_str()); lean == 60 || lean == 30)
        {
            s->lean = s->rate = static_cast<uint32_t>(lean);
            s->samples = 1u; s->automatic = false; s->sharpTextures = false;
            s->smooth = std::min(s->smooth, 1); s->light = s->sharpen = 0;
            s->reflect = s->detail = 0u;
            s->speed = std::min(s->speed, 50u); s->rift = std::min(s->rift, 50u); s->impact = std::min(s->impact, 50u); s->lens = std::min(s->lens, 50u);
            s->starDust = false;
        }
        const std::string shape = text("Video/Formato", "Tela");
        s->shape = shape == "16:9" ? Shape::Wide : shape == "4:3" ? Shape::Original : shape == "Esticar" ? Shape::Stretch : Shape::Fill;
        s->pad = number("Controle/Indice", 0, 0, 15);
        s->vibration = on("Controle/Vibrar", true);
        s->deadzone = std::clamp(static_cast<float>(std::atof(text("Controle/ZonaMorta", "0.1").c_str())), 0.0f, 0.9f);
        for (int i = 0; i < InputCount; ++i)
        {
            s->keys[i] = keyNumber(text(std::string("Teclado/") + kInputs[i].id, kInputs[i].key));
            s->buttons[i] = text(std::string("Botoes/") + kInputs[i].id, kInputs[i].button);
        }
        g_now.store(s, std::memory_order_release); // the old one stays: somebody may still be reading it
    }

    std::filesystem::path beside(const wchar_t *name) { return home() / name; }

    const std::wstring &disc(const std::wstring &given)
    {
        static std::wstring path; // set once, before any other thread
        if (!given.empty())
            path = given;
        else if (path.empty())
            path = get().iso.wstring();
        return path;
    }

    const Settings &get()
    {
        const Settings *s = g_now.load(std::memory_order_acquire);
        if (!s)
        {
            load();
            s = g_now.load();
        }
        return *s;
    }

    void windowSize(int width, int height)
    {
        if (width > 0 && height > 0)
            g_window.store(static_cast<float>(width) / static_cast<float>(height));
    }

    float gameAspect()
    {
        switch (get().shape)
        {
        case Shape::Wide: return 16.0f / 9.0f;
        case Shape::Fill: return std::clamp(g_window.load(), 4.0f / 3.0f, 3.6f);
        default: return 4.0f / 3.0f;
        }
    }

    bool wideLayout()
    {
        static const bool wide = gameAspect() > 1.55f;
        return wide;
    }

    bool paused() { return g_paused.load(std::memory_order_acquire); }
    void pause(bool on) { g_paused.store(on, std::memory_order_release); }
}
