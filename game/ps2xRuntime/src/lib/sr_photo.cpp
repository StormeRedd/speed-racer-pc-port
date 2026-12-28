#include "sr_photo.h"
#include "sr_photo_file.h"
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <map>
#include <mutex>
#include <string>
#include <thread>
namespace srphoto
{
extern const Color kFrame[kFrames] = {{236, 240, 250, 255}, {150, 88, 236, 255}, {222, 28, 32, 255}, {250, 196, 66, 255}, {62, 146, 255, 255}, {96, 214, 92, 255}};
namespace
{
    using srphotofile::Pixels;
    constexpr int kLargest = 1024, kShown = 256; // the side of the picture that is drawn, with its frame
    std::filesystem::path g_home;
    Pixels g_all, g_old;                 // what was chosen, whole; what it was before the change that is going on
    Edit g_edit, g_oldEdit; bool g_changing = false;
    Texture2D g_whole{}, g_seen{}, g_mine{}; Edit g_seenOf; bool g_seenGood = false;
    std::vector<unsigned char> g_packed; uint32_t g_mark = 0;
    struct Their { Texture2D t{}; std::vector<unsigned char> packed; bool bad = false; };
    std::map<uint32_t, Their> g_theirs; std::vector<uint32_t> g_order; // without a picture: it is being read
    struct Read { uint32_t mark = 0; std::vector<unsigned char> rgba; }; std::vector<Read> g_read; // by the threads, for the card
    std::atomic<int> g_choosing{0};      // 0: nobody asks, 1: the window is open, 2: there is an answer
    std::mutex g_lock; Pixels g_came; bool g_closed = false;

    std::filesystem::path whole_() { return g_home / L"foto.jpg"; }
    std::filesystem::path notes() { return g_home / L"foto.txt"; }
    std::vector<unsigned char> bytes(const std::filesystem::path &f) { std::ifstream in(f, std::ios::binary); return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()}; }
    void gone(Texture2D &t) { if (t.id) UnloadTexture(t); t = {}; }
    bool same(const Edit &a, const Edit &b) { return a.x == b.x && a.y == b.y && a.zoom == b.zoom && a.turn == b.turn && a.light == b.light && a.frame == b.frame && a.grey == b.grey; }
    Edit within(Edit e) // the circle never leaves the picture
    {
        e.zoom = std::clamp(e.zoom, 1.0f, kNearest); e.turn = std::clamp(e.turn, -180, 180); e.light = std::clamp(e.light, 0, 100); e.frame = std::clamp(e.frame, 0, kFrames - 1);
        const float half = g_all.good() ? float(std::min(g_all.width, g_all.height)) / e.zoom * 0.5f : 0.0f, hx = g_all.good() ? std::min(0.5f, half / float(g_all.width)) : 0.0f, hy = g_all.good() ? std::min(0.5f, half / float(g_all.height)) : 0.0f;
        e.x = std::clamp(e.x, hx, 1.0f - hx); e.y = std::clamp(e.y, hy, 1.0f - hy); return e;
    }
    Texture2D made(const std::vector<unsigned char> &rgba, int w, int h)
    {
        const Image i{const_cast<unsigned char *>(rgba.data()), w, h, 1, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8};
        Texture2D t = LoadTextureFromImage(i); if (t.id) { GenTextureMipmaps(&t); SetTextureFilter(t, TEXTURE_FILTER_TRILINEAR); SetTextureWrap(t, TEXTURE_WRAP_CLAMP); } return t;
    }
    // The square that is seen: its side is the shorter side of the picture, less with the zoom. What lies outside takes the colour of the nearest edge.
    Pixels cut(const Pixels &p, const Edit &e, int side, int finest = 6)
    {
        Pixels o; if (!p.good()) return o;
        o.width = o.height = side; o.rgba.resize(size_t(side) * side * 4u);
        const float span = float(std::min(p.width, p.height)) / e.zoom, step = span / float(side), a = float(e.turn) * 3.14159265f / 180.0f, c = std::cos(a), s = std::sin(a);
        const int fine = std::clamp(int(std::ceil(step)), 1, finest); const float up = std::pow(2.0f, (float(e.light) - 50.0f) / 32.0f);
        for (int y = 0; y < side; ++y)
            for (int x = 0; x < side; ++x)
            {
                float sum[3] = {};
                for (int j = 0; j < fine; ++j)
                    for (int i = 0; i < fine; ++i)
                    {
                        const float dx = (float(x) + (float(i) + 0.5f) / float(fine) - float(side) * 0.5f) * step, dy = (float(y) + (float(j) + 0.5f) / float(fine) - float(side) * 0.5f) * step;
                        const float px = std::clamp(e.x * float(p.width) + dx * c + dy * s - 0.5f, 0.0f, float(p.width - 1)), py = std::clamp(e.y * float(p.height) - dx * s + dy * c - 0.5f, 0.0f, float(p.height - 1));
                        const int x0 = int(px), y0 = int(py), x1 = std::min(x0 + 1, p.width - 1), y1 = std::min(y0 + 1, p.height - 1); const float fx = px - float(x0), fy = py - float(y0);
                        const auto at = [&](int qx, int qy, int k) { const unsigned char *q = &p.rgba[(size_t(qy) * p.width + qx) * 4u]; const float A = float(q[3]) / 255.0f; return float(q[k]) * A + 26.0f * (1.0f - A); };
                        for (int k = 0; k < 3; ++k) sum[k] += (at(x0, y0, k) * (1 - fx) + at(x1, y0, k) * fx) * (1 - fy) + (at(x0, y1, k) * (1 - fx) + at(x1, y1, k) * fx) * fy;
                    }
                unsigned char *const q = &o.rgba[(size_t(y) * side + x) * 4u];
                for (float &v : sum) { v /= float(fine * fine); v = up >= 1.0f ? 255.0f * (1.0f - std::pow(1.0f - v / 255.0f, up)) : v * up; } // brighter without a white hole in it
                if (e.grey) sum[0] = sum[1] = sum[2] = sum[0] * 0.299f + sum[1] * 0.587f + sum[2] * 0.114f;
                for (int k = 0; k < 3; ++k) q[k] = static_cast<unsigned char>(std::clamp(sum[k] + 0.5f, 0.0f, 255.0f));
                q[3] = 255;
            }
        return o;
    }
    // Round, with its frame, as the faces of the game are.
    std::vector<unsigned char> rounded(const Pixels &p, int frame)
    {
        if (!p.good()) return {};
        std::vector<unsigned char> o(size_t(kShown) * kShown * 4u); const float r = float(kShown) * 0.5f, ring = 13.0f; const Color f = kFrame[std::clamp(frame, 0, kFrames - 1)];
        for (int y = 0; y < kShown; ++y)
            for (int x = 0; x < kShown; ++x)
            {
                const float dx = float(x) + 0.5f - r, dy = float(y) + 0.5f - r, d = std::sqrt(dx * dx + dy * dy), out = std::clamp(r - 0.5f - d, 0.0f, 1.0f), in = std::clamp(r - ring - d + 0.5f, 0.0f, 1.0f);
                const float px = std::clamp((dx / (r - ring) * 0.5f + 0.5f) * float(p.width) - 0.5f, 0.0f, float(p.width - 1)), py = std::clamp((dy / (r - ring) * 0.5f + 0.5f) * float(p.height) - 0.5f, 0.0f, float(p.height - 1));
                const int x0 = int(px), y0 = int(py), x1 = std::min(x0 + 1, p.width - 1), y1 = std::min(y0 + 1, p.height - 1); const float fx = px - float(x0), fy = py - float(y0); const unsigned char ink[3] = {f.r, f.g, f.b};
                unsigned char *const q = &o[(size_t(y) * kShown + x) * 4u];
                for (int k = 0; k < 3; ++k)
                {
                    const auto at = [&](int qx, int qy) { return float(p.rgba[(size_t(qy) * p.width + qx) * 4u + k]); };
                    const float v = (at(x0, y0) * (1 - fx) + at(x1, y0) * fx) * (1 - fy) + (at(x0, y1) * (1 - fx) + at(x1, y1) * fx) * fy;
                    q[k] = static_cast<unsigned char>(v * in + float(ink[k]) * (1.0f - in) + 0.5f);
                }
                q[3] = static_cast<unsigned char>(out * 255.0f + 0.5f);
            }
        return o;
    }
    Texture2D round(const Pixels &p, int frame) { const auto o = rounded(p, frame); return o.empty() ? Texture2D{} : made(o, kShown, kShown); }
    void remake() // what the others get, and what is drawn of mine
    {
        gone(g_mine); g_packed.clear(); g_mark = 0;
        if (!g_all.good()) return;
        const Pixels small = cut(g_all, g_edit, kSide);
        for (float q = 0.86f; q > 0.2f; q -= 0.12f) { auto jpeg = srphotofile::pack(small, q); if (jpeg.empty()) break; if (jpeg.size() + 1u <= kMost) { g_packed.assign(1, static_cast<unsigned char>(g_edit.frame)); g_packed.insert(g_packed.end(), jpeg.begin(), jpeg.end()); break; } }
        g_mine = round(cut(g_all, g_edit, kShown), g_edit.frame); g_mark = g_packed.empty() ? 0u : markOf(g_packed);
        std::fprintf(stderr, "[photo] mine: %d x %d, %zu bytes for the others\n", g_all.width, g_all.height, g_packed.size());
    }
}

uint32_t markOf(const std::vector<unsigned char> &p) { uint32_t h = 2166136261u; for (const unsigned char c : p) h = (h ^ c) * 16777619u; return h ? h : 1u; }
void home(const std::filesystem::path &folder)
{
    g_home = folder; g_all = {}; g_edit = {}; std::error_code no; if (!std::filesystem::exists(whole_(), no)) return;
    g_all = srphotofile::read(whole_(), kLargest);
    std::ifstream in(notes());
    for (std::string line; std::getline(in, line);)
    {
        const size_t at = line.find('='); if (at == std::string::npos) continue; const std::string n = line.substr(0, at); const float v = float(std::atof(line.c_str() + at + 1));
        if (n == "X") g_edit.x = v; else if (n == "Y") g_edit.y = v; else if (n == "Zoom") g_edit.zoom = v; else if (n == "Girar") g_edit.turn = int(v); else if (n == "Brilho") g_edit.light = int(v); else if (n == "Moldura") g_edit.frame = int(v); else if (n == "Cinza") g_edit.grey = v != 0.0f;
    }
    g_edit = within(g_edit); remake();
}
bool mine() { return g_mark != 0u; }
void forget() { std::error_code no; std::filesystem::remove(whole_(), no); std::filesystem::remove(notes(), no); g_all = {}; g_edit = {}; g_changing = false; remake(); }
void choose()
{
    int nobody = 0; if (!g_choosing.compare_exchange_strong(nobody, 1)) return;
    std::thread([] {
        std::filesystem::path file; bool closed = false; Pixels p;
        if (const wchar_t *const test = _wgetenv(L"SR_TESTPHOTO")) file = test; // tests: nobody chooses
        else if (!srphotofile::ask(file, closed)) file.clear();
        if (!file.empty()) p = srphotofile::read(file, kLargest);
        { std::lock_guard<std::mutex> hold(g_lock); g_came = std::move(p); g_closed = closed; }
        g_choosing = 2;
    }).detach();
}
Choice choice()
{
    const int now = g_choosing.load(); if (now == 0) return Choice::None; if (now == 1) return Choice::Open;
    Pixels p; bool closed; { std::lock_guard<std::mutex> hold(g_lock); p = std::move(g_came); g_came = {}; closed = g_closed; }
    g_choosing = 0; if (closed) return Choice::None;
    if (!p.good() || std::min(p.width, p.height) < 32) return Choice::Failed;
    if (!g_changing) { g_old = g_all; g_oldEdit = g_edit; g_changing = true; }
    g_all = std::move(p); const int frame = g_edit.frame; g_edit = {}; g_edit.frame = frame; gone(g_whole); g_seenGood = false; return Choice::Came;
}
void begin() { if (!g_changing) { g_old = g_all; g_oldEdit = g_edit; g_changing = true; } g_seenGood = false; }
Edit &edit() { return g_edit; }
const Texture2D &whole() { if (!g_whole.id && g_all.good()) g_whole = made(g_all.rgba, g_all.width, g_all.height); return g_whole; }
const Texture2D *preview()
{
    g_edit = within(g_edit);
    if (!g_seenGood || !same(g_seenOf, g_edit)) { gone(g_seen); g_seen = round(cut(g_all, g_edit, kShown, 2), g_edit.frame); g_seenOf = g_edit; g_seenGood = true; }
    return g_seen.id ? &g_seen : nullptr;
}
void save()
{
    g_edit = within(g_edit); g_changing = false; g_old = {}; gone(g_whole); gone(g_seen); g_seenGood = false;
    if (const auto jpeg = srphotofile::pack(g_all, 0.92f); !jpeg.empty())
    {
        std::error_code no; std::filesystem::create_directories(g_home, no);
        std::ofstream(whole_(), std::ios::binary | std::ios::trunc).write(reinterpret_cast<const char *>(jpeg.data()), std::streamsize(jpeg.size()));
        std::ofstream(notes(), std::ios::trunc) << "X=" << g_edit.x << "\nY=" << g_edit.y << "\nZoom=" << g_edit.zoom << "\nGirar=" << g_edit.turn << "\nBrilho=" << g_edit.light << "\nMoldura=" << g_edit.frame << "\nCinza=" << int(g_edit.grey) << "\n";
    }
    remake();
}
void drop() { if (!g_changing) return; g_all = std::move(g_old); g_old = {}; g_edit = g_oldEdit; g_changing = false; gone(g_whole); gone(g_seen); g_seenGood = false; }
uint32_t mark() { return g_mark; }
const std::vector<unsigned char> &packed() { return g_packed; }
bool known(uint32_t mark) { return mark && (mark == g_mark || g_theirs.count(mark)); }
const std::vector<unsigned char> *packedOf(uint32_t mark)
{
    if (!mark) return nullptr; if (mark == g_mark) return &g_packed;
    const auto at = g_theirs.find(mark); return at == g_theirs.end() || at->second.bad || !at->second.t.id ? nullptr : &at->second.packed;
}
bool take(uint32_t mark, const std::vector<unsigned char> &p)
{
    if (!mark || p.size() < 8u || p.size() > kMost || markOf(p) != mark) return false;
    if (known(mark)) return true;
    while (g_order.size() >= 24u) { auto old = g_theirs.find(g_order.front()); if (old != g_theirs.end()) { gone(old->second.t); g_theirs.erase(old); } g_order.erase(g_order.begin()); }
    g_theirs[mark].packed = p; g_order.push_back(mark);
    std::thread([mark, p] { // a race may be on: reading it must not hold a picture back
        Read r; r.mark = mark; r.rgba = rounded(srphotofile::unpack(p.data() + 1, p.size() - 1u, kSide), p[0] % kFrames);
        std::lock_guard<std::mutex> hold(g_lock); g_read.push_back(std::move(r));
    }).detach();
    return true;
}
void tick()
{
    Read r; { std::lock_guard<std::mutex> hold(g_lock); if (g_read.empty()) return; r = std::move(g_read.front()); g_read.erase(g_read.begin()); }
    const auto at = g_theirs.find(r.mark); if (at == g_theirs.end()) return;
    if (!r.rgba.empty()) at->second.t = made(r.rgba, kShown, kShown);
    at->second.bad = !at->second.t.id; std::fprintf(stderr, "[photo] %08x of somebody else: %s\n", r.mark, at->second.bad ? "cannot be read" : "there");
}
const Texture2D *of(uint32_t mark)
{
    if (!mark) return nullptr; if (mark == g_mark) return g_mine.id ? &g_mine : nullptr;
    const auto at = g_theirs.find(mark); return at == g_theirs.end() || !at->second.t.id ? nullptr : &at->second.t;
}
}
