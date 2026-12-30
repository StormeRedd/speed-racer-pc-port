R"(
// The light of the pictures the new versions were drawn in (sr_garage.cpp): one sun, a blue sky, a painted track below. What is soft was worked out before, for each point.
in vec4 soft; in vec4 openA; in vec4 openB; in vec4 openC; in vec4 own; in vec4 back; uniform sampler2D air; uniform sampler2D road; uniform sampler2D deep; uniform mat4 sunlens; uniform vec4 photo; uniform vec4 beyond;
const vec3 SUN = vec3(0.1524, 0.7825, -0.6037), SUNS = vec3(1.0, 0.955, 0.88);
vec3 shown(vec3 c) // as the pictures were shown: colours stay what they are, only what is too bright goes to white
{
    c = max(c * photo.w, 0.0); float x = min(c.r, min(c.g, c.b)), o = x < 0.08 ? x - 6.25 * x * x : 0.04; c -= o; float m = max(c.r, max(c.g, c.b));
    if (m > 0.76) { float n = 1.0 - 0.0576 / (m - 0.52); c *= n / m; c = mix(c, vec3(n), 1.0 - 1.0 / (0.15 * (m - n) + 1.0)); }
    return mix(12.92 * c, 1.055 * pow(max(c, vec3(0.0031308)), vec3(1.0 / 2.4)) - 0.055, step(vec3(0.0031308), c));
}
float sunlit(vec3 q, float wide) // does the sun reach it
{
    vec3 s = (sunlens * vec4(q, 1.0)).xyz * 0.5 + 0.5; float a = 0.0; if (any(lessThan(s.xy, vec2(0.004))) || any(greaterThan(s.xy, vec2(0.996)))) return 1.0;
    for (int i = 0; i < 20; ++i) { float r = sqrt((float(i) + 0.5) / 20.0) * wide, w = float(i) * 2.39996; a += step(s.z, textureLod(deep, s.xy + r * vec2(cos(w), sin(w)), 0.0).r); }
    return a / 20.0;
}
vec3 seen(vec3 q, vec3 d, float dull) // what lies that way: the sky, or the track with the shadow of the car on it
{
    vec2 u = vec2(0.5 + atan(-d.x, d.z) / 6.2831853, 1.0 - asin(clamp(d.y, 0.0, 1.0)) / 1.5707963); vec3 above = textureLod(air, vec2(u.x, clamp(u.y, 0.002, 0.996)), dull).rgb; above *= above * photo.y;
    if (d.y > 0.02) return above;
    float t = max(q.y, 0.0) / max(-d.y, 0.012); vec2 h = q.xz + d.xz * t; vec3 below = textureLod(road, 0.5 - h / 48.0, dull * 0.9 + log2(1.0 + t * 0.10 / max(-d.y, 0.05))).rgb; below *= below * photo.z;
    below = mix(below, beyond.rgb, smoothstep(15.0, 23.0, max(abs(h.x), abs(h.y)))); below *= mix(0.36, 1.0, sunlit(vec3(h.x, 0.0, h.y), 0.004 + 0.004 * dull));
    return mix(below, above, smoothstep(-0.02, 0.02, d.y));
}
float free(vec3 d) // how much of what lies that way is not hidden by the car itself
{
    const vec3 a = vec3(0.0, 0.525731, 0.850651); vec3 e = abs(d); vec4 A = max(vec4(-a.y * d.y - a.z * d.z, -a.y * d.y + a.z * d.z, a.y * d.y - a.z * d.z, a.y * d.y + a.z * d.z), 0.0);
    vec4 B = max(vec4(-a.y * d.x - a.z * d.y, -a.y * d.x + a.z * d.y, a.y * d.x - a.z * d.y, a.y * d.x + a.z * d.y), 0.0), C = max(vec4(-a.z * d.x - a.y * d.z, -a.z * d.x + a.y * d.z, a.z * d.x - a.y * d.z, a.z * d.x + a.y * d.z), 0.0);
    A *= A * A; A *= A; A *= A; B *= B * B; B *= B; B *= B; C *= C * C; C *= C; C *= C; return clamp((dot(A, openA) + dot(B, openB) + dot(C, openC)) / max(dot(A + B + C, vec4(1.0)), 0.00001), 0.0, 1.0);
}
vec3 around_(vec3 q, vec3 d, float dull)
{
    float k = beyond.w * smoothstep(6.0, 3.6, dull); vec4 c = mix(vec4(own.rgb, free(d)), back, k); return mix(c.rgb * c.rgb * 3.0, seen(q, d, dull), c.a);
}
float glint(float nh, float a) { float k = nh * nh * (a - 1.0) + 1.0; return a / (3.14159 * k * k); }
bool pictured()
{
    if (kind.x > 4.5) return false;
    int made = kind.w < 0.5 ? int(t.z + 0.5) : 0; // what a part is made of, where the file says it
    if (kind.x > 3.5) // the lamps, each as strong as in the pictures
    {
        vec3 l = dye.w > 0.5 ? pow(dye.rgb, vec3(2.2)) : vec3(1.0, 0.012, 0.02); if (made == 5) l *= 0.6; else if (t.y < 0.25 || t.y > 0.75) l *= 1.5; else if (t.y < 0.4375) l = vec3(0.80, 0.93, 1.0) * 6.0; else if (t.y < 0.625) l = (0.4 + 0.6 * l) * 12.0; else l = vec3(1.0, 0.012, 0.02) * 4.0;
        colour = vec4(shown(l), 1.0); return true;
    }
    if (kind.x > 2.5)
    {
        vec2 q = max(abs(p.xz - foot.xy) - foot.zw, 0.0); float d = length(q); vec2 e = min(gl_FragCoord.xy, whole - gl_FragCoord.xy) / whole.y;
        float a = max(0.80 * exp(-d * d * 9.0) * smoothstep(1.2, 0.5, d), 0.62 * (1.0 - sunlit(p, 0.006))) * smoothstep(0.0, 0.13, min(e.x, e.y)); colour = vec4(0.0, 0.0, 0.0, a); return true;
    }
    vec3 v = normalize(eye - p), N = normalize(n); if (dot(N, v) < 0.0) N = normalize(N - 2.0 * dot(N, v) * v * 0.98);
    float nv = max(dot(N, v), 0.001), f = pow(1.0 - nv, 5.0); vec3 R = reflect(-v, N), H = normalize(v + SUN); float ns = max(dot(N, SUN), 0.0), nh = max(dot(N, H), 0.0), vh = max(dot(v, H), 0.0), fs = pow(1.0 - vh, 5.0);
    float sun = ns > 0.0 || kind.x > 1.5 ? sunlit(p + normalize(n) * 0.010 + SUN * 0.016, 0.0020) * (kind.x > 1.5 ? 1.0 : soft.a) : 0.0; /* soft.a: how much of it comes through the glass */ vec3 light = 3.6 * SUNS * sun;
    float disc = smoothstep(0.99925, 0.99990, dot(R, SUN)) * 90.0; // the sun itself in the varnish
    if (kind.x > 1.5)
    {
        float at = dot(normalize(n), v);
        if (kind.z > 1.5) // the far side of the glass, from inside: past a certain slant it gives everything back, dark, and the pilot stands clear before it
        {
            if (at > 0.0) discard; float ca = -at, g = 0.5184 - 1.0 + ca * ca, F = 1.0; if (g > 0.0) { g = sqrt(g); float A = (g - ca) / (g + ca), B = (ca * (g + ca) - 1.0) / (ca * (g - ca) + 1.0); F = 0.5 * A * A * (1.0 + B * B); }
            float m = clamp(F * 0.9 + 0.07, 0.0, 1.0); vec3 l = mix(vec3(0.004, 0.012, 0.030), min(back.rgb * back.rgb * 0.6, vec3(0.05)), beyond.w * (1.0 - back.a)); colour = vec4(shown(l * vec3(0.72, 0.86, 1.0) * m), 1.0 - (1.0 - m) * 0.86); return true;
        }
        if (at < 0.0) discard;
        float m = clamp((0.0265 + 0.9735 * f) * 0.9 + 0.07, 0.0, 1.0); colour = vec4(shown(seen(p, R, 0.0) * vec3(0.85, 0.93, 1.0) * m + disc * sun * m * SUNS) * mix(0.55, 1.0, m), 1.0 - (1.0 - m) * 0.86); return true;
    }
    vec4 base = texture(skin, t.xy); float a = 1.0;
    if (kind.z > 0.5) { a = clamp(base.a * 2.0, 0.0, 1.0); if (kind.z > 1.5) { if (a < 0.5) discard; a = 1.0; } else if (a < 0.02) discard; }
    vec3 c = pow(base.rgb, vec3(2.2)), glow = vec3(0.0);
    if (kind.w > 0.5) { vec4 o = texture(over, t.zw); float w = clamp(o.a * 2.0, 0.0, 1.0); vec3 l = pow(o.rgb, vec3(2.2)); c = mix(c, l, w); glow = l * w * 0.22; }
    if (kind.x > 0.5 && kind.z < -0.5 && t.y > 0.30 && t.y < 0.44) c = pow(dyed(base.rgb), vec3(2.2));
    float wheel = step(0.5, kind.x), chrome = wheel * step(kind.z, -0.5) * step(0.305, t.y), weave = step(kind.z, -0.5) * (1.0 - wheel); vec3 S = soft.rgb * soft.rgb * 3.0;
    float coat = gloss.x > 0.2 ? 1.0 : 0.05, rough = gloss.x > 0.2 ? 0.30 : 0.62, metal = gloss.z > 0.5 ? 0.55 : 0.06, clear = 0.0;
    if (weave > 0.5)
    {
        vec2 q = vec2(34.0 * p.z + 20.0 * p.y, -34.0 * p.x + 20.0 * p.y); vec2 w = max(fwidth(q), 0.0001), i = 2.0 * (abs(fract((q - 0.5 * w) * 0.5) - 0.5) - abs(fract((q + 0.5 * w) * 0.5) - 0.5)) / w; float k = 0.5 - 0.5 * i.x * i.y;
        c = mix(vec3(0.012, 0.012, 0.014), vec3(0.035, 0.036, 0.040), k); rough = 0.32; metal = 0.20; coat = 1.0; clear = 1.0;
    }
    if (made > 0 && made < 5)
    {
        c = made == 1 ? vec3(0.42, 0.44, 0.48) : made == 2 ? vec3(0.20, 0.215, 0.24) : vec3(0.012, 0.012, 0.015); metal = made < 3 ? 1.0 : made == 3 ? 0.9 : 0.0; rough = made == 1 ? 0.16 : made == 2 ? 0.18 : made == 3 ? 0.35 : 0.50; coat = made == 1 ? 0.4 : made == 2 ? 0.6 : 0.0;
    }
    else if (wheel > 0.5) { coat = 0.0; rough = 0.48; metal = 0.0; if (chrome > 0.5) { rough = 0.18; metal = 1.0; } }
    float r2 = rough * rough, r4 = r2 * r2, fc = coat * (0.04 + 0.96 * f), gs = glint(nh, r4) / max(4.0 * mix(ns, 1.0, 0.25) * mix(nv, 1.0, 0.25), 0.05); vec3 f0 = mix(vec3(0.04), c, metal), F = f0 + (max(vec3(1.0 - rough), f0) - f0) * f;
    vec3 o = c * (1.0 - metal) * (S + light * ns / 3.14159);
    vec3 near = made == 4 ? mix(own.rgb * own.rgb * 1.5, vec3(0.10, 0.13, 0.22), free(N) * 0.6) : around_(p, normalize(mix(R, N, r2)), 1.0 + rough * 14.0); // rubber gives back no picture, only a sheen
    o += (f0 + (1.0 - f0) * fs) * gs * light * ns + F * near * (1.0 - 0.45 * rough);
    o = o * (1.0 - fc) + fc * around_(p, R, clear * 1.5) + fc * disc * sun * SUNS;
    colour = vec4(shown(o + glow) * a, a); return true;
}
)"
