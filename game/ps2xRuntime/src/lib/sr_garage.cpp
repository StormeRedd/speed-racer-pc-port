#include "sr_garage.h"
#include "sr_config.h"
#include "sr_mods.h"
#include "sr_paint.h"
#include "gs/sr_gpu.h"
#include "raymath.h"
#include "rlgl.h"
#include <unordered_map>
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <functional>
#include <fstream>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>
#define STB_IMAGE_STATIC
#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_PNG
#define STBI_ONLY_JPEG
#pragma warning(push, 0)
#include "external/stb_image.h"
#pragma warning(pop)

extern "C" __declspec(dllimport) void __stdcall glDrawElements(unsigned mode, int count, unsigned type, const void *first);
namespace srgarage
{
extern const Color kColour[kColours] = {{244, 246, 250, 255}, {24, 26, 30, 255}, {216, 20, 28, 255}, {255, 122, 0, 255}, {255, 210, 30, 255}, {40, 180, 74, 255}, {20, 188, 220, 255}, {16, 64, 200, 255}, {122, 48, 216, 255}, {240, 90, 180, 255}};
namespace
{
    std::vector<uint8_t> twice(const std::vector<uint8_t> &q, int w) // the same picture (three numbers a dot), twice as large and soft between its dots
    {
        const int W = w * 2; std::vector<uint8_t> out(size_t(W) * W * 3u);
        for (int y = 0; y < W; ++y)
            for (int x = 0; x < W; ++x)
            {
                const int x0 = std::clamp((x - 1) >> 1, 0, w - 1), y0 = std::clamp((y - 1) >> 1, 0, w - 1), x1 = std::min((x + 1) >> 1, w - 1), y1 = std::min((y + 1) >> 1, w - 1); const int a = x & 1 ? 3 : 1, b = y & 1 ? 3 : 1; // the nearer one counts three times as much
                for (int n = 0; n < 3; ++n) { const auto at = [&](int i, int j) { return int(q[(size_t(j) * w + i) * 3u + n]); }; out[(size_t(y) * W + x) * 3u + n] = uint8_t((at(x0, y0) * a * b + at(x1, y0) * (4 - a) * b + at(x0, y1) * a * (4 - b) + at(x1, y1) * (4 - a) * (4 - b) + 8) / 16); }
            }
        return out;
    }
    int across(const std::vector<uint8_t> &q, int other) { return q.empty() ? other : int(std::lround(std::sqrt(double(q.size() / 4u)))); } // how wide a square picture is
    constexpr int kSide = 1024, kLittle = 256, kAcross = 1024, kDown = 460;
    constexpr float kLevel = 0.56f; // how bright white paint is in the textures of the game
    double seconds() { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); }
    std::filesystem::path folder() { return srcfg::home() / L"moderno" / L"online" / L"pintura"; }
    std::vector<unsigned char> bytes(const std::filesystem::path &f) { std::ifstream in(f, std::ios::binary); return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()}; }

    // --- a car, as it lies in its file (made by pacote.py)
    struct Point { float x, y, z; int8_t nx, ny, nz, sky; float u, v, u2, v2; };
    struct Part { uint8_t picture, over, flags, none; uint32_t first, count; }; // flags: 1 see-through, 2 cut out, 4 glass, 8 wheel, 16 lies on another
    static_assert(sizeof(Point) == 32 && sizeof(Part) == 12);
    struct Name { uint64_t texture, palette; uint32_t bits, none; };
    static_assert(sizeof(Name) == 24);
    struct Flat { int side = 0; std::vector<uint8_t> base, mask; std::vector<uint16_t> at; }; // three numbers a dot each; at: along, down, off the middle
    // Where the number of the car lies: the middle of the old one, its right edge and its top, in shares of the picture.
    struct Stamp { float c[2], r[2], u[2], aspect, kind, part, across, up; uint8_t digits[4], edge[4], plate[4]; }; static_assert(sizeof(Stamp) == 56);
    struct Car
    {
        std::vector<Stamp> stamps, farStamps; // on what lies over the paint, and on the simpler model
        bool good = false; float lo[3] = {}, hi[3] = {}, stripes = 0.0f; std::vector<Name> names, namesNew[8] /* of the pictures a version brings with it */, names3 /* of the simpler model, worn by the cars of the others */, names2; /* of the picture that lies over the paint, where it changes with it */ int over = 255; std::vector<Point> points; std::vector<uint32_t> corners; std::vector<Part> parts;
        struct Picture { int w = 0, h = 0; std::vector<uint8_t> rgba; }; std::vector<Picture> more; Picture second, change; Flat large, little, far_, farClean; std::vector<uint8_t> soft, shade, ground /* the shadow it leaves on the floor: how much sky and how much sun is there */; float groundAt[4] = {}; int groundW = 0, groundH = 0; std::array<float, 3> seenFrom{}; bool lit = false; float lamp[3] = {1.0f, 0.0f, 0.0f}, hub[5] = {0.837f, 0.424f, -1.686f, 1.610f, 0.4235f}; /* a version: the colour of its lamps when they are not red; its wheels: off the middle, high, the front and the rear ones along it, how big */ std::vector<Point> farPoints; std::vector<uint32_t> farCorners; std::vector<uint8_t> farRaw[2]; /* only a race needs it, so it is opened there */ // change: red what takes the colour of the stripes, green what goes away under a new paint, blue its light
    };
    struct Drawing { std::vector<uint8_t> tone, cover; } g_drawings[kDrawings];

    void lay(const Car &c, Flat &f, const std::vector<Point> &points, const std::vector<uint32_t> &corners, const std::vector<Part> &parts) // where each dot of the texture lies on the car
    {
        const int W = f.side; f.at.assign(size_t(W) * W * 3u, 0xFFFFu); std::vector<float> dense(size_t(W) * W, 0.0f);
        const float length = std::max(0.01f, c.hi[2] - c.lo[2]), half = std::max(c.hi[0], -c.lo[0]), high = std::max(0.01f, c.hi[1] - c.lo[1] + half);
        // Pieces that hang together in the texture. Where two of them share a place, the larger one says where it is.
        std::vector<uint32_t> group(points.size()); std::vector<float> area(points.size(), 0.0f);
        {
            for (uint32_t i = 0; i < group.size(); ++i) group[i] = i;
            const auto root = [&](uint32_t i) { while (group[i] != i) i = group[i] = group[group[i]]; return i; };
            std::unordered_map<uint64_t, uint32_t> same; same.reserve(points.size());
            for (const Part &p : parts) if (p.picture == 0) for (uint32_t i = 0; i + 2 < p.count; i += 3)
            {
                uint32_t first = 0;
                for (int k = 0; k < 3; ++k) { const uint32_t n = corners[p.first + i + k]; const Point &q = points[n]; const uint64_t key = uint64_t(uint32_t(int(std::lround(q.u * 8192.0f)))) << 32 | uint32_t(int(std::lround(q.v * 8192.0f))); const uint32_t m = root(same.emplace(key, n).first->second), o = root(n); group[o] = m; if (k == 0) first = m; else group[root(first)] = m; }
            }
            for (const Part &p : parts) if (p.picture == 0) for (uint32_t i = 0; i + 2 < p.count; i += 3)
            {
                const Point *q[3]; for (int k = 0; k < 3; ++k) q[k] = &points[corners[p.first + i + k]]; const Vector3 a{q[1]->x - q[0]->x, q[1]->y - q[0]->y, q[1]->z - q[0]->z}, b{q[2]->x - q[0]->x, q[2]->y - q[0]->y, q[2]->z - q[0]->z}; area[root(corners[p.first + i])] += Vector3Length(Vector3CrossProduct(a, b));
            }
            for (uint32_t i = 0; i < group.size(); ++i) group[i] = root(i);
        }
        for (int turn = 0; turn < 2; ++turn) // each triangle has its own dots first; only then what is left at the edges, or a drawing would run over into the neighbour
        for (const Part &p : parts)
        {
            if (p.picture != 0) continue;
            for (uint32_t i = 0; i + 2 < p.count; i += 3)
            {
                const Point *q[3]; for (int k = 0; k < 3; ++k) q[k] = &points[corners[p.first + i + k]];
                float X[3], Y[3]; for (int k = 0; k < 3; ++k) X[k] = q[k]->u * float(W), Y[k] = q[k]->v * float(W);
                const float mx = std::floor(std::min({X[0], X[1], X[2]}) / float(W)) * float(W), my = std::floor(std::min({Y[0], Y[1], Y[2]}) / float(W)) * float(W);
                for (int k = 0; k < 3; ++k) X[k] -= mx, Y[k] -= my;
                const float D = (Y[1] - Y[2]) * (X[0] - X[2]) + (X[2] - X[1]) * (Y[0] - Y[2]); if (std::abs(D) < 0.1f) continue; if (!turn && std::abs(D) < 3.0f * std::max({std::hypot(X[1] - X[0], Y[1] - Y[0]), std::hypot(X[2] - X[1], Y[2] - Y[1]), std::hypot(X[0] - X[2], Y[0] - Y[2])})) continue; /* a mere thread: it only takes what nobody has */
                const Vector3 a{q[1]->x - q[0]->x, q[1]->y - q[0]->y, q[1]->z - q[0]->z}, b{q[2]->x - q[0]->x, q[2]->y - q[0]->y, q[2]->z - q[0]->z};
                const float w = area[group[corners[p.first + i]]] * 1000.0f + std::min(900.0f, Vector3Length(Vector3CrossProduct(a, b)) / std::abs(D));
                const int x0 = int(std::floor(std::min({X[0], X[1], X[2]}) - 1.0f)), x1 = int(std::ceil(std::max({X[0], X[1], X[2]}) + 1.0f)), y0 = int(std::floor(std::min({Y[0], Y[1], Y[2]}) - 1.0f)), y1 = int(std::ceil(std::max({Y[0], Y[1], Y[2]}) + 1.0f));
                if (x1 - x0 > W * 3 / 2 || y1 - y0 > W * 3 / 2) continue;
                const float pad = turn ? 0.02f : 0.0f;
                for (int y = y0; y <= y1; ++y)
                    for (int x = x0; x <= x1; ++x)
                    {
                        const float px = float(x) + 0.5f, py = float(y) + 0.5f, l0 = ((Y[1] - Y[2]) * (px - X[2]) + (X[2] - X[1]) * (py - Y[2])) / D, l1 = ((Y[2] - Y[0]) * (px - X[2]) + (X[0] - X[2]) * (py - Y[2])) / D, l2 = 1.0f - l0 - l1;
                        if (l0 < -pad || l1 < -pad || l2 < -pad) continue;
                        const size_t at = size_t((y % W + W) % W) * W + size_t((x % W + W) % W); if (turn ? f.at[at * 3] != 0xFFFFu : dense[at] >= w) continue;
                        dense[at] = w; const float gx = std::abs(l0 * q[0]->x + l1 * q[1]->x + l2 * q[2]->x), gy = l0 * q[0]->y + l1 * q[1]->y + l2 * q[2]->y, gz = l0 * q[0]->z + l1 * q[1]->z + l2 * q[2]->z;
                        const auto put = [](float v) { return uint16_t(std::clamp(v, 0.0f, 1.0f) * 65534.0f); };
                        f.at[at * 3] = put((gz - c.lo[2]) / length); f.at[at * 3 + 1] = put((c.hi[1] - gy + gx) / high); f.at[at * 3 + 2] = put(gx / half);
                    }
            }
        }
        // A little beyond the edges, or a line of the old colour would show there.
        for (int round = 0; round < 6; ++round)
        {
            std::vector<std::pair<size_t, size_t>> grown;
            for (int y = 0; y < W; ++y)
                for (int x = 0; x < W; ++x)
                {
                    const size_t at = size_t(y) * W + x; if (f.at[at * 3] != 0xFFFFu) continue;
                    for (const auto &[dx, dy] : {std::pair{1, 0}, {-1, 0}, {0, 1}, {0, -1}}) { const size_t other = size_t((y + dy + W) % W) * W + size_t((x + dx + W) % W); if (f.at[other * 3] != 0xFFFFu) { grown.push_back({at, other}); break; } }
                }
            if (grown.empty()) break;
            for (const auto &[to, from] : grown) std::memcpy(&f.at[to * 3], &f.at[from * 3], 6);
        }
    }
    void shrink(const Flat &from, Flat &to, int side)
    {
        const int k = from.side / side; to.side = side; to.base.resize(size_t(side) * side * 3u); to.mask.resize(to.base.size()); to.at.resize(to.base.size());
        for (int y = 0; y < side; ++y)
            for (int x = 0; x < side; ++x)
            {
                uint32_t sum[6] = {}; const size_t o = (size_t(y) * side + x) * 3u; size_t where = (size_t(y * k + k / 2) * from.side + size_t(x * k + k / 2)) * 3u;
                for (int j = 0; j < k; ++j) for (int i = 0; i < k; ++i) { const size_t q = (size_t(y * k + j) * from.side + size_t(x * k + i)) * 3u; for (int n = 0; n < 3; ++n) sum[n] += from.base[q + n], sum[3 + n] += from.mask[q + n]; if (from.at[where] == 0xFFFFu && from.at[q] != 0xFFFFu) where = q; }
                for (int n = 0; n < 3; ++n) to.base[o + n] = uint8_t(sum[n] / uint32_t(k * k)), to.mask[o + n] = uint8_t(sum[3 + n] / uint32_t(k * k)), to.at[o + n] = from.at[where + n];
            }
    }
    template <class F> void eachDot(const Stamp &s, int side, float reach, F &&f) // the dots around a number: where, how far to its right and up (1: the edges of the old one), dots for half of its height
    {
        const float r[2] = {s.r[0] * float(side), s.r[1] * float(side)}, u[2] = {s.u[0] * float(side), s.u[1] * float(side)}, D = r[0] * u[1] - r[1] * u[0]; if (std::abs(D) < 1.0f) return;
        const float cx = s.c[0] * float(side), cy = s.c[1] * float(side), w = (std::abs(r[0]) + std::abs(u[0])) * reach + 2.0f, h = (std::abs(r[1]) + std::abs(u[1])) * reach + 2.0f, tall = std::hypot(u[0], u[1]); if (w > float(side) || h > float(side)) return;
        for (int y = int(std::floor(cy - h)); y <= int(cy + h); ++y)
            for (int x = int(std::floor(cx - w)); x <= int(cx + w); ++x)
            {
                const float px = float(x) + 0.5f - cx, py = float(y) + 0.5f - cy, a = (px * u[1] - py * u[0]) / D, b = (r[0] * py - r[1] * px) / D; if (std::abs(a) > reach || std::abs(b) > reach) continue;
                f(size_t((y % side + side) % side) * side + size_t((x % side + side) % side), a, b, tall);
            }
    }
    // The figures, as strokes between points of a square from -1 to 1 (up is 1). A stroke ends where the pen is lifted (9).
    constexpr float kPen = 9.0f, kC = 0.42f; // kC: how much of a corner is cut
    const std::vector<std::array<float, 2>> kFigure[10] = {
        {{-1 + kC, 1}, {1 - kC, 1}, {1, 1 - kC}, {1, -1 + kC}, {1 - kC, -1}, {-1 + kC, -1}, {-1, -1 + kC}, {-1, 1 - kC}, {-1 + kC, 1}},
        {{-0.55f, 0.55f}, {0.15f, 1}, {0.15f, -1}, {kPen, 0}, {-0.60f, -1}, {0.90f, -1}},
        {{-1, 0.62f}, {-1, 1 - kC}, {-1 + kC, 1}, {1 - kC, 1}, {1, 1 - kC}, {1, 0.22f}, {-1, -0.86f}, {-1, -1}, {1, -1}},
        {{-1, 0.62f}, {-1, 1 - kC}, {-1 + kC, 1}, {1 - kC, 1}, {1, 1 - kC}, {1, 0.36f}, {0.62f, 0.04f}, {-0.25f, 0.04f}, {kPen, 0}, {0.62f, 0.04f}, {1, -0.28f}, {1, -1 + kC}, {1 - kC, -1}, {-1 + kC, -1}, {-1, -1 + kC}, {-1, -0.62f}},
        {{0.50f, -1}, {0.50f, 1}, {0.28f, 1}, {-1, -0.30f}, {-1, -0.42f}, {1, -0.42f}},
        {{1, 1}, {-0.92f, 1}, {-0.92f, 0.16f}, {1 - kC, 0.16f}, {1, 0.16f - kC}, {1, -1 + kC}, {1 - kC, -1}, {-1 + kC, -1}, {-1, -1 + kC}, {-1, -0.62f}},
        {{1, 0.62f}, {1, 1 - kC}, {1 - kC, 1}, {-1 + kC, 1}, {-1, 1 - kC}, {-1, -1 + kC}, {-1 + kC, -1}, {1 - kC, -1}, {1, -1 + kC}, {1, 0.12f - kC}, {1 - kC, 0.12f}, {-1, 0.12f}},
        {{-1, 1}, {1, 1}, {1, 0.80f}, {-0.30f, -1}},
        {{-1 + kC, 0.04f}, {-1, 0.40f}, {-1, 1 - kC}, {-1 + kC, 1}, {1 - kC, 1}, {1, 1 - kC}, {1, 0.40f}, {1 - kC, 0.04f}, {-1 + kC, 0.04f}, {-1, -0.32f}, {-1, -1 + kC}, {-1 + kC, -1}, {1 - kC, -1}, {1, -1 + kC}, {1, -0.32f}, {1 - kC, 0.04f}},
        {{-1, -0.62f}, {-1, -1 + kC}, {-1 + kC, -1}, {1 - kC, -1}, {1, -1 + kC}, {1, 1 - kC}, {1 - kC, 1}, {-1 + kC, 1}, {-1, 1 - kC}, {-1, -0.12f + kC}, {-1 + kC, -0.12f}, {1, -0.12f}}};
    // The new number over a picture. faces: 1 as the picture reads, -1 mirrored, 0 as the car wants it.
    void stamp(const std::vector<Stamp> &all, int number, uint8_t *rgba, int side, int stride, bool sheet, int faces)
    {
        if (number < 0 || number >= kNumbers) return; const int many = number > 9 ? 2 : 1, figure[2] = {number > 9 ? number / 10 : number, number % 10};
        constexpr float kHalf = 0.17f, kEdge = 0.115f, kWide = 0.60f, kGap = 0.20f, kLean = 0.10f; // half a stroke, the edge around it, half a figure, what is between two, how it leans; half the height is 1
        for (const Stamp &s : all)
        {
            float way = 1.0f; if (faces) way = (s.r[0] * -s.u[1] - s.r[1] * -s.u[0] > 0.0f) == (faces > 0) ? 1.0f : -1.0f;
            const float half = float(many) * kWide + float(many - 1) * kGap / 2 + kEdge, room = s.across * s.aspect / std::max(0.01f, s.up), squeeze = std::min(1.0f, room / half), low = squeeze < 0.74f ? squeeze / 0.74f : 1.0f, thin = squeeze / low;
            const auto seen = [&](uint8_t *o, const uint8_t *c, float k) { k = std::clamp(k, 0.0f, 1.0f); if (k <= 0.0f) return; const float had = sheet ? float(o[3]) * (1.0f - k) : 0.0f, a = sheet ? had + 128.0f * k : 1.0f; for (int q = 0; q < 3; ++q) o[q] = uint8_t(std::clamp(sheet ? (float(o[q]) * had + float(c[q]) * 128.0f * k) / a : float(o[q]) * (1.0f - k) + float(c[q]) * k * 0.92f, 0.0f, 255.0f) + 0.5f); if (sheet) o[3] = uint8_t(std::clamp(a, 0.0f, 255.0f) + 0.5f); };
            eachDot(s, side, 1.12f, [&](size_t at, float a, float b, float tall)
            {
                uint8_t *const o = rgba + (at / size_t(side) * size_t(stride) + at % size_t(side)) * 4u; const float round = std::hypot(a, b), square = std::max(std::abs(a), std::abs(b)), one = 1.0f / tall; const bool ring = s.part > 0.99f && s.kind > 0.5f && s.kind < 1.5f;
                if (sheet && (s.kind < 0.5f ? square < 1.0f : s.kind > 2.5f && round < s.part)) o[3] = 0;
                if (s.kind > 0.5f && s.kind < 2.5f)
                {
                    const float d = s.kind < 1.5f ? round - s.part : square - s.part;
                    if (ring) { seen(o, s.digits, 0.5f - (d + 0.03f) / one); seen(o, s.plate, 0.5f - (d + 0.13f) / one); } else seen(o, s.plate, 0.5f - (d + 0.02f) / one);
                }
                if (s.up <= 0.0f) return; // it only takes the old one away
                const float y = b / (s.up * low), x = way * a * s.aspect / (s.up * low * thin) - kLean * y; float best = 9.0f; if (std::abs(y) > 1.4f || std::abs(x) > half + 0.4f) return;
                for (int n = 0; n < many; ++n)
                {
                    const float mid = many == 1 ? 0.0f : (n ? 1.0f : -1.0f) * (kWide + kGap / 2), in = kWide - kHalf, up = 1.0f - kHalf; const auto &f = kFigure[figure[n]]; if (std::abs(x - mid) > kWide + 0.4f) continue;
                    for (size_t i = 0; i + 1 < f.size(); ++i)
                    {
                        if (f[i][0] == kPen || f[i + 1][0] == kPen) continue; const float ax = mid + f[i][0] * in, ay = f[i][1] * up, bx = mid + f[i + 1][0] * in - ax, by = f[i + 1][1] * up - ay, t = std::clamp(((x - ax) * bx + (y - ay) * by) / std::max(bx * bx + by * by, 1e-6f), 0.0f, 1.0f);
                        best = std::min(best, std::hypot(x - ax - t * bx, y - ay - t * by));
                    }
                }
                const float dots = tall * s.up * low; seen(o, s.edge, 0.5f - (best - kHalf - kEdge) * dots); seen(o, s.digits, 0.5f - (best - kHalf) * dots);
            });
        }
    }
    constexpr int kForms = kCars * 2; // the second half: the other version of each
    int formOf(int car, uint32_t paint) { return (paint & kV2) && versions(car) ? kCars + car : car; }
    // A picture that another file has already: one of the first version of the car, or one that all the new versions share.
    std::pair<size_t, size_t> pictureIn(const std::vector<unsigned char> &d, uint32_t which)
    {
        size_t at = 0; uint32_t count = 0; const auto number = [&](size_t p) { uint32_t v = 0; if (p + 4 <= d.size()) std::memcpy(&v, d.data() + p, 4); return v; };
        if (d.size() > 92 && std::memcmp(d.data(), "SRCAR04", 8) == 0)
        {
            uint32_t n[12]; for (int i = 0; i < 12; ++i) n[i] = number(36 + size_t(i) * 4); if (n[1] > 200000u || n[2] > 600000u || n[8] > 65535u || n[9] > 200000u || n[3] > 500u) return {0, 0};
            at = 84 + size_t(n[0] + n[5] + n[7]) * sizeof(Name) + size_t(n[10] + n[11]) * sizeof(Stamp) + size_t(n[1] + n[8]) * sizeof(Point) + size_t(n[2] + (n[2] & 1u)) * (n[1] > 65535u ? 4u : 2u) + size_t(n[9] + (n[9] & 1u)) * 2u + size_t(n[3]) * sizeof(Part); count = n[4];
        }
        else if (d.size() > 12 && std::memcmp(d.data(), "SRPECAS1", 8) == 0) { count = number(8); at = 12; }
        if (which >= count || count > 40u) return {0, 0};
        if (const uint32_t same = number(at + size_t(which) * 4u); same >> 31) { if (!(same >> 17 & 1u) || (same & 0xFFFFu) >= which) return {0, 0}; which = same & 0xFFFFu; } // the same as one before it
        size_t from = at + size_t(count) * 4u; for (uint32_t i = 0; i < which; ++i) if (const uint32_t size = number(at + size_t(i) * 4u); !(size >> 31)) from += size;
        const size_t size = number(at + size_t(which) * 4u); return from + size <= d.size() && size < (64u << 20) ? std::pair<size_t, size_t>{from, size} : std::pair<size_t, size_t>{0, 0};
    }
    // The sky and the ground of the pictures (v2-luz.bin), opened by the thread that reads the cars.
    struct Sky { bool tried = false; std::atomic<bool> good{false}; float bright[2] = {}, beyond[3] = {}; std::vector<uint8_t> air, road; int w[2] = {}, h[2] = {}; } g_sky;
    bool openSky()
    {
        if (g_sky.tried) return g_sky.good; g_sky.tried = true; const std::vector<unsigned char> d = bytes(folder() / L"v2-luz.bin"); uint32_t size[2] = {}; if (d.size() < 36u || std::memcmp(d.data(), "SRLUZ001", 8) != 0) return false;
        std::memcpy(g_sky.bright, d.data() + 8, 8); std::memcpy(g_sky.beyond, d.data() + 16, 12); std::memcpy(size, d.data() + 28, 8); if (size_t(size[0]) + size[1] + 36u > d.size()) return false;
        for (int i = 0; i < 2; ++i) { int k = 0; stbi_uc *const got = stbi_load_from_memory(d.data() + 36 + (i ? size[0] : 0u), int(size[i]), &g_sky.w[i], &g_sky.h[i], &k, 4); if (!got) return false; (i ? g_sky.road : g_sky.air).assign(got, got + size_t(g_sky.w[i]) * g_sky.h[i] * 4u); stbi_image_free(got); }
        g_sky.good = true; return true;
    }
    std::shared_ptr<Car> readCar(int which)
    {
        auto c = std::make_shared<Car>(); wchar_t name[16]; std::swprintf(name, 16, which >= kCars ? L"%02d-v2.car" : L"%02d.car", which % kCars); const std::vector<unsigned char> d = bytes(folder() / name);
        size_t at = 8; const auto take = [&](void *to, size_t n) { if (at + n > d.size()) return false; if (n) std::memcpy(to, d.data() + at, n); at += n; return true; };
        uint32_t n[10] = {}, many[2] = {}; if (d.size() < 92 || std::memcmp(d.data(), "SRCAR04", 8) != 0 || !take(c->lo, 12) || !take(c->hi, 12) || !take(&c->stripes, 4) || !take(n, 40) || !take(many, 8) || many[0] > 16u || many[1] > 16u) return c;
        if (n[0] > 16u || n[1] > 200000u || n[2] > 600000u || n[3] > 500u || n[4] < 2u || n[4] > 40u || n[5] > 16u || n[7] > 16u || n[8] > 65535u || n[9] > 200000u || n[4] < 2u + (n[5] ? 2u : 0u) + (n[7] ? 2u : 0u)) return c;
        const uint32_t farAt = n[7] ? n[4] - 2u : n[4], overAt = n[5] ? farAt - 2u : farAt; std::vector<Point> &farPoints = c->farPoints; std::vector<uint32_t> &farCorners = c->farCorners;
        const auto takeCorners = [&](std::vector<uint32_t> &to, bool wide) { if (wide) return take(to.data(), to.size() * 4u); std::vector<uint16_t> narrow(to.size()); if (!take(narrow.data(), narrow.size() * 2u)) return false; std::copy(narrow.begin(), narrow.end(), to.begin()); return true; }; // a car with more than 65535 points has wide numbers in its file
        farPoints.resize(n[8]); farCorners.resize(n[9] + (n[9] & 1u));
        c->names.resize(n[0]); c->names2.resize(n[5]); c->names3.resize(n[7]); c->stamps.resize(many[0]); c->farStamps.resize(many[1]); c->over = int(n[6]); c->points.resize(n[1]); c->corners.resize(n[2] + (n[2] & 1u)); c->parts.resize(n[3]); std::vector<uint32_t> sizes(n[4]);
        if (!take(c->names.data(), n[0] * sizeof(Name)) || !take(c->names2.data(), n[5] * sizeof(Name)) || !take(c->names3.data(), n[7] * sizeof(Name)) || !take(c->stamps.data(), many[0] * sizeof(Stamp)) || !take(c->farStamps.data(), many[1] * sizeof(Stamp)) || !take(c->points.data(), n[1] * sizeof(Point)) || !takeCorners(c->corners, n[1] > 65535u) || !take(c->parts.data(), n[3] * sizeof(Part)) || !take(farPoints.data(), n[8] * sizeof(Point)) || !takeCorners(farCorners, false) || !take(sizes.data(), n[4] * 4u)) return c;
        for (const uint32_t q : c->corners) if (q >= n[1]) return c;
        for (const uint32_t q : farCorners) if (n[8] && q >= n[8]) return c;
        for (const Part &p : c->parts) if (uint64_t(p.first) + p.count > n[2]) return c;
        std::vector<unsigned char> others[2];
        for (uint32_t i = 0; i < n[4]; ++i)
        {
            const unsigned char *from = d.data() + at; size_t size = sizes[i];
            if (sizes[i] >> 31 && sizes[i] >> 17 & 1u) // the same as one that came before in this file
            {
                const uint32_t j = sizes[i] & 0xFFFFu; if (!n[5] || i != overAt || j < 2u || j - 2u >= c->more.size()) return c; c->second = c->more[j - 2u]; continue;
            }
            if (sizes[i] >> 31) // it lies in another file: 0 the one of the first version, 1 the one all of them share
            {
                const uint32_t file = sizes[i] >> 16 & 1u; if (which < kCars) return c; if (others[file].empty()) { std::swprintf(name, 16, file ? L"v2-pecas.bin" : L"%02d.car", which % kCars); others[file] = bytes(folder() / name); }
                const auto [place, long_] = pictureIn(others[file], sizes[i] & 0xFFFFu); if (!long_) return c; from = others[file].data() + place; size = long_;
            }
            else { if (at + size > d.size()) return c; at += size; }
            if (i >= farAt) { c->farRaw[i - farAt].assign(from, from + size); continue; }
            int w = 0, h = 0, k = 0; stbi_uc *const got = stbi_load_from_memory(from, int(size), &w, &h, &k, i < 2u ? 3 : 4); if (!got) return c;
            if (i < 2u) { if (i == 0u && w == kSide * 2) c->large.side = w; if (h != w || (w != std::max(c->large.side, kSide) && !(i == 1u && w == kSide))) { stbi_image_free(got); return c; } (i ? c->large.mask : c->large.base).assign(got, got + size_t(w) * h * 3u); if (i == 1u && c->large.side == w * 2) c->large.mask = twice(c->large.mask, w); }
            else { Car::Picture p; p.w = w; p.h = h; p.rgba.assign(got, got + size_t(w) * h * 4u); if (n[5] && i == overAt) c->second = std::move(p); else if (n[5] && i == overAt + 1u) c->change = std::move(p); else c->more.push_back(std::move(p)); }
            stbi_image_free(got);
        }
        if (uint32_t mark = 0, sets = 0; at + 8 <= d.size() && std::memcmp(d.data() + at, "V2EX", 4) == 0 && take(&mark, 4) && take(&sets, 4)) // the pictures of a version, and what the card knows them by
            for (uint32_t i = 0; i < std::min(sets, 8u); ++i) { uint32_t which_ = 0, many_ = 0; if (!take(&which_, 4) || !take(&many_, 4) || which_ < 1u || which_ > 8u || many_ > 16u) return c; auto &to = c->namesNew[which_ - 1u]; to.resize(many_); if (!take(to.data(), many_ * sizeof(Name))) return c; }
        if (at + 8 <= d.size() && std::memcmp(d.data() + at, "V2LK", 4) == 0) // its looks: the lamps, the wheels, the glass, the plain colours of the pilot, which go into the picture of the metal
        {
            float glass[6]; uint32_t many_ = 0; at += 4; if (!take(c->lamp, 12) || !take(c->hub, 20) || !take(glass, 24) || !take(&many_, 4) || many_ > 16u) return c; c->lit = true; std::vector<uint8_t> plain_(many_ * 4u); if (!take(plain_.data(), plain_.size())) return c;
            if (c->more.size() > 3) { Car::Picture &q = c->more[3]; const int y0 = int(0.44f * float(q.h)), y1 = int(0.56f * float(q.h)), mid = (y0 + y1) / 2; for (uint32_t j = 0; j < many_; ++j) for (int y = j < 8 ? y0 : mid; y < (j < 8 ? mid : y1); ++y) for (int x = int(j % 8) * q.w / 8; x < int(j % 8 + 1) * q.w / 8; ++x) std::memcpy(&q.rgba[(size_t(y) * q.w + x) * 4u], &plain_[j * 4u], 3); }
        }
        if (uint32_t size = 0; at + 8 <= d.size() && std::memcmp(d.data() + at, "V2SH", 4) == 0) // the soft shadow of its shape: for the race, where the light is simpler
        {
            at += 4; if (!take(&size, 4) || at + size > d.size()) return c; int w = 0, h = 0, k = 0; stbi_uc *const got = stbi_load_from_memory(d.data() + at, int(size), &w, &h, &k, 1); at += size; if (got && w == h) c->shade.assign(got, got + size_t(w) * h); if (got) stbi_image_free(got);
        }
        if (uint32_t many_ = 0, wide_ = 0; at + 12 <= d.size() && std::memcmp(d.data() + at, "V2LT", 4) == 0) // the light of the pictures at each point: the soft one, how open it is in twelve ways, what it sees of the car itself
        {
            at += 4; if (!take(&many_, 4) || !take(&wide_, 4) || !take(c->seenFrom.data(), 12) || many_ != n[1] || wide_ != 24u) return c; std::vector<uint8_t> soft(size_t(many_) * wide_); if (!take(soft.data(), soft.size())) return c; if (openSky()) c->soft = std::move(soft);
        }
        if (uint32_t wide_ = 0, high_ = 0; at + 28 <= d.size() && std::memcmp(d.data() + at, "V2FL", 4) == 0) // the shadow of its own shape on the floor of the menus
        {
            at += 4; if (!take(&wide_, 4) || !take(&high_, 4) || !take(c->groundAt, 16) || !wide_ || !high_ || wide_ > 1024u || high_ > 1024u) return c; c->ground.resize(size_t(wide_) * high_ * 2u); if (!take(c->ground.data(), c->ground.size())) return c; c->groundW = int(wide_), c->groundH = int(high_);
        }
        if (!c->large.side) c->large.side = kSide; if (n[5] && (c->second.w != c->large.side || c->second.h != c->large.side)) return c; if (c->change.w != c->large.side || c->change.h != c->large.side) c->change = {}; // nothing of it goes with the paint
        lay(*c, c->large, c->points, c->corners, c->parts); shrink(c->large, c->little, kLittle); c->good = true; return c;
    }
    bool openFar(Car &c) // the simpler model, worn by the cars of the others
    {
        if (c.names3.empty()) return false; if (c.far_.side) return true;
        for (int i = 0; i < 2; ++i)
        {
            int w = 0, h = 0, k = 0; stbi_uc *const got = stbi_load_from_memory(c.farRaw[i].data(), int(c.farRaw[i].size()), &w, &h, &k, 3); const bool fits = got && w == kSide && h == kSide;
            if (fits) (i ? c.far_.mask : c.far_.base).assign(got, got + size_t(w) * h * 3u), (i ? c.farClean.mask : c.farClean.base) = i ? c.far_.mask : c.far_.base; if (got) stbi_image_free(got); if (!fits) { c.names3.clear(); return false; }
        }
        // The number it came with goes: the bodywork around it closes over the place.
        for (const Stamp &s : c.farStamps)
            if (s.kind < 0.5f || (s.kind > 2.5f && s.kind < 3.5f))
            {
                double sum[6] = {}; int n = 0; eachDot(s, kSide, 1.32f, [&](size_t at, float a, float b, float) { const float k = s.kind > 2.5f ? std::hypot(a, b) : std::max(std::abs(a), std::abs(b)); if (k < 1.14f) return; for (int q = 0; q < 3; ++q) sum[q] += c.far_.base[at * 3 + q], sum[3 + q] += c.far_.mask[at * 3 + q]; ++n; }); if (!n) continue;
                eachDot(s, kSide, 1.12f, [&](size_t at, float a, float b, float) { const float k = s.kind > 2.5f ? std::hypot(a, b) / s.part : std::max(std::abs(a), std::abs(b)) / 1.10f; if (k > 1.0f) return; for (int q = 0; q < 3; ++q) c.farClean.base[at * 3 + q] = uint8_t(sum[q] / n), c.farClean.mask[at * 3 + q] = uint8_t(sum[3 + q] / n); });
            }
        c.far_.side = kSide; lay(c, c.far_, c.farPoints, c.farCorners, {Part{0, 255, 0, 0, 0, uint32_t(c.farCorners.size() / 3u * 3u)}}); c.farClean.side = kSide; c.farClean.at = c.far_.at; return true;
    }
    void readDrawings()
    {
        static const wchar_t *const names[kDrawings] = {nullptr, L"desenho-chamas.png", L"desenho-raios.png", L"desenho-listras.png", L"desenho-tribal.png", L"desenho-xadrez.png", L"desenho-estrelas.png", L"desenho-digital.png"};
        for (int i = 1; i < kDrawings; ++i)
        {
            const auto d = bytes(folder() / names[i]); int w = 0, h = 0, k = 0; stbi_uc *const got = d.empty() ? nullptr : stbi_load_from_memory(d.data(), int(d.size()), &w, &h, &k, 2); Drawing &g = g_drawings[i];
            g.tone.assign(size_t(kAcross) * kDown, 128); g.cover.assign(size_t(kAcross) * kDown, 0);
            if (got && w == kAcross && h == kDown) for (size_t q = 0; q < g.tone.size(); ++q) g.tone[q] = got[q * 2], g.cover[q] = got[q * 2 + 1]; else std::fprintf(stderr, "[garage] drawing %d is not there\n", i);
            if (got) stbi_image_free(got);
        }
    }

    // --- the paint
    float deep(uint8_t v) { return std::pow(float(v) / 255.0f, 1.28f); } // the light of the game pales what is not strong
    struct Tones { float low[3], mid[3], high[3]; };
    Tones tones(const Color c)
    {
        Tones t; const Vector3 q = ColorToHSV(c); const auto put = [](float *o, float h, float s, float v) { const Color k = ColorFromHSV(std::fmod(h + 360.0f, 360.0f), std::clamp(s, 0.0f, 1.0f), std::clamp(v, 0.0f, 1.0f)); o[0] = deep(k.r); o[1] = deep(k.g); o[2] = deep(k.b); };
        const auto towards = [&](float first, float most) { float best = 999.0f; for (int i = 0; i < 4; ++i) { const float d = first + 120.0f * float(i) - q.x; if (std::abs(d) < std::abs(best)) best = d; } return q.x + std::clamp(best, -most, most); };
        put(t.mid, q.x, q.y, q.z);
        if (q.y < 0.2f) { put(t.high, q.x, q.y, q.z + 0.16f); put(t.low, q.x, q.y, q.z * 0.55f); }
        else { put(t.high, towards(60.0f, 15.0f), q.y * 0.90f, q.z + 0.12f); put(t.low, towards(0.0f, 20.0f), q.y + 0.06f, q.z * 0.62f); }
        return t;
    }
    float soft(float a, float b, float v) { const float t = std::clamp((v - a) / (b - a), 0.0f, 1.0f); return t * t * (3.0f - 2.0f * t); }
    std::vector<uint8_t> paint(const Car &c, const Flat &f, uint32_t bits)
    {
        const int side = f.side; const Paint p = unpack(bits); const size_t dots = size_t(f.side) * f.side; std::vector<uint8_t> out(dots * 4u);
        const auto colour = [](int i, float *o) { const Color k = kColour[std::clamp(i, 0, kColours - 1)]; o[0] = deep(k.r); o[1] = deep(k.g); o[2] = deep(k.b); };
        float body[3] = {}, stripe[3] = {}; colour(p.body, body); colour(p.stripe, stripe); const Tones tint = tones(kColour[std::clamp(p.tint, 0, kColours - 1)]);
        const Drawing *const g = p.drawing > 0 && !g_drawings[p.drawing].tone.empty() ? &g_drawings[p.drawing] : nullptr;
        const bool ends = p.drawing <= 4, racing = g && p.drawing == 3, bands = racing || (p.stripe >= 0 && c.stripes < 0.06f); // racing: stripes from the nose to the tail, the wide ones with the colour of the drawing, the thin line beside them with the one of the stripes; ends: the drawing stops at the tail; bands: this car has no stripes of its own
        const float size = 0.60f + 0.10f * float(p.size) * (p.size > 5 ? 1.0f : 0.80f), reach = p.drawing == 1 || p.drawing == 2 || p.drawing == 4 ? 0.55f + 0.09f * float(p.size) : size;
        for (size_t i = 0; i < dots; ++i)
        {
            const uint8_t *const b = &f.base[i * 3], *const m = &f.mask[i * 3]; uint8_t *const o = &out[i * 4]; o[3] = 128;
            const float light = float(m[0]) * (1.6f / 255.0f); float A = float(m[1]) / 255.0f, B = float(m[2]) / 255.0f; if (const float s = A + B; s > 1.0f) A /= s, B /= s;
            if (A + B < 0.01f) { o[0] = b[0]; o[1] = b[1]; o[2] = b[2]; continue; }
            float low = std::min(light, 1.0f), over = std::max(light - 1.0f, 0.0f) * 0.30f;
            if (p.finish == 1) { const float t = low * low * (3.0f - 2.0f * low); low = std::min(low * 0.35f + t * 0.68f, 1.03f) * (0.80f + 0.22f * low); over = over * 1.9f + soft(0.86f, 1.0f, light) * 0.05f; } // metal: dark where it turns away, bright where the light falls
            if (p.finish == 2) { over *= 0.12f; low = low < 0.62f ? low : 0.62f + (low - 0.62f) * 0.45f; } // matt: the shine that was drawn into the texture goes as well
            const auto lit = [&](float v) { return (std::max(v, 0.045f) * low + over) * kLevel; };
            float now[3], second[3]; const float own[3] = {b[0] / 255.0f, b[1] / 255.0f, b[2] / 255.0f};
            // Where a colour is taken away, what shines through at the edges must not be the old one.
            for (int k = 0; k < 3; ++k) now[k] = p.body < 0 ? own[k] : lit(body[k]), second[k] = p.stripe < 0 ? own[k] : lit(stripe[k]);
            if (f.at[i * 3] != 0xFFFFu)
            {
                const float along = float(f.at[i * 3]) / 65534.0f, down = float(f.at[i * 3 + 1]) / 65534.0f, off = float(f.at[i * 3 + 2]) / 65534.0f;
                if (g)
                {
                    float u = along / reach, v = 0.5f + (down - 0.5f) / size; const auto fold = [](float x) { x = std::fmod(std::abs(x), 2.0f); return x > 1.0f ? 2.0f - x : x; };
                    float seen = 1.0f; if (ends) { if (p.drawing != 3) seen = 1.0f - soft(0.985f, 1.0f, u); u = std::clamp(u, 0.0f, 1.0f); } else u = fold(u); v = p.drawing == 3 ? std::clamp(v, 0.0f, 1.0f) : fold(v);
                    const float x = u * float(kAcross - 1), y = v * float(kDown - 1); const int x0 = int(x), y0 = int(y), x1 = std::min(x0 + 1, kAcross - 1), y1 = std::min(y0 + 1, kDown - 1); const float fx = x - float(x0), fy = y - float(y0);
                    const auto read = [&](const std::vector<uint8_t> &q) { const float a = float(q[size_t(y0) * kAcross + x0]) * (1 - fx) + float(q[size_t(y0) * kAcross + x1]) * fx, z = float(q[size_t(y1) * kAcross + x0]) * (1 - fx) + float(q[size_t(y1) * kAcross + x1]) * fx; return (a * (1 - fy) + z * fy) / 255.0f; };
                    const float cover = read(g->cover) * seen, tone = read(g->tone) * (255.0f / 128.0f);
                    if (cover > 0.004f && !(racing && v < 0.42f)) for (int k = 0; k < 3; ++k) { const float t = tone < 1.0f ? tint.low[k] + (tint.mid[k] - tint.low[k]) * tone : tint.mid[k] + (tint.high[k] - tint.mid[k]) * std::min(1.0f, tone - 1.0f); now[k] += (lit(t) - now[k]) * cover; }
                }
                if (bands)
                {
                    const float w = side >= kSide ? 0.006f : 0.016f, at = racing ? off / size : off, wide = soft(0.10f - w, 0.10f + w, at) * (1.0f - soft(0.24f - w, 0.24f + w, at)), thin = soft(0.285f - w, 0.285f + w, at) * (1.0f - soft(0.31f - w, 0.31f + w, at));
                    const float *const one = racing ? tint.mid : stripe, *const other = p.stripe >= 0 ? stripe : tint.mid; for (int k = 0; k < 3; ++k) { now[k] += (lit(one[k]) - now[k]) * wide; now[k] += (lit(other[k]) - now[k]) * thin; if (racing) second[k] += (lit(one[k]) - second[k]) * wide, second[k] += (lit(other[k]) - second[k]) * thin; }
                }
            }
            if (p.finish == 1) { uint32_t r = uint32_t(i) * 2654435761u; r ^= r >> 15; r *= 2246822519u; r ^= r >> 13; const float s = 1.0f + (float(r & 255u) / 255.0f - 0.5f) * 0.16f; for (int k = 0; k < 3; ++k) now[k] *= s, second[k] *= s; } // the grains of the metal
            for (int k = 0; k < 3; ++k) { const float rest = own[k] * (1.0f - A - B); o[k] = uint8_t(std::clamp(rest + now[k] * A + second[k] * B, 0.0f, 1.0f) * 255.0f + 0.5f); }
        }
        return out;
    }

    bool halved(std::vector<uint8_t> &rgba) // a picture of 2048 at half its size
    {
        const size_t side = 2048, to = side / 2; if (rgba.size() != side * side * 4u) return false; std::vector<uint8_t> out(to * to * 4u);
        for (size_t y = 0; y < to; ++y) for (size_t x = 0; x < to; ++x)
        {
            const uint8_t *const a = &rgba[(y * 2u * side + x * 2u) * 4u], *const b = a + side * 4u; uint8_t *const o = &out[(y * to + x) * 4u]; for (size_t n = 0; n < 4u; ++n) o[n] = uint8_t((a[n] + a[n + 4u] + b[n] + b[n + 4u] + 2u) / 4u);
        }
        rgba.swap(out); return true;
    }
    void shaded(std::vector<uint8_t> &rgba, int side, const std::vector<uint8_t> &by) // darker where the shape itself keeps the light away
    {
        const int w = int(std::lround(std::sqrt(double(by.size())))); const float k = float(w) / float(side);
        for (int y = 0; y < side; ++y)
        {
            const float v = std::clamp((float(y) + 0.5f) * k - 0.5f, 0.0f, float(w - 1)); const int y0 = int(v), y1 = std::min(y0 + 1, w - 1); const float fy = v - float(y0); const uint8_t *const a = &by[size_t(y0) * w], *const b = &by[size_t(y1) * w];
            for (int x = 0; x < side; ++x)
            {
                const float u = std::clamp((float(x) + 0.5f) * k - 0.5f, 0.0f, float(w - 1)); const int x0 = int(u), x1 = std::min(x0 + 1, w - 1); const float fx = u - float(x0), t = ((float(a[x0]) * (1 - fx) + float(a[x1]) * fx) * (1 - fy) + (float(b[x0]) * (1 - fx) + float(b[x1]) * fx) * fy) / 255.0f;
                uint8_t *const o = &rgba[(size_t(y) * side + x) * 4u]; for (int n = 0; n < 3; ++n) o[n] = uint8_t(float(o[n]) * t + 0.5f);
            }
        }
    }
    bool plain(const Paint &p) { return p.body < 0 && p.stripe < 0 && p.drawing <= 0 && p.finish <= 0; } // only the number is another one
    // What lies over the paint of that car, as it goes with this one. Empty: as it came.
    std::vector<uint8_t> over(const Car &c, uint32_t bits, int side)
    {
        const Paint p = unpack(bits); const bool changes = !c.change.rgba.empty() && !plain(p), red = changes && p.stripe >= 0; if (c.names2.empty() || !bits || (!changes && p.number < 0)) return {};
        const int whole = c.second.w; std::vector<uint8_t> sheet = c.second.rgba; stamp(c.stamps, p.number, sheet.data(), whole, whole, true, 0); static const uint8_t none[4] = {};
        const int step = std::max(whole / side, 1); std::vector<uint8_t> out(size_t(side) * side * 4u); const Color k = kColour[std::clamp(p.stripe, 0, kColours - 1)]; const float to[3] = {deep(k.r), deep(k.g), deep(k.b)};
        for (int y = 0; y < side; ++y)
            for (int x = 0; x < side; ++x)
            {
                float sum[4] = {}, had = 0.0f;
                for (int j = 0; j < step; ++j)
                    for (int i = 0; i < step; ++i)
                    {
                        const size_t at = (size_t(y * step + j) * whole + size_t(x * step + i)) * 4u; const uint8_t *const b = &sheet[at], *const m = changes ? &c.change.rgba[at] : none; const float take_ = red ? m[0] / 255.0f : 0.0f, a = float(b[3]) * (1.0f - m[1] / 255.0f);
                        for (int n = 0; n < 3; ++n) sum[n] += (b[n] / 255.0f * (1.0f - take_) + std::max(to[n], 0.045f) * (m[2] / 255.0f) * kLevel * 1.15f * take_) * (a + 0.01f); sum[3] += a; had += a + 0.01f;
                    }
                uint8_t *const o = &out[(size_t(y) * side + x) * 4u]; for (int n = 0; n < 3; ++n) o[n] = uint8_t(std::clamp(sum[n] / had, 0.0f, 1.0f) * 255.0f + 0.5f); o[3] = uint8_t(std::clamp(sum[3] / float(step * step), 0.0f, 255.0f) + 0.5f);
            }
        return out;
    }

    // The lamps of the new version are of the colour of the stripes: the big letter on the nose is one of them. Until those are changed, of the one the car came with.
    bool lampOf(const Car &c, const Paint &p, float *o)
    {
        if (p.v2 && p.stripe < 0 && c.lit) { std::memcpy(o, c.lamp, 12); return true; }
        if (!p.v2 || p.stripe < 0) return false;
        const Color k = kColour[std::clamp(p.stripe, 0, kColours - 1)]; const float most = float(std::max({k.r, k.g, k.b})), full = most < 60.0f ? 255.0f : most; // black: they are out
        o[0] = k.r / full; o[1] = k.g / full; o[2] = k.b / full; return true;
    }
    // One picture of its new pieces with that colour in place of the red. The rows of the lamps that are white or hot stay. (The menus do the same in their shader.)
    std::vector<uint8_t> dyed(const Car::Picture &q, bool lamps, const float *to)
    {
        std::vector<uint8_t> out = q.rgba;
        for (int y = 0; y < q.h; ++y)
        {
            const float v = (float(y) + 0.5f) / float(q.h); if (lamps ? v > 0.25f && v < 0.75f : v < 0.30f || v > 0.44f) continue;
            for (int x = 0; x < q.w; ++x)
            {
                uint8_t *const o = &out[(size_t(y) * q.w + x) * 4u]; const float most = std::max({o[0], o[1], o[2]}), least = std::min({o[0], o[1], o[2]}), red = std::clamp((o[0] - std::max(o[1], o[2])) / std::max(most, 1.0f) * 2.2f - 0.5f, 0.0f, 1.0f);
                for (int n = 0; n < 3; ++n) o[n] = uint8_t(std::clamp(o[n] + (to[n] * (most - least) + least - o[n]) * red, 0.0f, 255.0f) + 0.5f);
            }
        }
        return out;
    }

    // --- the thread
    enum { TheCar, TheSkin, TheRace };
    struct Job { int kind = 0, car = 0; uint32_t paint = 0; int side = 0; uint64_t at = 0; bool half = false; };
    struct Done { Job job; std::shared_ptr<Car> car; std::vector<uint8_t> rgba, over; };
    std::mutex g_lock; std::condition_variable g_call; std::deque<Job> g_jobs; std::deque<Done> g_done; bool g_runs = false; std::atomic<uint64_t> g_picture{1};
    std::array<uint32_t, kCars> g_worn{}; uint32_t g_wornNear = 0, g_wornTold = 0;

    void loop()
    {
        readDrawings(); std::map<int, std::pair<std::shared_ptr<Car>, uint64_t>> cars; uint64_t uses = 0;
        for (;;)
        {
            Job job;
            {
                std::unique_lock<std::mutex> hold(g_lock); g_call.wait(hold, [] { return !g_jobs.empty(); });
                auto best = g_jobs.begin(); for (auto i = g_jobs.begin(); i != g_jobs.end(); ++i) if (i->kind == TheRace ? best->kind != TheRace : best->kind != TheRace && i->at > best->at) best = i;
                job = *best; g_jobs.erase(best);
                if (job.kind == TheSkin && job.at + 30u < g_picture) { g_done.push_back({job, nullptr, {}, {}}); continue; } // nobody waits for it any more
            }
            const int form = formOf(job.car, job.paint); auto it = cars.find(form);
            if (it == cars.end())
            {
                const double t = seconds(); it = cars.emplace(form, std::pair{readCar(form), uint64_t(0)}).first; std::fprintf(stderr, "[garage] car %d %s in %.0f ms\n", form, it->second.first->good ? "read" : "is NOT there", 1000.0 * (seconds() - t));
                while (cars.size() > 4u) { auto old = cars.end(); for (auto i = cars.begin(); i != cars.end(); ++i) if (i != it && (old == cars.end() || i->second.second < old->second.second)) old = i; cars.erase(old); }
            }
            it->second.second = ++uses; const std::shared_ptr<Car> car = it->second.first; Done done{job, nullptr, {}, {}};
            if (job.kind == TheCar) done.car = car;
            else if (car->good)
            {
                const double t = seconds();
                if (job.paint) done.rgba = paint(*car, job.side == kSide ? car->large : car->little, job.paint), done.over = over(*car, job.paint, job.side == kSide ? car->large.side : job.side); const bool version = form >= kCars;
                if (job.kind == TheRace)
                {
                    if (!car->shade.empty() && !done.rgba.empty()) shaded(done.rgba, across(done.rgba, kSide), car->shade);
                    std::vector<uint8_t> second_; int wide2 = 0; if (!done.over.empty()) { second_ = std::move(done.over); wide2 = across(second_, job.side); } else if (version) { second_ = car->second.rgba; wide2 = car->second.w; }
                    if (job.half) { halved(done.rgba); if (halved(second_)) wide2 /= 2; } // the ones of the others are seen from farther away
                    static_assert(sizeof(Name) == 3 * sizeof(uint64_t)); const Paint p = unpack(job.paint);
                    // As it came, it wears its clean sheet, the one of the menus: in the one of the game there are pipes, springs and lines drawn over the bodywork, which from behind look like stains.
                    static const bool asGame = std::getenv("SR_OLDSHEET") != nullptr; // to compare
                    if (!version && plain(p) && !asGame && srcfg::get().modern) { const Flat &f = car->large; const size_t dots = size_t(f.side) * f.side; done.rgba.resize(dots * 4u); for (size_t i = 0; i < dots; ++i) { std::memcpy(&done.rgba[i * 4], &f.base[i * 3], 3); done.rgba[i * 4 + 3] = 128; } }
                    srgpu::paint(reinterpret_cast<const uint64_t *>(car->names.data()), uint32_t(car->names.size()), !done.rgba.empty() && (version || !plain(p) || (!asGame && srcfg::get().modern)) ? done.rgba.data() : nullptr, uint32_t(across(done.rgba, job.side)), p.finish == 2);
                    if (!car->names2.empty()) srgpu::paint(reinterpret_cast<const uint64_t *>(car->names2.data()), uint32_t(car->names2.size()), !second_.empty() ? second_.data() : nullptr, uint32_t(wide2), p.finish == 2);
                    static std::map<int, int> given; static std::map<int, std::vector<std::vector<Name>>> own; const auto had = given.find(job.car);
                    if (!version && had != given.end()) { for (const auto &q : own[job.car]) srgpu::paint(reinterpret_cast<const uint64_t *>(q.data()), uint32_t(q.size()), nullptr, 0u, false); given.erase(had); own.erase(job.car); } // it is the first one again: what only the other has goes
                    if (version && (had == given.end() || had->second != p.stripe)) // they are of nobody else, so they stay until its stripes are of another colour
                    {
                        const bool first = had == given.end(); given[job.car] = p.stripe; float to[3] = {}; const bool other = lampOf(*car, p, to); if (first) for (size_t i = 3; i < 8; ++i) if (!car->namesNew[i].empty()) own[job.car].push_back(car->namesNew[i]);
                        for (size_t i = 0; i < 8 && i < car->more.size(); ++i)
                            if (const Car::Picture &q = car->more[i]; !car->namesNew[i].empty() && q.w == q.h && (first || i == 3 || i == 4)) { const std::vector<uint8_t> now = other && (i == 3 || i == 4) ? dyed(q, i == 4, to) : std::vector<uint8_t>{}; srgpu::paint(reinterpret_cast<const uint64_t *>(car->namesNew[i].data()), uint32_t(car->namesNew[i].size()), now.empty() ? q.rgba.data() : now.data(), uint32_t(q.w), false); }
                    }
                    if (!job.paint ? !car->names3.empty() : openFar(*car)) 
                    {
                        std::vector<uint8_t> rgba; const bool two = job.paint && p.number >= 0 && !car->farStamps.empty(); if (job.paint) rgba = paint(*car, two ? car->farClean : car->far_, job.paint);
                        if (two) // both sides share one place of this picture: a second one beside it, for where it is seen mirrored
                        {
                            std::vector<uint8_t> both(rgba.size() * 2u); for (size_t y = 0; y < size_t(kSide); ++y) for (size_t k = 0; k < 2u; ++k) std::memcpy(&both[(y * 2u + k) * kSide * 4u], &rgba[y * kSide * 4u], size_t(kSide) * 4u);
                            stamp(car->farStamps, p.number, both.data(), kSide, kSide * 2, false, 1); stamp(car->farStamps, p.number, both.data() + size_t(kSide) * 4u, kSide, kSide * 2, false, -1); rgba.swap(both);
                        }
                        srgpu::paint(reinterpret_cast<const uint64_t *>(car->names3.data()), uint32_t(car->names3.size()), job.paint ? rgba.data() : nullptr, uint32_t(kSide), p.finish == 2, two ? 2u : 1u);
                    }
                    std::fprintf(stderr, "[garage] car %d wears %06x in the race (%.0f ms)\n", job.car, job.paint, 1000.0 * (seconds() - t)); continue;
                }
                if (!job.paint) { const Flat &f = job.side == kSide ? car->large : car->little; const size_t n = size_t(f.side) * f.side; done.rgba.resize(n * 4u); for (size_t i = 0; i < n; ++i) { std::memcpy(&done.rgba[i * 4], &f.base[i * 3], 3); done.rgba[i * 4 + 3] = 128; } }
            }
            if (job.kind != TheRace) { std::lock_guard<std::mutex> hold(g_lock); g_done.push_back(std::move(done)); }
        }
    }
    void ask(const Job &job, bool again = false) // again: it was asked before, and is still wanted
    {
        std::lock_guard<std::mutex> hold(g_lock); if (!g_runs) { g_runs = true; std::thread(loop).detach(); }
        for (Job &j : g_jobs) if (j.kind == job.kind && j.car == job.car && (job.kind == TheRace || (j.paint == job.paint && j.side == job.side))) { j.paint = job.paint; j.at = job.at; j.half = job.half; return; }
        if (!again) { g_jobs.push_back(job); g_call.notify_one(); }
    }

    // --- the window's side
    void drawPart(uint32_t first, uint32_t count) { glDrawElements(0x0004u, int(count), 0x1405u, reinterpret_cast<const void *>(size_t(first) * 4u)); } // triangles, 32-bit numbers
    struct Body { int state = 0; std::shared_ptr<Car> car; unsigned vao = 0, points = 0, corners = 0, soft = 0, deep = 0, ground = 0; std::vector<Texture2D> more; uint64_t used = 0; } g_bodies[kForms];
    struct Skin { int state = 0; Texture2D picture{}, over{}; uint64_t used = 0; }; std::map<uint64_t, Skin> g_skins; // 1 asked, 2 there
    struct Want { int car = -1; uint32_t paint = 0; Shot shot = Beside; float turn = 0.0f; int w = 0, h = 0; bool operator==(const Want &) const = default; };
    struct Spot { Want want, shown; RenderTexture2D render{}; uint64_t used = 0; } g_spots[48];
    Shader g_shader{}; int g_at[20] = {}; bool g_broken = false; double g_lastMade = 0.0;

    const char *const kCorner = R"(#version 330
layout(location = 0) in vec3 place; layout(location = 1) in vec4 way; layout(location = 2) in vec4 uv; layout(location = 3) in vec4 soft_; layout(location = 4) in vec4 openA_; layout(location = 5) in vec4 openB_; layout(location = 6) in vec4 openC_; layout(location = 7) in vec4 own_; layout(location = 8) in vec4 back_; out vec4 back; out vec4 openA; out vec4 openB; out vec4 openC; out vec4 own;
uniform mat4 lens; uniform vec4 kind; out vec3 p; out vec3 n; out float sky; out vec4 t; out vec4 soft;
void main() { openA = openA_; openB = openB_; openC = openC_; own = own_; back = back_; soft = soft_; p = place; n = way.xyz; sky = way.w; t = uv; gl_Position = lens * vec4(place, 1.0); if (kind.y > 0.5) gl_Position.z -= 0.00025 * gl_Position.w; }
)";
    // kind: 0 paint, 1 wheel, 2 glass, 3 the shadow on the floor; lies on another; how much a see-through part is there; has a second picture
    const char *const kDot = R"(#version 330
in vec3 p; in vec3 n; in float sky; in vec4 t; out vec4 colour;
uniform sampler2D skin; uniform sampler2D over; uniform vec4 kind; uniform vec3 eye; uniform vec3 look; uniform vec4 gloss; uniform vec4 foot; uniform vec2 whole; uniform vec4 dye; uniform vec4 hub;
vec3 dyed(vec3 c) { float most = max(c.r, max(c.g, c.b)), least = min(c.r, min(c.g, c.b)), red = clamp((c.r - max(c.g, c.b)) / max(most, 0.004) * 2.2 - 0.5, 0.0, 1.0); return mix(c, dye.rgb * (most - least) + least, red * dye.w); } // the lamps of the new version, with other stripes
vec3 lamp(vec2 q) { vec3 c = texture(skin, q).rgb; return q.y > 0.25 && q.y < 0.75 ? c : dyed(c); }
float box(vec2 q, vec2 c, vec2 h, float s) { vec2 d = abs(q - c) - h; return smoothstep(s, -s, max(d.x, d.y)); }
vec3 around(vec3 d, float s) // the studio: long lamps above, one at the side, a floor that gives little back
{
    float h = d.y; vec3 c = mix(vec3(0.045, 0.040, 0.045), vec3(0.20, 0.20, 0.225), smoothstep(-0.25, 0.10, h)); c = mix(c, vec3(0.34, 0.345, 0.37), smoothstep(0.10, 1.0, h));
    c += vec3(0.16, 0.16, 0.18) * exp(-h * h * 60.0);
    if (h > 0.02) { vec2 q = d.xz / h; c += 3.6 * box(q, vec2(-0.62, -0.35), vec2(0.10, 1.10), s) + 2.6 * box(q, vec2(0.50, -0.25), vec2(0.08, 1.05), s) + 0.9 * box(q, vec2(-2.4, -0.2), vec2(0.35, 1.6), s * 3.0); }
    return c;
}
)"
#include "sr_garage_sun.inl"
R"(
void main()
{
    if (kind.x > 2.5 && kind.x < 3.5 && kind.z > 0.5) { vec2 q = (p.xz - foot.xy) / (foot.zw - foot.xy), r = min(q, 1.0 - q), e = min(gl_FragCoord.xy, whole - gl_FragCoord.xy) / whole.y; vec2 l = texture(skin, q).ra; float a = 0.96 * (1.0 - 0.64 * pow(l.x, 1.7) - 0.36 * l.y) * smoothstep(0.0, 0.10, min(r.x, r.y)) * smoothstep(0.0, 0.07, min(e.x, e.y)); colour = vec4(0.0, 0.0, 0.0, a); return; }
    if (photo.x > 0.5 && pictured()) return;
    if (kind.x > 4.5) { colour = vec4(pow(lamp(t.xy), vec3(1.3)) * sky * 0.85, 0.0); return; } // light in the air: only added
    if (kind.x > 3.5) { vec3 l = pow(lamp(t.xy), vec3(2.2)); float hot = max(l.r, max(l.g, l.b)); vec3 w = normalize(eye - p); if (t.y > 0.75) { vec3 n1 = normalize(n); if (dot(n1, w) < 0.0) n1 = -n1; vec3 g = around(reflect(-w, n1), 0.10); l = l * (0.70 + 0.45 * max(dot(n1, normalize(vec3(-0.50, 0.80, -0.45))), 0.0)) + max(g - 0.30, 0.0) * vec3(0.12, 0.13, 0.17) + g * 0.02; } l = l * 2.0 + vec3(0.10) * hot * pow(abs(dot(normalize(n), w)), 3.0); l = 1.0 - exp(-l * 1.35); colour = vec4(pow(l, vec3(1.0 / 2.2)), 1.0); return; } // a lamp: it needs no light
    if (kind.x > 2.5) { vec2 q = max(abs(p.xz - foot.xy) - foot.zw, 0.0); float d = length(q); vec2 e = min(gl_FragCoord.xy, whole - gl_FragCoord.xy) / whole.y; float a = 0.80 * exp(-d * d * 9.0) * smoothstep(1.2, 0.5, d) * smoothstep(0.0, 0.13, min(e.x, e.y)); colour = vec4(0.0, 0.0, 0.0, a); return; }
    vec3 v = normalize(eye - p), N = normalize(n); if (dot(N, v) < 0.0) N = normalize(N - 2.0 * dot(N, v) * v * 0.98);
    float nv = max(dot(N, v), 0.001), f = pow(1.0 - nv, 5.0); vec3 R = reflect(-v, N);
    if (kind.x > 1.5) { vec3 c = vec3(0.012, 0.016, 0.022) + around(R, 0.05) * (0.06 + 0.70 * f); float a = 0.46 + 0.4 * f; if (kind.z > 0.5) { if (dot(n, eye - p) < 0.0) discard; a = 0.12 + 0.50 * f; c = max(around(R, 0.16) - 0.10, 0.0) * vec3(0.86, 0.93, 1.0) * (0.20 + 0.66 * f); c = 1.0 - exp(-c * 1.35); colour = vec4(pow(c, vec3(1.0 / 2.2)) * 0.62 + vec3(0.02, 0.022, 0.026) * a, a); return; } c = 1.0 - exp(-c * 1.35); colour = vec4(pow(c, vec3(1.0 / 2.2)) * a, a); return; }
    vec4 base = texture(skin, t.xy); float a = 1.0;
    if (kind.z > 0.5) { a = clamp(base.a * 2.0, 0.0, 1.0); if (kind.z > 1.5) { if (a < 0.5) discard; a = 1.0; } else if (a < 0.02) discard; }
    if (kind.w > 0.5) { vec4 o = texture(over, t.zw); base.rgb = mix(base.rgb, o.rgb, clamp(o.a * 2.0, 0.0, 1.0)); }
    if (kind.x > 0.5 && kind.z < -0.5 && t.y > 0.30 && t.y < 0.44) base.rgb = dyed(base.rgb);
    vec3 c = pow(base.rgb, vec3(2.2)); float wheel = step(0.5, kind.x); c *= mix(gloss.w, 1.25, wheel); float grey = dot(c, vec3(0.3, 0.6, 0.1)); c = max(mix(vec3(grey), c, 1.10), 0.0); float chrome = wheel * step(kind.z, -0.5) * step(0.305, t.y), weave = step(kind.z, -0.5) * (1.0 - wheel); if (weave > 0.5) { vec2 q0 = t.xy * 16.0; bool odd0 = mod(floor(q0.x) + floor(q0.y), 2.0) > 0.5; c = (odd0 ? 0.0165 : 0.0042) * vec3(0.90, 0.95, 1.18) * (0.72 + 2.2 * base.g); } // the black weave of the new version
    vec3 key = normalize(vec3(-0.50, 0.80, -0.45)), side = normalize(vec3(0.70, 0.45, -0.35)), back = normalize(vec3(-0.75, 0.30, 0.65));
    float shade = mix(0.30, 1.0, sky); vec3 lit = vec3(0.36, 0.36, 0.38) * (0.55 + 0.45 * N.y) * sky + 1.00 * max(dot(N, key), 0.0) * shade + 0.36 * max(dot(N, side), 0.0) * shade + vec3(0.22, 0.14, 0.13) * max(dot(N, back), 0.0) * shade + 0.10 * max(dot(N, v), 0.0);
    vec3 o = c * lit * 1.30;
    float coat = mix(gloss.x, 0.10, wheel); vec3 mirror = around(R, gloss.y); if (weave > 0.5) { vec2 q = t.xy * 16.0; bool odd = mod(floor(q.x) + floor(q.y), 2.0) > 0.5; vec2 e = fract(q) - 0.5; vec3 M = normalize(N + (odd ? vec3(0.16 * e.x + 0.05, 0.0, 0.02) : vec3(0.02, 0.0, 0.16 * e.y - 0.05))); // each bundle of threads leans its own way under one coat of varnish
        vec3 under = around(reflect(-v, M), 0.10), over_ = around(R, 0.05); vec2 h = p.xz + R.xz * (2.6 / max(abs(R.y), 0.18)); float bar = pow(0.5 + 0.5 * cos(h.x * 1.7 + h.y * 1.1 + 0.6), 26.0) + 0.60 * pow(0.5 + 0.5 * cos(h.x * 1.7 + h.y * 1.1 + 2.2), 60.0); o += vec3(0.80, 0.86, 1.0) * (bar * (odd ? 0.26 : 0.17) + 1.0 * smoothstep(0.50, 0.72, pow(0.5 + 0.5 * cos(h.x * 3.1 - h.y * 0.9 + 1.1), 60.0) * pow(0.5 + 0.5 * cos(h.y * 2.3 + h.x * 0.5 + 0.4), 220.0))) * smoothstep(0.10, 0.75, abs(R.y)) * mix(0.35, 1.0, sky); // the long lamps, seen in it
        o += max(under - 0.30, 0.0) * 0.07 + under * 0.004 + max(over_ - 0.30, 0.0) * 0.12 + over_ * (0.004 + 0.24 * f); for (int i = 0; i < 2; ++i) { float X = i == 0 ? hub.x : -hub.x, far = (X - p.x) / (abs(R.x) < 0.001 ? 0.001 : R.x); vec3 hit = p + R * far; float d = length(hit.yz - hub.yz); if (far > 0.0 && far < 2.4) o += (dye.w > 0.5 ? pow(dye.rgb, vec3(2.2)) * 0.95 : vec3(0.95, 0.012, 0.022)) * (0.75 * smoothstep(0.034, 0.014, abs(d - hub.w)) + 0.16 * smoothstep(0.30, 0.22, d)) * (0.35 + 0.65 * sky) * smoothstep(hub.z - 0.10, hub.z + 0.35, p.z); } // the lit wheels, seen in the varnish
        vec3 K = normalize(key + v), K2 = normalize(side + v); o += vec3(0.95, 0.97, 1.0) * (0.75 * pow(max(dot(M, K), 0.0), 60.0) + 0.45 * pow(max(dot(M, K2), 0.0), 40.0) + 0.55 * pow(max(dot(N, K), 0.0), 220.0)) * shade; mirror = vec3(0.0); }
    if (chrome > 0.5) { vec3 g = around(R, 0.06); o += (max(g - 0.16, 0.0) * 0.34 + g * (0.05 + 0.60 * f)) * vec3(0.78, 0.90, 1.12) * mix(0.35, 1.0, sky); mirror = vec3(0.0); } // the metal of the wheels of the new version
    o += mirror * (0.045 + 0.62 * f) * coat * mix(0.25, 1.0, sky);
    o += c * around(normalize(mix(R, N, 0.35)), 0.5) * gloss.z * mix(0.3, 1.0, sky) * (1.0 - wheel); // the metal under the varnish takes its own colour
    vec3 H = normalize(key + v); o += vec3(0.5) * pow(max(dot(N, H), 0.0), mix(26.0, 90.0, gloss.x)) * mix(0.10, 0.5, gloss.x) * shade * (1.0 - 0.6 * wheel);
    o = 1.0 - exp(-o * 1.35); colour = vec4(pow(o, vec3(1.0 / 2.2)) * a, a);
}
)";
    uint64_t key(int car, uint32_t paint, int side) { return uint64_t(paint) | uint64_t(uint32_t(car)) << 32 | uint64_t(uint32_t(side)) << 40; }
    void gone(Texture2D &t) { if (t.id) UnloadTexture(t); t = {}; }
    void gone(Body &b) { if (b.vao) rlUnloadVertexArray(b.vao); if (b.points) rlUnloadVertexBuffer(b.points); if (b.corners) rlUnloadVertexBuffer(b.corners); if (b.soft) rlUnloadVertexBuffer(b.soft); if (b.deep) rlUnloadTexture(b.deep); if (b.ground) rlUnloadTexture(b.ground); for (Texture2D &t : b.more) gone(t); b = {}; }
    Texture2D made(const std::vector<uint8_t> &rgba, int w, int h, bool around)
    {
        Texture2D t = LoadTextureFromImage(Image{const_cast<uint8_t *>(rgba.data()), w, h, 1, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8});
        if (t.id) { GenTextureMipmaps(&t); SetTextureFilter(t, TEXTURE_FILTER_ANISOTROPIC_8X); SetTextureWrap(t, around ? TEXTURE_WRAP_REPEAT : TEXTURE_WRAP_CLAMP); } return t;
    }
    void take() // what the thread has finished: one heavy thing for each picture
    {
        static std::deque<std::function<void()>> rest_; if (!rest_.empty()) { const auto next = std::move(rest_.front()); rest_.pop_front(); next(); return; } // the pictures of one car, one at a time: all at once held the menu up
        Done d; { std::lock_guard<std::mutex> hold(g_lock); if (g_done.empty()) return; d = std::move(g_done.front()); g_done.pop_front(); }
        if (d.job.kind == TheCar)
        {
            Body &b = g_bodies[formOf(d.job.car, d.job.paint)]; if (!d.car || !d.car->good) { b.state = 3; return; }
            // Only what is drawn is kept here; the big pictures stay with the thread, for as long as it needs them.
            auto light = std::make_shared<Car>(); light->good = true; std::memcpy(light->lo, d.car->lo, 24); light->points = d.car->points; light->parts = d.car->parts; light->over = d.car->over; light->lit = d.car->lit; light->seenFrom = d.car->seenFrom; std::memcpy(light->groundAt, d.car->groundAt, 16); light->groundW = d.car->groundW, light->groundH = d.car->groundH; std::memcpy(light->lamp, d.car->lamp, 12); std::memcpy(light->hub, d.car->hub, 20); b.car = light; const Car &c = *d.car;
            b.vao = rlLoadVertexArray(); rlEnableVertexArray(b.vao); b.points = rlLoadVertexBuffer(c.points.data(), int(c.points.size() * sizeof(Point)), false);
            rlSetVertexAttribute(0, 3, RL_FLOAT, false, sizeof(Point), 0); rlEnableVertexAttribute(0); rlSetVertexAttribute(1, 4, 0x1400, true, sizeof(Point), 12); rlEnableVertexAttribute(1); rlSetVertexAttribute(2, 4, RL_FLOAT, false, sizeof(Point), 16); rlEnableVertexAttribute(2);
            if (!c.ground.empty() && (b.ground = rlLoadTexture(c.ground.data(), c.groundW, c.groundH, RL_PIXELFORMAT_UNCOMPRESSED_GRAY_ALPHA, 1)) != 0)
            {
                rlTextureParameters(b.ground, RL_TEXTURE_MIN_FILTER, RL_TEXTURE_FILTER_LINEAR); rlTextureParameters(b.ground, RL_TEXTURE_MAG_FILTER, RL_TEXTURE_FILTER_LINEAR); rlTextureParameters(b.ground, RL_TEXTURE_WRAP_S, RL_TEXTURE_WRAP_CLAMP); rlTextureParameters(b.ground, RL_TEXTURE_WRAP_T, RL_TEXTURE_WRAP_CLAMP);
            }
            if (!c.soft.empty()) { b.soft = rlLoadVertexBuffer(c.soft.data(), int(c.soft.size()), false); for (int i = 0; i < 6; ++i) { rlSetVertexAttribute(unsigned(3 + i), 4, 0x1401, true, 24, i * 4); rlEnableVertexAttribute(unsigned(3 + i)); } }
            b.corners = rlLoadVertexBufferElement(c.corners.data(), int(c.corners.size() * 4u), false); rlDisableVertexArray();
            const int form = formOf(d.job.car, d.job.paint); const std::shared_ptr<Car> whole_ = std::move(d.car);
            for (size_t i = 0; i < whole_->more.size(); ++i) rest_.push_back([whole_, form, i] { const auto &p = whole_->more[i]; g_bodies[form].more.push_back(made(p.rgba, p.w, p.h, true)); });
            rest_.push_back([form] { g_bodies[form].state = 2; });
        }
        else if (const auto it = g_skins.find(key(d.job.car, d.job.paint, d.job.side)); it != g_skins.end())
        {
            if (d.rgba.empty()) { it->second.state = 0; return; }
            gone(it->second.picture); gone(it->second.over); const int w1 = across(d.rgba, d.job.side), w2 = across(d.over, d.job.side); it->second.picture = made(d.rgba, w1, w1, true);
            if (d.over.empty()) { it->second.state = 2; return; }
            const auto of_ = it->first; const auto over_ = std::make_shared<std::vector<uint8_t>>(std::move(d.over)); (void)w2;
            rest_.push_back([of_, over_, w2] { if (const auto i = g_skins.find(of_); i != g_skins.end() && i->second.state == 1) { gone(i->second.over); i->second.over = made(*over_, w2, w2, true); i->second.state = 2; } });
        }
    }
    bool shader()
    {
        if (g_shader.id || g_broken) return !g_broken;
        g_shader = LoadShaderFromMemory(kCorner, kDot); int n = 0; for (const char *const name : {"lens", "kind", "eye", "gloss", "foot", "skin", "over", "whole", "dye", "hub", "air", "road", "deep", "sunlens", "photo", "beyond"}) g_at[n++] = GetShaderLocation(g_shader, name);
        if (!g_shader.id || g_at[0] < 0) { g_broken = true; std::fprintf(stderr, "[garage] the shader of the cars does not work here\n"); return false; }
        return true;
    }
    const Skin *skin(int car, uint32_t paint, int side) { Skin &s = g_skins[key(car, paint, side)]; s.used = g_picture; if (s.state == 2) return &s; ask({TheSkin, car, paint, side, g_picture}, s.state == 1); s.state = 1; return nullptr; }
    const Body *body(int car, uint32_t paint = 0) { Body &b = g_bodies[formOf(car, paint)]; b.used = g_picture; if (b.state == 2) return &b; if (b.state == 0) { b.state = 1; ask({TheCar, car, formOf(car, paint) >= kCars ? kV2 : 0u, 0, g_picture}); } return nullptr; }

    // How far each spot of the car is from the sun: made once for each shape, since the sun goes round with the car.
    const char *const kDeep = R"(#version 330
out vec4 colour; void main() { colour = vec4(gl_FragCoord.z, 0.0, 0.0, 1.0); }
)";
    const char *const kDeepCorner = R"(#version 330
layout(location = 0) in vec3 place; uniform mat4 lens; void main() { gl_Position = lens * vec4(place, 1.0); }
)";
    Texture2D g_air{}, g_road{}; Shader g_deep{}; int g_deepAt = -1;
    Matrix sunLens(const Car &c)
    {
        const Vector3 mid{(c.lo[0] + c.hi[0]) / 2, (c.lo[1] + c.hi[1]) / 2, (c.lo[2] + c.hi[2]) / 2}, sun{0.1524f, 0.7825f, -0.6037f}; const float r = Vector3Length({c.hi[0] - c.lo[0], c.hi[1] - c.lo[1], c.hi[2] - c.lo[2]}) * 0.5f + 0.05f;
        return MatrixMultiply(MatrixLookAt(Vector3Add(mid, Vector3Scale(sun, 8.0f)), mid, {0, 1, 0}), MatrixOrtho(-r, r, -r, r, 2.0, 14.0));
    }
    bool sunny(Body &b)
    {
        const Car &c = *b.car; if (!b.soft || !g_sky.good || g_broken) return false; if (b.deep) return true;
        if (!g_air.id) { g_air = made(g_sky.air, g_sky.w[0], g_sky.h[0], true); g_road = made(g_sky.road, g_sky.w[1], g_sky.h[1], false); SetTextureFilter(g_air, TEXTURE_FILTER_TRILINEAR); g_sky.air = {}; g_sky.road = {}; }
        if (!g_deep.id) { g_deep = LoadShaderFromMemory(kDeepCorner, kDeep); g_deepAt = GetShaderLocation(g_deep, "lens"); if (!g_deep.id || g_deepAt < 0) return false; }
        const int side = 2048; const unsigned frame = rlLoadFramebuffer(), depth = rlLoadTextureDepth(side, side, true); b.deep = rlLoadTexture(nullptr, side, side, RL_PIXELFORMAT_UNCOMPRESSED_R32, 1); if (!frame || !b.deep) return false;
        rlTextureParameters(b.deep, RL_TEXTURE_MIN_FILTER, RL_TEXTURE_FILTER_NEAREST); rlTextureParameters(b.deep, RL_TEXTURE_MAG_FILTER, RL_TEXTURE_FILTER_NEAREST); rlTextureParameters(b.deep, RL_TEXTURE_WRAP_S, RL_TEXTURE_WRAP_CLAMP); rlTextureParameters(b.deep, RL_TEXTURE_WRAP_T, RL_TEXTURE_WRAP_CLAMP);
        rlFramebufferAttach(frame, b.deep, RL_ATTACHMENT_COLOR_CHANNEL0, RL_ATTACHMENT_TEXTURE2D, 0); rlFramebufferAttach(frame, depth, RL_ATTACHMENT_DEPTH, RL_ATTACHMENT_RENDERBUFFER, 0); RenderTexture2D t{}; t.id = frame; t.texture = {b.deep, side, side, 1, RL_PIXELFORMAT_UNCOMPRESSED_R32};
        BeginTextureMode(t); ClearBackground(WHITE); rlDrawRenderBatchActive(); rlEnableDepthTest(); rlEnableDepthMask(); rlDisableBackfaceCulling(); rlDisableColorBlend(); rlEnableShader(g_deep.id); rlSetUniformMatrix(g_deepAt, sunLens(c)); rlEnableVertexArray(b.vao);
        for (const Part &q : c.parts) if (!(q.flags & (4 | 64))) drawPart(q.first, q.count);
        rlDisableVertexArray(); rlDisableShader(); rlEnableColorBlend(); rlDisableDepthTest(); rlEnableBackfaceCulling(); EndTextureMode(); rlUnloadFramebuffer(frame); return true;
    }
    // Tests: the camera of the picture of that car (SR_GARAGECAM, one line for each: eye, right, up, back, lens, shifts).
    const std::vector<std::array<float, 15>> &cameras() { static const std::vector<std::array<float, 15>> all = [] { std::vector<std::array<float, 15>> o; if (const char *file = std::getenv("SR_GARAGECAM")) { std::ifstream in(file); std::array<float, 15> a; while (true) { bool good = true; for (float &x : a) good = good && bool(in >> x); if (!good) break; o.push_back(a); } } return o; }(); return all; }

    void render(Spot &s, Body &b, const Skin &k)
    {
        const Want &w = s.want; const Car &c = *b.car; const bool front = w.shot == Front, newer = w.shot == Beside && (w.paint & kV2), low = w.shot == Low || newer; const int fine = std::max(w.w, w.h) > 1400 && w.shot != Photo ? 1 : 2; // twice as fine, unless it is big already
        if (s.render.texture.width != w.w * fine || s.render.texture.height != w.h * fine) { if (s.render.id) UnloadRenderTexture(s.render); s.render = LoadRenderTexture(w.w * fine, w.h * fine); if (!s.render.id) return; }
        const Vector3 mid{(c.lo[0] + c.hi[0]) / 2, (c.lo[1] + c.hi[1]) / 2, (c.lo[2] + c.hi[2]) / 2}; const float size = Vector3Length({c.hi[0] - c.lo[0], c.hi[1] - c.lo[1], c.hi[2] - c.lo[2]}), far_ = low ? 6.8f : size * (front ? 0.98f : 1.7f);
        const float a = ((front ? -20.0f : low ? -39.0f : -40.0f) + w.turn) * DEG2RAD, up = (front ? 17.0f : low ? 9.6f : 16.0f) * DEG2RAD; const Vector3 way{std::sin(a) * std::cos(up), std::sin(up), -std::cos(a) * std::cos(up)}, eye = Vector3Add(mid, Vector3Scale(way, far_)); const Matrix view = MatrixLookAt(eye, mid, {0, 1, 0});
        // It fills its picture; one that turns keeps the measure of its widest side.
        float l = 9e9f, r = -9e9f, d = 9e9f, u = -9e9f;
        for (size_t i = 0; i < c.points.size(); i += 3)
        {
            const Point &q = c.points[i]; const Vector3 e = Vector3Transform({q.x, q.y, q.z}, view); const float x = e.x / -e.z, y = e.y / -e.z; d = std::min(d, y); u = std::max(u, y); l = std::min(l, x); r = std::max(r, x);
        }
        const float aspect = float(w.w) / float(w.h), fx = front ? 0.97f : low ? 0.96f : 0.92f, fy = front ? 0.94f : newer ? 0.97f : low ? 0.90f : 0.82f; float wide = std::max((r - l) / fx, (u - d) / fy * aspect), cx = (l + r) / 2, cy = (u + d) / 2;
        if (w.shot == Turning) { wide = std::max(size * 0.98f / far_, size * 0.44f / far_ * aspect); cx = 0.0f; cy = -0.020f; }
        const Paint p_ = unpack(w.paint); const float n = 0.1f, half = wide / 2 * n, tall = half / aspect; const Matrix lens = MatrixFrustum(cx * n - half, cx * n + half, cy * n - tall, cy * n + tall, n, 60.0f), whole_ = MatrixMultiply(view, lens); Matrix whole = whole_; Vector3 eye_ = eye;
        if (w.shot == Photo && size_t(w.car) < cameras().size())
        {
            const auto &a_ = cameras()[size_t(w.car)]; const float half_ = 18.0f / a_[12], sx = a_[13] * 36.0f / a_[12], sy = a_[14] * 36.0f / a_[12], tall_ = half_ / aspect; eye_ = {a_[0], a_[1], a_[2]};
            const Vector3 R{a_[3], a_[4], a_[5]}, U{a_[6], a_[7], a_[8]}, B{a_[9], a_[10], a_[11]}; const Matrix v_{R.x, R.y, R.z, -Vector3DotProduct(R, eye_), U.x, U.y, U.z, -Vector3DotProduct(U, eye_), B.x, B.y, B.z, -Vector3DotProduct(B, eye_), 0, 0, 0, 1};
            whole = MatrixMultiply(v_, MatrixFrustum((sx - half_) * n, (sx + half_) * n, (sy - tall_) * n, (sy + tall_) * n, n, 60.0f));
        }
        const bool sun = p_.v2 && sunny(b);
        const Paint &p = p_; const float gloss[4] = {p.finish == 2 ? 0.10f : p.finish == 1 ? 0.85f : p.v2 ? 1.7f : 2.0f, p.finish == 2 ? 0.55f : 0.035f, p.finish == 1 ? 1.15f : p.finish == 2 ? 0.0f : 0.12f, p.v2 ? 1.42f : 1.85f};
        BeginTextureMode(s.render); ClearBackground({0, 0, 0, 0}); rlDrawRenderBatchActive(); rlEnableDepthTest(); rlEnableDepthMask(); rlDisableBackfaceCulling(); rlEnableColorBlend(); rlSetBlendMode(RL_BLEND_ALPHA_PREMULTIPLY);
        rlEnableShader(g_shader.id); rlSetUniformMatrix(g_at[0], whole); rlSetUniform(g_at[2], &eye_, RL_SHADER_UNIFORM_VEC3, 1); rlSetUniform(g_at[3], gloss, RL_SHADER_UNIFORM_VEC4, 1);
        const float foot[4] = {mid.x, mid.z, (c.hi[0] - c.lo[0]) * 0.36f, (c.hi[2] - c.lo[2]) * 0.40f}; rlSetUniform(g_at[4], foot, RL_SHADER_UNIFORM_VEC4, 1); const float all[2] = {float(w.w * fine), float(w.h * fine)}; rlSetUniform(g_at[7], all, RL_SHADER_UNIFORM_VEC2, 1); float dye[4] = {}; dye[3] = lampOf(c, p, dye) ? 1.0f : 0.0f; rlSetUniform(g_at[8], dye, RL_SHADER_UNIFORM_VEC4, 1); const float hub[4] = {c.hub[0], c.hub[1], c.hub[2], c.hub[4] * 0.98f}; rlSetUniform(g_at[9], hub, RL_SHADER_UNIFORM_VEC4, 1); const int zero = 0, one = 1; rlSetUniform(g_at[5], &zero, RL_SHADER_UNIFORM_INT, 1); rlSetUniform(g_at[6], &one, RL_SHADER_UNIFORM_INT, 1);
        {
            const auto &from = c.seenFrom; const Vector3 d1 = Vector3Normalize(Vector3Subtract(eye_, mid)), d2 = Vector3Normalize(Vector3Subtract({from[0], from[1], from[2]}, mid)); const float near_ = std::clamp((Vector3DotProduct(d1, d2) - 0.966f) / 0.030f, 0.0f, 1.0f); // from where the pictures look the reflections are known exactly
            const float photo[4] = {sun ? 1.0f : 0.0f, g_sky.bright[0], g_sky.bright[1], 1.0867f}, beyond[4] = {g_sky.beyond[0], g_sky.beyond[1], g_sky.beyond[2], near_}; const int slots[3] = {2, 3, 4}; for (int i = 0; i < 3; ++i) rlSetUniform(g_at[10 + i], &slots[i], RL_SHADER_UNIFORM_INT, 1);
            if (sun) { rlSetUniformMatrix(g_at[13], sunLens(c)); const unsigned of[3] = {g_air.id, g_road.id, b.deep}; for (int i = 0; i < 3; ++i) { rlActiveTextureSlot(2 + i); rlEnableTexture(of[i]); } rlActiveTextureSlot(0); }
            rlSetUniform(g_at[14], photo, RL_SHADER_UNIFORM_VEC4, 1); rlSetUniform(g_at[15], beyond, RL_SHADER_UNIFORM_VEC4, 1);
        }
        const auto kind = [&](float x, float y, float z, float q) { const float v[4] = {x, y, z, q}; rlSetUniform(g_at[1], v, RL_SHADER_UNIFORM_VEC4, 1); };
        const auto picture = [&](int i) { return i == 0 ? k.picture.id : i == c.over && k.over.id ? k.over.id : i - 1 < int(b.more.size()) ? b.more[size_t(i - 1)].id : rlGetTextureIdDefault(); };
        // The shadow on the floor, then what is solid, then what one sees through, the glass last.
        {
            static unsigned floor = 0, dots = 0; if (!floor) { const Point z{}; (void)z; floor = rlLoadVertexArray(); }
            const float y = c.lo[1] - 0.004f, L = mid.x - 6.0f, Q = mid.x + 6.0f, A = mid.z - 7.0f, Z = mid.z + 7.0f; const Point q[6] = {{L, y, A, 0, 127, 0, 127}, {Q, y, A, 0, 127, 0, 127}, {Q, y, Z, 0, 127, 0, 127}, {L, y, A, 0, 127, 0, 127}, {Q, y, Z, 0, 127, 0, 127}, {L, y, Z, 0, 127, 0, 127}};
            rlEnableVertexArray(floor); if (!dots) { dots = rlLoadVertexBuffer(q, sizeof q, true); rlSetVertexAttribute(0, 3, RL_FLOAT, false, sizeof(Point), 0); rlEnableVertexAttribute(0); rlSetVertexAttribute(1, 4, 0x1400, true, sizeof(Point), 12); rlEnableVertexAttribute(1); rlSetVertexAttribute(2, 4, RL_FLOAT, false, sizeof(Point), 16); rlEnableVertexAttribute(2); } else rlUpdateVertexBuffer(dots, q, sizeof q, 0);
            if (b.ground) { rlSetUniform(g_at[4], c.groundAt, RL_SHADER_UNIFORM_VEC4, 1); rlActiveTextureSlot(0); rlEnableTexture(b.ground); }
            kind(3, 0, b.ground ? 1.0f : 0.0f, 0); rlDisableDepthMask(); rlDrawVertexArray(0, 6); rlEnableDepthMask(); if (b.ground) rlSetUniform(g_at[4], foot, RL_SHADER_UNIFORM_VEC4, 1);
        }
        rlEnableVertexArray(b.vao);
        for (int round = 0; round < 3; ++round)
            for (const Part &q : c.parts)
            {
                const bool glass = q.flags & (4 | 64), air = q.flags & 64, through = (q.flags & 1) && !(q.flags & 2) && !glass; if (round != (glass ? 2 : through ? 1 : 0)) continue;
                rlActiveTextureSlot(0); rlEnableTexture(picture(q.picture == 255 ? -1 : q.picture)); const bool over = q.over != 255; rlActiveTextureSlot(1); rlEnableTexture(over ? picture(q.over) : rlGetTextureIdDefault());
                kind(air ? 5.0f : glass ? 2.0f : q.flags & 32 ? 4.0f : q.flags & 8 ? 1.0f : 0.0f, q.flags & 16 ? 1.0f : 0.0f, q.flags & 128 ? glass ? 1.0f : -1.0f : glass || q.picture == 0 ? 0.0f : q.flags & 2 ? 2.0f : through ? 1.0f : 0.0f, over ? 1.0f : 0.0f); if (sun && glass && !air) { kind(2.0f, 0.0f, 2.0f, 0.0f); rlDisableDepthMask(); drawPart(q.first, q.count); rlEnableDepthMask(); kind(2.0f, 0.0f, 1.0f, 0.0f); }
                if (air) rlDisableDepthMask(); drawPart(q.first, q.count); if (air) rlEnableDepthMask();
            }
        rlDisableVertexArray(); for (int i = 4; i > 0; --i) { rlActiveTextureSlot(i); rlDisableTexture(); } rlActiveTextureSlot(0); rlDisableTexture(); rlDisableShader(); rlSetBlendMode(RL_BLEND_ALPHA); rlDisableDepthTest(); rlEnableBackfaceCulling(); EndTextureMode();
        GenTextureMipmaps(&s.render.texture); SetTextureFilter(s.render.texture, TEXTURE_FILTER_TRILINEAR); SetTextureWrap(s.render.texture, TEXTURE_WRAP_CLAMP); s.shown = w; g_lastMade = seconds();
    }
}

int tintOf(int drawing, int body)
{
    static constexpr int of[kDrawings] = {3, 3, 4, 0, 1, 0, 4, 6}, other[kColours] = {1, 0, 0, 4, 1, 0, 0, 0, 0, 0}; const int t = of[std::clamp(drawing, 0, kDrawings - 1)]; return t == body ? other[t] : t;
}
uint32_t pack(const Paint &p)
{
    if (plain(p) && p.number < 0) return p.v2 ? kV2 : 0u;
    const uint32_t drawn = p.drawing > 0 ? uint32_t(std::min(p.drawing, kDrawings - 1)) : 0u;
    return uint32_t(std::clamp(p.body + 1, 0, kColours)) | uint32_t(std::clamp(p.stripe + 1, 0, kColours)) << 4 | drawn << 8 | (drawn ? uint32_t(std::clamp(p.tint, 0, kColours - 1)) << 12 | uint32_t(std::clamp(p.size, 0, kSizes - 1)) << 18 : 5u << 18) | uint32_t(std::clamp(p.finish, 0, kFinishes - 1)) << 16 | uint32_t(std::clamp(p.number, -1, kNumbers - 1) + 1) << 22 | (p.v2 ? kV2 : 0u);
}
Paint unpack(uint32_t b)
{
    Paint p; p.v2 = (b & kV2) != 0; b &= ~kV2; if (!b) return p;
    p.body = std::min(int(b & 15u), kColours) - 1; p.stripe = std::min(int(b >> 4 & 15u), kColours) - 1; p.drawing = std::min(int(b >> 8 & 15u), kDrawings - 1); p.tint = p.drawing ? std::min(int(b >> 12 & 15u), kColours - 1) : 3; p.finish = std::min(int(b >> 16 & 3u), kFinishes - 1); p.size = std::min(int(b >> 18 & 15u), kSizes - 1); p.number = std::min(int(b >> 22 & 127u), kNumbers) - 1; return p;
}
bool ready() { static const bool there = [] { std::error_code e; return std::filesystem::exists(folder() / L"24.car", e); }(); return there && !g_broken; }
bool there(int spot, int car, uint32_t paint) { if (spot < 0 || spot >= 48 || car < 0 || car >= kCars || !ready()) return false; const Spot &s = g_spots[spot]; return s.shown.car == car && formOf(car, s.shown.paint) == formOf(car, paint) && s.render.id != 0; }
void near(int car) { if (car >= 0 && car < kCars && ready()) body(car); }
bool versions(int car) { static const std::array<bool, kCars> there = [] { std::array<bool, kCars> o{}; for (int i = 0; i < kCars; ++i) { std::error_code e; wchar_t name[16]; std::swprintf(name, 16, L"%02d-v2.car", i); o[size_t(i)] = std::filesystem::exists(folder() / name, e) && srmods::versions(i); } return o; }(); return car >= 0 && car < kCars && there[size_t(car)] && ready(); }
bool show(int spot, int car, uint32_t paint, Shot shot, float turn, float x, float y, float w, float h, float seen, bool dark, float fine)
{
    if (spot < 0 || spot >= 48 || car < 0 || car >= kCars || !ready()) return false;
    Spot &s = g_spots[spot]; const float k = fine > 0.0f ? fine / w : srpaint::scale(); s.want = {car, paint, shot, turn, std::max(16, int(w * k + 0.5f)), std::max(16, int(h * k + 0.5f))}; s.used = g_picture;
    if (s.shown.car != car || formOf(car, s.shown.paint) != formOf(car, paint) || !s.render.id) return false;
    srpaint::render(s.render.texture, x, y, w, h, seen, dark); return true;
}
void work()
{
    const uint64_t now = ++g_picture; take(); if (!ready()) return;
    bool any = false; for (const Spot &s : g_spots) any = any || s.used + 1u >= now; if (any && !shader()) return;
    int made_ = 0;
    for (Spot &s : g_spots)
    {
        if (s.used + 1u < now || s.want.car < 0) { if (s.render.id && s.used + 240u < now) { UnloadRenderTexture(s.render); s.render = {}; s.shown = {}; } continue; }
        const Body *const b = body(s.want.car, s.want.paint); const Skin *const k = skin(s.want.car, s.want.paint, s.want.shot == Small ? kLittle : kSide);
        if (b && k && !(s.want == s.shown) && made_ < 6) { render(s, const_cast<Body &>(*b), *k); ++made_; }
    }
    if (static const char *const to = std::getenv("SR_CARPICS"); to) // for making the pictures of the cars: each one as it came, from its two sides
    {
        static int n = 0; if (n < kCars * 2)
        {
            const bool ahead = n >= kCars; const float w = ahead ? 1600.0f : 1300.0f, h = ahead ? 900.0f : 761.0f; show(47, n % kCars, 0, ahead ? Front : Beside, 0, 9000, 9000, w, h, 1.0f, false, w);
            if (Spot &s = g_spots[47]; s.render.id && s.want == s.shown && s.want.car == n % kCars) { Image i = LoadImageFromTexture(s.render.texture); ImageFlipVertical(&i); ExportImage(i, TextFormat("%s/%s-%02d.png", to, ahead ? "frente" : "carro", n % kCars)); UnloadImage(i); if (++n == kCars * 2) std::fprintf(stderr, "[garage] all the pictures are there\n"); }
        }
    }
    // What was not looked at for some time goes.
    if (now % 60u == 0) { for (auto i = g_skins.begin(); i != g_skins.end();) if (i->second.used + 300u < now && i->second.state != 1) { gone(i->second.picture); gone(i->second.over); i = g_skins.erase(i); } else ++i; for (Body &b : g_bodies) if (b.state == 2 && b.used + 600u < now) gone(b); }
}
void wear(const std::array<uint32_t, kCars> &paints, uint32_t near_)
{
    if (!ready() || !srgpu::on()) return;
    for (int i = 0; i < kCars; ++i) if (const bool close = (near_ >> i) & 1u; !((g_wornTold >> i) & 1u) || paints[size_t(i)] != g_worn[size_t(i)] || ((paints[size_t(i)] & kV2) && close != bool((g_wornNear >> i) & 1u))) { g_wornTold |= 1u << i; g_worn[size_t(i)] = paints[size_t(i)]; g_wornNear = close ? g_wornNear | 1u << i : g_wornNear & ~(1u << i); ask({TheRace, i, paints[size_t(i)], kSide, g_picture, !close}); }
}
bool lights(int car, float (&rgb)[3])
{
    if (car < 0 || car >= kCars) return false;
    const Paint p = unpack(g_worn[size_t(car)]); if (p.stripe < 0) return false;
    const Color k = kColour[std::clamp(p.stripe, 0, kColours - 1)]; const float most = float(std::max({k.r, k.g, k.b})), full = most < 60.0f ? 0.0f : 1.0f / most; // black: they are out
    rgb[0] = float(k.r) * full; rgb[1] = float(k.g) * full; rgb[2] = float(k.b) * full; return true;
}
void rest() { for (Spot &s : g_spots) s.used = 0; }
}
