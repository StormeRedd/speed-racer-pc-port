#pragma once
// The drops that fall near: on the asphalt, into the water that stands there, on the car. Each one is another.
namespace srdrops
{
    // One step of 48 kHz. level: how much it rains, 0..1; fast: how fast one drives, 0..1; under: below a roof, 0..1.
    void next(float level, float fast, float under, float &left, float &right);
}
