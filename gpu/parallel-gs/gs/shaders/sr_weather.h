// Speed Racer port: rain and changing weather over the finished 3D, before the panel is drawn.
#extension GL_EXT_scalar_block_layout : require
struct View
{
	vec4 position;  // of the camera; w: 1 when there is a view
	vec4 right, up, dir;
	vec4 frustum;   // left, right, top, bottom at distance 1
	vec4 port;      // x0, y0, x1, y1 in parts of the picture, y down
	vec4 speed;     // of the camera, metres each second
};
struct Car
{
	vec4 position;  // w: metres each second
	vec4 forward;   // w: how far the wind has pushed the water on its paint, plus 1; less than 0 when nobody plays with it
	vec4 up;        // w: how much water its wheels throw up
};
struct Fire
{
	vec4 a; // the start; how wide the nozzle is
	vec4 b; // half way; how strong
	vec4 c; // the end; how much turbo
	vec4 d; // how far the gas has gone, a number of its own, 1: fire on the ground, a burst of fuel
};
layout(set = 0, binding = 1, std140) uniform Weather
{
	View view[2];
	Car car[12];
	vec4 state;     // clouds, rain, wet, puddles
	vec4 more;      // seconds, lens, lightning, light that is left
	vec4 wind;      // metres each second; w: shutter
	vec4 cloud;     // way the clouds have gone x, z; amount of fog; width of a dot on the screen for its height
	uvec4 place;    // page and stride of the colour, format; page of the depth
	uvec4 place2;   // format of the depth, samples, views, cars
	vec4 size;      // of the working picture, 1 / size
	vec4 hit_at[12]; // where a car was struck last; w: when
	vec4 hit_go[12]; // how the water on it was going; w: how hard
	vec4 hit_way[12]; // the side it was struck from; w: how much metal it was
	vec4 sun;       // where it stands; w: how much of the painted sky gives way to a real one
	vec4 night;     // how dark it is; how strong the lamps of the cars are; fog; how much of the sky is a night one
	vec4 blast_at[4]; // where a car blew up; w: seconds since then, less than 0 for none
	vec4 blast_go[4]; // how it was going; w: a number of its own
	vec4 extra[12];    // of each car: smoke of the tyres, brakes
	vec4 flare[12];    // the light of each car's fire: where, how strong
	Fire fire[32];
	vec4 fire_up[32]; // of those on the ground
	uvec4 fires;      // how many
	vec4 real;        // the clear skin of the paint, the shade under the cars, the ground, vivid colours
	vec4 strike;      // a lightning: x, height of its clouds, z; how bright its line is
	vec4 strike2;     // a number of its own; 1: from cloud to cloud; how far down it has come; how bright its branches are
	vec4 track;       // 1: the painted sky of this track is dark, with lamps before it; how much of what falls is snow; how much snow lies; a number of this race for its heaps
	vec4 drift;       // where the wind has carried the snow: x, how far it has come down, z; how hard it blows
	vec4 road[64];    // the borders of the track near the camera, in pairs: left, metres along it; right, 1 when it goes on to the next pair
	uvec4 roads;      // how many pairs, half the width in centimetres, how much is drawn of a blow, how many blows there are
	vec4 trail[12];    // where across the track each car was 8, 18, 32 and 50 m ago
	vec4 struck_at[12];  // blows of metal: where; w: seconds since then
	vec4 struck_go[12];  // how the car was going; w: how hard it was
	vec4 struck_way[12]; // from which side; w: which car, and 16 times a number of its own
	vec4 grind[12];       // where each car rubs along a wall or another car; w: how hard
	vec4 rift[2];        // the fourth boost in a row, for each view: how strong it is now, seconds since it began, seconds since it ended, metres gone in it
	vec4 rift_way[2];    // which way that car goes; w: which one it is
	vec4 barrier[12];     // the same for each car: how strong, since the burst, since it ended, how hard the air is pressed before it
	vec4 stage[2];       // for each view: how hard the air is pressed; how far into the light; how near the way back; how far the vapour has closed
	vec4 knock[2];       // each boost knocks at the barrier: seconds since the last one, how hard
	vec4 rides[2];       // for each view: how far the rain has come along with it; how much of its speed is still seen in the drops
	vec4 lens;           // what lies on the glass of the camera: how clear the water is, how thick the snow, how many beads there are, ice at the rim
	vec4 dome[12], dome_size[12]; // the round glass of a car in its new version: its middle and half its size, as the car sees them
	vec4 led[12];      // the colour of the lights of a car in its new version; w: how strong the one under it is
	vec4 streak[36];  // of each car three: the middle of its back now, half way along the lines of light it leaves, their end; w: brakes, turbo, half of what is between them
	vec4 water[12];    // the drops on the paint of each car: how many have gathered, how far they have run down its sides, how far over its top
	vec4 space;       // the Grand Prix Space: 1 the belt of stones, 2 the world of ice, 3 the temple of the sun, 4 the black hole; the weather of that place; the storm of the sun; dust of stars
	vec4 stones;      // how many stones fall or lie, how hard the hole pulls, whether the car floats
	vec4 stone[24], stone_to[24], stone_way[24], stone_up[24]; // where, how big; where it strikes, seconds since then; from which side it comes, a number; the way up there, 1 when it lands
};
#ifdef SPACE // out there nothing falls, no cloud comes and it never gets dark: all of that is left out of this one
#define state vec4(0.0)
#define night vec4(0.0)
#define track vec4(0.0)
#define strike vec4(0.0)
#define strike2 vec4(0.0)
#endif
// How far a car reaches to its side, and how high. A new version says so itself (dome_size.w: centimetres, then tens of metres behind the point); the others are all alike.
float wide_of(int i) { return dome_size[i].w > 0.5 ? floor(dome_size[i].w) * 0.01 : 1.25; }
float high_of(int i) { return dome_size[i].w > 0.5 ? fract(dome_size[i].w) * 10.0 : 1.4; }
float sunlit() { return sun.w * (1.0 - night.x) * (1.0 - smoothstep(0.15, 0.75, state.x)); } // the clouds hide it
const float DEPTH_SCALE = 12.583e6, DEPTH_BIAS = 832.0, SKY = 9000.0;

uint hash1(uvec3 v)
{
	v = v * 1664525u + 1013904223u;
	v.x += v.y * v.z; v.y += v.z * v.x; v.z += v.x * v.y;
	v ^= v >> 16u;
	v.x += v.y * v.z; v.y += v.z * v.x; v.z += v.x * v.y;
	return v.x;
}
uvec3 hash3(uvec3 v)
{
	v = v * 1664525u + 1013904223u;
	v.x += v.y * v.z; v.y += v.z * v.x; v.z += v.x * v.y;
	v ^= v >> 16u;
	v.x += v.y * v.z; v.y += v.z * v.x; v.z += v.x * v.y;
	return v;
}
float rand1(uvec3 v) { return float(hash1(v) >> 8u) / 16777216.0; }
vec3 rand3(uvec3 v) { return vec3(hash3(v) >> 8u) / 16777216.0; }
float noise2(vec2 p, uint seed)
{
	ivec2 i = ivec2(floor(p));
	vec2 f = p - vec2(i);
	f = f * f * (3.0 - 2.0 * f);
	float a = rand1(uvec3(ivec3(i, seed))), b = rand1(uvec3(ivec3(i + ivec2(1, 0), seed)));
	float c = rand1(uvec3(ivec3(i + ivec2(0, 1), seed))), d = rand1(uvec3(ivec3(i + ivec2(1, 1), seed)));
	return mix(mix(a, b, f.x), mix(c, d, f.x), f.y);
}
// The air around a car: it opens before it and closes behind it in a swirl that takes along what floats there.
void around_cars(inout vec3 head, inout vec3 fall, float light, float own)
{
	for (int j = 0; j < int(place2.w); j++)
	{
		vec3 fwd = car[j].forward.xyz, to = head - car[j].position.xyz;
		float fast = car[j].position.w, along = dot(to, fwd);
		if (fast < 6.0 || along > 5.0 || along < -15.0)
			continue;
		vec3 off = to - fwd * along;
		float r2 = dot(off, off);
		if (r2 > 16.0)
			continue;
		float r = sqrt(max(r2, 1e-4)), push = smoothstep(5.0, 1.2, along) * smoothstep(-9.0, -2.0, along) * light;
		head += off / r * (sqrt(r2 + 1.9 * push) - r);
		float wake = smoothstep(0.5, -2.6, along) * smoothstep(-15.0, -5.0, along) * exp(-r2 * 0.42) * light * clamp(fast / 45.0, 0.0, 1.0);
		if (wake < 0.01)
			continue;
		float turn = more.x * mix(5.0, 11.0, fract(own * 7.0)) + own * 50.0;
		head += (car[j].up.xyz * sin(turn) + cross(car[j].up.xyz, fwd) * cos(turn)) * 0.42 * wake;
		fall += fwd * fast * 0.62 * wake + cross(fwd, off) * 5.0 * wake + vec3(0.0, 1.6, 0.0) * wake;
	}
}
// Where water stands on the ground: large pools broken by smaller ones. fine: how wide a dot is there.
float pool_at(vec2 p, float fine)
{
	float low = noise2(p * 0.115, 3u) * 0.66 + mix(noise2(p * 0.41, 4u), 0.5, smoothstep(0.5, 1.5, fine)) * 0.28 + mix(noise2(p * 1.7, 5u), 0.5, smoothstep(0.12, 0.4, fine)) * 0.06;
	low = mix(low, 0.52, smoothstep(1.5, 5.0, fine));
	float edge = 0.79 - state.w * 0.38, soft = 0.045 + 0.10 * smoothstep(0.02, 0.35, fine); // a shallow shore
	return smoothstep(edge - soft, edge + soft, low) * step(0.02, state.w);
}
// What is overhead: every floor, roof, bridge or track seen so far over every 2 m of ground: 128 layers of 2 m, one bit each, in four words.
#define LAYER(y) (int(floor((y) * 0.5)) & 127)
#define WORD(layer) ivec2(((layer) >> 5 & 1) * 2048, ((layer) >> 6) * 2048)
// Below them the walls seen so far: every 4 m of ground, 32 layers of 8 m, one bit each. c: a place of 2 m, as above.
#define WALL(c) ((((c) >> 1) & 1023) + ivec2(0, 4096))
#define WALL_LAYER(y) uint(int(floor((y) * 0.125)) & 31)
#ifdef ROOF
// How far above y the lowest ceiling is, 0 without one.
float ceiling_at(ivec2 c, float y)
{
	c &= 2047;
	// The first layer looked at begins 2.5 to 4.5 m higher: the slope of the ground itself is no ceiling.
	int first = int(floor((y + 2.5) * 0.5)) + 1, from = first & 127, s = from & 31, next = (from + 32) & 127;
	uint a = ROOF(c + WORD(from)), b = s == 0 ? 0u : ROOF(c + WORD(next));
	uint low = ((a >> s) | (s == 0 ? 0u : b << (32 - s))) & 0x3ffffu; // the 36 m above
	return low == 0u ? 0.0 : float(first + findLSB(low)) * 2.0 + 1.0 - y;
}
// A high one keeps the rain away when it goes on in all directions: a hall, not a track that passes over.
float hall_at(ivec2 c, float y, float high)
{
	float reach = clamp(high * 0.40, 5.0, 13.0), sum = 0.0; // in places of 2 m
	for (int i = 0; i < 8; i++)
	{
		float turn = 0.7854 * float(i) + 0.3;
		float h = ceiling_at(c + ivec2(round(vec2(cos(turn), sin(turn)) * reach)), y);
		sum += 0.125 * smoothstep(3.5, 4.5, h) * smoothstep(37.0, 33.0, h);
	}
	return smoothstep(0.45, 0.80, sum);
}
// A wide round tube keeps it away too: to both sides its ceiling comes down until it meets the floor, and along the way it goes on. What only passes over ends up there, at its
// full height. (The tubes of Onuris are 24 m high: it snowed in them, and the snow lay on their floor.)
// And so does a passage between two straight walls, like the one through the temple there, 20 m high and 30 m wide: what ends at a wall is closed too.
float tube_at(ivec2 c, float y, float high)
{
	float sum = 0.0;
	uint wall = 1u << WALL_LAYER(y + 0.6 * high);
	for (int i = 0; i < 8; i++)
	{
		float turn = 0.7854 * float(i) + 0.3, low = high;
		vec2 way = vec2(cos(turn), sin(turn)) * 1.5; // steps of 3 m
		int gone = 0;
		for (int k = 1; k < 10 && gone < 2; k++)
		{
			ivec2 there = c + ivec2(round(way * float(k)));
			if ((ROOF(WALL(there)) & wall) != 0u) { low = 0.0; break; }
			float h = ceiling_at(there, y);
			if (k > 6 && h <= 0.0) break;
			if (h <= 0.0) gone++; else low = min(low, h), gone = 0;
		}
		sum += gone < 2 || low < 0.66 * high ? 0.125 : 0.0;
	}
	return smoothstep(0.70, 0.88, sum);
}
// One place, for a drop.
bool sheltered(vec3 p)
{
	ivec2 c = ivec2(floor(p.xz * 0.5));
	float high = ceiling_at(c, p.y);
	return high > 0.0 && (high < 13.0 || hall_at(c, p.y, high) > 0.5 || tube_at(c, p.y, high) > 0.5);
}
// Only a ceiling keeps the rain away: below a track that passes high above, the wind brings it in all the same.
// How closed a place is: a ceiling on all sides, not a beam or a sign over the track.
float closed_at(vec3 p, vec3 ahead)
{
	ivec2 c = ivec2(floor(p.xz * 0.5));
	float sum = sheltered(p) ? 0.12 : 0.0;
	for (int i = 0; i < 16; i++)
	{
		float turn = 0.3927 * float(i) + 0.2, reach = (i & 1) == 0 ? 2.6 : 4.6; // 5 and 9 m
		sum += sheltered(p + vec3(cos(turn), 0.0, sin(turn)) * reach * 2.0) ? 0.055 : 0.0;
	}
	// A narrow tube has its walls nearer than that: there the ceiling goes on along the way, before and behind (a track that only crosses does not).
	float along = 0.0;
	for (int i = -4; i <= 4; i++)
		along += sheltered(p + ahead * float(i) * 5.0) ? 1.0 / 9.0 : 0.0;
	return max(smoothstep(0.55, 0.85, sum), smoothstep(0.70, 0.95, along));
}
// The layers are two metres thick: a thing enters the first one when it is 3.5 m above the place and leaves the last one at 37.5 to 39.5 m. Whatever counts has to begin and end there
// at nothing: until 3.1.2 it began at once, and a thousandth of a metre decided, dot by dot and line by line, whether snow lay on the track: a grain that flickered.
float roof_part(ivec2 c, float y, float hall) { float h = ceiling_at(c, y); return smoothstep(3.5, 4.9, h) * max(smoothstep(19.0, 11.0, h), hall); }
float covered(vec3 p)
{
	// Soft over three places, and not in a straight line: the wind carries some of it in.
	vec2 q = p.xz * 0.5 + (vec2(noise2(p.xz * 0.9, 51u), noise2(p.xz * 0.9, 52u)) - 0.5) * 0.9;
	ivec2 c = ivec2(floor(q));
	vec2 f = q - vec2(c);
	vec3 x = vec3(0.5 * (1.0 - f.x) * (1.0 - f.x), 0.75 - (f.x - 0.5) * (f.x - 0.5), 0.5 * f.x * f.x);
	vec3 y = vec3(0.5 * (1.0 - f.y) * (1.0 - f.y), 0.75 - (f.y - 0.5) * (f.y - 0.5), 0.5 * f.y * f.y);
	float sum = 0.0, high = ceiling_at(c, p.y), hall = high > 11.0 ? hall_at(c, p.y, high) : 0.0;
	if (high > 11.0 && hall < 0.9)
		hall = max(hall, tube_at(c, p.y, high));
	for (int i = 0; i < 9; i++)
		sum += x[i % 3] * y[i / 3] * roof_part(c + ivec2(i % 3 - 1, i / 3 - 1), p.y, hall);
	return sum;
}
// Where on the track a place is: metres along it, across it from its middle; half its width; which way it goes there.
struct Way { float s, x, wide; vec3 dir, side, up; };
bool way_at(vec3 p, out Way w)
{
	float best = 1e9;
	for (int k = 0; k + 1 < int(roads.x); k++)
	{
		vec4 l0 = road[2 * k], r0 = road[2 * k + 1], l1 = road[2 * k + 2], r1 = road[2 * k + 3];
		if (r0.w < 0.5)
			continue;
		vec3 a = 0.5 * (l0.xyz + r0.xyz), b = 0.5 * (l1.xyz + r1.xyz), to = p - a;
		if (dot(to, to) > 1300.0)
			continue;
		vec3 d = b - a, s0 = r0.xyz - l0.xyz, s1 = r1.xyz - l1.xyz;
		float d0 = dot(to, normalize(d - s0 * dot(d, s0) / dot(s0, s0))), d1 = dot(b - p, normalize(d - s1 * dot(d, s1) / dot(s1, s1)));
		if (d0 < -0.01 || d1 < -0.01 || d0 + d1 < 0.1)
			continue;
		float t = d0 / (d0 + d1), wide = 0.5 * length(mix(s0, s1, t));
		vec3 side = normalize(mix(s0, s1, t)), up = normalize(cross(side, d)), off = p - mix(a, b, t);
		float x = dot(off, side), above = dot(off, up), over = abs(above), score = over + max(abs(x) - wide, 0.0);
		// Where two pieces of the track lie in one another the same one is taken by every dot, the one that is counted first. It was the one that is nearer by a hair: another
		// one from dot to dot, each with snow of its own, and that was a grain all over the ground that flickered.
		// A road that is hollow lies deep under the line from one of its borders to the other: its middle counts too (on Skorost a stripe of untouched snow with straight edges
		// began there).
		float deep = above * up.y < 0.0 ? 0.45 * wide : 0.0;
		if (over < 3.5 + deep && (score < min(best - 0.6, 7.0 + deep) || (score < min(best + 0.6, 7.0 + deep) && l0.w < w.s)))
		{
			best = score;
			w = Way(mix(l0.w, l1.w, t), x, wide, normalize(d), side, up);
		}
	}
	return best < 1e8;
}
// How high the snow lies in heaps on the track: along its borders, a stretch here and a stretch there, and drifts that reach in from one side.
float heap_at(float s, float x, float wide)
{
	if (track.z < 0.04)
		return 0.0;
	float at = s + track.w, row = x < 0.0 ? 3.0 : 9.0, off = abs(x);
	float stretch = smoothstep(0.26, 0.48, noise2(vec2(at / 19.0, row), 283u)), reach = mix(1.4, 4.6, noise2(vec2(at * 0.085, row), 284u) * noise2(vec2(at * 0.021, row), 289u) * 2.0);
	float edge = off + (noise2(vec2(at * 0.55, x * 0.8), 285u) - 0.5) * 1.3;
	float high = pow(smoothstep(wide - reach, wide - 0.10, edge), 1.35) * stretch * mix(0.34, 0.92, noise2(vec2(at * 0.21, row), 286u));
	float cell = floor(at / 34.0);
	vec3 h = rand3(uvec3(ivec3(int(cell), 5, 287)));
	if (h.z < 0.20)
	{
		float from = h.y < 0.5 ? 1.0 : -1.0, far = mix(0.40, 1.25, fract(h.y * 7.0)) * wide, slant = (fract(h.z * 13.0) - 0.5) * 1.6;
		float across = max(x * from + wide, 0.0) / far, along = (at - (cell + 0.30 + 0.40 * h.x) * 34.0 + (x * from + wide) * slant) / (mix(1.5, 4.0, fract(h.z * 29.0)) * (1.0 - 0.45 * min(across, 1.0)));
		high = max(high, smoothstep(1.0, 0.25, length(vec2(across, along)) + 0.55 * (noise2(vec2(at * 0.8, x * 0.8), 288u) - 0.5)) * mix(0.13, 0.36, fract(h.x * 17.0)));
	}
	return high * smoothstep(0.04, 0.75, track.z) * (0.84 + 0.32 * noise2(vec2(at, x) * 2.1, 290u));
}
// The lines that the wheels of the cars have just drawn.
float wheels_at(float s, float x)
{
	float all = 0.0;
	for (int i = 0; i < int(place2.w); i++)
	{
		float z = extra[i].z, b = (abs(z) - s) * (z < 0.0 ? -1.0 : 1.0);
		if (z == 0.0 || b < -1.6 || b > 56.0)
			continue;
		float was = b < 8.0 ? mix(extra[i].w, trail[i].x, max(b, 0.0) / 8.0) : b < 18.0 ? mix(trail[i].x, trail[i].y, (b - 8.0) / 10.0) : b < 32.0 ? mix(trail[i].y, trail[i].z, (b - 18.0) / 14.0) : mix(trail[i].z, trail[i].w, min((b - 32.0) / 18.0, 1.0));
		float d = (abs(x - was) - 0.80) / 0.25;
		all = max(all, exp(-d * d) * smoothstep(56.0, 22.0, b));
	}
	return all;
}
// The thinner snow between the heaps: x how much of the ground it covers, y how much the wheels have pressed and wetted it.
vec2 thin_at(float s, float x, float wide, float dot_size)
{
	float at = s + track.w, fine = smoothstep(0.45, 0.10, dot_size), mid = smoothstep(2.0, 0.5, dot_size);
	float one = (noise2(vec2(at * 0.0075, 1.5), 291u) - 0.5) * wide * 1.25, two = (noise2(vec2(at * 0.0085, 7.5), 291u) - 0.5) * wide * 1.45, ruts = 0.0;
	float shake = (noise2(vec2(at * 0.05, x * 0.05), 292u) - 0.5) * 0.5;
	for (int k = 0; k < 4; k++)
	{
		float d = (x + shake - (k < 2 ? one : two) - ((k & 1) == 0 ? 0.80 : -0.80)) / 0.30;
		ruts = max(ruts, exp(-d * d) * (k < 2 ? 1.0 : 0.72));
	}
	ruts *= mix(0.55, 1.0, noise2(vec2(at * 0.11, x * 0.4), 293u)) * mid;
	// It is drawn out the way the cars go: they blow it along and grind it thin on the line that all of them take; towards the borders it stays and grows.
	float bed = noise2(vec2(at * 0.017, x * 0.10), 294u) * 0.42 + mix(0.5, noise2(vec2(at * 0.060, x * 0.33), 295u), mid) * 0.30 + mix(0.5, noise2(vec2(at * 0.15, x * 1.25), 296u), mid) * 0.18 + mix(0.5, noise2(vec2(at * 0.9, x * 3.1), 297u), fine) * 0.10;
	float out_to = abs(x) / max(wide, 1.0), d1 = (x + shake - one) / 2.7, d2 = (x + shake - two) / 2.7, worn = max(exp(-d1 * d1), 0.75 * exp(-d2 * d2));
	bed += 0.34 * smoothstep(0.45, 1.0, out_to) - 0.20 * worn;
	float edge = mix(0.98, 0.34, track.z), soft = mix(0.27, 0.21, fine);
	return vec2(smoothstep(edge - soft, edge + soft, bed), ruts);
}
#endif
float luma(vec3 c) { return dot(c, vec3(0.299, 0.587, 0.114)); }

int view_at(vec2 uv)
{
	return place2.z > 1u && uv.y >= view[1].port.y ? 1 : 0;
}
// Direction through a point of the picture, of length 1 along the camera's own direction.
vec3 ray_at(View v, vec2 uv)
{
	vec2 p = (uv - v.port.xy) / (v.port.zw - v.port.xy);
	return v.dir.xyz + v.right.xyz * mix(v.frustum.x, v.frustum.y, p.x) + v.up.xyz * mix(v.frustum.z, v.frustum.w, p.y);
}
// Place in the picture and distance along the camera's direction.
vec3 project(View v, vec3 world)
{
	vec3 rel = world - v.position.xyz;
	float w = dot(rel, v.dir.xyz);
	vec2 at = vec2(dot(rel, v.right.xyz), dot(rel, v.up.xyz)) / max(w, 0.01);
	vec2 p = vec2((at.x - v.frustum.x) / (v.frustum.y - v.frustum.x), (at.y - v.frustum.z) / (v.frustum.w - v.frustum.z));
	return vec3(mix(v.port.xy, v.port.zw, p), w);
}
