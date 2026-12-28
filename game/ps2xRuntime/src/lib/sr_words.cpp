#include "sr_words.h"
#include "sr_config.h"
#include "sr_words_table.hpp"
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <string_view>
#include <unordered_map>
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

namespace srwords
{
namespace
{
    std::atomic<const uint8_t *> g_rdram{nullptr};
    std::atomic<int> g_last{-1}; // the last good one
    const char *const kShort[LanguageCount] = {"pt", "en", "fr", "nl", "de", "it", "es"};
    const char *const kFlags[LanguageCount] = {"pr", "us", "fc", "nl", "de", "it", "su"}; // those of the American disc and the three that were added to it
    int byShort(std::string_view t) { for (int i = 0; i < LanguageCount; ++i) if (t.substr(0, 2) == kShort[i]) return i; return -1; }
    std::filesystem::path file() { if (const wchar_t *const other = _wgetenv(L"SR_LANGFILE")) return other; return srcfg::home() / L"idioma.txt"; }
    int first() // before the flag: the one used last, otherwise that of the computer
    {
        std::ifstream in(file()); std::string t; if (in >> t) if (const int i = byShort(t); i >= 0) return i;
        switch (PRIMARYLANGID(GetUserDefaultUILanguage()))
        {
        case LANG_PORTUGUESE: return Portuguese; case LANG_FRENCH: return French; case LANG_DUTCH: return Dutch;
        case LANG_GERMAN: return German; case LANG_ITALIAN: return Italian; case LANG_SPANISH: return Spanish; default: return English;
        }
    }
    int ofGame() // 0x5EC7D0: 0 us, 1 uk, 2 fr, 3 nl, 4 de, 5 it, 6 ja, 7 pr, 8 sp, 9 fc, 10 su, -1 not chosen yet
    {
        static constexpr int kGame[] = {English, English, French, Dutch, German, Italian, English, Portuguese, Spanish, French, Spanish};
        const uint8_t *const m = g_rdram.load(std::memory_order_relaxed); if (!m) return -1;
        int32_t v; std::memcpy(&v, m + 0x5EC7D0, 4); return v >= 0 && v <= 10 ? kGame[v] : -1;
    }
}
void memory(const uint8_t *rdram) { g_rdram.store(rdram, std::memory_order_relaxed); }
int language()
{
    static const int forced = [] { const char *const t = std::getenv("SR_LANG"); return t ? byShort(t) : -1; }();
    if (forced >= 0) return forced;
    if (const int v = ofGame(); v >= 0) { g_last = v; return v; }
    if (g_last < 0) g_last = first();
    return g_last;
}
const char *flag() { return kFlags[language()]; }
void keep()
{
    static int written = -1; const int v = ofGame();
    if (v < 0 || v == written) return;
    if (written < 0 && v == first()) { written = v; return; }
    written = v; std::ofstream out(file(), std::ios::trunc); out << kShort[v] << "\n"; std::fprintf(stderr, "[words] the game speaks %s\n", kShort[v]);
}
const char *say(const char *portuguese)
{
    const int l = language(); if (l == Portuguese || !portuguese || !*portuguese) return portuguese;
    static const std::unordered_map<std::string_view, int> places = [] { std::unordered_map<std::string_view, int> m; int i = 0; for (const auto &r : kTable) m.emplace(r[0], i++); return m; }();
    const auto it = places.find(portuguese);
    if (it != places.end()) return kTable[it->second][l];
    static const bool told = std::getenv("SR_WORDCHECK") != nullptr; if (told) std::fprintf(stderr, "[words] not in the table: %s\n", portuguese);
    return portuguese;
}
std::string fill(const char *portuguese, std::initializer_list<std::string> parts)
{
    std::string o; const auto *const p = parts.begin();
    for (const char *t = say(portuguese); *t; ++t)
        if (t[0] == '{' && t[1] >= '0' && t[1] <= '9' && t[2] == '}' && size_t(t[1] - '0') < parts.size()) { o += p[t[1] - '0']; t += 2; }
        else o += *t;
    return o;
}
std::string phrase(const std::string &words)
{
    for (const char *const p : kReady) for (const auto &r : kTable) if (!std::strcmp(r[0], p)) for (const char *const t : r) if (words == t) return say(p);
    return words;
}
std::string notice(Notice what, const std::string &name) { return std::string("\x01") + char('0' + what) + name; }
std::string read(const std::string &words)
{
    if (words.size() < 2 || words[0] != '\x01') return words;
    const std::string name = words.substr(2);
    switch (words[1] - '0')
    {
    case CameIn: return fill("{0} entrou na sala", {name});
    case Left: return fill("{0} saiu", {name});
    case Joining: return fill("{0} est\xC3\xA1 se juntando \xC3\xA0 partida", {name});
    case Expelled: return fill("O dono tirou {0} da sala", {name});
    case Owner: return fill("{0} agora \xC3\xA9 o dono da sala", {name});
    case Drawn: return say("Pr\xC3\xB3xima pista sorteada");
    default: return name;
    }
}
}
