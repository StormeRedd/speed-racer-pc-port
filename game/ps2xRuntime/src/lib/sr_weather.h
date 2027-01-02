#ifndef SR_WEATHER_H
#define SR_WEATHER_H
// Rain that comes and goes in a race: when it does, how strong, how wet everything is, and what the drawing needs for it.
#include <cstdint>
namespace srweather
{
    void seen(const float (&at)[3]); // something is drawn, seen from there
    void drawing(); // the game sends something to be drawn
    void picture(const uint8_t *ram); // the game has finished one: tells the drawing the weather of the next
    // Where the cars are in the next picture, a little above them: 0 to 1 from the left and from the top; far: metres from the eye.
    struct Tag { uint32_t car = 0; float x = 0.0f, y = 0.0f, far = 0.0f; };
    void lands(uint32_t car, float hard); // a car comes down after a flight, 0..1
    float raceClock(); // seconds of this race, for tests
    bool lookNow(float (&p)[9]);
    bool eyeNow(float (&p)[3]); // where the camera is, for tests
    int tags(Tag (&all)[8]);
    float jolt(); // a hard blow on the own car a moment ago, 1 to 0
    float wet(); // the track, 0 to 1
    float ownStorm(); // out there: how much of the storm of the place blows now, 0 to 1
    void sound(float *stereo, unsigned frames);
    void taste(int what); // to hear a volume with the game standing still: 1 rain, 2 snow, 0 nothing // adds rain, snow and thunder to 48 kHz, each at its own volume; the thread of the sound
    bool heard(); // a race is on (or a volume is being tried): only then rain, blows and barrier are heard
}
#endif
