#ifndef SR_VIEW_H
#define SR_VIEW_H
// How the game's image reaches the window: shape, smoothing, sharpening, frame counter.
struct Texture;
#include "gs/sr_gpu.h"
namespace srview
{
    uint32_t samples();                                                   // the fineness to begin with: the chosen one, or what the automatic mode kept the last time
    uint32_t lighter(); // 0: everything as far as it can be seen; 1, 2: what is far away in simpler shapes, for a computer whose processor cannot keep the rate (only with the automatic fineness)
    uint32_t details();                                                   // 100, or less when the automatic mode had to take some away
    void start();                                                         // the window exists
    void settings();                                                      // called every picture: applies what the player changed
    void draw(const Texture &image, unsigned width, unsigned height);     // between BeginDrawing and EndDrawing
    void where(float (&r)[4]);                                            // the game's picture in the window: x, y, width, height
    void photo(); // tests: keeps the finished picture when it is asked for
    bool take(Texture &into, const srgpu::Frame &frame);                  // a picture that stayed on the card; false: nothing came
    void counted();                                                       // one more picture of the game was shown
    void stop();
}
#endif
