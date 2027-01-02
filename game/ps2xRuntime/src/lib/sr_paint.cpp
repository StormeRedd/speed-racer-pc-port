#include "sr_paint.h"
#include "sr_config.h"
#include "rlgl.h"
#include <atomic>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <sstream>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <thread>
#include <vector>

extern "C" // of OpenGL itself
{
    __declspec(dllimport) void __stdcall glGenTextures(int, unsigned *);
    __declspec(dllimport) void __stdcall glBindTexture(unsigned, unsigned);
    __declspec(dllimport) void __stdcall glCopyTexImage2D(unsigned, int, unsigned, int, int, int, int, int);
    __declspec(dllimport) void __stdcall glTexParameteri(unsigned, unsigned, int);
}

namespace srpaint
{
namespace
{
    constexpr float PI2 = 6.28318530718f;
    struct Sign { bool has = false; float x = 0, y = 0, w = 0, h = 0, top = 0; int number = 0; };
    struct Alphabet { Texture2D picture{}; std::array<Sign, 256> signs; std::vector<float> pairs; int count = 0; float cap = 72.0f; } g_letters[2];
    Texture2D g_back{}, g_logo{}, g_faces{}, g_teams{}, g_tracks{}, g_lock{};
    Texture2D g_red{}, g_helmets{};
    // Big pictures (pilots 0.., cars 32.., tracks 64.., 71 the countdown, cars from the front 72..) are read by a thread of their own, so that the screen never waits.
    struct Big { Texture2D picture{}; bool asked = false; double since = 0.0; } g_big[117]; std::atomic<bool> g_numbers{false};
    std::mutex g_bigLock; std::condition_variable g_bigCall; std::deque<int> g_bigAsked; std::deque<std::pair<int, Image>> g_bigDone; bool g_bigRuns = false;
    std::vector<Pilot> g_pilots;
    int g_state = 0; // 1 ready, -1 not there
static float g_top = 0.0f, g_low = 1080.0f;
    float g_scale = 1.0f, g_left = 0.0f, g_right = 1920.0f;

    float g_seen = 1.0f; std::vector<float> g_seenBefore; unsigned g_old = 0;
    std::filesystem::path folder() { return srcfg::home() / L"moderno" / L"online"; }
    Texture2D picture(const std::filesystem::path &file)
    {
        std::ifstream in(file, std::ios::binary);
        std::vector<unsigned char> data((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        if (data.empty()) { std::fprintf(stderr, "[lobby] missing picture %s\n", file.filename().string().c_str()); return {}; }
        Image image = LoadImageFromMemory(".png", data.data(), int(data.size()));
        if (!image.data) return {};
        Texture2D t = LoadTextureFromImage(image);
        UnloadImage(image);
        if (t.id) { GenTextureMipmaps(&t); SetTextureFilter(t, TEXTURE_FILTER_TRILINEAR); SetTextureWrap(t, TEXTURE_WRAP_CLAMP); }
        return t;
    }
    static const wchar_t *const kMenuFiles[] = {L"menu-sinais.png", L"menu-pista.png", L"menu-projeto.png", L"bandeira-us.png", L"bandeira-fc.png", L"bandeira-nl.png", L"bandeira-de.png", L"bandeira-it.png", L"bandeira-pr.png", L"bandeira-su.png"};
    void readBig()
    {
        for (;;)
        {
            int n;
            { std::unique_lock<std::mutex> hold(g_bigLock); g_bigCall.wait(hold, [] { return !g_bigAsked.empty(); }); n = g_bigAsked.front(); g_bigAsked.pop_front(); }
            wchar_t name[40]; std::swprintf(name, 40, n < 32 ? L"piloto-%02d.png" : n < 64 ? L"carro-%02d.png" : n == 71 ? L"contagem.png" : n >= 114 ? L"pista-%d.png" : n >= 72 ? L"frente-%02d.png" : L"pista-%d.png", n < 64 ? n % 32 : n >= 114 ? n - 106 : n >= 72 ? n - 72 : n - 63);
            std::ifstream in(folder() / (n >= 104 && n < 114 ? kMenuFiles[n - 104] : name), std::ios::binary);
            std::vector<unsigned char> data((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
            Image image{}; if (!data.empty()) image = LoadImageFromMemory(".png", data.data(), int(data.size()));
            if (image.data) ImageMipmaps(&image);
            std::lock_guard<std::mutex> hold(g_bigLock); g_bigDone.push_back({n, image});
        }
    }
    Texture2D *big(int n)
    {
        Big &b = g_big[n];
        if (!b.asked)
        {
            b.asked = true;
            std::lock_guard<std::mutex> hold(g_bigLock);
            if (!g_bigRuns) { g_bigRuns = true; std::thread(readBig).detach(); }
            g_bigAsked.push_back(n); g_bigCall.notify_one();
        }
        return b.picture.id ? &b.picture : nullptr;
    }
    void takeBig() // one for each picture of the screen at most
    {
        std::pair<int, Image> got{-1, Image{}};
        { std::lock_guard<std::mutex> hold(g_bigLock); if (g_bigDone.empty()) return; got = g_bigDone.front(); g_bigDone.pop_front(); }
        if (!got.second.data) return;
        Big &b = g_big[got.first];
        if (b.asked && !b.picture.id) { b.picture = LoadTextureFromImage(got.second); if (got.first == 71) g_numbers = b.picture.id != 0; b.since = GetTime(); SetTextureFilter(b.picture, TEXTURE_FILTER_TRILINEAR); SetTextureWrap(b.picture, TEXTURE_WRAP_CLAMP); }
        UnloadImage(got.second);
    }
    float comes(int n) { return float(std::clamp((GetTime() - g_big[n].since) / 0.14, 0.0, 1.0)); }
    bool read()
    {
        std::ifstream in(folder() / L"letras.txt");
        std::string word; int now = -1;
        while (in >> word)
        {
            if (word == "font")
            {
                std::string name; in >> name; now = name == "c" ? 0 : 1;
                Alphabet &a = g_letters[now];
                in >> a.cap >> a.count;
                for (int i = 0; i < a.count; ++i)
                {
                    int code; Sign s; in >> code >> s.x >> s.y >> s.w >> s.h >> s.top; s.has = true; s.number = i;
                    if (code > 0 && code < 256) a.signs[size_t(code)] = s;
                }
            }
            else if (word == "pairs" && now >= 0)
            {
                Alphabet &a = g_letters[now];
                a.pairs.resize(size_t(a.count) * size_t(a.count));
                for (float &v : a.pairs) in >> v;
                // The 4 leans over the point and hid it ("06.40" was read as "0640"): it keeps nearly the distance of a 0.
                for (const char point : {'.', ','})
                    if (const Sign &p = a.signs[size_t(point)], &zero = a.signs[size_t('0')]; p.has && zero.has)
                        for (char d = '0'; d <= '9'; ++d)
                            if (const Sign &s = a.signs[size_t(d)]; s.has)
                            {
                                float &v = a.pairs[size_t(p.number) * size_t(a.count) + size_t(s.number)];
                                v = std::max(v, 0.86f * a.pairs[size_t(p.number) * size_t(a.count) + size_t(zero.number)]);
                            }
            }
        }
        if (!g_letters[0].count || !g_letters[1].count || g_letters[1].pairs.empty() || !in.eof()) return false;
        std::ifstream list(folder() / L"pilotos.txt");
        for (std::string line; std::getline(list, line);)
        {
            std::istringstream one(line); Pilot p; std::string w, h;
            std::getline(one, p.car, '|'); std::getline(one, p.name, '|'); std::getline(one, p.model, '|'); std::getline(one, w, '|'); std::getline(one, h, '|');
            // The list is written in Latin 1.
            const auto wide = [](const std::string &t) { std::string o; for (unsigned char c : t) if (c < 128) o += char(c); else { o += char(0xC0 | (c >> 6)); o += char(0x80 | (c & 63)); } return o; };
            p.name = wide(p.name); p.model = wide(p.model); p.width = std::atoi(w.c_str()); p.height = std::atoi(h.c_str());
            for (int &r : p.rate) { std::string v; std::getline(one, v, '|'); r = std::clamp(std::atoi(v.c_str()), 0, 5); }
            if (!p.car.empty()) g_pilots.push_back(p);
        }
        g_letters[0].picture = picture(folder() / L"letras-c.png"); g_letters[1].picture = picture(folder() / L"letras-b.png");
        g_back = picture(folder() / L"fundo-roxo.png"); g_logo = picture(folder() / L"logo.png"); g_faces = picture(folder() / L"rostos.png");
        g_teams = picture(folder() / L"equipes.png"); g_tracks = picture(folder() / L"pistas.png"); g_lock = picture(folder() / L"cadeado.png"); g_helmets = picture(folder() / L"retratos.png");
        return g_letters[0].picture.id && g_letters[1].picture.id && g_back.id && g_faces.id && g_pilots.size() == 25u;
    }

    Color between(Color a, Color b, float t)
    {
        const auto mix = [&](unsigned char p, unsigned char q) { return static_cast<unsigned char>(std::clamp(float(p) + (float(q) - float(p)) * t, 0.0f, 255.0f)); };
        return {mix(a.r, b.r), mix(a.g, b.g), mix(a.b, b.b), mix(a.a, b.a)};
    }
    Color times(Color c, float k) { const auto one = [&](unsigned char v) { return static_cast<unsigned char>(std::clamp(float(v) * k, 0.0f, 255.0f)); }; return {one(c.r), one(c.g), one(c.b), c.a}; }
    void at(P p, Color c) { rlColor4ub(c.r, c.g, c.b, static_cast<unsigned char>(float(c.a) * g_seen)); rlVertex2f(p.x, p.y); }
    void quad(P a, P b, P c, P d, Color ca, Color cb, Color cc, Color cd)
    {
        rlCheckRenderBatchLimit(6);
        rlBegin(RL_TRIANGLES);
        const auto three = [](P p, P q, P r, Color x, Color y, Color z)
        {
            if ((q.x - p.x) * (r.y - p.y) - (q.y - p.y) * (r.x - p.x) > 0.0f) { at(p, x); at(r, z); at(q, y); }
            else { at(p, x); at(q, y); at(r, z); }
        };
        three(a, b, c, ca, cb, cc); three(a, c, d, ca, cc, cd);
        rlEnd();
    }
    // The points of a shape moved out by so much, each along the middle of its two sides.
    void moved(const P *p, int n, float by, std::vector<P> &out)
    {
        float area = 0.0f;
        for (int i = 0; i < n; ++i) { const P &a = p[i], &b = p[(i + 1) % n]; area += a.x * b.y - b.x * a.y; }
        const float side = area > 0.0f ? 1.0f : -1.0f;
        out.resize(size_t(n));
        for (int i = 0; i < n; ++i)
        {
            const P &a = p[(i + n - 1) % n], &b = p[i], &c = p[(i + 1) % n];
            const auto normal = [&](P u, P v) { const float x = v.x - u.x, y = v.y - u.y, l = std::max(1e-4f, std::sqrt(x * x + y * y)); return P{y / l * side, -x / l * side}; };
            const P m = normal(a, b), k = normal(b, c);
            const float d = std::max(0.3f, 1.0f + m.x * k.x + m.y * k.y);
            out[size_t(i)] = {b.x + (m.x + k.x) / d * by, b.y + (m.y + k.y) / d * by};
        }
    }
    void part(const Texture2D &t, Rectangle from, Rectangle to, Color tint) { tint.a = static_cast<unsigned char>(float(tint.a) * g_seen); if (t.id) DrawTexturePro(t, from, to, {0, 0}, 0.0f, tint); }
    Color seenBy(float a) { return {255, 255, 255, static_cast<unsigned char>(std::clamp(a, 0.0f, 1.0f) * 255.0f)}; }
    // The next letter of a text in UTF-8.
    int next(const std::string &t, size_t &i)
    {
        const unsigned char c = static_cast<unsigned char>(t[i++]);
        if (c < 0x80u) return c;
        int extra = c >= 0xF0u ? 3 : c >= 0xE0u ? 2 : 1, code = c & (0x3F >> extra);
        while (extra-- > 0 && i < t.size()) code = (code << 6) | (static_cast<unsigned char>(t[i++]) & 0x3F);
        return code;
    }
    // Walks through a text and gives each sign its place, as the game's own letters stand.
    template <class F> float walk(const std::string &words, float cap, Letters kind, float wide, F each)
    {
        const Alphabet &a = g_letters[kind];
        const float k = cap / a.cap, gap = (kind == Plain ? 0.13f : -0.16f) * cap;
        float x = 0.0f, end = 0.0f, before = 0.0f; const Sign *last = nullptr;
        bool twice = false;
        for (size_t i = 0; i < words.size() || twice;)
        {
            int c = twice ? 's' : next(words, i); twice = false;
            if (c == 0xDF && !a.signs[0xDFu].has) { c = 's'; twice = true; } // the letters have no German sharp s: written as two, as is right when it is missing
            if (c == ' ' || c == 160) { x += 0.36f * cap * wide; last = nullptr; end = std::max(end, x); continue; }
            if (kind == Slanted && ((c >= 'a' && c <= 'z') || (c >= 0xE0 && c <= 0xFD && c != 0xF7))) c -= 32;
            float k1 = k; // the small letter after a number, as in 1º, stands high
            if ((c == 0xBA || c == 0xAA || c == 0xB0) && !a.signs[size_t(c)].has) { c = c == 0xAA ? 'a' : 'o'; if (kind == Slanted) c -= 32; k1 = k * 0.62f; }
            if (c <= 0 || c > 255 || !a.signs[size_t(c)].has) c = '?';
            const Sign &s = a.signs[size_t(c)];
            if (kind == Slanted && last) x = before + a.pairs[size_t(last->number) * size_t(a.count) + size_t(s.number)] * k * wide;
            each(s, x, k1);
            before = x; last = &s;
            end = std::max(end, x + s.w * k1 * wide);
            x += s.w * k1 * wide + gap;
        }
        return end;
    }
    float usual(Letters kind, float wide) { return wide > 0.0f ? wide : kind == Plain ? 1.12f : 1.62f; }
}

bool ready()
{
    if (g_state == 0) { g_state = read() ? 1 : -1; std::fprintf(stderr, "[lobby] pictures %s\n", g_state > 0 ? "ready" : "MISSING"); }
    return g_state > 0;
}
const Pilot *pilots(int &count) { count = int(g_pilots.size()); return g_pilots.data(); }
static bool g_restSoon = false;
static void restNow();
void begin(int width, int height)
{
    if (g_restSoon) restNow();
    takeBig();
    g_scale = std::min(float(width) / 1920.0f, float(height) / 1080.0f);
    const float ox = (float(width) - 1920.0f * g_scale) * 0.5f, oy = (float(height) - 1080.0f * g_scale) * 0.5f;
    g_top = -oy / g_scale; g_low = 1080.0f + oy / g_scale;
    g_left = -ox / g_scale; g_right = 1920.0f + ox / g_scale;
    rlPushMatrix();
    rlTranslatef(ox, oy, 0.0f);
    rlScalef(g_scale, g_scale, 1.0f);
}
void end() { rlPopMatrix(); }
void push(float dx, float dy, float seen, float size, float cx, float cy)
{
    g_seenBefore.push_back(g_seen); g_seen *= std::clamp(seen, 0.0f, 1.0f);
    rlPushMatrix(); rlTranslatef(dx + cx, dy + cy, 0.0f); rlScalef(size, size, 1.0f); rlTranslatef(-cx, -cy, 0.0f);
}
void pop() { rlPopMatrix(); g_seen = g_seenBefore.back(); g_seenBefore.pop_back(); }
void keep(int width, int height)
{
    rlDrawRenderBatchActive();
    if (!g_old) glGenTextures(1, &g_old);
    glBindTexture(0x0DE1, g_old);
    glCopyTexImage2D(0x0DE1, 0, 0x8051, 0, 0, width, height, 0); // stays on the graphics card
    glTexParameteri(0x0DE1, 0x2801, 0x2601); glTexParameteri(0x0DE1, 0x2800, 0x2601);
    glBindTexture(0x0DE1, 0);
}
bool wipe(float t, Color band)
{
    if (t >= 1.0f || !g_old) return false;
    const float wide = 210.0f, slant = 0.329f, from = g_left - wide - 80.0f, to = g_right + (g_low - g_top) * slant + 60.0f, e = t * t * (3.0f - 2.0f * t);
    const float x = from + (to - from) * e; // of the band's left side, at the top; it leans like the line of the back
    const float x1 = x + wide, high = g_low - g_top, lean = high * slant, w = g_right - g_left;
    rlDrawRenderBatchActive();
    rlSetTexture(g_old);
    rlBegin(RL_QUADS);
    rlColor4ub(255, 255, 255, 255);
    const int slices = 24; // the old picture, right of the band
    for (int i = 0; i < slices; ++i)
    {
        const float y0 = high * float(i) / slices, y1 = high * float(i + 1) / slices, l0 = std::clamp(x1 - y0 * slant, g_left, g_right), l1 = std::clamp(x1 - y1 * slant, g_left, g_right);
        const auto put = [&](float px, float py) { rlTexCoord2f((px - g_left) / w, 1.0f - py / high); rlVertex2f(px, g_top + py); };
        put(l0, y0); put(l1, y1); put(g_right, y1); put(g_right, y0);
    }
    rlEnd();
    rlSetTexture(0);
    const auto stripe = [&](float l, float r, Color c) { shape({{x + l, g_top}, {x + r, g_top}, {x + r - lean, g_low}, {x + l - lean, g_low}}, c); };
    stripe(0, wide, band); stripe(-26, 0, kPure); stripe(wide, wide + 12, kPure); stripe(wide * 0.62f, wide * 0.7f, {255, 255, 255, 90});
    return true;
}
void lights(bool red)
{
    static const struct { float y, speed, len, wide; } runs[] = {{118, 0.21f, 330, 2}, {262, 0.13f, 520, 3}, {421, 0.29f, 260, 2}, {548, 0.17f, 640, 2}, {742, 0.11f, 480, 3}, {866, 0.24f, 300, 2}, {1012, 0.15f, 560, 2}};
    const double t = GetTime(); int n = 0;
    for (const auto &r : runs)
    {
        ++n;
        const float side = red ? g_left : 1205.0f - 0.329f * r.y + 16.0f; // only right of the slanted line
        const float p = float(std::fmod(t * r.speed + n * 0.377, 1.0)), c = side - r.len + (g_right - side + 2.0f * r.len) * p;
        const Color mid = red ? Color{255, 170, 150, 120} : Color{214, 180, 255, 120}, none{mid.r, mid.g, mid.b, 0};
        const float l = std::max(side, c - r.len), m = std::max(side, c), e = std::min(g_right, c + r.len * 0.35f);
        if (e <= side || l >= g_right || m >= e) continue;
        const float k = std::clamp((m - side) / 160.0f, 0.0f, 1.0f); const Color top{mid.r, mid.g, mid.b, static_cast<unsigned char>(mid.a * k)};
        quad({l, r.y}, {m, r.y}, {m, r.y + r.wide}, {l, r.y + r.wide}, none, top, top, none); quad({m, r.y}, {e, r.y}, {e, r.y + r.wide}, {m, r.y + r.wide}, top, none, none, top);
    }
}
float leftEdge() { return g_left; }
float topEdge() { return g_top; }
float rightEdge() { return g_right; }

void shape(const P *p, int n, Color color, Color low, Color line, float thick, float soft)
{
    if (n < 3 || n > 256) return;
    const float f = soft > 0.0f ? soft : 0.55f / g_scale; // the edges end softly: half a dot, or more for a shadow
    float y0 = p[0].y, y1 = p[0].y;
    P middle{0, 0};
    for (int i = 0; i < n; ++i) { y0 = std::min(y0, p[i].y); y1 = std::max(y1, p[i].y); middle.x += p[i].x / float(n); middle.y += p[i].y / float(n); }
    const auto shade = [&](P q) { return between(color, low, std::clamp((q.y - y0) / std::max(1e-3f, y1 - y0), 0.0f, 1.0f)); };
    static std::vector<P> in, out, a, b, c, d;
    if (color.a || low.a)
    {
        float room = 1e9f; for (int i = 0; i < n; ++i) { const P u = p[i], v = p[(i + 1) % n]; const float dx = v.x - u.x, dy = v.y - u.y, l = std::sqrt(dx * dx + dy * dy); if (l > 0.01f) room = std::min(room, std::abs(dx * (middle.y - u.y) - dy * (middle.x - u.x)) / l); }
        moved(p, n, -std::min(f, room * 0.8f), in); moved(p, n, f, out); // a thin one keeps its middle: it would turn inside out
        for (int i = 0; i < n; ++i)
        {
            const int j = (i + 1) % n;
            const P u = in[size_t(i)], v = in[size_t(j)], U = out[size_t(i)], W = out[size_t(j)];
            Color cu = shade(u), cv = shade(v), eu = cu, ev = cv; eu.a = ev.a = 0;
            quad(middle, u, v, middle, shade(middle), cu, cv, shade(middle));
            quad(u, U, W, v, cu, eu, ev, cv);
        }
    }
    if (line.a && thick > 0.0f)
    {
        const float h = thick * 0.5f; Color none = line; none.a = 0;
        const float e = std::min(f, h);
        moved(p, n, -h - e, a); moved(p, n, -h + e, b); moved(p, n, h - e, c); moved(p, n, h + e, d);
        for (int i = 0; i < n; ++i)
        {
            const size_t u = size_t(i), v = size_t((i + 1) % n);
            quad(a[u], b[u], b[v], a[v], none, line, line, none);
            quad(b[u], c[u], c[v], b[v], line, line, line, line);
            quad(c[u], d[u], d[v], c[v], line, none, none, line);
        }
    }
}
void shape(std::initializer_list<P> p, Color color, Color line, float thick, float soft) { shape(p.begin(), int(p.size()), color, color, line, thick, soft); }
void box(float x, float y, float w, float h, Color color, Color line, float thick, float cut)
{
    if (cut > 0.0f) shape({{x + cut, y}, {x + w, y}, {x + w, y + h - cut}, {x + w - cut, y + h}, {x, y + h}, {x, y + cut}}, color, line, thick);
    else shape({{x, y}, {x + w, y}, {x + w, y + h}, {x, y + h}}, color, line, thick);
}
void slat(float x, float y, float w, float h, Color left, Color right, Color line, float thick, Color glow)
{
    const float d = h * 0.38f; const P p[4] = {{x + d, y}, {x + w + d, y}, {x + w, y + h}, {x, y + h}};
    if (glow.a) shape({{x + d - 5, y - 5}, {x + w + d + 5, y - 5}, {x + w + 5, y + h + 5}, {x - 5, y + h + 5}}, glow, kNone, 0.0f, 22.0f);
    else shape({{x + d + 4, y + 6}, {x + w + d + 4, y + 6}, {x + w + 4, y + h + 6}, {x + 4, y + h + 6}}, {0, 0, 0, 110}, kNone, 0.0f, 8.0f);
    quad(p[0], p[1], p[2], p[3], times(left, 1.13f), times(right, 1.13f), times(right, 0.80f), times(left, 0.80f));
    const auto pale = [](unsigned char v) { return static_cast<unsigned char>(std::min(255.0f, float(v) * 0.5f + 130.0f)); }; const Color top{pale(right.r), pale(right.g), pale(right.b), right.a};
    quad({x + d + 1, y + 1}, {x + w + d - 1, y + 1}, {x + w + d - 3, y + 4}, {x + d - 1, y + 4}, top, top, top, top);
    shape(p, 4, kNone, kNone, line, thick);
}
void plate(float x, float y, float w, float h, Color color, Color line, float slant, bool shadow, float thick)
{
    const float d = h * slant;
    if (shadow) shape({{x + d + 4, y + 5}, {x + w + d + 4, y + 5}, {x + w + 4, y + h + 5}, {x + 4, y + h + 5}}, {0, 0, 0, static_cast<unsigned char>(80 * std::max(color.a, line.a) / 255)}, kNone, 0.0f, 6.0f); // (it goes away together with the plate)
    const P p[4] = {{x + d, y}, {x + w + d, y}, {x + w, y + h}, {x, y + h}};
    const bool deep = color.a == 255 && h >= 40.0f;
    shape(p, 4, deep ? times(color, 1.16f) : color, deep ? times(color, 0.78f) : color, line, thick);
    if (deep)
    {
        const Color light = {static_cast<unsigned char>(std::min(255.0f, color.r * 0.45f + 120)), static_cast<unsigned char>(std::min(255.0f, color.g * 0.45f + 120)), static_cast<unsigned char>(std::min(255.0f, color.b * 0.45f + 120)), 255};
        shape({{x + d + 1, y + 1}, {x + w + d - 1, y + 1}, {x + w + d - 2.2f, y + 3.6f}, {x + d - 0.2f, y + 3.6f}}, light);
    }
}
void disc(float x, float y, float r, Color color, Color line, float thick)
{
    const int n = std::clamp(int(r * g_scale * 0.9f) + 14, 18, 96);
    P p[96];
    for (int i = 0; i < n; ++i) p[i] = {x + r * std::cos(PI2 * float(i) / float(n)), y + r * std::sin(PI2 * float(i) / float(n))};
    shape(p, n, color, color, line, thick);
}
void arc(float x, float y, float r, float thick, float from, float to, Color color)
{
    const int n = 20; const float f = 0.55f / g_scale; Color none = color; none.a = 0;
    const auto on = [&](int i, float q) { const float a = (from + (to - from) * float(i) / float(n)) * PI2 / 360.0f; return P{x + q * std::cos(a), y + q * std::sin(a)}; };
    for (int i = 0; i < n; ++i)
    {
        quad(on(i, r - f), on(i, r + f), on(i + 1, r + f), on(i + 1, r - f), color, none, none, color);
        quad(on(i, r - thick + f), on(i, r - f), on(i + 1, r - f), on(i + 1, r - thick + f), color, color, color, color);
        quad(on(i, r - thick - f), on(i, r - thick + f), on(i + 1, r - thick + f), on(i + 1, r - thick - f), none, color, color, none);
    }
}
void ring(float x, float y, float r, float thick, float from, float to, Color color, int parts)
{
    for (int k = 0; k < parts; ++k)
        if (const float f = (float(k) + 0.5f) / float(parts); f >= from && f < to)
        {
            const float a = (float(k) + 0.12f) / float(parts) * 360.0f - 90.0f, b = (float(k) + 0.88f) / float(parts) * 360.0f - 90.0f;
            arc(x, y, r, thick, a, b, color);
        }
}

float width(const std::string &words, float cap, Letters kind, float wide) { return walk(words, cap, kind, usual(kind, wide), [](const Sign &, float, float) {}); }
// Every letter with its own four colours, over its light and its shadow.
float flair(float x, float y, const std::string &words, float cap, int style, Color one, Color two, double t, char side)
{
    const float wide = usual(Slanted, 0.0f), all = std::max(1.0f, width(words, cap, Slanted, wide)); x -= side == 'c' ? all * 0.5f : side == 'r' ? all : 0.0f; const Texture2D &pic = g_letters[Slanted].picture; if (!pic.id) return all;
    const auto mix = [](Color a, Color b, float f) { f = std::clamp(f, 0.0f, 1.0f); const auto m = [f](unsigned char p, unsigned char q) { return static_cast<unsigned char>(float(p) + (float(q) - float(p)) * f + 0.5f); }; return Color{m(a.r, b.r), m(a.g, b.g), m(a.b, b.b), m(a.a, b.a)}; };
    const auto with = [](Color c, float a) { c.a = static_cast<unsigned char>(std::clamp(a, 0.0f, 1.0f) * 255.0f); return c; };
    const float now = float(std::fmod(t, 3600.0)); constexpr Color white{255, 255, 255, 255};
    const auto hue = [](float h) { const auto wave = [h](float o) { const float v = std::fabs(std::fmod(h + o, 1.0f) * 6.0f - 3.0f) - 1.0f; return static_cast<unsigned char>(70.0f + 185.0f * std::clamp(v, 0.0f, 1.0f)); }; return Color{wave(0.0f), wave(2.0f / 3.0f), wave(1.0f / 3.0f), 255}; };
    const auto grain = [](float k) { const float s = std::sin(k * 12.9898f + 4.1f) * 43758.5453f; return s - std::floor(s); };
    float mid = 0.0f; // the middle of the letter that is being drawn, along the words
    // A sign of lamps: now and then it lights letter by letter, and one of them has a loose contact.
    const auto lamp = [&](float at_) { const float turn = std::fmod(now, 7.0f), id = std::floor(at_ * 41.0f), bad = grain(id + float(words.size())); if (turn < 1.5f) return at_ * 1.25f < turn ? 1.0f : 0.0f; if (turn > 6.55f) return std::fmod(now * 7.0f, 1.0f) < 0.5f ? 1.0f : 0.12f; return bad > 0.86f && grain(std::floor(now * 13.0f) + id) < 0.45f ? 0.10f : 1.0f; };
    // The colour at a place: u along the words, v from the top (0) to the foot of the letters (1).
    const auto colour = [&](float u, float v) -> Color
    {
        switch (style)
        {
        case Neon: { const float beat = 0.90f + 0.10f * std::sin(now * 3.1f); return mix(one, white, 0.62f * beat); }
        case Blend: return mix(one, two, u);
        case Metal: return v < 0.45f ? mix(mix(one, white, 0.85f), one, v / 0.45f) : v < 0.55f ? mix(one, mix(one, Color{20, 22, 34, 255}, 0.62f), (v - 0.45f) / 0.10f) : mix(mix(one, Color{20, 22, 34, 255}, 0.62f), mix(one, white, 0.55f), (v - 0.55f) / 0.45f);
        case Fire: { const float lick = 0.16f * std::sin(now * 7.3f + u * 23.0f) + 0.10f * std::sin(now * 12.1f - u * 41.0f), f = v + lick; return f < 0.5f ? mix(Color{226, 34, 16, 255}, Color{255, 132, 24, 255}, f * 2.0f) : mix(Color{255, 132, 24, 255}, Color{255, 240, 150, 255}, f * 2.0f - 1.0f); }
        case Ice: { const float glint = std::pow(std::max(0.0f, std::sin(now * 1.3f - u * 7.0f)), 14.0f); return mix(mix(Color{250, 254, 255, 255}, Color{74, 168, 255, 255}, v), white, glint); }
        case Rainbow: return hue(std::fmod(u * 0.85f - now * 0.16f + 3600.0f, 1.0f));
        case Twin: { const float beat = 0.92f + 0.08f * std::sin(now * 2.7f); return mix(one, white, 0.70f * beat); }
        case Tube: return mix(Color{12, 10, 30, 255}, one, 0.10f + 0.05f * std::sin(now * 3.1f));
        case Lamps: return mix(mix(one, Color{26, 22, 46, 255}, 0.80f), mix(one, white, 0.66f), lamp(mid));
        case Volt: { const float jump = grain(std::floor(now * 17.0f) + std::floor(mid * 31.0f) * 7.0f); return mix(one, white, 0.45f + 0.50f * jump * jump); }
        case Gold: { const float at_ = std::fmod(now * 0.36f, 1.0f) * 2.4f - 0.7f, d = (u + v * 0.08f - at_) / 0.07f, g = std::exp(-d * d); const Color c = v < 0.42f ? mix(Color{255, 250, 206, 255}, Color{255, 206, 74, 255}, v / 0.42f) : v < 0.54f ? mix(Color{255, 206, 74, 255}, Color{150, 84, 14, 255}, (v - 0.42f) / 0.12f) : mix(Color{150, 84, 14, 255}, Color{255, 226, 120, 255}, (v - 0.54f) / 0.46f); return mix(c, white, g); }
        case Holo: { const float band = 0.5f + 0.5f * std::sin(v * 24.0f - now * 5.0f), sweep = (v - std::fmod(now * 0.45f, 1.6f) + 0.3f) / 0.12f; return with(mix(mix(one, two, 0.5f + 0.5f * std::sin(u * 5.0f + now * 1.1f)), white, 0.30f + 0.55f * std::exp(-sweep * sweep)), 0.62f + 0.34f * band); }
        case Comic: return v < 0.5f ? mix(mix(one, white, 0.55f), one, v * 2.0f) : mix(one, two, (v - 0.5f) * 1.5f);
        case Rush: { const float d = (u - std::fmod(now * 0.9f, 1.8f) + 0.3f) / 0.16f; return mix(mix(two, one, std::clamp(u * 1.6f, 0.0f, 1.0f)), white, 0.12f + 0.80f * std::exp(-d * d)); }
        case Shine: { const float at_ = std::fmod(now * 0.42f, 1.0f) * 2.2f - 0.6f, d = (u + v * 0.06f - at_) / 0.10f; return mix(one, white, std::exp(-d * d) * 0.95f); }
        default: return one;
        }
    };
    const auto put = [&](float dx, float dy, int parts, auto &&tint)
    {
        rlSetTexture(pic.id);
        walk(words, cap, Slanted, wide, [&](const Sign &s, float at_, float k)
        {
            rlCheckRenderBatchLimit(4 * parts); rlBegin(RL_QUADS); rlNormal3f(0, 0, 1);
            const float X = x + at_ + dx - 2 * k * wide, Y = y + s.top * k + dy - 2 * k, w = (s.w + 4) * k * wide, h = (s.h + 4) * k;
            for (int i = 0; i < parts; ++i)
            {
                const float f0 = float(i) / float(parts), f1 = float(i + 1) / float(parts), y0 = Y + h * f0, y1 = Y + h * f1, u0 = (at_ - 2 * k * wide) / all, u1 = u0 + w / all, v0 = (y0 - dy - y) / cap, v1 = (y1 - dy - y) / cap; mid = (u0 + u1) * 0.5f;
                const auto corner = [&](float px, float py, float fx, float fy, float u, float v) { const Color c = tint(u, v); rlColor4ub(c.r, c.g, c.b, static_cast<unsigned char>(float(c.a) * g_seen)); rlTexCoord2f((s.x - 2 + (s.w + 4) * fx) / float(pic.width), (s.y - 2 + (s.h + 4) * fy) / float(pic.height)); rlVertex2f(px, py); };
                corner(X, y0, 0, f0, u0, v0); corner(X, y1, 0, f1, u0, v1); corner(X + w, y1, 1, f1, u1, v1); corner(X + w, y0, 1, f0, u1, v0);
            }
            rlEnd();
        });
        rlSetTexture(0);
    };
    const auto round = [&](float r, int n, float seen, float up, auto &&of) { for (int i = 0; i < n; ++i) { const float a = PI2 * (float(i) + 0.5f) / float(n); put(r * std::cos(a), r * std::sin(a) - up, 1, [&](float u, float v) { return with(of(u, v), seen); }); } };
    if (style == Twin || style == Tube || style == Lamps || style == Volt) // the other kinds of neon
    {
        const Color far = style == Twin ? two : one; const float beat = style == Volt ? 0.70f + 0.45f * grain(std::floor(now * 15.0f)) : 0.90f + 0.10f * std::sin(now * 2.7f); const auto lit = [&](float a) { return style == Lamps ? a * lamp(mid) : a; };
        const auto halo = [&](float r, int n, float seen, Color c) { for (int i = 0; i < n; ++i) { const float a = PI2 * (float(i) + 0.5f) / float(n); put(r * std::cos(a), r * std::sin(a), 1, [&](float, float) { return with(c, lit(seen)); }); } };
        halo(cap * 0.50f, 12, 0.034f * beat, far); halo(cap * 0.30f, 12, 0.060f * beat, far); halo(cap * 0.14f, 8, 0.17f * beat, style == Twin ? two : one);
        if (style == Twin) { halo(cap * 0.115f, 10, 0.55f, two); halo(cap * 0.055f, 8, 0.80f, mix(one, Color{10, 8, 24, 255}, 0.35f)); }
        if (style == Tube) { halo(cap * 0.085f, 12, 0.75f, one); halo(cap * 0.050f, 10, 0.80f, mix(one, white, 0.75f)); }
    }
    else if (style == Holo) { for (int k = 0; k < 2; ++k) { const float slip = cap * (0.055f + 0.05f * (grain(std::floor(now * 9.0f)) > 0.88f ? 2.0f : 0.0f)); put(k ? slip : -slip, 0.0f, 1, [&](float, float) { return with(k ? two : one, 0.55f); }); } round(cap * 0.24f, 10, 0.045f, 0.0f, [&](float, float) { return one; }); }
    else if (style == Comic) { round(cap * 0.13f, 14, 1.0f, -cap * 0.05f, [](float, float) { return Color{14, 12, 26, 255}; }); round(cap * 0.12f, 14, 1.0f, 0.0f, [](float, float) { return Color{14, 12, 26, 255}; }); round(cap * 0.045f, 8, 1.0f, 0.0f, [&](float, float) { return white; }); }
    else if (style == Rush)
    {
        for (int k = 9; k >= 1; --k) put(-cap * (0.16f * float(k) + 0.03f * std::sin(now * 21.0f + float(k))), 0.0f, 1, [&](float, float) { return with(two, 0.20f * (1.0f - float(k) / 10.0f)); });
        round(1.2f + cap * 0.045f, 8, 0.32f, -1.0f, [](float, float) { return Color{10, 10, 24, 255}; });
        for (int k = 0; k < 5; ++k) { const float run = std::fmod(now * (1.1f + 0.35f * float(k)) + grain(float(k)) * 3.0f, 1.0f), Y = y + cap * (0.10f + 0.20f * float(k)), X1 = x + all * (1.05f - 1.25f * run), X0 = X1 - cap * (1.2f + 0.5f * float(k % 3)); const Color c = with(mix(two, white, 0.5f), 0.75f * std::sin(run * PI)), none = with(c, 0.0f); quad({X0, Y}, {X1, Y}, {X1, Y + cap * 0.05f}, {X0, Y + cap * 0.05f}, none, c, c, none); }
    }
    else if (style == Neon || style == Rainbow || style == Fire || style == Ice) // the light round it
    {
        const float beat = style == Neon ? 0.86f + 0.14f * std::sin(now * 3.1f) : style == Fire ? 0.84f + 0.16f * std::sin(now * 9.0f) : 0.75f, strong = style == Neon ? 1.0f : style == Fire ? 0.85f : 0.55f; const auto light = [&](float u, float v) { return style == Neon ? one : style == Rainbow ? colour(u, v) : style == Fire ? Color{255, 92, 16, 255} : Color{70, 170, 255, 255}; };
        const float up = style == Fire ? cap * 0.10f : 0.0f;
        round(cap * 0.46f, 12, 0.030f * beat * strong, up * 2.0f, light); round(cap * 0.28f, 12, 0.055f * beat * strong, up, light); round(cap * 0.13f, 8, 0.16f * beat * strong, 0.0f, light);
    }
    else round(1.2f + cap * 0.045f, 8, 0.32f, -1.0f, [](float, float) { return Color{10, 10, 24, 255}; }); // or its shadow
    if (style == Fire) for (int i = 1; i <= 3; ++i) { const float rise = cap * 0.13f * float(i); put(cap * 0.05f * std::sin(now * 8.0f + float(i) * 2.1f), -rise, 1, [&](float, float) { return with(Color{255, static_cast<unsigned char>(150 - 34 * i), 20, 255}, 0.26f / float(i)); }); }
    put(0.0f, 0.0f, style == Metal || style == Gold || style == Holo ? 12 : style == Comic ? 6 : style == Fire || style == Ice ? 4 : 1, colour);
    if (style == Volt) // sparks that leap over the letters, other ones some ten times a second
        for (int k = 0; k < 3; ++k)
        {
            const float tick_ = std::floor(now * (9.0f + 2.0f * float(k))) + 100.0f * float(k); if (grain(tick_) < 0.35f) continue;
            const float from = grain(tick_ + 1.0f) * 0.85f * all, span = cap * (1.2f + 2.2f * grain(tick_ + 2.0f)); float px = x + from, py = y + cap * grain(tick_ + 3.0f);
            for (int i = 1; i <= 7; ++i)
            {
                const float nx = x + from + span * float(i) / 7.0f, ny = y + cap * (0.5f + 1.25f * (grain(tick_ * 1.7f + float(i) * 3.3f) - 0.5f)), wide_ = cap * 0.035f; const Color c = with(white, 0.95f), glow = with(one, 0.34f);
                quad({px, py - wide_ * 3.4f}, {nx, ny - wide_ * 3.4f}, {nx, ny + wide_ * 3.4f}, {px, py + wide_ * 3.4f}, with(one, 0.0f), with(one, 0.0f), glow, glow); quad({px, py - wide_}, {nx, ny - wide_}, {nx, ny + wide_}, {px, py + wide_}, c, c, c, c);
                px = nx, py = ny;
            }
        }
    return all;
}
int count(const std::string &words) { int n = 0; for (size_t i = 0; i < words.size(); ++n) next(words, i); return n; }
bool writes(int letter) { return letter == ' ' || (letter > 0 && letter < 256 && g_letters[0].signs[size_t(letter)].has); }
float text(float x, float y, const std::string &words, float cap, Color color, Letters kind, char side, bool dark, float wide)
{
    wide = usual(kind, wide);
    const float w = side == 'l' ? 0.0f : width(words, cap, kind, wide);
    x -= side == 'c' ? w * 0.5f : side == 'r' ? w : 0.0f;
    const Texture2D &t = g_letters[kind].picture;
    float end = 0.0f;
    const auto put = [&](float dx, float dy, Color c)
    {
        end = walk(words, cap, kind, wide, [&](const Sign &s, float at, float k)
                   { part(t, {s.x - 2, s.y - 2, s.w + 4, s.h + 4}, {x + at + dx - 2 * k * wide, y + s.top * k + dy - 2 * k, (s.w + 4) * k * wide, (s.h + 4) * k}, c); });
    };
    if (dark)
    {
        const Color c{12, 14, 22, static_cast<unsigned char>(color.a * 70 / 255)};
        const float r = 1.6f + cap * 0.025f;
        for (int i = 0; i < 8; ++i) put(1.5f + r * std::cos(PI2 * float(i) / 8.0f), 2.0f + r * std::sin(PI2 * float(i) / 8.0f), c);
        put(1.5f, 2.0f, {12, 14, 22, static_cast<unsigned char>(color.a * 150 / 255)});
    }
    put(0.0f, 0.0f, color);
    return end;
}

void backdrop()
{
    const float tall = (g_low - g_top) / 1080.0f;
    if (tall > 1.002f) // a squarer window: the picture grows about the middle of its slanted line, which so stays where it is
    {
        const float extra = (float(g_back.width) - 1920.0f) * 0.5f, cx = 1010.0f;
        part(g_back, {extra + cx - cx / tall, 0, 1920.0f / tall, 1080}, {0, g_top, 1920, g_low - g_top}, kPure);
        return;
    }
    const float w = float(g_back.width), extra = (w - 1920.0f) * 0.5f, l = std::max(-extra, g_left), r = std::min(1920.0f + extra, g_right);
    part(g_back, {l + extra, 0, r - l, 1080}, {l, 0, r - l, 1080}, kPure);
    if (g_left < l) part(g_back, {0, 0, 2, 1080}, {g_left, 0, l - g_left, 1080}, kPure);
    if (g_right > r) part(g_back, {w - 2, 0, 2, 1080}, {r, 0, g_right - r, 1080}, kPure);
}
float scale() { return g_scale; }
void render(const Texture2D &t, float x, float y, float w, float h, float seen, bool dark)
{
    const float a = std::clamp(seen, 0.0f, 1.0f) * g_seen; const unsigned char c = static_cast<unsigned char>(255.0f * a), d = static_cast<unsigned char>(dark ? 74.0f * a : 255.0f * a);
    BeginBlendMode(BLEND_ALPHA_PREMULTIPLY); DrawTexturePro(t, {0, 0, float(t.width), -float(t.height)}, {x, y, w, h}, {0, 0}, 0.0f, {d, d, d, c}); EndBlendMode();
}
void backdropRed() { if (!g_red.id) g_red = picture(folder() / L"fundo-vermelho.png"); const Texture2D keep = g_back; g_back = g_red; backdrop(); g_back = keep; }
void veil(unsigned char dark) { quad({g_left - 1, -400}, {g_right + 1, -400}, {g_right + 1, 1480}, {g_left - 1, 1480}, {6, 8, 16, dark}, {6, 8, 16, dark}, {6, 8, 16, dark}, {6, 8, 16, dark}); }
void logo(float x, float y, float w) { part(g_logo, {0, 0, float(g_logo.width), float(g_logo.height)}, {x, y, w, w * 0.86f}, kPure); }
void picture(const Texture2D &t, float x, float y, float w, float h, float seen, float turn, unsigned char light) { if (!t.id) return; Color c = seenBy(seen); c.r = c.g = c.b = light; DrawTexturePro(t, {0, 0, float(t.width), float(t.height)}, {x, y, w, h}, {w * 0.5f, h * 0.5f}, turn, c); }
void only(float x, float y, float w, float h) { rlDrawRenderBatchActive(); BeginScissorMode(int((x - g_left) * g_scale + 0.5f), int((y - g_top) * g_scale + 0.5f), int(w * g_scale + 0.5f), int(h * g_scale + 0.5f)); }
void all() { EndScissorMode(); }
P mouse() { const Vector2 m = GetMousePosition(); const float k = float(GetRenderWidth()) / float(std::max(1, GetScreenWidth())); return {m.x * k / g_scale + g_left, m.y * k / g_scale + g_top}; }
void face(int pilot, float x, float y, float d, float seen) { if (pilot >= 0 && pilot < 25) part(g_faces, {float(pilot % 5) * 256 + 7, float(pilot / 5) * 256 + 7, 242, 242}, {x, y, d, d}, seenBy(seen)); }
void team(int pilot, float x, float y, float d, float seen) { if (pilot >= 0 && pilot < 25) part(g_teams, {float(pilot % 5) * 256 + 4, float(pilot / 5) * 256 + 4, 248, 248}, {x, y, d, d}, seenBy(seen)); }
void track(int number, float x, float y, float d) { if (number >= 0 && number < 10 && float(number / 3 + 1) * 256 <= float(g_tracks.height)) part(g_tracks, {float(number % 3) * 256 + 4, float(number / 3) * 256 + 4, 248, 248}, {x, y, d, d}, kPure); }
void figure(int pilot, float x, float low, float h, bool taken)
{
    if (pilot < 0 || pilot >= int(g_pilots.size())) return;
    const Texture2D *const got = big(pilot);
    if (!got) return;
    const Texture2D &t = *got; const unsigned char a = static_cast<unsigned char>(255.0f * comes(pilot));
    const float w = h * float(t.width) / float(t.height);
    part(t, {0, 0, float(t.width), float(t.height)}, {x - w * 0.5f, low - h, w, h}, taken ? Color{60, 62, 78, a} : Color{255, 255, 255, a});
}
void car(int pilot, float x, float low, float w, bool taken)
{
    if (pilot < 0 || pilot >= int(g_pilots.size())) return;
    const Texture2D *const t = big(32 + pilot);
    if (!t) return;
    const float seen = comes(32 + pilot), h = w * float(t->height) / float(t->width), slide = (1.0f - seen) * (1.0f - seen) * 60.0f; const unsigned char a = static_cast<unsigned char>(255.0f * seen);
    part(*t, {0, 0, float(t->width), float(t->height)}, {x + slide, low - h, w, h}, taken ? Color{70, 72, 88, a} : Color{255, 255, 255, a});
}
void helmet(int pilot, float x, float y, float w, float seen)
{
    if (pilot < 0 || pilot >= 25) return;
    const float h = w * 0.81f; const P frame[] = {{x, y}, {x + w * 0.732f, y}, {x + w * 0.56f, y + h * 0.617f}, {x, y + h * 0.69f}};
    shape(frame, 4, {150, 178, 196, 255}, {58, 76, 92, 255});
    part(g_helmets, {float(pilot % 5) * 256 + 4, float(pilot / 5) * 256 + 4, 248, 248}, {x, y, w, h}, seenBy(seen));
    shape(frame, 4, kNone, kNone, kPure, 6.0f);
}
bool front(int pilot, float x, float y, float w, float seen)
{
    if (pilot < 0 || pilot >= int(g_pilots.size())) return false;
    const Texture2D *const t = big(72 + pilot);
    if (!t) return false;
    const float h = w * float(t->height) / float(t->width);
    if (seen > 0.0f) part(*t, {0, 0, float(t->width), float(t->height)}, {x - w * 0.5f, y - h * 0.5f, w, h}, seenBy(seen));
    return true;
}
// A dark hall in red: light runs from its far end towards who looks.
void hall(double t)
{
    const float l = g_left - 2.0f, r = g_right + 2.0f, up = g_top - 2.0f, low = 1080.0f - g_top + 2.0f, far_ = 372.0f;
    const P above_[] = {{l, up}, {r, up}, {r, far_}, {l, far_}}, floor_[] = {{l, far_}, {r, far_}, {r, low}, {l, low}};
    shape(above_, 4, {132, 7, 14, 255}, {30, 3, 7, 255});
    shape(floor_, 4, {29, 3, 7, 255}, {5, 3, 8, 255});
    static const float ways[] = {-1.62f, -1.18f, -0.93f, -0.52f, -0.31f, -0.12f, 0.17f, 0.36f, 0.58f, 0.88f, 1.24f, 1.7f};
    for (int n = 1; n <= 24; ++n)
    {
        const float w = ways[(n - 1) % 12] * (n > 12 ? 0.83f : 1.0f);
        const float p = float(std::fmod(t * (0.55 + 0.11 * (n % 4)) + n * 0.293, 1.0)), a = 0.04f + p * p * p * 1.25f, b = a + 0.05f + 0.55f * p * p, s = 1500.0f; // p: how near it has come
        const bool above = n % 3 == 0; const float drop = above ? -0.36f : 0.62f, x0 = 960.0f + w * s * a, x1 = 960.0f + w * s * b, y0 = far_ + drop * s * a, y1 = far_ + drop * s * b, thick = 1.4f + 11.0f * a;
        const unsigned char seen = static_cast<unsigned char>(150.0f * std::sin(3.14159f * std::min(p * 1.05f, 1.0f)));
        shape({{x0 - thick * 0.3f, y0}, {x0 + thick * 0.3f, y0}, {x1 + thick, y1}, {x1 - thick, y1}}, n % 4 == 1 ? Color{255, 70, 60, seen} : Color{255, 226, 214, static_cast<unsigned char>(seen * 0.7f)}, kNone, 0.0f, 2.0f);
    }
}
void near(int pilot) { if (pilot >= 0 && pilot < int(g_pilots.size())) { big(pilot); big(32 + pilot); } }
void wantNumbers(bool want) { if (want) big(71); else if (Big &b = g_big[71]; b.picture.id) { rlDrawRenderBatchActive(); g_numbers = false; UnloadTexture(b.picture); b = {}; } }
bool numbers() { return g_numbers; }
void takeNumbers() { if (g_big[71].asked && !g_big[71].picture.id) takeBig(); } // outside the online nothing else takes what was read
void number(int which, float x, float y, float cap, float seen)
{
    const Texture2D *const t = big(71);
    if (!t || which < 0 || which > 3) return;
    const float k = cap / 470.0f, w = which < 3 ? 640.0f : 1408.0f;
    part(*t, {which < 3 ? 640.0f * float(which) : 0.0f, which < 3 ? 0.0f : 768.0f, w, 768.0f}, {x - w * 0.5f * k, y - 384.0f * k, w * k, 768.0f * k}, seenBy(seen));
}
void strokes(float x, float y, float r, float turn, Color color, float seen)
{
    const Texture2D *const t = big(71); const float k = r / 288.0f; color.a = seenBy(seen).a;
    if (!t) return;
    rlPushMatrix(); rlTranslatef(x, y, 0.0f); rlRotatef(turn, 0.0f, 0.0f, 1.0f);
    part(*t, {1408, 768, 640, 768}, {-320.0f * k, -384.0f * k, 640.0f * k, 768.0f * k}, color);
    rlPopMatrix();
}
void rest() { g_restSoon = true; } // the picture being made still shows them: they go before the next one
static void restNow() { g_restSoon = false; for (int n = 0; n < 117; ++n) { if (n >= 64 && n < 72) continue; Big &b = g_big[n]; if (b.picture.id) { UnloadTexture(b.picture); b = {}; } } }
static int trackPhoto(int track) { return track < 7 ? 64 + track : 107 + track; } // the six of the game and the four places of the Grand Prix Space
void photo(int number, float x, float y, float w, float h)
{
    if (number < 0 || number > 9) return;
    if (const Texture2D *const t = big(trackPhoto(number))) { const unsigned char a = static_cast<unsigned char>(255.0f * comes(trackPhoto(number))); part(*t, {0, 0, float(t->width), float(t->height)}, {x, y, w, h}, {255, 255, 255, a}); }
}
void voice(float x, float y, Voice state, float r)
{
    if (state == Talking || state == Muted)
    {
        const Color c = state == Talking ? kGreen : kBad;
        shape({{x - r, y - r * 0.36f}, {x - r * 0.5f, y - r * 0.36f}, {x - r * 0.5f, y + r * 0.36f}, {x - r, y + r * 0.36f}}, c); shape({{x - r * 0.5f, y - r * 0.36f}, {x + r * 0.1f, y - r * 0.85f}, {x + r * 0.1f, y + r * 0.85f}, {x - r * 0.5f, y + r * 0.36f}}, c);
        if (state == Talking) { for (const float q : {0.62f, 1.05f}) arc(x + r * 0.1f, y, r * q + r * 0.12f, r * 0.2f, -48, 48, c); return; }
        const float o = x + r * 0.85f, q = r * 0.36f, h = r * 0.13f;
        for (const float e : {1.0f, -1.0f}) shape({{o - q - h, y - e * q + e * h}, {o - q + h, y - e * q - e * h}, {o + q + h, y + e * q - e * h}, {o + q - h, y + e * q + e * h}}, c);
        return;
    }
    const Color c = state == Quiet ? Color{150, 160, 184, 255} : Color{120, 128, 150, 255}; const float w = r * 0.38f;
    disc(x, y - r * 0.62f, w, c); box(x - w, y - r * 0.62f, 2 * w, r * 0.75f, c); disc(x, y + r * 0.12f, w, c); arc(x, y + r * 0.05f, r * 0.78f, r * 0.18f, 0, 180, c); box(x - r * 0.09f, y + r * 0.78f, r * 0.18f, r * 0.3f, c); box(x - r * 0.42f, y + r * 1.02f, r * 0.84f, r * 0.17f, c);
    if (state == Off) shape({{x - r * 0.95f, y - r * 0.75f}, {x - r * 0.7f, y - r}, {x + r * 0.95f, y + r * 0.75f}, {x + r * 0.7f, y + r}}, kBad);
}
void phone(float x, float y, float r)
{
    arc(x, y, r, r * 0.16f, 180, 360, kPure);
    for (const float e : {-1.0f, 1.0f}) { box(x + e * r * 0.92f - r * 0.08f, y - r * 0.02f, r * 0.16f, r * 0.3f, kPure); box(x + e * r * 0.78f - r * 0.17f, y + r * 0.12f, r * 0.34f, r * 0.66f, kPure, kNone, 0, r * 0.1f); }
    arc(x, y + r * 0.42f, r * 0.86f, r * 0.09f, 20, 100, kPure); disc(x - r * 0.12f, y + r * 1.24f, r * 0.12f, kPure);
}
void lock(float x, float y, float h) { part(g_lock, {0, 0, float(g_lock.width), float(g_lock.height)}, {x, y, h * float(g_lock.width) / float(std::max(1, g_lock.height)), h}, kPure); }

void chevron(float x, float y, float r, Color color, bool left)
{
    const float e = left ? -1.0f : 1.0f;
    for (const float o : {0.0f, r * 1.05f})
    {
        const auto p = [&](float i, float j) { return P{x + e * (o + i), y + j}; };
        shape({p(0, -r), p(r * 0.62f, -r), p(r * 1.3f, 0), p(r * 0.68f, 0)}, color);
        shape({p(r * 0.68f, 0), p(r * 1.3f, 0), p(r * 0.62f, r), p(0, r)}, color);
    }
}
void tick(float x, float y, float r, Color color)
{
    shape({{x - r, y}, {x - r * 0.62f, y - r * 0.38f}, {x - r * 0.2f, y + r * 0.12f}, {x - r * 0.2f, y + r * 0.86f}}, color);
    shape({{x - r * 0.2f, y + r * 0.12f}, {x + r * 0.72f, y - r * 0.8f}, {x + r * 1.05f, y - r * 0.42f}, {x - r * 0.2f, y + r * 0.86f}}, color);
}
void star(float x, float y, float r, Color color)
{
    P p[10];
    for (int k = 0; k < 10; ++k) { const float q = k % 2 ? r * 0.42f : r; p[k] = {x + q * std::sin(PI2 * float(k) / 10.0f), y - q * std::cos(PI2 * float(k) / 10.0f)}; }
    shape(p, 10, color, color);
}
void globe(float x, float y, float r, Color color, float thick)
{
    P p[72];
    for (const float wide : {1.0f, 0.45f})
    {
        for (int k = 0; k < 72; ++k) p[k] = {x + r * wide * std::cos(PI2 * float(k) / 72.0f), y + r * std::sin(PI2 * float(k) / 72.0f)};
        shape(p, 72, kNone, kNone, color, thick);
    }
    box(x - r, y - thick * 0.5f, 2 * r, thick, color); box(x - thick * 0.5f, y - r, thick, 2 * r, color);
    for (const float e : {-0.5f, 0.5f}) box(x - r * 0.86f, y + e * r - thick * 0.5f, r * 1.72f, thick, color);
}
void bolt(float x, float y, float r)
{
    shape({{x + r * 0.25f, y - r}, {x + r * 0.04f, y - r * 0.26f}, {x - r * 0.06f, y + r * 0.16f}, {x - r * 0.62f, y + r * 0.16f}}, kPure);
    shape({{x + r * 0.62f, y - r * 0.26f}, {x - r * 0.3f, y + r}, {x - r * 0.06f, y + r * 0.16f}, {x + r * 0.04f, y - r * 0.26f}}, kPure);
}
Color bars(float x, float y, int ping, float h)
{
    const int n = ping < 0 ? 0 : ping <= 60 ? 4 : ping <= 90 ? 3 : ping <= 120 ? 2 : 1;
    const Color c = ping < 0 ? kGrey : ping <= 60 ? kGreen : ping <= 120 ? kGold : kBad;
    for (int k = 0; k < 4; ++k) { const float e = h * float(k + 1) / 4.0f; box(x + float(k) * 9, y + h - e, 6, e, k < n ? c : Color{74, 84, 106, 255}); }
    return c;
}
void popup(float x, float y, float w, float h, const std::string &title, Color color)
{
    box(x + 8, y + 10, w, h, {0, 0, 0, 110}, kNone, 0, 26);
    box(x, y, w, h, {21, 26, 39, 250}, {150, 160, 182, 255}, 2, 26);
    text(x + w - 44, y + 26, title, 17, kWhite, Slanted, 'r');
    box(x + 44, y + 60, w - 88, 3, color);
}
// --- for the game's own menus: their pictures, read like the other big ones
void sheet(int which, float x, float y, float w, float h, float seen) { if (const Texture2D *const t = big(104 + which)) part(*t, {0, 0, float(t->width), float(t->height)}, {x, y, w, h}, seenBy(seen * comes(104 + which))); }
void emblem(int which, float x, float y, float r, Color c) { if (const Texture2D *const t = big(104)) { const float d = r * 2.36f; c.a = static_cast<unsigned char>(c.a * comes(104)); part(*t, {float(which % 4) * 256, float(which / 4) * 256, 256, 256}, {x - d / 2, y - d / 2, d, d}, c); } }
static void put(float x, float y, float u, float v, Color c) { rlColor4ub(c.r, c.g, c.b, static_cast<unsigned char>(float(c.a) * g_seen)); rlTexCoord2f(u, v); rlVertex2f(x, y); }
// A flag in the wind; x, y: its middle; turn: how it turns away from who looks, -1 to 1.
void flag(int which, float x, float y, float w, float turn, float light, Color line, float thick, Color glow_)
{
    constexpr int N = 40; const float h = w * 0.665f, amp = 0.035f * h, t = float(std::fmod(GetTime(), 1000.0)); P up[N + 1], low[N + 1], around[2 * N + 2];
    for (int i = 0; i <= N; ++i)
    {
        const float u = float(i) / N, free = 0.45f + 0.55f * u, off = amp * free * std::sin(u * 7.4f - t * 2.7f) + amp * 0.35f * std::sin(u * 15.0f - t * 4.1f), high = h * 0.5f * (1.0f + (u - 0.5f) * 2.0f * turn * 0.16f), X = x - w / 2 + u * w;
        up[i] = {X, y + off - high}; low[i] = {X, y + off + high}; around[i] = up[i]; around[2 * N + 1 - i] = low[i];
    }
    { const float a = glow_.a ? 0.0f : 6.0f, b = glow_.a ? 0.0f : 16.0f; const P s[4] = {{up[0].x + a, up[0].y + b}, {up[N].x + a, up[N].y + b}, {low[N].x + a, low[N].y + b}, {low[0].x + a, low[0].y + b}}; const Color c = glow_.a ? glow_ : Color{0, 0, 0, 120}; shape(s, 4, c, c, kNone, 0.0f, glow_.a ? 34.0f : 16.0f); }
    if (const Texture2D *const p = big(107 + which))
    {
        const float seen = comes(107 + which); rlCheckRenderBatchLimit(4 * N); rlSetTexture(p->id); rlBegin(RL_QUADS); rlNormal3f(0, 0, 1);
        const auto shade = [&](int i) { const float u = float(i) / N, k = light * (0.90f + 0.10f * std::sin(u * 7.4f - t * 2.7f + 1.2f) + 0.035f * std::sin(u * 15.0f - t * 4.1f)); const unsigned char c = static_cast<unsigned char>(std::clamp(k * 255.0f, 0.0f, 255.0f)); return Color{c, c, c, static_cast<unsigned char>(255 * seen)}; };
        for (int i = 0; i < N; ++i) { const Color a = shade(i), b = shade(i + 1); const float u = float(i) / N, v = float(i + 1) / N; put(up[i].x, up[i].y, u, 0, a); put(low[i].x, low[i].y, u, 1, a); put(low[i + 1].x, low[i + 1].y, v, 1, b); put(up[i + 1].x, up[i + 1].y, v, 0, b); }
        rlEnd(); rlSetTexture(0);
    }
    shape(around, 2 * N + 2, kNone, kNone, line, thick);
}
// A photo of a track in a slanted window; it gets lost in the colour towards its lower end.
void window(int track_, float x, float y, float w, float h, float slant, Color tint, Color low)
{
    const float d = h * slant; const P q[4] = {{x + d, y}, {x + w + d, y}, {x + w, y + h}, {x, y + h}}; quad(q[0], q[1], q[2], q[3], low, low, low, low);
    if (const Texture2D *const t = track_ >= 0 && track_ < 10 ? big(trackPhoto(track_)) : nullptr)
    {
        const float s = std::max((w + d) / float(t->width), h / float(t->height)), cx = x + (w + d) / 2, cy = y + h / 2; tint.a = static_cast<unsigned char>(255 * comes(trackPhoto(track_))); const auto at = [&](P p) { put(p.x, p.y, (p.x - cx) / s / float(t->width) + 0.5f, (p.y - cy) / s / float(t->height) + 0.5f, tint); };
        rlCheckRenderBatchLimit(4); rlSetTexture(t->id); rlBegin(RL_QUADS); rlNormal3f(0, 0, 1); at(q[0]); at(q[3]); at(q[2]); at(q[1]); rlEnd(); rlSetTexture(0);
    }
    constexpr int N = 8; for (int i = 0; i < N; ++i)
    {
        const float a = 0.40f + 0.60f * float(i) / N, b = 0.40f + 0.60f * float(i + 1) / N; const auto k = [&](float t) { const float v = std::clamp((t - 0.40f) / 0.52f, 0.0f, 1.0f); Color c = low; c.a = static_cast<unsigned char>(238.0f * v * v * (3 - 2 * v)); return c; };
        quad({x + d * (1 - a), y + h * a}, {x + w + d * (1 - a), y + h * a}, {x + w + d * (1 - b), y + h * b}, {x + d * (1 - b), y + h * b}, k(a), k(a), k(b), k(b));
    }
}
void glow(float x, float y, float rx, float ry, Color c)
{
    constexpr int N = 40; static const float r[] = {0.0f, 0.35f, 0.62f, 0.82f, 1.0f}, a[] = {1.0f, 0.74f, 0.32f, 0.10f, 0.0f};
    for (int k = 0; k < 4; ++k) for (int i = 0; i < N; ++i) { const auto on = [&](int j, float q) { const float g = PI2 * float(j) / N; return P{x + q * rx * std::cos(g), y + q * ry * std::sin(g)}; }; const auto lit = [&](float q) { Color e = c; e.a = static_cast<unsigned char>(float(c.a) * q); return e; }; quad(on(i, r[k]), on(i, r[k + 1]), on(i + 1, r[k + 1]), on(i + 1, r[k]), lit(a[k]), lit(a[k + 1]), lit(a[k + 1]), lit(a[k])); }
}
// A person (0..), a car (32..) or a car from the front (72..); x: its middle, low: where it stands, w: how wide it is itself, without the free part of its picture. mirror: how much of it is seen in the shining floor.
bool stand(int n, float x, float low, float w, bool flip, float seen, float mirror)
{
    const Texture2D *const t = big(n); if (!t) return false;
    static const struct { int n, x0, x1, y1; } cuts[] = {{0, 5, 417, 814}, {1, 21, 323, 817}, {2, 25, 300, 807}, {3, 3, 410, 808}, {4, 0, 388, 813}, {5, 8, 404, 811}, {6, 24, 224, 807}, {7, 0, 297, 812}, {8, 26, 264, 808}, {9, 19, 354, 810}, {10, 20, 336, 810}, {11, 0, 235, 805}, {12, 20, 339, 809}, {13, 1, 461, 805}, {14, 17, 298, 808}, {15, 18, 262, 810}, {16, 24, 347, 807}, {17, 21, 298, 808}, {18, 18, 295, 809}, {19, 5, 272, 806}, {20, 33, 373, 805}, {21, 14, 423, 809}, {22, 16, 275, 809}, {23, 18, 405, 810}, {24, 20, 333, 806}, {32, 39, 1263, 698}, {33, 24, 1261, 713}, {34, 61, 1246, 730}, {35, 28, 1261, 691}, {36, 39, 1261, 680}, {37, 39, 1262, 708}, {38, 38, 1271, 697}, {39, 40, 1261, 683}, {40, 38, 1261, 709}, {41, 39, 1260, 697}, {42, 74, 1231, 723}, {43, 39, 1261, 702}, {44, 39, 1267, 698}, {45, 47, 1252, 735}, {46, 38, 1261, 703}, {47, 39, 1261, 710}, {48, 38, 1277, 682}, {49, 39, 1262, 710}, {50, 39, 1263, 713}, {51, 69, 1231, 721}, {52, 35, 1261, 733}, {53, 39, 1261, 710}, {54, 10, 1261, 705}, {55, 38, 1262, 715}, {56, 39, 1261, 730}, {72, 191, 1409, 900}, {73, 232, 1363, 900}, {74, 286, 1319, 900}, {75, 261, 1327, 899}, {76, 204, 1396, 900}, {77, 223, 1382, 900}, {78, 224, 1392, 900}, {79, 230, 1374, 900}, {80, 253, 1333, 900}, {81, 250, 1348, 900}, {82, 320, 1280, 900}, {83, 229, 1371, 900}, {84, 289, 1311, 900}, {85, 228, 1371, 900}, {86, 251, 1333, 900}, {87, 299, 1301, 900}, {88, 187, 1414, 900}, {89, 228, 1378, 900}, {90, 230, 1375, 900}, {91, 276, 1323, 900}, {92, 242, 1365, 900}, {93, 240, 1359, 900}, {94, 232, 1331, 900}, {95, 273, 1325, 900}, {96, 286, 1320, 900}};
    float x0 = 0, x1 = float(t->width), y1 = float(t->height); if (n >= 32 && n < 64) { x0 = 39; x1 = 1262; y1 = 712; } for (const auto &c : cuts) if (c.n == n) { x0 = float(c.x0); x1 = float(c.x1); y1 = float(c.y1); }
    const float k = w / (x1 - x0), W = float(t->width) * k, H = float(t->height) * k, left = flip ? x - (float(t->width) - (x0 + x1) / 2) * k : x - (x0 + x1) / 2 * k, top = low - y1 * k; seen *= comes(n);
    if (mirror > 0.0f)
    {
        const float deep = std::min(0.5f, 320.0f / std::max(1.0f, y1 * k)); const Color a = seenBy(seen * mirror), b = seenBy(0.0f); const float v0 = y1 / float(t->height), v1 = v0 * (1.0f - deep), u0 = flip ? 1.0f : 0.0f, u1 = 1.0f - u0; const float to_ = low - 4 + y1 * k * deep;
        rlCheckRenderBatchLimit(4); rlSetTexture(t->id); rlBegin(RL_QUADS); rlNormal3f(0, 0, 1); put(left, low - 4, u0, v0, a); put(left, to_, u0, v1, b); put(left + W, to_, u1, v1, b); put(left + W, low - 4, u1, v0, a); rlEnd(); rlSetTexture(0);
    }
    part(*t, {0, 0, flip ? -float(t->width) : float(t->width), float(t->height)}, {left, top, W, H}, seenBy(seen));
    if (flip && n == 32) // its number stays readable: turned back, in a soft round piece
    {
        const float a = 1036, b = 258, s = 128, cx = left + (float(t->width) - a - s / 2) * k, cy = top + (b + s / 2) * k, r = s * 0.5f * k; const float W_ = float(t->width), H_ = float(t->height); const Color in_ = seenBy(seen), out = seenBy(0.0f); constexpr int N = 24;
        rlCheckRenderBatchLimit(8 * N); rlSetTexture(t->id); rlBegin(RL_QUADS); rlNormal3f(0, 0, 1);
        const auto at = [&](float g, float q, Color c) { const float x_ = std::cos(g) * q, y_ = std::sin(g) * q; put(cx + x_ * r, cy + y_ * r, (a + s / 2 + x_ * s / 2) / W_, (b + s / 2 + y_ * s / 2) / H_, c); };
        for (int i = 0; i < N; ++i) { const float g = PI2 * float(i) / N, h = PI2 * float(i + 1) / N; at(0, 0, in_); at(g, 0.68f, in_); at(h, 0.68f, in_); at(0, 0, in_); at(g, 0.68f, in_); at(g, 1.0f, out); at(h, 1.0f, out); at(h, 0.68f, in_); }
        rlEnd(); rlSetTexture(0);
    }
    return true;
}
// A piece of the window as it is now, to show it again over what is drawn next.
static unsigned g_held = 0; static float g_heldAt[4] = {};
void hold(int x, int y, int w, int h, int height)
{
    x = std::max(0, x); y = std::max(0, y); if (w < 2 || h < 2) return;
    rlDrawRenderBatchActive(); if (!g_held) glGenTextures(1, &g_held);
    glBindTexture(0x0DE1, g_held); glCopyTexImage2D(0x0DE1, 0, 0x8051, x, height - y - h, w, h, 0); glTexParameteri(0x0DE1, 0x2801, 0x2601); glTexParameteri(0x0DE1, 0x2800, 0x2601); glBindTexture(0x0DE1, 0);
    g_heldAt[0] = float(x) / g_scale + g_left; g_heldAt[1] = float(y) / g_scale + g_top; g_heldAt[2] = float(w) / g_scale; g_heldAt[3] = float(h) / g_scale;
}
void held()
{
    if (!g_held) return; const float *const r = g_heldAt; box(r[0] + 10, r[1] + 14, r[2], r[3], {0, 0, 0, 150}); 
    rlDrawRenderBatchActive(); rlSetTexture(g_held); rlBegin(RL_QUADS); rlNormal3f(0, 0, 1); put(r[0], r[1], 0, 1, kPure); put(r[0], r[1] + r[3], 0, 0, kPure); put(r[0] + r[2], r[1] + r[3], 1, 0, kPure); put(r[0] + r[2], r[1], 1, 1, kPure); rlEnd(); rlSetTexture(0); rlDrawRenderBatchActive();
}
void held(float x, float y, float w, float cutX, float cutY, float cutX2, float cutY2, float seen) // elsewhere, with the first and the last corner cut
{
    if (!g_held) return; if (w <= 0) { x = g_heldAt[0]; y += g_heldAt[1]; w = g_heldAt[2]; } const float h = w * g_heldAt[3] / std::max(1.0f, g_heldAt[2]); const Color c = {255, 255, 255, static_cast<unsigned char>(255.0f * std::clamp(seen, 0.0f, 1.0f))};
    const float P_[6][2] = {{cutX, 0}, {0, cutY}, {0, 1}, {1 - cutX2, 1}, {1, 1 - cutY2}, {1, 0}}; const auto at = [&](int i) { put(x + P_[i][0] * w, y + P_[i][1] * h, P_[i][0], 1 - P_[i][1], c); };
    { P o[6]; for (int i = 0; i < 6; ++i) o[i] = {x + 10 + P_[i][0] * w, y + 14 + P_[i][1] * h}; shape({o[0], o[1], o[2], o[3], o[4], o[5]}, {0, 0, 0, static_cast<unsigned char>(c.a * 0.6f)}, kNone, 0, 12); }
    rlDrawRenderBatchActive(); rlSetTexture(g_held); rlBegin(RL_QUADS); rlNormal3f(0, 0, 1); for (const int i : {0, 1, 2, 3, 0, 3, 4, 5}) at(i); rlEnd(); rlSetTexture(0); rlDrawRenderBatchActive();
}
void lifted(float x, float y, float w, float seen) // only what is lighter than the panel it was taken from
{
    static Shader light{}; static bool tried = false; if (!g_held) return;
    if (!tried) { tried = true; light = LoadShaderFromMemory(nullptr, "#version 330\nin vec2 fragTexCoord; in vec4 fragColor; uniform sampler2D texture0; out vec4 finalColor; void main() { vec3 c = texture(texture0, fragTexCoord).rgb; float m = max(c.r, max(c.g, c.b)); finalColor = vec4(c, smoothstep(0.17, 0.42, m)) * fragColor; }"); if (!light.id || light.id == rlGetShaderIdDefault()) std::fprintf(stderr, "[paint] SHADER of the pictures does not work\n"); }
    const float h = w * g_heldAt[3] / std::max(1.0f, g_heldAt[2]); const Color c = {255, 255, 255, static_cast<unsigned char>(255.0f * std::clamp(seen, 0.0f, 1.0f))};
    rlDrawRenderBatchActive(); if (light.id) BeginShaderMode(light); rlSetTexture(g_held); rlBegin(RL_QUADS); rlNormal3f(0, 0, 1); put(x, y, 0, 1, c); put(x, y + h, 0, 0, c); put(x + w, y + h, 1, 0, c); put(x + w, y, 1, 1, c); rlEnd(); rlSetTexture(0); rlDrawRenderBatchActive(); if (light.id) EndShaderMode();
}
void measure(int width, int height) { g_scale = std::min(float(width) / 1920.0f, float(height) / 1080.0f); g_left = -(float(width) / g_scale - 1920.0f) / 2; g_top = -(float(height) / g_scale - 1080.0f) / 2; }
void ramp(P a, P b, P c, P d, Color ca, Color cb) { quad(a, b, c, d, ca, ca, cb, cb); } // a, b: the upper side
}
