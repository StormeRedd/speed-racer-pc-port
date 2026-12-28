#pragma once
// The sound of metal: blows, what crumples and falls off after them, and what grinds along a wall. No two are the same.
namespace srcrash
{
    void blow(float hard, float side = 0.5f);             // 0..1, and where: 0 left, 1 right; the thread of the sound only
    void rub(float much);                                 // 0..1, as it is now
    bool heard();                                         // something of it still sounds
    void mix(float *stereo, unsigned frames, float loud); // adds to 48 kHz
}
