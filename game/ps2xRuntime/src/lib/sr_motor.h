#pragma once
// The sounds of the newer versions of the cars (key V): engine, turbo, fire, brakes and tyres, each car with its own. They are read from
// jogo/moderno/som/v2; without them, and for the cars as the game has them, everything sounds as it always did.
#include <cstdint>
#include <filesystem>
namespace srmotor
{
    void home(const std::filesystem::path &folder);
    // Of one car, in every step of the physics, on the game's own thread. at: its body; along and across: how it moves, in m/s; held: how much of it stands on its wheels.
    void step(uint8_t *rdram, float dt, uint32_t car, float pedal, float along, float across, float held, float brake, const float (&place)[3], const float (&going)[3], const float (&right)[3]);
    void foot(int port, float down);             // the accelerator as it is held, also while the race waits for its start
    bool takes(uint32_t car);                    // this car is heard from here: the game keeps its own sounds of it to itself
    void mix(float *stereo, unsigned frames);    // the sound card's thread, 48 kHz
}
