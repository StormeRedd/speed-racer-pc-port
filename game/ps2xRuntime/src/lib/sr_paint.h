#pragma once
// What the online screens are drawn with: the game's own letters and pictures, in a picture of 1920x1080 that is fitted to the window.
#include "raylib.h"
#include <initializer_list>
#include <string>
namespace srpaint
{
    struct P { float x, y; };
    constexpr Color kWhite{245, 247, 252, 255}, kPure{255, 255, 255, 255}, kDark{24, 29, 42, 255}, kDeep{18, 22, 34, 255}, kPurple{118, 52, 214, 255}, kRed{222, 28, 32, 255},
        kGrey{176, 186, 206, 255}, kGreen{96, 214, 92, 255}, kGold{250, 196, 66, 255}, kBad{240, 72, 64, 255}, kEdge{92, 102, 124, 255}, kLilac{214, 190, 255, 255}, kSoft{46, 54, 76, 255}, kNone{0, 0, 0, 0};
    enum Letters { Plain, Slanted };
    struct Pilot { std::string car, name, model; int width = 0, height = 0, rate[4] = {}; }; // rate: speed, acceleration, handling, strength; 1 to 5

    bool ready();                             // reads the pictures the first time; false: they are not there
    const Pilot *pilots(int &count);
    void begin(int width, int height);        // of the window
    void end();
    void push(float dx, float dy, float seen, float size = 1.0f, float cx = 960.0f, float cy = 540.0f); // what is drawn until pop() stands elsewhere, is seen less, is smaller
    void pop();
    void keep(int width, int height);         // the window as it is now, for...
    bool wipe(float t, Color band);           // ...the old picture going away to the right behind a slanted band; t: 0 to 1
    void lights(bool red);                    // lights that run along the back
    float leftEdge(), rightEdge();            // of the window, in the picture's measures (a wide one shows more than 0..1920)
    float topEdge(); // above 0 in a squarer window

    void shape(const P *points, int count, Color color, Color low, Color line = kNone, float thick = 0.0f, float soft = 0.0f); // low: the colour at its lower end
    void shape(std::initializer_list<P> points, Color color, Color line = kNone, float thick = 0.0f, float soft = 0.0f);
    void box(float x, float y, float w, float h, Color color, Color line = kNone, float thick = 1.5f, float cut = 0.0f);
    void plate(float x, float y, float w, float h, Color color = kDark, Color line = kEdge, float slant = 0.38f, bool shadow = true, float thick = 1.6f);
    void slat(float x, float y, float w, float h, Color left, Color right, Color line, float thick = 2.0f, Color glow = kNone); // a slanted line of the new menus
    void disc(float x, float y, float r, Color color, Color line = kNone, float thick = 2.0f);
    void arc(float x, float y, float r, float thick, float from, float to, Color color); // degrees
    void ring(float x, float y, float r, float thick, float from, float to, Color color, int parts = 40);
    float text(float x, float y, const std::string &words, float cap, Color color = kWhite, Letters kind = Plain, char at = 'l', bool dark = false, float wide = 0.0f); // y: the top of the capitals, cap: their height
    float width(const std::string &words, float cap, Letters kind = Plain, float wide = 0.0f);
    enum Flair { Flat, Neon, Blend, Metal, Fire, Ice, Rainbow, Shine, Twin, Tube, Lamps, Volt, Gold, Holo, Comic, Rush, kFlairs }; // how a player's title is written
    float flair(float x, float y, const std::string &words, float cap, int style, Color one, Color two, double t, char at = 'l'); // in the slanted letters; t: the time, some of them move
    int count(const std::string &words);      // letters, not bytes
    bool writes(int letter);                  // the letter is among those of the game

    float scale(); // dots of the window for one of the picture
    void render(const Texture2D &t, float x, float y, float w, float h, float seen = 1.0f, bool dark = false); // a picture made just now by the card (upside down, its colours already thinned by how much of them is there)
    void backdrop();                          // the white and the purple side
    void backdropRed();                       // the one of the pilots
    void veil(unsigned char dark);            // darkens everything behind
    void logo(float x, float y, float w);
    void face(int pilot, float x, float y, float d, float seen = 1.0f);
    void picture(const Texture2D &t, float x, float y, float w, float h, float seen = 1.0f, float turn = 0.0f, unsigned char light = 255); // x, y: its middle
    void only(float x, float y, float w, float h); // from here on only this part of the window is drawn...
    void all();                               // ...and now all of it again
    P mouse();                                // in the picture's measures
    void team(int pilot, float x, float y, float d, float seen = 1.0f);
    void track(int number, float x, float y, float d);
    void figure(int pilot, float x, float low, float h, bool taken = false); // x: its middle, low: where it stands
    void car(int pilot, float x, float low, float w, bool taken = false);    // the pilot's car
    void helmet(int pilot, float x, float y, float d, float seen = 1.0f);      // in the slanted frame of the game's car screen
    bool front(int pilot, float x, float y, float w, float seen = 1.0f);       // the car from the front, x, y: its middle; false: still being read
    void hall(double t);                      // the dark red hall behind it
    void near(int pilot);                     // will be wanted soon: is read meanwhile
    void rest();                              // the big pictures are not needed for now
    void photo(int track, float x, float y, float w, float h);
    void wantNumbers(bool want);              // the 3, 2, 1, GO! of the race: read meanwhile, or not needed any more
    void takeNumbers();                       // by the window's thread, each picture, until they are there
    bool numbers();                           // they are there (asked by the game's thread)
    void number(int which, float x, float y, float cap, float seen = 1.0f); // 0: 3 ... 3: GO!; x, y: its middle
    void strokes(float x, float y, float r, float turn, Color color, float seen = 1.0f); // the two strokes that go round them; turn in degrees
    enum Voice { Quiet, Talking, Off, Muted };
    void voice(float x, float y, Voice state, float r = 13.0f);
    void phone(float x, float y, float r);
    void lock(float x, float y, float h);

    // The game's own menus.
    enum Emblem { Laurel, Flags, Watch, Box, Codes, Film, Star, Cones };
    void emblem(int which, float x, float y, float r, Color c = kPure);
    void sheet(int which, float x, float y, float w, float h, float seen = 1.0f); // 1 the track of the lessons, 2 the drawing of the car
    void flag(int which, float x, float y, float w, float turn, float light, Color line, float thick, Color glow = kNone);
    void window(int track, float x, float y, float w, float h, float slant, Color tint, Color low);
    void glow(float x, float y, float rx, float ry, Color c);
    bool stand(int n, float x, float low, float w, bool flip = false, float seen = 1.0f, float mirror = 0.0f);
    void hold(int x, int y, int w, int h, int height); // dots of the window
    void held();
    void held(float x, float y, float w, float cutX, float cutY, float cutX2, float cutY2, float seen); // no width: where it was
    void lifted(float x, float y, float w, float seen);
    void measure(int width, int height); // before begin(): where hold() stands
    void ramp(P a, P b, P c, P d, Color up, Color low);

    void chevron(float x, float y, float r, Color color = kPure, bool left = false);
    void tick(float x, float y, float r, Color color = kGreen);
    void star(float x, float y, float r, Color color = kGold);
    void globe(float x, float y, float r, Color color = kPure, float thick = 9.0f);
    void bolt(float x, float y, float r);
    Color bars(float x, float y, int ping, float h = 26.0f);
    void popup(float x, float y, float w, float h, const std::string &title, Color color = kPurple);
}
