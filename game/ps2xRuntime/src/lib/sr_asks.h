#ifndef SR_ASKS_H
#define SR_ASKS_H
// The game keeps a list of the pictures to send to the video memory beside each list of drawing, and a mark in the
// drawing says when to send the next one. When a loading begins in the middle of a drawing, that drawing is thrown
// away with its marks, but the game goes on believing that the pictures were sent: a letter or a figure then shows
// whatever was in that place before. Here every request is remembered until it is served, and the lost ones are sent.
#include <cstdint>
#include <vector>
namespace srasks
{
    void asking(uint8_t *rdram, uint32_t renderer);              // about to be written in the list
    void asked(uint8_t *rdram, uint32_t renderer, uint32_t mark); // written, with its mark in the drawing
    void served(uint32_t start);                                  // the drawing came to the mark
    std::vector<std::vector<uint8_t>> lost(uint8_t *rdram, bool after); // before and after each drawing sent
}
#endif
