#include "sr_asks.h"
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>

namespace
{
constexpr uint32_t kRam = 0x1FFFFFFu, kMark = 0x93000000u;
struct Piece
{
    uint32_t from = 0, bytes = 0;   // left in the game's memory (the picture itself)
    std::vector<uint8_t> copy;      // or kept here (the small ones, written over by the next drawing)
};
struct Ask
{
    uint32_t start = 0, mark = 0, age = 0;
    bool gone = false;
    std::vector<Piece> pieces;
};
std::mutex g_lock;
std::vector<Ask> g_asks;
uint32_t g_start = 0;

uint32_t word(const uint8_t *rdram, uint32_t at)
{
    uint32_t v;
    std::memcpy(&v, rdram + (at & kRam & ~3u), 4);
    return v;
}
}

void srasks::asking(uint8_t *rdram, uint32_t renderer) { g_start = word(rdram, renderer + 0xCCu + 0x14u) & kRam; }

void srasks::asked(uint8_t *rdram, uint32_t renderer, uint32_t mark)
{
    (void)renderer;
    Ask ask;
    ask.start = g_start;
    ask.mark = mark & kRam;
    uint32_t at = g_start;
    for (uint32_t steps = 0; steps < 64u; ++steps)
    {
        const uint32_t low = word(rdram, at), high = word(rdram, at + 4u) & 0x7FFFFFFFu;
        const uint32_t bytes = (low & 0xFFFFu) * 16u, id = (low >> 28) & 7u;
        const bool away = id == 0u || id == 3u || id == 4u;
        const uint32_t from = (away ? high : at + 16u) & kRam;
        if (id == 5u || id == 6u || from + bytes > kRam + 1u)
            return; // not a list of this kind
        if (bytes)
        {
            Piece piece;
            if (away && bytes > 1024u)
            {
                piece.from = from;
                piece.bytes = bytes;
            }
            else
                piece.copy.assign(rdram + from, rdram + from + bytes);
            ask.pieces.push_back(std::move(piece));
        }
        if (id == 0u || id == 7u)
        {
            std::lock_guard<std::mutex> lock(g_lock);
            for (Ask &other : g_asks)
                other.gone |= other.mark == ask.mark || other.start == ask.start; // its place was taken
            g_asks.push_back(std::move(ask));
            return;
        }
        at = (id == 2u ? high : away ? at + 16u : from + bytes) & kRam;
    }
}

void srasks::served(uint32_t start)
{
    start &= kRam;
    std::lock_guard<std::mutex> lock(g_lock);
    // The newest one: an older one in the same place was lost.
    for (size_t i = g_asks.size(); i-- > 0;)
        if (g_asks[i].start == start)
        {
            g_asks.erase(g_asks.begin() + static_cast<std::ptrdiff_t>(i));
            return;
        }
}

std::vector<std::vector<uint8_t>> srasks::lost(uint8_t *rdram, bool after)
{
    std::vector<std::vector<uint8_t>> out;
    std::lock_guard<std::mutex> lock(g_lock);
    for (size_t i = 0; i < g_asks.size();)
    {
        Ask &ask = g_asks[i];
        if (after)
            ++ask.age;
        if (!ask.gone && word(rdram, ask.mark) == kMark && ask.age < 2u)
        {
            ++i;
            continue;
        }
        std::vector<uint8_t> all;
        for (const Piece &piece : ask.pieces)
            if (piece.copy.empty())
                all.insert(all.end(), rdram + piece.from, rdram + piece.from + piece.bytes);
            else
                all.insert(all.end(), piece.copy.begin(), piece.copy.end());
        static const bool tell = std::getenv("SR_LOG") != nullptr;
        if (tell)
            std::fprintf(stderr, "[asks] a lost picture sent again (%zu bytes, %s)\n", all.size(), after ? "never reached" : "drawing thrown away");
        out.push_back(std::move(all));
        g_asks.erase(g_asks.begin() + static_cast<std::ptrdiff_t>(i));
    }
    return out;
}
