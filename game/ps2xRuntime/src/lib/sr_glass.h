// What lies on the lens of the camera: drops of rain that hit it, hold on, flow into one another and run; flakes of snow that stick and melt.
#pragma once
#include <cstdint>
namespace srglass
{
    struct Air // of one view, now
    {
        float wide = 1.33f;          // of the view, for its height
        float side = 0.0f, down = 1.0f; // where things fall to on the glass, in g: the earth, bends, brakes
        float fast = 0.0f;           // metres a second, into the picture
        float rain = 0.0f, snow = 0.0f; // how much falls, 0 to 1; how much of it is snow
        float roof = 0.0f;           // 1: nothing comes down here
        float spray = 0.0f;          // water from the wheels of the cars ahead
        float splash = 0.0f;         // a blow just now that threw water about
        float amount = 1.0f;         // chosen in the settings
        bool storm = false;          // snow with wind: ice at the rim
    };
    void clear();
    void step(int view, const Air &air, float dt);
    // Writes what is to be drawn, at most so many; port: the place of the view in the picture. Says how many.
    uint32_t beads(int view, uint32_t (*out)[4], uint32_t most, const float *port);
    float ice(int view); // at the rim, 0 to 1
}
