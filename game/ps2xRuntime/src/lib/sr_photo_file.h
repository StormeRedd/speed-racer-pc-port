#pragma once
#include <cstdint>
#include <filesystem>
#include <vector>
// Pictures and windows of Windows, away from raylib: the names of the two do not get along.
namespace srphotofile
{
    struct Pixels { int width = 0, height = 0; std::vector<unsigned char> rgba; bool good() const { return width > 0 && height > 0 && rgba.size() == size_t(width) * size_t(height) * 4u; } };
    bool ask(std::filesystem::path &file, bool &closed);       // opens the window for choosing a picture and waits; closed: nothing was chosen
    Pixels read(const std::filesystem::path &file, int most);  // upright, its longer side at most that long
    Pixels unpack(const unsigned char *data, size_t size, int side); // a JPEG that has to be of that very size
    std::vector<unsigned char> pack(const Pixels &p, float quality); // as JPEG
}
