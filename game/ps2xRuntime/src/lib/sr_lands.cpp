#include "sr_lands.h"
#include "sr_words.h"
#include <algorithm>
#include <cmath>
#include <cstdlib>
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
namespace srlands
{
namespace
{
    struct Land { const char *code; float lon, lat, spread; const char *names[7]; };
    const Land kLands[] = {
#include "sr_lands.inl"
    };
    const Land *of(const std::string &c) { if (c.size() == 2u) for (const Land &l : kLands) if (l.code[0] == c[0] && l.code[1] == c[1]) return &l; return nullptr; }
}
const std::string &mine()
{
    static const std::string code = []
    {
        if (const char *const test = std::getenv("SR_LAND")) return std::string(test);
        wchar_t t[16] = {}; std::string o; using Ask = int(WINAPI *)(LPWSTR, int);
        if (const HMODULE k = GetModuleHandleW(L"kernel32.dll")) if (const auto ask = reinterpret_cast<Ask>(reinterpret_cast<void *>(GetProcAddress(k, "GetUserDefaultGeoName")))) ask(t, 16);
        if (!t[0]) GetGeoInfoW(GetUserGeoID(GEOCLASS_NATION), GEO_ISO2, t, 16, 0);
        if (t[0] >= L'A' && t[0] <= L'Z' && t[1] >= L'A' && t[1] <= L'Z' && !t[2]) o = {char(t[0]), char(t[1])};
        return of(o) ? o : std::string();
    }();
    return code;
}
std::string name(const std::string &c) { const Land *const l = of(c); return l ? l->names[std::clamp(int(srwords::language()), 0, 6)] : std::string(); }
bool place(const std::string &c, uint64_t who, float &lon, float &lat)
{
    const Land *const l = of(c); if (!l) return false;
    who ^= who >> 31; who *= 0x9E3779B97F4A7C15ull; who ^= who >> 29; const float a = float(who & 0xFFFFu) / 65536.0f * 6.2831853f, r = l->spread * std::sqrt(0.08f + 0.92f * float((who >> 16) & 0xFFFFu) / 65536.0f);
    lat = l->lat + r * std::sin(a); lon = l->lon + r * std::cos(a) / std::max(0.35f, std::cos(l->lat * 0.0174533f)); return true;
}
}
