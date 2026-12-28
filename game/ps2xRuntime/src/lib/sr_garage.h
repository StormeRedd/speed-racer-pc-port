#pragma once
// The painted cars: what a person chose becomes the texture of the bodywork, for the race and for the pictures of the menus.
// Everything slow is done by a thread of its own; what touches the window's card is done in work(), once for each picture.
#include "raylib.h"
#include <array>
#include <cstdint>
namespace srgarage
{
    constexpr int kColours = 10, kDrawings = 8, kFinishes = 3, kSizes = 11, kCars = 25, kNumbers = 100;
    extern const Color kColour[kColours];
    struct Paint // -1: as the car came
    {
        int body = -1, stripe = -1, drawing = 0, tint = 3, finish = 0, size = 5, number = -1; // finish: 0 gloss, 1 metallic, 2 matt; number: 0 to 99, in the place of the one the car came with
    };
    uint32_t pack(const Paint &p);   // 0: the car as it came
    Paint unpack(uint32_t bits);     // whatever comes in is made good
    int tintOf(int drawing, int body); // the colour a drawing starts with: never the one the car is painted with

    bool ready();                    // the cars are there
    enum Shot { Beside, Front, Small, Turning }; // as in the choosing screen; as when a race is presented; the same as the first for little pictures; as one likes, always as big
    // The car in a place of its own on the screen (spot, 0 to 47): x, y, w, h as srpaint measures. turn: degrees. fine: how many dots wide it is made,
    // 0 as the window needs them. false: not ready yet.
    bool show(int spot, int car, uint32_t paint, Shot shot, float turn, float x, float y, float w, float h, float seen = 1.0f, bool dark = false, float fine = 0.0f);
    void near(int car);              // will be wanted soon
    void work();                     // the window's thread, before the picture is begun
    void wear(const std::array<uint32_t, kCars> &paints); // of the race: each car's, 0 as it came; any thread, as often as one likes
    void rest();                     // the pictures are not needed for now
}
