#version 450
// SPDX-License-Identifier: LGPL-3.0+
// Speed Racer port: what lies on the lens of the camera. Water is drawn as soft hills that add up, so that drops that touch flow into one.
layout(set = 0, binding = 1, std140) uniform Glass
{
	vec4 head;        // width of the picture for its height
	uvec4 bead[1000]; // place; half its size across and along; which way it lies and how strong it is; what it is and a number of its own
} glass;
layout(location = 0) out vec2 vAt;
layout(location = 1) flat out vec4 vWhat; // what, how strong, a number of its own, how large
layout(location = 2) flat out vec2 vTurn;
void main()
{
	uvec4 b = glass.bead[gl_InstanceIndex];
	vec2 centre = unpackUnorm2x16(b.x) * 1.5 - 0.25, half_ = unpackHalf2x16(b.y), lies = unpackHalf2x16(b.z), what = unpackHalf2x16(b.w);
	vec2 corner = vec2(gl_VertexIndex & 1, gl_VertexIndex >> 1) * 2.0 - 1.0, q = corner * half_ * (what.x < 0.5 ? 1.565 : 1.0); // where the hill is as high as the edge of the drop
	vTurn = vec2(cos(lies.x), sin(lies.x));
	vec2 at = centre + vec2(vTurn.x * q.x - vTurn.y * q.y, vTurn.y * q.x + vTurn.x * q.y) / vec2(glass.head.x, 1.0);
	gl_Position = vec4(at * 2.0 - 1.0, 0.5, 1.0);
	vAt = corner;
	vWhat = vec4(what.x, lies.y, what.y, sqrt(half_.x * half_.y));
}
