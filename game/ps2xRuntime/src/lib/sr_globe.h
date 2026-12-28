#pragma once
// The back of the online menus: the dark slanted side with the lines, and the planet that turns, with the roads there and back and the track around it.
// All of it is counted by the graphics card for each dot; the roads are a few hundred small quads. In the measures of sr_paint.
#include "raylib.h"
#include "sr_paint.h"
#include <string>
#include <vector>
namespace srglobe
{
    struct Runner { float angle, lane; int car; float size, turn; Color light; }; // a car on the track around the planet; angle in degrees, -90: in front
    struct Road { float lon0, lat0, lon1, lat1, wide, lift, phase, seen; };     // lift: how high it goes; seen: 0 to 1
    struct Look { float x = 1415, y = 475, r = 303; float lit = 37; Runner cars[4] = {}; int count = 0; };
    struct Dress { float turn = 0, sat = 1, val = 1, dim = 1; Color v0{98, 34, 206, 255}, v1{168, 64, 255, 255}, vl{240, 228, 255, 255}, gl{130, 60, 255, 255}; bool side = true; }; // the colours of a menu: how far the purple is turned (parts of the circle), and those of its lines
    bool ready();                                   // its pictures and its effect are there; read the first time
    void want(const Look &look);                    // what it goes to from now on, softly
    void turnTo(float lon);                         // brings this side to the front and stays there while it is asked for in every picture
    void draw(const std::vector<Road> &roads);      // the whole back
    void dress(const Dress &d);                     // from now on, for every picture
    void side();                                    // the dark side alone
    void halves(const Dress &left, const Dress &right, float a, float b); // two planets beside each other, parted by the line x = a - 0.38 y
    bool at(float lon, float lat, float high, srpaint::P &where, float &seen); // where a place stands now; seen: 0 behind the planet to 1
    void mark(float lon, float lat, bool mine, float seen); // somebody is there
    inline float edge(float y) { return 1062.0f - 0.38f * y; } // where the dark side ends
}
