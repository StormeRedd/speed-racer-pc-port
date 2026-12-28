#pragma once
// The room speaks: the microphone of each computer goes to the others of the room, straight or through the same ways as the race.
// Everything happens on a thread of its own and on those of the sound card, so a voice goes on while a track is being loaded.
#include "sr_online.h"
#include <array>
#include <cstdint>
#include <string>
#include <vector>
namespace srvoice
{
    struct Choice
    {
        bool on = true, always = false; // on: the voices of the others are heard; always: the microphone listens by itself, otherwise only while the key is held
        int volume = 70;                // of all voices, 70: as they come
        std::string mic = "-", out;     // "-": switched off (nobody is ever heard who has not chosen it); empty: the one of Windows; otherwise its name
        bool operator==(const Choice &) const = default;
    };
    void want(const Choice &choice);
    // Once per picture. room 0: in none; gains: how loud each seat is for me, 0 muted; pressed: the key to speak; testing: the window with the bar is open.
    void tick(uint32_t room, int me, const std::array<sronline::Address, 8> &seats, const std::array<float, 8> &gains, bool pressed, bool testing);
    bool talks(int seat);                   // is being heard now
    bool hasMic(int seat);                  // its microphone is switched on
    bool speaking();                        // I am being sent
    float level();                          // of my microphone, 0 to 1
    std::vector<std::string> mics(), outs(); // looked for again while the window is open
    enum class State { Off, Opening, Good, Blocked, Missing }; // blocked: by the privacy settings of Windows
    State mic(); State out();
    void came(const sronline::Address &from, const char *data, int size); // begins with "SRVC"
}
