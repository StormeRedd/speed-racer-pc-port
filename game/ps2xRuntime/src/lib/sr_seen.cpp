// Speed Racer port: on the tracks in space most of the scenery behind a wall, a hill or a mountain was still sent to the graphics card, several megabytes for every picture.
// Which parts can be seen from every 30 m of the road, looking everywhere, was worked out beforehand (pistanova/visto.cpp): moderno/espaco/visto-<track>.bin. What cannot be seen from
// where the camera is, is not drawn. Far from the road (a crash, a fall) or without that file everything is drawn as before.
#include "sr_config.h"
#include "sr_mods.h"
#include "sr_weather.h"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <unordered_map>
#include <vector>

namespace
{
    struct V { float x, y, z; };
    V operator-(V a, V b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
    float dot(V a, V b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
    uint32_t word(const uint8_t *r, uint32_t a) { uint32_t v; std::memcpy(&v, r + (a & 0x7FFFFFCu), 4); return v; }
    float real(const uint8_t *r, uint32_t a) { float v; std::memcpy(&v, r + (a & 0x7FFFFFCu), 4); return v; }
    V vec(const uint8_t *r, uint32_t a) { return {real(r, a), real(r, a + 4u), real(r, a + 8u)}; }

    int g_track = 0; uint32_t g_places = 0u, g_nodes = 0u, g_words = 0u;
    std::vector<V> g_place; std::vector<uint32_t> g_bits;
    struct Key { uint32_t x, y, z; bool operator==(const Key &o) const { return x == o.x && y == o.y && z == o.z; } };
    struct Hash { size_t operator()(const Key &k) const { return k.x * 73856093u ^ k.y * 19349663u ^ k.z * 83492791u; } };
    std::unordered_map<Key, int, Hash> g_node; // by where its middle lies; -1: two lie there, both are always drawn
    struct Eye { uint32_t cam = 0u; V at{1e30f, 0.0f, 0.0f}; bool all = true; std::vector<uint32_t> bits; };
    Eye g_eye[4]; int g_next = 0;

    void load(int track)
    {
        g_track = track; g_places = g_nodes = 0u; g_place.clear(), g_bits.clear(), g_node.clear(); for (Eye &e : g_eye) e = Eye{};
        static const bool old = std::getenv("SR_OLDSEEN") != nullptr; if (old || track < 7) return; // tests: to compare
        FILE *f = _wfopen((srcfg::home() / L"moderno" / L"espaco" / (L"visto-" + std::to_wstring(track) + L".bin")).c_str(), L"rb"); if (!f) { std::fprintf(stderr, "[seen] no list for track %d\n", track); return; }
        char name[8]; uint32_t h[3]; bool good = std::fread(name, 1, 8, f) == 8 && std::memcmp(name, "SRVISTO1", 8) == 0 && std::fread(h, 4, 3, f) == 3 && h[0] > 0u && h[0] < 20000u && h[1] > 0u && h[1] < 20000u && h[2] == (h[1] + 31u) / 32u;
        if (good)
        {
            std::vector<Key> mid(h[1]); g_place.resize(h[0]); g_bits.resize(size_t(h[0]) * h[2]);
            good = std::fread(g_place.data(), 12, h[0], f) == h[0] && std::fread(mid.data(), 12, h[1], f) == h[1] && std::fread(g_bits.data(), 4, g_bits.size(), f) == g_bits.size();
            if (good) { g_places = h[0], g_nodes = h[1], g_words = h[2]; for (uint32_t k = 0; k < g_nodes; ++k) if (const auto [it, first] = g_node.emplace(mid[k], int(k)); !first) it->second = -1; }
        }
        std::fclose(f); std::fprintf(stderr, "[seen] track %d: %s, %u places, %u parts\n", track, good ? "read" : "NOT good", g_places, g_nodes);
    }
    const Eye &eye(uint32_t cam, V at)
    {
        Eye *e = nullptr; for (Eye &k : g_eye) if (k.cam == cam) e = &k;
        if (!e) { e = &g_eye[g_next++ & 3]; *e = Eye{}; e->cam = cam; }
        if (const V d = at - e->at; dot(d, d) < 0.25f) return *e;
        e->at = at; e->bits.assign(g_words, 0u); float near_ = 1e30f;
        for (uint32_t k = 0; k < g_places; ++k)
        {
            const V d = g_place[k] - at; const float q = dot(d, d); near_ = std::min(near_, q);
            if (q < 45.0f * 45.0f) for (uint32_t w = 0; w < g_words; ++w) e->bits[w] |= g_bits[size_t(k) * g_words + w];
        }
        e->all = near_ > 34.0f * 34.0f; return *e;
    }
}
// Which shape of a part of the scenery is to be seen (the game's own way at 0x2CA600: by how deep in the picture its middle lies). -1: none, -2: let the game choose.
int srShapeOf(uint8_t *rdram, uint32_t data, uint32_t cam)
{
    const int track = srmods::track(); if (track != g_track) load(track);
    if (track < 7) return -2;
    static const char *const ask = std::getenv("SR_SEES"); static const float most = ask ? float(std::atof(ask)) : 0.0f; // tests: nothing farther than this
    static const bool tell = std::getenv("SR_TELLSEEN") != nullptr; static int asked = 0, hidden = 0, unknown = 0, free_ = 0;
    const uint32_t count = word(rdram, data + 0x20u), list = word(rdram, data + 0x24u); if (count == 0u || count > 12u || list < 0x100000u) return -2;
    const V at = vec(rdram, cam + 0xA0u), to = vec(rdram, data + 0x14u) - at; const float far_ = std::sqrt(dot(to, to)), by = std::fabs(dot(to, vec(rdram, cam + 0x70u))) * real(rdram, cam + 0x144u);
    if (most > 0.0f && far_ > most) return -1;
    if (g_places)
    {
        const Eye &e = eye(cam, at); const auto it = g_node.find(Key{word(rdram, data + 8u), word(rdram, data + 12u), word(rdram, data + 16u)});
        if (tell && ++asked % 50000 == 0) std::fprintf(stderr, "[seen] of %d asked: %d hidden, %d not known, %d from off the road\n", asked, hidden, unknown, free_), asked = hidden = unknown = free_ = 0;
        if (e.all) ++free_; else if (it == g_node.end()) ++unknown; else if (it->second >= 0 && !(e.bits[uint32_t(it->second) >> 5] >> (uint32_t(it->second) & 31u) & 1u)) { ++hidden; return -1; }
    }
    // In the storm of ice nothing is seen beyond some three kilometres: all but a hundredth of it is the colour of the air.
    if (const float storm = srweather::ownStorm(); track == 8 && storm > 0.5f && far_ > 250.0f + 4.6f * (5200.0f + (620.0f - 5200.0f) * storm)) return -1;
    for (uint32_t k = 0; k < count; ++k) if (by >= real(rdram, list + k * 16u + 8u) && by < real(rdram, list + k * 16u + 12u)) return int(k);
    return -1;
}
