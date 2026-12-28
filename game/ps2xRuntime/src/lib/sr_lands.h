#pragma once
// The countries of the people on the planet: only which one, as Windows says it; never where in it.
#include <cstdint>
#include <string>
namespace srlands
{
    const std::string &mine();                                                     // two letters, or empty
    std::string name(const std::string &land);                                     // in the game's language; empty: not known
    bool place(const std::string &land, uint64_t who, float &lon, float &lat);     // a spot of that country that is always the same for this one
}
