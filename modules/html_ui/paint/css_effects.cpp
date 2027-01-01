/**************************************************************************/
/*  css_effects.cpp                                                       */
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

#include "css_effects.h"

namespace HtmlUI {

// Every effect reads the element's picture as screen_texture (premultiplied), takes it back to straight alpha, and writes straight alpha, as
// the outline example in tests/shader_css does. The uniforms are the ones the `-godot-effect` shorthand writes (style/style_shorthand.cpp);
// html_size is what UV spans (the border box and the margin round it), html_box the border box inside it, html_scale the device pixels
// to a CSS px.
static const char *const COMMON = R"(
shader_type canvas_item;
uniform sampler2D screen_texture : hint_screen_texture, repeat_disable, filter_linear;
uniform vec2 html_size;
uniform vec4 html_box;
uniform float html_scale = 1.0;
vec4 pic(vec2 p_uv) { return texture(screen_texture, p_uv); }
vec4 straight(vec4 p_premultiplied) {
	return vec4(p_premultiplied.a > 0.0001 ? p_premultiplied.rgb / p_premultiplied.a : vec3(0.0), p_premultiplied.a);
}
)";

// glow(<radius> <color>): the picture's alpha blurred out to the radius, in the colour, under the picture.
static const char *const GLOW = R"(
uniform float radius = 4.0;
uniform vec4 glow_color : source_color = vec4(1.0, 0.8, 0.0, 1.0);
void fragment() {
	vec4 c = pic(SCREEN_UV);
	if (radius <= 0.001) {
		COLOR = straight(c);
	} else {
		vec2 px = SCREEN_PIXEL_SIZE * html_scale;
		float sum = 0.0;
		for (int ring = 1; ring <= 4; ring++) {
			float f = float(ring) / 4.0;
			for (int i = 0; i < 16; i++) {
				float a = (float(i) + 0.5 * float(ring)) / 16.0 * 6.2831853;
				sum += pic(SCREEN_UV + vec2(cos(a), sin(a)) * f * radius * px).a;
			}
		}
		// Half of the taps are on the picture at its edge: the glow is full there and fades out to the radius.
		float glow = pow(clamp(sum / 64.0 * 2.4, 0.0, 1.0), 0.75) * glow_color.a;
		float alpha = c.a + glow * (1.0 - c.a);
		vec3 rgb = c.rgb + glow_color.rgb * glow * (1.0 - c.a);
		COLOR = vec4(alpha > 0.0001 ? rgb / alpha : glow_color.rgb, alpha);
	}
}
)";

// dissolve(<progress> <edge colour>): the picture burns away along a noise field; 0 is whole, 1 is gone.
static const char *const DISSOLVE = R"(
uniform float progress = 0.0;
uniform vec4 edge_color : source_color = vec4(1.0, 0.45, 0.1, 1.0);
float hash(vec2 p) {
	vec3 p3 = fract(vec3(p.xyx) * 0.1031);
	p3 += dot(p3, p3.yzx + 33.33);
	return fract((p3.x + p3.y) * p3.z);
}
float noise(vec2 p) {
	vec2 i = floor(p);
	vec2 f = fract(p);
	f = f * f * (3.0 - 2.0 * f);
	return mix(mix(hash(i), hash(i + vec2(1.0, 0.0)), f.x), mix(hash(i + vec2(0.0, 1.0)), hash(i + vec2(1.0, 1.0)), f.x), f.y);
}
void fragment() {
	vec4 c = straight(pic(SCREEN_UV));
	vec2 px = UV * html_size;
	float n = noise(px / 10.0) * 0.65 + noise(px / 3.5) * 0.35;
	float edge = 0.08;
	float t = progress * (1.0 + edge);
	float alive = step(t, n);
	float band = alive * (1.0 - smoothstep(t, t + edge, n)) * step(0.0001, progress);
	COLOR = vec4(mix(c.rgb, edge_color.rgb, band * edge_color.a), c.a * alive);
}
)";

// shine(<position> <colour>): a diagonal band of light sweeps across the border box; 0 is just before it, 1 just past it.
static const char *const SHINE = R"(
uniform float position = 0.0;
uniform vec4 shine_color : source_color = vec4(1.0, 1.0, 1.0, 0.7);
void fragment() {
	vec4 c = straight(pic(SCREEN_UV));
	vec2 p = (UV * html_size - html_box.xy) / max(html_box.zw, vec2(1.0));
	float d = (p.x + p.y * 0.4) / 1.4;
	float width = 0.22;
	float centre = position * (1.0 + 2.0 * width) - width;
	float band = 1.0 - smoothstep(0.0, width, abs(d - centre));
	COLOR = vec4(min(c.rgb + shine_color.rgb * band * shine_color.a, vec3(1.0)), c.a);
}
)";

// colorize(<amount>): 0 is the picture in greys, 1 is its own colours.
static const char *const COLORIZE = R"(
uniform float amount = 1.0;
void fragment() {
	vec4 c = straight(pic(SCREEN_UV));
	float g = dot(c.rgb, vec3(0.299, 0.587, 0.114));
	COLOR = vec4(mix(vec3(g), c.rgb, clamp(amount, 0.0, 1.0)), c.a);
}
)";

// crt(<strength>): dark scan lines every third px, a red and blue fringe a pixel either side, and a darker edge; 0 leaves the picture as it is.
static const char *const CRT = R"(
uniform float strength = 1.0;
void fragment() {
	vec2 px = SCREEN_PIXEL_SIZE * html_scale;
	vec4 m = straight(pic(SCREEN_UV));
	vec4 l = straight(pic(SCREEN_UV - vec2(px.x, 0.0) * strength));
	vec4 r = straight(pic(SCREEN_UV + vec2(px.x, 0.0) * strength));
	vec3 rgb = vec3(r.a > 0.01 ? r.r : m.r, m.g, l.a > 0.01 ? l.b : m.b);
	vec2 box = (UV * html_size - html_box.xy) / max(html_box.zw, vec2(1.0));
	float scan = 0.5 + 0.5 * cos(UV.y * html_size.y * 2.0943951);
	float vignette = 1.0 - 0.3 * strength * pow(length((box - 0.5) * 1.5), 2.5);
	rgb *= (1.0 - 0.3 * strength * scan) * clamp(vignette, 0.0, 1.0);
	rgb *= 1.0 + 0.1 * strength;
	COLOR = vec4(min(rgb, vec3(1.0)), m.a);
}
)";

String html_ui_effect_shader_code(const String &p_name) {
	const char *body = nullptr;
	if (p_name == "glow") {
		body = GLOW;
	} else if (p_name == "dissolve") {
		body = DISSOLVE;
	} else if (p_name == "shine") {
		body = SHINE;
	} else if (p_name == "colorize") {
		body = COLORIZE;
	} else if (p_name == "crt") {
		body = CRT;
	}
	return body ? String(COMMON) + String(body) : String();
}

void html_ui_effect_shader_codes(Vector<Pair<String, String>> &r_codes) {
	for (const char *name : { "glow", "dissolve", "shine", "colorize", "crt" }) {
		r_codes.push_back(Pair<String, String>(String("html_ui_effect_") + name, html_ui_effect_shader_code(name)));
	}
}

} // namespace HtmlUI
