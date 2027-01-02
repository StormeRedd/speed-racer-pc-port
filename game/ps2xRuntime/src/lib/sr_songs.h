#pragma once
// Our own songs for the races (moderno/musicas/1.qoa to 5.qoa): a room chooses one of them, or the music of the game stays.
namespace srsongs
{
    constexpr int kSongs = 5;
    const char *name(int n);           // 1 to 5
    void race(int n);                  // the next race has this one; 0: the music of the game
    void listen(int n);                // each picture while somebody chooses: this one is heard; 0: none
    // By the sound: ours in stereo, and how much of the game's own music is left, for each moment.
    void fill(float *song, float *left, unsigned frames);
}
