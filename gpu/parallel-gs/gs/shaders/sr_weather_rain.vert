#version 450
// SPDX-License-Identifier: LGPL-3.0+
#extension GL_EXT_shader_16bit_storage : require
#extension GL_EXT_samplerless_texture_functions : require
layout(set = 0, binding = 4) uniform usampler2D uRoof;
#define ROOF(c) texelFetch(uRoof, c, 0).x
#include "sr_weather.h"

// 3: the drops in the air. Every one has its place in the world and falls there; the camera goes through them.
layout(set = 0, binding = 3) uniform sampler2D uDepth;
layout(push_constant) uniform Part { int view_index; uint seed; float box; float strong; } part;
layout(location = 0) out vec3 vPlace; // across, along, distance
layout(location = 1) flat out float vStrong;
layout(location = 2) flat out vec2 vPuff; // how large a cloud of mist is, 0 for a drop; which one
layout(location = 3) flat out vec4 vInk; // what it is: water or snow, a spark, dust, a chip of metal

void main()
{
	View v = view[part.view_index];
	vec3 h = rand3(uvec3(gl_InstanceIndex, part.seed, 77u)), rel = vec3(0.0), fall, head;
	float thick = 0.0042, pour = 1.0, puff = 0.0, shutter = wind.w;
	vInk = vec4(1.0, 0.0, 0.0, 0.0);
	float ember = 0.0; // a spark or a chip: neither water nor snow
	float snow = track.y, flake = 0.0, rush = smoothstep(12.0, 85.0, length(v.speed.xyz)); // standing it comes down softly, at speed the camera flies into it
	bool airs = space.x > 0.5 && part.seed < 100u, dart = false;
	if (airs)
	{
		// Out there no water falls. What hangs in the air is of the place: dust of stars that glints, crystals of ice in the storm, embers, stones and light on their way into the hole.
		int place = int(space.x + 0.5);
		vec3 k = rand3(uvec3(gl_InstanceIndex, part.seed, 81u)), k2 = rand3(uvec3(gl_InstanceIndex, part.seed, 82u));
		float hurry = smoothstep(20.0, 95.0, length(v.speed.xyz)), all = space.y + space.z * 0.45 + space.w * (0.16 + 0.50 * hurry), pick = k.x * max(all, 1e-3), t = more.x;
		bool own = pick < space.y, storm = !own && pick < space.y + space.z * 0.45;
		dart = !own && !storm && pick >= space.y + space.z * 0.45 + space.w * 0.16;
		vec3 way = vec3(0.0), sway = vec3(0.0);
		shutter *= 0.5;
		if (storm)
		{
			// The storm of the sun: threads of light that its wind drives past.
			way = -sun.xyz * mix(46.0, 95.0, k.y);
			thick = mix(0.0012, 0.0030, k.z * k.z);
			shutter *= 1.6;
			pour = 0.55 * smoothstep(0.35, 0.75, 0.5 + 0.5 * sin(t * mix(0.6, 1.7, k2.x) + k2.y * 6.28));
			if (place == 3) vInk = vec4(0.0, 0.8, 0.0, 0.0), ember = 1.0;
		}
		else if (dart)
		{
			// The faster one drives, the more of it comes at the eye, drawn out into long threads of light that fly by at the sides, as near the speed of light: dust of stars,
			// needles of ice, sparks and ash, sand. Each place has its own.
			way = vec3(wind.x, 0.0, wind.z) * 0.5;
			thick = mix(0.0011, 0.0036, k.z * k.z);
			shutter = wind.w * mix(0.8, 3.8, hurry * hurry) * mix(0.55, 1.25, k2.z);
			pour = mix(0.35, 1.20, k2.x * k2.x);
			if (place == 2) flake = 1.0, shutter *= mix(0.8, 0.22, space.y), thick *= 1.25; // on the planet of ice it is snow that flies by, not threads of water
			if (place == 3 ? k.y < 0.66 : place == 4 && k.y < 0.22) vInk = vec4(0.0, 0.9, 0.0, 0.0), ember = 1.0;
			else if (place == 1 && k.y < 0.35) vInk = vec4(0.0, 0.0, 0.9, 0.0); // sand
		}
		else if (!own)
		{
			// Dust of stars: very little of it, it hangs there and glints as it turns.
			way = vec3(wind.x, 0.0, wind.z) * 0.35;
			sway = vec3(sin(t * 0.31 + k.y * 6.28), sin(t * 0.23 + k.z * 6.28), cos(t * 0.27 + k2.x * 6.28)) * 0.8;
			flake = 1.0;
			thick = mix(0.0022, 0.0060, k.z * k.z * k.z);
			float glint = 0.5 + 0.5 * sin(t * mix(1.2, 4.2, k2.y) + k2.z * 6.28);
			pour = 0.28 + 0.85 * glint * glint * glint * glint;
		}
		else if (place == 2)
		{
			// The storm of ice: fine crystals low over the land, all the wind's way, in veils.
			float gale = mix(15.0, 27.0, k.y);
			vec2 to = normalize(wind.xz + vec2(1e-3, 0.0));
			way = vec3(to.x * gale, -1.1 - 1.4 * k.z, to.y * gale);
			sway = vec3(0.0, 0.5 * sin(t * 1.7 + k2.x * 6.28), 0.0);
			flake = 1.0;
			thick = mix(0.0030, 0.0092, k2.y * k2.y * k2.y);
			shutter *= 0.15; // grains and not lines
			float glint = 0.5 + 0.5 * sin(t * mix(5.0, 13.0, k2.z) + k.x * 40.0);
			pour = 0.70 + 0.75 * glint * glint * glint;
			if (k2.x < 0.52)
			{
				// Ice that the gale tears off the land, flat over the ground and never down in lines as rain falls: splinters that tumble and flash, and powder between them.
				bool grain = k2.x < 0.20;
				float swirl = t * mix(1.3, 3.1, k2.z) + k.z * 6.28;
				way = vec3(to.x * gale * (grain ? 0.92 : 1.22), grain ? -mix(2.0, 5.5, k.z) : -mix(0.2, 1.8, k.z), to.y * gale * (grain ? 0.92 : 1.22));
				sway = vec3(0.7 * sin(swirl), 0.55 * sin(swirl * 1.37 + 1.0), 0.7 * cos(swirl)) * (grain ? 0.35 : 1.0);
				flake = 1.0;
				thick = grain ? mix(0.0060, 0.0150, k2.y * k2.y) : mix(0.0034, 0.0088, k2.y * k2.y);
				shutter = wind.w * (grain ? 0.10 : 0.14);
				pour = grain ? 0.80 + 0.95 * glint * glint : 0.85;
			}
		}
		else if (place == 3)
		{
			// The storm of fire: embers that the heat lifts and the gale drives along the ground, some of them long sparks, and flakes of ash between them.
			vec2 gale = normalize(wind.xz + vec2(1e-3, 0.0)) * mix(6.0, 27.0, k.y * k.y);
			way = vec3(gale.x, mix(0.9, 5.6, k.z), gale.y);
			sway = vec3(sin(t * mix(0.9, 2.1, k.z) + k2.x * 6.28), 0.3 * sin(t * 2.3 + k2.y * 6.28), cos(t * mix(0.8, 1.9, k2.z) + k.y * 6.28)) * 0.75;
			if (k2.x < 0.68)
			{
				vInk = vec4(0.0, 1.0, 0.0, 0.0), ember = 1.0;
				thick = mix(0.0024, 0.0078, k2.y * k2.y * k2.y);
				shutter *= 0.8;
				pour = 0.45 + 0.75 * (0.5 + 0.5 * sin(t * mix(4.0, 11.0, k2.y) + k.z * 40.0));
				if (k2.x < 0.17)
				{
					// Fire that rains: drops of glowing stone out of the burning clouds, each with its thread.
					way = vec3(gale.x * 0.55, -mix(13.0, 24.0, k.z), gale.y * 0.55);
					sway = vec3(0.0);
					thick = mix(0.0034, 0.0098, k2.y * k2.y);
					shutter = wind.w * 0.85;
					pour = 1.15;
				}
			}
			else
				flake = 1.0, vInk = vec4(0.0, 0.0, 0.0, 0.9), thick = mix(0.0030, 0.0085, k.z * k.z), pour = 0.8;
		}
		else if (place == 4)
		{
			if (k2.y < 0.66)
			{
				// The storm of open space: light itself drawn out into threads, past the car on all sides, as if it went as fast as light. No drop of anything.
				float quick = length(v.speed.xyz); vec3 ahead = quick > 3.0 ? v.speed.xyz / quick : v.dir.xyz;
				way = -ahead * mix(55.0, 190.0, k.y * k.y);
				thick = mix(0.0009, 0.0031, k.z * k.z * k.z);
				shutter = wind.w * mix(1.5, 4.4, hurry) * mix(0.55, 1.30, k2.z);
				pour = mix(0.30, 1.25, k2.x * k2.x);
				dart = true;
				if (k.y > 0.72) vInk = vec4(0.0, 0.8, 0.0, 0.0), ember = 1.0;
			}
			else
			{
			// Everything goes to the hole, faster the nearer it is.
			vec3 to = vec3(4085.43, -150.0, 1858.73) - v.position.xyz;
			float far = length(to);
			way = to / far * mix(22.0, 60.0, k.y) * mix(1.7, 0.7, smoothstep(700.0, 5000.0, far));
			thick = mix(0.0016, 0.0046, k.z * k.z);
			shutter *= 1.1;
			pour = 0.75;
			if (k2.x < 0.30) vInk = vec4(0.0, 0.75, 0.0, 0.0), ember = 1.0;
			}
		}
		else
		{
			// The storm of sand: the gale drives it flat between the stones, in gusts: fine grains, thick ones, and grit that tumbles with them.
			float gale = mix(19.0, 36.0, k.y), gust = 0.62 + 0.38 * sin(t * 0.9 + 2.0 * sin(t * 0.37)), swirl = t * mix(1.6, 4.0, k2.z) + k.z * 6.28;
			vec2 to = normalize(wind.xz + vec2(1e-3, 0.0));
			way = vec3(to.x * gale, mix(-1.6, 1.1, k.z), to.y * gale);
			sway = vec3(0.8 * sin(swirl), 0.7 * sin(swirl * 1.31 + 1.0), 0.8 * cos(swirl));
			flake = 1.0;
			bool grit = k2.x < 0.16;
			vInk = grit ? vec4(0.0, 0.0, 0.25, 0.80) : k2.x < 0.40 ? vec4(0.0, 0.0, 0.95, 0.0) : vec4(1.0, 0.0, 0.0, 0.0);
			thick = grit ? mix(0.0050, 0.0140, k2.y * k2.y) : mix(0.0042, 0.0125, k2.y * k2.y);
			shutter = wind.w * (grit ? 0.16 : 0.42);
			pour = (grit ? 1.15 : 1.60) * gust;
		}
		fall = way;
		vec3 centre = v.position.xyz + v.dir.xyz * part.box * 0.32;
		rel = mod(h * part.box + way * t + sway - centre, part.box) - 0.5 * part.box;
		head = centre + rel;
		pour *= mix(0.45, 1.35, smoothstep(0.25, 0.75, noise2((head.xz - way.xz * t) * 0.045, 303u)));
		if (part.box < 40.0)
			around_cars(head, fall, 0.8, h.y);
	}
	else if (part.seed < 100u)
	{
		// Every drop has its own size: the large ones fall faster and lean less. The wind takes them all along, with its gusts.
		vec3 k0 = rand3(uvec3(gl_InstanceIndex, part.seed, 80u));
		float large = k0.x * k0.x;
		thick = mix(0.0031, 0.0066, large);
		fall = vec3(wind.x * (1.12 - 0.3 * large) + (k0.y - 0.5) * 1.1, -7.4 - 3.4 * large, wind.z * (1.12 - 0.3 * large) + (k0.z - 0.5) * 1.1);
		vec3 where = h * part.box + vec3(drift.x, fall.y * more.x, drift.z) + rides[part.view_index].xyz;
		flake = snow > 0.999 || rand1(uvec3(gl_InstanceIndex, part.seed, 78u)) < snow ? 1.0 : 0.0;
		if (flake > 0.5)
		{
			// Snow is light: it goes where the wind goes, sways as it comes down, and the large flakes come down first.
			vec3 k = rand3(uvec3(gl_InstanceIndex, part.seed, 79u));
			float sway = more.x * mix(0.9, 2.3, k.x) + k.y * 6.283, wide = mix(0.10, 0.42, k.z), slow = mix(0.75, 1.25, h.x);
			fall = vec3(wind.x + cos(sway) * wide * 1.6, -1.35 * slow, wind.z - sin(sway * 0.83) * wide * 1.3);
			where = h * part.box + vec3(drift.x, -drift.y * (h.x < 0.5 ? 1.0 : 1.35), drift.z) + vec3(sin(sway), 0.35 * sin(sway * 2.0 + k.x), cos(sway * 0.83)) * wide;
			thick = mix(0.0042, 0.0125, k.y * k.y * k.y);
			shutter *= mix(0.24, 0.58, rush);
		}
		vec3 centre = v.position.xyz + v.dir.xyz * part.box * 0.32; // most of them ahead
		rel = mod(where - centre, part.box) - 0.5 * part.box;
		head = centre + rel;
		// It comes in thicker and thinner veils that go by with the wind.
		pour = mix(0.55, 1.45, smoothstep(0.25, 0.75, noise2((head.xz - drift.xz) * 0.040, 301u) * 0.65 + noise2((head.xz - drift.xz) * 0.13, 302u) * 0.35));
		if (part.box < 40.0)
			around_cars(head, fall, flake > 0.5 ? 1.0 : 0.42, h.y);
	}
	else if (part.seed >= 300u)
	{
		// Metal on metal. 300 and on: one blow, 320 and on: a car that rubs along something all the time.
		bool rubs = part.seed >= 320u;
		uint i = part.seed - (rubs ? 320u : 300u), kind = uint(gl_InstanceIndex) % 16u, family = uint(gl_InstanceIndex) / 4u;
		uint who = rubs ? i : uint(struck_way[i].w) & 15u, number = rubs ? 0u : uint(struck_way[i].w) >> 4u;
		Car c = car[who];
		vec3 h2 = rand3(uvec3(gl_InstanceIndex, number, 401u)), f = rand3(uvec3(family, number, 402u)), way, place, going;
		float hard, age, life, turn = 0.0;
		if (rubs)
		{
			place = grind[i].xyz; hard = grind[i].w; going = c.forward.xyz * c.position.w;
			way = normalize(c.position.xyz - place + vec3(0.0, 1e-3, 0.0));
			life = mix(0.10, 0.55, h.x * h.x); turn = more.x / life + h2.x; age = fract(turn) * life;
			uint again = uint(int(floor(turn)));
			h2 = rand3(uvec3(gl_InstanceIndex, again, 403u + i)); f = rand3(uvec3(gl_InstanceIndex, again, 412u + i));
			place -= going * age; // where the car was then
			kind = kind == 0u && h2.y < 0.5 ? 0u : 5u;
		}
		else
		{
			place = struck_at[i].xyz; hard = struck_go[i].w; going = struck_go[i].xyz; age = struck_at[i].w; way = -struck_way[i].xyz;
			life = kind == 0u ? mix(0.35, 0.95, h2.x) : kind < 3u ? mix(0.55, 1.25, h2.x) : mix(0.12, 1.15, f.x * f.x) * mix(0.75, 1.0, hard);
		}
		float part_of = age / life;
		if (age < 0.0 || part_of >= 1.0)
			pour = 0.0, head = v.position.xyz - v.dir.xyz * 50.0, fall = vec3(0.0);
		else if (kind == 0u)
		{
			// Dust and paint in a small cloud that the wind of the car pulls out.
			vec3 out_to = way * mix(0.4, 3.0, h2.y) + c.up.xyz * mix(0.2, 1.8, h2.z) + (f - 0.5) * 2.4;
			float slid = (1.0 - exp(-3.0 * age)) / 3.0;
			head = place + (h - 0.5) * 0.4 + going * slid * 0.85 + out_to * slid * 2.0;
			puff = (0.10 + 1.05 * sqrt(part_of)) * mix(0.55, 1.2, h2.x) * (0.45 + 0.35 * hard) * (rubs ? 0.6 : 1.0);
			fall = vec3(0.0);
			pour = smoothstep(0.0, 0.07, part_of) * (1.0 - part_of) * (1.0 - part_of) * mix(0.07, 0.24, hard) * (1.0 - 0.75 * state.z) * (1.0 - 0.6 * snow) * (rubs ? 0.5 : 1.0);
			vInk = vec4(0.0, 0.0, 1.0, 0.0);
		}
		else
		{
			// It goes on with the car, away from what it hit, and up; heavy pieces fly further, small ones are held by the air.
			bool chip = !rubs && kind < 3u;
			vec3 any = f * 2.0 - 1.0, leave = going * mix(0.40, chip ? 0.98 : 0.93, sqrt(f.y));
			leave += way * mix(-0.6, 7.5, h2.x * f.z) * (0.4 + 0.6 * hard) + c.up.xyz * mix(0.4, chip ? 4.2 : 6.5, f.z * f.x) * (0.45 + 0.55 * hard) + any * mix(1.0, 5.0, hard) * (rubs ? 0.45 : 1.0);
			float split = 2.0; // now and then a spark bursts into finer ones
			if (!chip && !rubs && f.z > 0.62)
			{
				split = mix(0.30, 0.65, f.y) * life;
				if (age < split && uint(gl_InstanceIndex) % 4u != 0u)
					split = -1.0;
			}
			float drag = chip ? 0.55 : 1.5, slid = (1.0 - exp(-drag * age)) / drag;
			head = place + (chip ? (h2 - 0.5) * 0.5 : any * 0.06) + leave * slid - vec3(0.0, 4.9 * age * age, 0.0);
			fall = leave * exp(-drag * age) - vec3(0.0, 9.8 * age, 0.0);
			if (split > 0.0 && split < 1.5 && age > split)
			{
				vec3 burst = (h2 - 0.5) * 9.0;
				head += burst * (age - split); fall += burst;
			}
			// The track sends it up again, slower every time.
			vec3 top = c.up.xyz;
			float under = dot(head - c.position.xyz, top) + 0.60;
			if (under < 0.0 && under > -6.0 && distance(head, c.position.xyz) < 28.0)
			{
				head -= top * under * mix(1.18, 1.55, h2.z);
				fall -= top * dot(fall, top) * 1.4;
			}
			ember = 1.0;
			if (chip)
			{
				float spin = age * mix(9.0, 34.0, h2.y) + 6.28 * h2.z, thin = abs(sin(spin));
				thick = mix(0.005, 0.021, h2.x * h2.x * h2.x) * (0.25 + 0.75 * thin);
				thick *= mix(0.40, 1.0, smoothstep(1.0, 6.0, dot(head - v.position.xyz, v.dir.xyz))); // never a plate before the eye
				shutter *= 0.35;
				pour = smoothstep(1.0, 0.75, part_of);
				float bare = fract(h2.x * 91.7 + h2.z * 13.3); // paint, primer, carbon; the third channel is a light grey, the fourth a dark one
				vInk = thin > 0.92 ? vec4(0.60, 0.0, 0.0, 0.55) : bare < 0.40 ? vec4(0.0, 0.0, 0.95, 0.52) : bare < 0.72 ? vec4(0.0, 0.0, 0.80, 0.66) : vec4(0.0, 0.0, 0.3, 0.86); // it shines as it turns its flat side
			}
			else
			{
				float dies = 1.0 - part_of;
				thick = mix(0.0016, 0.0046, h2.z * h2.z) * (split < 1.5 && split > 0.0 && age > split ? 0.6 : 1.0);
				shutter *= 1.05;
				pour = split < 0.0 ? 0.0 : (0.30 + 1.55 * dies) * smoothstep(0.0, 0.22, dies) * (0.75 + 0.25 * sin(more.x * mix(60.0, 170.0, h2.y) + h2.x * 40.0)) * (rubs ? 0.35 + 0.65 * hard : 1.0);
				vInk = vec4(0.0, 1.0, 0.0, 0.0);
			}
		}
	}
	else if (part.seed >= 200u)
	{
		// A blow: the car is pushed away and the water that was on it goes on, in a burst from the side that was struck.
		uint i = part.seed - 200u, kind = uint(gl_InstanceIndex) % 12u; // 0 mist, 1 to 7 the burst, then from all over the paint
		Car c = car[i];
		vec3 k = rand3(uvec3(gl_InstanceIndex, part.seed, uint(hit_at[i].w * 64.0))), k2 = rand3(uvec3(gl_InstanceIndex, part.seed + 50u, uint(hit_at[i].w * 64.0)));
		float hard = hit_go[i].w, life = kind < 1u ? mix(0.30, 0.70, k.x) : mix(0.35, 0.95, k.x), age = more.x - hit_at[i].w - k2.z * 0.05;
		if (age >= 0.0 && age < life)
		{
			float part_of = age / life, drag = kind < 1u ? 2.6 : 0.8;
			vec3 side = cross(c.up.xyz, c.forward.xyz), out_to = hit_way[i].xyz;
			vec3 from = hit_at[i].xyz + (k - 0.5) * 0.7;
			if (kind >= 8u) // all over the paint
				from = hit_at[i].xyz - out_to * dot(out_to, side) * dot(out_to, side) * 1.0 + side * (k2.x - 0.5) * 1.6 + c.forward.xyz * (k2.y - 0.5) * 3.8 + c.up.xyz * (0.1 + 0.3 * k.z);
			vec3 spread = normalize(out_to + (k2 - 0.5) * 1.5 + c.up.xyz * 0.55) * mix(1.2, kind < 1u ? 5.0 : 12.0, k.y) * (0.45 + 0.55 * hard);
			if (kind >= 1u && kind < 8u && k2.x < 0.55) // a sheet that opens like a fan
				spread = normalize(out_to * 0.8 + c.up.xyz * mix(0.15, 1.1, k.y) + c.forward.xyz * (k2.y - 0.5) * 1.9) * mix(5.0, 11.5, k2.z) * (0.45 + 0.55 * hard);
			head = from + hit_go[i].xyz * (1.0 - exp(-drag * age)) / drag + spread * age - vec3(0.0, (kind < 1u ? 1.5 : 4.9) * age * age, 0.0);
			fall = hit_go[i].xyz * exp(-drag * age) + spread - vec3(0.0, 9.8 * age, 0.0);
			shutter *= 0.70;
			thick = mix(0.0022, 0.0080, k.z * k.z * k.z);
			pour = 1.15 * smoothstep(1.0, 0.6, part_of) * min(1.0, hard * 1.6);
			if (snow > 0.5) // powder in place of water
			{
				flake = 1.0;
				thick *= 0.75;
				shutter *= 0.55;
				kind = uint(gl_InstanceIndex) % 4u == 0u ? 0u : kind;
			}
			if (kind < 1u)
			{
				puff = (0.06 + 0.80 * sqrt(part_of)) * mix(0.5, 1.2, k.y) * (0.5 + 0.5 * hard);
				pour = smoothstep(0.0, 0.05, part_of) * (1.0 - part_of) * (1.0 - part_of) * 0.085 * min(1.0, hard * 1.4);
			}
		}
		else
			pour = 0.0, head = v.position.xyz - v.dir.xyz * 50.0, fall = vec3(0.0);
	}
	else
	{
		// Water that a car throws: a fine mist, drops, and what the wind tears from the paint.
		Car c = car[part.seed - 100u];
		uint kind = uint(gl_InstanceIndex) % 8u; // 0 to 2 mist, 3 to 6 drops, 7 from the paint
		if (snow > 0.5 && kind == 3u)
			kind = 0u; // more powder than lumps
		float fast = clamp(c.position.w / 60.0, 0.0, 1.4), life = kind < 3u ? 0.75 : 0.45, turn = more.x / life + h.x;
		float age = fract(turn) * life, part_of = age / life;
		vec3 k = rand3(uvec3(gl_InstanceIndex, part.seed, uint(int(floor(turn))))), side = cross(c.up.xyz, c.forward.xyz);
		float left = h.y < 0.5 ? -1.0 : 1.0;
		vec3 ground = c.position.xyz - c.up.xyz * 0.56 + side * left * 0.72 - c.forward.xyz * (h.z < 0.7 ? 1.25 : -1.25);
		vec3 run = c.forward.xyz * c.position.w;
		float pool = 0.0;
		if (snow < 0.5)
			pool = pool_at((ground - run * age).xz, 0.0) * smoothstep(0.90, 0.97, c.up.y) * (1.0 - covered(ground - run * age));
		else if (extra[part.seed - 100u].z != 0.0)
		{
			// Through a heap: it flies to both sides.
			float s = extra[part.seed - 100u].z, way = s < 0.0 ? -1.0 : 1.0;
			pool = 1.25 * smoothstep(0.03, 0.20, heap_at(abs(s) - way * c.position.w * age, extra[part.seed - 100u].w + way * left * 0.75, float(roads.y) * 0.01)) * (1.0 - covered(ground - run * age));
		}
		vec3 leave, from = ground;
		shutter *= 0.30;
		if (kind < 3u)
		{
			// Over a pool at speed the water opens to both sides and falls on whoever is there.
			leave = run * mix(0.30, 0.62, k.x) + c.up.xyz * mix(0.5, 2.6, k.y) * fast + side * left * mix(-0.4, 1.6, k.z) * fast;
			leave += pool * fast * (side * left * mix(2.0, 9.5, k.z) + c.up.xyz * 1.6 * k.y);
			puff = (0.05 + 0.55 * sqrt(part_of)) * mix(0.6, 1.3, k.x) * (1.0 + pool);
			pour = smoothstep(0.0, 0.10, part_of) * (1.0 - part_of) * (1.0 - part_of) * mix(0.10, mix(0.30, 0.22, snow), pool) * (c.forward.w > 0.0 ? mix(0.55, 0.36, snow) : 1.0);
			from += c.up.xyz * 0.12;
		}
		else if (snow > 0.5)
		{
			// Snow that the wheels tear up: small lumps and powder, thrown up and out.
			flake = 1.0;
			leave = run * mix(0.40, 0.86, k.x) + c.up.xyz * mix(0.4, 3.6, k.y * k.y) * fast + side * left * mix(-0.6, 2.6, k.z) * fast;
			leave += pool * fast * (side * left * mix(2.5, 13.0, k.z) + c.up.xyz * mix(1.5, 7.0, k.x));
			thick = mix(0.0030, 0.0085, k.z * k.x) * (1.0 + 0.8 * pool);
			shutter *= 0.6;
			pour = (0.6 + 1.0 * pool) * smoothstep(1.0, 0.45, part_of);
		}
		else if (kind < 7u)
		{
			leave = run * mix(0.35, 0.80, k.x) + c.up.xyz * mix(0.6, 4.4, k.y * k.y) * fast + side * left * mix(-0.5, 2.4, k.z) * fast;
			leave += pool * fast * (side * left * mix(2.0, 12.0, k.z) + c.up.xyz * 1.5 * k.y);
			thick = mix(0.0035, 0.0085, k.z * k.x) * (1.0 + 0.5 * pool);
			pour = mix(0.55, 1.5, pool) * smoothstep(1.0, 0.7, part_of);
		}
		else
		{
			from = c.position.xyz + c.up.xyz * mix(-0.10, 0.34, k.y) - c.forward.xyz * mix(0.8, 1.9, k.x) + side * mix(-0.85, 0.85, fract(k.z * 13.0));
			leave = run * mix(0.55, 0.92, fract(k.x * 7.0)) + c.up.xyz * mix(0.2, 1.8, fract(k.y * 5.0)) + side * (fract(k.z * 29.0) - 0.5) * 1.6;
			thick = 0.0030;
			pour = fast * smoothstep(1.0, 0.6, part_of);
		}
		head = from - run * age + leave * age - vec3(0.0, (kind < 3u ? 1.6 : 4.9) * age * age, 0.0);
		fall = leave - vec3(0.0, 9.8 * age, 0.0);
		for (uint j = 0u; j < place2.w; j++)
		{
			// It breaks on the other cars.
			vec3 to = head - car[j].position.xyz;
			if (j == part.seed - 100u || dot(to, to) > 7.0)
				continue;
			vec3 across = cross(car[j].up.xyz, car[j].forward.xyz);
			vec3 own = vec3(dot(to, across), dot(to, car[j].up.xyz), dot(to, car[j].forward.xyz));
			if (abs(own.x) < 1.0 && abs(own.y) < 0.75 && abs(own.z) < 2.3)
			{
				head += across * (own.x < 0.0 ? -1.0 - own.x : 1.0 - own.x) * 1.05 + car[j].up.xyz * k.x * 0.8;
				fall = run * 0.9 + vec3(0.0, 3.0 * k.y, 0.0);
				thick *= 1.8;
			}
		}
		pour *= c.up.w;
	}
	gl_Position = vec4(2.0, 2.0, 2.0, 1.0);
	vPlace = vec3(0.0);
	vStrong = 0.0;
	vPuff = vec2(puff, h.z * 40.0);
	vec2 corner = vec2(gl_VertexIndex & 1, gl_VertexIndex >> 1);
	if (part.seed < 100u)
	{
		// Every drop asks for itself: none falls in a closed place, and from inside one the rain is still seen beyond its mouth.
		bool deep = airs && space.x > 2.5 && space.x < 3.5; // the embers of the temple are thickest down in its tunnels
		if (dot(head - v.position.xyz, v.dir.xyz) <= 0.0 || (!deep && sheltered(head)))
			return;
		if (!deep) pour *= 1.0 - v.speed.w * smoothstep(34.0, 14.0, distance(head, v.position.xyz)); // in a closed place, also where its ceiling was never seen
		pour *= airs ? 1.0 : flake > 0.5 ? 1.25 : mix(1.7, 1.0, smoothstep(4.0, 25.0, length(v.speed.xyz))); // while everybody waits for the start the drops are short, and would hardly be seen
	}
	float dots = (v.port.w - v.port.y) * size.y / (v.frustum.z - v.frustum.w); // of the working picture for a metre at distance 1
	if (puff > 0.0)
	{
		vec3 a = project(v, head);
		if (a.z < 0.7)
			return;
		vec2 at = a.xy * size.xy + (corner * 2.0 - 1.0) * puff * dots / a.z / vec2(cloud.w, 1.0);
		gl_Position = vec4(at * size.zw * 2.0 - 1.0, 0.5, 1.0);
		vPlace = vec3(corner * 2.0 - 1.0, a.z);
		vStrong = part.strong * pour * smoothstep(1.2, 4.0, a.z);
		return;
	}
	bool drop = part.seed < 100u && flake < 0.5 && !airs;
	vec3 way = (fall - v.speed.xyz * (drop ? rides[part.view_index].w : 1.0)) * shutter;
	float len = length(way);
	if (drop && len < 0.42)
		way *= 0.42 / max(len, 1e-3), len = 0.42;
	way *= min(1.0, (dart ? (space.x > 3.5 ? 9.0 + 9.0 * space.y : 9.0) : ember > 0.5 ? mix(0.10, 0.75, 1.0 - vInk.w) : flake > 0.5 ? mix(0.5, part.seed < 100u ? 1.3 : 0.42, rush) : 2.2) / max(len, 1e-3));
	vec3 tail = head - way;
	float near_a = dot(head - v.position.xyz, v.dir.xyz), near_b = dot(tail - v.position.xyz, v.dir.xyz);
	if (max(near_a, near_b) < 0.7)
		return;
	if (near_a < 0.6) head = mix(tail, head, (near_b - 0.6) / max(near_b - near_a, 1e-3));
	if (near_b < 0.6) tail = mix(head, tail, (near_a - 0.6) / max(near_a - near_b, 1e-3));
	vec3 a = project(v, head), b = project(v, tail);
	vec2 pa = a.xy * size.xy, pb = b.xy * size.xy;
	vec2 along = (pb - pa) * vec2(cloud.w, 1.0);
	float long_now = length(along);
	along = long_now > 0.01 ? along / long_now : vec2(0.0, 1.0);
	float w = mix(a.z, b.z, corner.y);
	float real = thick * dots / w; // half its width, in dots of the working picture
	if (ember > 0.5)
		real = min(real, size.y * (vInk.w > 0.5 ? 0.0090 : 0.0014)); // a line of light stays a line, however near it is
	if (flake > 0.5)
		real = min(real, size.y * (part.seed < 100u ? 0.0036 : 0.0022)); // close to the eye it is out of focus, never a ball
	float half_width = max(real, flake > 0.5 ? 0.80 : 0.62);
	if (dart)
	{
		vec2 from = (a.xy - 0.5 * (v.port.xy + v.port.zw)) / (v.port.zw - v.port.xy) + vec2(0.0, 0.08);
		pour *= mix(0.06, 1.0, smoothstep(0.12, 0.52, length(from * vec2(1.0, 0.85)))); // the way ahead stays clear
		real = min(real, size.y * 0.0017); half_width = max(real, 0.60);
	}
	if (drop)
	{
		// Water takes the light of what is behind it, and little of it when it goes by fast; the way ahead stays clear.
		vec2 from = (a.xy - 0.5 * (v.port.xy + v.port.zw)) / (v.port.zw - v.port.xy) + vec2(0.0, 0.08);
		pour *= mix(1.0, mix(0.45, 1.0, smoothstep(0.08, 0.40, length(from * vec2(1.0, 0.85)))), rush);
		real = min(real, size.y * 0.0021); half_width = max(real, 0.62); // close to the eye never a bar
	}
	if (flake > 0.5)
	{
		// A soft round flake, drawn out only as far as it goes while the picture is taken.
		float reach_a = max(min(thick * dots / a.z, size.y * (part.seed < 100u ? 0.0036 : 0.0022)), 0.80);
		vPuff = vec2(-1.0, clamp(1.6 * reach_a / (long_now + 3.2 * reach_a), 0.02, 0.5));
		pour *= mix(1.0, 0.50, smoothstep(1.5, 16.0, long_now / reach_a));
		if (part.seed < 100u && rush > 0.0)
		{
			// The way ahead stays clear: what is seen of the speed goes by at the sides.
			vec2 from = (a.xy - 0.5 * (v.port.xy + v.port.zw)) / (v.port.zw - v.port.xy) + vec2(0.0, 0.08);
			pour *= mix(1.0, mix(0.22, 1.0, smoothstep(0.10, 0.46, length(from * vec2(1.0, 0.85)))), rush);
		} // what goes past fast is seen less
	}
	vec2 side = vec2(-along.y, along.x) / vec2(cloud.w, 1.0) * half_width * 1.6;
	vec2 at = mix(pa, pb, corner.y) + side * (corner.x * 2.0 - 1.0) + (corner.y * 2.0 - 1.0) * along / vec2(cloud.w, 1.0) * (flake > 0.5 ? half_width * 1.6 : 0.5);
	gl_Position = vec4(at * size.zw * 2.0 - 1.0, 0.5, 1.0);
	vPlace = vec3(corner.x * 2.0 - 1.0, corner.y, w);
	vec3 border = abs(rel) / (0.5 * part.box);
	float inside = smoothstep(1.0, 0.8, max(border.x, max(border.y, border.z)));
	vStrong = part.strong * inside * min(1.0, real / (flake > 0.5 ? 0.80 : 0.62)) * (flake > 0.5 ? (part.seed < 100u ? smoothstep(0.7, 2.6, w) * 1.35 : smoothstep(2.2, 6.5, w) * 1.2) : smoothstep(0.6, 1.8, w)) * (0.55 + 0.45 * h.y) * pour;
}
