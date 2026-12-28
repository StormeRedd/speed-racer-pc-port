#ifndef SR_DISC_H
#define SR_DISC_H
// Files read straight from the game's ISO. A file inside it is named "<image>|<offset>|<size>":
// '|' cannot be part of a Windows file name, so ordinary paths are never mistaken for one.
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>
namespace srdisc
{
    struct Part
    {
        std::filesystem::path image;
        uint64_t offset = 0u, size = 0u;
    };
    bool open(const std::filesystem::path &image);                    // reads the list of files
    bool isOpen();
    void warm();                                                      // the sounds of the races, read ahead while the player is in the menus
    std::string find(std::string_view path);                          // "DATA/PS2.ZIP" -> name of the part, or empty
    bool part(const std::string &name, Part &out);                    // false: an ordinary path
    // SR_PACE=1: tells every time the disc kept somebody waiting.
    struct Watch
    {
        const char *what; unsigned long long bytes; std::chrono::steady_clock::time_point since = std::chrono::steady_clock::now();
        Watch(const char *w, unsigned long long b) : what(w), bytes(b) {}
        ~Watch();
    };
    std::FILE *openStream(const std::filesystem::path &path);         // binary, any characters in the path
    std::vector<std::string> files();                                 // all of them, as "DATA/PS2.ZIP"
    bool readAll(std::string_view path, std::vector<uint8_t> &out);
}
#endif
