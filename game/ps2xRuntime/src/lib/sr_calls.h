// The game's own routines, asked for by this program (the online race): they run at the next step of a car, on the game's own thread.
#pragma once
#include <cstdint>
namespace srcalls
{
    void ask(uint32_t routine, uint32_t a0, uint32_t a1 = 0u);
    void blow(uint32_t kind, uint32_t by, uint32_t on, float points); // one car hits the other
    bool running(); // what the game does now was asked for here (a blow does not count: it only asks for its effects)
}
