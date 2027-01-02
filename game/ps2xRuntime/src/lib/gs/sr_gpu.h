#ifndef SR_GPU_H
#define SR_GPU_H
// Drawing on the graphics card through srgpu.dll. Without the library (or with SR_CPU=1) the software
// renderer keeps working.
#include <cstdint>
struct GSRegisters;
namespace srgpu
{
    struct Frame
    {
        const uint8_t *pixels;
        uint32_t width, height, modeWidth, modeHeight;
        uint64_t id;
        uint64_t shared, sharedBytes; // it stayed on the card, in this place; pixels is null then
    };
    bool start();
    void stop();
    bool on();
    void notes(const char *path); // tests: what was drawn in the last pictures
    void gif(const uint8_t *data, uint32_t bytes);
    void reg(uint32_t address, uint64_t value);
    void vsync(const uint64_t privileged[15], uint32_t field); // PMODE to BGCOLOR
    uint32_t readTransfer(uint8_t *out, uint32_t bytes);
    void configure(uint32_t samples, bool highResolution, bool sharpTextures); // while running
    void useTextures(bool use, bool small); // small: only the smaller sizes of each, for a weak computer
                                                  // while running
    void reflect(uint32_t percent);                                           // while running
    void buttons(const wchar_t *folder);                                      // pictures of the buttons; while running
    void paint(const uint64_t *names, uint32_t count, const uint8_t *rgba, uint32_t side, bool dull, uint32_t faces = 1); // a painted car, see srgpu.h; any thread
    void panel(float squeeze, float shape);                                                // width of the race panel and the menus; while running
    float weatherCover(); // how much of a roof is over the player
    void weather(const void *data, uint32_t bytes);                           // of the next picture (WeatherData); in order with the packets
    void willRead(uint64_t offset, uint32_t bytes);                           // of the game's package, from any thread
    struct Load { uint64_t cardUsed, cardRoom, textures, busy, waited; }; // memory in bytes; nanoseconds of the drawing, and of the game waiting for it
    Load load();
    bool lockFrame(Frame &out);
    void unlockFrame();
    bool share(const uint8_t *uuid);        // the card the window draws with; null: the picture goes through the memory
    bool doing(char *text, uint32_t bytes, uint32_t thread); // what the card is preparing on that thread (0: on any), while the game falls
    void *sharedHandle(uint64_t shared);    // to close after use; while the frame is locked
}
#endif
