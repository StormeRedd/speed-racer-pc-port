#version 450
// SPDX-License-Identifier: LGPL-3.0+
#extension GL_EXT_shader_16bit_storage : require
#include "sr_weather.h"
layout(location = 0) in vec2 vAt;
layout(location = 1) flat in vec4 vWhat;
layout(location = 2) flat in vec2 vTurn;
layout(location = 0) out vec4 oWater; // which way its skin leans, how much water, how large the drops are
layout(location = 1) out vec4 oWhite; // the wet way behind a drop; snow, how bright it is, ice in it

// A star of ice with six arms, each with small ones at its sides.
float star(vec2 p, float turn, float n)
{
	float a = atan(p.y, p.x) + turn, r = length(p);
	a = abs(mod(a, 1.0471976) - 0.5235988);
	vec2 q = vec2(cos(a), sin(a)) * r; // along an arm and beside it
	float arm = smoothstep(0.060, 0.018, q.y) * step(r, 0.96);
	for (int k = 0; k < 3; k++)
	{
		float from = 0.26 + 0.22 * float(k) + 0.06 * n, len = 0.30 - 0.07 * float(k);
		vec2 b = q - vec2(from, 0.0);
		float along = dot(b, vec2(0.5, 0.8660254)), beside = abs(dot(b, vec2(0.8660254, -0.5)));
		arm = max(arm, smoothstep(0.050, 0.014, beside) * step(0.0, along) * step(along, len));
	}
	return max(arm, smoothstep(0.17, 0.10, r));
}
void main()
{
	oWater = oWhite = vec4(0.0);
	float d = dot(vAt, vAt), strong = vWhat.y;
	if (d >= 1.0)
		discard;
	if (vWhat.x < 0.5) // water
	{
		float w = (1.0 - d) * (1.0 - d) * strong;
		vec2 n = vAt * 1.565;
		oWater = vec4(vec2(vTurn.x * n.x - vTurn.y * n.y, vTurn.y * n.x + vTurn.x * n.y) * w, w, w * vWhat.w);
	}
	else if (vWhat.x < 1.5) // where one has run
		oWhite.x = (1.0 - vAt.x * vAt.x) * smoothstep(1.0, 0.55, abs(vAt.y)) * strong;
	else // a flake: loose and white, with a star of ice in it; it melts from its rim
	{
		float n = vWhat.z, r = sqrt(d), melted = 1.0 - strong;
		float ragged = 0.62 + 0.42 * (noise2(vAt * 2.4 + n * 17.0, 701u) - 0.5) + 0.30 * (noise2(vAt * 6.0 + n * 31.0, 702u) - 0.5);
		float loose = noise2(vAt * 9.0 + n * 53.0, 703u), clump = smoothstep(ragged, ragged - 0.40, r + melted * 0.70) * (0.55 + 0.45 * smoothstep(0.25, 0.65, loose + 0.25 * (1.0 - r)));
		float ice = fract(n * 7.31) > 0.45 ? star(vAt * (1.0 + 0.5 * melted), n * 6.0, fract(n * 3.7)) * smoothstep(0.55, 0.25, melted) : 0.0;
		float cover = clamp(max(clump, ice * 0.90), 0.0, 1.0);
		oWhite = vec4(0.0, cover, cover * (0.72 + 0.34 * loose), ice * cover);
	}
}
