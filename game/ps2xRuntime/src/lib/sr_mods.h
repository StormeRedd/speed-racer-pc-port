#ifndef SR_MODS_H
#define SR_MODS_H
// The modern look and the other changes to the game's own files. The ISO is never touched: what the game
// reads as PS2.ZIP is the original up to its index, then the changed files, then an index that names them.
#include <cstdint>
#include <string>
#include <vector>
namespace srmods
{
    struct Tail
    {
        uint64_t from = 0u, size = 0u;  // the original is used below "from"; "size" is the new size of the file
        uint64_t mid = 0u;              // so many bytes from "from" on are the great files of the tracks in space: they stay on the disk until they are asked for
        std::vector<uint8_t> bytes;     // what comes after those
    };
    void tail(const Tail &t, uint64_t at, void *out, size_t bytes); // what lies at that place, which is never below "from"
    const Tail *tailFor(const std::string &part); // name given by srdisc; null: the file is as it was
    // Reads by place on the disc: true when that place belongs to the changed package. The game finds the
    // package through its own table, DISK.MAP, which is corrected too; the sectors after it are free.
    // The game is told that the changed package lies far behind everything else on the disc, where it has all the room it needs: next to its old
    // place only 400 MB were free, less than the great tracks take.
    constexpr uint32_t kFar = 4194304u; // its first sector there
    bool atFar(uint32_t sector);        // does this sector belong to it?
    uint64_t placeOf(uint32_t sector);  // the place that read() and seen() know it by
    uint64_t packageStart(); // where DATA/PS2.ZIP begins on the disc, 0 when there is none
    // Which track the game has loaded last (1 Thunderhead, 2 Onuris, 3 Fuji, 4 Aurora, 5 Grand Prix, 6 Skorost; 0 none yet), told by what it reads.
    void seen(uint64_t discOffset, size_t bytes);
    int track();
    // The cars' own numbers, read by the game at the start of each race: the improved or the original ones from now on.
    bool versions(int car);            // this car (0 to 24) can be had in its other version too: what is needed is there and fits this disc
    void asks(int (*newer)(int car)); // 0 the first, 1 the new one, 2 the new one of another driver: // which of the two a race gets, asked as the game begins to read the car
    bool newer(int car);               // the one it read last
    void physics(bool better);
    bool read(uint64_t discOffset, uint8_t *out, size_t bytes);
}
#endif
