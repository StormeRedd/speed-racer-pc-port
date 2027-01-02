#include "sr_textures.hpp"
#include "gs_util.hpp"
#include "device.hpp"
#include "command_buffer.hpp"
#include "reflect_spv.hpp"
#include "car_paint.hpp"
#include <fstream>
#include <sstream>
#include <algorithm>
#include <array>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <emmintrin.h>
#include <filesystem>
#include <intrin.h>
#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_PNG
#define STBI_NO_STDIO
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#undef small
#include "stb_image.h"

using namespace ParallelGS;

// ---- XXH3 (64 bits, default secret), the hash PCSX2 names textures with ----
namespace
{
constexpr uint32_t P32_1 = 0x9E3779B1u, P32_2 = 0x85EBCA77u, P32_3 = 0xC2B2AE3Du;
constexpr uint64_t P64_1 = 0x9E3779B185EBCA87ull, P64_2 = 0xC2B2AE3D27D4EB4Full, P64_3 = 0x165667B19E3779F9ull,
                   P64_4 = 0x85EBCA77C2B2AE63ull, P64_5 = 0x27D4EB2F165667C5ull;
alignas(16) const uint8_t kSecret[192] = {
    0xb8, 0xfe, 0x6c, 0x39, 0x23, 0xa4, 0x4b, 0xbe, 0x7c, 0x01, 0x81, 0x2c, 0xf7, 0x21, 0xad, 0x1c, 0xde, 0xd4, 0x6d, 0xe9, 0x83, 0x90, 0x97, 0xdb,
    0x72, 0x40, 0xa4, 0xa4, 0xb7, 0xb3, 0x67, 0x1f, 0xcb, 0x79, 0xe6, 0x4e, 0xcc, 0xc0, 0xe5, 0x78, 0x82, 0x5a, 0xd0, 0x7d, 0xcc, 0xff, 0x72, 0x21,
    0xb8, 0x08, 0x46, 0x74, 0xf7, 0x43, 0x24, 0x8e, 0xe0, 0x35, 0x90, 0xe6, 0x81, 0x3a, 0x26, 0x4c, 0x3c, 0x28, 0x52, 0xbb, 0x91, 0xc3, 0x00, 0xcb,
    0x88, 0xd0, 0x65, 0x8b, 0x1b, 0x53, 0x2e, 0xa3, 0x71, 0x64, 0x48, 0x97, 0xa2, 0x0d, 0xf9, 0x4e, 0x38, 0x19, 0xef, 0x46, 0xa9, 0xde, 0xac, 0xd8,
    0xa8, 0xfa, 0x76, 0x3f, 0xe3, 0x9c, 0x34, 0x3f, 0xf9, 0xdc, 0xbb, 0xc7, 0xc7, 0x0b, 0x4f, 0x1d, 0x8a, 0x51, 0xe0, 0x4b, 0xcd, 0xb4, 0x59, 0x31,
    0xc8, 0x9f, 0x7e, 0xc9, 0xd9, 0x78, 0x73, 0x64, 0xea, 0xc5, 0xac, 0x83, 0x34, 0xd3, 0xeb, 0xc3, 0xc5, 0x81, 0xa0, 0xff, 0xfa, 0x13, 0x63, 0xeb,
    0x17, 0x0d, 0xdd, 0x51, 0xb7, 0xf0, 0xda, 0x49, 0xd3, 0x16, 0x55, 0x26, 0x29, 0xd4, 0x68, 0x9e, 0x2b, 0x16, 0xbe, 0x58, 0x7d, 0x47, 0xa1, 0xfc,
    0x8f, 0xf8, 0xb8, 0xd1, 0x7a, 0xd0, 0x31, 0xce, 0x45, 0xcb, 0x3a, 0x8f, 0x95, 0x16, 0x04, 0x28, 0xaf, 0xd7, 0xfb, 0xca, 0xbb, 0x4b, 0x40, 0x7e};

inline uint64_t r64(const uint8_t *p) { uint64_t v; std::memcpy(&v, p, 8); return v; }
inline uint32_t r32(const uint8_t *p) { uint32_t v; std::memcpy(&v, p, 4); return v; }
inline uint64_t fold(uint64_t a, uint64_t b) { uint64_t hi, lo = _umul128(a, b, &hi); return lo ^ hi; }
inline uint64_t avalanche(uint64_t h) { h ^= h >> 37; h *= 0x165667919E3779F9ull; return h ^ (h >> 32); }
inline uint64_t avalanche64(uint64_t h) { h ^= h >> 33; h *= P64_2; h ^= h >> 29; h *= P64_3; return h ^ (h >> 32); }
inline uint64_t mix16(const uint8_t *p, const uint8_t *s) { return fold(r64(p) ^ r64(s), r64(p + 8) ^ r64(s + 8)); }

inline void stripe(__m128i acc[4], const uint8_t *p, const uint8_t *secret)
{
    for (int i = 0; i < 4; ++i)
    {
        const __m128i data = _mm_loadu_si128(reinterpret_cast<const __m128i *>(p) + i);
        const __m128i key = _mm_xor_si128(data, _mm_loadu_si128(reinterpret_cast<const __m128i *>(secret) + i));
        const __m128i product = _mm_mul_epu32(key, _mm_srli_epi64(key, 32));
        acc[i] = _mm_add_epi64(product, _mm_add_epi64(acc[i], _mm_shuffle_epi32(data, _MM_SHUFFLE(1, 0, 3, 2))));
    }
}
inline void scramble(__m128i acc[4], const uint8_t *secret)
{
    const __m128i prime = _mm_set1_epi32(int(P32_1));
    for (int i = 0; i < 4; ++i)
    {
        const __m128i a = _mm_xor_si128(_mm_xor_si128(acc[i], _mm_srli_epi64(acc[i], 47)), _mm_loadu_si128(reinterpret_cast<const __m128i *>(secret) + i));
        const __m128i low = _mm_mul_epu32(a, prime), high = _mm_mul_epu32(_mm_srli_epi64(a, 32), prime);
        acc[i] = _mm_add_epi64(low, _mm_slli_epi64(high, 32));
    }
}
}

uint64_t srHash64(const void *data, size_t n)
{
    const uint8_t *p = static_cast<const uint8_t *>(data), *s = kSecret;
    if (n == 0)
        return avalanche64(r64(s + 56) ^ r64(s + 64));
    if (n <= 3)
    {
        const uint32_t c = (uint32_t(p[0]) << 16) | (uint32_t(p[n >> 1]) << 24) | uint32_t(p[n - 1]) | (uint32_t(n) << 8);
        return avalanche64(uint64_t(c) ^ uint64_t(r32(s) ^ r32(s + 4)));
    }
    if (n <= 8)
    {
        const uint64_t v = uint64_t(r32(p + n - 4)) + (uint64_t(r32(p)) << 32);
        uint64_t h = v ^ (r64(s + 8) ^ r64(s + 16));
        h ^= _rotl64(h, 49) ^ _rotl64(h, 24);
        h *= 0x9FB21C651E98DF25ull;
        h ^= (h >> 35) + n;
        h *= 0x9FB21C651E98DF25ull;
        return h ^ (h >> 28);
    }
    if (n <= 16)
    {
        const uint64_t lo = r64(p) ^ (r64(s + 24) ^ r64(s + 32)), hi = r64(p + n - 8) ^ (r64(s + 40) ^ r64(s + 48));
        return avalanche(n + _byteswap_uint64(lo) + hi + fold(lo, hi));
    }
    if (n <= 128)
    {
        uint64_t acc = n * P64_1;
        for (int i = int((n - 1) / 32); i >= 0; --i)
            acc += mix16(p + 16 * i, s + 32 * i) + mix16(p + n - 16 * (i + 1), s + 32 * i + 16);
        return avalanche(acc);
    }
    if (n <= 240)
    {
        uint64_t acc = n * P64_1;
        const int rounds = int(n / 16);
        for (int i = 0; i < 8; ++i)
            acc += mix16(p + 16 * i, s + 16 * i);
        acc = avalanche(acc);
        for (int i = 8; i < rounds; ++i)
            acc += mix16(p + 16 * i, s + 16 * (i - 8) + 3);
        return avalanche(acc + mix16(p + n - 16, s + 136 - 17));
    }
    alignas(16) const uint64_t start[8] = {P32_3, P64_1, P64_2, P64_3, P64_4, P32_2, P64_5, P32_1};
    __m128i acc[4];
    std::memcpy(acc, start, sizeof(acc));
    const size_t blocks = (n - 1) / 1024;
    for (size_t b = 0; b < blocks; ++b)
    {
        for (int i = 0; i < 16; ++i)
            stripe(acc, p + b * 1024 + i * 64, s + 8 * i);
        scramble(acc, s + 192 - 64);
    }
    const size_t stripes = ((n - 1) - 1024 * blocks) / 64;
    for (size_t i = 0; i < stripes; ++i)
        stripe(acc, p + blocks * 1024 + i * 64, s + 8 * i);
    stripe(acc, p + n - 64, s + 192 - 64 - 7);
    alignas(16) uint64_t a[8];
    std::memcpy(a, acc, sizeof(a));
    uint64_t h = n * P64_1;
    for (int i = 0; i < 4; ++i)
        h += fold(a[2 * i] ^ r64(s + 11 + 16 * i), a[2 * i + 1] ^ r64(s + 11 + 16 * i + 8));
    return avalanche(h);
}

// ---- files ----
namespace
{
bool readFile(const std::wstring &path, std::vector<uint8_t> &out)
{
    FILE *f = _wfopen(path.c_str(), L"rb");
    if (!f)
        return false;
    _fseeki64(f, 0, SEEK_END);
    const int64_t size = _ftelli64(f);
    _fseeki64(f, 0, SEEK_SET);
    out.resize(size > 0 && size < (int64_t(1) << 29) ? size_t(size) : 0);
    const bool ok = !out.empty() && fread(out.data(), 1, out.size(), f) == out.size();
    fclose(f);
    return ok;
}

bool readDds(std::vector<uint8_t> &file, SrTextureImage &out)
{
    if (file.size() < 128 || std::memcmp(file.data(), "DDS ", 4) != 0)
        return false;
    const auto word = [&](size_t at) { return r32(file.data() + at); };
    uint32_t height = word(12), width = word(16), levels = std::max(1u, (word(8) & 0x20000u) ? word(28) : 1u);
    const uint32_t flags = word(80), fourcc = word(84), bpp = word(88);
    size_t at = 128, block = 0, dot = 4;
    if (width == 0 || height == 0 || width > 16384 || height > 16384 || levels > 15)
        return false;
    if (flags & 4u)
    {
        if (fourcc == 0x30315844u) // DX10
        {
            if (file.size() < 148)
                return false;
            const uint32_t dxgi = word(128);
            at = 148;
            if (dxgi == 98 || dxgi == 99) { out.format = VK_FORMAT_BC7_UNORM_BLOCK; block = 16; }
            else if (dxgi == 71 || dxgi == 72) { out.format = VK_FORMAT_BC1_RGBA_UNORM_BLOCK; block = 8; }
            else if (dxgi == 74 || dxgi == 75) { out.format = VK_FORMAT_BC2_UNORM_BLOCK; block = 16; }
            else if (dxgi == 77 || dxgi == 78) { out.format = VK_FORMAT_BC3_UNORM_BLOCK; block = 16; }
            else if (dxgi == 56) { out.format = VK_FORMAT_R16_UNORM; dot = 2; }
            else if (dxgi == 28 || dxgi == 29) out.format = VK_FORMAT_R8G8B8A8_UNORM;
            else if (dxgi == 87 || dxgi == 91) out.format = VK_FORMAT_B8G8R8A8_UNORM;
            else return false;
        }
        else if (fourcc == 0x31545844u) { out.format = VK_FORMAT_BC1_RGBA_UNORM_BLOCK; block = 8; }
        else if (fourcc == 0x33545844u) { out.format = VK_FORMAT_BC2_UNORM_BLOCK; block = 16; }
        else if (fourcc == 0x35545844u) { out.format = VK_FORMAT_BC3_UNORM_BLOCK; block = 16; }
        else return false;
    }
    else if (bpp == 32)
        out.format = word(92) == 0xFFu ? VK_FORMAT_R8G8B8A8_UNORM : VK_FORMAT_B8G8R8A8_UNORM;
    else
        return false;
    out.levels.clear();
    for (uint32_t level = 0; level < levels; ++level)
    {
        const uint32_t w = std::max(1u, width >> level), h = std::max(1u, height >> level);
        const size_t bytes = block ? size_t((w + 3) / 4) * ((h + 3) / 4) * block : size_t(w) * h * dot;
        if (at + bytes > file.size())
            break;
        out.levels.push_back({w, h, at, bytes});
        at += bytes;
    }
    if (out.levels.empty())
        return false;
    out.data = std::move(file);
    return true;
}

// ---- smaller copies --------------------------------------------------------------------------------------
// Texture packs bring only the large picture. The smaller copies the card reads for what is far away are made
// here, while loading. Colours count by how solid they are, so that hidden ones do not stain the edges.
struct Rgba { uint8_t c[4]; };

void colours565(const uint8_t *b, bool punch, uint8_t out[4][4])
{
    const uint32_t a = b[0] | b[1] << 8, z = b[2] | b[3] << 8;
    const auto wide = [](uint32_t v, uint8_t *o) {
        const uint32_t r = v >> 11, g = (v >> 5) & 63, l = v & 31;
        o[0] = uint8_t(r << 3 | r >> 2); o[1] = uint8_t(g << 2 | g >> 4); o[2] = uint8_t(l << 3 | l >> 2); o[3] = 255;
    };
    wide(a, out[0]);
    wide(z, out[1]);
    for (int i = 0; i < 3; ++i)
    {
        out[2][i] = uint8_t(!punch || a > z ? (2 * out[0][i] + out[1][i] + 1) / 3 : (out[0][i] + out[1][i]) / 2);
        out[3][i] = uint8_t(!punch || a > z ? (out[0][i] + 2 * out[1][i] + 1) / 3 : 0);
    }
    out[2][3] = 255;
    out[3][3] = punch && a <= z ? 0 : 255;
}

void unpackBlocks(const uint8_t *from, uint32_t w, uint32_t h, VkFormat format, std::vector<Rgba> &out)
{
    out.resize(size_t(w) * h);
    const bool tiny = format == VK_FORMAT_BC1_RGBA_UNORM_BLOCK;
    for (uint32_t by = 0; by < h; by += 4)
        for (uint32_t bx = 0; bx < w; bx += 4, from += tiny ? 8 : 16)
        {
            uint8_t alpha[16], c[4][4];
            const uint8_t *b = tiny ? from : from + 8;
            colours565(b, tiny, c);
            if (format == VK_FORMAT_BC3_UNORM_BLOCK)
            {
                uint8_t t[8] = {from[0], from[1]};
                for (int i = 1; i < 7; ++i)
                    t[i + 1] = uint8_t(from[0] > from[1] ? ((7 - i) * from[0] + i * from[1] + 3) / 7 : i < 5 ? ((5 - i) * from[0] + i * from[1] + 2) / 5 : i == 5 ? 0 : 255);
                uint64_t bits = 0;
                for (int i = 0; i < 6; ++i)
                    bits |= uint64_t(from[2 + i]) << (8 * i);
                for (int i = 0; i < 16; ++i)
                    alpha[i] = t[(bits >> (3 * i)) & 7];
            }
            else if (format == VK_FORMAT_BC2_UNORM_BLOCK)
                for (int i = 0; i < 16; ++i)
                    alpha[i] = uint8_t(((from[i / 2] >> (4 * (i & 1))) & 15) * 17);
            for (uint32_t i = 0; i < 16; ++i)
            {
                const uint32_t x = bx + (i & 3), y = by + (i >> 2);
                if (x >= w || y >= h)
                    continue;
                const uint8_t *k = c[(b[4 + (i >> 2)] >> (2 * (i & 3))) & 3];
                out[size_t(y) * w + x] = {{k[0], k[1], k[2], tiny ? k[3] : alpha[i]}};
            }
        }
}

void packBlocks(const std::vector<Rgba> &from, uint32_t w, uint32_t h, VkFormat format, uint8_t *out)
{
    const bool tiny = format == VK_FORMAT_BC1_RGBA_UNORM_BLOCK;
    for (uint32_t by = 0; by < h; by += 4)
        for (uint32_t bx = 0; bx < w; bx += 4)
        {
            uint8_t px[16][4];
            int low[4] = {255, 255, 255, 255}, high[4] = {};
            for (uint32_t i = 0; i < 16; ++i)
            {
                std::memcpy(px[i], from[size_t(std::min(by + (i >> 2), h - 1)) * w + std::min(bx + (i & 3), w - 1)].c, 4);
                for (int k = 0; k < 4; ++k)
                {
                    low[k] = std::min(low[k], int(px[i][k]));
                    high[k] = std::max(high[k], int(px[i][k]));
                }
            }
            if (!tiny)
            {
                if (format == VK_FORMAT_BC2_UNORM_BLOCK)
                    for (int i = 0; i < 16; i += 2)
                        out[i / 2] = uint8_t((px[i][3] + 8) / 17 | ((px[i + 1][3] + 8) / 17) << 4);
                else
                {
                    out[0] = uint8_t(high[3]);
                    out[1] = uint8_t(low[3]);
                    uint64_t bits = 0;
                    const int range = high[3] - low[3];
                    for (int i = 0; range && i < 16; ++i)
                    {
                        const int step = ((high[3] - px[i][3]) * 7 + range / 2) / range; // 0 = high … 7 = low
                        bits |= uint64_t(step == 0 ? 0 : step == 7 ? 1 : step + 1) << (3 * i);
                    }
                    for (int i = 0; i < 6; ++i)
                        out[2 + i] = uint8_t(bits >> (8 * i));
                }
                out += 8;
            }
            // The line through the colours: the box, turned to the way red and blue go along with green.
            int mean[3], with[3] = {};
            for (int k = 0; k < 3; ++k)
                mean[k] = (low[k] + high[k]) / 2;
            int lead = 1;
            for (int k = 0; k < 3; ++k)
                if (high[k] - low[k] > high[lead] - low[lead])
                    lead = k;
            for (int i = 0; i < 16; ++i)
                for (int k = 0; k < 3; ++k)
                    with[k] += (px[i][k] - mean[k]) * (px[i][lead] - mean[lead]);
            int a[3], z[3];
            for (int k = 0; k < 3; ++k)
            {
                const int in = (high[k] - low[k]) / 16;
                a[k] = high[k] - in;
                z[k] = low[k] + in;
                if (with[k] < 0)
                    std::swap(a[k], z[k]);
            }
            const auto narrow = [](const int *c) { return uint32_t((c[0] * 31 + 127) / 255 << 11 | (c[1] * 63 + 127) / 255 << 5 | (c[2] * 31 + 127) / 255); };
            uint32_t first = narrow(a), last = narrow(z);
            if (first < last)
                std::swap(first, last);
            out[0] = uint8_t(first); out[1] = uint8_t(first >> 8); out[2] = uint8_t(last); out[3] = uint8_t(last >> 8);
            uint8_t c[4][4];
            colours565(out, false, c);
            uint32_t bits = 0;
            for (int i = 0; first != last && i < 16; ++i)
            {
                int best = 1 << 30, take = 0;
                for (int n = 0; n < 4; ++n)
                {
                    int d = 0;
                    for (int k = 0; k < 3; ++k)
                        d += (px[i][k] - c[n][k]) * (px[i][k] - c[n][k]);
                    if (d < best)
                        best = d, take = n;
                }
                bits |= uint32_t(take) << (2 * i);
            }
            std::memcpy(out + 4, &bits, 4);
            out += 8;
        }
}

void addSmaller(SrTextureImage &image)
{
    const bool plain = image.format == VK_FORMAT_R8G8B8A8_UNORM || image.format == VK_FORMAT_B8G8R8A8_UNORM;
    const bool blocks = image.format == VK_FORMAT_BC2_UNORM_BLOCK || image.format == VK_FORMAT_BC3_UNORM_BLOCK;
    if (image.levels.size() != 1 || (!plain && !blocks)) // BC1 cut-outs and BC7 stay as they are
        return;
    uint32_t w = image.levels[0].width, h = image.levels[0].height;
    if (w == 16 && h == 1) // the measures of a shape, see draw_shape in the shader
        return;
    std::vector<Rgba> now, next;
    if (plain)
    {
        now.resize(size_t(w) * h);
        std::memcpy(now.data(), image.data.data() + image.levels[0].offset, now.size() * 4);
    }
    else
        unpackBlocks(image.data.data() + image.levels[0].offset, w, h, image.format, now);
    while (w > 1 || h > 1)
    {
        const uint32_t nw = std::max(1u, w / 2), nh = std::max(1u, h / 2);
        next.resize(size_t(nw) * nh);
        for (uint32_t y = 0; y < nh; ++y)
            for (uint32_t x = 0; x < nw; ++x)
            {
                const uint32_t x0 = std::min(x * 2, w - 1), x1 = std::min(x * 2 + 1, w - 1), y0 = std::min(y * 2, h - 1), y1 = std::min(y * 2 + 1, h - 1);
                const uint8_t *q[4] = {now[size_t(y0) * w + x0].c, now[size_t(y0) * w + x1].c, now[size_t(y1) * w + x0].c, now[size_t(y1) * w + x1].c};
                const uint32_t solid = uint32_t(q[0][3]) + q[1][3] + q[2][3] + q[3][3];
                Rgba &o = next[size_t(y) * nw + x];
                for (int k = 0; k < 3; ++k)
                    o.c[k] = uint8_t(solid ? (uint32_t(q[0][k]) * q[0][3] + uint32_t(q[1][k]) * q[1][3] + uint32_t(q[2][k]) * q[2][3] + uint32_t(q[3][k]) * q[3][3] + solid / 2) / solid
                                           : (uint32_t(q[0][k]) + q[1][k] + q[2][k] + q[3][k] + 2) / 4);
                o.c[3] = uint8_t((solid + 2) / 4);
            }
        now.swap(next);
        w = nw;
        h = nh;
        const size_t at = image.data.size(), bytes = plain ? now.size() * 4 : size_t((w + 3) / 4) * ((h + 3) / 4) * 16;
        image.data.resize(at + bytes);
        if (plain)
            std::memcpy(image.data.data() + at, now.data(), bytes);
        else
            packBlocks(now, w, h, image.format, image.data.data() + at);
        image.levels.push_back({w, h, at, bytes});
    }
}
}

// The dots of a painted car, with the smaller ones that go with them, in the form the card keeps in a quarter of the room.
static bool packCar(std::vector<uint8_t> &dots, uint32_t side, SrTextureImage &out)
{
    SrTextureImage plain;
    plain.format = VK_FORMAT_R8G8B8A8_UNORM;
    plain.levels = {{uint32_t(dots.size() / 4u / side), side, 0, dots.size()}};
    plain.data.swap(dots);
    addSmaller(plain);
    out.format = VK_FORMAT_BC3_UNORM_BLOCK;
    std::vector<Rgba> now;
    for (const SrTextureLevel &level : plain.levels)
    {
        now.resize(size_t(level.width) * level.height);
        std::memcpy(now.data(), plain.data.data() + level.offset, now.size() * 4);
        const size_t at = out.data.size(), bytes = size_t((level.width + 3) / 4) * ((level.height + 3) / 4) * 16;
        out.data.resize(at + bytes);
        packBlocks(now, level.width, level.height, out.format, out.data.data() + at);
        out.levels.push_back({level.width, level.height, at, bytes});
    }
    return true;
}

bool srLoadTexture(const std::wstring &path, SrTextureImage &out)
{
    std::vector<uint8_t> file;
    if (!readFile(path, file))
        return false;
    if (file.size() > 4 && std::memcmp(file.data(), "DDS ", 4) == 0)
        return readDds(file, out);
    int w = 0, h = 0, n = 0;
    stbi_uc *pixels = stbi_load_from_memory(file.data(), int(file.size()), &w, &h, &n, 4);
    if (!pixels)
        return false;
    out.format = VK_FORMAT_R8G8B8A8_UNORM;
    out.data.assign(pixels, pixels + size_t(w) * h * 4);
    out.levels = {{uint32_t(w), uint32_t(h), 0, out.data.size()}};
    stbi_image_free(pixels);
    // An opaque picture without alpha means 1.0 of the console, which is 128.
    if (n == 3 || n == 1)
        for (size_t i = 3; i < out.data.size(); i += 4)
            out.data[i] = 128;
    return true;
}

bool srSavePng(const std::wstring &path, const uint8_t *rgba, uint32_t width, uint32_t height)
{
    static const auto table = [] {
        std::array<uint32_t, 256> t{};
        for (uint32_t i = 0; i < 256; ++i)
        {
            uint32_t c = i;
            for (int k = 0; k < 8; ++k)
                c = (c & 1u) ? 0xEDB88320u ^ (c >> 1) : c >> 1;
            t[i] = c;
        }
        return t;
    }();
    std::vector<uint8_t> out = {0x89, 'P', 'N', 'G', 13, 10, 26, 10};
    const auto big = [](std::vector<uint8_t> &v, uint32_t x) { for (int s = 24; s >= 0; s -= 8) v.push_back(uint8_t(x >> s)); };
    const auto chunk = [&](const char *kind, const std::vector<uint8_t> &body) {
        big(out, uint32_t(body.size()));
        const size_t from = out.size();
        out.insert(out.end(), kind, kind + 4);
        out.insert(out.end(), body.begin(), body.end());
        uint32_t c = ~0u;
        for (size_t i = from; i < out.size(); ++i)
            c = table[(c ^ out[i]) & 255u] ^ (c >> 8);
        big(out, ~c);
    };
    std::vector<uint8_t> head;
    big(head, width);
    big(head, height);
    for (uint8_t b : {8, 6, 0, 0, 0})
        head.push_back(b);
    chunk("IHDR", head);
    std::vector<uint8_t> raw; // stored, not compressed: these files only live until the improved ones exist
    for (uint32_t y = 0; y < height; ++y)
    {
        raw.push_back(0);
        raw.insert(raw.end(), rgba + size_t(y) * width * 4, rgba + size_t(y + 1) * width * 4);
    }
    std::vector<uint8_t> z = {0x78, 0x01};
    uint32_t a = 1, b = 0;
    for (uint8_t v : raw)
    {
        a = (a + v) % 65521u;
        b = (b + a) % 65521u;
    }
    for (size_t at = 0; at < raw.size();)
    {
        const size_t part = std::min<size_t>(65535, raw.size() - at);
        z.push_back(at + part == raw.size());
        z.push_back(uint8_t(part));
        z.push_back(uint8_t(part >> 8));
        z.push_back(uint8_t(~part));
        z.push_back(uint8_t(~part >> 8));
        z.insert(z.end(), raw.begin() + ptrdiff_t(at), raw.begin() + ptrdiff_t(at + part));
        at += part;
    }
    big(z, (b << 16) | a);
    chunk("IDAT", z);
    chunk("IEND", {});
    FILE *f = _wfopen(path.c_str(), L"wb");
    if (!f)
        return false;
    const bool ok = fwrite(out.data(), 1, out.size(), f) == out.size();
    fclose(f);
    return ok;
}

// ---- video memory ----
namespace
{
constexpr uint32_t kVram = 4u << 20, kMask = kVram - 1u;

// Where each pixel of a page lies inside it, in units of the format (nibbles, bytes, halves or words).
struct PageMap
{
    uint32_t widthLog2 = 0, heightLog2 = 0, unitsLog2 = 0; std::vector<uint32_t> at;
    uint32_t blockWidthLog2 = 0, blockHeightLog2 = 0; uint8_t blocks[32] = {}; // the 32 blocks of a page, in the order of the picture
};
uint32_t unitBits(uint32_t psm)
{
    switch (psm)
    {
    case PSMT4: return 4;
    case PSMT8: return 8;
    case PSMCT16: case PSMCT16S: case PSMZ16: case PSMZ16S: return 16;
    default: return 32;
    }
}
template <uint32_t PSM> PageMap makePage()
{
    PageMap m;
    const auto d = get_data_structure(PSM);
    m.widthLog2 = d.page_width_log2;
    m.heightLog2 = d.page_height_log2;
    m.at.resize(size_t(1) << (m.widthLog2 + m.heightLog2));
    for (uint32_t y = 0; y < (1u << m.heightLog2); ++y)
        for (uint32_t x = 0; x < (1u << m.widthLog2); ++x)
            m.at[(size_t(y) << m.widthLog2) + x] = swizzle_PS2(x, y, 0, 2, PSM, kMask);
    m.unitsLog2 = unitBits(PSM) == 4 ? 14 : unitBits(PSM) == 8 ? 13 : unitBits(PSM) == 16 ? 12 : 11;
    m.blockWidthLog2 = d.block_width_log2;
    m.blockHeightLog2 = d.block_height_log2;
    const uint32_t across = m.widthLog2 - m.blockWidthLog2;
    for (uint32_t i = 0; i < 32u; ++i)
        m.blocks[i] = uint8_t(m.at[(size_t((i >> across) << m.blockHeightLog2) << m.widthLog2) + ((i & ((1u << across) - 1u)) << m.blockWidthLog2)] >> (m.unitsLog2 - 5u));
    return m;
}
const PageMap *pageMap(uint32_t psm)
{
    static const PageMap c32 = makePage<PSMCT32>(), c16 = makePage<PSMCT16>(), c16s = makePage<PSMCT16S>(), t8 = makePage<PSMT8>(), t4 = makePage<PSMT4>();
    switch (psm)
    {
    case PSMCT32: case PSMCT24: case PSMT8H: case PSMT4HL: case PSMT4HH: return &c32;
    case PSMCT16: return &c16;
    case PSMCT16S: return &c16s;
    case PSMT8: return &t8;
    case PSMT4: return &t4;
    default: return nullptr; // depth formats: never textures of the game's own
    }
}

// The block a pixel lies in: from the small table, thousands of times for each picture.
inline uint32_t blockOf(const PageMap &m, uint32_t psm, uint32_t base, uint32_t stride, uint32_t x, uint32_t y)
{
    if (psm == PSMT4 || psm == PSMT8)
        stride >>= 1;
    x &= 2047u;
    const uint32_t across = m.widthLog2 - m.blockWidthLog2;
    const uint32_t bx = (x & ((1u << m.widthLog2) - 1u)) >> m.blockWidthLog2, by = (y & ((1u << m.heightLog2) - 1u)) >> m.blockHeightLog2;
    return (base + (((y >> m.heightLog2) * stride + (x >> m.widthLog2)) << 5) + m.blocks[(by << across) + bx]) & 16383u;
}

// Calls f(address, column) for every pixel of a row, the address in units of the format.
template <typename F> inline void row(const PageMap &m, uint32_t psm, uint32_t base, uint32_t stride, uint32_t x0, uint32_t y, uint32_t width, F &&f)
{
    if (psm == PSMT4 || psm == PSMT8)
        stride >>= 1;
    const uint32_t units = (1u << (m.unitsLog2 + 9u)) - 1u; // 512 pages
    const uint32_t start = (base << (m.unitsLog2 - 5u)) + (((y >> m.heightLog2) * stride) << m.unitsLog2);
    const uint32_t *line = m.at.data() + (size_t(y & ((1u << m.heightLog2) - 1u)) << m.widthLog2);
    const uint32_t inPage = (1u << m.widthLog2) - 1u;
    for (uint32_t x = 0; x < width; ++x)
    {
        const uint32_t at = (x + x0) & 2047u;
        f((start + ((at >> m.widthLog2) << m.unitsLog2) + line[at & inPage]) & units, x);
    }
}

uint32_t color16(uint32_t c, const TEXABits &texa)
{
    const uint32_t r = (c & 31u) << 3, g = ((c >> 5) & 31u) << 3, b = ((c >> 10) & 31u) << 3;
    const uint32_t a = (c & 0x8000u) ? uint32_t(texa.TA1) : (texa.AEM && (c & 0x7FFFu) == 0u) ? 0u : uint32_t(texa.TA0);
    return r | (g << 8) | (b << 16) | (a << 24);
}
bool paletted(uint32_t psm) { return psm == PSMT8 || psm == PSMT4 || psm == PSMT8H || psm == PSMT4HL || psm == PSMT4HH; }
bool four(uint32_t psm) { return psm == PSMT4 || psm == PSMT4HL || psm == PSMT4HH; }
struct Timer
{
    uint64_t &total;
    std::chrono::steady_clock::time_point from = std::chrono::steady_clock::now();
    ~Timer() { total += uint64_t(std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - from).count()); }
};
}

static double seconds() { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); }

SrTextures::SrTextures(Vulkan::Device &device) : m_device(device), m_vram(kVram + 64), m_palettes(CLUTInstances), m_memo(4096), m_waiting(kBlocks), m_sent(1)
{
    for (uint32_t part = 0; part < kParts; ++part)
    {
        m_ids[part].resize(kBlocks);
        m_owner[part].resize(kBlocks);
    }
    if (std::getenv("SR_TEXCHECK"))
        m_shadow.resize(kVram + 64);
    // A quarter of the card's own memory, up to 2 GB.
    uint64_t own = 0;
    const auto &memory = m_device.get_memory_properties();
    for (uint32_t i = 0; i < memory.memoryHeapCount; ++i)
        if (memory.memoryHeaps[i].flags & VK_MEMORY_HEAP_DEVICE_LOCAL_BIT)
            own = std::max<uint64_t>(own, memory.memoryHeaps[i].size);
    m_most = m_top = std::clamp<uint64_t>(own / 4, uint64_t(384) << 20, uint64_t(2) << 30);
    // The game's own work comes first: these only take what it leaves.
    const unsigned threads = std::clamp(std::thread::hardware_concurrency() / 3u, 2u, 8u);
    for (unsigned i = 0; i < threads; ++i)
        m_loaders.emplace_back([this] {
            SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
            loadLoop();
        });
}

SrTextures::~SrTextures()
{
    {
        std::lock_guard<std::mutex> lock(m_lock);
        m_stop = true;
    }
    m_signal.notify_all();
    for (auto &t : m_loaders)
        t.join();
}

void SrTextures::open(const std::wstring &folder, const std::wstring &dump, bool use)
{
    m_use = use;
    m_dump = dump;
    std::error_code error;
    if (!m_dump.empty())
        std::filesystem::create_directories(m_dump, error);
    // Several folders, separated by |: what an earlier one has is not looked for in the later ones.
    for (size_t at = 0, end; at < folder.size(); at = end + 1u)
    {
        end = std::min(folder.find(L'|', at), folder.size());
        if (end > at)
            addFolder(folder.substr(at, end - at));
    }
    stats.files = uint32_t(m_entries.size());
    readParts();
}

static bool readName(const std::wstring &stem, SrTextureName &name)
{
    unsigned long long first = 0, second = 0;
    unsigned int bits = 0;
    int used = 0;
    if (swscanf(stem.c_str(), L"%llx-%llx-%x%n", &first, &second, &bits, &used) == 3 && size_t(used) == stem.size())
        name = {first, second, bits};
    else if (used = 0, swscanf(stem.c_str(), L"%llx-%x%n", &first, &bits, &used) == 2 && size_t(used) == stem.size())
        name = {first, 0, bits};
    else
        return false;
    return true;
}

// The same picture goes by several names, one for each way the game keeps it. iguais.txt: on each line the name
// of a file of the folder, then its other names.
void SrTextures::addNames(const std::wstring &folder, size_t before)
{
    std::wifstream file(std::filesystem::path(folder) / L"iguais.txt");
    std::wstring line;
    while (std::getline(file, line))
    {
        std::wistringstream words(line);
        std::wstring word;
        SrTextureName name;
        if (!(words >> word) || !readName(word, name))
            continue;
        const auto it = m_entries.find(name);
        if (it == m_entries.end())
            continue;
        Entry *entry = it->second.same ? it->second.same : &it->second;
        if (entry->folder != before) // an earlier folder has its own: the other names follow it only where they have none
            continue;
        while (words >> word)
            if (readName(word, name) && !m_entries.count(name))
                m_entries[name].same = entry, m_shapes[name.bits & 0x3FFFu] = 1;
    }
}

void SrTextures::addFolder(const std::wstring &given)
{
    // "folder\*": only its own files, not those of the folders inside.
    const bool flat = given.size() > 2u && given.compare(given.size() - 2u, 2u, L"\\*") == 0;
    const std::wstring folder = flat ? given.substr(0, given.size() - 2u) : given;
    const size_t before = m_entries.size();
    const bool look = folder.find(L"\\moderno\\") != std::wstring::npos;
    m_look = m_look || look;
    const bool space = folder.find(L"\\moderno\\espaco") != std::wstring::npos;
    std::error_code error;
    for (std::filesystem::recursive_directory_iterator it(folder, std::filesystem::directory_options::skip_permission_denied, error), end; !error && it != end; it.increment(error))
    {
        if (!it->is_regular_file(error))
        {
            if (flat)
                it.disable_recursion_pending();
            continue;
        }
        const auto ext = it->path().extension().wstring();
        const bool dds = _wcsicmp(ext.c_str(), L".dds") == 0;
        if (!dds && _wcsicmp(ext.c_str(), L".png") != 0)
            continue;
        SrTextureName name;
        const std::wstring stem = it->path().stem().wstring();
        if (dds && stem.size() == 7 && stem.compare(0, 6, L"sombra") == 0 && stem[6] >= L'1' && stem[6] <= L'4')
        {
            Entry &shadow = m_shadows[stem[6] - L'0'];
            if (shadow.path.empty())
                shadow.path = it->path().wstring();
            continue;
        }
        if (const size_t wave = stem.find(L'~'); wave != std::wstring::npos && wave + 2 == stem.size() && stem[wave + 1] >= L'1' && stem[wave + 1] <= L'9' && readName(stem.substr(0, wave), name))
        {
            Living &living = m_living[name]; // one of the pictures of something that moves
            const size_t number = size_t(stem[wave + 1] - L'1');
            while (living.more.size() <= number)
                living.more.emplace_back();
            if (living.more[number].path.empty())
                living.more[number].path = it->path().wstring(), living.more[number].living = &living;
            continue;
        }
        if (!readName(stem, name))
            continue; // names of another console, or levels of detail of their own
        Entry &entry = m_entries[name];
        m_shapes[name.bits & 0x3FFFu] = 1;
        if (entry.same)
            continue;
        if (entry.path.empty() || (dds && entry.folder == before))
        {
            entry.path = it->path().wstring();
            entry.folder = before;
            entry.look = look, entry.space = space;
        }
    }
    for (auto &item : m_living)
        if (const auto it = m_entries.find(item.first); it != m_entries.end())
            it->second.living = &item.second;
    addNames(folder, before);
}

void SrTextures::setUse(bool use)
{
    if (use != m_use)
        ++m_generation;
    m_use = use;
}

void SrTextures::touch(uint32_t psm, uint32_t base, uint32_t stride, uint32_t x, uint32_t y, uint32_t width, uint32_t height)
{
    const PageMap &map = *pageMap(psm);
    ++m_stamp;
    if (psm == PSMT4 || psm == PSMT8)
        stride >>= 1;
    // A picture that does not start at a page boundary spills into the next page.
    const uint32_t extra = (base & 31u) ? 1u : 0u;
    for (uint32_t py = y >> map.heightLog2; py <= (y + height - 1u) >> map.heightLog2; ++py)
        for (uint32_t px = x >> map.widthLog2; px <= (x + width - 1u) >> map.widthLog2; ++px)
            for (uint32_t e = 0; e <= extra; ++e)
                m_blocks[((base >> 5) + py * stride + px + e) & 511u] = m_stamp;
}

uint64_t SrTextures::newest(const TextureDescriptor &desc, uint32_t width, uint32_t height) const
{
    const uint32_t psm = desc.tex0.desc.PSM, base = desc.tex0.desc.TBP0;
    const PageMap &map = *pageMap(psm);
    uint32_t stride = desc.tex0.desc.TBW;
    if (psm == PSMT4 || psm == PSMT8)
        stride >>= 1;
    const uint32_t extra = (base & 31u) ? 1u : 0u;
    uint64_t last = 0;
    for (uint32_t py = 0; py <= (height - 1u) >> map.heightLog2; ++py)
        for (uint32_t px = 0; px <= ((width - 1u) >> map.widthLog2) + extra; ++px)
            last = std::max(last, m_blocks[((base >> 5) + py * stride + px) & 511u]);
    return last;
}

namespace
{
// Which parts of each word a format fills.
uint32_t partsOf(uint32_t psm) { return psm == PSMCT24 ? 1u : psm == PSMT8H ? 6u : psm == PSMT4HL ? 2u : psm == PSMT4HH ? 4u : 7u; }
constexpr uint32_t kPartMask[3] = {0x00FFFFFFu, 0x0F000000u, 0xF0000000u};
uint64_t ofPart(uint64_t id, uint32_t part) { return id + part * 0xD1B54A32D192ED03ull; }
uint64_t mixed(uint64_t a, uint64_t b) { return avalanche((a ^ _rotl64(b, 31)) * 0x9E3779B97F4A7C15ull + b); }

void putPixels(uint8_t *vram, const PageMap *map, const CopyDescriptor &copy)
{
    const uint32_t psm = copy.bitbltbuf.desc.DPSM, base = copy.bitbltbuf.desc.DBP, stride = copy.bitbltbuf.desc.DBW;
    const uint32_t x0 = copy.trxpos.desc.DSAX, y0 = copy.trxpos.desc.DSAY, width = copy.trxreg.desc.RRW, height = copy.trxreg.desc.RRH;
    const uint8_t *from = static_cast<const uint8_t *>(copy.host_data);
    for (uint32_t y = 0; y < height; ++y)
    {
        const uint32_t line = (y + y0) & 2047u;
        const size_t first = size_t(y) * width;
        switch (psm)
        {
        case PSMCT32:
            row(*map, psm, base, stride, x0, line, width, [&](uint32_t at, uint32_t x) { std::memcpy(vram + at * 4, from + (first + x) * 4, 4); });
            break;
        case PSMCT24:
            row(*map, psm, base, stride, x0, line, width, [&](uint32_t at, uint32_t x) { std::memcpy(vram + at * 4, from + (first + x) * 3, 3); });
            break;
        case PSMCT16: case PSMCT16S:
            row(*map, psm, base, stride, x0, line, width, [&](uint32_t at, uint32_t x) { std::memcpy(vram + at * 2, from + (first + x) * 2, 2); });
            break;
        case PSMT8:
            row(*map, psm, base, stride, x0, line, width, [&](uint32_t at, uint32_t x) { vram[at] = from[first + x]; });
            break;
        case PSMT8H:
            row(*map, psm, base, stride, x0, line, width, [&](uint32_t at, uint32_t x) { vram[at * 4 + 3] = from[first + x]; });
            break;
        default:
        {
            const auto nibble = [&](uint32_t x) { const size_t n = first + x; return uint8_t((from[n >> 1] >> ((n & 1u) * 4u)) & 15u); };
            if (psm == PSMT4)
                row(*map, psm, base, stride, x0, line, width, [&](uint32_t at, uint32_t x) {
                    uint8_t &b = vram[at >> 1];
                    b = (at & 1u) ? uint8_t((b & 0x0Fu) | (nibble(x) << 4)) : uint8_t((b & 0xF0u) | nibble(x)); });
            else if (psm == PSMT4HL)
                row(*map, psm, base, stride, x0, line, width, [&](uint32_t at, uint32_t x) { uint8_t &b = vram[at * 4 + 3]; b = uint8_t((b & 0xF0u) | nibble(x)); });
            else
                row(*map, psm, base, stride, x0, line, width, [&](uint32_t at, uint32_t x) { uint8_t &b = vram[at * 4 + 3]; b = uint8_t((b & 0x0Fu) | (nibble(x) << 4)); });
        }
        }
    }
}
}

// Puts one block in place, if it was only noted so far.
void SrTextures::fetch(uint32_t block)
{
    if (!m_waiting[block])
        return;
    m_waiting[block] = 0;
    uint32_t *words = reinterpret_cast<uint32_t *>(m_vram.data() + size_t(block) * 256u);
    for (uint32_t part = 0; part < kParts; ++part)
    {
        const Owner owner = m_owner[part][block];
        if (!owner.sent)
            continue;
        uint32_t mask = kPartMask[part];
        for (uint32_t other = part + 1u; other < kParts; ++other)
            if (m_owner[other][block].sent == owner.sent)
                mask |= kPartMask[other];
        const Sent &sent = m_sent[owner.sent];
        const PageMap &map = *pageMap(sent.psm);
        const uint32_t bw = sent.blockWidth, bh = sent.blockHeight;
        const size_t first = size_t(owner.block / sent.across) * bh * sent.width + size_t(owner.block % sent.across) * bw;
        alignas(16) uint32_t filled[64] = {};
        uint8_t *out = reinterpret_cast<uint8_t *>(filled);
        const uint8_t *from = sent.data.data();
        const auto each = [&](auto &&f) {
            for (uint32_t y = 0; y < bh; ++y)
            {
                const uint32_t *line = map.at.data() + (size_t(y) << map.widthLog2);
                for (uint32_t x = 0; x < bw; ++x)
                    f(line[x], first + size_t(y) * sent.width + x);
            } };
        const auto nibble = [&](size_t n) { return uint8_t((from[n >> 1] >> ((n & 1u) * 4u)) & 15u); };
        switch (sent.psm)
        {
        case PSMCT32: each([&](uint32_t at, size_t n) { std::memcpy(out + at * 4, from + n * 4, 4); }); break;
        case PSMCT24: each([&](uint32_t at, size_t n) { std::memcpy(out + at * 4, from + n * 3, 3); }); break;
        case PSMCT16: case PSMCT16S: each([&](uint32_t at, size_t n) { std::memcpy(out + at * 2, from + n * 2, 2); }); break;
        case PSMT8: each([&](uint32_t at, size_t n) { out[at] = from[n]; }); break;
        case PSMT4: each([&](uint32_t at, size_t n) { out[at >> 1] |= uint8_t(nibble(n) << ((at & 1u) * 4u)); }); break;
        case PSMT8H: each([&](uint32_t at, size_t n) { out[at * 4 + 3] = from[n]; }); break;
        case PSMT4HL: each([&](uint32_t at, size_t n) { out[at * 4 + 3] = nibble(n); }); break;
        default: each([&](uint32_t at, size_t n) { out[at * 4 + 3] = uint8_t(nibble(n) << 4); }); break;
        }
        for (uint32_t i = 0; i < 64; ++i)
            words[i] = (words[i] & ~mask) | (filled[i] & mask);
        for (uint32_t other = part; other < kParts; ++other)
            if (m_owner[other][block].sent == owner.sent)
                release(m_owner[other][block]);
    }
}

SrTextures::Memory SrTextures::take()
{
    for (uint32_t block = 0; block < kBlocks; ++block)
        fetch(block);
    Memory all;
    all.vram = std::move(m_vram);
    for (uint32_t part = 0; part < kParts; ++part)
        all.ids[part] = std::move(m_ids[part]);
    all.known = std::move(m_known);
    all.stamp = m_stamp;
    return all;
}

const std::vector<uint8_t> &SrTextures::give(Memory &&memory)
{
    m_vram = std::move(memory.vram);
    for (uint32_t part = 0; part < kParts; ++part)
        m_ids[part] = std::move(memory.ids[part]);
    m_known = std::move(memory.known);
    m_stamp = memory.stamp + 1u;
    for (uint64_t &page : m_blocks)
        page = m_stamp;
    return m_vram;
}

void SrTextures::release(Owner &owner)
{
    if (owner.sent && --m_sent[owner.sent].left == 0)
        m_free.push_back(owner.sent);
    owner = {};
}

// Calls f(block) for each block of a texture, in the order of the picture.
template <typename F> void SrTextures::eachBlock(const TextureDescriptor &desc, uint32_t width, uint32_t height, F &&f)
{
    const uint32_t psm = desc.tex0.desc.PSM;
    const PageMap &map = *pageMap(psm);
    const uint32_t base = desc.tex0.desc.TBP0, across = map.widthLog2 - map.blockWidthLog2, inPage = (1u << across) - 1u, down = map.heightLog2 - map.blockHeightLog2;
    const uint32_t stride = (psm == PSMT4 || psm == PSMT8) ? uint32_t(desc.tex0.desc.TBW) >> 1 : uint32_t(desc.tex0.desc.TBW);
    const uint32_t wide = (width + (1u << map.blockWidthLog2) - 1u) >> map.blockWidthLog2, high = (height + (1u << map.blockHeightLog2) - 1u) >> map.blockHeightLog2;
    for (uint32_t y = 0; y < high; ++y)
    {
        const uint32_t start = base + (((y >> down) * stride) << 5);
        const uint8_t *const line = map.blocks + ((y & ((1u << down) - 1u)) << across);
        for (uint32_t x = 0; x < wide; ++x)
            f((start + ((x >> across) << 5) + line[x & inPage]) & 16383u);
    }
}

namespace
{
// SR_TEXSTEPS=n: every n pictures shown, one is told step by step (what is sent to the memory and what is looked at).
uint64_t g_stepFrame = 0;
bool telling()
{
    static const uint64_t every = std::getenv("SR_TEXSTEPS") ? std::strtoull(std::getenv("SR_TEXSTEPS"), nullptr, 10) : 0;
    return every && g_stepFrame % every < 2;
}
}

void SrTextures::upload(const CopyDescriptor &copy)
{
    if (telling())
        std::fprintf(stderr, "[step] %llu send psm=%x base=%x stride=%u at %u,%u size %ux%u\n", static_cast<unsigned long long>(g_stepFrame), uint32_t(copy.bitbltbuf.desc.DPSM), uint32_t(copy.bitbltbuf.desc.DBP),
                     uint32_t(copy.bitbltbuf.desc.DBW), uint32_t(copy.trxpos.desc.DSAX), uint32_t(copy.trxpos.desc.DSAY), uint32_t(copy.trxreg.desc.RRW), uint32_t(copy.trxreg.desc.RRH));
    if (copy.host_data_size < copy.host_data_size_required)
        return; // the rest is on its way
    Timer timer{stats.inUpload};
    ++stats.uploads;
    stats.bytes += copy.host_data_size_required;
    const uint32_t psm = copy.bitbltbuf.desc.DPSM, base = copy.bitbltbuf.desc.DBP, stride = copy.bitbltbuf.desc.DBW;
    const uint32_t x0 = copy.trxpos.desc.DSAX, y0 = copy.trxpos.desc.DSAY, width = copy.trxreg.desc.RRW, height = copy.trxreg.desc.RRH;
    const PageMap *map = pageMap(psm);
    if (!map || width == 0 || height == 0)
        return;
    if (!m_shadow.empty())
        putPixels(m_shadow.data(), map, copy);
    const auto d = get_data_structure(psm);
    const uint32_t bw = 1u << d.block_width_log2, bh = 1u << d.block_height_log2;
    const uint32_t parts = partsOf(psm);
    const auto blockAt = [&](uint32_t x, uint32_t y) { return blockOf(*map, psm, base, stride, x, y & 2047u); };
    const bool whole = ((x0 | width) & (bw - 1u)) == 0u && ((y0 | height) & (bh - 1u)) == 0u && x0 + width <= 2048u && y0 + height <= 2048u;
    if (!whole)
    {
        // A few pixels, or an odd size: straight into place.
        const uint32_t x1 = x0 + width - 1u, y1 = y0 + height - 1u;
        m_key.clear();
        for (uint32_t y = y0 & ~(bh - 1u); y <= y1; y += bh)
            for (uint32_t x = x0 & ~(bw - 1u); x <= x1; x += bw)
                m_key.push_back(blockAt(x, y));
        for (const uint64_t block : m_key)
            fetch(uint32_t(block));
        std::vector<uint8_t> &old = m_texels;
        const bool few = m_key.size() <= 16u;
        if (few)
        {
            old.resize(m_key.size() * 256u);
            for (size_t i = 0; i < m_key.size(); ++i)
                std::memcpy(old.data() + i * 256u, m_vram.data() + m_key[i] * 256u, 256u);
        }
        putPixels(m_vram.data(), map, copy);
        bool changed = !few;
        const uint64_t sent = few ? 0u : mixed(mixed(srHash64(copy.host_data, copy.host_data_size_required), uint64_t(psm) | (uint64_t(base) << 8) | (uint64_t(stride) << 24)),
                                              uint64_t(x0) | (uint64_t(y0) << 16) | (uint64_t(width) << 32) | (uint64_t(height) << 48));
        for (size_t i = 0; i < m_key.size(); ++i)
            if (!few || std::memcmp(old.data() + i * 256u, m_vram.data() + m_key[i] * 256u, 256u) != 0)
            {
                changed = true;
                for (uint32_t part = 0; part < kParts; ++part)
                    if (parts >> part & 1u)
                        m_ids[part][m_key[i]] = few ? mixed(srHash64(m_vram.data() + m_key[i] * 256u, 256u), part) : mixed(mixed(m_ids[part][m_key[i]], sent), i);
            }
        if (changed)
            touch(psm, base, stride, x0, y0, width, height);
        else
            ++stats.same;
        return;
    }

    const uint32_t across = width / bw, count = across * (height / bh);
    const uint64_t name = mixed(srHash64(copy.host_data, copy.host_data_size_required), uint64_t(psm) | (uint64_t(width) << 8) | (uint64_t(height) << 24));
    m_key.resize(count);
    bool changed = false;
    for (uint32_t k = 0; k < count; ++k)
    {
        const uint32_t block = blockAt(x0 + (k % across) * bw, y0 + (k / across) * bh);
        m_key[k] = block;
        const uint64_t id = mixed(name, k);
        for (uint32_t part = 0; part < kParts; ++part)
            changed |= (parts >> part & 1u) && m_ids[part][block] != ofPart(id, part);
    }
    if (!changed)
    {
        ++stats.same;
        return;
    }
    uint32_t slot;
    if (m_free.empty())
    {
        slot = uint32_t(m_sent.size());
        m_sent.emplace_back();
    }
    else
    {
        slot = m_free.back();
        m_free.pop_back();
    }
    {
        Sent &sent = m_sent[slot];
        const uint8_t *from = static_cast<const uint8_t *>(copy.host_data);
        sent.data.assign(from, from + copy.host_data_size_required);
        sent.psm = psm;
        sent.width = width;
        sent.blockWidth = bw;
        sent.blockHeight = bh;
        sent.across = across;
        sent.left = 1; // held until every block is noted
    }
    for (uint32_t k = 0; k < count; ++k)
    {
        const uint32_t block = uint32_t(m_key[k]);
        const uint64_t id = mixed(name, k);
        for (uint32_t part = 0; part < kParts; ++part)
        {
            if (!(parts >> part & 1u))
                continue;
            release(m_owner[part][block]);
            m_owner[part][block] = {slot, k};
            ++m_sent[slot].left;
            m_ids[part][block] = ofPart(id, part);
        }
        m_waiting[block] = 1;
    }
    Owner held{slot, 0};
    release(held);
    touch(psm, base, stride, x0, y0, width, height);
}

void SrTextures::move(const CopyDescriptor &copy)
{
    const uint32_t from = copy.bitbltbuf.desc.SPSM, to = copy.bitbltbuf.desc.DPSM;
    const PageMap *a = pageMap(from), *b = pageMap(to);
    if (!a || !b || from != to || unitBits(from) != unitBits(to))
        return;
    Timer timer{stats.nanos};
    const uint32_t width = copy.trxreg.desc.RRW, height = copy.trxreg.desc.RRH, bytes = unitBits(from) / 8u;
    std::vector<uint32_t> line(width);
    if (width == 0 || height == 0)
        return;
    touch(to, copy.bitbltbuf.desc.DBP, copy.bitbltbuf.desc.DBW, copy.trxpos.desc.DSAX, copy.trxpos.desc.DSAY, width, height);
    // Rare: everything in place first, and nothing of it is known by name afterwards.
    for (uint32_t block = 0; block < kBlocks; ++block)
        fetch(block);
    for (uint32_t pass = 0; pass < (m_shadow.empty() ? 1u : 2u); ++pass)
    {
    uint8_t *vram = pass ? m_shadow.data() : m_vram.data();
    for (uint32_t y = 0; y < height; ++y)
    {
        row(*a, from, copy.bitbltbuf.desc.SBP, copy.bitbltbuf.desc.SBW, copy.trxpos.desc.SSAX, (y + copy.trxpos.desc.SSAY) & 2047u, width, [&](uint32_t at, uint32_t x) {
            if (bytes == 0) line[x] = (vram[at >> 1] >> ((at & 1u) * 4u)) & 15u;
            else { line[x] = 0; std::memcpy(&line[x], vram + size_t(at) * bytes, bytes); } });
        const uint32_t keep = to == PSMCT24 ? 0xFF000000u : to == PSMT8H ? 0x00FFFFFFu : to == PSMT4HL ? 0xF0FFFFFFu : to == PSMT4HH ? 0x0FFFFFFFu : 0u;
        row(*b, to, copy.bitbltbuf.desc.DBP, copy.bitbltbuf.desc.DBW, copy.trxpos.desc.DSAX, (y + copy.trxpos.desc.DSAY) & 2047u, width, [&](uint32_t at, uint32_t x) {
            if (bytes == 0) { uint8_t &v = vram[at >> 1]; v = (at & 1u) ? uint8_t((v & 0x0Fu) | (line[x] << 4)) : uint8_t((v & 0xF0u) | line[x]); }
            else if (bytes == 4) { uint32_t v; std::memcpy(&v, vram + size_t(at) * 4, 4); v = (v & keep) | (line[x] & ~keep); std::memcpy(vram + size_t(at) * 4, &v, 4); }
            else std::memcpy(vram + size_t(at) * bytes, &line[x], bytes); });
    }
    }
    const uint32_t shift = b->unitsLog2 - 5u;
    for (uint32_t y = 0; y < height; ++y)
        row(*b, to, copy.bitbltbuf.desc.DBP, copy.bitbltbuf.desc.DBW, copy.trxpos.desc.DSAX, (y + copy.trxpos.desc.DSAY) & 2047u, width, [&](uint32_t at, uint32_t) {
            for (uint32_t part = 0; part < kParts; ++part)
                m_ids[part][at >> shift] = mixed(m_stamp, (uint64_t(at >> shift) << 2) | part | (uint64_t(1) << 40)); });
}

void SrTextures::palette(uint32_t instance, const PaletteUploadDescriptor &desc)
{
    Timer timer{stats.inPalette};
    ++stats.palettes;
    Palette &p = m_palettes[instance];
    const uint32_t before = instance == m_lastPalette ? p.base : desc.incoming_clut_instance;
    if (before != instance && before < m_palettes.size())
        std::memcpy(p.entry, m_palettes[before].entry, sizeof(p.entry));
    p.base = before;
    m_lastPalette = instance;
    const uint32_t cpsm = desc.tex0.desc.CPSM, csa = desc.tex0.desc.CSA, base = desc.tex0.desc.CBP;
    const bool lines = desc.tex0.desc.CSM == TEX0Bits::CSM_LAYOUT_LINE;
    const uint32_t count = four(desc.tex0.desc.PSM) ? 16u : 256u;
    const PageMap *map = pageMap(cpsm);
    if (!map)
        return;
    const uint8_t *vram = m_vram.data();
    const uint32_t shift = map->unitsLog2 - 5u;
    for (uint32_t i = 0; i < count; ++i)
    {
        uint32_t x, y, stride = 1;
        if (lines)
        {
            x = desc.texclut.desc.COU * TEX0Bits::COU_SCALE + i;
            y = desc.texclut.desc.COV;
            stride = desc.texclut.desc.CBW;
        }
        else if (count == 16)
        {
            x = i & 7u;
            y = i >> 3;
        }
        else
        {
            x = (i & 7u) | ((i >> 1) & 8u);
            y = ((i >> 3) & 1u) | ((i >> 4) & 14u);
        }
        row(*map, cpsm, base, stride, x, y, 1, [&](uint32_t at, uint32_t) {
            const uint32_t slot = csa * 16u + i;
            fetch(at >> shift);
            if (cpsm == PSMCT32)
            {
                uint32_t c;
                std::memcpy(&c, vram + size_t(at) * 4, 4);
                p.entry[slot & 255u] = uint16_t(c);
                p.entry[256u + (slot & 255u)] = uint16_t(c >> 16);
            }
            else
                std::memcpy(&p.entry[slot & 511u], vram + size_t(at) * 2, 2);
        });
    }
}

void SrTextures::paletteColors(const TextureDescriptor &desc, uint32_t colors[256])
{
    const Palette &p = m_palettes[desc.palette_bank % m_palettes.size()];
    const uint32_t csa = desc.tex0.desc.CSA, count = four(desc.tex0.desc.PSM) ? 16u : 256u;
    for (uint32_t i = 0; i < count; ++i)
    {
        const uint32_t slot = csa * 16u + i;
        if (desc.tex0.desc.CPSM == PSMCT32)
            colors[i] = uint32_t(p.entry[slot & 255u]) | (uint32_t(p.entry[256u + (slot & 255u)]) << 16);
        else
            colors[i] = color16(p.entry[slot & 511u], desc.texa.desc);
    }
}

// One byte per pixel for palette formats, else the colour as the console sees it.
void SrTextures::readTexels(const TextureDescriptor &desc, uint32_t width, uint32_t height, const uint8_t *vram)
{
    const uint32_t psm = desc.tex0.desc.PSM;
    const PageMap &map = *pageMap(psm);
    m_texels.resize(size_t(width) * height * (paletted(psm) ? 1 : 4));
    for (uint32_t y = 0; y < height; ++y)
    {
        uint8_t *out = m_texels.data() + size_t(y) * width * (paletted(psm) ? 1 : 4);
        const auto each = [&](auto &&f) { row(map, psm, desc.tex0.desc.TBP0, desc.tex0.desc.TBW, 0, y, width, f); };
        switch (psm)
        {
        case PSMT8: each([&](uint32_t at, uint32_t x) { out[x] = vram[at]; }); break;
        case PSMT4: each([&](uint32_t at, uint32_t x) { out[x] = (vram[at >> 1] >> ((at & 1u) * 4u)) & 15u; }); break;
        case PSMT8H: each([&](uint32_t at, uint32_t x) { out[x] = vram[at * 4 + 3]; }); break;
        case PSMT4HL: each([&](uint32_t at, uint32_t x) { out[x] = vram[at * 4 + 3] & 15u; }); break;
        case PSMT4HH: each([&](uint32_t at, uint32_t x) { out[x] = vram[at * 4 + 3] >> 4; }); break;
        case PSMCT32: each([&](uint32_t at, uint32_t x) { std::memcpy(out + x * 4, vram + at * 4, 4); }); break;
        case PSMCT24: each([&](uint32_t at, uint32_t x) {
            uint32_t c;
            std::memcpy(&c, vram + at * 4, 4);
            c &= 0xFFFFFFu;
            c |= (desc.texa.desc.AEM && c == 0u ? 0u : uint32_t(desc.texa.desc.TA0)) << 24;
            std::memcpy(out + x * 4, &c, 4); }); break;
        default: each([&](uint32_t at, uint32_t x) {
            uint16_t c;
            std::memcpy(&c, vram + at * 2, 2);
            const uint32_t full = color16(c, desc.texa.desc);
            std::memcpy(out + x * 4, &full, 4); }); break;
        }
    }
}

SrTextureName SrTextures::nameOf(const TextureDescriptor &desc, uint32_t width, uint32_t height, const uint32_t *colors)
{
    const uint32_t psm = desc.tex0.desc.PSM;
    SrTextureName name;
    if (colors)
        name.palette = srHash64(colors, four(psm) ? 64 : 1024);
    name.bits = psm | (uint32_t(desc.tex0.desc.TW) << 6) | (uint32_t(desc.tex0.desc.TH) << 10) | (uint32_t(desc.tex0.desc.TCC) << 14);
    if (!colors && psm != PSMCT32)
        name.bits |= (uint32_t(desc.texa.desc.TA0) << 15) | (uint32_t(desc.texa.desc.AEM) << 23) | (uint32_t(desc.texa.desc.TA1) << 24);
    // The picture itself is only looked at again when its memory changed.
    const uint64_t key = uint64_t(desc.tex0.desc.TBP0) | (uint64_t(desc.tex0.desc.TBW) << 14) | (uint64_t(name.bits) << 20);
    const uint64_t stamp = newest(desc, width, height);
    Memo &memo = m_memo[((key * 0x9E3779B97F4A7C15ull) >> 40) & (m_memo.size() - 1u)];
    if (memo.key == key && memo.stamp == stamp)
    {
        name.texture = memo.texture;
        return name;
    }
    Timer timer{stats.inHash};
    const uint32_t parts = partsOf(psm);
    m_key.resize(size_t((width + 7u) >> 3) * ((height + 7u) >> 3) + 8u);
    uint64_t *at = m_key.data();
    if (parts == 7u)
        eachBlock(desc, width, height, [&](uint32_t block) { *at++ = m_ids[0][block] ^ _rotl64(m_ids[1][block], 21) ^ _rotl64(m_ids[2][block], 42); });
    else
        eachBlock(desc, width, height, [&](uint32_t block) {
            uint64_t id = 0;
            for (uint32_t part = 0; part < kParts; ++part)
                if (parts >> part & 1u)
                    id = mixed(id, m_ids[part][block]);
            *at++ = id; });
    *at++ = name.bits;
    *at++ = uint64_t(width) | (uint64_t(parts) << 32);
    const uint64_t content = srHash64(m_key.data(), size_t(at - m_key.data()) * 8u);
    const auto known = m_known.find(content);
    if (known != m_known.end())
        name.texture = known->second;
    else
    {
        ++stats.hashed;
        eachBlock(desc, width, height, [&](uint32_t block) { fetch(block); });
        name.texture = contentName(desc, width, height, m_vram.data());
        static const bool say = std::getenv("SR_TEXHASH") != nullptr; // which pictures are made anew all the time
        if (say)
            std::fprintf(stderr, "[hash] %ux%u psm=%x at %x/%u %016llx\n", width, height, psm, uint32_t(desc.tex0.desc.TBP0), uint32_t(desc.tex0.desc.TBW), static_cast<unsigned long long>(name.texture));
        if (m_known.size() > 60000u)
            m_known.clear();
        m_known.emplace(content, name.texture);
    }
    if (!m_shadow.empty() && contentName(desc, width, height, m_shadow.data()) != name.texture)
        ++stats.wrong;
    memo = {key, stamp, name.texture};
    return name;
}

// The hash PCSX2 gives to the picture.
uint64_t SrTextures::contentName(const TextureDescriptor &desc, uint32_t width, uint32_t height, const uint8_t *vram)
{
    const uint32_t psm = desc.tex0.desc.PSM;
    const auto d = get_data_structure(psm);
    const uint32_t bw = 1u << d.block_width_log2, bh = 1u << d.block_height_log2;
    const bool whole = (psm == PSMCT32 || psm == PSMCT16 || psm == PSMCT16S || psm == PSMT8 || psm == PSMT4) && width >= bw && height >= bh;
    if (whole)
    {
        // The blocks as they lie in video memory, in the order of the picture.
        m_texels.resize(size_t(width / bw) * (height / bh) * 256);
        uint8_t *out = m_texels.data();
        eachBlock(desc, width, height, [&](uint32_t block) {
            std::memcpy(out, vram + size_t(block) * 256, 256);
            out += 256; });
    }
    else
        readTexels(desc, width, height, vram);
    return srHash64(m_texels.data(), m_texels.size());
}

void SrTextures::dump(const TextureDescriptor &desc, const SrTextureName &name, uint32_t width, uint32_t height, const uint32_t *colors)
{
    if (!m_dumped.insert(name).second)
        return;
    eachBlock(desc, width, height, [&](uint32_t block) { fetch(block); });
    readTexels(desc, width, height, m_vram.data());
    m_pixels.resize(size_t(width) * height);
    for (size_t i = 0; i < m_pixels.size(); ++i)
    {
        if (colors)
            m_pixels[i] = colors[m_texels[i]];
        else
            std::memcpy(&m_pixels[i], m_texels.data() + i * 4, 4);
    }
    wchar_t file[96];
    if (colors)
        swprintf(file, 96, L"\\%llx-%llx-%08x.png", (unsigned long long)name.texture, (unsigned long long)name.palette, name.bits);
    else
        swprintf(file, 96, L"\\%llx-%08x.png", (unsigned long long)name.texture, name.bits);
    if (srSavePng(m_dump + file, reinterpret_cast<const uint8_t *>(m_pixels.data()), width, height))
        ++stats.dumped;
}

void SrTextures::setButtons(const std::wstring &folder)
{
    Buttons *next = nullptr;
    if (!folder.empty())
    {
        const auto known = m_buttonSets.find(folder);
        next = &m_buttonSets[folder];
        if (known == m_buttonSets.end())
        {
            std::error_code error;
            for (std::filesystem::directory_iterator it(folder.substr(0, folder.find(L'|')), error), end; // "|" and a number: read again
                  !error && it != end; it.increment(error))
            {
                SrTextureName name;
                const auto ext = it->path().extension().wstring();
                if ((_wcsicmp(ext.c_str(), L".png") == 0 || _wcsicmp(ext.c_str(), L".dds") == 0) && readName(it->path().stem().wstring(), name))
                    (*next)[name].path = it->path().wstring(), m_shapes[name.bits & 0x3FFFu] = 1;
            }
        }
        if (next->empty())
            next = nullptr;
    }
    if (next == m_buttons)
        return;
    m_buttonsBefore = next ? m_buttons : nullptr;
    m_buttons = next;
    // Those on the screen now are needed at once.
    if (m_buttons && m_buttonsBefore)
        for (auto &item : *m_buttonsBefore)
            if (item.second.state == State::Loaded && item.second.used + 120 >= m_frame)
            {
                const auto it = m_buttons->find(item.first);
                if (it != m_buttons->end())
                    ask(it->second);
            }
    ++m_generation;
}

void SrTextures::ask(Entry &entry)
{
    entry.used = m_frame;
    if (entry.state != State::Known)
        return;
    entry.state = State::Asked;
    std::lock_guard<std::mutex> lock(m_lock);
    m_wanted.push_front(&entry);
    m_signal.notify_one();
}

Vulkan::ImageHandle SrTextures::button(const SrTextureName &name)
{
    for (Buttons *set : {m_buttons, m_buttonsBefore})
    {
        if (!set)
            continue;
        auto it = set->find(name);
        if (it == set->end())
        {
            SrTextureName other = name;
            other.bits ^= 1u << 14;
            it = set->find(other);
        }
        if (it == set->end())
            return {};
        Entry &entry = it->second;
        if (set == m_buttons)
            ask(entry);
        if (entry.state == State::Loaded)
        {
            entry.used = m_frame;
            return entry.texture;
        }
    }
    return {};
}

void SrTextures::drop(Entry *&entry)
{
    if (!entry)
        return;
    if (entry->state == State::Asked)
        entry->dead = true; // it is with the loading threads: thrown away when it comes
    else
    {
        m_memory -= entry->memory;
        entry->texture = {};
        entry->memory = 0;
        entry->state = State::Known;
    }
    entry = nullptr;
}

void SrTextures::setPaint(const std::vector<SrTextureName> &names, std::vector<uint8_t> &rgba, uint32_t side, bool dull)
{
    if (names.empty())
        return;
    Coat *coat = nullptr;
    if (const auto it = m_painted.find(names[0]); it != m_painted.end())
        coat = it->second;
    if (!coat)
    {
        if (rgba.empty())
            return;
        coat = &m_coats.emplace_back();
        for (const SrTextureName &name : names)
        {
            m_painted[name] = coat;
            m_shapes[name.bits & 0x3FFFu] = 1;
        }
    }
    drop(coat->coming);
    if (rgba.empty())
        drop(coat->shown);
    else
    {
        Entry *entry = nullptr;
        for (Entry &one : m_coatEntries)
        {
            bool taken = one.state != State::Known || one.dead;
            for (const Coat &c : m_coats)
                taken = taken || c.shown == &one || c.coming == &one;
            if (!taken)
            {
                entry = &one;
                break;
            }
        }
        if (!entry)
            entry = &m_coatEntries.emplace_back();
        entry->source = std::move(rgba);
        entry->side = side;
        entry->missed = 0.0;
        coat->coming = entry;
        ask(*entry);
    }
    coat->dull = dull && coat->coming;
    for (const SrTextureName &name : names)
        if (coat->dull)
            m_dull.insert(name.texture);
        else
            m_dull.erase(name.texture);
    ++m_generation;
}

Vulkan::ImageHandle SrTextures::coat(const SrTextureName &name)
{
    auto it = m_painted.find(name);
    if (it == m_painted.end())
    {
        SrTextureName other = name;
        other.bits ^= 1u << 14;
        it = m_painted.find(other);
    }
    if (it == m_painted.end())
        return {};
    Coat &c = *it->second;
    if (c.coming && c.coming->state == State::Loaded)
    {
        drop(c.shown);
        std::swap(c.shown, c.coming);
    }
    return c.shown && c.shown->state == State::Loaded ? c.shown->texture : Vulkan::ImageHandle{};
}

int SrTextures::paint(const TextureDescriptor &desc)
{
    if (m_plain)
        return 0;
    const uint32_t psm = desc.tex0.desc.PSM, tw = desc.tex0.desc.TW, th = desc.tex0.desc.TH;
    if (!pageMap(psm) || !paletted(psm) || tw < 5 || tw > 7 || th < 5 || th > 7)
        return 0;
    static constexpr uint32_t none[256] = {};
    const uint64_t name = nameOf(desc, 1u << tw, 1u << th, none).texture;
    for (uint64_t one : {0x685ac38fbfac1d7aull, 0x9156ef7384bfe9b2ull, 0x0a5053bd9c9a193aull, 0x36d533096073255bull, 0x7c7ffb5df0352f2bull, 0xfe0da7cdaf250097ull})
        if (name == one)
            return 2;
    if (!m_dull.empty() && m_dull.count(name))
        return 0;
    const bool mine = std::binary_search(std::begin(kCarPaint), std::end(kCarPaint), name);
    return mine ? 1 : 0;
}

Vulkan::ImageHandle SrTextures::find(const TextureDescriptor &desc)
{
    if (((!m_use && !m_look) || (m_entries.empty() && !m_buttons)) && m_dump.empty() && !m_reflect && m_painted.empty())
        return {};
    const uint32_t psm = desc.tex0.desc.PSM, tw = desc.tex0.desc.TW, th = desc.tex0.desc.TH;
    if (!pageMap(psm) || tw > 10 || th > 10)
        return {};
    // No picture of this form has another one to take its place: nothing to look at. The copy of the whole screen the game makes for
    // its effects is one of these, and giving it a name took a million dots with every picture.
    if (m_dump.empty() && m_shadow.empty() && !(m_reflect && tw == 6 && th == 6) && !m_shapes[psm | (tw << 6) | (th << 10)])
    {
        ++stats.unknown;
        return {};
    }
    Timer timer{stats.nanos};
    ++stats.looked;
    const uint32_t width = 1u << tw, height = 1u << th;
    uint32_t colors[256];
    const bool indexed = paletted(psm);
    if (indexed)
        paletteColors(desc, colors);
    const SrTextureName name = nameOf(desc, width, height, indexed ? colors : nullptr);
    if (telling())
        std::fprintf(stderr, "[step] %llu look psm=%x base=%x stride=%u size %ux%u clut=%x name=%llx-%llx-%08x\n", static_cast<unsigned long long>(g_stepFrame), psm, uint32_t(desc.tex0.desc.TBP0), uint32_t(desc.tex0.desc.TBW), width, height,
                     uint32_t(desc.tex0.desc.CBP), static_cast<unsigned long long>(name.texture), static_cast<unsigned long long>(name.palette), name.bits);
    if (m_reflect && tw == 6 && th == 6)
        for (int i = 0; i < 6; ++i)
        {
            // The pictures the game reflects on the paint: the white car's, Racer X's and everybody else's,
            // each in the two ways it is kept.
            static constexpr uint64_t kPaint[6] = {0x685ac38fbfac1d7aull, 0x9156ef7384bfe9b2ull, 0x0a5053bd9c9a193aull, 0x36d533096073255bull, 0x7c7ffb5df0352f2bull, 0xfe0da7cdaf250097ull};
            if (name.texture != kPaint[i])
                continue;
            if (const auto &mirror = m_mirror[i < 2 ? 0 : 1])
                return mirror;
        }
    if (!m_painted.empty())
        if (auto image = coat(name))
        {
            ++stats.matched;
            return image;
        }
    if ((m_use || m_look) && m_buttons)
        if (auto image = button(name))
        {
            ++stats.matched;
            return image;
        }
    auto it = m_entries.find(name);
    if (it == m_entries.end())
    {
        // Whether the drawing uses the alpha is part of the name, but this renderer does not tell.
        SrTextureName other = name;
        other.bits ^= 1u << 14;
        it = m_entries.find(other);
    }
    if (it == m_entries.end() || !(m_use || (it->second.same ? it->second.same : &it->second)->look))
    {
        ++stats.unknown;
        if (!m_dump.empty())
            dump(desc, name, width, height, indexed ? colors : nullptr);
        return {};
    }
    ++stats.matched;
    Entry &entry = it->second.same ? *it->second.same : it->second;
    entry.used = m_frame;
    if (entry.state == State::Loaded)
    {
        if (!entry.living)
            return entry.texture;
        Living &living = *entry.living;
        living.used = m_frame;
        for (Entry &one : living.more)
            ask(one);
        return living.image ? living.image : entry.texture;
    }
    if (entry.state == State::Known)
    {
        // The measures of a shape (see draw_shape in the shader) are a few bytes: taken at once, or the plain
        // block that stands for it in the game would show for a moment.
        std::error_code error;
        if (std::filesystem::file_size(entry.path, error) < 400 && !error)
        {
            SrTextureImage image;
            if (srLoadTexture(entry.path, image) && image.levels.size() == 1 && image.levels[0].width == 16 && image.levels[0].height == 1)
            {
                auto info = Vulkan::ImageCreateInfo::immutable_2d_image(16, 1, image.format);
                const Vulkan::ImageInitialData initial = {image.data.data() + image.levels[0].offset, 0, 0};
                entry.texture = m_device.create_image(info, &initial);
                if (entry.texture)
                {
                    entry.state = State::Loaded;
                    ++stats.loaded;
                    return entry.texture;
                }
            }
        }
        entry.state = State::Asked;
        std::lock_guard<std::mutex> lock(m_lock);
        m_wanted.push_front(&entry); // before the ones that are only expected
        m_signal.notify_one();
    }
    if (entry.state == State::Asked && entry.missed == 0.0)
    {
        entry.missed = seconds();
        std::lock_guard<std::mutex> lock(m_lock);
        const auto it = std::find(m_wanted.begin(), m_wanted.end(), &entry);
        if (it != m_wanted.end() && it != m_wanted.begin())
        {
            m_wanted.erase(it);
            m_wanted.push_front(&entry);
        }
    }
    return {};
}

// Each line of texturas.ord: place and length of a file inside the game's package, then the names of its pictures.
void SrTextures::readParts()
{
    wchar_t name[1024] = {};
    GetModuleFileNameW(nullptr, name, 1023);
    std::ifstream file(std::filesystem::path(name).parent_path() / L"texturas.ord");
    std::string line;
    while (std::getline(file, line))
    {
        const char *p = line.c_str();
        char *end = nullptr;
        Part part = {};
        part.offset = std::strtoull(p, &end, 10);
        part.bytes = std::strtoull(end, &end, 10);
        for (p = end; *p == ' ';)
        {
            SrTextureName n;
            n.texture = std::strtoull(p + 1, &end, 16);
            if (*end != '-')
                break;
            n.palette = std::strtoull(end + 1, &end, 16);
            if (*end != '-')
                break;
            n.bits = uint32_t(std::strtoul(end + 1, &end, 16));
            p = end;
            auto it = m_entries.find(n);
            if (it == m_entries.end())
            {
                n.bits ^= 1u << 14;
                it = m_entries.find(n);
            }
            if (it != m_entries.end())
                part.names.push_back(n);
        }
        if (!part.names.empty())
            m_parts.push_back(std::move(part));
    }
    std::sort(m_parts.begin(), m_parts.end(), [](const Part &a, const Part &b) { return a.offset < b.offset; });
    m_partsReady = true;
}

void SrTextures::expect(uint64_t offset, uint64_t bytes)
{
    if (!m_partsReady)
        return;
    auto it = std::lower_bound(m_parts.begin(), m_parts.end(), offset, [](const Part &p, uint64_t at) { return p.offset + p.bytes <= at; });
    if (it == m_parts.end() || it->offset >= offset + bytes)
        return;
    std::lock_guard<std::mutex> lock(m_aheadLock);
    for (; it != m_parts.end() && it->offset < offset + bytes; ++it)
        m_ahead.push_back(uint32_t(it - m_parts.begin()));
}

void SrTextures::askAhead()
{
    std::vector<uint32_t> parts;
    {
        std::lock_guard<std::mutex> lock(m_aheadLock);
        parts.swap(m_ahead);
    }
    if (parts.empty() || !m_use || m_memory > m_most / 4 * 3)
        return;
    std::lock_guard<std::mutex> lock(m_lock);
    for (const uint32_t n : parts)
        for (const SrTextureName &name : m_parts[n].names)
        {
            Entry &named = m_entries[name], &entry = named.same ? *named.same : named;
            entry.used = m_frame;
            if (entry.state != State::Known)
                continue;
            entry.state = State::Asked;
            m_wanted.push_back(&entry);
            ++m_report.early;
        }
    m_signal.notify_all();
}

void SrTextures::reflect(Vulkan::CommandBuffer &cmd, const Vulkan::Image &screen)
{
    if (!m_reflect)
        return;
    constexpr uint32_t kSize = 256;
    if (!m_mirrorProgram)
    {
        Vulkan::ResourceLayout layout = {}; // this build of the library does not read it from the shader
        layout.sets[0].sampled_image_mask = 1u << 0;
        layout.sets[0].storage_image_mask = 1u << 1;
        layout.sets[0].fp_mask = 3u;
        layout.sets[0].meta[0].array_size = layout.sets[0].meta[1].array_size = 1;
        layout.push_constant_size = 16;
        m_mirrorProgram = m_device.request_program(reflect_spv, sizeof(reflect_spv), &layout);
    }
    const bool first = !m_mirror[0];
    for (auto &mirror : m_mirror)
        if (!mirror)
        {
            auto info = Vulkan::ImageCreateInfo::immutable_2d_image(kSize, kSize, VK_FORMAT_R8G8B8A8_UNORM);
            info.usage = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_STORAGE_BIT;
            info.initial_layout = VK_IMAGE_LAYOUT_UNDEFINED;
            mirror = m_device.create_image(info);
            if (!mirror)
            {
                m_reflect = 0;
                return;
            }
        }
    cmd.set_program(m_mirrorProgram);
    for (int i = 0; i < 2; ++i)
    {
        const Vulkan::Image &image = *m_mirror[i];
        cmd.image_barrier(image, first ? VK_IMAGE_LAYOUT_UNDEFINED : VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_IMAGE_LAYOUT_GENERAL,
                          first ? VK_PIPELINE_STAGE_2_NONE : VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, 0, VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT);
        cmd.set_texture(0, 0, screen.get_view(), Vulkan::StockSampler::LinearClamp);
        cmd.set_storage_texture(0, 1, image.get_view());
        const float strength = float(m_reflect) / 100.0f;
        const float values[4] = {float(kSize), i ? 0.85f : 0.30f, strength * (i ? 0.80f : 0.52f), strength * (i ? 0.42f : 0.36f)};
        cmd.push_constants(values, 0, sizeof(values));
        cmd.dispatch(kSize / 8, kSize / 8, 1);
        cmd.image_barrier(image, VK_IMAGE_LAYOUT_GENERAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                          VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT, VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT | VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);
    }
}

Vulkan::ImageHandle SrTextures::shadow(int place)
{
    if (place < 1 || place > 4 || m_small || m_shadows[place].path.empty()) // up to 124 MB each: not on a weak computer
        return {};
    ask(m_shadows[place]);
    return m_shadows[place].state == State::Loaded ? m_shadows[place].texture : Vulkan::ImageHandle{};
}

void SrTextures::live(Vulkan::CommandBuffer &cmd)
{
    for (Entry &shadow : m_shadows)
        if (shadow.state == State::Loaded && shadow.used + 1200u < m_frame) // another track
        {
            m_memory -= shadow.memory;
            shadow.texture = {};
            shadow.state = State::Known;
            shadow.memory = 0;
        }
    for (auto &item : m_living)
    {
        Living &living = item.second;
        const auto it = m_entries.find(item.first);
        if (it == m_entries.end())
            continue;
        Entry &first = it->second;
        if (living.used + 600u < m_frame) // not on the screen any more
        {
            m_generation += living.image ? 1u : 0u;
            m_memory -= living.memory;
            living.image = {};
            living.memory = 0;
            living.at = -1;
            for (Entry &one : living.more)
                if (one.state == State::Loaded)
                {
                    m_memory -= one.memory;
                    one.texture = {};
                    one.state = State::Known;
                    one.memory = 0;
                }
            continue;
        }
        bool all = first.state == State::Loaded;
        for (const Entry &one : living.more)
            all = all && one.state == State::Loaded && one.texture->get_width() == first.texture->get_width() && one.texture->get_height() == first.texture->get_height() &&
                  one.texture->get_format() == first.texture->get_format() && one.texture->get_create_info().levels == first.texture->get_create_info().levels;
        if (!all)
            continue;
        const bool fresh = !living.image;
        if (fresh)
        {
            auto info = Vulkan::ImageCreateInfo::immutable_2d_image(first.texture->get_width(), first.texture->get_height(), first.texture->get_format());
            info.levels = first.texture->get_create_info().levels;
            info.usage = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
            info.initial_layout = VK_IMAGE_LAYOUT_UNDEFINED;
            living.image = m_device.create_image(info);
            if (!living.image)
                continue;
            living.memory = first.memory;
            m_memory += living.memory;
            ++m_generation;
        }
        const int count = int(living.more.size()) + 1, now = int(std::fmod(seconds() * 7.5, double(count)));
        if (now == living.at)
            continue;
        living.at = now;
        const Vulkan::Image &to = *living.image, &from = now ? *living.more[size_t(now) - 1u].texture : *first.texture;
        constexpr VkPipelineStageFlags2 read = VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT | VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT;
        cmd.image_barrier(to, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, fresh ? VkPipelineStageFlags2(VK_PIPELINE_STAGE_2_NONE) : read, 0, VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT);
        cmd.image_barrier(from, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, read, 0, VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_READ_BIT);
        for (uint32_t i = 0; i < from.get_create_info().levels; ++i) // the short way of the library gives all levels the size of the first
            cmd.copy_image(to, from, {}, {}, {std::max(1u, from.get_width() >> i), std::max(1u, from.get_height() >> i), 1}, {VK_IMAGE_ASPECT_COLOR_BIT, i, 0, 1}, {VK_IMAGE_ASPECT_COLOR_BIT, i, 0, 1});
        cmd.image_barrier(from, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_PIPELINE_STAGE_2_COPY_BIT, 0, read, VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);
        cmd.image_barrier(to, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT, read, VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);
    }
}

static void dropLargest(SrTextureImage &image, uint32_t most, uint32_t times)
{
    size_t gone = 0;
    while (gone < times && gone + 1 < image.levels.size() && std::max(image.levels[gone].width, image.levels[gone].height) > most)
        ++gone;
    if (!gone)
        return;
    image.levels.erase(image.levels.begin(), image.levels.begin() + ptrdiff_t(gone));
    std::vector<uint8_t> kept;
    for (auto &level : image.levels)
    {
        const size_t at = (kept.size() + 15u) & ~size_t(15u);
        kept.resize(at + level.bytes);
        std::memcpy(kept.data() + at, image.data.data() + level.offset, level.bytes);
        level.offset = at;
    }
    image.data = std::move(kept);
}

void SrTextures::setSmall(bool few)
{
    if (m_small.exchange(few) == few)
        return;
    const auto again = [&](Entry &one) { // it comes again in the other size
        if (one.state != State::Loaded)
            return;
        m_memory -= one.memory;
        one.texture = {};
        one.state = State::Known;
        one.missed = 0.0;
        one.memory = 0;
    };
    for (auto &item : m_entries)
        if (!item.second.look || item.second.space || item.second.living)
            again(item.second);
    for (auto &item : m_living)
    {
        m_memory -= item.second.memory;
        item.second.image = {};
        item.second.memory = 0;
        item.second.at = -1;
        for (Entry &one : item.second.more)
            again(one);
    }
    ++m_generation;
}

void SrTextures::loadLoop()
{
    for (;;)
    {
        Entry *entry;
        {
            std::unique_lock<std::mutex> lock(m_lock);
            m_signal.wait(lock, [&] { return m_stop || !m_wanted.empty(); });
            if (m_stop)
                return;
            entry = m_wanted.front();
            m_wanted.pop_front();
        }
        SrTextureImage image;
        if (!entry->source.empty())
            image.ready = packCar(entry->source, entry->side, image);
        else if ((image.ready = srLoadTexture(entry->path, image)))
        {
            addSmaller(image);
            const bool large = entry->space || entry->living; // over a whole track, or the crowd: not under a quarter of theirs
            if (m_small && (!entry->look || large)) // those of the menus and the panel are read, not driven by: as they are
                dropLargest(image, large ? 1024u : 512u, large ? 2u : 15u);
        }
        std::lock_guard<std::mutex> lock(m_lock);
        entry->image = std::move(image);
        m_arrived.push_back(entry);
    }
}

void SrTextures::frame()
{
    ++g_stepFrame;
    ++m_frame;
    askAhead();
    uint64_t sent = 0;
    bool any = false;
    while (sent < (uint64_t(12) << 20)) // a little per picture, so that none comes late
    {
        Entry *entry;
        {
            std::lock_guard<std::mutex> lock(m_lock);
            if (m_arrived.empty())
                break;
            entry = m_arrived.front();
            m_arrived.pop_front();
        }
        SrTextureImage image = std::move(entry->image);
        entry->image = {};
        if (entry->dead)
        {
            entry->dead = false;
            entry->state = State::Known;
            continue;
        }
        if (!image.ready)
        {
            entry->state = State::Failed;
            continue;
        }
        auto info = Vulkan::ImageCreateInfo::immutable_2d_image(image.levels[0].width, image.levels[0].height, image.format);
        info.levels = uint32_t(image.levels.size());
        std::vector<Vulkan::ImageInitialData> initial;
        uint64_t bytes = 0;
        for (const auto &level : image.levels)
        {
            initial.push_back({image.data.data() + level.offset, 0, 0});
            bytes += level.bytes;
        }
        const bool plain = image.format == VK_FORMAT_R8G8B8A8_UNORM || image.format == VK_FORMAT_B8G8R8A8_UNORM;
        if (plain && info.levels == 1)
        {
            info.levels = 0;
            info.misc |= Vulkan::IMAGE_MISC_GENERATE_MIPS_BIT;
            bytes += bytes / 3;
        }
        if (entry->living)
            info.usage |= VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
        entry->texture = m_device.create_image(info, initial.data());
        entry->state = entry->texture ? State::Loaded : State::Failed;
        if (!entry->texture)
            continue;
        entry->memory = bytes;
        entry->used = m_frame;
        m_memory += bytes;
        sent += bytes;
        ++stats.loaded;
        any = true;
        if (entry->missed > 0.0)
        {
            const double waited = seconds() - entry->missed;
            ++m_report.late;
            m_report.waited += waited;
            m_report.worst = std::max(m_report.worst, waited);
            entry->missed = 0.0;
        }
    }
    if (any)
        ++m_generation;
    makeRoom();
    if (m_frame % 60 == 0) // the buttons of a controller put aside half a minute ago
        for (auto &set : m_buttonSets)
            if (&set.second != m_buttons)
                for (auto &item : set.second)
                    if (item.second.state == State::Loaded && item.second.used + 1800 < m_frame)
                    {
                        m_memory -= item.second.memory;
                        item.second.texture = {};
                        item.second.state = State::Known;
                        item.second.missed = 0.0;
                        item.second.memory = 0;
                    }
    stats.memory = m_memory;
    static const bool tell = std::getenv("SR_TEXLOG") != nullptr;
    if (tell && m_frame % 60 == 0 && (m_report.early || m_report.late))
    {
        std::fprintf(stderr, "[ahead] frame %llu: %u asked early, %u came late (average %.0f ms, worst %.0f ms), %llu MB\n", static_cast<unsigned long long>(m_frame), m_report.early, m_report.late,
                     m_report.late ? 1000.0 * m_report.waited / m_report.late : 0.0, 1000.0 * m_report.worst, static_cast<unsigned long long>(m_memory >> 20));
        m_report = {};
    }
}

void SrTextures::keepWithin(uint64_t used, uint64_t room)
{
    const uint64_t least = uint64_t(192) << 20, full = room / 100 * 92, good = room / 100 * 85;
    if (used > full)
    {
        const uint64_t before = m_most, over = used - good;
        m_most = std::min(m_most, std::max(least, m_memory > over ? m_memory - over : 0));
        if (!m_pressed || (before > m_most && before - m_most > (uint64_t(128) << 20)))
            std::fprintf(stderr, "[card] full: %llu of %llu MB used; the new textures keep %llu MB instead of %llu\n", static_cast<unsigned long long>(used >> 20), static_cast<unsigned long long>(room >> 20),
                         static_cast<unsigned long long>(m_most >> 20), static_cast<unsigned long long>(before >> 20));
        m_pressed = true;
    }
    else if (m_pressed && used < room / 100 * 75)
    {
        m_most = std::min(m_top, m_most + (uint64_t(32) << 20)); // little by little
        m_pressed = m_most < m_top;
        if (!m_pressed)
            std::fprintf(stderr, "[card] there is room again: %llu of %llu MB used\n", static_cast<unsigned long long>(used >> 20), static_cast<unsigned long long>(room >> 20));
    }
}

void SrTextures::makeRoom()
{
    while (m_memory > m_most)
    {
        Entry *oldest = nullptr;
        for (auto &item : m_entries)
            if (item.second.state == State::Loaded && item.second.used + (m_pressed ? 90u : 600u) < m_frame && (!oldest || item.second.used < oldest->used))
                oldest = &item.second;
        if (!oldest)
            return;
        m_memory -= oldest->memory;
        oldest->texture = {};
        oldest->state = State::Known;
        oldest->missed = 0.0;
        oldest->memory = 0;
    }
}

// For the tools that make texture packs: the name a picture will have in the game, without running it.
// The data is what the game sends: its format, width and height; then how the drawing reads it.
extern "C" __declspec(dllexport) uint64_t srtex_name(const uint8_t *data, uint32_t sentPsm, uint32_t sentWidth, uint32_t sentHeight, uint32_t psm, uint32_t width, uint32_t height, uint8_t *indices)
{
    static std::vector<uint8_t> vram(size_t(4) << 20);
    std::fill(vram.begin(), vram.end(), uint8_t(0));
    CopyDescriptor copy = {};
    const uint32_t stride = std::max(1u, (width + 63u) / 64u), sentStride = unitBits(sentPsm) >= 16u && unitBits(psm) < 16u ? std::max(1u, stride / 2u) : stride;
    copy.bitbltbuf.desc.DPSM = sentPsm;
    copy.bitbltbuf.desc.DBP = 0;
    copy.bitbltbuf.desc.DBW = sentStride;
    copy.trxreg.desc.RRW = sentWidth;
    copy.trxreg.desc.RRH = sentHeight;
    copy.host_data = data;
    const PageMap *from = pageMap(sentPsm), *map = pageMap(psm);
    if (!from || !map)
        return 0;
    putPixels(vram.data(), from, copy);
    const uint32_t textureStride = unitBits(psm) < 16u ? std::max(2u, stride) : stride;
    const auto d = get_data_structure(psm);
    const uint32_t bw = 1u << d.block_width_log2, bh = 1u << d.block_height_log2, shift = map->unitsLog2 - 5u;
    const auto line = [&](uint32_t y, auto &&f) { row(*map, psm, 0, textureStride, 0, y, width, f); };
    std::vector<uint8_t> texels(size_t(width) * height * (paletted(psm) ? 1 : 4));
    for (uint32_t y = 0; y < height; ++y)
    {
        uint8_t *out = texels.data() + size_t(y) * width * (paletted(psm) ? 1 : 4);
        if (psm == PSMT8) line(y, [&](uint32_t at, uint32_t x) { out[x] = vram[at]; });
        else if (psm == PSMT4) line(y, [&](uint32_t at, uint32_t x) { out[x] = (vram[at >> 1] >> ((at & 1u) * 4u)) & 15u; });
        else line(y, [&](uint32_t at, uint32_t x) { std::memcpy(out + x * 4, vram.data() + at * 4, 4); });
    }
    if (indices)
        std::memcpy(indices, texels.data(), texels.size());
    if (width >= bw && height >= bh)
    {
        std::vector<uint8_t> blocks(size_t(width / bw) * (height / bh) * 256);
        uint8_t *out = blocks.data();
        for (uint32_t y = 0; y < height; y += bh)
            for (uint32_t x = 0; x < width; x += bw)
                row(*map, psm, 0, textureStride, x, y, 1, [&](uint32_t at, uint32_t) { std::memcpy(out, vram.data() + size_t(at >> shift) * 256, 256); out += 256; });
        return srHash64(blocks.data(), blocks.size());
    }
    return srHash64(texels.data(), texels.size());
}
extern "C" __declspec(dllexport) uint64_t srtex_hash(const void *data, uint32_t bytes) { return srHash64(data, bytes); }
