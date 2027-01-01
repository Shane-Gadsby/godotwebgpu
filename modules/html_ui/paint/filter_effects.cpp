/**************************************************************************/
/*  filter_effects.cpp                                                    */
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

#include "filter_effects.h"

namespace HtmlUI {

namespace {

// The standard deviations of two blurs in a row add in quadrature.
float quadrature(float p_a, float p_b) {
	return Math::sqrt(p_a * p_a + p_b * p_b);
}

void set_matrix(float r_stage[20], const float p_m[9], float p_offset = 0.0f) {
	for (int i = 0; i < 20; i++) {
		r_stage[i] = 0.0f;
	}
	for (int row = 0; row < 3; row++) {
		for (int col = 0; col < 3; col++) {
			r_stage[row * 4 + col] = p_m[row * 3 + col];
		}
		r_stage[16 + row] = p_offset;
	}
	r_stage[3 * 4 + 3] = 1.0f; // alpha passes through
}

} // namespace

bool html_ui_filter_color_matrix(const FilterFunction &p_function, float r_stage[20]) {
	const float a = p_function.amount;
	switch (p_function.kind) {
		case FilterFunction::BRIGHTNESS: {
			const float m[9] = { a, 0, 0, 0, a, 0, 0, 0, a };
			set_matrix(r_stage, m);
			return a != 1.0f;
		}
		case FilterFunction::CONTRAST: {
			const float m[9] = { a, 0, 0, 0, a, 0, 0, 0, a };
			set_matrix(r_stage, m, 0.5f - 0.5f * a);
			return a != 1.0f;
		}
		case FilterFunction::GRAYSCALE: {
			const float v = 1.0f - CLAMP(a, 0.0f, 1.0f);
			const float m[9] = {
				0.2126f + 0.7874f * v, 0.7152f - 0.7152f * v, 0.0722f - 0.0722f * v,
				0.2126f - 0.2126f * v, 0.7152f + 0.2848f * v, 0.0722f - 0.0722f * v,
				0.2126f - 0.2126f * v, 0.7152f - 0.7152f * v, 0.0722f + 0.9278f * v
			};
			set_matrix(r_stage, m);
			return v != 1.0f;
		}
		case FilterFunction::SEPIA: {
			const float v = 1.0f - CLAMP(a, 0.0f, 1.0f);
			const float m[9] = {
				0.393f + 0.607f * v, 0.769f - 0.769f * v, 0.189f - 0.189f * v,
				0.349f - 0.349f * v, 0.686f + 0.314f * v, 0.168f - 0.168f * v,
				0.272f - 0.272f * v, 0.534f - 0.534f * v, 0.131f + 0.869f * v
			};
			set_matrix(r_stage, m);
			return v != 1.0f;
		}
		case FilterFunction::SATURATE: {
			const float m[9] = {
				0.213f + 0.787f * a, 0.715f - 0.715f * a, 0.072f - 0.072f * a,
				0.213f - 0.213f * a, 0.715f + 0.285f * a, 0.072f - 0.072f * a,
				0.213f - 0.213f * a, 0.715f - 0.715f * a, 0.072f + 0.928f * a
			};
			set_matrix(r_stage, m);
			return a != 1.0f;
		}
		case FilterFunction::HUE_ROTATE: {
			const float rad = Math::deg_to_rad(a);
			const float c = Math::cos(rad);
			const float s = Math::sin(rad);
			const float m[9] = {
				0.213f + c * 0.787f - s * 0.213f, 0.715f - c * 0.715f - s * 0.715f, 0.072f - c * 0.072f + s * 0.928f,
				0.213f - c * 0.213f + s * 0.143f, 0.715f + c * 0.285f + s * 0.140f, 0.072f - c * 0.072f - s * 0.283f,
				0.213f - c * 0.213f - s * 0.787f, 0.715f - c * 0.715f + s * 0.715f, 0.072f + c * 0.928f + s * 0.072f
			};
			set_matrix(r_stage, m);
			return Math::fmod(a, 360.0f) != 0.0f;
		}
		case FilterFunction::INVERT: {
			const float v = CLAMP(a, 0.0f, 1.0f);
			const float k = 1.0f - 2.0f * v;
			const float m[9] = { k, 0, 0, 0, k, 0, 0, 0, k };
			set_matrix(r_stage, m, v);
			return v != 0.0f;
		}
		case FilterFunction::OPACITY: {
			const float m[9] = { 1, 0, 0, 0, 1, 0, 0, 0, 1 };
			set_matrix(r_stage, m);
			r_stage[3 * 4 + 3] = CLAMP(a, 0.0f, 1.0f);
			return CLAMP(a, 0.0f, 1.0f) != 1.0f;
		}
		default:
			return false;
	}
}

bool html_ui_compile_filters(const Vector<FilterFunction> &p_list, FilterSpec &r_spec, float r_margin[4]) {
	r_spec = FilterSpec();
	for (int i = 0; i < 4; i++) {
		r_margin[i] = 0.0f;
	}
	bool convolved = false; // a blur or shadow has been seen: colour functions after it run on the result
	float sigma = 0.0f;
	bool any = false;
	LocalVector<float> pre; // 20 floats per stage
	LocalVector<float> post;
	LocalVector<int> ops; // the shadows' indices, and the post stages' (OP_STAGE + index among the post stages for now)
	for (const FilterFunction &f : p_list) {
		switch (f.kind) {
			case FilterFunction::URL:
			case FilterFunction::SHADER:
				break;
			case FilterFunction::BLUR:
				if (f.amount > 0.0f) {
					convolved = true;
					any = true;
					sigma = quadrature(sigma, f.amount); // it blurs the whole picture, shadows already cast and those still to come
				}
				break;
			case FilterFunction::DROP_SHADOW:
				convolved = true;
				any = true;
				if (r_spec.shadow_count < FilterSpec::MAX_SHADOWS) {
					const int s = r_spec.shadow_count++;
					r_spec.shadow_params[s][0] = f.offset_x;
					r_spec.shadow_params[s][1] = f.offset_y;
					r_spec.shadow_params[s][2] = f.amount;
					r_spec.shadow_color[s] = f.color;
					ops.push_back(s);
				} else {
					print_verbose("html_ui: more than four drop-shadow() filters on one element: the rest are left out.");
				}
				break;
			default: {
				float stage[20] = {};
				if (!html_ui_filter_color_matrix(f, stage)) {
					break;
				}
				any = true;
				if (convolved) {
					ops.push_back(FilterSpec::OP_STAGE + (int)post.size() / 20);
				}
				LocalVector<float> &dest = convolved ? post : pre;
				for (int i = 0; i < 20; i++) {
					dest.push_back(stage[i]);
				}
			} break;
		}
	}
	if (!any) {
		return false;
	}
	const int pre_count = MIN((int)pre.size() / 20, FilterSpec::MAX_STAGES);
	const int post_count = MIN((int)post.size() / 20, FilterSpec::MAX_STAGES - pre_count);
	for (int i = 0; i < pre_count * 20; i++) {
		r_spec.stages[i] = pre[i];
	}
	for (int i = 0; i < post_count * 20; i++) {
		r_spec.stages[pre_count * 20 + i] = post[i];
	}
	r_spec.pre_count = pre_count;
	r_spec.post_count = post_count;
	for (int op : ops) {
		if (op >= FilterSpec::OP_STAGE) {
			const int index = op - FilterSpec::OP_STAGE;
			if (index >= post_count) {
				continue; // past the stages that fit
			}
			op = FilterSpec::OP_STAGE + pre_count + index;
		}
		if (r_spec.op_count < FilterSpec::MAX_OPS) {
			r_spec.ops[r_spec.op_count++] = op;
		}
	}
	r_spec.sigma = sigma;
	// How far the result reaches: three standard deviations of everything that blurs it on every side (the blur and all the shadows'
	// blurs add in quadrature), and the shadows' offsets, each of which can move the picture further out.
	float total2 = sigma * sigma;
	for (int s = 0; s < r_spec.shadow_count; s++) {
		total2 += r_spec.shadow_params[s][2] * r_spec.shadow_params[s][2];
	}
	const float reach = Math::ceil(Math::sqrt(total2) * 3.0f);
	r_margin[0] = r_margin[1] = r_margin[2] = r_margin[3] = reach;
	for (int s = 0; s < r_spec.shadow_count; s++) {
		const float ox = r_spec.shadow_params[s][0];
		const float oy = r_spec.shadow_params[s][1];
		r_margin[0] += MAX(-ox, 0.0f);
		r_margin[1] += MAX(-oy, 0.0f);
		r_margin[2] += MAX(ox, 0.0f);
		r_margin[3] += MAX(oy, 0.0f);
	}
	r_spec.mipmaps = Math::sqrt(total2) > 1.5f;
	return true;
}

uint64_t html_ui_hash_filter_spec(const FilterSpec &p_spec) {
	uint64_t h = 0xCBF29CE484222325ULL;
	auto mix = [&](const void *p_data, size_t p_size) {
		const uint8_t *b = (const uint8_t *)p_data;
		for (size_t i = 0; i < p_size; i++) {
			h = (h ^ b[i]) * 0x100000001B3ULL;
		}
	};
	mix(&p_spec.pre_count, sizeof(int));
	mix(&p_spec.post_count, sizeof(int));
	mix(p_spec.stages, sizeof(float) * (p_spec.pre_count + p_spec.post_count) * 20);
	mix(&p_spec.sigma, sizeof(float));
	mix(&p_spec.shadow_count, sizeof(int));
	mix(p_spec.shadow_params, sizeof(p_spec.shadow_params));
	mix(p_spec.shadow_color, sizeof(p_spec.shadow_color));
	mix(&p_spec.op_count, sizeof(int));
	mix(p_spec.ops, sizeof(p_spec.ops));
	mix(&p_spec.rect, sizeof(Rect2));
	mix(p_spec.radii, sizeof(p_spec.radii));
	mix(p_spec.clip_rect, sizeof(p_spec.clip_rect));
	mix(p_spec.clip_radii, sizeof(p_spec.clip_radii));
	mix(&p_spec.strength, sizeof(float));
	return h;
}

uint64_t html_ui_filter_material_key(const FilterSpec &p_spec) {
	// Everything _apply_filter() puts in a material: the whole spec but where the rect lies (the rect's size is the rect_size uniform; its
	// position is only in the group's own rect).
	uint64_t h = 0xCBF29CE484222325ULL;
	auto mix = [&](const void *p_data, size_t p_size) {
		const uint8_t *b = (const uint8_t *)p_data;
		for (size_t i = 0; i < p_size; i++) {
			h = (h ^ b[i]) * 0x100000001B3ULL;
		}
	};
	mix(&p_spec.pre_count, sizeof(int));
	mix(&p_spec.post_count, sizeof(int));
	mix(p_spec.stages, sizeof(p_spec.stages));
	mix(&p_spec.sigma, sizeof(float));
	mix(&p_spec.shadow_count, sizeof(int));
	mix(p_spec.shadow_params, sizeof(p_spec.shadow_params));
	mix(p_spec.shadow_color, sizeof(p_spec.shadow_color));
	mix(&p_spec.op_count, sizeof(int));
	mix(p_spec.ops, sizeof(p_spec.ops));
	mix(&p_spec.rect.size, sizeof(Size2));
	mix(p_spec.radii, sizeof(p_spec.radii));
	mix(p_spec.clip_rect, sizeof(p_spec.clip_rect));
	mix(p_spec.clip_radii, sizeof(p_spec.clip_radii));
	mix(&p_spec.strength, sizeof(float));
	return h;
}

uint64_t html_ui_hash_viewport_spec(const ViewportSpec &p_spec) {
	uint64_t h = 0xCBF29CE484222325ULL;
	auto mix = [&](const void *p_data, size_t p_size) {
		const uint8_t *b = (const uint8_t *)p_data;
		for (size_t i = 0; i < p_size; i++) {
			h = (h ^ b[i]) * 0x100000001B3ULL;
		}
	};
	mix(&p_spec.rect, sizeof(Rect2));
	mix(&p_spec.transform, sizeof(Transform2D));
	mix(&p_spec.opacity, sizeof(float));
	mix(&p_spec.blend, sizeof(uint8_t));
	mix(&p_spec.inherited, sizeof(float));
	if (p_spec.filter >= 0) {
		mix(&p_spec.filter_hash, sizeof(uint64_t));
	}
	for (const ViewportStage &st : p_spec.stages) {
		mix(&st.filter, sizeof(int));
		mix(&st.material, sizeof(int));
		mix(&st.rect, sizeof(Rect2));
		mix(&st.hash, sizeof(uint64_t));
	}
	{
		const uint8_t quiet = p_spec.is_static ? 1 : 0; // (rendered once per change, not every frame: task 720)
		mix(&quiet, 1);
	}
	if (p_spec.projected) {
		mix(p_spec.matrix, sizeof(p_spec.matrix));
		mix(&p_spec.resolution, sizeof(float));
		const uint8_t one = 1;
		mix(&one, 1);
		const uint8_t is_static = p_spec.is_static ? 1 : 0;
		mix(&is_static, 1);
		if (!p_spec.piece.is_empty()) {
			mix(p_spec.piece.ptr(), sizeof(Vector3) * p_spec.piece.size());
		}
		if (p_spec.share_id != 0) {
			mix(&p_spec.share_id, sizeof(uint64_t));
			const uint8_t user = p_spec.share_user ? 1 : 0;
			mix(&user, 1);
		}
	}
	return h;
}

// ---- The shaders ----

static const char *FILTER_SHADER = R"(
shader_type canvas_item;
render_mode unshaded@RENDER_MODE@;

uniform sampler2D screen_texture : hint_screen_texture, repeat_disable, filter_linear_mipmap;
uniform vec2 rect_size = vec2(1.0);
uniform float sigma = 0.0;
uniform int pre_count = 0;
uniform int post_count = 0;
uniform vec4 stages[40];
uniform int shadow_count = 0;
uniform vec4 shadow_params[4];
uniform vec4 shadow_color[4];
uniform int op_count = 0;
uniform float fops[12]; // after the picture: a shadow's index, or 16 + the index of a colour stage
uniform vec4 radii = vec4(0.0);
uniform float strength = 1.0;
uniform float lod_var[8];
uniform vec4 clip_box = vec4(0.0); // the element's own rounded overflow clip: x, y, width, height in px from the drawn rect's corner (width 0: none)
uniform vec4 clip_rad = vec4(0.0);

const bool BACKDROP = @BACKDROP@;

vec4 stage_apply(int i, vec4 c) {
	vec4 r0 = stages[i * 5];
	vec4 r1 = stages[i * 5 + 1];
	vec4 r2 = stages[i * 5 + 2];
	vec4 r3 = stages[i * 5 + 3];
	vec4 o = stages[i * 5 + 4];
	return clamp(vec4(dot(r0, c), dot(r1, c), dot(r2, c), dot(r3, c)) + o, 0.0, 1.0);
}

// The colour stages first..first+count on a premultiplied colour.
vec4 grade(vec4 p, int first, int count) {
	if (count <= 0) {
		return p;
	}
	vec4 c = p;
	if (c.a > 0.0) {
		c.rgb /= c.a;
	}
	for (int i = 0; i < count; i++) {
		c = stage_apply(first + i, c);
	}
	return vec4(c.rgb * c.a, c.a);
}

// How much of the picture the element's own rounded overflow clip lets through at p px (inside the drawn rect). The engine's canvas
// groups do not nest, so a clip inside the group is a rectangle and this makes it round. Every read uses it, whatever mip level the
// blur reads (a level is the rectangle's picture blurred, and a texel the rounded clip leaves out is zeroed here, so the corners stay
// round on Mobile and Compatibility, which read level 1 for a 3 px blur where Forward+ reads level 0, and on every renderer for a larger one).
float clip_cov(vec2 p, float k) {
	if (clip_box.z <= 0.0) {
		return 1.0;
	}
	vec2 hs = clip_box.zw * 0.5;
	vec2 c = p - clip_box.xy - hs;
	float r = c.x < 0.0 ? (c.y < 0.0 ? clip_rad.x : clip_rad.w) : (c.y < 0.0 ? clip_rad.y : clip_rad.z);
	r = min(r, min(hs.x, hs.y));
	vec2 q = abs(c) - hs + vec2(r);
	float d = length(max(q, vec2(0.0))) + min(max(q.x, q.y), 0.0) - r;
	return clamp(0.5 - d * k, 0.0, 1.0);
}

vec2 mirror01(vec2 u) {
	vec2 m = mod(u, vec2(2.0));
	return mix(m, vec2(2.0) - m, step(vec2(1.0), m));
}

// Where in the screen texture the point p px away from this fragment is. A backdrop filter mirrors points past the border box back
// into it (Chrome does too), so the edge of the panel does not bleed in what is outside.
vec2 spos(vec2 uv0, vec2 suv0, vec2 px, vec2 p, mat2 to_uv, mat2 to_px) {
	if (BACKDROP) {
		vec2 uvp = mirror01(uv0 + to_uv * p);
		return suv0 + (to_px * (uvp - uv0)) * px;
	}
	return suv0 + p * px;
}

// One bilinear fetch standing in for two neighbouring texels of a row, on the raster path: its weight (x) and its offset from the centre (y, in
// texels). Fetch j reads texels 2j and 2j + 1, counted from the first texel read, which is `back` texels before the centre.
vec2 grid_tap(float j, float back, float inv2) {
	float d0 = 2.0 * j - back;
	float d1 = d0 + 1.0;
	float g0 = exp(-d0 * d0 * inv2);
	float g1 = exp(-d1 * d1 * inv2);
	float w = g0 + g1;
	return vec2(w, d0 + g1 / max(w, 1e-12));
}

// The same on the compute path, whose taps are laid out around the centre: fetch j (negative before it) stands for the texels 2|j| - 1 and 2|j|.
vec2 pair_tap(int j, float inv2) {
	if (j == 0) {
		return vec2(1.0, 0.0);
	}
	float i1 = float(2 * abs(j) - 1);
	float i2 = i1 + 1.0;
	float g1 = exp(-i1 * i1 * inv2);
	float g2 = exp(-i2 * i2 * inv2);
	return vec2(g1 + g2, sign(float(j)) * (i1 * g1 + i2 * g2) / (g1 + g2));
}

// A Gaussian blur of standard deviation s px (screen), centred p px from this fragment, of the stage-graded picture. A mip level of
// the picture is already blurred (the engine blurs each level as it makes it: lod_var is the variance, px^2, of level i), and the rest
// of the blur is a small Gaussian kernel over that level.
//
// The compute path's levels (Forward+) are blurred by about two of their own texels, so they read smoothly between texels: the level
// whose blur is the largest not over s is read, with up to 13 bilinear taps a side standing in for pairs of texels.
//
// The raster path's levels (Mobile and Compatibility) are blurred by less than one, so each is visibly a grid of squares, and a few
// spread-out bilinear taps leave that grid in the result (a blurred dot comes out square, an edge in stairs: task 749, part four).
// There the level is kept fine against the blur (its texel at most 0.7 of s, or level 1; under 12 px as wide as s itself, which the
// shape check in tests/blur_table passes and costs a third to a sixth of the fetches, but not under a rounded clip, which is applied at
// each fetch and streaks when they are that far apart) and the Gaussian is taken at the texel
// centres, with its centre between them: the sum is then the same smooth function wherever the fragment falls on the level's grid.
// Two neighbouring texels are one bilinear fetch (their weighted middle), so 3 sigma to each side takes k fetches a side,
// k = ceil(3 sigma in texels), and the corners of the square, under 0.2% of the weight each, are left out: 4 to 46 fetches.
//
// Level 0 is the picture itself, for a blur the first level overshoots.
vec4 gauss(vec2 uv0, vec2 suv0, vec2 px, vec2 p, float s, int first, int count, mat2 to_uv, mat2 to_px, vec2 rect_px, float k) {
	// k comes from derivatives and is 1 only to within a few parts in 10^7: without this a blur of exactly 8 or 12 px took one level in
	// some columns and another in the next, in stripes. Just below a step, so such a blur reads the finer level.
	s = round(s * 64.0) / 64.0 - 1.0 / 128.0;
	if (s < 0.25) {
		return grade(textureLod(screen_texture, spos(uv0, suv0, px, p, to_uv, to_px), 0.0), first, count) * clip_cov((uv0 + to_uv * p) * rect_px, k);
	}
	bool grid = lod_var[1] < 6.0; // the raster path's levels
	float texel = max(s * (s < 12.0 && clip_box.z <= 0.0 ? 1.0 : 0.7), 2.0); // the widest texel the raster path reads
	int lvl = 0;
	for (int i = 1; i < 8; i++) {
		if (lod_var[i] <= s * s && (!grid || exp2(float(i)) <= texel)) {
			lvl = i;
		}
	}
	float flvl = float(lvl);
	float scale = exp2(flvl);
	// The level's variance includes the bilinear read between its texels (scale^2 / 6 on average), which taps at texel centres do not do.
	float own = grid && lvl > 0 ? lod_var[lvl] - scale * scale / 6.0 : lod_var[lvl];
	float sl = sqrt(max(s * s - own, 0.0)) / scale; // what is left to blur, in texels of the level
	// The level's picture is blurred already but its clip edge is not (the taps below blur that by the rest of s only), so the edge is
	// softened by what the level did: the slope of a Gaussian edge of that deviation, 0.4 per px, where level 0's is a pixel wide.
	float kc = k * 0.4 / max(sqrt(lod_var[lvl]), 0.4);
	if (sl < 0.3) {
		vec4 one = grade(textureLod(screen_texture, spos(uv0, suv0, px, p, to_uv, to_px), flvl), first, count);
		return one * clip_cov((uv0 + to_uv * p) * rect_px, kc);
	}
	// The kernel: n fetches along x and along y. Each fetch's weight and offset are worked out where it is read, never kept in arrays: with four
	// float[13] the shader cost 2.4 ms more for a full 1080p blur on a GTX 1080, for the same fetches (task 809), and Microsoft's shader compiler
	// (every browser's WebGL 2 on Windows) unrolled the loops around them and took two minutes to link the program (task 983; 0.4 s without).
	int n;
	int pairs = 0; // of texels each side of the centre, on the compute path: radius 3 sl
	float inv2 = 0.5 / (sl * sl);
	float least = 0.0; // a fetch of less weight than this is left out
	vec2 back = vec2(0.0); // the raster path: from the first texel read to the centre, in texels
	vec2 unit = vec2(1.0); // and a texel of the level, in screen px
	if (grid) {
		n = clamp(int(ceil(sl * 3.0)), 1, 12); // two texels each
		vec2 size = max(floor(vec2(textureSize(screen_texture, 0)) / scale), vec2(1.0)); // the level's
		vec2 centre = spos(uv0, suv0, px, p, to_uv, to_px) * size - 0.5; // in texels, whole numbers at their centres
		back = fract(centre) + float(n - 1);
		unit = 1.0 / (size * px);
		vec2 total = vec2(0.0);
		for (int j = 0; j < 12; j++) {
			if (j >= n) {
				break;
			}
			total += vec2(grid_tap(float(j), back.x, inv2).x, grid_tap(float(j), back.y, inv2).x);
		}
		least = 0.002 * total.x * total.y;
	} else {
		pairs = clamp(int(ceil(sl * 1.5)), 1, 6);
		n = 2 * pairs + 1;
	}
	vec4 acc = vec4(0.0);
	float zsum = 0.0;
	for (int iy = 0; iy < 13; iy++) {
		if (iy >= n) {
			break;
		}
		vec2 ty; // the row's weight and its offset from p in screen px
		if (grid) {
			ty = grid_tap(float(iy), back.y, inv2);
			ty.y *= unit.y;
		} else {
			ty = pair_tap(iy - pairs, inv2);
			ty.y *= scale;
		}
		for (int ix = 0; ix < 13; ix++) {
			if (ix >= n) {
				break;
			}
			vec2 tx;
			if (grid) {
				tx = grid_tap(float(ix), back.x, inv2);
				tx.y *= unit.x;
			} else {
				tx = pair_tap(ix - pairs, inv2);
				tx.y *= scale;
			}
			float w = tx.x * ty.x;
			if (w < least) {
				continue;
			}
			vec2 tp2 = p + vec2(tx.y, ty.y);
			vec4 smp = grade(textureLod(screen_texture, spos(uv0, suv0, px, tp2, to_uv, to_px), flvl), first, count);
			smp *= clip_cov((uv0 + to_uv * tp2) * rect_px, kc);
			acc += w * smp;
			zsum += w;
		}
	}
	return acc / zsum;
}

void fragment() {
	vec2 dx = dFdx(UV);
	vec2 dy = dFdy(UV);
	mat2 to_uv = mat2(dx, dy); // a step of one screen pixel, as a step in the quad's UV
	mat2 to_px = mat2(vec2(1.0, 0.0), vec2(0.0, 1.0));
	if (abs(dx.x * dy.y - dx.y * dy.x) > 1e-14) {
		to_px = inverse(to_uv);
	}
	float k = 1.0 / max(rect_size.x * length(vec2(dx.x, dy.x)), 1e-9); // screen pixels per layout pixel
	vec2 uv0 = UV;
	vec2 suv0 = SCREEN_UV;
	vec2 px = SCREEN_PIXEL_SIZE;

	// Each shadow is cast by everything before it in the list, so a shadow of a shadow is the picture moved by both offsets and
	// blurred by both: one picture per set of shadows it has passed through (R[m], bit j set: shadow j), made by the same taps,
	// then the list is walked: a colour stage grades every picture, a shadow lays itself under each picture that has not passed
	// through it yet, from the picture that has.
	vec4 R[16];
	int sets = 1 << shadow_count;
	for (int m = 0; m < 16; m++) {
		if (m >= sets) {
			break;
		}
		vec2 off = vec2(0.0);
		float s2 = sigma * sigma;
		for (int j = 0; j < 4; j++) {
			if (j < shadow_count && ((m >> j) & 1) == 1) {
				off += shadow_params[j].xy;
				s2 += shadow_params[j].z * shadow_params[j].z;
			}
		}
		R[m] = gauss(uv0, suv0, px, -(to_px * (off / rect_size)), sqrt(s2) * k, 0, pre_count, to_uv, to_px, rect_size, k);
	}
	int done = 0; // the shadows already laid
	for (int o = 0; o < 12; o++) {
		if (o >= op_count) {
			break;
		}
		int op = int(fops[o]);
		if (op >= 16) {
			for (int m = 0; m < 16; m++) {
				if (m >= sets) {
					break;
				}
				R[m] = grade(R[m], op - 16, 1);
			}
		} else {
			vec4 sc = shadow_color[op];
			int bit = 1 << op;
			for (int m = 0; m < 16; m++) {
				if (m >= sets) {
					break;
				}
				if ((m & (bit | done)) == 0) {
					R[m] += vec4(sc.rgb * sc.a, sc.a) * R[m | bit].a * (1.0 - R[m].a);
				}
			}
			done |= bit;
		}
	}
	vec4 res = R[0];
	if (BACKDROP) {
		vec4 orig = textureLod(screen_texture, suv0, 0.0);
		vec2 p = uv0 * rect_size;
		vec2 hs = rect_size * 0.5;
		float r = p.x < hs.x ? (p.y < hs.y ? radii.x : radii.w) : (p.y < hs.y ? radii.y : radii.z);
		r = min(r, min(hs.x, hs.y));
		vec2 q = abs(p - hs) - hs + vec2(r);
		float d = length(max(q, vec2(0.0))) + min(max(q.x, q.y), 0.0) - r;
		float cov = clamp(0.5 - d * k, 0.0, 1.0) * strength;
		COLOR = mix(orig, res, cov);
	} else {
		if (res.a > 0.0) {
			res.rgb /= res.a;
		}
		COLOR *= res;
	}
}
)";

String html_ui_filter_shader_code(bool p_backdrop) {
	String code = FILTER_SHADER;
	code = code.replace("@RENDER_MODE@", p_backdrop ? ", blend_disabled" : "");
	code = code.replace("@BACKDROP@", p_backdrop ? "true" : "false");
	return code;
}

// Compositing and Blending 1: the picture of a viewport layer (premultiplied, what the layer drew) over the backdrop, which is the
// copy of the render target the engine made just before (screen_texture). Written over the target, so no blending is left to the
// pipeline: the result is the premultiplied composite, with the blend function applied where both have colour.
static const char *BLEND_FUNCTIONS = R"(
float lum(vec3 c) {
	return dot(c, vec3(0.3, 0.59, 0.11));
}

vec3 clip_color(vec3 c) {
	float l = lum(c);
	float n = min(min(c.r, c.g), c.b);
	float x = max(max(c.r, c.g), c.b);
	if (n < 0.0) {
		c = l + (c - l) * l / (l - n);
	}
	if (x > 1.0) {
		c = l + (c - l) * (1.0 - l) / (x - l);
	}
	return c;
}

vec3 set_lum(vec3 c, float l) {
	return clip_color(c + (l - lum(c)));
}

float sat(vec3 c) {
	return max(max(c.r, c.g), c.b) - min(min(c.r, c.g), c.b);
}

vec3 set_sat(vec3 c, float s) {
	float mx = max(max(c.r, c.g), c.b);
	float mn = min(min(c.r, c.g), c.b);
	if (mx > mn) {
		return (c - mn) * s / (mx - mn);
	}
	return vec3(0.0);
}

float hard_light(float cb, float cs) {
	if (cs <= 0.5) {
		return cb * 2.0 * cs;
	}
	float s2 = 2.0 * cs - 1.0;
	return cb + s2 - cb * s2;
}

float soft_light(float cb, float cs) {
	if (cs <= 0.5) {
		return cb - (1.0 - 2.0 * cs) * cb * (1.0 - cb);
	}
	float d = cb <= 0.25 ? ((16.0 * cb - 12.0) * cb + 4.0) * cb : sqrt(cb);
	return cb + (2.0 * cs - 1.0) * (d - cb);
}

float blend_channel(int m, float cb, float cs) {
	if (m == 1) {
		return cb * cs;
	} else if (m == 2) {
		return cb + cs - cb * cs;
	} else if (m == 3) {
		return hard_light(cs, cb);
	} else if (m == 4) {
		return min(cb, cs);
	} else if (m == 5) {
		return max(cb, cs);
	} else if (m == 6) {
		if (cb <= 0.0) {
			return 0.0;
		}
		return cs >= 1.0 ? 1.0 : min(1.0, cb / (1.0 - cs));
	} else if (m == 7) {
		if (cb >= 1.0) {
			return 1.0;
		}
		return cs <= 0.0 ? 0.0 : 1.0 - min(1.0, (1.0 - cb) / cs);
	} else if (m == 8) {
		return hard_light(cb, cs);
	} else if (m == 9) {
		return soft_light(cb, cs);
	} else if (m == 10) {
		return abs(cb - cs);
	} else if (m == 11) {
		return cb + cs - 2.0 * cb * cs;
	}
	return cs;
}

vec3 blend(int m, vec3 cb, vec3 cs) {
	if (m == 12) {
		return set_lum(set_sat(cs, sat(cb)), lum(cb));
	} else if (m == 13) {
		return set_lum(set_sat(cb, sat(cs)), lum(cb));
	} else if (m == 14) {
		return set_lum(cs, lum(cb));
	} else if (m == 15) {
		return set_lum(cb, lum(cs));
	}
	return vec3(blend_channel(m, cb.r, cs.r), blend_channel(m, cb.g, cs.g), blend_channel(m, cb.b, cs.b));
}
)";

static const char *BLEND_SHADER_HEAD = R"(
shader_type canvas_item;
render_mode unshaded, blend_disabled;

uniform sampler2D picture : filter_linear, repeat_disable;
uniform sampler2D screen_texture : hint_screen_texture, repeat_disable, filter_nearest;
uniform int blend_mode = 0;
uniform float opacity = 1.0;
)";

static const char *BLEND_SHADER_BODY = R"(
void fragment() {
	vec4 p = texture(picture, UV) * opacity; // premultiplied
	vec4 b = textureLod(screen_texture, SCREEN_UV, 0.0); // premultiplied
	if (blend_mode == 16) { // plus-lighter
		COLOR = min(p + b, vec4(1.0));
	} else {
		float sa = p.a;
		float ba = b.a;
		vec3 cs = sa > 0.0 ? p.rgb / sa : vec3(0.0);
		vec3 cb = ba > 0.0 ? b.rgb / ba : vec3(0.0);
		vec3 mixed = blend_mode == 0 ? cs : blend(blend_mode, cb, cs);
		COLOR = vec4(p.rgb * (1.0 - ba) + b.rgb * (1.0 - sa) + sa * ba * mixed, sa + ba - sa * ba);
	}
}
)";

// The picture of a viewport layer drawn into a canvas group: premultiplied, over what the group holds, faded by the item's alpha.
static const char *PICTURE_SHADER = R"(
shader_type canvas_item;
render_mode unshaded, blend_premul_alpha;

uniform sampler2D picture : filter_linear, repeat_disable;

void fragment() {
	COLOR = texture(picture, UV) * COLOR.a;
}
)";

String html_ui_picture_shader_code() {
	return String(PICTURE_SHADER);
}

String html_ui_blend_shader_code() {
	return String(BLEND_SHADER_HEAD) + String(BLEND_FUNCTIONS) + String(BLEND_SHADER_BODY);
}

String html_ui_blend_functions_code() {
	return String(BLEND_FUNCTIONS);
}

} // namespace HtmlUI
