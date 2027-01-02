// Speed Racer port: the ground of the Grand Prix Space as the eye finds it close by: craters and lumps on the stones of the belt, lava that lives, the storm of ice
// and the storm of fire where they meet the land and the road.

// The flash inside the clouds of a storm: how bright now, and where it stands. The sky and the land take it from here, so they light up together.
float storm_flash(out vec3 at)
{
	float every = int(space.x + 0.5) == 3 ? 5.3 : 6.7, m = more.x / every, f = fract(m) * every;
	vec3 h = rand3(uvec3(uint(floor(m)), 3u, 482u));
	at = normalize(vec3(cos(6.2832 * h.x), mix(0.10, 0.55, h.y), sin(6.2832 * h.x)));
	return (exp(-f * 7.0) + 0.7 * exp(-abs(f - 0.17) * 34.0)) * (stones.w < -0.5 ? 0.25 : 1.0);
}
// One field of craters: in each box of so many metres a ball has been taken out of the stone. The slope it leaves here, and how deep one stands in it.
vec3 craters(vec3 p, float cell, uint seed, inout float deep)
{
	vec3 q = p / cell, i = floor(q);
	uvec3 own = uvec3(ivec3(i) + 8192);
	vec3 h = rand3(own + uvec3(0u, 0u, seed * 977u)), c = rand3(own + uvec3(seed * 631u, 77u, 0u));
	float r = mix(0.17, 0.48, h.x * h.x);
	vec3 to = q - i - (r * 1.02 + (1.0 - 2.04 * r) * c);
	float l = length(to), d = l / r;
	if (d > 1.45 || h.y < 0.22)
		return vec3(0.0);
	float rim = exp(-(d - 1.0) * (d - 1.0) * 42.0);
	deep += max(1.0 - d * d, 0.0) * mix(0.5, 1.0, h.z);
	return to / max(l, 1e-4) * (1.05 * d * smoothstep(1.06, 0.90, d) - 10.0 * (d - 1.0) * rim * 0.62) * mix(0.55, 1.0, h.z);
}
vec3 lumps(vec3 p, int seed) // the slope of a soft field of lumps
{
	float a = noise3(p, seed);
	return (vec3(noise3(p + vec3(0.35, 0.0, 0.0), seed), noise3(p + vec3(0.0, 0.35, 0.0), seed), noise3(p + vec3(0.0, 0.0, 0.35), seed)) - a) / 0.35;
}
vec3 sun_on(vec3 n, vec3 shade, vec3 full) { return mix(shade, full, pow(clamp(0.113 + 1.133 * max(dot(n, sun.xyz), 0.0), 0.0, 1.0), 0.8)); }
void times(vec3 by, vec3 scene, inout vec3 light, inout float stays) // the picture becomes this many times as bright, each colour for itself
{
	float least = min(by.r, min(by.g, by.b));
	light += scene * stays * (by - least);
	stays *= least;
}
void space_ground(int place, vec3 world, vec3 n, vec3 scene, float w, float dot_size, float arena, float roof, float road, inout vec3 light, inout float stays)
{
	float t = more.x, top = max(scene.r, 0.004);
	if (place == 1 && road < 0.5 && w < 2600.0)
	{
		// Stone is a dull rose grey: the crystals, the road and the lamps are far more coloured.
		float g = scene.g / top, b = scene.b / top, stone_ = smoothstep(0.44, 0.52, b) * smoothstep(1.26, 1.10, b) * smoothstep(0.40, 0.48, g) * smoothstep(0.86, 0.77, g) * smoothstep(0.035, 0.09, scene.r) * smoothstep(0.97, 0.86, scene.r);
		stone_ *= (1.0 - 2.0 * min(road, 0.5)) * smoothstep(2600.0, 1500.0, w);
		if (stone_ > 0.01)
		{
			float deep = 0.0;
			vec3 slope = craters(world, 46.0, 1u, deep) * smoothstep(9.0, 3.5, dot_size);
			if (dot_size < 2.4) slope += craters(world + 7.0, 15.0, 2u, deep) * 0.90 * smoothstep(2.4, 0.9, dot_size);
			if (dot_size < 0.7) slope += craters(world + 3.0, 4.6, 3u, deep) * 0.75 * smoothstep(0.7, 0.25, dot_size);
			slope += lumps(world * 0.085, 501) * 1.10 * smoothstep(7.0, 2.5, dot_size);
			if (dot_size < 1.2) slope += lumps(world * 0.42, 502) * 0.55 * smoothstep(1.2, 0.4, dot_size);
			slope -= n * dot(slope, n);
			vec3 face = normalize(n - slope * 0.72);
			vec3 shade = vec3(0.46, 0.414, 0.62), full = vec3(1.30, 1.20, 1.06);
			vec3 by = sun_on(face, shade, full) / sun_on(n, shade, full);
			// In the shade it is the sky that lights the relief, and the bottom of a hole sees little of it.
			vec3 dim = vec3(1.0 + 0.34 * (face.y - n.y)) * (1.0 - 0.16 * min(deep, 1.0));
			by = mix(by, vec3(1.0), 0.85 * arena) * dim;
			// Kinds of stone: dark basalt in wide bands, pale dust where it can lie.
			float band = noise3(world * 0.021 + 0.6 * noise3(world * 0.06, 504), 503), pale = smoothstep(0.25, 0.85, face.y) * smoothstep(0.40, 0.70, noise3(world * 0.055, 505));
			by *= mix(vec3(0.74, 0.79, 0.84), vec3(1.06, 1.05, 1.00), smoothstep(0.34, 0.62, band)) + vec3(0.13, 0.15, 0.13) * pale;
			times(mix(vec3(1.0), clamp(by, 0.16, 2.3), stone_), scene, light, stays);
		}
	}
	if (place == 3 && road < 0.5 && w < 700.0 && n.y > 0.35)
	{
		// The picture of the lava says where the fire is and where the crust; here the fire breathes, runs and breaks through.
		float g = scene.g / top, b = scene.b / top, fire = smoothstep(0.26, 0.55, scene.r) * smoothstep(0.50, 0.30, b) * smoothstep(0.80, 0.62, g) * (1.0 - 2.0 * road) * smoothstep(700.0, 300.0, w) * smoothstep(0.35, 0.70, n.y);
		if (fire > 0.01)
		{
			vec2 p = world.xz, run = vec2(t * 0.55, t * 0.21);
			vec2 bend = vec2(noise2(p * 0.045 + run * 0.05, 510u), noise2(p * 0.045 - run * 0.04 + 9.0, 511u)) * 5.0;
			float slow = noise2(p * 0.050 + bend * 0.4 - run * 0.07, 512u), vein = 1.0 - abs(2.0 * noise2(p * 0.17 + bend - run * 0.16, 513u) - 1.0);
			float fine = dot_size < 0.9 ? 1.0 - abs(2.0 * noise2(p * 0.62 + bend * 2.2 - run * 0.42, 514u) - 1.0) : 0.5;
			float beat = 0.5 + 0.5 * sin(t * 1.15 + slow * 17.0), heat = clamp(0.30 + 0.46 * pow(vein, 2.6) + 0.20 * pow(fine, 3.0) + 0.24 * beat * slow + 0.30 * (luma(scene) - 0.45), 0.0, 1.05);
			// Plates of dark crust that drift on it, their rims glowing.
			float plate = noise2(p * 0.105 + bend * 0.55 - run * 0.11, 515u) + 0.16 * (fine - 0.5), crust = smoothstep(0.53, 0.63, plate), rim = smoothstep(0.47, 0.54, plate) * (1.0 - crust);
			vec3 hot_ = lava_glow(min(heat + 0.35 * rim, 1.05)) * (0.92 + 0.22 * beat);
			vec3 skin = vec3(0.085, 0.036, 0.030) * (0.7 + 0.9 * fine) + lava_glow(0.22) * 0.30 * pow(fine, 4.0) * (0.6 + 0.4 * beat);
			// Now and then a bubble lifts the skin and bursts.
			if (dot_size < 0.22)
			{
				vec2 q = p / 5.2, i = floor(q); vec3 h = rand3(uvec3(ivec3(ivec2(i) + 8192, 517)));
				float age = fract(t * mix(0.16, 0.34, h.z) + h.x * 7.0), d = length((q - i - 0.25 - 0.5 * h.xy) * 5.2), R = 0.25 + 1.25 * age;
				float lid = smoothstep(R, R - 0.25, d) * smoothstep(0.0, 0.25, age) * smoothstep(0.62, 0.55, age), ring = exp(-pow((d - R) * 3.4, 2.0)) * smoothstep(0.55, 0.60, age) * smoothstep(1.0, 0.65, age);
				hot_ += vec3(0.34, 0.20, 0.06) * lid + vec3(0.60, 0.42, 0.16) * ring; crust *= 1.0 - max(lid, ring);
			}
			vec3 now = mix(hot_, skin, crust * 0.90);
			float much = fire * 0.86;
			light = light * (1.0 - much) + now * much, stays *= 1.0 - much;
		}
	}
	if (space.y < 0.004 || place > 3)
		return;
	// A storm: what runs low over the ground with the wind, and its flashes on the land.
	float open = 1.0 - roof, up = max(n.y, 0.0);
	if (place == 2) times(mix(vec3(1.0), mix(vec3(0.74, 0.82, 0.93), vec3(0.93, 0.96, 1.0), arena), space.y * open), scene, light, stays); // the clouds stand before the sun
	vec3 at = vec3(0.0, 1.0, 0.0); float flash = place == 1 ? 0.0 : storm_flash(at);
	if (flash > 0.01)
		light += (scene * 0.60 + 0.015) * (place == 2 ? vec3(0.62, 0.78, 1.0) : vec3(1.0, 0.58, 0.30)) * flash * space.y * (0.20 + 0.55 * max(dot(n, at), 0.0)) * (1.0 - 0.75 * smoothstep(0.35, 0.90, luma(scene)));
	if (up < 0.25 || w > 520.0)
		return;
	vec2 to = normalize(wind.xz + vec2(1e-3, 0.0)), p = vec2(dot(world.xz, to), dot(world.xz, vec2(-to.y, to.x)));
	float snake = 3.2 * noise2(p * 0.028 - vec2(t * 0.35, 0.0), 520u), a = noise2(vec2(p.x * 0.050 - t * 1.05, p.y * 0.30 + snake), 521u), c = noise2(vec2(p.x * 0.17 - t * 3.30, p.y * 1.05 + snake * 2.0), 522u);
	float sheet = smoothstep(0.46, 0.78, a * 0.66 + c * 0.34) * smoothstep(0.25, 0.75, up) * smoothstep(520.0, 190.0, w) * space.y * open;
	if (place == 1)
	{
		// Sand that runs over the road and the stones in long tongues, and lies thin where it has settled.
		float lies = smoothstep(0.48, 0.76, noise2(world.xz * 0.15, 527u) * 0.60 + noise2(world.xz * 0.71, 528u) * 0.40) * smoothstep(0.50, 0.92, up) * space.y * open;
		float sand = clamp(sheet * 0.82 + lies * 0.34, 0.0, 0.78), fine = dot_size < 0.05 ? 0.93 + 0.14 * rand1(uvec3(ivec3(ivec2(floor(world.xz * 34.0)) + 65536, 529))) : 1.0;
		light = light * (1.0 - sand) + vec3(0.560, 0.395, 0.250) * mix(1.0, fine, smoothstep(0.05, 0.02, dot_size)) * sand, stays *= 1.0 - sand;
	}
	else if (place == 2)
	{
		// Powder of ice in long tongues; rime that has settled on the road and the land; and close by the grains that strike and hop.
		float rime = smoothstep(0.50, 0.74, noise2(world.xz * 0.19, 523u) * 0.62 + noise2(world.xz * 0.83, 524u) * 0.38) * smoothstep(0.55, 0.95, up) * space.y * open;
		float white = clamp(sheet * 0.58 + rime * 0.30, 0.0, 0.72);
		light = light * (1.0 - white) + vec3(0.66, 0.80, 0.90) * (0.80 + 0.35 * flash) * white, stays *= 1.0 - white;
		if (dot_size < 0.030)
		{
			float ice = 0.0;
			for (int k = 0; k < 3; k++)
			{
				float cell = 0.42 + 0.17 * float(k), m = t * 2.9 + float(k) * 0.37; vec2 q = world.xz / cell + float(k) * 5.3, i = floor(q); vec3 h = rand3(uvec3(ivec3(ivec2(i) + 8192, 530 + k)));
				float age = fract(m + h.z); vec3 h2 = rand3(uvec3(ivec3(ivec2(i) + 8192, int(floor(m + h.z)) * 7 + k)));
				vec2 slide = (to * mix(0.25, 0.60, h2.z) + (h2.xy - 0.5) * 0.25) * (age - 0.5), d = (q - i - 0.5 - (h.xy - 0.5) * 0.3 - slide) * cell; // the wind pushes it over the road
				// A splinter with straight sides that turns as it goes. (It was a round grain with a ring that opened around it: a drop of rain in a puddle, where there is no water.)
				float turn = h2.x * 6.28 + age * mix(-5.0, 5.0, h2.y); vec2 e = abs(vec2(d.x * cos(turn) + d.y * sin(turn), d.y * cos(turn) - d.x * sin(turn)));
				ice += smoothstep(1.25, 0.75, e.x / mix(0.014, 0.034, h2.z) + e.y / mix(0.006, 0.013, h2.x)) * sin(3.1416 * age) * mix(0.35, 1.0, h.x);
			}
			ice = min(ice, 1.0) * smoothstep(0.030, 0.010, dot_size) * smoothstep(0.5, 0.8, up) * space.y * open;
			light = light * (1.0 - ice) + vec3(0.86, 0.95, 1.0) * ice, stays *= 1.0 - ice;
		}
	}
	else
	{
		// Glowing ash in tongues, and the light of the burning sky that is never still.
		float glow = sheet * (0.35 + 0.65 * smoothstep(0.50, 0.85, c));
		light = light * (1.0 - 0.45 * sheet) + (vec3(0.16, 0.065, 0.040) * 0.45 * sheet + lava_glow(0.25 + 0.55 * c) * glow * 0.42), stays *= 1.0 - 0.45 * sheet;
		float flick = noise2(vec2(t * 1.9, 3.0), 525u) * 0.6 + noise2(vec2(t * 6.1, 9.0), 526u) * 0.4;
		light += scene * vec3(0.34, 0.12, 0.025) * (0.25 + 0.75 * flick) * up * space.y * 0.55;
	}
}
