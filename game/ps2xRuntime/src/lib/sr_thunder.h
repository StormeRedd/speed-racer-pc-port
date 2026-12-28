#pragma once
#include <cstdint>
// Speed Racer port: the sound of a lightning, made from the place where it stands.
namespace srthunder
{
    struct Strike { float distance = 1000.0f, side = 0.0f, seed = 0.0f, strong = 1.0f; bool across = false; int strokes = 1; float at[3] = {}, hard[3] = {}; }; // metres; side: -1 left, 1 right; the strokes: when, how hard
    void strike(const Strike &s);                 // the light is there now: its sound is made meanwhile and comes when it is due
    void mix(float *stereo, unsigned frames);     // adds what is heard, 48 kHz; the thread of the sound
    bool heard();                                 // something is on its way or still rolls
}
