// The rain of stones over the ring of fire round the black hole (srspace::rocks): each one burns as it falls, shows on the road where it will strike, bursts there and lies glowing until it breaks or a car runs into it: then it flies apart.
float stone_form(vec3 q, float seed) { return 0.70 + 0.30 * noise3(q * 1.6 + seed, 301) + 0.17 * abs(2.0 * noise3(q * 3.7 + seed * 1.3, 302) - 1.0) + 0.07 * noise3(q * 9.0 + seed, 303); }
// Craters, where the light falls on it: bowls with a rim, of two sizes. Only for the slope of what is seen, its outline stays.
float stone_bowls(vec3 d, float seed)
{
	float all = 0.0;
	for (int k = 0; k < 2; k++)
	{
		vec3 q = d * (k == 0 ? 2.1 : 4.6) + seed * 0.37 + float(k) * 5.0, c = floor(q - 0.5); float most = 0.0;
		for (int i = 0; i < 8; i++)
		{
			vec3 b = c + vec3(i & 1, (i >> 1) & 1, i >> 2), h = rand3(uvec3(ivec3(b) + 4096)); float wide = 0.30 + 0.34 * h.x * h.y, l = length(q - b - 0.25 - 0.5 * h) / wide;
			if (l < 1.45) most += l < 1.0 ? (l * l - 1.0) * 0.55 + 0.30 * smoothstep(0.62, 1.0, l) : 0.30 * (1.0 - smoothstep(1.0, 1.45, l));
		}
		all += most * (k == 0 ? 0.17 : 0.070);
	}
	return all;
}
float stone_skin(vec3 d, float seed) { return stone_form(d, seed) + stone_bowls(d, seed) + 0.020 * noise3(d * 23.0 + seed, 330); }
void stones_fall(vec3 from, vec3 eye, float far, bool ground, bool bare, vec3 world, vec3 n, vec3 scene, float jitter, inout vec3 light, inout float stays)
{
	for (int i = int(stones.x) - 1; i >= 0; i--)
	{
		vec3 at = stone[i].xyz, way = stone_way[i].xyz, up = stone_up[i].xyz;
		float size = stone[i].w, age = stone_to[i].w, seed = stone_way[i].w; bool lands = stone_up[i].w > 0.5, lies = lands && age > 0.0;
		float torn_ = lands ? max(age - 2.15, 0.0) : 0.0, breaks = smoothstep(0.0, 0.40, torn_), cool = lies ? exp(-age * 0.85) : 1.0;
		if (ground)
		{
			vec3 rel = at - world; float d2 = dot(rel, rel);
			if (d2 < 70.0 * 70.0) // its fire lights what is near
				light += (scene * 0.85 + 0.04) * vec3(1.00, 0.46, 0.13) * (0.35 + 0.65 * max(dot(n, rel * inversesqrt(d2 + 0.01)), 0.0)) * size * 0.75 * cool * (1.0 - breaks) / (1.0 + d2 * 0.016) * smoothstep(70.0, 35.0, sqrt(d2)) * (lies ? 1.0 + 3.0 * exp(-age * 9.0) : 1.0);
			vec3 spot = world - stone_to[i].xyz; float high = dot(spot, up), flat_ = length(spot - up * high);
			// On the ground only: painted on a car it flared up for one picture as the car went over the ring. And where the road bends away it fades: it was cut off along a line.
			float level = smoothstep(1.8 + 0.20 * flat_, 0.9 + 0.10 * flat_, abs(high));
			if (lands && bare && level > 0.0 && flat_ < 30.0)
			{
				if (age < 0.0)
				{
					// Where it will strike: a ring that closes, brighter and faster the nearer it is.
					float near = clamp(1.0 + age / 2.3, 0.0, 1.0), wide = size * mix(3.6, 1.25, near), beat = 0.65 + 0.35 * sin(28.0 * near * near + 3.0 * near);
					float ring = exp(-pow((flat_ - wide) / (0.16 * size + 0.10), 2.0)), inner = smoothstep(size * 1.25, size * 0.2, flat_);
					light += mix(vec3(1.0, 0.50, 0.08), vec3(1.0, 0.12, 0.03), near) * (ring * (0.35 + 1.05 * near) + inner * 0.55 * near) * beat * smoothstep(0.0, 0.10, near) * level * smoothstep(30.0, 24.0, flat_);
				}
				else
				{
					float torn = noise2(spot.xz * 0.9 + seed, 311u), burnt = smoothstep(size * 2.3, size * 0.9, flat_ + size * 0.9 * (torn - 0.5)) * level;
					stays *= 1.0 - 0.70 * burnt * (1.0 - 0.6 * breaks); light *= 1.0 - 0.6 * burnt;
					float vein = pow(1.0 - abs(2.0 * noise2(spot.xz * 1.5 + seed * 2.0, 312u) - 1.0), 7.0) + 0.5 * pow(1.0 - abs(2.0 * noise2(spot.xz * 3.4 + seed, 313u) - 1.0), 9.0);
					light += flame(0.35 + 0.5 * cool) * vein * burnt * cool * 1.5;
					float ran = 24.0 * (1.0 - exp(-age * 3.6)), wave = exp(-pow((flat_ - ran) / (0.8 + 2.0 * age), 2.0)) * exp(-age * 3.0) * smoothstep(0.0, 0.04, age), dust = wave * (0.4 + 0.8 * noise2(spot.xz * 0.8 + age * 2.0, 314u)) * 0.7 * level;
					stays *= 1.0 - dust; light = light * (1.0 - dust) + vec3(0.62, 0.42, 0.28) * dust;
				}
			}
		}
		// The tail of fire: how near this line of sight comes to it.
		float tail = lies ? 0.01 : 10.0 + 9.0 * size; vec3 r = from - at; float b = dot(eye, way), c = dot(eye, r), f = dot(way, r), u = clamp((f - b * c) / max(1.0 - b * b, 1e-4), 0.0, tail), t = max(u * b - c, 0.0);
		float off = length(from + eye * t - at - way * u), k = u / tail, wide = size * (1.45 - 1.05 * k);
		float blown = size * (1.2 + 5.5 * (1.0 - exp(-max(age, 0.0) * 7.0))); // how wide the light of the blow is: it was cut off in the middle of its glow, a pale sheet with a sharp rim
		if (off < (lies ? max(wide * 3.2, blown * 1.7) : wide * 3.2) && t > 1.0 && t - size < far)
		{
			float shown = smoothstep(-size * 1.5, size * 1.5, far - t), q = off / wide;
			// It gives way near the eye. Where the tail passed beside the camera it ended along a straight line over the whole picture, and from within it everything was yellow.
			float beside = clamp(-dot(at - from, way), 0.0, tail), round_ = size * (1.45 - 1.05 * beside / tail);
			shown *= smoothstep(1.0, 16.0, t) * (lies ? 1.0 : mix(0.06, 1.0, smoothstep(0.8 * round_, 3.0 * round_ + 1.5, length(from - at - way * beside))));
			if (!lies)
			{
				vec3 p = (at + way * u - way * (more.x * 60.0)) / (size * 1.1); float torn = noise3(p + seed, 304) * 0.62 + noise3(p * 2.6 + seed, 305) * 0.38;
				float body = smoothstep(1.05, 0.25, q + (torn - 0.5) * (0.5 + 1.5 * k)) * pow(1.0 - k, 0.9) * shown, hot = clamp((1.0 - 0.85 * k) * (1.10 - 0.55 * q) + 0.35 * (torn - 0.5), 0.0, 1.1), a = body * 0.93;
				light = light * (1.0 - a) + flame(hot) * a; stays *= 1.0 - a;
				light += vec3(1.0, 0.36, 0.07) * exp(-q * q * 0.55) * 0.26 * (1.0 - k) * shown;
			}
			else
			{
				float burst = exp(-age * 5.5), ball = length(from + eye * t - at) / blown, torn = noise3((from + eye * t - at) / size * 0.9 + vec3(0.0, 0.0, seed - age * 2.0), 304); // the blow: a ball of light, hot within and ragged without
				light += ((vec3(1.0, 0.82, 0.52) * exp(-ball * ball * 9.0) * 1.5 + vec3(1.0, 0.46, 0.13) * exp(-ball * 3.4) * (0.25 + 1.1 * torn * torn) * smoothstep(1.7, 0.7, ball)) * burst + vec3(1.0, 0.34, 0.06) * exp(-q * q * 0.8) * 0.16 * cool) * shown * (1.0 - breaks);
			}
		}
		// The stone itself.
		float round_ = size * 1.18, h = c * c - dot(r, r) + round_ * round_, solid = smoothstep(1.20, 2.30, length(r) / size); // never a wall before the eye: who flies through one sees the road
		if (h > 0.0 && torn_ == 0.0 && solid > 0.01)
		{
			float s = max(-c - sqrt(h), 0.2), end = min(-c + sqrt(h), far); vec3 p = r; float gap = 1.0; float turn = seed + (lies ? 4.6 * (1.0 - exp(-2.3 * age)) : age * 3.1); mat2 m = mat2(cos(turn), -sin(turn), sin(turn), cos(turn)); float real_ = size;
			for (int j = 0; j < 14 && s < end; j++)
			{
				p = r + eye * s; vec3 q = p; q.xy = m * q.xy; float l = length(q); gap = l - real_ * stone_form(q / max(l, 0.01), seed);
				if (gap < 0.02 * real_) break;
				s += gap * 0.72;
			}
			if (gap < 0.06 * real_ && s < end)
			{
				vec3 q = p; q.xy = m * q.xy; float l = length(q); vec3 d = q / l; float e = 0.035, here = stone_skin(d, seed), low = stone_bowls(d, seed); vec3 slope = vec3(stone_skin(d + vec3(e, 0, 0), seed), stone_skin(d + vec3(0, e, 0), seed), stone_skin(d + vec3(0, 0, e), seed)) - here;
				vec3 face = normalize(d - (slope - d * dot(slope, d)) / e * 0.8); face.xy = face.xy * m;
				float grain = noise3(d * 14.0 + seed, 306) * 0.6 + noise3(d * 31.0 + seed, 309) * 0.4, crack = clamp(pow(1.0 - abs(2.0 * noise3(d * 2.6 + seed * 0.7 + 0.35 * grain, 307) - 1.0), 17.0) + 0.55 * pow(1.0 - abs(2.0 * noise3(d * 6.0 + seed + 0.5 * grain, 308) - 1.0), 21.0), 0.0, 1.2), front = lies ? 0.0 : smoothstep(0.15, -0.95, dot(face, way));
				vec3 skin = mix(vec3(0.100, 0.078, 0.074), vec3(0.36, 0.28, 0.235), grain) * (1.0 + clamp(low * 4.2, -0.62, 0.45)) * (0.30 + 1.0 * max(dot(face, sun.xyz), 0.0) + vec3(0.40, 0.17, 0.05) * max(dot(face, normalize(vec3(4085.43, -150.0, 1858.73) - at)), 0.0));
				vec3 fire = flame(clamp(0.10 + 0.55 * front + 0.20 * cool + 0.42 * crack * (0.4 + 0.6 * cool), 0.0, 1.1)) * clamp(crack * (0.35 + 1.2 * cool) + front * front * (0.35 + 0.65 * grain) * 0.9 + 0.10 * cool, 0.0, 1.3); // the heart of a crack is the hottest, its rims only glow
				light = light * (1.0 - solid) + (skin + fire) * solid; stays *= 1.0 - solid;
			}
		}
		// In pieces: they fly up and apart, glow where they were torn and fall back; behind them a breath of dust and sparks.
		if (torn_ > 0.0 && torn_ < 0.9)
		{
			float reach = size * 1.3 + 26.0 * torn_, past = torn_ / 0.9, left = 1.0 - smoothstep(0.55, 1.0, past);
			if (c * c - dot(r, r) + reach * reach > 0.0 && -c + reach > 0.0)
			{
				float nearest = far, puff = length(r + eye * clamp(-c, 0.0, far)) / (size * (0.9 + 2.6 * past)), dust = exp(-puff * puff * 1.9) * 0.55 * (1.0 - past) * (1.0 - past) * smoothstep(size * 1.1, size * 3.5, length(r)) * smoothstep(0.0, size * 1.5, far + c + size);
				stays *= 1.0 - dust; light = light * (1.0 - dust) + vec3(0.34, 0.22, 0.15) * (0.55 + 0.9 * exp(-torn_ * 6.0)) * dust;
				for (uint k = 0u; k < 11u; k++)
				{
					vec3 a = rand3(uvec3(uint(seed * 97.0), k, 41u)), b2 = rand3(uvec3(uint(seed * 61.0), k, 43u)); vec3 off_ = a * 2.0 - 1.0; off_ -= up * min(dot(off_, up), 0.0) * 1.7; off_ = normalize(off_ + up * 0.25);
					float big = size * (0.13 + 0.24 * b2.x * b2.x) * left; vec3 here = at + off_ * (size * 0.55 + (7.0 + 17.0 * b2.y) * torn_) + up * (5.0 * b2.z * torn_ - 11.0 * torn_ * torn_), to = from - here; float cc = dot(eye, to), hh = cc * cc - dot(to, to) + big * big;
					if (hh <= 0.0) { light += vec3(1.0, 0.42, 0.10) * exp(-max(-hh, 0.0) / (big * big * 0.9 + 0.01)) * 0.30 * exp(-torn_ * 4.0) * step(0.0, far + cc) * step(cc, 0.0); continue; }
					float s = -cc - sqrt(hh), clear_ = smoothstep(2.0, 7.0, s); if (s < 0.3 || s > nearest || clear_ < 0.02) continue;
					nearest = s; vec3 d = (to + eye * s) / max(big, 0.01), lump = vec3(noise3(d * 2.1 + a * 40.0, 321), noise3(d * 2.1 + a * 40.0 + 7.0, 322), noise3(d * 2.1 + a * 40.0 + 13.0, 323)) - 0.5, face = normalize(d + lump * 1.5);
					float grain = noise3(d * 5.0 + a * 30.0, 324), hot = pow(1.0 - abs(2.0 * noise3(d * 1.7 + b2 * 30.0, 325) - 1.0), 6.0);
					vec3 piece = mix(vec3(0.105, 0.080, 0.075), vec3(0.30, 0.22, 0.19), grain) * (0.32 + 1.0 * max(dot(face, sun.xyz), 0.0)) + flame(0.30 + 0.55 * hot) * hot * 1.1 * exp(-torn_ * 1.6);
					light = light * (1.0 - clear_) + piece * clear_; stays *= 1.0 - clear_;
				}
			}
		}
	}
	if (stones.y > 0.0) // the hole pulls: the light at the rim of the picture goes with it
	{
		float rim = smoothstep(0.35, 1.0, length(vec2(dot(eye, view[0].right.xyz), dot(eye, view[0].up.xyz))) * 1.55), beat = 0.75 + 0.25 * sin(more.x * (6.0 + 10.0 * stones.y));
		stays *= 1.0 - 0.62 * rim * stones.y; light = light * (1.0 - 0.62 * rim * stones.y) + vec3(0.36, 0.10, 0.52) * rim * rim * stones.y * beat * 0.55;
	}
}
