/**************************************************************************/
/*  gi_common.inc                                                         */
/**************************************************************************/
/*                         This file is part of:                          */
/*                             GODOT ENGINE                               */
/*                        https://godotengine.org                         */
/**************************************************************************/
/* Copyright (c) 2014-present Godot Engine contributors (see AUTHORS.md). */
/* Copyright (c) 2007-2014 Juan Linietsky, Ariel Manzur.                  */
/*                                                                        */
/* Permission is hereby granted, free of charge, to any person obtaining  */
/* a copy of this software and associated documentation files (the        */
/* "Software"), to deal in the Software without restriction, including    */
/* without limitation the rights to use, copy, modify, merge, publish,    */
/* distribute, sublicense, and/or sell copies of the Software, and to     */
/* permit persons to whom the Software is furnished to do so, subject to  */
/* the following conditions:                                              */
/*                                                                        */
/* The above copyright notice and this permission notice shall be         */
/* included in all copies or substantial portions of the Software.        */
/*                                                                        */
/* THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND,        */
/* EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF     */
/* MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. */
/* IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY   */
/* CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT,   */
/* TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE      */
/* SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.                 */
/**************************************************************************/

// Shared by the probe's compute shaders (included, never imported on its own: the extension is not a shader's).
// One push constant block for every pass, so the GDScript side builds the same 64 bytes each time.
layout(push_constant, std430) uniform Params {
	ivec2 size; // texture size, padded so that every cascade tiles it exactly
	ivec2 content; // the GI resolution the scene is drawn in (size minus padding)
	int cascade; // the cascade this dispatch computes (cascade pass)
	int num_cascades;
	float l0; // length of cascade 0's ray interval, in GI pixels
	int steps; // march samples per interval
	int bilinear_fix; // 0: hardware bilinear merge, 1: four reprojected rays per merge
	int scene; // 0: fixture, 1: one emitter in empty space
	int rays; // reference: rays per point
	int mode; // cascade pass: 0 fixed steps, 1 sphere tracing on the jump flood field, 2 one pixel steps (capped at 512)
	ivec2 aux; // sample and reference: the validation point grid; output: output size
	ivec2 pad1;
}
pc;

const float TAU = 6.28318530718;

// Marches the capture texture (rgb = radiance a surface sends back, a = opacity) from a to b in n steps and returns the
// radiance gathered in rgb and the transmittance left in a. Outside the content nothing emits and nothing blocks.
vec4 march(sampler2D cap, vec2 a, vec2 b, int n) {
	vec3 rad = vec3(0.0);
	float T = 1.0;
	vec2 d = (b - a) / float(n);
	vec2 p = a + d * 0.5;
	vec2 inv = 1.0 / vec2(pc.size);
	vec2 lim = vec2(pc.content);
	for (int i = 0; i < n; i++) {
		if (p.x < 0.0 || p.y < 0.0 || p.x >= lim.x || p.y >= lim.y) {
			break;
		}
		vec4 s = textureLod(cap, p * inv, 0.0);
		rad += T * s.rgb; // the capture is premultiplied
		T *= 1.0 - s.a;
		if (T < 0.01) {
			T = 0.0;
			break;
		}
		p += d;
	}
	return vec4(rad, T);
}
