#include "sr_post.h"
#include "sr_mods.h"
#include "rlgl.h"
#include <algorithm>
#include <cstdlib>
#include <string>

namespace
{
    const char *const kHead = R"(#version 330
in vec2 fragTexCoord;
in vec4 fragColor;
uniform sampler2D texture0;
uniform vec2 texel;
uniform float amount;
out vec4 finalColor;
float light(vec3 c) { return dot(c, vec3(0.299, 0.587, 0.114)); }
)";

    // One short look around, for weak computers (after FXAA, by Timothy Lottes, NVIDIA).
    const char *const kShort = R"(
vec3 at(vec2 o) { return textureLod(texture0, fragTexCoord + o * texel, 0.0).rgb; }
void main()
{
    vec3 m = at(vec2(0.0));
    float nw = light(at(vec2(-1.0, -1.0))), ne = light(at(vec2(1.0, -1.0))), sw = light(at(vec2(-1.0, 1.0))), se = light(at(vec2(1.0, 1.0))), l = light(m);
    float low = min(l, min(min(nw, ne), min(sw, se))), high = max(l, max(max(nw, ne), max(sw, se)));
    vec2 d = vec2(-((nw + ne) - (sw + se)), (nw + sw) - (ne + se));
    float less = max((nw + ne + sw + se) * 0.03125, 0.0078125);
    d = clamp(d / (min(abs(d.x), abs(d.y)) + less), -8.0, 8.0);
    vec3 a = 0.5 * (at(d * (1.0 / 3.0 - 0.5)) + at(d * (2.0 / 3.0 - 0.5)));
    vec3 b = a * 0.5 + 0.25 * (at(d * -0.5) + at(d * 0.5));
    float lb = light(b);
    finalColor = vec4((lb < low || lb > high) ? a : b, 1.0);
}
)";

    // The console keeps 32 steps of each colour and mixes them with a pattern of 4x4 dots. The mean of the dots around
    // that are no more than one step away brings the colour in between back; anything further away is a real edge.
    const char *const kCalm = R"(
void main()
{
    vec2 p = fragTexCoord;
    vec3 centre = textureLod(texture0, p, 0.0).rgb, sum = vec3(0.0);
    float total = 0.0;
    for (int y = -2; y <= 2; ++y)
        for (int x = -2; x <= 2; ++x)
        {
            vec3 c = textureLod(texture0, p + vec2(x, y) * texel, 0.0).rgb, d = abs(c - centre);
            float w = (abs(x) == 2 ? 0.5 : 1.0) * (abs(y) == 2 ? 0.5 : 1.0) * (1.0 - smoothstep(0.036, 0.05, max(d.r, max(d.g, d.b))));
            sum += c * w;
            total += w;
        }
    finalColor = vec4(sum / total, 1.0);
}
)";

    // Walks along each edge until it ends and blends by how far the end is: a staircase becomes a slope.
    // "amount" is how much single dots are softened.
    const char *const kLong = R"(
float lum(vec2 p) { return light(textureLod(texture0, p, 0.0).rgb); }
void main()
{
    vec2 p = fragTexCoord;
    vec3 centre = textureLod(texture0, p, 0.0).rgb;
    float m = light(centre);
    float n = lum(p + vec2(0.0, -texel.y)), s = lum(p + vec2(0.0, texel.y)), w = lum(p + vec2(-texel.x, 0.0)), e = lum(p + vec2(texel.x, 0.0));
    float high = max(m, max(max(n, s), max(w, e))), low = min(m, min(min(n, s), min(w, e))), range = high - low;
    if (range < max(0.0312, high * 0.09))
    {
        finalColor = vec4(centre, 1.0);
        return;
    }
    float nw = lum(p + vec2(-texel.x, -texel.y)), ne = lum(p + vec2(texel.x, -texel.y)), sw = lum(p + vec2(-texel.x, texel.y)), se = lum(p + vec2(texel.x, texel.y));
    float across = abs(nw + sw - 2.0 * w) + 2.0 * abs(n + s - 2.0 * m) + abs(ne + se - 2.0 * e);
    float down = abs(nw + ne - 2.0 * n) + 2.0 * abs(w + e - 2.0 * m) + abs(sw + se - 2.0 * s);
    bool flatEdge = across >= down;
    float one = flatEdge ? n : w, two = flatEdge ? s : e;
    float g1 = abs(one - m), g2 = abs(two - m);
    bool first = g1 >= g2;
    float reach = 0.25 * max(g1, g2);
    vec2 side = (flatEdge ? vec2(0.0, texel.y) : vec2(texel.x, 0.0)) * (first ? -1.0 : 1.0);
    float middle = 0.5 * ((first ? one : two) + m);
    vec2 along = flatEdge ? vec2(texel.x, 0.0) : vec2(0.0, texel.y);
    vec2 a = p + side * 0.5, b = a;
    const float STEP[14] = float[14](1.0, 1.0, 1.0, 1.0, 1.5, 2.0, 2.0, 2.0, 2.0, 2.0, 4.0, 4.0, 8.0, 8.0);
    float da = 0.0, db = 0.0;
    bool enda = false, endb = false;
    for (int i = 0; i < 14 && !(enda && endb); ++i)
    {
        if (!enda) { a -= along * STEP[i]; da = lum(a) - middle; enda = abs(da) >= reach; }
        if (!endb) { b += along * STEP[i]; db = lum(b) - middle; endb = abs(db) >= reach; }
    }
    float la = flatEdge ? (p.x - a.x) / texel.x : (p.y - a.y) / texel.y;
    float lb = flatEdge ? (b.x - p.x) / texel.x : (b.y - p.y) / texel.y;
    bool nearer = la < lb;
    bool right = ((nearer ? da : db) < 0.0) != (m - middle < 0.0);
    float shift = right ? 0.5 - min(la, lb) / (la + lb) : 0.0;
    float mean = (2.0 * (n + s + w + e) + nw + ne + sw + se) / 12.0;
    float dot1 = clamp(abs(mean - m) / range, 0.0, 1.0);
    float soft = smoothstep(0.0, 1.0, dot1);
    shift = max(shift, soft * soft * amount);
    finalColor = vec4(textureLod(texture0, p + side * shift, 0.0).rgb, 1.0);
}
)";

    // Enlarging that follows the outlines (after AMD FidelityFX Super Resolution 1, MIT licence): the twelve dots
    // around are weighed by a shape stretched along the edge, and nothing leaves the range of the nearest four.
    const char *const kLarger = R"(
uniform vec2 size;
vec3 dot_(ivec2 q) { return texelFetch(texture0, clamp(q, ivec2(0), ivec2(size) - 1), 0).rgb; }
void turn(inout vec2 dir, inout float len, float w, float a, float b, float c, float d, float e)
{
    float dc = d - c, cb = c - b, x = max(abs(dc), abs(cb)), dx = d - b;
    dir.x += dx * w;
    float lx = clamp(abs(dx) / max(x, 1e-5), 0.0, 1.0);
    len += lx * lx * w;
    float ec = e - c, ca = c - a, y = max(abs(ec), abs(ca)), dy = e - a;
    dir.y += dy * w;
    float ly = clamp(abs(dy) / max(y, 1e-5), 0.0, 1.0);
    len += ly * ly * w;
}
void tap(inout vec3 sum, inout float total, vec2 off, vec2 dir, vec2 len, float lobe, float clip, vec3 c)
{
    vec2 v = vec2(off.x * dir.x + off.y * dir.y, off.x * -dir.y + off.y * dir.x) * len;
    float d2 = min(dot(v, v), clip);
    float b = 0.4 * d2 - 1.0, a = lobe * d2 - 1.0;
    float w = (1.5625 * b * b - 0.5625) * a * a;
    sum += c * w;
    total += w;
}
void main()
{
    vec2 pp = fragTexCoord * size - 0.5, fp = floor(pp);
    pp -= fp;
    ivec2 q = ivec2(fp);
    vec3 b = dot_(q + ivec2(0, -1)), c = dot_(q + ivec2(1, -1));
    vec3 e = dot_(q + ivec2(-1, 0)), f = dot_(q), g = dot_(q + ivec2(1, 0)), h = dot_(q + ivec2(2, 0));
    vec3 i = dot_(q + ivec2(-1, 1)), j = dot_(q + ivec2(0, 1)), k = dot_(q + ivec2(1, 1)), l = dot_(q + ivec2(2, 1));
    vec3 n = dot_(q + ivec2(0, 2)), o = dot_(q + ivec2(1, 2));
    float bl = light(b), cl = light(c), el = light(e), fl = light(f), gl = light(g), hl = light(h), il = light(i), jl = light(j), kl = light(k), ll = light(l), nl = light(n), ol = light(o);
    vec2 dir = vec2(0.0);
    float len = 0.0;
    turn(dir, len, (1.0 - pp.x) * (1.0 - pp.y), bl, el, fl, gl, jl);
    turn(dir, len, pp.x * (1.0 - pp.y), cl, fl, gl, hl, kl);
    turn(dir, len, (1.0 - pp.x) * pp.y, fl, il, jl, kl, nl);
    turn(dir, len, pp.x * pp.y, gl, jl, kl, ll, ol);
    float r = dot(dir, dir);
    dir = r < 1.0 / 32768.0 ? vec2(1.0, 0.0) : dir * inversesqrt(r);
    len = len * 0.5;
    len *= len;
    float stretch = 1.0 / max(abs(dir.x), abs(dir.y));
    vec2 len2 = vec2(1.0 + (stretch - 1.0) * len, 1.0 - 0.5 * len);
    float lobe = 0.5 - 0.29 * len, clip = 1.0 / lobe;
    vec3 sum = vec3(0.0);
    float total = 0.0;
    tap(sum, total, vec2(0.0, -1.0) - pp, dir, len2, lobe, clip, b);
    tap(sum, total, vec2(1.0, -1.0) - pp, dir, len2, lobe, clip, c);
    tap(sum, total, vec2(-1.0, 1.0) - pp, dir, len2, lobe, clip, i);
    tap(sum, total, vec2(0.0, 1.0) - pp, dir, len2, lobe, clip, j);
    tap(sum, total, vec2(0.0, 0.0) - pp, dir, len2, lobe, clip, f);
    tap(sum, total, vec2(-1.0, 0.0) - pp, dir, len2, lobe, clip, e);
    tap(sum, total, vec2(1.0, 1.0) - pp, dir, len2, lobe, clip, k);
    tap(sum, total, vec2(2.0, 1.0) - pp, dir, len2, lobe, clip, l);
    tap(sum, total, vec2(2.0, 0.0) - pp, dir, len2, lobe, clip, h);
    tap(sum, total, vec2(1.0, 0.0) - pp, dir, len2, lobe, clip, g);
    tap(sum, total, vec2(1.0, 2.0) - pp, dir, len2, lobe, clip, o);
    tap(sum, total, vec2(0.0, 2.0) - pp, dir, len2, lobe, clip, n);
    vec3 low = min(min(f, g), min(j, k)), high = max(max(f, g), max(j, k));
    finalColor = vec4(clamp(sum / total, low, high), 1.0);
}
)";

    // Sharpening that holds back where the contrast is already high.
    const char *const kSharp = R"(
vec3 at(vec2 o) { return textureLod(texture0, fragTexCoord + o * texel, 0.0).rgb; }
void main()
{
    vec3 c = at(vec2(0.0)), n = at(vec2(0.0, -1.0)), s = at(vec2(0.0, 1.0)), w = at(vec2(-1.0, 0.0)), e = at(vec2(1.0, 0.0));
    vec3 low = min(c, min(min(n, s), min(w, e))), high = max(c, max(max(n, s), max(w, e)));
    vec3 k = -sqrt(clamp(min(low, 1.0 - high) / max(high, vec3(1e-4)), 0.0, 1.0)) * mix(0.05, 0.2, amount);
    finalColor = vec4(clamp((c + (n + s + w + e) * k) / (1.0 + 4.0 * k), 0.0, 1.0), 1.0);
}
)";

    // A small copy: the colour, and in alpha how bright it is beyond what a lamp or the sun would reach.
    const char *const kSmall = R"(
void main()
{
    vec4 c = vec4(0.0);
    for (int y = 0; y < 2; ++y)
        for (int x = 0; x < 2; ++x)
        {
            vec3 d = textureLod(texture0, fragTexCoord + texel * (vec2(x, y) * 2.0 - 1.0), 0.0).rgb;
            float top = max(d.r, max(d.g, d.b)), less = min(d.r, min(d.g, d.b));
            c += vec4(d, smoothstep(0.78, 1.0, top) * (0.35 + 0.65 * less));
        }
    finalColor = c * 0.25;
}
)";

    // Soft blur, one way at a time.
    const char *const kBlur = R"(
uniform vec2 way;
void main()
{
    vec2 o = texel * way;
    vec4 c = textureLod(texture0, fragTexCoord, 0.0) * 0.1964825501511404;
    c += (textureLod(texture0, fragTexCoord + o * 1.411764705882353, 0.0) + textureLod(texture0, fragTexCoord - o * 1.411764705882353, 0.0)) * 0.2969069646728344;
    c += (textureLod(texture0, fragTexCoord + o * 3.2941176470588234, 0.0) + textureLod(texture0, fragTexCoord - o * 3.2941176470588234, 0.0)) * 0.09447039785044732;
    c += (textureLod(texture0, fragTexCoord + o * 5.176470588235294, 0.0) + textureLod(texture0, fragTexCoord - o * 5.176470588235294, 0.0)) * 0.010381362401148057;
    finalColor = c;
}
)";

    // Light: strong lamps glow, places darker than what surrounds them gain depth, dull colours gain some life.
    // What is already white or black stays, so letters and gauges keep their look.
    const char *const kLight = R"(
uniform sampler2D near_;
uniform sampler2D wide_;
uniform float race;
void main()
{
    vec3 c = textureLod(texture0, fragTexCoord, 0.0).rgb;
    vec4 n = textureLod(near_, fragTexCoord, 0.0), w = textureLod(wide_, fragTexCoord, 0.0);
    // Strong colours are judged by their strongest part: red beside white is no shadow.
    float top = max(c.r, max(c.g, c.b)), less = min(c.r, min(c.g, c.b)), strong = top - less;
    float l = mix(light(c), top, 0.6), ln = mix(light(n.rgb), max(n.r, max(n.g, n.b)), 0.6), lw = mix(light(w.rgb), max(w.r, max(w.g, w.b)), 0.6);
    float mid = 4.0 * l * (1.0 - l), plain = 1.0 - smoothstep(0.25, 0.85, strong) * 0.85;
    float depth = clamp(l - ln, -0.12, 0.12) * 0.55 + clamp(l - lw, -0.18, 0.18) * 0.30;
    float to = clamp(l + depth * mid * plain * amount, 0.0, 1.0);
    c *= to / max(l, 1e-3);
    float grey = light(c);
    c = mix(vec3(grey), c, 1.0 + 0.18 * amount * strong * (1.0 - strong) * 2.0);
    // Wide bright places are held back so that they do not tire the eyes; small ones (letters, lamps) keep their light.
    float wide = smoothstep(0.55, 0.95, lw), here = smoothstep(0.60, 1.0, max(c.r, max(c.g, c.b)));
    // Only in a race: the menus are white on purpose.
    vec3 held = mix(vec3(0.23, 0.265, 0.315), vec3(0.300, 0.245, 0.170), clamp(race - 1.0, 0.0, 1.0)); // sunlight rather than grey; on the world of ice its snow stays cold
    c *= 1.0 - held * amount * wide * here * min(race, 1.0);
    c = mix(c, pow(clamp(c, 0.0, 1.0), vec3(0.88)), min(amount * 1.4, 1.0) * (1.0 - wide)); // the darker parts a touch lighter
    vec3 glow = (n.rgb * n.a * 0.10 + w.rgb * w.a * 0.22) * (1.0 - 0.85 * wide);
    c = 1.0 - (1.0 - clamp(c, 0.0, 1.0)) * (1.0 - clamp(glow * amount, 0.0, 1.0));
    finalColor = vec4(c, 1.0);
}
)";

    // Speed: far from the point ahead things blur along their way, and fine threads of wind pass by. The panel, the
    // speech bubbles and the car stay sharp.
    const char *const kWind = R"(
uniform float flow;
uniform float tall;
float random(float n) { return fract(sin(n * 91.3458) * 47453.5453); }
float outside(vec2 p, vec2 a, vec2 b) // 0 inside the box, 1 a little away from it
{
    vec2 d = max(max(a - p, p - b), 0.0);
    return smoothstep(0.0, 0.07, length(d * vec2(1.0, 0.75)));
}
float threads(float angle, float far, float count, float seed)
{
    float at = angle * count, id = floor(at), beside = abs(fract(at) - 0.5) * 2.0;
    float r = random(id + seed), s = random(id * 1.7 + seed + 3.1);
    // Each thread runs outwards in its own time, thin at both ends.
    float way = fract(log(far) * (0.45 + 0.35 * s) - flow * (0.7 + 0.6 * r) + s * 7.0);
    float body = smoothstep(0.0, 0.10 + 0.10 * s, way) * (1.0 - smoothstep(0.16 + 0.14 * r, 0.34 + 0.22 * r, way));
    float side = 1.0 - smoothstep(0.0, 0.55 + 0.35 * r, beside);
    return step(0.40, random(id * 2.3 + seed + 9.7)) * body * side * side * (0.35 + 0.65 * r);
}
void main()
{
    // "tall": the picture's shape, below zero when the panel is drawn for 4:3.
    vec2 uv = fragTexCoord, centre = vec2(0.5, 0.43), p = (uv - centre) * vec2(abs(tall), 1.0);
    float far = max(length(p), 0.001);
    vec2 q = tall < 0.0 ? vec2((uv.x - 0.5) * 0.96 + 0.5, uv.y) : uv;
    if (tall > 1.80) // each corner of the panel keeps its size beside its own edge
        q.x = q.x < 0.5 ? min(q.x * tall / 1.7778, 0.5) : max(1.0 - (1.0 - q.x) * tall / 1.7778, 0.5);
    float clean = outside(q, vec2(0.0, 0.0), vec2(0.40, 0.25)) * outside(q, vec2(0.60, 0.0), vec2(1.0, 0.24)) * outside(q, vec2(0.0, 0.61), vec2(0.31, 1.0)) * outside(q, vec2(0.74, 0.62), vec2(1.0, 1.0));
    vec2 car = (uv - vec2(0.5, 0.82)) / vec2(0.24 * min(1.7778 / abs(tall), 1.0), 0.36);
    clean *= smoothstep(0.85, 1.35, length(car));
    float edge = smoothstep(0.24, 0.80, far) * clean * amount;
    vec3 c = textureLod(texture0, uv, 0.0).rgb;
    if (edge > 0.002)
    {
        float grain = fract(52.9829189 * fract(dot(gl_FragCoord.xy, vec2(0.06711056, 0.00583715))));
        vec2 reach = (uv - centre) * 0.085 * edge;
        vec3 sum = vec3(0.0);
        for (int i = 0; i < 10; ++i)
            sum += textureLod(texture0, uv - reach * (float(i) + grain) * 0.1, 0.0).rgb;
        c = sum * 0.1;
        float angle = atan(p.y, p.x) / 6.2831853 + 0.5;
        float wind = threads(angle, far, 150.0, 0.0) * 0.85 + threads(angle, far, 330.0, 40.0) * 0.80 + threads(angle, far, 560.0, 90.0) * 0.55;
        // Air is seen against the scenery, not against the sky's brightest places.
        c += (1.0 - c) * vec3(0.90, 0.95, 1.0) * min(wind, 1.0) * min(edge * 1.25, 1.0) * 0.62;
    }
    finalColor = vec4(c, 1.0);
}
)";
    float g_speed = 0.0f, g_flow = 0.0f, g_tall = 0.0f;

    struct Step
    {
        Shader shader = {};
        int texel = -1, amount = -1, size = -1;
        void load(const char *body)
        {
            shader = LoadShaderFromMemory(nullptr, (std::string(kHead) + body).c_str());
            texel = GetShaderLocation(shader, "texel");
            amount = GetShaderLocation(shader, "amount");
            size = GetShaderLocation(shader, "size");
        }
        void unload()
        {
            if (shader.id)
                UnloadShader(shader);
            shader = {};
        }
    };
    bool g_race = false;
    float g_raceNow = 0.0f;
    int g_raceAt = -1;
    int g_flowAt = -1, g_tallAt = -1;
    Step g_wind, g_calm, g_short, g_long, g_larger, g_sharp, g_small, g_blur, g_light;
    int g_way = -1, g_near = -1, g_wide = -1;
    RenderTexture2D g_kept[10] = {};

    RenderTexture2D &kept(int which, int width, int height)
    {
        RenderTexture2D &t = g_kept[which];
        if (t.id == 0 || t.texture.width != width || t.texture.height != height)
        {
            if (t.id)
                UnloadRenderTexture(t);
            t = LoadRenderTexture(width, height);
            SetTextureFilter(t.texture, TEXTURE_FILTER_BILINEAR);
            SetTextureWrap(t.texture, TEXTURE_WRAP_CLAMP);
        }
        return t;
    }

    // One drawing of "from" over "to" with a step's program (or none).
    void pass(const Step *step, const Texture &image, Rectangle from, Rectangle to, float amount)
    {
        if (step)
        {
            const float size[2] = {static_cast<float>(image.width), static_cast<float>(image.height)}, texel[2] = {1.0f / size[0], 1.0f / size[1]};
            SetShaderValue(step->shader, step->texel, texel, SHADER_UNIFORM_VEC2);
            if (step->amount >= 0)
                SetShaderValue(step->shader, step->amount, &amount, SHADER_UNIFORM_FLOAT);
            if (step->size >= 0)
                SetShaderValue(step->shader, step->size, size, SHADER_UNIFORM_VEC2);
            BeginShaderMode(step->shader);
        }
        DrawTexturePro(image, from, to, Vector2{0.0f, 0.0f}, 0.0f, WHITE);
        if (step)
            EndShaderMode();
        rlDrawRenderBatchActive();
    }

    // The same, into a kept picture that stands upright for the next step.
    const Texture &onto(int which, int width, int height, const Step *step, const Texture &image, Rectangle from, float amount)
    {
        RenderTexture2D &t = kept(which, width, height);
        BeginTextureMode(t);
        rlDisableColorBlend();
        // Kept pictures are upside down for OpenGL: drawing them turned keeps every step the same way up.
        pass(step, image, Rectangle{from.x, from.y, from.width, -from.height}, Rectangle{0.0f, 0.0f, static_cast<float>(width), static_cast<float>(height)}, amount);
        EndTextureMode();
        rlDisableColorBlend();
        return t.texture;
    }
}

namespace
{
    // kept 3 and 4: a quarter of the size, 5 and 6: a sixteenth; the finished one is 7
    const Texture &lit(const Texture &image, Rectangle from, float amount)
    {
        const Texture *small = nullptr, *source = &image;
        Rectangle whole = from;
        int w = static_cast<int>(from.width), h = static_cast<int>(from.height);
        const Texture *found[2] = {};
        for (int level = 0; level < 2; ++level)
        {
            w = std::max(8, w / 4);
            h = std::max(8, h / 4);
            const int a = 3 + level * 2, b = a + 1;
            small = &onto(a, w, h, level == 0 ? &g_small : nullptr, *source, whole, 0.0f);
            whole = Rectangle{0.0f, 0.0f, static_cast<float>(w), static_cast<float>(h)};
            for (int round = 0; round < 2; ++round)
            {
                const float across[2] = {1.0f, 0.0f}, down[2] = {0.0f, 1.0f};
                SetShaderValue(g_blur.shader, g_way, across, SHADER_UNIFORM_VEC2);
                small = &onto(b, w, h, &g_blur, *small, whole, 0.0f);
                SetShaderValue(g_blur.shader, g_way, down, SHADER_UNIFORM_VEC2);
                small = &onto(a, w, h, &g_blur, *small, whole, 0.0f);
            }
            found[level] = source = small;
        }
        const int W = static_cast<int>(from.width), H = static_cast<int>(from.height);
        RenderTexture2D &t = kept(7, W, H);
        BeginTextureMode(t);
        rlDisableColorBlend();
        const float texel[2] = {1.0f / static_cast<float>(image.width), 1.0f / static_cast<float>(image.height)};
        SetShaderValue(g_light.shader, g_light.texel, texel, SHADER_UNIFORM_VEC2);
        SetShaderValue(g_light.shader, g_light.amount, &amount, SHADER_UNIFORM_FLOAT);
        g_raceNow += std::clamp((g_race ? srmods::track() == 8 ? 2.0f : 1.0f : 0.0f) - g_raceNow, -0.04f, 0.04f); // no jump from one to the other
        SetShaderValue(g_light.shader, g_raceAt, &g_raceNow, SHADER_UNIFORM_FLOAT);
        BeginShaderMode(g_light.shader);
        SetShaderValueTexture(g_light.shader, g_near, *found[0]);
        SetShaderValueTexture(g_light.shader, g_wide, *found[1]);
        DrawTexturePro(image, Rectangle{from.x, from.y, from.width, -from.height}, Rectangle{0.0f, 0.0f, from.width, from.height}, Vector2{0.0f, 0.0f}, 0.0f, WHITE);
        EndShaderMode();
        EndTextureMode();
        rlDisableColorBlend();
        return t.texture;
    }
}

namespace srpost
{
    void start()
    {
        g_small.load(kSmall);
        g_blur.load(kBlur);
        g_light.load(kLight);
        g_way = GetShaderLocation(g_blur.shader, "way");
        g_near = GetShaderLocation(g_light.shader, "near_");
        g_wide = GetShaderLocation(g_light.shader, "wide_");
        g_raceAt = GetShaderLocation(g_light.shader, "race");
        g_short.load(kShort);
        g_long.load(kLong);
        g_calm.load(kCalm);
        g_larger.load(kLarger);
        g_sharp.load(kSharp);
        g_wind.load(kWind);
        g_flowAt = GetShaderLocation(g_wind.shader, "flow");
        g_tallAt = GetShaderLocation(g_wind.shader, "tall");
    }

    void speed(float strength, float flow, float shape)
    {
        g_speed = strength;
        g_flow = flow;
        g_tall = shape;
    }

    static float g_shake[3] = {};
    void shake(float most, float x, float y) { g_shake[0] = most; g_shake[1] = x; g_shake[2] = y; }
    // Only the last pass moves: every pass before it keeps its size, or their pictures would be made anew each time.
    static Rectangle shaken(Rectangle r)
    {
        if (g_shake[0] <= 0.0f) return r;
        const float most = g_shake[0] * r.height;
        return {r.x + most + g_shake[1] * r.height, r.y + most + g_shake[2] * r.height, r.width - 2.0f * most, r.height - 2.0f * most};
    }
    void draw(const Texture &image, Rectangle from, Rectangle to, int smooth, float sharp, bool fine, float light, bool race)
    {
        g_race = race;
        rlDrawRenderBatchActive();
        rlDisableColorBlend(); // the picture's alpha means nothing here
        const Texture *now = &image;
        const int w = static_cast<int>(from.width), h = static_cast<int>(from.height);
        const int W = std::max(1, static_cast<int>(to.width + 0.5f)), H = std::max(1, static_cast<int>(to.height + 0.5f));
        const bool larger = fine && (W * 20 > w * 21 || H * 20 > h * 21) && W * 10 >= w * 9 && H * 10 >= h * 7; // much larger on one side alone: a very wide screen
        const bool sharpen = sharp > 0.0f;
        const Rectangle place{static_cast<float>(static_cast<int>(to.x)), static_cast<float>(static_cast<int>(to.y)), static_cast<float>(W), static_cast<float>(H)};
        Rectangle whole = from;
        const bool windy = g_speed > 0.01f;
        if (smooth == 1 && !larger && !sharpen && light <= 0.0f && !windy)
        {
            pass(&g_short, *now, shaken(whole), place, 0.0f);
            rlEnableColorBlend();
            return;
        }
        if (smooth > 1)
        {
            static const bool dots = std::getenv("SR_DOTS") != nullptr; // to compare
            if (!dots)
            {
                now = &onto(8, w, h, &g_calm, *now, whole, 0.0f);
                whole = Rectangle{0.0f, 0.0f, static_cast<float>(w), static_cast<float>(h)};
            }
        }
        if (smooth > 0)
        {
            now = &onto(0, w, h, smooth == 1 ? &g_short : &g_long, *now, whole, smooth == 3 ? 0.75f : 0.4f);
            if (smooth == 3)
                now = &onto(1, w, h, &g_long, *now, whole, 0.25f);
            // Slopes near 45 degrees are steps of a single dot, too short for the walk above. With this many dots the short
            // blend along them takes the steps away and costs no detail.
            static const bool plain = std::getenv("SR_NOSLOPE") != nullptr; // to compare
            if (smooth > 1 && h > 1400 && !plain)
                now = &onto(smooth == 3 ? 0 : 1, w, h, &g_short, *now, whole, 0.0f);
        }
        if (light > 0.0f)
            now = &lit(*now, whole, light);
        if (windy)
        {
            SetShaderValue(g_wind.shader, g_flowAt, &g_flow, SHADER_UNIFORM_FLOAT);
            SetShaderValue(g_wind.shader, g_tallAt, &g_tall, SHADER_UNIFORM_FLOAT);
            now = &onto(9, w, h, &g_wind, *now, whole, std::min(g_speed, 1.6f));
            whole = Rectangle{0.0f, 0.0f, static_cast<float>(w), static_cast<float>(h)};
        }
        if (sharpen)
        {
            now = &onto(2, W, H, larger ? &g_larger : nullptr, *now, whole, 0.0f);
            whole = Rectangle{0.0f, 0.0f, static_cast<float>(W), static_cast<float>(H)};
            pass(&g_sharp, *now, shaken(whole), place, sharp);
        }
        else
            pass(larger ? &g_larger : nullptr, *now, shaken(whole), place, 0.0f);
        rlEnableColorBlend();
    }

    void stop()
    {
        g_wind.unload();
        g_short.unload();
        g_long.unload();
        g_calm.unload();
        g_larger.unload();
        g_sharp.unload();
        g_small.unload();
        g_blur.unload();
        g_light.unload();
        for (RenderTexture2D &t : g_kept)
        {
            if (t.id)
                UnloadRenderTexture(t);
            t = {};
        }
    }
}
