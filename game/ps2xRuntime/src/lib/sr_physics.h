#ifndef SR_PHYSICS_H
#define SR_PHYSICS_H
// What the improved handling adds to the game's own physics.
#include <cstdint>
namespace srphysics
{
    float smoke(uint32_t car);  // of its tyres, 0 to 1
    float brakes(uint32_t car); // how hard it brakes, 0 to 1
    void camera(uint8_t *rdram, uint32_t cam); // the game has just moved this camera: it stays above the road
    void eye(uint8_t *rdram, uint32_t turner, uint32_t place); // where that camera is going to stand
    void over(uint8_t *rdram, uint32_t turner, uint32_t up); // and what is up for it
    void blast(float x, float y, float z); // a car blew up there
    void blow(uint8_t *rdram, uint32_t kind, uint32_t by, uint32_t on, float points); // a move of one car has struck another
}
#endif
