#pragma once
#include <cstddef>
#include <cstdint>
#include <vector>
// What the room needs of the photos, without anything that draws.
namespace srphoto
{
    constexpr size_t kMost = 16000;                    // bytes of one that is sent
    bool take(uint32_t mark, const std::vector<unsigned char> &packed); // somebody else's; false: it is not what its mark says
    bool known(uint32_t mark);                         // it is there, is being read or cannot be read: nobody has to be asked for it
    const std::vector<unsigned char> *packedOf(uint32_t mark); // to hand it on; null: not there
}
