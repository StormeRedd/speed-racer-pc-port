#include "sr_garage.h"
#include "sr_config.h"
#include "sr_paint.h"
#include "gs/sr_gpu.h"
#include "raymath.h"
#include "rlgl.h"
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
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

namespace srgarage
{
extern const Color kColour[kColours] = {{244, 246, 250, 255}, {24, 26, 30, 255}, {216, 20, 28, 255}, {255, 122, 0, 255}, {255, 210, 30, 255}, {40, 180, 74, 255}, {20, 188, 220, 255}, {16, 64, 200, 255}, {122, 48, 216, 255}, {240, 90, 180, 255}};
namespace
{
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
        bool good = false; float lo[3] = {}, hi[3] = {}, stripes = 0.0f; std::vector<Name> names, names3 /* of the simpler model, worn by the cars of the others */, names2; /* of the picture that lies over the paint, where it changes with it */ int over = 255; std::vector<Point> points; std::vector<uint16_t> corners; std::vector<Part> parts;
        struct Picture { int w = 0, h = 0; std::vector<uint8_t> rgba; }; std::vector<Picture> more; Picture second, change; Flat large, little, far_, farClean; std::vector<Point> farPoints; std::vector<uint16_t> farCorners; std::vector<uint8_t> farRaw[2]; /* only a race needs it, so it is opened there */ // change: red what takes the colour of the stripes, green what goes away under a new paint, blue its light
    };
    struct Drawing { std::vector<uint8_t> tone, cover; } g_drawings[kDrawings];

    void lay(const Car &c, Flat &f, const std::vector<Point> &points, const std::vector<uint16_t> &corners, const std::vector<Part> &parts) // where each dot of the texture lies on the car
    {
        const int W = f.side; f.at.assign(size_t(W) * W * 3u, 0xFFFFu); std::vector<float> dense(size_t(W) * W, 0.0f);
        const float length = std::max(0.01f, c.hi[2] - c.lo[2]), half = std::max(c.hi[0], -c.lo[0]), high = std::max(0.01f, c.hi[1] - c.lo[1] + half);
        for (const Part &p : parts)
        {
            if (p.picture != 0) continue;
            for (uint32_t i = 0; i + 2 < p.count; i += 3)
            {
                const Point *q[3]; for (int k = 0; k < 3; ++k) q[k] = &points[corners[p.first + i + k]];
                float X[3], Y[3]; for (int k = 0; k < 3; ++k) X[k] = q[k]->u * float(W), Y[k] = q[k]->v * float(W);
                const float mx = std::floor(std::min({X[0], X[1], X[2]}) / float(W)) * float(W), my = std::floor(std::min({Y[0], Y[1], Y[2]}) / float(W)) * float(W);
                for (int k = 0; k < 3; ++k) X[k] -= mx, Y[k] -= my;
                const float D = (Y[1] - Y[2]) * (X[0] - X[2]) + (X[2] - X[1]) * (Y[0] - Y[2]); if (std::abs(D) < 0.1f) continue;
                const Vector3 a{q[1]->x - q[0]->x, q[1]->y - q[0]->y, q[1]->z - q[0]->z}, b{q[2]->x - q[0]->x, q[2]->y - q[0]->y, q[2]->z - q[0]->z};
                const float w = Vector3Length(Vector3CrossProduct(a, b)) / std::abs(D);
                const int x0 = int(std::floor(std::min({X[0], X[1], X[2]}) - 1.0f)), x1 = int(std::ceil(std::max({X[0], X[1], X[2]}) + 1.0f)), y0 = int(std::floor(std::min({Y[0], Y[1], Y[2]}) - 1.0f)), y1 = int(std::ceil(std::max({Y[0], Y[1], Y[2]}) + 1.0f));
                if (x1 - x0 > W * 3 / 2 || y1 - y0 > W * 3 / 2) continue;
                const float pad = 0.02f;
                for (int y = y0; y <= y1; ++y)
                    for (int x = x0; x <= x1; ++x)
                    {
                        const float px = float(x) + 0.5f, py = float(y) + 0.5f, l0 = ((Y[1] - Y[2]) * (px - X[2]) + (X[2] - X[1]) * (py - Y[2])) / D, l1 = ((Y[2] - Y[0]) * (px - X[2]) + (X[0] - X[2]) * (py - Y[2])) / D, l2 = 1.0f - l0 - l1;
                        if (l0 < -pad || l1 < -pad || l2 < -pad) continue;
                        const size_t at = size_t((y % W + W) % W) * W + size_t((x % W + W) % W); if (dense[at] >= w) continue;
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
    std::shared_ptr<Car> readCar(int which)
    {
        auto c = std::make_shared<Car>(); wchar_t name[16]; std::swprintf(name, 16, L"%02d.car", which); const std::vector<unsigned char> d = bytes(folder() / name);
        size_t at = 8; const auto take = [&](void *to, size_t n) { if (at + n > d.size()) return false; if (n) std::memcpy(to, d.data() + at, n); at += n; return true; };
        uint32_t n[10] = {}, many[2] = {}; if (d.size() < 92 || std::memcmp(d.data(), "SRCAR04", 8) != 0 || !take(c->lo, 12) || !take(c->hi, 12) || !take(&c->stripes, 4) || !take(n, 40) || !take(many, 8) || many[0] > 16u || many[1] > 16u) return c;
        if (n[0] > 16u || n[1] > 65535u || n[2] > 200000u || n[3] > 500u || n[4] < 2u || n[4] > 40u || n[5] > 16u || n[7] > 16u || n[8] > 65535u || n[9] > 200000u || n[4] < 2u + (n[5] ? 2u : 0u) + (n[7] ? 2u : 0u)) return c;
        const uint32_t farAt = n[7] ? n[4] - 2u : n[4], overAt = n[5] ? farAt - 2u : farAt; std::vector<Point> &farPoints = c->farPoints; std::vector<uint16_t> &farCorners = c->farCorners; farPoints.resize(n[8]); farCorners.resize(n[9] + (n[9] & 1u));
        c->names.resize(n[0]); c->names2.resize(n[5]); c->names3.resize(n[7]); c->stamps.resize(many[0]); c->farStamps.resize(many[1]); c->over = int(n[6]); c->points.resize(n[1]); c->corners.resize(n[2] + (n[2] & 1u)); c->parts.resize(n[3]); std::vector<uint32_t> sizes(n[4]);
        if (!take(c->names.data(), n[0] * sizeof(Name)) || !take(c->names2.data(), n[5] * sizeof(Name)) || !take(c->names3.data(), n[7] * sizeof(Name)) || !take(c->stamps.data(), many[0] * sizeof(Stamp)) || !take(c->farStamps.data(), many[1] * sizeof(Stamp)) || !take(c->points.data(), n[1] * sizeof(Point)) || !take(c->corners.data(), c->corners.size() * 2u) || !take(c->parts.data(), n[3] * sizeof(Part)) || !take(farPoints.data(), n[8] * sizeof(Point)) || !take(farCorners.data(), farCorners.size() * 2u) || !take(sizes.data(), n[4] * 4u)) return c;
        for (const uint16_t q : c->corners) if (q >= n[1]) return c;
        for (const uint16_t q : farCorners) if (n[8] && q >= n[8]) return c;
        for (const Part &p : c->parts) if (uint64_t(p.first) + p.count > n[2]) return c;
        for (uint32_t i = 0; i < n[4]; ++i)
        {
            if (at + sizes[i] > d.size()) return c;
            if (i >= farAt) { c->farRaw[i - farAt].assign(d.begin() + ptrdiff_t(at), d.begin() + ptrdiff_t(at + sizes[i])); at += sizes[i]; continue; }
            int w = 0, h = 0, k = 0; stbi_uc *const got = stbi_load_from_memory(d.data() + at, int(sizes[i]), &w, &h, &k, i < 2u ? 3 : 4); at += sizes[i]; if (!got) return c;
            if (i < 2u) { if (w != kSide || h != kSide) { stbi_image_free(got); return c; } (i ? c->large.mask : c->large.base).assign(got, got + size_t(w) * h * 3u); }
            else { Car::Picture p; p.w = w; p.h = h; p.rgba.assign(got, got + size_t(w) * h * 4u); if (n[5] && i == overAt) c->second = std::move(p); else if (n[5] && i == overAt + 1u) c->change = std::move(p); else c->more.push_back(std::move(p)); }
            stbi_image_free(got);
        }
        if (n[5] && (c->second.w != kSide || c->second.h != kSide)) return c; if (c->change.w != kSide || c->change.h != kSide) c->change = {}; // nothing of it goes with the paint
        c->large.side = kSide; lay(*c, c->large, c->points, c->corners, c->parts); shrink(c->large, c->little, kLittle); c->good = true; return c;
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
                    const float w = side == kSide ? 0.006f : 0.016f, at = racing ? off / size : off, wide = soft(0.10f - w, 0.10f + w, at) * (1.0f - soft(0.24f - w, 0.24f + w, at)), thin = soft(0.285f - w, 0.285f + w, at) * (1.0f - soft(0.31f - w, 0.31f + w, at));
                    const float *const one = racing ? tint.mid : stripe, *const other = p.stripe >= 0 ? stripe : tint.mid; for (int k = 0; k < 3; ++k) { now[k] += (lit(one[k]) - now[k]) * wide; now[k] += (lit(other[k]) - now[k]) * thin; if (racing) second[k] += (lit(one[k]) - second[k]) * wide, second[k] += (lit(other[k]) - second[k]) * thin; }
                }
            }
            if (p.finish == 1) { uint32_t r = uint32_t(i) * 2654435761u; r ^= r >> 15; r *= 2246822519u; r ^= r >> 13; const float s = 1.0f + (float(r & 255u) / 255.0f - 0.5f) * 0.16f; for (int k = 0; k < 3; ++k) now[k] *= s, second[k] *= s; } // the grains of the metal
            for (int k = 0; k < 3; ++k) { const float rest = own[k] * (1.0f - A - B); o[k] = uint8_t(std::clamp(rest + now[k] * A + second[k] * B, 0.0f, 1.0f) * 255.0f + 0.5f); }
        }
        return out;
    }

    bool plain(const Paint &p) { return p.body < 0 && p.stripe < 0 && p.drawing <= 0 && p.finish <= 0; } // only the number is another one
    // What lies over the paint of that car, as it goes with this one. Empty: as it came.
    std::vector<uint8_t> over(const Car &c, uint32_t bits, int side)
    {
        const Paint p = unpack(bits); const bool changes = !c.change.rgba.empty() && !plain(p), red = changes && p.stripe >= 0; if (c.names2.empty() || !bits || (!changes && p.number < 0)) return {};
        std::vector<uint8_t> sheet = c.second.rgba; stamp(c.stamps, p.number, sheet.data(), kSide, kSide, true, 0); static const uint8_t none[4] = {};
        const int step = kSide / side; std::vector<uint8_t> out(size_t(side) * side * 4u); const Color k = kColour[std::clamp(p.stripe, 0, kColours - 1)]; const float to[3] = {deep(k.r), deep(k.g), deep(k.b)};
        for (int y = 0; y < side; ++y)
            for (int x = 0; x < side; ++x)
            {
                float sum[4] = {}, had = 0.0f;
                for (int j = 0; j < step; ++j)
                    for (int i = 0; i < step; ++i)
                    {
                        const size_t at = (size_t(y * step + j) * kSide + size_t(x * step + i)) * 4u; const uint8_t *const b = &sheet[at], *const m = changes ? &c.change.rgba[at] : none; const float take_ = red ? m[0] / 255.0f : 0.0f, a = float(b[3]) * (1.0f - m[1] / 255.0f);
                        for (int n = 0; n < 3; ++n) sum[n] += (b[n] / 255.0f * (1.0f - take_) + std::max(to[n], 0.045f) * (m[2] / 255.0f) * kLevel * 1.15f * take_) * (a + 0.01f); sum[3] += a; had += a + 0.01f;
                    }
                uint8_t *const o = &out[(size_t(y) * side + x) * 4u]; for (int n = 0; n < 3; ++n) o[n] = uint8_t(std::clamp(sum[n] / had, 0.0f, 1.0f) * 255.0f + 0.5f); o[3] = uint8_t(std::clamp(sum[3] / float(step * step), 0.0f, 255.0f) + 0.5f);
            }
        return out;
    }

    // --- the thread
    enum { TheCar, TheSkin, TheRace };
    struct Job { int kind = 0, car = 0; uint32_t paint = 0; int side = 0; uint64_t at = 0; };
    struct Done { Job job; std::shared_ptr<Car> car; std::vector<uint8_t> rgba, over; };
    std::mutex g_lock; std::condition_variable g_call; std::deque<Job> g_jobs; std::deque<Done> g_done; bool g_runs = false; std::atomic<uint64_t> g_picture{1};
    std::array<uint32_t, kCars> g_worn{};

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
            auto it = cars.find(job.car);
            if (it == cars.end())
            {
                const double t = seconds(); it = cars.emplace(job.car, std::pair{readCar(job.car), uint64_t(0)}).first; std::fprintf(stderr, "[garage] car %d %s in %.0f ms\n", job.car, it->second.first->good ? "read" : "is NOT there", 1000.0 * (seconds() - t));
                while (cars.size() > 4u) { auto old = cars.end(); for (auto i = cars.begin(); i != cars.end(); ++i) if (i != it && (old == cars.end() || i->second.second < old->second.second)) old = i; cars.erase(old); }
            }
            it->second.second = ++uses; const std::shared_ptr<Car> car = it->second.first; Done done{job, nullptr, {}, {}};
            if (job.kind == TheCar) done.car = car;
            else if (car->good)
            {
                const double t = seconds();
                if (job.paint) done.rgba = paint(*car, job.side == kSide ? car->large : car->little, job.paint), done.over = over(*car, job.paint, job.side);
                if (job.kind == TheRace)
                {
                    static_assert(sizeof(Name) == 3 * sizeof(uint64_t)); const Paint p = unpack(job.paint);
                    srgpu::paint(reinterpret_cast<const uint64_t *>(car->names.data()), uint32_t(car->names.size()), job.paint && !plain(p) ? done.rgba.data() : nullptr, uint32_t(job.side), p.finish == 2);
                    if (!car->names2.empty()) srgpu::paint(reinterpret_cast<const uint64_t *>(car->names2.data()), uint32_t(car->names2.size()), done.over.empty() ? nullptr : done.over.data(), uint32_t(job.side), p.finish == 2);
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
        for (Job &j : g_jobs) if (j.kind == job.kind && j.car == job.car && (job.kind == TheRace || (j.paint == job.paint && j.side == job.side))) { j.paint = job.paint; j.at = job.at; return; }
        if (!again) { g_jobs.push_back(job); g_call.notify_one(); }
    }

    // --- the window's side
    struct Body { int state = 0; std::shared_ptr<Car> car; unsigned vao = 0, points = 0, corners = 0; std::vector<Texture2D> more; uint64_t used = 0; } g_bodies[kCars];
    struct Skin { int state = 0; Texture2D picture{}, over{}; uint64_t used = 0; }; std::map<uint64_t, Skin> g_skins; // 1 asked, 2 there
    struct Want { int car = -1; uint32_t paint = 0; Shot shot = Beside; float turn = 0.0f; int w = 0, h = 0; bool operator==(const Want &) const = default; };
    struct Spot { Want want, shown; RenderTexture2D render{}; uint64_t used = 0; } g_spots[48];
    Shader g_shader{}; int g_at[16] = {}; bool g_broken = false; double g_lastMade = 0.0;

    const char *const kCorner = R"(#version 330
layout(location = 0) in vec3 place; layout(location = 1) in vec4 way; layout(location = 2) in vec4 uv;
uniform mat4 lens; uniform vec4 kind; out vec3 p; out vec3 n; out float sky; out vec4 t;
void main() { p = place; n = way.xyz; sky = way.w; t = uv; gl_Position = lens * vec4(place, 1.0); if (kind.y > 0.5) gl_Position.z -= 0.00025 * gl_Position.w; }
)";
    // kind: 0 paint, 1 wheel, 2 glass, 3 the shadow on the floor; lies on another; how much a see-through part is there; has a second picture
    const char *const kDot = R"(#version 330
in vec3 p; in vec3 n; in float sky; in vec4 t; out vec4 colour;
uniform sampler2D skin; uniform sampler2D over; uniform vec4 kind; uniform vec3 eye; uniform vec3 look; uniform vec4 gloss; uniform vec4 foot; uniform vec2 whole;
float box(vec2 q, vec2 c, vec2 h, float s) { vec2 d = abs(q - c) - h; return smoothstep(s, -s, max(d.x, d.y)); }
vec3 around(vec3 d, float s) // the studio: long lamps above, one at the side, a floor that gives little back
{
    float h = d.y; vec3 c = mix(vec3(0.045, 0.040, 0.045), vec3(0.20, 0.20, 0.225), smoothstep(-0.25, 0.10, h)); c = mix(c, vec3(0.34, 0.345, 0.37), smoothstep(0.10, 1.0, h));
    c += vec3(0.16, 0.16, 0.18) * exp(-h * h * 60.0);
    if (h > 0.02) { vec2 q = d.xz / h; c += 3.6 * box(q, vec2(-0.62, -0.35), vec2(0.10, 1.10), s) + 2.6 * box(q, vec2(0.50, -0.25), vec2(0.08, 1.05), s) + 0.9 * box(q, vec2(-2.4, -0.2), vec2(0.35, 1.6), s * 3.0); }
    return c;
}
void main()
{
    if (kind.x > 2.5) { vec2 q = max(abs(p.xz - foot.xy) - foot.zw, 0.0); float d = length(q); vec2 e = min(gl_FragCoord.xy, whole - gl_FragCoord.xy) / whole.y; float a = 0.80 * exp(-d * d * 9.0) * smoothstep(1.2, 0.5, d) * smoothstep(0.0, 0.13, min(e.x, e.y)); colour = vec4(0.0, 0.0, 0.0, a); return; }
    vec3 v = normalize(eye - p), N = normalize(n); if (dot(N, v) < 0.0) N = normalize(N - 2.0 * dot(N, v) * v * 0.98);
    float nv = max(dot(N, v), 0.001), f = pow(1.0 - nv, 5.0); vec3 R = reflect(-v, N);
    if (kind.x > 1.5) { vec3 c = vec3(0.012, 0.016, 0.022) + around(R, 0.05) * (0.06 + 0.70 * f); float a = 0.46 + 0.4 * f; c = 1.0 - exp(-c * 1.35); colour = vec4(pow(c, vec3(1.0 / 2.2)) * a, a); return; }
    vec4 base = texture(skin, t.xy); float a = 1.0;
    if (kind.z > 0.5) { a = clamp(base.a * 2.0, 0.0, 1.0); if (kind.z > 1.5) { if (a < 0.5) discard; a = 1.0; } else if (a < 0.02) discard; }
    if (kind.w > 0.5) { vec4 o = texture(over, t.zw); base.rgb = mix(base.rgb, o.rgb, clamp(o.a * 2.0, 0.0, 1.0)); }
    vec3 c = pow(base.rgb, vec3(2.2)); float wheel = step(0.5, kind.x); c *= mix(gloss.w, 1.25, wheel); float grey = dot(c, vec3(0.3, 0.6, 0.1)); c = max(mix(vec3(grey), c, 1.10), 0.0);
    vec3 key = normalize(vec3(-0.50, 0.80, -0.45)), side = normalize(vec3(0.70, 0.45, -0.35)), back = normalize(vec3(-0.75, 0.30, 0.65));
    float shade = mix(0.30, 1.0, sky); vec3 lit = vec3(0.36, 0.36, 0.38) * (0.55 + 0.45 * N.y) * sky + 1.00 * max(dot(N, key), 0.0) * shade + 0.36 * max(dot(N, side), 0.0) * shade + vec3(0.22, 0.14, 0.13) * max(dot(N, back), 0.0) * shade + 0.10 * max(dot(N, v), 0.0);
    vec3 o = c * lit * 1.30;
    float coat = mix(gloss.x, 0.10, wheel); vec3 mirror = around(R, gloss.y); o += mirror * (0.045 + 0.62 * f) * coat * mix(0.25, 1.0, sky);
    o += c * around(normalize(mix(R, N, 0.35)), 0.5) * gloss.z * mix(0.3, 1.0, sky) * (1.0 - wheel); // the metal under the varnish takes its own colour
    vec3 H = normalize(key + v); o += vec3(0.5) * pow(max(dot(N, H), 0.0), mix(26.0, 90.0, gloss.x)) * mix(0.10, 0.5, gloss.x) * shade * (1.0 - 0.6 * wheel);
    o = 1.0 - exp(-o * 1.35); colour = vec4(pow(o, vec3(1.0 / 2.2)) * a, a);
}
)";
    uint64_t key(int car, uint32_t paint, int side) { return uint64_t(paint) | uint64_t(uint32_t(car)) << 32 | uint64_t(uint32_t(side)) << 40; }
    void gone(Texture2D &t) { if (t.id) UnloadTexture(t); t = {}; }
    void gone(Body &b) { if (b.vao) rlUnloadVertexArray(b.vao); if (b.points) rlUnloadVertexBuffer(b.points); if (b.corners) rlUnloadVertexBuffer(b.corners); for (Texture2D &t : b.more) gone(t); b = {}; }
    Texture2D made(const std::vector<uint8_t> &rgba, int w, int h, bool around)
    {
        Texture2D t = LoadTextureFromImage(Image{const_cast<uint8_t *>(rgba.data()), w, h, 1, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8});
        if (t.id) { GenTextureMipmaps(&t); SetTextureFilter(t, TEXTURE_FILTER_ANISOTROPIC_8X); SetTextureWrap(t, around ? TEXTURE_WRAP_REPEAT : TEXTURE_WRAP_CLAMP); } return t;
    }
    void take() // what the thread has finished: one heavy thing for each picture
    {
        Done d; { std::lock_guard<std::mutex> hold(g_lock); if (g_done.empty()) return; d = std::move(g_done.front()); g_done.pop_front(); }
        if (d.job.kind == TheCar)
        {
            Body &b = g_bodies[d.job.car]; if (!d.car || !d.car->good) { b.state = 3; return; }
            // Only what is drawn is kept here; the big pictures stay with the thread, for as long as it needs them.
            auto light = std::make_shared<Car>(); light->good = true; std::memcpy(light->lo, d.car->lo, 24); light->points = d.car->points; light->parts = d.car->parts; light->over = d.car->over; b.car = light; const Car &c = *d.car;
            b.vao = rlLoadVertexArray(); rlEnableVertexArray(b.vao); b.points = rlLoadVertexBuffer(c.points.data(), int(c.points.size() * sizeof(Point)), false);
            rlSetVertexAttribute(0, 3, RL_FLOAT, false, sizeof(Point), 0); rlEnableVertexAttribute(0); rlSetVertexAttribute(1, 4, 0x1400, true, sizeof(Point), 12); rlEnableVertexAttribute(1); rlSetVertexAttribute(2, 4, RL_FLOAT, false, sizeof(Point), 16); rlEnableVertexAttribute(2);
            b.corners = rlLoadVertexBufferElement(c.corners.data(), int(c.corners.size() * 2u), false); rlDisableVertexArray();
            for (const auto &p : c.more) b.more.push_back(made(p.rgba, p.w, p.h, true));
            b.state = 2;
        }
        else if (const auto it = g_skins.find(key(d.job.car, d.job.paint, d.job.side)); it != g_skins.end())
        {
            if (d.rgba.empty()) { it->second.state = 0; return; }
            gone(it->second.picture); gone(it->second.over); it->second.picture = made(d.rgba, d.job.side, d.job.side, true); if (!d.over.empty()) it->second.over = made(d.over, d.job.side, d.job.side, true); it->second.state = 2;
        }
    }
    bool shader()
    {
        if (g_shader.id || g_broken) return !g_broken;
        g_shader = LoadShaderFromMemory(kCorner, kDot); int n = 0; for (const char *const name : {"lens", "kind", "eye", "gloss", "foot", "skin", "over", "whole"}) g_at[n++] = GetShaderLocation(g_shader, name);
        if (!g_shader.id || g_at[0] < 0) { g_broken = true; std::fprintf(stderr, "[garage] the shader of the cars does not work here\n"); return false; }
        return true;
    }
    const Skin *skin(int car, uint32_t paint, int side) { Skin &s = g_skins[key(car, paint, side)]; s.used = g_picture; if (s.state == 2) return &s; ask({TheSkin, car, paint, side, g_picture}, s.state == 1); s.state = 1; return nullptr; }
    const Body *body(int car) { Body &b = g_bodies[car]; b.used = g_picture; if (b.state == 2) return &b; if (b.state == 0) { b.state = 1; ask({TheCar, car, 0, 0, g_picture}); } return nullptr; }

    void render(Spot &s, const Body &b, const Skin &k)
    {
        const Want &w = s.want; const Car &c = *b.car; const bool front = w.shot == Front; const int fine = std::max(w.w, w.h) > 1400 ? 1 : 2; // twice as fine, unless it is big already
        if (s.render.texture.width != w.w * fine || s.render.texture.height != w.h * fine) { if (s.render.id) UnloadRenderTexture(s.render); s.render = LoadRenderTexture(w.w * fine, w.h * fine); if (!s.render.id) return; }
        const Vector3 mid{(c.lo[0] + c.hi[0]) / 2, (c.lo[1] + c.hi[1]) / 2, (c.lo[2] + c.hi[2]) / 2}; const float size = Vector3Length({c.hi[0] - c.lo[0], c.hi[1] - c.lo[1], c.hi[2] - c.lo[2]}), far_ = size * (front ? 0.98f : 1.7f);
        const float a = ((front ? -20.0f : -40.0f) + w.turn) * DEG2RAD, up = (front ? 17.0f : 16.0f) * DEG2RAD; const Vector3 way{std::sin(a) * std::cos(up), std::sin(up), -std::cos(a) * std::cos(up)}, eye = Vector3Add(mid, Vector3Scale(way, far_)); const Matrix view = MatrixLookAt(eye, mid, {0, 1, 0});
        // It fills its picture; one that turns keeps the measure of its widest side.
        float l = 9e9f, r = -9e9f, d = 9e9f, u = -9e9f;
        for (size_t i = 0; i < c.points.size(); i += 3)
        {
            const Point &q = c.points[i]; const Vector3 e = Vector3Transform({q.x, q.y, q.z}, view); const float x = e.x / -e.z, y = e.y / -e.z; d = std::min(d, y); u = std::max(u, y); l = std::min(l, x); r = std::max(r, x);
        }
        const float aspect = float(w.w) / float(w.h), fx = front ? 0.97f : 0.92f, fy = front ? 0.94f : 0.82f; float wide = std::max((r - l) / fx, (u - d) / fy * aspect), cx = (l + r) / 2, cy = (u + d) / 2;
        if (w.shot == Turning) { wide = std::max(size * 0.98f / far_, size * 0.44f / far_ * aspect); cx = 0.0f; cy = -0.020f; }
        const float n = 0.1f, half = wide / 2 * n, tall = half / aspect; const Matrix lens = MatrixFrustum(cx * n - half, cx * n + half, cy * n - tall, cy * n + tall, n, 60.0f), whole = MatrixMultiply(view, lens);
        const Paint p = unpack(w.paint); const float gloss[4] = {p.finish == 2 ? 0.10f : p.finish == 1 ? 0.85f : 1.0f, p.finish == 2 ? 0.55f : 0.035f, p.finish == 1 ? 1.15f : p.finish == 2 ? 0.0f : 0.12f, 2.05f};
        BeginTextureMode(s.render); ClearBackground({0, 0, 0, 0}); rlDrawRenderBatchActive(); rlEnableDepthTest(); rlEnableDepthMask(); rlDisableBackfaceCulling(); rlEnableColorBlend(); rlSetBlendMode(RL_BLEND_ALPHA_PREMULTIPLY);
        rlEnableShader(g_shader.id); rlSetUniformMatrix(g_at[0], whole); rlSetUniform(g_at[2], &eye, RL_SHADER_UNIFORM_VEC3, 1); rlSetUniform(g_at[3], gloss, RL_SHADER_UNIFORM_VEC4, 1);
        const float foot[4] = {mid.x, mid.z, (c.hi[0] - c.lo[0]) * 0.36f, (c.hi[2] - c.lo[2]) * 0.40f}; rlSetUniform(g_at[4], foot, RL_SHADER_UNIFORM_VEC4, 1); const float all[2] = {float(w.w * fine), float(w.h * fine)}; rlSetUniform(g_at[7], all, RL_SHADER_UNIFORM_VEC2, 1); const int zero = 0, one = 1; rlSetUniform(g_at[5], &zero, RL_SHADER_UNIFORM_INT, 1); rlSetUniform(g_at[6], &one, RL_SHADER_UNIFORM_INT, 1);
        const auto kind = [&](float x, float y, float z, float q) { const float v[4] = {x, y, z, q}; rlSetUniform(g_at[1], v, RL_SHADER_UNIFORM_VEC4, 1); };
        const auto picture = [&](int i) { return i == 0 ? k.picture.id : i == c.over && k.over.id ? k.over.id : i - 1 < int(b.more.size()) ? b.more[size_t(i - 1)].id : rlGetTextureIdDefault(); };
        // The shadow on the floor, then what is solid, then what one sees through, the glass last.
        {
            static unsigned floor = 0, dots = 0; if (!floor) { const Point z{}; (void)z; floor = rlLoadVertexArray(); }
            const float y = c.lo[1] - 0.004f, L = mid.x - 6.0f, Q = mid.x + 6.0f, A = mid.z - 7.0f, Z = mid.z + 7.0f; const Point q[6] = {{L, y, A, 0, 127, 0, 127}, {Q, y, A, 0, 127, 0, 127}, {Q, y, Z, 0, 127, 0, 127}, {L, y, A, 0, 127, 0, 127}, {Q, y, Z, 0, 127, 0, 127}, {L, y, Z, 0, 127, 0, 127}};
            rlEnableVertexArray(floor); if (!dots) { dots = rlLoadVertexBuffer(q, sizeof q, true); rlSetVertexAttribute(0, 3, RL_FLOAT, false, sizeof(Point), 0); rlEnableVertexAttribute(0); rlSetVertexAttribute(1, 4, 0x1400, true, sizeof(Point), 12); rlEnableVertexAttribute(1); rlSetVertexAttribute(2, 4, RL_FLOAT, false, sizeof(Point), 16); rlEnableVertexAttribute(2); } else rlUpdateVertexBuffer(dots, q, sizeof q, 0);
            kind(3, 0, 0, 0); rlDisableDepthMask(); rlDrawVertexArray(0, 6); rlEnableDepthMask();
        }
        rlEnableVertexArray(b.vao);
        for (int round = 0; round < 3; ++round)
            for (const Part &q : c.parts)
            {
                const bool glass = q.flags & 4, through = (q.flags & 1) && !(q.flags & 2) && !glass; if (round != (glass ? 2 : through ? 1 : 0)) continue;
                rlActiveTextureSlot(0); rlEnableTexture(picture(q.picture == 255 ? -1 : q.picture)); const bool over = q.over != 255; rlActiveTextureSlot(1); rlEnableTexture(over ? picture(q.over) : rlGetTextureIdDefault());
                kind(glass ? 2.0f : q.flags & 8 ? 1.0f : 0.0f, q.flags & 16 ? 1.0f : 0.0f, glass || q.picture == 0 ? 0.0f : q.flags & 2 ? 2.0f : through ? 1.0f : 0.0f, over ? 1.0f : 0.0f); rlDrawVertexArrayElements(int(q.first), int(q.count), nullptr);
            }
        rlDisableVertexArray(); rlActiveTextureSlot(1); rlDisableTexture(); rlActiveTextureSlot(0); rlDisableTexture(); rlDisableShader(); rlSetBlendMode(RL_BLEND_ALPHA); rlDisableDepthTest(); rlEnableBackfaceCulling(); EndTextureMode();
        GenTextureMipmaps(&s.render.texture); SetTextureFilter(s.render.texture, TEXTURE_FILTER_TRILINEAR); SetTextureWrap(s.render.texture, TEXTURE_WRAP_CLAMP); s.shown = w; g_lastMade = seconds();
    }
}

int tintOf(int drawing, int body)
{
    static constexpr int of[kDrawings] = {3, 3, 4, 0, 1, 0, 4, 6}, other[kColours] = {1, 0, 0, 4, 1, 0, 0, 0, 0, 0}; const int t = of[std::clamp(drawing, 0, kDrawings - 1)]; return t == body ? other[t] : t;
}
uint32_t pack(const Paint &p)
{
    if (plain(p) && p.number < 0) return 0;
    const uint32_t drawn = p.drawing > 0 ? uint32_t(std::min(p.drawing, kDrawings - 1)) : 0u;
    return uint32_t(std::clamp(p.body + 1, 0, kColours)) | uint32_t(std::clamp(p.stripe + 1, 0, kColours)) << 4 | drawn << 8 | (drawn ? uint32_t(std::clamp(p.tint, 0, kColours - 1)) << 12 | uint32_t(std::clamp(p.size, 0, kSizes - 1)) << 18 : 5u << 18) | uint32_t(std::clamp(p.finish, 0, kFinishes - 1)) << 16 | uint32_t(std::clamp(p.number, -1, kNumbers - 1) + 1) << 22;
}
Paint unpack(uint32_t b)
{
    Paint p; if (!b) return p;
    p.body = std::min(int(b & 15u), kColours) - 1; p.stripe = std::min(int(b >> 4 & 15u), kColours) - 1; p.drawing = std::min(int(b >> 8 & 15u), kDrawings - 1); p.tint = p.drawing ? std::min(int(b >> 12 & 15u), kColours - 1) : 3; p.finish = std::min(int(b >> 16 & 3u), kFinishes - 1); p.size = std::min(int(b >> 18 & 15u), kSizes - 1); p.number = std::min(int(b >> 22 & 127u), kNumbers) - 1; return p;
}
bool ready() { static const bool there = [] { std::error_code e; return std::filesystem::exists(folder() / L"24.car", e); }(); return there && !g_broken; }
void near(int car) { if (car >= 0 && car < kCars && ready()) body(car); }
bool show(int spot, int car, uint32_t paint, Shot shot, float turn, float x, float y, float w, float h, float seen, bool dark, float fine)
{
    if (spot < 0 || spot >= 48 || car < 0 || car >= kCars || !ready()) return false;
    Spot &s = g_spots[spot]; const float k = fine > 0.0f ? fine / w : srpaint::scale(); s.want = {car, paint, shot, turn, std::max(16, int(w * k + 0.5f)), std::max(16, int(h * k + 0.5f))}; s.used = g_picture;
    if (s.shown.car != car || !s.render.id) return false;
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
        const Body *const b = body(s.want.car); const Skin *const k = skin(s.want.car, s.want.paint, s.want.shot == Small ? kLittle : kSide);
        if (b && k && !(s.want == s.shown) && made_ < 6) { render(s, *b, *k); ++made_; }
    }
    // What was not looked at for some time goes.
    if (now % 60u == 0) { for (auto i = g_skins.begin(); i != g_skins.end();) if (i->second.used + 300u < now && i->second.state != 1) { gone(i->second.picture); gone(i->second.over); i = g_skins.erase(i); } else ++i; for (Body &b : g_bodies) if (b.state == 2 && b.used + 600u < now) gone(b); }
}
void wear(const std::array<uint32_t, kCars> &paints)
{
    if (!ready() || !srgpu::on()) return;
    for (int i = 0; i < kCars; ++i) if (paints[size_t(i)] != g_worn[size_t(i)]) { g_worn[size_t(i)] = paints[size_t(i)]; ask({TheRace, i, paints[size_t(i)], kSide, g_picture}); }
}
void rest() { for (Spot &s : g_spots) s.used = 0; }
}
