#version 450
// SPDX-License-Identifier: LGPL-3.0+
#extension GL_EXT_shader_16bit_storage : require
#extension GL_EXT_samplerless_texture_functions : require
#include "sr_weather.h"

layout(set = 0, binding = 3) uniform sampler2D uDepth;
layout(location = 0) in vec3 vPlace;
layout(location = 1) flat in float vStrong;
layout(location = 2) flat in vec2 vPuff;
layout(location = 3) flat in vec4 vInk;
layout(location = 0) out vec4 oRain; // water or snow, sparks, dust, chips
void main()
{
	if (vPuff.x > 0.0)
	{
		float gap = texelFetch(uDepth, ivec2(gl_FragCoord.xy), 0).x - vPlace.z, r = 1.0 - dot(vPlace.xy, vPlace.xy);
		if (r <= 0.0 || gap <= -vPuff.x)
			discard;
		oRain = vInk * vStrong * r * r * (0.35 + 1.3 * noise2(vPlace.xy * 2.6 + vPuff.y, 41u)) * smoothstep(-vPuff.x, vPuff.x, gap);
		return;
	}
	if (texelFetch(uDepth, ivec2(gl_FragCoord.xy), 0).x < vPlace.z)
		discard;
	if (vPuff.x < 0.0)
	{
		float end = max(1.0 - min(vPlace.y, 1.0 - vPlace.y) / vPuff.y, 0.0), r = vPlace.x * vPlace.x + end * end;
		if (r >= 1.0)
			discard;
		oRain = vInk * vStrong * (1.0 - r) * (1.0 - 0.35 * r); // soft all the way out
		return;
	}
	float across = 1.0 - vPlace.x * vPlace.x;
	float ends = smoothstep(0.0, 0.25, vPlace.y) * smoothstep(1.0, 0.55, vPlace.y);
	if (vInk.w > 0.5) // a chip: a small plate with hard edges
	{
		oRain = vInk * vStrong * smoothstep(1.0, 0.80, abs(vPlace.x)) * smoothstep(0.0, 0.10, vPlace.y) * smoothstep(1.0, 0.90, vPlace.y);
		return;
	}
	if (vInk.y > 0.5) // a spark: hottest where it is now, with a tail that cools
	{
		oRain = vInk * vStrong * across * across * smoothstep(0.0, 0.06, vPlace.y) * pow(1.0 - vPlace.y, 1.3);
		return;
	}
	oRain = vInk * vStrong * across * ends;
}
