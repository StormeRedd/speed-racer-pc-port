#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <shellapi.h>
#include "sr_boot.h"
#include "sr_config.h"
#include "sr_disc.h"
#include "sr_fall.h"
#include "sr_window.h"
#include "sr_words.h"
#include <cstdio>
#include <algorithm>
#include <cstring>
#include <string>
#include <vector>
#pragma comment(lib, "shell32.lib")

namespace
{
    constexpr const char *kElf = "SLUS_218.12";
    constexpr uint32_t kCrc = 0xF2980E1Au;

    bool same(const std::filesystem::path &path, const std::vector<uint8_t> &data)
    {
        std::FILE *f = _wfopen(path.c_str(), L"rb");
        if (!f)
            return false;
        std::vector<uint8_t> have(data.size() + 1u);
        const size_t n = std::fread(have.data(), 1, have.size(), f);
        std::fclose(f);
        return n == data.size() && std::memcmp(have.data(), data.data(), n) == 0;
    }

    bool put(const std::filesystem::path &path, const std::vector<uint8_t> &data)
    {
        if (same(path, data))
            return true;
        std::error_code error;
        std::filesystem::create_directories(path.parent_path(), error);
        std::FILE *f = _wfopen(path.c_str(), L"wb");
        if (!f)
            return false;
        const bool ok = std::fwrite(data.data(), 1, data.size(), f) == data.size();
        return std::fclose(f) == 0 && ok;
    }
}

namespace
{
    std::wstring words(const char *portuguese) // for Windows' own messages
    {
        const char *const t = T(portuguese); std::wstring o(size_t(MultiByteToWideChar(CP_UTF8, 0, t, -1, nullptr, 0)), L'\0');
        MultiByteToWideChar(CP_UTF8, 0, t, -1, o.data(), int(o.size())); o.resize(o.empty() ? 0 : o.size() - 1); return o;
    }
}

namespace
{
    // The log of a game that fell is kept apart: the next start, seconds later, writes a new one.
    void keepFall(const std::filesystem::path &home)
    {
        std::vector<uint8_t> log;
        std::error_code error;
        const auto now = home / L"registro.txt", kept = home / L"registro-queda.txt";
        if (std::FILE *f = _wfopen(now.c_str(), L"rb"))
        {
            log.resize(size_t(std::min<uint64_t>(std::filesystem::file_size(now, error), 400000u)));
            log.resize(std::fread(log.data(), 1, log.size(), f));
            std::fclose(f);
        }
        const std::string text(log.begin(), log.end());
        if (text.find("[fall]") == std::string::npos && text.find("[launcher]") == std::string::npos)
            return;
        const auto size = std::filesystem::file_size(kept, error);
        if (std::FILE *f = _wfopen(kept.c_str(), !error && size < 1000000u ? L"ab" : L"wb"))
        {
            std::fwrite(text.data(), 1, text.size(), f);
            std::fputs("\r\n========================================\r\n", f);
            std::fclose(f);
        }
    }
}

namespace srboot
{
    bool prepare(std::filesystem::path &elf)
    {
        // One at a time: two would write over the same saved games. A test has its own and must not keep the player's from opening.
        if (!_wgetenv(L"SR_SAVES"))
        {
            CreateMutexW(nullptr, TRUE, L"SpeedRacerNativo");
            if (GetLastError() == ERROR_ALREADY_EXISTS)
            {
                if (HWND other = FindWindowW(L"GLFW30", L"Speed Racer"))
                {
                    if (IsIconic(other))
                        ShowWindow(other, SW_RESTORE);
                    SetForegroundWindow(other);
                }
                else
                    srwin::message(words("O Speed Racer j\xC3\xA1 est\xC3\xA1 aberto. Espere alguns segundos ou feche o outro antes de abrir de novo.").c_str());
                return false;
            }
        }
        const std::filesystem::path home = srcfg::home();
        // Without a console the messages go to a file, so a problem can be looked at later.
        const HANDLE messages = GetStdHandle(STD_ERROR_HANDLE);
        if (!messages || messages == INVALID_HANDLE_VALUE)
        {
            keepFall(home);
            MoveFileExW((home / L"registro.txt").c_str(), (home / L"registro-anterior.txt").c_str(), MOVEFILE_REPLACE_EXISTING); // who opens the game again at once does not lose what happened
            if (std::FILE *f = _wfreopen((home / L"registro.txt").c_str(), L"w", stderr))
                std::setvbuf(f, nullptr, _IONBF, 0);
        }

        srcfg::load();
        std::filesystem::path iso = srcfg::get().iso;
        int count = 0;
        if (wchar_t **given = CommandLineToArgvW(GetCommandLineW(), &count))
        {
            if (count > 1 && given[1][0])
                iso = given[1];
            LocalFree(given);
        }
        if (iso.empty())
        {
            // Opened by itself, before the launcher knows the ISO: the launcher is what the person was looking for.
            const std::filesystem::path launcher = home.parent_path() / L"Speed Racer.exe";
            std::error_code none;
            if (std::filesystem::exists(launcher, none) &&
                reinterpret_cast<INT_PTR>(ShellExecuteW(nullptr, L"open", launcher.c_str(), nullptr, launcher.parent_path().c_str(), SW_SHOWNORMAL)) > 32)
                return false;
            srwin::message(words("Abra o jogo pelo Speed Racer.exe e escolha a ISO do seu jogo.").c_str());
            return false;
        }
        std::error_code error;
        if (!std::filesystem::exists(iso, error))
        {
            srwin::message((words("A ISO do jogo n\xC3\xA3o est\xC3\xA1 mais neste lugar:") + L"\n\n" + iso.wstring() + L"\n\n" + words("Abra o Speed Racer.exe e escolha a ISO de novo.")).c_str());
            return false;
        }
        std::vector<uint8_t> data;
        if (!srdisc::open(iso) || !srdisc::readAll(kElf, data))
        {
            srwin::message(words("Este arquivo n\xC3\xA3o \xC3\xA9 a ISO do Speed Racer de PlayStation 2 (vers\xC3\xA3o americana, SLUS-21812).").c_str());
            return false;
        }
        uint32_t crc = 0u;
        for (size_t i = 0; i + 4u <= data.size(); i += 4u)
        {
            uint32_t word;
            std::memcpy(&word, data.data() + i, 4);
            crc ^= word;
        }
        if (crc != kCrc)
        {
            srwin::message(words("Esta ISO do Speed Racer \xC3\xA9 de outra vers\xC3\xA3o. O jogo para PC s\xC3\xB3 funciona com a vers\xC3\xA3o americana original (SLUS-21812).").c_str());
            return false;
        }
        const std::filesystem::path disc = home / L"disco";
        bool ok = put(disc / kElf, data);
        for (const std::string &name : srdisc::files())
        {
            if (name.rfind("DATA/", 0) == 0 || name.rfind("data/", 0) == 0 || name == kElf)
                continue; // the big ones are read from the ISO itself
            ok = ok && srdisc::readAll(name, data) && put(disc / name, data);
        }
        if (!ok)
        {
            srwin::message((words("N\xC3\xA3o consegui gravar na pasta do jogo:") + L"\n\n" + disc.wstring() + L"\n\n" + words("Coloque o Speed Racer em uma pasta sua, como Documentos, e tente de novo.")).c_str());
            return false;
        }
        if (!_wgetenv(L"SR_SAVES"))
        {
            const std::filesystem::path saves = home / L"salvos" / L"mc0";
            std::filesystem::create_directories(saves, error);
            _wputenv_s(L"SR_SAVES", saves.c_str());
        }
        std::fprintf(stderr, "[disc] %zu files in the ISO\n", srdisc::files().size());
        srdisc::warm();
        elf = disc / kElf;
        srcfg::disc(iso.wstring());
        srfall::start();
        return true;
    }
}
