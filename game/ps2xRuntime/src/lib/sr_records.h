#pragma once
// What was recorded and not calculated: metal that is struck, folds and falls, and four rains from a few drops to a downpour.
// Read once, on a thread of its own, from jogo/moderno/som. Without the files everything sounds as it did: calculated.
#include <filesystem>
#include <vector>
namespace srrecords
{
    enum Kind { Knock, Body, Fold, Fall, Rub, kKinds }; // a panel that is touched, the car that is struck, what crumples, what drops off, what grinds
    struct Clip { std::vector<float> wave; float rate = 48000.0f; }; // one channel, from its first sound on, all equally loud
    void load(const std::filesystem::path &folder);
    bool ready();                                   // from now on the lists below stand still
    const std::vector<Clip> &clips(Kind kind);
    // One step of 48 kHz of the rain. level: how much it rains, 0..1; fast: how fast one drives, 0..1. False: there is none.
    bool rain(float level, float fast, float &left, float &right);
}
