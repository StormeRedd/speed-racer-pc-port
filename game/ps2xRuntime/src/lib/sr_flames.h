#ifndef SR_FLAMES_H
#define SR_FLAMES_H
// The fire behind the cars: where every nozzle is, how hard it burns and which way the gas goes. The weather's drawing shows it,
// so that rain, clouds and the night leave it as it is.
#include <cstdint>
namespace ParallelGS { struct WeatherData; }
namespace srflames
{
    // The game moves the flame of one car, or the fire its wheels leave: true when ours takes its place.
    bool take(uint8_t *rdram, uint32_t it, float time);
    bool wheels(uint8_t *rdram, uint32_t it);
    // Puts the fires of the next picture in; true when there is one. drawn: whether pictures get them at all.
    bool fill(ParallelGS::WeatherData &data, const uint32_t *cars);
    void inside(uint8_t *rdram, const float (&eyes)[2][3], const float (&dirs)[2][3], uint32_t count); // hides the car that a camera is in
    bool ours(); // whether fire and explosions are drawn by this and not by the game
    void drawn(bool yes);
    bool place(uint32_t car, float (&out)[3]); // where the next picture shows the middle of a car
}
#endif
