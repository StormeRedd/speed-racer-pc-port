#pragma once
#include "raylib.h"

// The game's picture on its way to the window: smoother edges, a larger size that follows the outlines, sharpening.
namespace srpost
{
    void start();
    // smooth: 0 none, 1 short, 2 long edges, 3 long edges twice. fine: enlarge along the outlines.
    // light: how much glow, depth and colour to add, 0 for none. race: hold back wide glare, which menus must not have.
    void draw(const Texture &image, Rectangle from, Rectangle to, int smooth, float sharp, bool fine, float light, bool race);
    // How fast the car goes, 0 to 1, for the wind and the blur at the edges of the next picture; tall: the 4:3 panel.
    void speed(float strength, float flow, float shape);
    // The next picture gives way to a blow: cut by "most" at its edges and moved by x and y, in parts of its height.
    void shake(float most, float x, float y);
    void stop();
}
