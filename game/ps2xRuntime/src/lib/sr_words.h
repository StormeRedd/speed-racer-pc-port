#pragma once
// The program's own texts in the language of the flag chosen in the game's menu. The Portuguese text is the key of the table.
#include <cstdint>
#include <initializer_list>
#include <string>
#include <type_traits>
namespace srwords
{
    enum Language { Portuguese, English, French, Dutch, German, Italian, Spanish, LanguageCount };
    void memory(const uint8_t *rdram);        // where the game keeps the number of its language
    int language();                           // as the game has it now; before the flag: the one used last
    const char *flag();                       // its name in the game's scripts: "pr", "us"...
    void keep();                              // idioma.txt, for the launcher and the next start; each picture
    const char *say(const char *portuguese);  // not in the table: as it is
    std::string fill(const char *portuguese, std::initializer_list<std::string> parts); // {0}, {1}
    std::string phrase(const std::string &words); // one of the ready phrases, in whatever language: in this one
    // What the room tells everybody travels without a language: the number of the notice and the name it is about.
    enum Notice { CameIn = 1, Left, Joining, Owner, Drawn, Expelled };
    std::string notice(Notice what, const std::string &name = {});
    std::string read(const std::string &words); // a notice as text; anything else as it is
    struct List { const char *const *list; const char *operator[](size_t i) const { return say(list[i]); } }; // texts that are looked up when used
}
inline const char *T(const char *portuguese) { return srwords::say(portuguese); }
template <class... A> std::string F(const char *portuguese, const A &...parts)
{
    const auto one = [](const auto &v) -> std::string { if constexpr (std::is_arithmetic_v<std::decay_t<decltype(v)>>) return std::to_string(v); else return std::string(v); };
    return srwords::fill(portuguese, {one(parts)...});
}
