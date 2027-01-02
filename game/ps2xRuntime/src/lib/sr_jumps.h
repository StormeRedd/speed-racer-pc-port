// The jumps of the Grand Prix Space. The road is broken there, but the game holds its cars by the line of the road, which goes on through the hole: with four wheels
// on nothing they drove through the air as on a road. Here nothing holds them in the hole: they leave the road, fly with the speed they have and come down on the other one.
#pragma once
#include <cstdint>
namespace srjumps
{
    bool hole(const uint8_t *rdram, uint32_t shape);                          // what the game asks the road about stands over a hole: nothing there
    void fly(uint8_t *rdram, float dt, uint32_t at, uint32_t car, bool own);  // at the start of each step of a car that is driven here
    bool flying(uint32_t car);
    bool struck(uint32_t car, float by[3]);                                    // it flies (or has just come down): what struck it since the last time, nothing mostly
    bool passes(const uint8_t *rdram, uint32_t one, uint32_t two);             // two things that touch: a car in the air goes past what stands still
}
