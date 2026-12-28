#pragma once
#include "raylib.h"
#include "sr_photo_net.h"
#include <cstdint>
#include <filesystem>
#include <vector>
// The profile picture of one's own: chosen from this computer, cut and changed inside the game, and shown to those of the room.
// Everything here is done by the window's thread; only the Windows' own window for choosing a file lives on another one.
namespace srphoto
{
    struct Edit { float x = 0.5f, y = 0.5f, zoom = 1.0f; int turn = 0, light = 50, frame = 0; bool grey = false; }; // x, y: the middle of what is seen, in parts of the picture; turn: degrees; light: 0 to 100
    constexpr int kFrames = 6, kSide = 160; constexpr float kNearest = 5.0f; // how far one can go near
    extern const Color kFrame[kFrames];

    void home(const std::filesystem::path &folder);    // where it is kept
    bool mine();                                       // there is one
    void forget();                                     // it is taken away again
    enum class Choice { None, Open, Came, Failed };    // Came and Failed: told once
    void choose();                                     // opens the window of Windows
    Choice choice();

    // While it is changed.
    void begin();
    Edit &edit();
    const Texture2D &whole();                          // all of it, as it was chosen
    const Texture2D *preview();                        // as it will be seen, round
    void save();
    void drop();                                       // the changes are not wanted

    uint32_t mark();                                   // of mine as it is now; 0: none
    const std::vector<unsigned char> &packed();        // what is sent of it: the frame, then a JPEG
    uint32_t markOf(const std::vector<unsigned char> &packed);
    void tick();                                       // once per picture: what was read meanwhile goes to the card
    const Texture2D *of(uint32_t mark);                // round, with its frame; null: not there, a face of the game then
}
