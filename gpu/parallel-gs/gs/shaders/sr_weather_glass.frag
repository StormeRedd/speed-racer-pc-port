#version 450
// SPDX-License-Identifier: LGPL-3.0+
#extension GL_EXT_shader_16bit_storage : require
#include "sr_weather.h"
layout(location = 0) in vec2 vAt;
layout(location = 1) flat in vec4 vWhat;
layout(location = 2) flat in vec2 vTurn;
layout(location = 0) out vec4 oWater; // which way its skin leans, how much water, how large the drops are
layout(location = 1) out vec4 oWhite; // the wet way behind a drop; snow, how bright it is, ice in it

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
	else // a flake, out of focus as all that touches a lens: a loose white clump that melts from its rim (the stars with six arms looked drawn)
	{
		float n = vWhat.z, r = sqrt(d), melted = 1.0 - strong;
		float ragged = 0.62 + 0.42 * (noise2(vAt * 2.4 + n * 17.0, 701u) - 0.5) + 0.30 * (noise2(vAt * 6.0 + n * 31.0, 702u) - 0.5);
		float loose = noise2(vAt * 9.0 + n * 53.0, 703u), clump = smoothstep(ragged + 0.10, ragged - 0.62, r + melted * 0.70) * (0.55 + 0.45 * smoothstep(0.25, 0.65, loose + 0.25 * (1.0 - r)));
		float cover = clamp(clump, 0.0, 1.0) * 0.62;
		oWhite = vec4(0.0, cover, cover * (0.80 + 0.26 * loose), 0.0);
	}
}
