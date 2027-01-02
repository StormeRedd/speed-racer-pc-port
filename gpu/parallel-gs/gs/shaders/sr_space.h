// Speed Racer port: the skies of the Grand Prix Space. Everything in them moves, slowly.
float fbm3(vec3 p, int octaves, int seed)
{
	float sum = 0.0, all = 0.0, part = 0.5;
	for (int k = 0; k < octaves; k++)
	{
		sum += part * noise3(p, seed + k), all += part;
		p = p.yzx * 2.03 + vec3(1.7, 9.2, 3.1), part *= 0.5;
	}
	return sum / all;
}
// Stars of three sizes that shimmer. thick: how many more there are here.
vec3 space_stars(vec3 dir, float thick)
{
	vec3 c = vec3(0.0);
	for (int k = 0; k < 3; k++)
	{
		float many = k == 0 ? 120.0 : k == 1 ? 60.0 : 24.0;
		vec3 q = dir * many;
		ivec3 cell = ivec3(floor(q));
		vec3 h = rand3(uvec3(cell + 4096));
		if (h.x > (k == 0 ? 0.10 : k == 1 ? 0.075 : 0.045) * (0.55 + thick))
			continue;
		vec3 at = (vec3(cell) + 0.25 + 0.5 * rand3(uvec3(cell + 9000))) / many;
		float d = length(cross(dir, normalize(at))), big = mix(0.00065, 0.00135, h.y * h.y);
		float shimmer = 0.74 + 0.26 * sin(more.x * mix(1.5, 5.0, h.z) + h.y * 40.0);
		vec3 tint = mix(vec3(0.76, 0.84, 1.0), vec3(1.0, 0.86, 0.74), h.z);
		c += tint * smoothstep(big * 1.5, big * 0.4, d) * mix(0.40, 1.0, h.y) * shimmer;
		if (k == 2) // the great ones have a glow, and a cross of light
		{
			vec3 side = normalize(cross(at, vec3(0.0, 1.0, 0.02))), top = cross(normalize(at), side);
			vec2 on = abs(vec2(dot(dir, side), dot(dir, top)));
			c += tint * shimmer * (0.80 * smoothstep(0.0022, 0.0008, d) + 0.16 * exp(-d * 380.0) + 0.35 * exp(-on.x * 2600.0 - on.y * 210.0) + 0.35 * exp(-on.y * 2600.0 - on.x * 210.0));
		}
	}
	return c;
}
// Clouds of gas as the great telescopes see them: folds and threads that glow, dark dust that stands before them with a lit rim, young stars that light the gas around them.
// rgb: its light; a: how much it hides of what is behind it.
vec4 nebula(vec3 dir, vec3 cold, vec3 warm, vec3 heart, float more_, bool fine, int seed)
{
	float time = more.x * 0.0035; vec3 warp = vec3(noise3(dir * 1.7 + time, seed), noise3(dir * 1.7 - time + 4.0, seed + 1), noise3(dir * 1.7 + 8.0, seed + 2)) - 0.5;
	int less = real.z > 0.5 ? 0 : 2; // a lighter card: the same clouds with fewer of their finest folds
	float body = fbm3(dir * 1.55 + warp * 1.3 + 2.0, fine ? 4 - less / 2 : 2, seed + 3), much = smoothstep(0.40 - 0.16 * more_, 0.74 - 0.16 * more_, body);
	if (much < 0.01) return vec4(0.0);
	float fold = 0.0, part = 0.55, all = 0.0; vec3 q = dir * 3.1 + warp * 2.4;
	for (int k = 0; k < (fine ? 5 - less : 2); k++) // sharp folds, finer and finer, each bent by the ones before it
	{
		float n = 1.0 - abs(2.0 * noise3(q + fold * 0.35, seed + 10 + k) - 1.0); n *= n;
		fold += n * part, all += part, part *= 0.55, q = q.yzx * 2.07 + 3.1;
	}
	fold /= all;
	float dust = smoothstep(0.50, 0.66, fbm3(dir * 3.7 - warp * 2.6 + 11.0, fine ? 5 - less : 2, seed + 20)), tone = smoothstep(0.34, 0.66, noise3(dir * 2.2 + warp * 2.0 + 5.0, seed + 30)), deep = smoothstep(0.62, 0.95, much);
	float glow = much * (0.16 + 1.35 * fold * fold * fold * 2.1) + deep * 0.22;
	vec3 c = mix(cold, warm, clamp(tone + 0.35 * deep - 0.15, 0.0, 1.0)) * glow + heart * deep * deep * (0.22 + 0.9 * pow(fold, 4.0));
	float rim = dust * (1.0 - dust) * 4.0;
	return vec4(c * (1.0 - 0.88 * dust * smoothstep(0.1, 0.6, much)) + mix(warm, heart, 0.5) * rim * much * (0.10 + 0.35 * fold), clamp(much * (0.35 + 0.65 * dust), 0.0, 1.0));
}
struct Planet
{
	vec3 at;    // where it stands
	float size; // half its width for its distance
	vec3 axis;
	vec3 c[5];  // the colours of its belts
	float belts, turn; // how many, how fast it turns
	vec4 ring;  // its colour; how thick (0: none)
	float seed;
};
vec3 belt_colour(Planet p, float f)
{
	f = fract(f) * 5.0;
	int i = int(f);
	return mix(p.c[i % 5], p.c[(i + 1) % 5], smoothstep(0.0, 1.0, fract(f)));
}
// Colour and how much it hides. fine: seen by the eye itself, not in a mirror.
vec4 planet(vec3 dir, Planet p, vec3 rim, bool fine)
{
	float b = dot(dir, p.at), reach = p.ring.w > 0.0 ? 2.5 : 1.06;
	if (b <= 0.0 || 1.0 - b * b > p.size * p.size * reach * reach)
		return vec4(0.0);
	float off = sqrt(max(1.0 - b * b, 0.0)), dot_ = 0.0011;
	vec3 e1 = normalize(cross(p.axis, vec3(0.31, 0.12, 0.94))), e2 = cross(e1, p.axis);
	vec4 sum = vec4(0.0);
	float shell = smoothstep(p.size + dot_ * 0.5, p.size - dot_ * 0.5, off), front = 1e6;
	if (shell > 0.0)
	{
		front = b - sqrt(max(p.size * p.size - (1.0 - b * b), 0.0));
		vec3 n = normalize(dir * front - p.at);
		float turn = more.x * p.turn, lat = dot(n, p.axis);
		vec2 round = vec2(dot(n, e1), dot(n, e2));
		// The belts run at speeds of their own; their edges roll up into waves.
		float own = turn * (1.0 + 0.22 * sin(lat * 9.0 + p.seed));
		round = mat2(cos(own), sin(own), -sin(own), cos(own)) * round;
		vec3 q = vec3(round.x, lat, round.y);
		float waves = fbm3(q * vec3(2.2, 2.9, 2.2) + p.seed, fine ? 5 : 2, 300), thin = fine ? fbm3(q * vec3(5.0, 26.0, 5.0) + p.seed + waves * 3.0, 3, 320) : 0.5;
		vec3 c = belt_colour(p, lat * p.belts * 0.5 + waves * 1.05 + 0.10 * (thin - 0.5) + p.seed);
		c *= 0.80 + 0.40 * thin;
		// A storm that has turned there for ages.
		vec2 eye = vec2(atan(q.z, q.x) - 0.6, (lat + 0.32) * 2.6);
		float storm = length(eye * vec2(1.0, 1.35)), swirl = fine ? fbm3(vec3(eye * mat2(cos(storm * 7.0 - turn * 3.0), sin(storm * 7.0 - turn * 3.0), -sin(storm * 7.0 - turn * 3.0), cos(storm * 7.0 - turn * 3.0)) * 5.0, p.seed), 3, 340) : 0.5;
		c = mix(c, mix(p.c[1], p.c[4], swirl), 0.75 * smoothstep(0.36, 0.24, storm));
		vec3 from = normalize(sun.xyz - p.at * 0.95); // the clouds of gas light it too: its near side is never all dark
		float light = dot(n, from), day = smoothstep(-0.22, 0.52, light), edge = 1.0 - max(dot(n, -dir), 0.0);
		c = c * mix(vec3(0.115, 0.065, 0.125), vec3(1.08, 1.03, 0.98), day);
		if (p.ring.w > 0.0) // the shadow of its ring
		{
			float up = dot(sun.xyz, p.axis), t = -lat / (abs(up) < 0.05 ? 0.05 : up);
			float r = length(n + sun.xyz * t);
			if (t > 0.0) c *= 1.0 - 0.55 * smoothstep(1.35, 1.45, r) * smoothstep(2.35, 2.2, r) * day;
		}
		c += rim * pow(edge, 3.2) * (0.10 + 0.75 * day);
		sum = vec4(c, 1.0) * shell;
	}
	else
		sum.rgb += rim * exp(-(off - p.size) / p.size * 26.0) * 0.30 * smoothstep(-0.25, 0.6, dot(normalize(dir * b - p.at), sun.xyz)); // its air
	if (p.ring.w > 0.0)
	{
		float slope = dot(dir, p.axis), t = dot(p.at, p.axis) / (abs(slope) < 1e-4 ? 1e-4 : slope);
		vec3 on = dir * t - p.at;
		float r = length(on) / p.size;
		if (t > 0.0 && r > 1.30 && r < 2.45 && !(shell > 0.99 && t > front))
		{
			float grain = fine ? 0.62 * noise2(vec2(r * 34.0, 3.0), 351u) + 0.38 * noise2(vec2(r * 118.0, 7.0), 352u) : 0.5;
			float a = clamp((grain - 0.22) * 1.7, 0.0, 1.0) * smoothstep(1.32, 1.42, r) * smoothstep(2.40, 2.28, r) * (1.0 - 0.8 * smoothstep(0.03, 0.0, abs(r - 1.98))) * p.ring.w;
			float in_shade = smoothstep(1.02, 0.94, length(on - sun.xyz * dot(on, sun.xyz)) / p.size) * step(dot(on, sun.xyz), 0.0);
			a *= t > front ? 1.0 - shell : 1.0;
			vec3 c = p.ring.rgb * (0.62 + 0.6 * grain) * (1.0 - 0.85 * in_shade);
			sum = vec4(c * a + sum.rgb * (1.0 - a), a + sum.a * (1.0 - a));
		}
	}
	return sum;
}
// A stone that burns up: a head and the thread behind it. Each slot has one every few seconds.
vec3 meteors(vec3 dir, float many)
{
	vec3 c = vec3(0.0);
	for (int k = 0; k < 6; k++)
	{
		if (float(k) >= many) break;
		float every = 3.1 + 1.37 * float(k), t = more.x / every + float(k) * 0.37, own = floor(t), f = fract(t) * every;
		vec3 h = rand3(uvec3(k + 11, uint(own) + 17u, 360u)), g = rand3(uvec3(k + 11, uint(own) + 17u, 361u));
		float last = mix(0.55, 1.15, g.x);
		if (f > last + 0.5) continue;
		float turn = 6.2832 * h.x, up = mix(0.42, 1.10, h.y);
		vec3 from = vec3(cos(turn) * cos(up), sin(up), sin(turn) * cos(up)), way = normalize(cross(from, normalize(vec3(0.34, 0.85, 0.40) + 0.5 * (g - 0.5))));
		float along = atan(dot(dir, way), dot(dir, from)), across = abs(dot(dir, cross(from, way))), head = f / last * mix(0.35, 0.75, h.z), tail = mix(0.10, 0.26, g.y);
		float behind = (head - along) / tail, fade = smoothstep(0.0, 0.12, f) * smoothstep(last + 0.5, last * 0.75, f);
		if (behind < -0.05 || behind > 1.0) continue;
		float thread = exp(-across * mix(1500.0, 3800.0, clamp(behind, 0.0, 1.0))) * pow(1.0 - clamp(behind, 0.0, 1.0), 2.2) * step(0.0, behind);
		float ball = exp(-length(vec2(along - head, across)) * 850.0);
		c += fade * (thread * mix(vec3(1.0, 0.94, 0.80), vec3(1.0, 0.45, 0.16), clamp(behind * 1.6, 0.0, 1.0)) * 1.1 + ball * vec3(1.0, 0.97, 0.90) * 1.4);
	}
	return c;
}
vec3 space_sun(vec3 dir, float size, vec3 tint)
{
	float d = acos(clamp(dot(dir, sun.xyz), -1.0, 1.0)), r = d / size;
	if (r > 26.0) return vec3(0.0);
	vec3 side = normalize(cross(sun.xyz, vec3(0.13, 1.0, 0.21))), top = cross(side, sun.xyz);
	vec2 on = vec2(dot(dir, side), dot(dir, top)) / max(d, 1e-5);
	float rays = noise3(vec3(on * 3.4, more.x * 0.11), 370) * 0.6 + noise3(vec3(on * 9.0, more.x * 0.17), 371) * 0.4; // the crown around it breathes
	vec3 c = tint * (0.34 * exp(-r * 0.28) + 0.75 * exp(-max(r - 1.0, 0.0) * mix(1.5, 0.45, rays)) );
	return c + (vec3(1.0, 0.985, 0.94) * 1.3 - c * 0.5) * smoothstep(1.04, 0.94, r);
}
// The belt of stones: violet and rose clouds, a great banded world with a ring, two others, the sun, stones that burn up.
vec3 belt_sky(vec3 dir, int octaves)
{
	bool fine = octaves > 3;
	float up = dir.y, time = more.x * 0.006;
	vec3 c = mix(mix(vec3(0.150, 0.078, 0.140), vec3(0.052, 0.034, 0.094), smoothstep(-0.05, 0.36, up)), vec3(0.013, 0.012, 0.036), smoothstep(0.30, 1.0, up));
	vec4 gas = nebula(dir, vec3(0.130, 0.150, 0.290), vec3(0.350, 0.190, 0.235), vec3(0.820, 0.620, 0.500), 0.50, fine, 380);
	if (fine)
		c += space_stars(dir, 0.35 + gas.a * 0.5) * (1.0 - 0.85 * gas.a) + meteors(dir, 4.0 + 2.0 * space.y);
	c += gas.rgb * 0.70;
	Planet p;
	p.at = vec3(0.8485, 0.5150, 0.1200), p.size = 0.172, p.axis = normalize(vec3(0.34, 0.86, 0.26));
	p.c[0] = vec3(0.925, 0.790, 0.655), p.c[1] = vec3(0.655, 0.330, 0.250), p.c[2] = vec3(0.940, 0.700, 0.500), p.c[3] = vec3(0.520, 0.225, 0.235), p.c[4] = vec3(0.880, 0.610, 0.500);
	p.belts = 6.0, p.turn = 0.021, p.ring = vec4(0.70, 0.54, 0.46, 0.62), p.seed = 1.3;
	vec4 one = planet(dir, p, vec3(0.95, 0.52, 0.46), fine);
	c = c * (1.0 - one.a) + one.rgb;
	p.at = normalize(vec3(-0.10, 0.62, 0.98)), p.size = 0.118, p.axis = normalize(vec3(-0.42, 0.84, 0.30));
	p.c[0] = vec3(0.760, 0.500, 0.390), p.c[1] = vec3(0.480, 0.260, 0.330), p.c[2] = vec3(0.905, 0.735, 0.590), p.c[3] = vec3(0.640, 0.370, 0.370), p.c[4] = vec3(0.900, 0.810, 0.700);
	p.belts = 5.0, p.turn = -0.017, p.ring = vec4(0.62, 0.52, 0.50, 0.50), p.seed = 4.7;
	one = planet(dir, p, vec3(0.85, 0.50, 0.55), fine);
	c = c * (1.0 - one.a) + one.rgb;
	p.at = normalize(vec3(0.62, 0.62, -0.78)), p.size = 0.055, p.axis = normalize(vec3(0.2, 0.95, -0.2));
	p.c[0] = vec3(0.225, 0.545, 0.720), p.c[1] = vec3(0.540, 0.845, 0.845), p.c[2] = vec3(0.130, 0.290, 0.550), p.c[3] = vec3(0.420, 0.720, 0.800), p.c[4] = vec3(0.300, 0.600, 0.760);
	p.belts = 4.0, p.turn = 0.03, p.ring = vec4(0.0), p.seed = 9.1;
	one = planet(dir, p, vec3(0.45, 0.85, 1.0), fine);
	c = c * (1.0 - one.a) + one.rgb;
	p.at = normalize(vec3(-0.92, 0.58, 0.40)), p.size = 0.082, p.axis = normalize(vec3(0.5, 0.80, -0.3));
	p.c[0] = vec3(0.560, 0.360, 0.560), p.c[1] = vec3(0.330, 0.200, 0.420), p.c[2] = vec3(0.780, 0.560, 0.680), p.c[3] = vec3(0.430, 0.270, 0.470), p.c[4] = vec3(0.880, 0.740, 0.780);
	p.belts = 5.0, p.turn = 0.024, p.seed = 14.6;
	one = planet(dir, p, vec3(0.80, 0.50, 0.90), fine);
	c = c * (1.0 - one.a) + one.rgb;
	return c + space_sun(dir, 0.030, vec3(1.0, 0.80, 0.60));
}
// The world of ice: a clear cold night with curtains of northern lights, a great blue world with a ring, two moons, the milky band.
vec3 curtains(vec3 dir, bool fine)
{
	vec3 sum = vec3(0.0);
	if (dir.y < 0.0)
		return sum;
	for (int k = 0; k < (fine ? (real.z > 0.5 ? 6 : 4) : 3); k++)
	{
		// Each one hangs along a line over the land, folded like cloth, and the folds walk.
		float turn = 0.55 + float(k) * 1.13, away = 2.1 + 0.85 * float(k % 4), time = more.x * (0.020 + 0.006 * float(k % 3)), side = k % 2 == 0 ? 1.0 : -1.0;
		vec2 along = vec2(cos(turn), sin(turn)), out_ = vec2(-along.y, along.x) * side;
		float to = dot(dir.xz, out_);
		if (to < 0.03)
			continue;
		float t = away / to, x = dot(dir.xz, along) * t, fold = 0.0;
		for (int j = 0; j < 2; j++)
		{
			fold = 0.95 * (noise2(vec2(x * 0.62 + time * 2.0, float(k) * 7.0 + time), 401u) - 0.5) + 0.34 * (noise2(vec2(x * 2.1 - time * 3.1, float(k) * 5.0), 402u) - 0.5);
			t = (away + fold) / to, x = dot(dir.xz, along) * t;
		}
		float y = dir.y * t, foot = 0.62 + 0.30 * noise2(vec2(x * 0.8 + time, float(k) + 40.0), 403u), h = y - foot;
		if (h < -0.12 || h > 5.0)
			continue;
		float rays = fine ? 0.55 * noise2(vec2(x * 13.0 + time * 9.0, float(k)), 404u) + 0.45 * noise2(vec2(x * 37.0 - time * 14.0, float(k) + 9.0), 405u) : 0.5;
		float tall = mix(0.55, 1.9, noise2(vec2(x * 1.7 - time * 1.4, float(k) + 20.0), 406u)), there = smoothstep(0.30, 0.68, noise2(vec2(x * 0.34 + time * 0.8, float(k) + 60.0), 407u)) * smoothstep(9.0, 4.5, abs(x));
		float light = smoothstep(-0.10, 0.05, h) * exp(-max(h, 0.0) / tall * 1.9) * (0.30 + 1.25 * rays * rays) * there;
		vec3 tint = mix(vec3(0.16, 1.0, 0.52), mix(vec3(0.12, 0.62, 0.95), vec3(0.62, 0.22, 0.95), smoothstep(0.5, 1.5, h)), smoothstep(0.10, 0.75, h));
		tint = mix(tint, vec3(1.0, 0.30, 0.55), 0.55 * exp(-abs(h + 0.03) * 22.0)); // the rose hem
		sum += tint * light * mix(0.62, 0.34, float(k) / 5.0);
	}
	return sum;
}
vec4 ice_roof(vec3 dir, bool fine);
vec3 ice_sky(vec3 dir, int octaves)
{
	bool fine = octaves > 3;
	float up = dir.y;
	vec3 c = mix(mix(vec3(0.150, 0.270, 0.360), vec3(0.030, 0.085, 0.170), smoothstep(-0.02, 0.26, up)), vec3(0.008, 0.020, 0.060), smoothstep(0.20, 0.95, up));
	vec3 pole = normalize(vec3(0.42, 0.30, 0.86));
	float band = dot(dir, pole), body = fbm3(dir * 3.1 + 4.0, fine ? 5 : 2, 411), much = exp(-band * band * 11.0) * smoothstep(0.30, 0.70, body);
	c += mix(vec3(0.12, 0.17, 0.32), vec3(0.42, 0.40, 0.46), smoothstep(0.45, 0.75, body)) * much * 0.55 * smoothstep(-0.02, 0.2, up);
	if (fine)
	{
		c *= 1.0 - 0.6 * exp(-band * band * 60.0) * smoothstep(0.46, 0.62, fbm3(dir * 7.0 + 9.0, 4, 418)); // the dark lane in it
		vec4 gas = nebula(dir, vec3(0.060, 0.190, 0.420), vec3(0.200, 0.330, 0.560), vec3(0.620, 0.780, 0.960), 0.35, fine, 412);
		c += (space_stars(dir, 0.25 + much) * (1.0 - 0.8 * gas.a) + gas.rgb * 0.62) * smoothstep(0.0, 0.22, up);
	}
	Planet p;
	p.at = normalize(vec3(-0.62, 0.40, 0.74)), p.size = 0.235, p.axis = normalize(vec3(-0.30, 0.90, -0.22));
	p.c[0] = vec3(0.300, 0.560, 0.780), p.c[1] = vec3(0.130, 0.300, 0.560), p.c[2] = vec3(0.640, 0.840, 0.920), p.c[3] = vec3(0.200, 0.430, 0.700), p.c[4] = vec3(0.480, 0.720, 0.860);
	p.belts = 4.0, p.turn = 0.012, p.ring = vec4(0.62, 0.76, 0.86, 0.50), p.seed = 3.1;
	vec4 one = planet(dir, p, vec3(0.45, 0.80, 1.0), fine);
	c = c * (1.0 - one.a) + one.rgb;
	p.at = normalize(vec3(0.80, 0.46, 0.30)), p.size = 0.050, p.axis = normalize(vec3(0.2, 0.9, 0.3));
	p.c[0] = vec3(0.720, 0.740, 0.780), p.c[1] = vec3(0.440, 0.470, 0.540), p.c[2] = vec3(0.860, 0.870, 0.890), p.c[3] = vec3(0.520, 0.540, 0.600), p.c[4] = vec3(0.780, 0.800, 0.840);
	p.belts = 1.4, p.turn = 0.008, p.ring = vec4(0.0), p.seed = 21.0;
	one = planet(dir, p, vec3(0.65, 0.78, 0.95), fine);
	c = c * (1.0 - one.a) + one.rgb;
	p.at = normalize(vec3(-0.12, 0.66, -0.76)), p.size = 0.030, p.seed = 33.0;
	one = planet(dir, p, vec3(0.55, 0.85, 1.0), fine);
	c = c * (1.0 - one.a) + one.rgb;
	c += curtains(dir, fine) * (0.55 + 0.25 * sin(more.x * 0.13)) ;
	c += space_sun(dir, 0.020, vec3(0.62, 0.82, 1.0)) * smoothstep(-0.06, 0.02, up);
	if (space.y > 0.004)
	{
		vec4 roof = ice_roof(dir, fine);
		c = mix(c, roof.rgb + c * 0.10, roof.a * min(space.y * 1.25, 1.0) * 0.96);
	}
	// The breath of ice that lies on the land.
	return mix(c, vec3(0.250, 0.400, 0.500), 0.75 * smoothstep(0.075, -0.03, up + 0.02 * (fine ? noise3(dir * 6.0 + more.x * 0.01, 430) : 0.5)));
}
// The great star, near enough to see its skin boil. It turns. Fine threads of gas lie over it, bright fields with dark spots in them, long dark clouds that hang over the skin;
// to the edge one looks into its cooler, higher layers. Arches of fire stand on the rim, now and then one of them tears and flies away. Streams of light far out.
vec3 star_heat(float t)
{
	vec3 c = mix(vec3(0.36, 0.035, 0.004), vec3(0.86, 0.17, 0.018), smoothstep(0.0, 0.25, t));
	c = mix(c, vec3(1.02, 0.42, 0.055), smoothstep(0.22, 0.48, t));
	c = mix(c, vec3(1.08, 0.74, 0.25), smoothstep(0.46, 0.72, t));
	return mix(c, vec3(1.30, 1.18, 0.88), smoothstep(0.70, 1.0, t));
}
vec3 great_star(vec3 c, vec3 dir, float d, bool fine)
{
	const float size = 0.165;
	float r = d / size, t = more.x;
	if (r > 13.0)
		return c;
	vec3 side = normalize(cross(sun.xyz, vec3(0.13, 1.0, 0.21))), top = cross(side, sun.xyz);
	vec2 on = vec2(dot(dir, side), dot(dir, top)) / size, to = on / max(length(on), 1e-3);
	float out_ = max(r - 1.0, 0.0), flick = 0.5, fan = 0.5;
	if (fine) // streams that lean and part as they go out
	{
		float bend = 0.26 * out_ * (noise3(vec3(to * 2.0, t * 0.03), 439) - 0.5);
		vec2 way = mat2(cos(bend), sin(bend), -sin(bend), cos(bend)) * to;
		fan = noise3(vec3(way * 2.6, t * 0.04 - out_ * 0.25), 440);
		flick = fan * 0.42 + noise3(vec3(way * 8.0, t * 0.08 - out_ * 0.6), 441) * 0.34 + noise3(vec3(way * 23.0, t * 0.14 - out_ * 1.2), 442) * 0.24;
	}
	float ray = smoothstep(0.30, 0.74, flick);
	c += vec3(1.0, 0.52, 0.19) * (0.62 * exp(-out_ * mix(6.5, 1.15, ray)) + 0.24 * exp(-out_ * 0.60)) + vec3(1.0, 0.72, 0.42) * (0.62 * exp(-out_ * 22.0) + 0.24 * exp(-out_ * mix(4.5, 2.2, fan)));
	if (fine && r > 0.92 && r < 2.0)
		for (int k = 0; k < 9; k++) // the arches
		{
			vec3 h = rand3(uvec3(k + 3, 7, 443u)), g = rand3(uvec3(k + 3, 8, 444u));
			float life = fract(t / mix(16.0, 34.0, g.y) + h.z), a = 6.2832 * (float(k) + 0.6 * h.x) / 9.0 + t * 0.004, wide = mix(0.075, 0.260, h.y * h.y) * (0.45 + 0.75 * smoothstep(0.0, 0.55, life));
			float torn = smoothstep(0.70, 1.0, life) * step(0.55, g.x), lift = torn * torn * 0.55, fade = smoothstep(0.0, 0.10, life) * smoothstep(1.0, 0.82, life);
			vec2 foot = vec2(cos(a), sin(a)), q = on - foot * (0.985 + lift);
			float high = dot(q, foot) / mix(1.0, 1.75, g.z), flat_ = dot(q, vec2(-foot.y, foot.x)), ring = length(vec2(flat_, high));
			if (ring > wide * 1.7)
				continue;
			float ang = atan(high, flat_), wave = 0.16 * wide * (noise2(vec2(ang * 4.0 + t * 0.35, float(k)), 446u) - 0.5) + 0.07 * wide * (noise2(vec2(ang * 17.0 - t * 0.8, float(k)), 447u) - 0.5);
			float flows = 0.55 + 0.75 * noise2(vec2(ang * 9.0 - t * 1.3, float(k) + 20.0), 448u);
			float glow_ = exp(-abs(ring - wide + wave) / wide * 13.0) * flows + 0.75 * exp(-abs(ring - wide * 0.80 - wave) / wide * 20.0) * flows + 0.30 * exp(-abs(ring - wide * 0.58 + wave) / wide * 20.0);
			c += vec3(1.0, 0.25, 0.045) * 1.35 * glow_ * fade * smoothstep(-0.02, 0.03, high + lift) * smoothstep(0.985, 1.01, r);
		}
	if (r < 1.03)
	{
		float z = sqrt(max(1.0 - r * r, 0.0)), turn = t * 0.035;
		vec3 q = vec3(on, z);
		q.xz = mat2(cos(turn), sin(turn), -sin(turn), cos(turn)) * q.xz;
		float hot_ = 0.62;
		if (fine)
		{
			vec3 pull = vec3(noise3(q * 3.0 + t * 0.020, 445), noise3(q * 3.0 + 9.0 - t * 0.017, 446), noise3(q * 3.0 + 21.0, 447)) - 0.5, w = q + pull * 0.34;
			float net = 0.0, part = 0.5;
			vec3 p = w * 13.0 + vec3(0.0, t * 0.06, 0.0);
			for (int k = 0; k < 5; k++) // bright threads between cells that rise and sink
				net += part * (1.0 - abs(2.0 * noise3(p, 449 + k) - 1.0)), p = p.zxy * 2.07 + vec3(3.1, t * 0.09, 1.7), part *= 0.55;
			float field = fbm3(w * 3.3 + vec3(5.0, t * 0.004, 0.0), 3, 456) * smoothstep(0.95, 0.40, abs(q.y)), busy = smoothstep(0.50, 0.70, field);
			float dark = smoothstep(0.700, 0.735, field + 0.06 * (noise3(w * 26.0, 458) - 0.5)), core = smoothstep(0.735, 0.765, field);
			float cloud_ = smoothstep(0.030, 0.008, abs(noise3(w * vec3(2.4, 4.2, 2.4) + 30.0, 459) - 0.5)) * smoothstep(0.52, 0.66, noise3(w * 1.9 + 14.0, 460));
			hot_ = 0.16 + 0.66 * net + 0.30 * busy * (0.35 + 0.9 * net) - 0.34 * dark - 0.34 * core - 0.22 * cloud_ * (1.0 - busy);
		}
		hot_ = hot_ * mix(0.62, 1.0, z) - 0.05 * (1.0 - z) + 0.14 * z;
		vec3 skin = star_heat(clamp(hot_, 0.0, 1.0));
		skin += vec3(1.0, 0.42, 0.10) * 0.55 * pow(1.0 - z, 5.0); // the thin shining layer over the skin
		c = mix(c, skin, smoothstep(1.010, 0.992, r));
	}
	return c;
}
// The mouths of the volcanoes of the temple, as in mundo.py: place, how wide; and the whirls of fire that walk over its plains when the storm of fire has come.
const vec4 VOLCANO[7] = vec4[7](vec4(2150.0, 392.0, 401.0, 109.0), vec4(-329.0, 322.0, 2024.0, 62.0), vec4(-7457.0, 550.0, -2512.0, 95.0), vec4(3559.0, 460.0, -4456.0, 80.0), vec4(-1773.0, 510.0, -8218.0, 90.0), vec4(3073.0, 292.0, -838.0, 58.0), vec4(-598.0, 490.0, 7086.0, 85.0));
const vec3 WHIRL[9] = vec3[9](vec3(127.0, 4.0, -688.0), vec3(-1301.0, 29.0, 854.0), vec3(-4997.0, -73.0, 1856.0), vec3(1411.0, -41.0, 32.0), vec3(2155.0, -31.0, -1528.0), vec3(-3587.0, -2.0, 1124.0), vec3(-4313.0, -42.0, 2480.0), vec3(1675.0, -30.0, 1040.0), vec3(2407.0, -30.0, -2500.0));
float storm_flash(out vec3 at);
vec3 lava_glow(float t) { return mix(mix(vec3(0.50, 0.045, 0.004), vec3(1.05, 0.33, 0.035), smoothstep(0.0, 0.45, t)), vec3(1.25, 0.92, 0.42), smoothstep(0.45, 1.0, t)); }
// far: how far one sees along this way; storm: how hard the fire blows. light: what is added, stays: how much of what lies behind is still seen.
void temple_fires(vec3 from, vec3 dir, float far, float storm, inout vec3 light, inout float stays)
{
	float t = more.x, flat_ = max(dot(dir.xz, dir.xz), 1e-5);
	for (int k = 0; k < 7; k++)
	{
		vec3 at = VOLCANO[k].xyz;
		float wide = VOLCANO[k].w, own = float(k) * 7.3, away = dot(at.xz - from.xz, dir.xz) / flat_;
		if (away < 60.0)
			continue;
		vec3 p = from + dir * min(away, far);
		if (away > far + wide * 1.5)
			continue; // behind a mountain
		vec2 side = vec2(-dir.z, dir.x) / sqrt(flat_);
		p = from + dir * away;
		float h = p.y - at.y, x = dot(p.xz - at.xz, side), high = wide * 13.0;
		if (h < -wide * 0.5 || h > high || abs(x) > wide * 9.0)
			continue;
		float main_ = k == 0 ? 0.45 : 1.0, beat = 0.70 + 0.30 * sin(t * (0.9 + 0.13 * float(k)) + own) * sin(t * 0.37 + own * 2.0);
		// The smoke that rises, rolls, and is blown aside high up; from below the lava lights it.
		float lean = 0.0014 * h * h / wide * 0.55 * (wind.x * side.x + wind.z * side.y > 0.0 ? 1.0 : -1.0), body = wide * (0.62 + 0.0) + h * 0.27, u = (x - lean * wide * 0.35) / body;
		if (abs(u) < 1.35)
		{
			vec3 q = vec3(u * 1.7, h / wide * 0.62 - t * 0.115, own);
			float roll = noise3(q * 1.3, 470) * 0.52 + noise3(q * 3.1 + vec3(0.0, -t * 0.05, 0.0), 471) * 0.30 + noise3(q * 7.4 + vec3(t * 0.04, -t * 0.11, 0.0), 472) * 0.18;
			float thick = smoothstep(1.12, 0.35, abs(u) + 0.85 * (0.52 - roll)) * smoothstep(high, high * 0.45, h) * smoothstep(-wide * 0.3, wide * 0.5, h) * (k == 0 ? 0.35 : 0.93);
			float below = exp(-max(h, 0.0) / (wide * 2.3)), rim = smoothstep(0.15, 0.95, u * sign(dot(side, sun.xz)));
			vec3 smoke = vec3(0.085, 0.052, 0.062) + vec3(0.21, 0.120, 0.085) * roll + vec3(1.0, 0.30, 0.05) * below * (0.30 + 1.1 * smoothstep(0.40, 0.70, roll)) * (0.8 + 0.5 * beat) + vec3(0.66, 0.30, 0.13) * rim * smoothstep(0.35, 0.65, roll) * 0.75;
			float spark = exp(-fract(t * 0.21 + own) * 26.0) + 0.7 * exp(-abs(fract(t * 0.21 + own) - 0.045) * 90.0); // lightning in the ash
			smoke += vec3(0.95, 0.75, 1.0) * spark * step(0.45, rand1(uvec3(k, uint(floor(t * 0.21 + own)), 473u))) * smoothstep(0.45, 0.75, noise3(q * 2.2 + 40.0, 474)) * 0.9;
			light = mix(light, smoke, thick), stays *= 1.0 - thick;
		}
		// The fountain: lumps of lava thrown up, falling back, each with a tail.
		if (h < wide * 4.2 && abs(x) < wide * 3.0)
		{
			vec3 hot_ = vec3(0.0);
			for (int j = 0; j < 16; j++)
			{
				float every = mix(3.2, 5.4, rand1(uvec3(k, j, 475u))), m = t / every + rand1(uvec3(k, j, 476u)), f = fract(m) * every;
				vec3 g = rand3(uvec3(k * 32 + j, uint(floor(m)), 477u));
				float up = wide * mix(1.05, 2.15, g.x) * main_, go = wide * (g.y - 0.5) * 0.85 * main_, fall = up / (every * 0.5);
				vec2 b = vec2(go * f, up * f - 0.5 * fall * f * f), v = vec2(go, up - fall * f), s = vec2(x, h) - b;
				float along = dot(s, v) / max(dot(v, v), 1.0), tail = clamp(-along / 0.32, 0.0, 1.0), off = length(s + v * min(-along, 0.32) * step(along, 0.0)), size_ = wide * mix(0.035, 0.085, g.z) * (1.0 - 0.7 * tail);
				hot_ += lava_glow(1.0 - 0.75 * tail) * exp(-off * off / (size_ * size_)) * (1.0 - tail) * 1.5;
			}
			float base = wide * 0.85 * main_, jet = smoothstep(1.0, 0.1, abs(x) / (base * 0.55 + h * 0.12)) * smoothstep(wide * 2.6 * main_, 0.0, h) * smoothstep(-wide * 0.2, 0.0, h);
			if (jet > 0.0)
				hot_ += lava_glow(0.35 + 0.65 * jet) * jet * smoothstep(0.38, 0.72, noise3(vec3(x / wide * 5.0, h / wide * 2.2 - t * 2.4, own), 478) + 0.22 * beat) * 1.25;
			hot_ += vec3(1.0, 0.30, 0.05) * 0.42 * beat * exp(-length(vec2(x, h * 1.3)) / (wide * 0.95));
			light += hot_, stays *= 1.0 - min(0.8, max(hot_.r, 0.0) * 0.7);
		}
	}
	if (storm > 0.01)
		for (int k = 0; k < 9; k++) // whirls of fire: a thin column that bends and spins
		{
			vec3 at = WHIRL[k] + vec3(sin(t * 0.11 + float(k)) * 60.0, 0.0, cos(t * 0.09 + float(k) * 2.0) * 60.0);
			float away = dot(at.xz - from.xz, dir.xz) / flat_;
			if (away < 30.0 || away > far + 25.0 || away > 4200.0)
				continue;
			vec3 p = from + dir * away;
			vec2 side = vec2(-dir.z, dir.x) / sqrt(flat_);
			float high = 150.0 + 60.0 * sin(float(k) * 2.4), h = p.y - at.y, x = dot(p.xz - at.xz, side);
			if (h < -10.0 || h > high || abs(x) > 70.0)
				continue;
			float y = h / high;
			x -= 13.0 * sin(h * 0.030 - t * 1.1 + float(k)) * y + 5.0 * sin(h * 0.075 - t * 2.3);
			float R = mix(8.0, 21.0, y * y) + 13.0 * exp(-h * 0.10), u = x / R;
			if (abs(u) > 1.5)
				continue;
			float ang = asin(clamp(u, -1.0, 1.0)), n = noise2(vec2(ang * 1.5 - t * 5.0 + h * 0.055, h * 0.050 - t * 1.6), 480u) * 0.6 + noise2(vec2(ang * 4.0 - t * 8.0 + h * 0.11, h * 0.16 - t * 3.6), 481u) * 0.4;
			float body = smoothstep(1.30, 0.45, abs(u) + 0.9 * (0.5 - n)) * smoothstep(1.0, 0.72, y + 0.3 * (n - 0.5)) * storm, core = smoothstep(0.42, 0.74, n) * (1.0 - 0.55 * y);
			light = mix(light, lava_glow(0.18 + 0.95 * core) * (0.55 + 0.75 * core) + vec3(0.05, 0.02, 0.02), body * 0.88), stays *= 1.0 - body * 0.88;
			light += vec3(1.0, 0.32, 0.06) * 0.22 * storm * exp(-abs(u) * 1.2) * smoothstep(1.0, 0.3, y);
		}
}
// What the storm of fire makes of the sky: a roof of ash that rolls, lit from below, with fire that breaks through; burning lumps come out of it.
vec4 fire_roof(vec3 dir, bool fine)
{
	float up = dir.y, t = more.x;
	if (up < -0.02)
		return vec4(0.0);
	vec2 q = dir.xz / (up + 0.13) * 0.62 + vec2(t * 0.021, t * 0.012);
	float a = clouds(q, fine ? 5 : 3), b = fine ? clouds(q * 1.9 + a * 1.5 - vec2(t * 0.035, 0.0), 4) : 0.45, body = smoothstep(0.30, 0.62, a) * smoothstep(-0.02, 0.10, up);
	float seam = smoothstep(0.50, 0.68, b) * smoothstep(0.78, 0.45, a), pulse = 0.65 + 0.35 * sin(t * 0.8 + a * 14.0);
	vec3 c = mix(vec3(0.180, 0.090, 0.098), vec3(0.370, 0.155, 0.105), b) + vec3(0.62, 0.17, 0.035) * smoothstep(0.45, 0.02, up) * (0.25 + 0.75 * b) + lava_glow(0.30 + 0.5 * seam) * seam * pulse * 0.72;
	vec3 at; float bolt = storm_flash(at);
	if (bolt > 0.01)
		c += vec3(1.0, 0.62, 0.42) * bolt * exp(-dot(dir - at, dir - at) * 9.0) * smoothstep(0.30, 0.65, b) * 0.55;
	return vec4(c, body);
}
// What the storm of ice makes of the sky: a low deck of blue grey cloud that the gale drives, veils of ice that fall out of it far away, and a flash inside it now and then.
vec4 ice_roof(vec3 dir, bool fine)
{
	float up = dir.y, t = more.x;
	if (up < -0.05)
		return vec4(0.0);
	vec2 to = normalize(wind.xz + vec2(1e-3, 0.0)), q = dir.xz / (max(up, 0.0) + 0.12) * 0.58 - to * t * 0.034;
	float a = clouds(q, fine ? 5 : 3), b = fine ? clouds(q * 2.2 + a * 1.4 - to * t * 0.05, 4) : 0.45, body = smoothstep(0.20, 0.47, a + 0.16 * smoothstep(0.35, 0.0, up)) * smoothstep(-0.05, 0.05, up);
	vec3 c = mix(vec3(0.045, 0.080, 0.135), vec3(0.265, 0.370, 0.475), smoothstep(0.24, 0.66, b) * smoothstep(0.24, 0.66, a)) + vec3(0.150, 0.225, 0.275) * smoothstep(0.30, 0.0, up);
	if (up < 0.36)
	{
		vec2 h = normalize(dir.xz + vec2(1e-4, 0.0)) + to * up * 0.55; // they lean with the wind
		float v = noise3(vec3(h.x * 5.0, up * 1.1 - t * 0.16, h.y * 5.0), 490) * 0.62 + (fine ? noise3(vec3(h.x * 34.0, up * 2.6 - t * 0.85, h.y * 34.0), 491) : 0.5) * 0.38, veil = smoothstep(0.44, 0.74, v) * smoothstep(0.36, 0.08, up) * smoothstep(-0.05, 0.02, up);
		c = mix(c, vec3(0.450, 0.590, 0.700), veil * 0.62), body = max(body, veil * 0.80);
	}
	vec3 at; float bolt = storm_flash(at);
	if (bolt > 0.01)
		c += vec3(0.58, 0.74, 1.0) * bolt * exp(-dot(dir - at, dir - at) * 8.0) * smoothstep(0.26, 0.62, b) * 0.62;
	return vec4(c, body);
}
// The temple of the sun: its star fills a part of the sky, smoke of the volcanoes goes by lit from below, dark worlds pass before the light.
vec3 temple_sky(vec3 dir, int octaves)
{
	bool fine = octaves > 3;
	float up = dir.y, time = more.x * 0.010, d = acos(clamp(dot(dir, sun.xyz), -1.0, 1.0));
	// An evening that never ends: gold low in the sky and round the star, wine above it, then a deep violet night.
	float warm = exp(-d * 1.15);
	vec3 c = mix(mix(mix(vec3(0.430, 0.150, 0.130), vec3(0.900, 0.430, 0.130), warm), mix(vec3(0.165, 0.060, 0.170), vec3(0.430, 0.130, 0.120), warm), smoothstep(-0.02, 0.24, up)), vec3(0.120, 0.066, 0.190), smoothstep(0.14, 0.80, up));
	c += vec3(1.0, 0.50, 0.17) * 0.42 * exp(-d * 2.9);
	if (fine)
	{
		vec4 gas = nebula(dir, vec3(0.260, 0.050, 0.170), vec3(0.640, 0.200, 0.070), vec3(1.00, 0.560, 0.220), 0.55, fine, 435); // gas that the star has blown out
		c += (gas.rgb * 0.62 + space_stars(dir, 0.1) * smoothstep(0.20, 0.6, up) * (1.0 - 0.8 * exp(-d * 1.6)) * (1.0 - 0.8 * gas.a)) * smoothstep(0.02, 0.32, up);
	}
	Planet p;
	p.at = normalize(vec3(0.70, 0.44, 0.56)), p.size = 0.150, p.axis = normalize(vec3(0.40, 0.88, -0.24));
	p.c[0] = vec3(0.520, 0.260, 0.190), p.c[1] = vec3(0.200, 0.085, 0.120), p.c[2] = vec3(0.900, 0.560, 0.300), p.c[3] = vec3(0.330, 0.130, 0.150), p.c[4] = vec3(0.740, 0.400, 0.240);
	p.belts = 6.0, p.turn = 0.015, p.ring = vec4(0.84, 0.58, 0.38, 0.52), p.seed = 6.4;
	vec4 one = planet(dir, p, vec3(1.0, 0.56, 0.30), fine);
	c = c * (1.0 - one.a) + one.rgb;
	p.at = normalize(vec3(-0.86, 0.52, 0.10)), p.size = 0.045, p.ring = vec4(0.0), p.belts = 2.2, p.seed = 12.0;
	one = planet(dir, p, vec3(1.0, 0.46, 0.24), fine);
	c = c * (1.0 - one.a) + one.rgb;
	c = great_star(c, dir, d, fine);
	// Smoke.
	if (up > -0.05)
	{
		vec2 q = dir.xz / (up + 0.16);
		float a = fine ? clouds(q * 0.55 + vec2(time, time * 0.4), 5) : clouds(q * 0.55 + vec2(time, time * 0.4), 2), body = smoothstep(0.50, 0.80, a) * smoothstep(0.02, 0.14, up) * smoothstep(0.95, 0.40, up);
		vec3 smoke = mix(vec3(0.170, 0.084, 0.110), vec3(0.760, 0.310, 0.110), smoothstep(0.40, 0.02, up) * 0.45 * (0.35 + warm) + 0.40 * exp(-d * 2.0));
		c = mix(c, smoke, body * 0.80 * smoothstep(0.14, 0.34, d + 0.10));
	}
	if (space.y > 0.004)
	{
		vec4 roof = fire_roof(dir, fine);
		c = mix(c, roof.rgb + c * 0.10, roof.a * min(space.y * 1.25, 1.0) * 0.90 * smoothstep(0.16, 0.42, d + 0.24 * (1.0 - space.y))); // the star still burns through it
		if (fine) c += meteors(dir, 6.0) * vec3(1.35, 0.72, 0.34) * space.y * 1.2;
	}
	return mix(c, mix(vec3(0.330, 0.125, 0.110), vec3(0.720, 0.320, 0.100), warm), 0.8 * smoothstep(0.06, -0.04, up));
}
// The black hole. It stands at a true place of that map, so it grows as the road comes near; light goes round it as it really does (Schwarzschild), and its disc of
// fire turns, the inner part faster. Lengths in units of its own size; see luzcurva.py, which draws the pictures in the same way.
vec3 space_eye = vec3(0.0); // where one looks from
const vec3 hole_at = vec3(4085.43, -150.0, 1858.73);
const float disc_in = 3.05;
// From far away it looms larger than it is; where the road goes near it, it has its true size, so the road never enters it. (Its width on the sky still only grows as one comes near.)
float hole_far() { return smoothstep(950.0, 4200.0, length(hole_at - space_eye)); }
float hole_width(float away) { return mix(500.0, 880.0, away); }
float turn_noise(float a, float y, int many, int seed) // a: the way round, 0..1; joins with itself
{
	float x = a * float(many), fx = floor(x), fy = floor(y);
	vec2 f = vec2(x - fx, y - fy);
	f = f * f * (3.0 - 2.0 * f);
	int i = int(fx) % many, i1 = (i + 1) % many, j = int(fy) + 4096;
	i = i < 0 ? i + many : i, i1 = i1 < 0 ? i1 + many : i1;
	return mix(mix(rand1(uvec3(i, j, seed)), rand1(uvec3(i1, j, seed)), f.x), mix(rand1(uvec3(i, j + 1, seed)), rand1(uvec3(i1, j + 1, seed)), f.x), f.y);
}
float fire_threads(float a, float l, float r, float dot_, int seed) // threads of fire, long along the circle. l: 0 inside .. 1 outside; dot_: how much of l one dot of the screen covers
{
	float sum = 0.0, all = 0.0;
	for (int k = 0; k < 7; k++)
	{
		float many = k == 0 ? 7.0 : k == 1 ? 15.0 : k == 2 ? 34.0 : k == 3 ? 78.0 : k == 4 ? 170.0 : k == 5 ? 400.0 : 900.0;
		int along = k == 0 ? 3 : k == 1 ? 5 : k == 2 ? 8 : k == 3 ? 13 : k == 4 ? 24 : k == 5 ? 55 : 120;
		float part = (k == 0 ? 0.7 : k == 1 ? 0.8 : k == 2 ? 1.0 : k == 3 ? 0.9 : k == 4 ? 0.7 : k == 5 ? 0.5 : 0.38) * smoothstep(0.9, 0.35, dot_ * many);
		if (part <= 0.0)
			break;
		sum += part * (turn_noise(a, l * many, along, seed + k) - 0.5), all += part * part;
	}
	return all > 0.0 ? sum / sqrt(all) * 4.2 : 0.0;
}
vec3 hot(float t) // what glows: dark red, orange, white, a little blue
{
	vec3 c = mix(vec3(0.10, 0.004, 0.0), vec3(0.55, 0.05, 0.004), smoothstep(0.0, 0.18, t));
	c = mix(c, vec3(1.0, 0.22, 0.03), smoothstep(0.18, 0.38, t));
	c = mix(c, vec3(1.0, 0.50, 0.14), smoothstep(0.38, 0.60, t));
	c = mix(c, vec3(1.0, 0.78, 0.44), smoothstep(0.60, 0.85, t));
	c = mix(c, vec3(1.0, 0.95, 0.84), smoothstep(0.85, 1.15, t));
	return mix(c, vec3(0.78, 0.88, 1.0), smoothstep(1.15, 1.6, t));
}
// A galaxy that lies at a true place too: the road goes round it.
vec3 galaxy(vec3 dir, vec3 at, float size, vec3 n, vec3 cold, vec3 warm, float way, bool fine, int seed)
{
	float down = dot(dir, n), t = dot(at - space_eye, n) / (abs(down) < 0.004 ? 0.004 : down);
	vec3 to = at - space_eye;
	float near = length(cross(dir, to)) / size;
	vec3 c = vec3(0.0);
	if (dot(dir, to) > 0.0)
		c += warm * (0.9 * exp(-near * 22.0) + 0.16 * exp(-near * 6.0)) * smoothstep(0.0, 0.70, dot(dir, to) / length(to)); // the light of its heart, seen from every side
	if (t <= 0.0)
		return c;
	vec3 p = (space_eye + dir * t - at) / size, e1 = normalize(cross(n, vec3(0.31, 0.12, 0.94))), e2 = cross(n, e1);
	float r = length(p);
	if (r > 1.0)
		return c;
	float turned = more.x * 0.012 * way, a = atan(dot(p, e2), dot(p, e1)) + turned, lr = log(max(r, 0.012));
	vec3 q = vec3(cos(a), sin(a), 0.0) * r;
	float n1 = fbm3(q * 4.5, fine ? 4 : 2, seed), n2 = fine ? fbm3(q * 17.0 + 3.0, 5, seed + 9) : 0.5;
	float arm = 2.0 * a + 4.3 * way * lr + (n1 - 0.5) * 3.2, b = pow(0.5 + 0.5 * cos(arm), 3.0), b2 = pow(0.5 + 0.5 * cos(2.0 * arm + 1.3), 4.0);
	float dust = pow(0.5 + 0.5 * cos(arm - 1.15 * way), 6.0) * clamp((n2 - 0.36) * 4.0, 0.0, 1.0), fades = clamp((1.0 - r) * 2.0, 0.0, 1.0);
	float light = (b + 0.35 * b2 + 0.10) * (0.30 + 0.75 * pow(1.7 * n2, 2.2)) * exp(-2.3 * r) * fades * (1.0 - 0.8 * dust);
	vec3 tint = mix(cold, warm, clamp(1.15 * exp(-2.3 * r), 0.0, 1.0));
	if (fine)
	{
		float knots = clamp((fbm3(q * 48.0 + 7.0, 3, seed + 20) - 0.62) * 12.0, 0.0, 1.0) * b * fades;
		tint = mix(tint, vec3(1.0, 0.14, 0.36), 0.6 * knots), light += 0.10 * knots;
		vec2 grain = q.xy * 150.0;
		vec3 h = rand3(uvec3(ivec3(floor(grain), seed) + 4096));
		light += 0.55 * smoothstep(0.12, 0.60, t / size) * smoothstep(0.34, 0.08, length(fract(grain) - 0.3 - 0.4 * h.yz)) * step(0.80, h.x) * (0.15 + b) * fades;
	}
	float beside = smoothstep(0.02, 0.45, abs(dot(at - space_eye, n)) / size + 0.8 * smoothstep(1.0, 1.9, length(at - space_eye) / size)); // from inside, or right over it, it would fill the sky with one grey light: there it is only a breath
	light *= mix(0.16, 1.0, smoothstep(0.10, 1.20, t / size)) * mix(0.35, 1.0, beside);
	return c + tint * light * 2.6 * smoothstep(0.004, mix(0.42, 0.05, beside), abs(down));
}
vec3 deep_space(vec3 dir, bool fine) // light as it is, not yet for the screen
{
	const vec3 pole = vec3(0.3553, 0.5922, 0.7232), core = vec3(-0.8513, -0.0730, 0.5195);
	float b = dot(dir, pole) + 0.10 * (fbm3(dir * 1.7 + 3.0, fine ? 3 : 1, 460) - 0.5), near = exp(-2.4 * (1.0 - dot(dir, core)));
	float n1 = fbm3(dir * 3.2 + 5.0, fine ? 6 : 2, 463), n2 = fine ? fbm3(dir * 8.5 + 1.0, 5, 470) : 0.5;
	float wide = exp(-b * b / 0.0132) + 0.22 * exp(-b * b / 0.09), bulge = 0.95 * exp(-b * b / 0.0225) * exp(-16.0 * (1.0 - dot(dir, core)));
	float lane = clamp((n2 * 0.55 + n1 * 0.45 - 0.475) * 9.0, 0.0, 1.0) * exp(-(b + 0.012) * (b + 0.012) / 0.0072);
	float light = (wide * clamp((n1 - 0.30) * 2.1, 0.0, 1.0) * (0.30 + 1.1 * near) + bulge) * (1.0 - 0.90 * lane);
	vec3 c = mix(vec3(0.0150, 0.0125, 0.0400), vec3(0.0250, 0.0120, 0.0300), n1) + mix(vec3(0.30, 0.46, 1.0), vec3(1.0, 0.58, 0.30), clamp(0.75 * near + 0.6 * lane, 0.0, 1.0)) * pow(max(light, 0.0), 1.4) * 0.60;
	vec4 gas = nebula(dir, vec3(0.155, 0.215, 0.430), vec3(0.440, 0.205, 0.165), vec3(0.700, 0.780, 0.900), 0.34, fine, 480);
	c += gas.rgb * gas.rgb * 1.45 + gas.rgb * 0.060;
	if (fine)
	{
		vec3 s = space_stars(dir, 0.5 * wide);
		c += s * s * (1.0 - 0.6 * lane) * (1.0 - 0.8 * gas.a) * 1.3;
		Planet p;
		p.at = normalize(vec3(-0.52, 0.42, 0.62)), p.size = 0.115, p.axis = normalize(vec3(0.35, 0.86, 0.30));
		p.c[0] = vec3(0.300, 0.260, 0.340), p.c[1] = vec3(0.150, 0.120, 0.190), p.c[2] = vec3(0.520, 0.430, 0.440), p.c[3] = vec3(0.210, 0.170, 0.260), p.c[4] = vec3(0.420, 0.340, 0.380);
		p.belts = 5.0, p.turn = 0.02, p.ring = vec4(0.42, 0.36, 0.46, 0.45), p.seed = 8.2;
		vec4 one = planet(dir, p, vec3(0.62, 0.45, 0.90), true);
		c = c * (1.0 - one.a) + one.rgb * one.rgb * 0.8;
		p.at = normalize(vec3(0.30, 0.58, -0.80)), p.size = 0.040, p.ring = vec4(0.0), p.belts = 1.3, p.seed = 17.0;
		one = planet(dir, p, vec3(0.45, 0.60, 1.0), true);
		c = c * (1.0 - one.a) + one.rgb * one.rgb * 0.8;
	}
	return c;
}
vec3 hole_sky(vec3 dir, int octaves)
{
	bool fine = octaves > 3;
	float away_ = hole_far(), hole_size = hole_width(away_), disc_out = mix(8.6, 6.6, away_);
	vec3 to = (hole_at - space_eye) / hole_size;
	float ro = max(length(to), 1.35);
	vec3 h = to / length(to), e1 = -h, e2 = dir - dot(dir, h) * h, n = vec3(0.0, 1.0, 0.0);
	float s = length(e2), ca = dot(dir, h), pull = sqrt(1.0 - 1.0 / ro), b = ro * s / pull;
	e2 = s > 1e-5 ? e2 / s : normalize(cross(h, vec3(0.0, 0.0, 1.0)));
	vec3 c = vec3(0.0), away = dir;
	float open = 1.0;
	if (b < 12.0 && (ca > 0.0 || ro < 12.0))
	{
		// The way of the light in the plane through the eye and the hole: u = 1 / r against the angle.
		float first = mod(atan(-dot(e1, n), dot(e2, n)), 3.14159265), u = 1.0 / ro, v = u * ca / max(s, 1e-5) * pull, angle = 0.0, next = first;
		float stride = fine ? 0.085 : 0.20;
		int many = fine ? 96 : 36;
		bool dark = true;
		for (int k = 0; k < many; k++)
		{
			float g = stride * mix(1.0, 0.35, smoothstep(0.5, 0.95, u)), u0 = u, v0 = v; // smaller steps where all is fast
			g = min(g, 0.5 / max(abs(v), 0.5));
			float a1 = -u + 1.5 * u * u, uh = u + 0.5 * g * v, vh = v + 0.5 * g * a1, a2 = -uh + 1.5 * uh * uh, um = u + 0.5 * g * vh, vm = v + 0.5 * g * a2, a3 = -um + 1.5 * um * um;
			float ue = u + g * vm, ve = v + g * a3, a4 = -ue + 1.5 * ue * ue;
			u += g / 6.0 * (v + 2.0 * vh + 2.0 * vm + ve), v += g / 6.0 * (a1 + 2.0 * a2 + 2.0 * a3 + a4);
			while (next <= angle + g && open > 0.02)
			{
				// It goes through the plane of the disc here.
				float f = (next - angle) / g, f2 = f * f, f3 = f2 * f, uc = u0 * (2.0 * f3 - 3.0 * f2 + 1.0) + g * v0 * (f3 - 2.0 * f2 + f) + u * (3.0 * f2 - 2.0 * f3) + g * v * (f3 - f2);
				float r = 1.0 / max(uc, 1e-4);
				if (uc > 0.0 && r > disc_in && r < disc_out)
				{
					float vc = mix(v0, v, f), dr = -vc * r * r, lr = log(r / disc_in) / log(disc_out / disc_in);
					vec3 out_ = cos(next) * e1 + sin(next) * e2, on = -sin(next) * e1 + cos(next) * e2, goes = normalize(dr * out_ + r * on), way = cross(n, out_);
					float fast = sqrt(0.5 / max(r - 1.0, 0.6)), shift = sqrt(1.0 - fast * fast) / (1.0 + fast * dot(goes, way)), red = shift * sqrt(max(1.0 - 1.0 / r, 0.01));
					// The fire turns, faster inside. Two pictures of it take turns, so that it never winds up.
					float a = atan(out_.z, out_.x), spin = more.x * 0.060, foot = (fine ? 1.0 : 6.0) * size.w * 1.1 * length(space_eye - hole_at - out_ * r * hole_size) / hole_size / max(abs(dir.y), 0.03) / r / 1.0366, threads = 0.0, weigh = 0.0;
					foot = min(foot, 0.2);
					for (int j = 0; j < (fine ? 2 : 1); j++)
					{
						float since = fract(spin + 0.5 * float(j)), w = 1.0 - abs(2.0 * since - 1.0), a_ = (a + (since - 0.5) * 42.0 / pow(r, 1.5) + more.x * 0.02 - 7.5 * lr) / 6.2831853 + 0.37 * float(j); // the way it goes is the way its light is brighter
						w = fine ? sqrt(w) : 1.0, threads += w * fire_threads(a_ - floor(a_), lr + (since - 0.5) * 0.11, r, foot, 500 + 20 * j), weigh += w * w; // and all of it sinks slowly inwards
					}
					threads /= sqrt(max(weigh, 1e-3));
					float many_ = clamp(0.62 + 0.42 * threads, 0.02, 1.6), rim = clamp((r - disc_in) / 0.45, 0.0, 1.0) * pow(clamp((1.0 - lr) * 2.6, 0.0, 1.0), 1.3);
					float heat = pow(r / disc_in, -0.80) * red * 1.18, glow = pow(max(heat, 0.0), 2.2) * pow(max(red, 0.05), 0.05) * pow(many_, 1.7) * rim * 1.28, hides = clamp(many_ * rim * 1.25 * (1.0 - 0.45 * lr), 0.0, 1.0);
					float burst = 0.0; // now and then a part of it flares up and is carried round, with a tail behind it
					for (int j = 0; fine && j < 3; j++)
					{
						float lasts = 7.0 + 2.3 * float(j), turn = more.x / lasts + 0.37 * float(j), own = floor(turn), f = turn - own; vec3 q = rand3(uvec3(j + 61, uint(own) + 9u, 371u));
						float r0 = mix(3.5, 5.6, q.x), da = mod(a - 6.2832 * q.y + 2.52 / pow(r0, 1.5) * f * lasts + 3.14159, 6.28318) - 3.14159, dr_ = r - r0 - 0.16 * max(da, 0.0);
						burst += exp(-dr_ * dr_ * 9.0) * (da > 0.0 ? exp(-da * 2.3) : exp(-da * da * 50.0)) * smoothstep(0.0, 0.16, f) * smoothstep(1.0, 0.45, f);
					}
					glow *= 1.0 + 2.6 * burst, heat += 0.22 * burst;
					c += hot(heat * (0.82 + 0.16 * clamp(threads, -1.5, 1.5))) * glow * open, open *= 1.0 - hides;
				}
				if (uc > 0.0 && r > disc_out * 0.72 && r < 19.0)
				{
					// What it tears from the stars around: two long streams of glowing gas that wind in, faster the nearer they are, and feed the ring.
					vec3 out_ = cos(next) * e1 + sin(next) * e2; float a = atan(out_.z, out_.x), l = log(r / disc_out), into = smoothstep(disc_out * 0.72, disc_out * 1.05, r) * smoothstep(19.0, 9.5, r);
					for (int j = 0; j < 2; j++)
					{
						float da = mod(a + more.x * 0.030 - 2.35 * l - 3.14159 * float(j) * 0.86 + 3.14159, 6.28318) - 3.14159, wide = 0.34 + 0.055 * r, off = da * r * 0.42 / wide;
						if (abs(off) > 2.6) continue;
						float run = l * 7.0 + more.x * 0.42, n = fine ? fbm3(vec3(run, off * 1.4, float(j) * 9.0), 4, 540) : 0.5, lit = exp(-off * off * 1.3) * into * smoothstep(0.30, 0.72, n + 0.16 * exp(-off * off * 4.0));
						c += mix(vec3(0.85, 0.16, 0.06), vec3(1.0, 0.62, 0.30), lit * lit) * lit * open * mix(0.85, 0.30, smoothstep(8.0, 18.0, r)), open *= 1.0 - 0.45 * lit;
					}
				}
				next += 3.14159265;
			}
			angle += g;
			if (u <= 0.0)
			{
				float end = angle - g + g * u0 / max(u0 - u, 1e-6);
				away = cos(end) * e1 + sin(end) * e2, dark = false;
				break;
			}
			if (u >= 1.0)
				break;
		}
		if (dark) open = 0.0;
	}
	if (b >= 10.0)
	{
		// Far from it the light is only turned a little.
		float turn = (1.0 / b + 0.74 / (b * b)) * (1.0 + ca);
		vec3 bent = normalize(dir + h * turn);
		away = b < 12.0 && open > 0.0 ? normalize(mix(away, bent, smoothstep(10.0, 12.0, b))) : bent;
	}
	if (open > 0.01)
		c += deep_space(away, fine) * open;
	c += vec3(1.0, 0.46, 0.17) * 0.055 * exp(-max(b - 3.0, 0.0) * 0.42) * smoothstep(0.0, 0.75, ca) * smoothstep(0.0, 0.3, open); // the breath of its fire in the dust around
	// Two thin jets leave its poles.
	vec3 side = cross(dir, n);
	float apart = length(side), t = dot(cross(hole_at - space_eye, n), side) / max(apart * apart, 1e-5), along = dot(space_eye + dir * t - hole_at, n);
	if (t > 0.0 && abs(along) > hole_size)
	{
		float d = abs(dot(hole_at - space_eye, side)) / max(apart, 1e-4), l = abs(along) / hole_size, w = hole_size * (0.030 + 0.012 * l), pulse = fine ? 0.65 + 0.7 * noise2(vec2(l * 3.0 - more.x * 2.2, 3.0), 455u) : 1.0;
		c += (vec3(0.42, 0.62, 1.0) * exp(-d * d / (w * w)) * 1.3 + vec3(0.20, 0.26, 0.80) * exp(-d / w * 0.7) * 0.22) * exp(-(l - 1.0) * 0.20) * smoothstep(1.0, 1.5, l) * pulse;
	}
	c += galaxy(dir, vec3(7333.0, 260.0, 7172.0), 1150.0, normalize(vec3(0.24, 0.93, -0.28)), vec3(0.36, 0.52, 1.0), vec3(1.0, 0.72, 0.42), 1.0, fine, 520);
	c += galaxy(dir, vec3(9463.0, 300.0, 2668.0), 1000.0, normalize(vec3(-0.30, 0.90, 0.31)), vec3(0.72, 0.34, 1.0), vec3(1.0, 0.58, 0.60), -1.0, fine, 560);
	// From light to the screen: what is very bright goes white softly and keeps its colour.
	vec3 x = c * 1.12;
	float peak = max(x.r, max(x.g, x.b)), p2 = peak * 0.62;
	vec3 o1 = clamp(x * (2.51 * x + 0.03) / (x * (2.43 * x + 0.59) + 0.14), 0.0, 1.0), o2 = x / max(peak, 1e-6) * clamp(p2 * (2.51 * p2 + 0.03) / (p2 * (2.43 * p2 + 0.59) + 0.14), 0.0, 1.0);
	return pow(mix(o1, o2, 0.5), vec3(1.0 / 2.2));
}
// The storm of the sun: shells of light that leave it one after another, and curtains in the colours of the place.
vec3 storm_sky(vec3 dir, int place, bool fine)
{
	vec3 tint = place == 2 ? vec3(0.34, 0.74, 1.0) : place == 3 ? vec3(1.0, 0.50, 0.14) : place == 4 ? vec3(1.0, 0.72, 0.42) : vec3(0.86, 0.44, 0.96), other = place == 2 ? vec3(0.40, 1.0, 0.70) : place == 3 ? vec3(1.0, 0.24, 0.20) : place == 4 ? vec3(0.50, 0.46, 1.0) : vec3(1.0, 0.62, 0.36);
	float d = acos(clamp(dot(dir, sun.xyz), -1.0, 1.0)), t = more.x, waves = 0.0, rough = fine ? noise3(dir * 5.0 + vec3(0.0, t * 0.05, 0.0), 431) : 0.5;
	for (int k = 0; k < 3; k++)
	{
		float f = fract(t / 8.5 + float(k) / 3.0), r = 0.05 + f * 2.5, off = d - r + (rough - 0.5) * 0.30;
		waves += exp(-abs(off) * (off > 0.0 ? 26.0 : 5.5)) * (1.0 - f) * (1.0 - f) * smoothstep(0.0, 0.06, f);
	}
	vec3 cloth = curtains(dir, fine);
	float light = dot(cloth, vec3(0.3, 0.5, 0.2)), much = 0.75 + 0.25 * sin(t * 0.7);
	vec3 c = tint * waves * (0.30 + 0.35 * rough) + mix(tint, other, smoothstep(0.25, 0.75, noise3(dir * 2.0 + t * 0.03, 432))) * light * 1.15 * much;
	return c * smoothstep(-0.12, 0.06, dir.y);
}
// The clouds of gas round the hole charge up: light runs through them, and now and then a thread of it is seen.
vec3 gas_lightning(vec3 dir)
{
	vec3 c = vec3(0.0);
	for (int k = 0; k < 3; k++)
	{
		float every = 2.7 + 1.9 * float(k), t = more.x / every + float(k) * 0.41, own = floor(t), f = fract(t) * every;
		vec3 h = rand3(uvec3(k + 21, uint(own) + 5u, 364u)), at = normalize(vec3(cos(6.2832 * h.x), mix(0.05, 0.75, h.y), sin(6.2832 * h.x)));
		float beat = exp(-f * 6.0) + 0.8 * exp(-abs(f - 0.16) * 34.0) + 0.5 * exp(-abs(f - 0.34) * 26.0), d = length(dir - at);
		if (beat < 0.01 || d > 0.62) continue;
		float cloud = noise3(dir * 6.0 + own, 433) * 0.6 + noise3(dir * 15.0 - own, 434) * 0.4;
		c += vec3(0.62, 0.56, 1.0) * beat * exp(-d * d * 13.0) * smoothstep(0.30, 0.72, cloud) * 0.85;
		vec3 side = normalize(cross(at, vec3(0.2, 1.0, 0.1) + h - 0.5)), along = cross(at, side);
		float x = dot(dir - at, along), y = dot(dir - at, side) + 0.09 * (noise2(vec2(x * 16.0, own), 435u) - 0.5) + 0.035 * (noise2(vec2(x * 60.0, own), 436u) - 0.5);
		c += vec3(0.90, 0.88, 1.0) * beat * exp(-abs(y) * 420.0) * smoothstep(0.24, 0.10, abs(x)) * 1.3;
	}
	return c;
}
vec3 space_sky(vec3 dir, int octaves)
{
	int place = int(space.x + 0.5);
	vec3 c = vec3(0.0);
	if (place == 3) c = temple_sky(dir, octaves);
	if (place == 2) c = ice_sky(dir, octaves);
	if (place == 4) c = hole_sky(dir, octaves);
	if (place < 2) c = belt_sky(dir, octaves);
	if (place < 2 && space.y > 0.004)
	{
		// The wall of sand that the gale carries: thick at the horizon, torn higher up, and the stars through its holes.
		vec3 q = dir * vec3(3.2, 7.0, 3.2) + vec3(wind.x, 0.0, wind.z) * more.x * 0.006; float n = noise3(q, 441); if (octaves > 3) n = n * 0.64 + noise3(q * 2.7 + 5.0, 442) * 0.36;
		// Great billows that roll along in it, lit on top and dark below, like the front of a real storm.
		float roll = noise3(vec3(dir.x, dir.y * 1.7, dir.z) * 1.5 + vec3(wind.x, -0.25, wind.z) * more.x * 0.011, 447), below = noise3(vec3(dir.x, dir.y * 1.7 + 0.16, dir.z) * 1.5 + vec3(wind.x, -0.25, wind.z) * more.x * 0.011, 447);
		float much = space.y * 0.97 * smoothstep(1.30, 0.10, dir.y + 0.95 * (0.5 - mix(n, roll, 0.55)));
		c = mix(c, mix(vec3(0.190, 0.118, 0.076), vec3(0.560, 0.382, 0.236), smoothstep(0.22, 0.80, mix(n, roll, 0.45))) * clamp(1.0 + (roll - below) * 2.4, 0.62, 1.45) + vec3(0.20, 0.12, 0.05) * pow(max(dot(dir, sun.xyz), 0.0), 6.0), much);
	}
	if (space.z > 0.004 || (place == 4 && space.y > 0.004))
	{
		float open = 1.0;
		if (place == 4)
		{
			vec3 to = hole_at - view[0].position.xyz; // nothing shines out of the hole
			float far = length(to), wide = asin(clamp(3.4 * hole_width(smoothstep(950.0, 4200.0, far)) / far, 0.0, 1.0));
			open = smoothstep(wide * 0.9, wide * 1.5, acos(clamp(dot(dir, to / far), -1.0, 1.0)));
			if (space.y > 0.004 && octaves > 3) c += gas_lightning(dir) * space.y * open;
		}
		if (space.z > 0.004) c += storm_sky(dir, place, octaves > 3) * space.z * open;
	}
	return c;
}
