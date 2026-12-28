#include "sr_globe.h"
#include "sr_config.h"
#include "sr_online.h"
#include "rlgl.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <fstream>
namespace srglobe
{
using srpaint::P;
namespace
{
    constexpr float PI1 = 3.14159265359f, RAD = PI1 / 180.0f, LAT0 = -11.0f * RAD, DI = 4.2f, TILT = 20.0f * RAD, ROLL = -13.0f * RAD, RI = 1.25f, RE = 1.53f;
    const char *const kHead = R"(#version 330
in vec2 fragTexCoord; in vec4 fragColor; out vec4 color;
uniform vec4 ball, turn; uniform float t, px, lit; uniform sampler2D texture0;
vec3 C(float r, float g, float b) { return vec3(r, g, b) / 255.0; }
float sm(float a, float b, float x) { float v = clamp((x - a) / (b - a), 0.0, 1.0); return v * v * (3.0 - 2.0 * v); }
float hash(float n) { return fract(sin(n * 12.9898) * 43758.5453); }
vec3 tone(vec3 c) { float g = (c.r + c.g + c.b) / 3.0; c = max(vec3(0.0), g + (c - g) * 1.16); vec3 s = 0.7 + 0.3 * (1.0 - exp(-(c - 0.7) / 0.3)); return clamp(mix(c, s, step(0.7, c)) * 1.06, 0.0, 1.0); }
)";
    // The space, the planet and the speedometer around it.
    const char *const kSpace = R"(
vec3 turned(vec3 c) // only the purple goes to another colour: the land and the track keep theirs
{
    if (turn.x == 0.0) return c * turn.w;
    float M = max(c.r, max(c.g, c.b)), m = min(c.r, min(c.g, c.b)), d = max(M - m, 1e-5), h = M == c.r ? (c.g - c.b) / d : M == c.g ? 2.0 + (c.b - c.r) / d : 4.0 + (c.r - c.g) / d; h = mod(h * 60.0, 360.0);
    float k = clamp((h - 205.0) / 22.0, 0.0, 1.0) * clamp((338.0 - h) / 14.0, 0.0, 1.0), s = clamp(d / max(M, 1e-5) * mix(1.0, turn.y, k), 0.0, 1.0), v = M * mix(1.0, turn.z, k); h = fract((h + turn.x * k) / 360.0 + 1.0) * 6.0;
    vec3 q = clamp(abs(mod(h + vec3(0.0, 4.0, 2.0), 6.0) - 3.0) - 1.0, 0.0, 1.0); return v * mix(vec3(1.0), q, s) * turn.w;
}
void main()
{
    vec2 p = fragTexCoord, d = (p - ball.xy) / ball.z; float X = d.x, Y = -d.y, q = X * X + Y * Y, rr = sqrt(q), R = ball.z, rb = rr * R / 303.0, an = atan(Y, X);
    vec3 img = C(12., 5., 34.) + sm(4.2, 0.6, rb) * C(62., 18., 150.) * 0.62 + sm(2.0, 0.8, rb) * C(56., 4., 64.) * 0.5;
    if (rr > 0.99)
    {
        float rays = sm(-0.10, 0.10, sin(an * 15.0 + 0.9 + t * 0.10)); img = img * (1.0 + 0.50 * (rays - 0.5)) + rays * sm(2.6, 1.0, rb) * 0.035 * C(255., 60., 190.);
        float row = floor(p.y / 15.0); vec2 c = vec2(mod(p.x + mod(row, 2.0) * 7.5, 15.0) - 7.5, mod(p.y, 15.0) - 7.5);
        float big = clamp((p.x * 1.5 + p.y * 2.0 - 3650.0) / 1300.0, 0.0, 1.0) * 6.0 + clamp((p.x * 2.0 - 2340.0 - p.y * 3.4) / 900.0, 0.0, 1.0) * 5.5, dd = clamp((big - length(c)) / px + 0.5, 0.0, 1.0) * step(0.3, big);
        img = mix(img, C(112., 40., 214.), dd * 0.45);
        float cell = an / 6.2831853 * 84.0, k = floor(cell), h1 = hash(k + 3.0), h2 = hash(k + 41.0), h3 = hash(k + 97.0); // lines that fly out of the planet
        if (h1 < 0.62 && rb > 1.2)
        {
            float off = abs(cell - k - 0.3 - 0.4 * h2) * 6.2831853 / 84.0 * rr * R, s = fract(rb * (0.42 + 0.2 * h3) - t * (0.30 + 0.45 * h2) + h3), wide = 0.8 + 1.7 * h3 * s;
            float on = pow(sin(s * 3.14159), 1.6) * step(0.25, h2 + 0.25) * clamp((wide - off) / px + 0.5, 0.0, 1.0) * sm(1.2, 1.7, rb) * (0.14 + 0.36 * h2 * h2);
            img += on * (h3 < 0.34 ? vec3(1.0) : h3 < 0.67 ? vec3(1.0, 0.5, 0.85) : vec3(0.74, 0.5, 1.0));
        }
        img += exp(-(rr - 1.0) * R / 45.0) * 0.50 * (C(255., 96., 30.) * clamp(0.5 - X * 0.55 + Y * 0.2, 0.0, 1.0) + C(255., 30., 170.) * clamp(0.5 + X * 0.55, 0.0, 1.0));
    }
    if (rr < 1.01)
    {
        float z = sqrt(max(0.0, 1.0 - q)), la = asin(clamp(Y * 0.981627 - z * 0.190809, -1.0, 1.0)), lo = atan(X, z * 0.981627 + Y * 0.190809) + ball.w, laD = degrees(la), loD = degrees(lo);
        vec2 land = textureLod(texture0, vec2(fract(loD / 360.0 + 0.5), 0.5 - laD / 180.0), 0.0).ra; float A = land.x;
        float light = clamp(-0.50 * X + 0.46 * Y + 0.73 * z, 0.0, 1.0); vec3 b = C(26., 6., 62.) + pow(light, 1.4) * C(96., 22., 176.);
        float f = laD * 0.55, i = floor(f), w = f - i, band = sm(0.40, 0.72, mix(hash(i + 200.0), hash(i + 201.0), w * w * (3.0 - 2.0 * w))); // the turning shows as lines along the parallels
        b += band * 0.17 * (0.25 + z) * C(255., 90., 200.);
        float tr = land.y * (0.35 + 0.65 * band); b = b * (1.0 - 0.75 * tr) + tr * (C(255., 70., 120.) * 0.62 + C(70., 10., 70.)) * (0.35 + 0.75 * light);
        vec2 g = vec2(laD, loD) / 4.0, w2 = max(vec2(1e-4), vec2(1.0 / max(0.12, sqrt(max(0.0, 1.0 - Y * Y))), 1.0 / max(0.12, z)) * px / R * 57.3 / 4.0), s = abs(fract(g - 0.5) - 0.5), e = clamp(s / w2, 0.0, 1.0); // softly from one tile to the next
        float ch = mod(floor(g.x) + floor(g.y), 2.0), soft = min(e.x, e.y) * 0.5 + 0.5; ch = mix(1.0 - ch, ch, soft); vec2 l = sm(0.10, 0.0, s.x) * vec2(1.0, 0.0) + sm(0.10, 0.0, s.y) * vec2(0.0, 1.0);
        float warm = clamp(0.5 + X * 0.55 - Y * 0.25, 0.0, 1.0); vec3 c1 = mix(C(255., 196., 40.), C(255., 74., 120.), warm), c2 = mix(C(255., 112., 24.), C(206., 30., 140.), warm);
        vec3 tile = mix(c2, c1, ch) * (1.0 - 0.30 * max(l.x, l.y)); tile = pow(tile, vec3(1.25)) * (0.42 + light); b = mix(b, tile, A);
        b += pow(clamp(A * (1.0 - A) * 4.0, 0.0, 1.0), 1.6) * C(255., 236., 190.) * (0.30 + 0.8 * light) * 0.8;
        b += pow(1.0 - z, 2.8) * (C(255., 120., 40.) * clamp(0.6 - X * 0.6, 0.0, 1.0) + C(255., 40., 190.) * clamp(0.5 + X * 0.6, 0.0, 1.0)) * 0.9;
        img = mix(img, b, clamp((1.0 - rr) * R / px + 0.5, 0.0, 1.0));
    }
    float rim = (rr - 1.0) * R / 2.1; img += exp(-rim * rim) * C(255., 226., 200.) * 0.95;
    if (rr > 1.02 && rr < 1.26) // the speedometer of the race, in blocks
    {
        float s = mod(222.0 - degrees(an), 360.0), k = s / 264.0 * 48.0, cell = floor(k), arc = 264.0 / 48.0 * 0.0174533 * rr * R, side = abs(fract(k) - 0.5) * arc, on = step(s, 264.0), l = clamp(lit - cell, 0.0, 1.0);
        float body = on * clamp((0.5 * arc - 3.0 - side) / px + 0.5, 0.0, 1.0) * clamp((rr - 1.085) * R / px + 0.5, 0.0, 1.0) * clamp((1.150 - rr) * R / px + 0.5, 0.0, 1.0), f = clamp(cell / 48.0, 0.0, 1.0);
        vec3 col = f < 0.62 ? mix(C(255., 206., 40.), C(255., 120., 24.), f / 0.62) : mix(C(255., 120., 24.), C(255., 34., 48.), (f - 0.62) / 0.38);
        float back = on * clamp((rr - 1.063) * R / px + 0.5, 0.0, 1.0) * clamp((1.172 - rr) * R / px + 0.5, 0.0, 1.0); img = mix(img, C(14., 8., 34.), back * 0.80);
        float g = (rr - 1.1175) * R / 23.0; img += exp(-g * g) * on * l * 0.30 * sm(0.0, 8.0, s) * col; img = mix(img, mix(C(62., 40., 100.), col * 1.05, l), body);
        float a = (rr - 1.063) * R / 1.1, b = (rr - 1.172) * R / 1.1; img += (exp(-a * a) + exp(-b * b)) * on * 0.75;
        float m = s / 33.0, n = floor(m + 0.5), dist = abs(m - n) * 33.0 * 0.0174533 * rr * R; // the small lines of the scale
        if (n < 9.0) img = mix(img, n < 7.0 ? vec3(1.0) : vec3(1.0, 0.2, 0.22), clamp((2.2 - dist) / px + 0.5, 0.0, 1.0) * clamp((rr - 1.19) * R / px + 0.5, 0.0, 1.0) * clamp((1.225 - rr) * R / px + 0.5, 0.0, 1.0));
    }
    color = vec4(turned(tone(img)), 1.0);
}
)";
    // The track around the planet, seen with perspective: above it lies behind, below before it. The light the cars leave on it.
    const char *const kRing = R"(
uniform vec3 nrm, e1, e2; uniform vec4 run[4]; uniform vec3 glows[4]; uniform int runs;
void main()
{
    vec2 d = (fragTexCoord - ball.xy) / ball.z; float X = d.x, Y = -d.y, rr = length(d), R = ball.z, den = X * nrm.x + Y * nrm.y - 4.2 * nrm.z, tt = -(4.2 * nrm.z) / (abs(den) < 1e-5 ? 1e-5 : den);
    vec3 at = vec3(X * tt, Y * tt, 4.2 - 4.2 * tt); float a1 = dot(at, e1), a2 = dot(at, e2), ro = sqrt(a1 * a1 + a2 * a2), th = degrees(atan(a2, a1)), w = max(1e-4, fwidth(ro));
    float vis = tt > 0.0 ? (at.z > 0.0 ? 1.0 : clamp((rr - 1.0) * R / px + 0.5, 0.0, 1.0)) : 0.0, body = clamp((ro - 1.25) / w + 0.5, 0.0, 1.0) * clamp((1.53 - ro) / w + 0.5, 0.0, 1.0) * vis;
    float out_ = max(max(1.25 - ro, ro - 1.53), 0.0); if (vis <= 0.0 || out_ > 0.25) discard;
    float lane = (ro - 1.25) / 0.28, go = th + 720.0 - mod(t * 34.0, 360.0), near = sm(-1.4, 1.5, at.z), wa = max(1e-4, w * 57.3 / 1.4); // how much of an angle one dot is
    float c1 = go / 4.0, s1 = abs(fract(c1 - 0.5) - 0.5), ch = mod(floor(c1) + floor(lane * 5.0), 2.0); ch = mix(1.0 - ch, ch, clamp(s1 / (wa * 1.5 / 4.0), 0.0, 1.0) * 0.5 + 0.5);
    vec3 trk = mix(C(16., 150., 160.), C(250., 104., 24.), ch) * (0.42 + 0.62 * near); trk *= 1.0 - 0.22 * sm(0.42, 0.5, abs(fract(lane * 5.0) - 0.5));
    if (lane < 0.075 || lane > 0.925) { float c2 = go / 3.0, s2 = abs(fract(c2 - 0.5) - 0.5), k = mod(floor(c2), 2.0); k = mix(1.0 - k, k, clamp(s2 / (wa * 1.5 / 3.0), 0.0, 1.0) * 0.5 + 0.5); trk = mix(C(226., 24., 34.), C(250., 250., 255.), k) * (0.55 + 0.5 * near); }
    if (at.z < 0.0) trk *= 1.0 - 0.5 * clamp(1.0 - abs(rr - 1.0) * R / 30.0, 0.0, 1.0);
    for (int i = 0; i < runs; ++i) { float e = mod(th - run[i].x + 540.0, 360.0) - 180.0, o = (lane - run[i].y + 0.04) / 0.24, q = e / max(run[i].z, 1.0); trk *= 1.0 - 0.62 * exp(-q * q * q * q - o * o * o * o); }
    vec3 add = exp(-out_ / 0.05) * vis * (1.0 - body) * C(255., 130., 60.) * 0.34 * (0.4 + 0.6 * near);
    for (int i = 0; i < runs; ++i)
    {
        float f = mod(run[i].x - 2.0 - th, 360.0) / 46.0; if (f >= 1.0) continue; float o = lane - run[i].y, k = pow(1.0 - f, 1.6) * body;
        add += k * (1.5 * (exp(-pow((o + 0.10) / 0.035, 2.0)) + exp(-pow((o - 0.10) / 0.035, 2.0))) + 0.45 * exp(-pow(o / 0.16, 2.0))) * (glows[i] + 0.15);
    }
    vec3 c = tone(trk + (body > 0.0 ? add / max(body, 0.05) * step(0.5, body) : vec3(0.0))); vec3 g = body > 0.5 ? vec3(0.0) : add; color = vec4(c * body + g, body) * fragColor.a;
}
)";
    // The dark side with the rays of the game's own menus, its slanted end and the shadow it throws.
    const char *const kSide = R"(
uniform vec3 inks[7];
void main()
{
    vec2 p = fragTexCoord; float e = 1062.0 - 0.38 * p.y, d = p.x - e, a = clamp(-d / px * 0.93 + 0.5, 0.0, 1.0);
    vec3 b = vec3(0.0); float A = 0.0;
    if (a > 0.0)
    {
        float an = atan(p.y - 560.0, p.x - 520.0), v = sin(an * 13.0 + 0.35 * sin(an * 3.0) + t * 0.06), far = length(p - vec2(520.0, 560.0)); float ray = clamp(v * far / 13.0 / px + 0.5, 0.0, 1.0);
        b = inks[0] + ray * inks[1] + pow(clamp(1.0 - length(p - vec2(560.0, 420.0)) / 760.0, 0.0, 1.0), 1.5) * inks[2];
        float row = floor(p.y / 13.0); vec2 c = vec2(mod(p.x + mod(row, 2.0) * 6.5, 13.0), mod(p.y, 13.0)) - 6.5; float size = clamp((p.y - 620.0) / 460.0, 0.0, 1.0) * clamp((d + 420.0) / 420.0, 0.0, 1.0) * 6.2;
        b += clamp((size - length(c)) / px + 0.5, 0.0, 1.0) * step(0.3, size) * inks[3]; A = a; b *= A;
    }
    float s = clamp(1.0 - d / 70.0, 0.0, 1.0) * step(0.0, d) * 0.55; A = A + (1.0 - A) * s; b *= d > 0.0 ? 1.0 - s : 1.0;
    float g = (d - 14.0) / 24.0, k = exp(-g * g) * 0.42; b += k * inks[4];
    float w = clamp((6.5 - abs(d - 6.5)) / px + 0.5, 0.0, 1.0), r = clamp((3.5 - abs(d - 21.5)) / px + 0.5, 0.0, 1.0), v = clamp((1.5 - abs(d - 30.5)) / px + 0.5, 0.0, 1.0);
    b = mix(mix(mix(b, C(250., 250., 255.), w), inks[5], r), inks[6], v); A = max(A, max(w, max(r, v))); color = vec4(b, A) * fragColor.a;
}
)";
    struct Effect { Shader s{}; int ball = -1, t = -1, px = -1, lit = -1, turn = -1; } g_space, g_ring, g_side;
    int g_runs = -1, g_run = -1, g_glows = -1, g_state = 0; Texture2D g_lands{}, g_cars{};
    struct V { float x, y, z; }; V g_n, g_e1, g_e2;
    Dress g_dress; int g_inks = -1;
    Look g_want, g_now; bool g_first = true; float g_lon = -40.0f * RAD, g_speed = -12.0f, g_goal = 0.0f; double g_asked = -9.0, g_was = 0.0; std::vector<P> g_box; float g_reach[4] = {};

    float smooth(float a, float b, float x) { const float v = std::clamp((x - a) / (b - a), 0.0f, 1.0f); return v * v * (3.0f - 2.0f * v); }
    Texture2D picture(const char *name, bool mips)
    {
        std::ifstream in(srcfg::home() / L"moderno" / L"online" / name, std::ios::binary); const std::vector<unsigned char> data((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>()); if (data.empty()) return {};
        Image i = LoadImageFromMemory(".png", data.data(), int(data.size())); if (!i.data) return {}; Texture2D t = LoadTextureFromImage(i); UnloadImage(i);
        if (t.id) { if (mips) GenTextureMipmaps(&t); SetTextureFilter(t, mips ? TEXTURE_FILTER_TRILINEAR : TEXTURE_FILTER_BILINEAR); SetTextureWrap(t, mips ? TEXTURE_WRAP_CLAMP : TEXTURE_WRAP_REPEAT); }
        return t;
    }
    bool made(Effect &e, const char *body, const char *name)
    {
        e.s = LoadShaderFromMemory(nullptr, (std::string(kHead) + body).c_str()); e.ball = GetShaderLocation(e.s, "ball"); e.t = GetShaderLocation(e.s, "t"); e.px = GetShaderLocation(e.s, "px"); e.lit = GetShaderLocation(e.s, "lit"); e.turn = GetShaderLocation(e.s, "turn");
        const bool good = e.s.id && e.s.id != rlGetShaderIdDefault() && e.px >= 0; if (!good) std::fprintf(stderr, "[globe] SHADER %s does not work\n", name); return good;
    }
    // A place of the track: angle, lane 0 to 1; where it stands, and how near it is.
    P track(float th, float lane, float &near)
    {
        const float r = RI + (RE - RI) * lane, c = std::cos(th * RAD) * r, s = std::sin(th * RAD) * r, x = g_e1.x * c + g_e2.x * s, y = g_e1.y * c + g_e2.y * s, z = g_e1.z * c + g_e2.z * s;
        near = DI / (DI - z); return {g_now.x + x * near * g_now.r, g_now.y - y * near * g_now.r};
    }
    void feed(const Effect &e, float t)
    {
        const float ball[4] = {g_now.x, g_now.y, g_now.r, g_lon}, px = 1.0f / std::max(0.05f, srpaint::scale());
        SetShaderValue(e.s, e.ball, ball, SHADER_UNIFORM_VEC4); SetShaderValue(e.s, e.t, &t, SHADER_UNIFORM_FLOAT); SetShaderValue(e.s, e.px, &px, SHADER_UNIFORM_FLOAT); if (e.lit >= 0) SetShaderValue(e.s, e.lit, &g_now.lit, SHADER_UNIFORM_FLOAT); if (e.turn >= 0) { const float v[4] = {g_dress.turn, g_dress.sat, g_dress.val, g_dress.dim}; SetShaderValue(e.s, e.turn, v, SHADER_UNIFORM_VEC4); }
    }
    void sheet(const P (&p)[4], unsigned texture) // its measures are those of the picture itself
    {
        rlSetTexture(texture); rlBegin(RL_QUADS); rlColor4ub(255, 255, 255, 255); rlNormal3f(0, 0, 1);
        for (const P &q : p) { rlTexCoord2f(q.x, q.y); rlVertex2f(q.x, q.y); }
        rlEnd(); rlSetTexture(0);
    }
    // --- the roads
    struct Dot3 { P p, n; float seen; };
    void band(const std::vector<Dot3> &d, float from, float to, Color a, Color b, float (*along)(float) = nullptr) // from, to: how far beside the middle
    {
        const int n = int(d.size()); rlBegin(RL_QUADS);
        for (int i = 0; i + 1 < n; ++i)
        {
            const Dot3 &u = d[size_t(i)], &v = d[size_t(i + 1)]; if (u.seen <= 0.0f && v.seen <= 0.0f) continue;
            const float wu = 0.62f + 0.38f * std::sin(PI1 * float(i) / float(n - 1)), wv = 0.62f + 0.38f * std::sin(PI1 * float(i + 1) / float(n - 1)), su = u.seen * (along ? along(float(i) / float(n - 1)) : 1.0f), sv = v.seen * (along ? along(float(i + 1) / float(n - 1)) : 1.0f);
            const auto put = [&](const Dot3 &q, float w, float at, Color c, float s) { rlColor4ub(c.r, c.g, c.b, static_cast<unsigned char>(float(c.a) * s)); rlTexCoord2f(0, 0); rlVertex2f(q.p.x + q.n.x * at * w, q.p.y + q.n.y * at * w); };
            // (both ways round are drawn: the quads turn with the road)
            put(u, wu, from, a, su); put(v, wv, from, a, sv); put(v, wv, to, b, sv); put(u, wu, to, b, su);
        }
        rlEnd();
    }
    void road(const Road &r, float t)
    {
        const auto vec = [](float lon, float lat) { const float a = lon * RAD, b = lat * RAD; return V{std::cos(b) * std::cos(a), std::cos(b) * std::sin(a), std::sin(b)}; };
        const V a = vec(r.lon0, r.lat0), b = vec(r.lon1, r.lat1); const float o = std::acos(std::clamp(a.x * b.x + a.y * b.y + a.z * b.z, -1.0f, 1.0f)); if (o < 0.03f || o > 3.0f) return;
        constexpr int N = 44; static std::vector<Dot3> d; d.assign(N + 1, {}); bool any = false;
        for (int i = 0; i <= N; ++i)
        {
            const float f = float(i) / N, u = std::sin((1.0f - f) * o) / std::sin(o), v = std::sin(f * o) / std::sin(o); const V q{a.x * u + b.x * v, a.y * u + b.y * v, a.z * u + b.z * v};
            float seen; Dot3 &e = d[size_t(i)]; at(std::atan2(q.y, q.x) / RAD, std::asin(std::clamp(q.z, -1.0f, 1.0f)) / RAD, 1.0f + r.lift * std::min(1.3f, o) * std::pow(std::max(0.0f, std::sin(PI1 * f)), 0.9f) * 0.55f, e.p, seen);
            e.seen = seen * r.seen; any = any || e.seen > 0.0f;
        }
        if (!any) return;
        for (int i = 0; i <= N; ++i) { const P u = d[size_t(std::max(0, i - 1))].p, v = d[size_t(std::min(N, i + 1))].p; const float x = v.x - u.x, y = v.y - u.y, l = std::max(1e-3f, std::sqrt(x * x + y * y)); d[size_t(i)].n = {-y / l, x / l}; }
        const float w = r.wide * g_now.r / 303.0f, f = 0.55f / std::max(0.05f, srpaint::scale()); const Color none{255, 60, 160, 0}, pink{255, 60, 160, 92}, dark{22, 15, 44, 255}, dark0{22, 15, 44, 0}, white{255, 255, 255, 255}, white0{255, 255, 255, 0};
        for (const float s : {1.0f, -1.0f}) band(d, 0.0f, s * w * 3.0f, pink, none);
        band(d, -w, w, dark, dark);
        for (const float s : {1.0f, -1.0f}) { band(d, s * (w - 1.0f - f), s * (w - 1.0f + f), white0, white); band(d, s * (w - 1.0f + f), s * (w + 1.0f - f), white, white); band(d, s * (w + 1.0f - f), s * (w + 1.0f + f), white, dark0); }
        rlBegin(RL_QUADS); // the dashes of its middle
        for (int i = 1; i + 1 < N; i += 2) { const Dot3 &u = d[size_t(i)], &v = d[size_t(i + 1)]; for (const auto &[q, s] : {std::pair{&u, 0.6f}, std::pair{&v, 0.6f}, std::pair{&v, -0.6f}, std::pair{&u, -0.6f}}) { rlColor4ub(126, 104, 176, static_cast<unsigned char>(220.0f * q->seen)); rlTexCoord2f(0, 0); rlVertex2f(q->p.x + q->n.x * s, q->p.y + q->n.y * s); } }
        rlEnd();
        // One side comes, the other goes.
        const auto where = [&](float s, float side) { const float g = std::clamp(s, 0.0f, 1.0f) * N; const int i = std::min(N - 1, int(g)); const float k = g - float(i); const Dot3 &u = d[size_t(i)], &v = d[size_t(i + 1)]; const float wide = w * (0.62f + 0.38f * std::sin(PI1 * std::clamp(s, 0.0f, 1.0f)));
            Dot3 q; q.n = {u.n.x + (v.n.x - u.n.x) * k, u.n.y + (v.n.y - u.n.y) * k}; q.p = {u.p.x + (v.p.x - u.p.x) * k + q.n.x * side * wide, u.p.y + (v.p.y - u.p.y) * k + q.n.y * side * wide}; q.seen = u.seen + (v.seen - u.seen) * k; return q; };
        for (const int way : {1, -1})
        {
            const Color c = way > 0 ? Color{255, 204, 41, 255} : Color{51, 219, 255, 255};
            for (int m = 0; m < 3; ++m)
            {
                const float len = 0.17f, h = std::fmod(0.34f * float(m) + r.phase + (way < 0 ? 0.13f : 0.0f) + t * 0.30f, 1.0f) * (1.0f + len); // 0 where it sets out
                constexpr int S = 9; Dot3 tail[S + 1]; float bright[S + 1];
                for (int i = 0; i <= S; ++i) { const float s = h - len * float(i) / S; tail[i] = where(way > 0 ? s : 1.0f - s, 0.5f * float(way)); bright[i] = s < 0.0f || s > 1.0f ? 0.0f : std::pow(1.0f - float(i) / S, 1.5f) * tail[i].seen; }
                rlBegin(RL_QUADS);
                for (int i = 0; i < S; ++i)
                    for (const auto &[half, k] : {std::pair{w * 1.25f, 0.42f}, std::pair{w * 0.42f, 1.0f}})
                        for (const float s : {1.0f, -1.0f})
                        {
                            const auto put = [&](int j, float off, float a) { rlColor4ub(c.r, c.g, c.b, static_cast<unsigned char>(255.0f * std::clamp(a, 0.0f, 1.0f))); rlTexCoord2f(0, 0); rlVertex2f(tail[j].p.x + tail[j].n.x * off, tail[j].p.y + tail[j].n.y * off); };
                            const float hu = half * (1.0f - 0.55f * float(i) / S) * s, hv = half * (1.0f - 0.55f * float(i + 1) / S) * s, edge = k < 1.0f ? 0.0f : 0.55f;
                            put(i, 0, bright[i] * k); put(i + 1, 0, bright[i + 1] * k); put(i + 1, hv, bright[i + 1] * k * edge); put(i, hu, bright[i] * k * edge);
                        }
                rlEnd();
                if (bright[0] > 0.05f && h <= 1.0f)
                {
                    const Dot3 &q = tail[0]; const float z = w * 0.62f, dx = q.n.y * float(way), dy = -q.n.x * float(way);
                    srpaint::shape({{q.p.x + dx * z * 1.5f, q.p.y + dy * z * 1.5f}, {q.p.x + q.n.x * z * 0.75f - dx * z * 0.4f, q.p.y + q.n.y * z * 0.75f - dy * z * 0.4f}, {q.p.x - q.n.x * z * 0.75f - dx * z * 0.4f, q.p.y - q.n.y * z * 0.75f - dy * z * 0.4f}}, {255, 255, 255, static_cast<unsigned char>(255.0f * q.seen)});
                }
            }
        }
    }
}

bool ready()
{
    if (g_state) return g_state > 0;
    g_lands = picture("terra.png", false); g_cars = picture("pista-carros.png", true); g_state = -1;
    if (g_lands.id && g_cars.id && made(g_space, kSpace, "space") && made(g_ring, kRing, "ring") && made(g_side, kSide, "side")) g_state = 1;
    if (g_state > 0)
    {
        g_n = {std::sin(ROLL) * std::cos(TILT) * -1.0f, std::cos(ROLL) * std::cos(TILT), std::sin(TILT)}; g_e1 = {std::cos(ROLL), std::sin(ROLL), 0.0f}; g_e2 = {g_n.y * g_e1.z - g_n.z * g_e1.y, g_n.z * g_e1.x - g_n.x * g_e1.z, g_n.x * g_e1.y - g_n.y * g_e1.x};
        for (const auto &[name, v] : {std::pair{"nrm", &g_n}, std::pair{"e1", &g_e1}, std::pair{"e2", &g_e2}}) SetShaderValue(g_ring.s, GetShaderLocation(g_ring.s, name), v, SHADER_UNIFORM_VEC3);
        g_inks = GetShaderLocation(g_side.s, "inks"); g_runs = GetShaderLocation(g_ring.s, "runs"); g_run = GetShaderLocation(g_ring.s, "run"); g_glows = GetShaderLocation(g_ring.s, "glows");
        g_now = {0, 0, 1}; g_reach[0] = g_reach[1] = 9.0f; g_reach[2] = g_reach[3] = -9.0f; // how far the track reaches around the planet
        for (int a = 0; a < 360; a += 4) for (const float l : {-0.7f, 1.7f}) { float n; const P p = track(float(a), l, n); g_reach[0] = std::min(g_reach[0], p.x); g_reach[1] = std::min(g_reach[1], p.y); g_reach[2] = std::max(g_reach[2], p.x); g_reach[3] = std::max(g_reach[3], p.y); }
    }
    std::fprintf(stderr, "[globe] %s\n", g_state > 0 ? "ready" : "MISSING"); return g_state > 0;
}
void want(const Look &look) { g_want = look; }
void turnTo(float lon) { g_goal = lon * RAD; g_asked = sronline::now(); }
bool at(float lon, float lat, float high, P &where, float &seen)
{
    const float a = lon * RAD - g_lon, b = lat * RAD, x = std::cos(b) * std::sin(a), y = std::sin(b) * std::cos(LAT0) - std::cos(b) * std::cos(a) * std::sin(LAT0), z = std::sin(b) * std::sin(LAT0) + std::cos(b) * std::cos(a) * std::cos(LAT0);
    where = {g_now.x + x * g_now.r * high, g_now.y - y * g_now.r * high}; seen = std::max(smooth(0.0f, 0.12f, z), z < 0.0f ? smooth(1.0f, 1.05f, std::sqrt(x * x + y * y) * high) : 0.0f); return seen > 0.0f;
}
void mark(float lon, float lat, bool mine, float seen)
{
    P p; float s; if (!at(lon, lat, 1.0f, p, s)) return; seen *= s; const float r = (mine ? 13.0f : 7.5f) * std::min(1.15f, 0.6f + 0.4f * g_now.r / 303.0f), beat = float(std::fmod(sronline::now() * 0.8 + (mine ? 0.0 : lon * 0.01), 1.0)); const auto a = [&](float v) { return static_cast<unsigned char>(255.0f * std::clamp(v * seen, 0.0f, 1.0f)); };
    const auto rhomb = [&](float q, Color c) { srpaint::shape({{p.x, p.y - q}, {p.x + q, p.y}, {p.x, p.y + q}, {p.x - q, p.y}}, c); };
    srpaint::shape({{p.x, p.y - r * 2.6f}, {p.x + r * 2.6f, p.y}, {p.x, p.y + r * 2.6f}, {p.x - r * 2.6f, p.y}}, mine ? Color{255, 214, 60, a(0.34f)} : Color{255, 120, 190, a(0.30f)}, srpaint::kNone, 0.0f, r * 1.6f);
    { const float q = r * (1.0f + 1.8f * beat); srpaint::shape({{p.x, p.y - q}, {p.x + q, p.y}, {p.x, p.y + q}, {p.x - q, p.y}}, srpaint::kNone, mine ? Color{255, 214, 80, a(0.9f * (1.0f - beat))} : Color{255, 255, 255, a(0.7f * (1.0f - beat))}, 2.0f); }
    rhomb(r + 4.0f, {18, 10, 38, a(1.0f)}); rhomb(r, mine ? Color{255, 204, 41, a(1.0f)} : Color{255, 255, 255, a(1.0f)}); rhomb(r * 0.45f, mine ? Color{255, 255, 255, a(1.0f)} : Color{237, 26, 41, a(1.0f)});
}
static float advance() // everything goes on; gives back the time
{
    const double now = sronline::now(); const float dt = g_was > 0.0 ? float(std::clamp(now - g_was, 0.0, 0.1)) : 0.0f, k = 1.0f - std::exp(-dt * 5.0f), t = float(std::fmod(now, 3600.0)); if (now - g_was > 1.0) g_first = true; g_was = now;
    if (g_first) { g_now = g_want; g_first = false; }
    g_now.x += (g_want.x - g_now.x) * k; g_now.y += (g_want.y - g_now.y) * k; g_now.r += (g_want.r - g_now.r) * k; g_now.lit += (g_want.lit - g_now.lit) * k; g_now.count = g_want.count;
    for (int i = 0; i < g_want.count; ++i)
    {
        Runner &a = g_now.cars[i]; const Runner &b = g_want.cars[i]; if (a.car != b.car || a.size <= 0.0f) { a = b; a.angle -= 30.0f; } // a new one comes from behind
        a.angle += (b.angle - a.angle) * k * 0.6f; a.lane += (b.lane - a.lane) * k; a.size += (b.size - a.size) * k; a.turn += (b.turn - a.turn) * k; a.light = b.light;
    }
    if (now - g_asked < 0.25) { float d = std::remainder(g_goal - g_lon, 2.0f * PI1); const float want = std::clamp(d / RAD * 2.6f, -150.0f, 150.0f); g_speed += (want - g_speed) * (1.0f - std::exp(-dt * 9.0f)); } else g_speed += (-12.0f - g_speed) * (1.0f - std::exp(-dt * 1.4f));
    g_lon = std::remainder(g_lon + g_speed * dt * RAD, 2.0f * PI1);
    return t;
}
static void space(const P (&area)[4], float t) { BeginShaderMode(g_space.s); feed(g_space, t); sheet(area, g_lands.id); EndShaderMode(); }
static void circuit(float t)
{
    // The track with its cars. Each moves a little, as in a race.
    float run[16] = {}, glow[12] = {}, angles[4] = {}; const int count = std::min(4, g_now.count);
    for (int i = 0; i < count; ++i) { const Runner &c = g_now.cars[i]; angles[i] = c.angle + 2.4f * std::sin(t * (0.50f + 0.13f * float(i)) + 1.9f * float(i)); run[4 * i] = angles[i]; run[4 * i + 2] = 8.5f * c.size; run[4 * i + 1] = c.lane + 0.05f * std::sin(t * 0.7f + float(i)); glow[3 * i] = c.light.r / 255.0f; glow[3 * i + 1] = c.light.g / 255.0f; glow[3 * i + 2] = c.light.b / 255.0f; }
    BeginBlendMode(BLEND_ALPHA_PREMULTIPLY); BeginShaderMode(g_ring.s); feed(g_ring, t); SetShaderValueV(g_ring.s, g_run, run, SHADER_UNIFORM_VEC4, 4); SetShaderValueV(g_ring.s, g_glows, glow, SHADER_UNIFORM_VEC3, 4); SetShaderValue(g_ring.s, g_runs, &count, SHADER_UNIFORM_INT);
    { const float x0 = g_now.x + g_reach[0] * g_now.r, y0 = g_now.y + g_reach[1] * g_now.r, x1 = g_now.x + g_reach[2] * g_now.r, y1 = g_now.y + g_reach[3] * g_now.r; sheet({{x0, y0}, {x0, y1}, {x1, y1}, {x1, y0}}, g_lands.id); }
    EndShaderMode(); EndBlendMode();
    for (int i = 0; i < count; ++i)
    {
        const Runner &c = g_now.cars[i]; float near; const P p = track(angles[i], run[4 * i + 1], near); const float w = 165.0f * c.size * near * g_now.r / 303.0f, h = w * 208.0f / 320.0f, turn = c.turn + 1.2f * std::sin(t * 0.9f + 2.0f * float(i)), shake = 0.5f * std::sin(t * 31.0f + float(i));
        DrawTexturePro(g_cars, {float(c.car % 5) * 320.0f, float(c.car / 5) * 208.0f, 320.0f, 208.0f}, {p.x, p.y + shake, w, h}, {w * 0.5f, h * 0.72f}, -turn, WHITE);
    }
}
void dress(const Dress &d) { g_dress = d; }
void side()
{
    if (!ready()) return; const float t = float(std::fmod(sronline::now(), 3600.0)), l = srpaint::leftEdge() - 2.0f, top = srpaint::topEdge() - 2.0f, low = 1080.0f - srpaint::topEdge() + 2.0f; float v[21]; const auto ink = [&](int n, float r, float g, float b) { v[3 * n] = r / 255.0f; v[3 * n + 1] = g / 255.0f; v[3 * n + 2] = b / 255.0f; }; const Color a = g_dress.v0, b = g_dress.v1, c = g_dress.vl, g = g_dress.gl;
    if (g_dress.turn == 0.0f) { ink(0, 17, 15, 42); ink(1, 13, 10, 30); ink(2, 52, 26, 104); ink(3, 46, 24, 104); ink(4, 130, 60, 255); ink(5, 226, 28, 34); ink(6, 150, 84, 255); }
    else { ink(0, 16, 14, 34); ink(1, 6 + 0.05f * b.r, 6 + 0.05f * b.g, 6 + 0.05f * b.b); ink(2, 0.34f * a.r, 0.34f * a.g, 0.34f * a.b); ink(3, 0.26f * b.r, 0.26f * b.g, 0.26f * b.b); ink(4, g.r, g.g, g.b); ink(5, b.r, b.g, b.b); ink(6, c.r, c.g, c.b); }
    SetShaderValueV(g_side.s, g_inks, v, SHADER_UNIFORM_VEC3, 7);
    BeginBlendMode(BLEND_ALPHA_PREMULTIPLY); BeginShaderMode(g_side.s); feed(g_side, t); sheet({{l, top}, {l, low}, {edge(low) + 90, low}, {edge(top) + 90, top}}, g_lands.id); EndShaderMode(); EndBlendMode();
}
void draw(const std::vector<Road> &roads)
{
    if (!ready()) // without the files: the old picture, dark where the words stand
    {
        const float l = srpaint::leftEdge() - 2.0f, top = srpaint::topEdge() - 2.0f, low = 1080.0f - srpaint::topEdge() + 2.0f; srpaint::backdrop(); srpaint::shape({{l, top}, {edge(top), top}, {edge(low), low}, {l, low}}, {17, 15, 42, 245}); return;
    }
    const float t = advance();
    const float l = srpaint::leftEdge() - 2.0f, r = srpaint::rightEdge() + 2.0f, top = srpaint::topEdge() - 2.0f, low = 1080.0f - srpaint::topEdge() + 2.0f;
    if (g_dress.side) space({{edge(top) - 3, top}, {edge(low) - 3, low}, {r, low}, {r, top}}, t); else space({{l, top}, {l, low}, {r, low}, {r, top}}, t);
    rlDisableBackfaceCulling();
    for (const Road &o : roads) if (o.seen > 0.01f) road(o, t);
    rlDrawRenderBatchActive(); rlEnableBackfaceCulling();
    circuit(t); if (g_dress.side) side();
}
void halves(const Dress &left, const Dress &right, float a, float b)
{
    if (!ready()) return; const Dress was = g_dress; const float t = advance(), l = srpaint::leftEdge() - 2.0f, r = srpaint::rightEdge() + 2.0f, top = srpaint::topEdge() - 2.0f, low = 1080.0f - srpaint::topEdge() + 2.0f, x = g_now.x; const int n = g_now.count; g_now.count = 0;
    g_dress = left; g_now.x = x - b; space({{l, top}, {l, low}, {a - 0.38f * low, low}, {a - 0.38f * top, top}}, t); circuit(t); rlDrawRenderBatchActive();
    g_dress = right; g_now.x = x; space({{a - 0.38f * top, top}, {a - 0.38f * low, low}, {r, low}, {r, top}}, t); circuit(t);
    g_now.count = n; g_dress = was;
}
}
