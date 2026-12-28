#pragma once
#include <cstdint>
// The fourth boost spent in a row: the car goes through the barrier of speed.
namespace srzone
{
    // Told by the picture (sr_weather.cpp), for the car of whoever plays here.
    void now(float strength, float since, float ended, float pressed, float closed, float home, float knocked, float hard); // 0 to 1; seconds since the burst and since the end; the air before the car, the vapour around it, the way back; since each boost knocked, how hard
    float strength();
    struct Sound { float strength = 0.0f; uint32_t begun = 0, ended = 0; };
    Sound heard();
    float jolt(); // the shake as the barrier breaks, 0 to 1
    void sound(float *stereo, unsigned frames); // 48 kHz: the blow, the world far away, and the way back
}
