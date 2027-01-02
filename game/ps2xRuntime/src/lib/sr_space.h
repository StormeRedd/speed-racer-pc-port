// The Grand Prix Space: what only the road round the black hole does. Stones rain on it where it runs over the ring of fire, the hole pulls in
// whoever stands still, and between two far roads the cars float through rings that push them. The same moment has the same stones for everybody.
#pragma once
#include <cstdint>
#include <vector>
namespace srspace
{
    struct P { float x = 0.0f, y = 0.0f, z = 0.0f; };
    struct Pair { P left, right; bool air = false; }; // the borders of the road, in its order; air: there is a hole in the road there
    void road(std::vector<Pair> pairs);
    void clock(float seconds);                        // of this race, the same for all
    struct Rock { P at, from, to, up; float size = 0.0f, age = 0.0f, seed = 0.0f; bool lands = true; }; // age: seconds since it came down, below 0 it still falls
    int rocks(P eye, P look, Rock *out, int room);    // what falls and lies before this camera, the nearest first
    // In every step of the game's physics, for a car that is driven here.
    void drive(uint8_t *rdram, float dt, uint32_t at, uint32_t car, uint32_t body, bool own);
    void seen(uint8_t *rdram, uint32_t car); // a car that another computer drives
    bool loose(uint32_t at);                          // the hole has it: no walls hold it any more
    bool line(P at, P ahead, float far, P &to); // tests: the middle of the road so many metres ahead
    float pulled();                                   // how hard the hole pulls at my car: 0 not, 1 it is lost
    bool floating();                                  // my car is between two roads
    bool raining();                                   // my car is where the stones fall, or almost there
}
