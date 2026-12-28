#ifndef SR_PHYSICS_H
#define SR_PHYSICS_H
// What the improved handling adds to the game's own physics.
#include <cstdint>
namespace srphysics
{
    float smoke(uint32_t car);  // of its tyres, 0 to 1
    float brakes(uint32_t car); // how hard it brakes, 0 to 1
    void blast(float x, float y, float z); // a car blew up there
}
#endif
