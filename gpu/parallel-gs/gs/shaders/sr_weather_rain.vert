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
	if (part.seed < 100u)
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
		if (dot(head - v.position.xyz, v.dir.xyz) <= 0.0 || sheltered(head))
			return;
		pour *= 1.0 - v.speed.w * smoothstep(34.0, 14.0, distance(head, v.position.xyz)); // in a closed place, also where its ceiling was never seen
		pour *= flake > 0.5 ? 1.25 : mix(1.7, 1.0, smoothstep(4.0, 25.0, length(v.speed.xyz))); // while everybody waits for the start the drops are short, and would hardly be seen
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
	bool drop = part.seed < 100u && flake < 0.5;
	vec3 way = (fall - v.speed.xyz * (drop ? rides[part.view_index].w : 1.0)) * shutter;
	float len = length(way);
	if (drop && len < 0.42)
		way *= 0.42 / max(len, 1e-3), len = 0.42;
	way *= min(1.0, (ember > 0.5 ? mix(0.10, 0.75, 1.0 - vInk.w) : flake > 0.5 ? mix(0.5, part.seed < 100u ? 1.3 : 0.42, rush) : 2.2) / max(len, 1e-3));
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
