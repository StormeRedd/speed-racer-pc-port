// srgpu.dll: draws the game's GS stream on the graphics card (paraLLEl-GS, LGPL-3.0). Plain C interface.
#ifndef SRGPU_H
#define SRGPU_H
#include <stdint.h>
#ifdef SRGPU_BUILD
#define SRGPU_API __declspec(dllexport)
#else
#define SRGPU_API __declspec(dllimport)
#endif
#ifdef __cplusplus
extern "C" {
#endif
typedef struct SrGpuOptions
{
    uint32_t structSize;
    uint32_t superSampling;       // 1, 2, 4, 8 or 16 samples per pixel
    uint32_t highResolution;      // show the samples as a bigger image (4 or more samples)
    uint32_t sampledTextures;     // keep the samples of images the game draws and then reuses
    uint32_t promoteBackbuffer;   // show the image the game copied to the screen instead of the copy
    uint32_t antiBlur;            // no blending of the two output circuits
    void (*log)(const char *text);
    const wchar_t *textures;      // folder of replacement textures (names as PCSX2 gives them), or null
    const wchar_t *textureDump;   // folder for the originals that have none, or null
    uint32_t useTextures;
} SrGpuOptions;
typedef struct SrGpuFrame
{
    const uint8_t *pixels;        // RGBA, rows of width * 4 bytes; null when it stayed on the card
    uint32_t width, height;
    uint32_t modeWidth, modeHeight;
    uint64_t id;
    uint64_t shared, sharedBytes; // when it stayed on the card: which of the shared places holds it (srgpu_shared_handle), and its size
} SrGpuFrame;
typedef struct SrGpuStats
{
    uint64_t frames, gifBytes, busyNanos, waitNanos, producerWaitNanos, gpuNanos;
    uint64_t textureFiles, texturesLooked, texturesMatched, texturesLoaded, texturesDumped, textureBytes, textureNanos;
    uint64_t cardUsed, cardRoom; // memory of the card this game uses, and how much Windows lets it have now; 0: not known
} SrGpuStats;
SRGPU_API int srgpu_start(const SrGpuOptions *options);
SRGPU_API void srgpu_stop(void);
SRGPU_API void srgpu_configure(uint32_t samples, uint32_t highResolution, uint32_t sampledTextures); // while running
SRGPU_API void srgpu_use_textures(uint32_t use);                              // while running
SRGPU_API void srgpu_will_read(uint64_t offset, uint32_t bytes);                 // part of DATA/PS2.ZIP; any thread
SRGPU_API void srgpu_reflect(uint32_t percent);                                // scenery in the cars' paint, 0: the game's still picture
SRGPU_API void srgpu_buttons(const wchar_t *folder);                           // pictures of the buttons, null: none; while running
// A car painted by a person: its texture (side x side dots, RGBA, 128 is solid) stands for the game's and for that of every pack.
// names: content, palette, form, three numbers for each name of it; rgba null: as it came; dull: does not reflect. While running, any thread.
SRGPU_API void srgpu_paint(const uint64_t *names, uint32_t count, const uint8_t *rgba, uint32_t side, uint32_t dull, uint32_t faces); // faces 2: a second picture at the right, for where the first is seen mirrored
SRGPU_API void srgpu_panel(float squeeze, float shape);                          // width of the race panel and the menus on a wider screen, form of a dot on their own; while running
SRGPU_API float srgpu_weather_cover(void);                                         // how much of a roof is over the player, 0 to 1
SRGPU_API void srgpu_weather(const void *data, uint32_t bytes);                  // WeatherData of the next picture, in order with the packets; null: none
SRGPU_API void srgpu_reset(void);
SRGPU_API void srgpu_gif(uint32_t path, const void *data, uint32_t bytes);   // whole GIF tags, in order
SRGPU_API void srgpu_register(uint32_t address, uint64_t value);
SRGPU_API void srgpu_vsync(const uint64_t privileged[15], uint32_t field);    // PMODE..BGCOLOR
SRGPU_API uint32_t srgpu_read_transfer(void *out, uint32_t bytes);           // local to host transfer
SRGPU_API int srgpu_lock_frame(SrGpuFrame *out);                              // newest finished image
SRGPU_API void srgpu_unlock_frame(void);
// The picture may stay on the graphics card when the caller draws with the same one: its UUID, or null to go on without.
SRGPU_API int srgpu_share(const uint8_t uuid[16]);
SRGPU_API void *srgpu_shared_handle(uint64_t shared);                         // opaque Win32 handle; the caller closes it; while the frame is locked
SRGPU_API void srgpu_stats(SrGpuStats *out);
SRGPU_API void srgpu_notes(const char *path); // tests: what was drawn in the last pictures
// What the card's driver is preparing just now on that thread (0: on any), for the log when the game falls: waits for nobody. 0: nothing.
SRGPU_API int srgpu_doing(char *text, uint32_t bytes, uint32_t thread);
#ifdef __cplusplus
}
#endif
#endif
