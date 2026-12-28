#pragma once
// People of other houses, without any computer that is always on. Whoever plays leaves a note "I am here" in the public address
// book of the torrents (the DHT, BEP 5) and reads the notes of the others; nothing is downloaded there. Then the two computers
// knock at each other at the same time, and the way is open. In a room, two who cannot reach each other go through the one who keeps it.
#include "sr_online.h"
#include <filesystem>
namespace srfar
{
    void allow(bool on);                                // the person wants the internet, not only this net
    void book(const std::filesystem::path &file);       // where the good places of the address book are remembered
    void tick(uint64_t me, bool eager);                 // once per picture, when the door is open; eager: somebody waits on the screen
    enum class Net { Off, Starting, Silent, Open, Hard };   // Silent: the internet does not answer; Hard: this connection changes its door for each one, some will not reach it
    Net net();
    bool young();                                       // the first search has not ended, or somebody found is still being knocked at
    int found();                                        // how many computers answer now
    void meet(const sronline::Address &at);             // somebody told me of this one
    bool mine(uint32_t ip);                             // an address of a house's own net

    void everywhere(const void *data, size_t size);     // to all who answer
    // The room where I am, as the one who keeps it wrote it down; id 0: none.
    void room(uint64_t id, int me, bool host, int keeper, const std::array<sronline::Address, 8> &seats);
    bool way(const sronline::Address &to, const void *data, size_t size); // true: it went another way than straight to that address
    int came(sronline::Address &from, char *data, int size);              // what is left of it for the others, or 0
}
