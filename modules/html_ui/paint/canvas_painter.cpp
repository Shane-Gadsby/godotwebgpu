/**************************************************************************/
/*  canvas_painter.cpp                                                    */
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

#include "canvas_painter.h"

#include "core/io/image.h"
#include "servers/rendering/rendering_server.h"
#include "servers/text/text_server.h"

namespace HtmlUI {

// The single canvas shader every painted box goes through. See the comment on CanvasPainter for why.
//
// Data layout of one op row: 64 floats = 16 "vec4 slots" (slot k = floats 4k..4k+3), each float stored as the four bytes
// of its IEEE bits in one RGBA8 texel. Slot 15.x is the op kind: 0 box, 1 shadow, 2 gradient.
//   box:      0 centre+half size, 1 radii TL.xy TR.xy, 2 radii BR.xy BL.xy, 3 border widths t r b l, 4 background,
//             5..8 border colours t r b l, 9 border styles t r b l
//   shadow:   0..2 the blurred shape (centre+half, radii), 3 colour, 4 (sigma, inset, 0, 0), 5..7 the mask shape
//   gradient: 0..2 clip shape, 3 (gradient kind, repeating, stop count, 0), 4 tile rect, 5 parameters, 6 (repeat x, repeat y,
//             first stop, last stop), 7..10 stop positions; the NEXT row holds the stop colours, one per texel.
static const char *PAINTER_SHADER = R"(
shader_type canvas_item;

uniform sampler2D ops : filter_nearest, repeat_disable;

varying flat vec2 v_op;
varying flat vec4 v_mod;
varying vec2 v_pos;

void vertex() {
	v_op = UV;
	v_mod = COLOR;
	v_pos = VERTEX;
}

float fl(ivec2 b, int i) {
	uvec4 t = uvec4(texelFetch(ops, b + ivec2(i, 0), 0) * 255.0 + vec4(0.5));
	return uintBitsToFloat(t.x | (t.y << 8u) | (t.z << 16u) | (t.w << 24u));
}

vec4 f(ivec2 b, int slot) {
	return vec4(fl(b, slot * 4), fl(b, slot * 4 + 1), fl(b, slot * 4 + 2), fl(b, slot * 4 + 3));
}

float comp(vec4 v, int i) {
	if (i == 0) {
		return v.x;
	}
	if (i == 1) {
		return v.y;
	}
	if (i == 2) {
		return v.z;
	}
	return v.w;
}

vec4 over(vec4 src, vec4 dst) {
	float a = src.a + dst.a * (1.0 - src.a);
	if (a <= 0.0) {
		return vec4(0.0);
	}
	return vec4((src.rgb * src.a + dst.rgb * dst.a * (1.0 - src.a)) / a, a);
}

// Signed distance to a rounded rectangle with elliptical corners (negative inside). p is relative to the centre, hs the half
// size, r this quadrant's corner radii. The ellipse corner uses the gradient-normalised approximation.
float sd_corner_box(vec2 p, vec2 hs, vec2 r) {
	vec2 a = abs(p);
	vec2 q = a - (hs - r);
	if (r.x <= 0.01 || r.y <= 0.01) {
		return max(a.x - hs.x, a.y - hs.y);
	}
	if (q.x > 0.0 && q.y > 0.0) {
		float k0 = length(q / r);
		float k1 = length(q / (r * r));
		return k0 * (k0 - 1.0) / max(k1, 0.000001);
	}
	return max(q.x - r.x, q.y - r.y);
}

vec2 pick_radius(vec2 p, vec4 r1, vec4 r2) {
	if (p.x < 0.0) {
		if (p.y < 0.0) {
			return r1.xy;
		}
		return r2.zw;
	}
	if (p.y < 0.0) {
		return r1.zw;
	}
	return r2.xy;
}

float shape_sd(vec2 pos, vec4 s, vec4 r1, vec4 r2) {
	vec2 p = pos - s.xy;
	return sd_corner_box(p, s.zw, pick_radius(p, r1, r2));
}

float cov(float d, float aa) {
	return clamp(0.5 - d / aa, 0.0, 1.0);
}

vec4 draw_box(ivec2 b, float aa) {
	vec4 s = f(b, 0);
	vec4 r1 = f(b, 1);
	vec4 r2 = f(b, 2);
	vec4 bw = f(b, 3);
	vec4 bg = f(b, 4);
	float cov_o = cov(shape_sd(v_pos, s, r1, r2), aa);
	vec4 col = vec4(bg.rgb, bg.a * cov_o);
	if (bw.x + bw.y + bw.z + bw.w > 0.0) {
		vec4 is = vec4(s.x + 0.5 * (bw.w - bw.y), s.y + 0.5 * (bw.x - bw.z), s.z - 0.5 * (bw.w + bw.y), s.w - 0.5 * (bw.x + bw.z));
		vec4 ir1 = max(vec4(r1.x - bw.w, r1.y - bw.x, r1.z - bw.y, r1.w - bw.x), vec4(0.0));
		vec4 ir2 = max(vec4(r2.x - bw.y, r2.y - bw.z, r2.z - bw.w, r2.w - bw.z), vec4(0.0));
		float cov_i = 0.0;
		if (is.z > 0.0 && is.w > 0.0) {
			cov_i = cov(shape_sd(v_pos, is, ir1, ir2), aa);
		}
		float band = cov_o * (1.0 - cov_i);
		if (band > 0.0) {
			vec2 tl = s.xy - s.zw;
			vec2 br = s.xy + s.zw;
			float rt = bw.x > 0.0 ? (v_pos.y - tl.y) / bw.x : 1000000.0;
			float rr = bw.y > 0.0 ? (br.x - v_pos.x) / bw.y : 1000000.0;
			float rb = bw.z > 0.0 ? (br.y - v_pos.y) / bw.z : 1000000.0;
			float rl = bw.w > 0.0 ? (v_pos.x - tl.x) / bw.w : 1000000.0;
			int side = 0;
			float m = rt;
			if (rr < m) {
				side = 1;
				m = rr;
			}
			if (rb < m) {
				side = 2;
				m = rb;
			}
			if (rl < m) {
				side = 3;
				m = rl;
			}
			float u = clamp(m, 0.0, 1.0);
			float w = comp(bw, side);
			float along = (side == 0 || side == 2) ? v_pos.x - tl.x : v_pos.y - tl.y;
			vec4 bc = f(b, 5 + side);
			int st = int(comp(f(b, 9), side) + 0.5);
			float sc = 1.0;
			if (st == 3) {
				float period = max(6.0 * w, 6.0);
				float e = period * 0.25 - abs(mod(along, period) - period * 0.25);
				sc = clamp(0.5 + e / aa, 0.0, 1.0);
			} else if (st == 4) {
				float dd = length(vec2(mod(along, 2.0 * w) - w, (u - 0.5) * w));
				sc = clamp(0.5 + (0.5 * w - dd) / aa, 0.0, 1.0);
			} else if (st == 5) {
				if (w >= 3.0 && u > 0.3333 && u < 0.6667) {
					sc = 0.0;
				}
			} else if (st >= 6) {
				bool dark = false;
				if (st == 6) {
					dark = u < 0.5;
				} else if (st == 7) {
					dark = u >= 0.5;
				} else if (st == 8) {
					dark = (side == 0 || side == 3);
				} else {
					dark = (side == 1 || side == 2);
				}
				if (dark) {
					bc.rgb *= 0.55;
				}
			}
			col = over(vec4(bc.rgb, bc.a * band * sc), col);
		}
	}
	return col;
}

vec4 draw_shadow(ivec2 b, float aa) {
	vec4 s0 = f(b, 0);
	vec4 r1 = f(b, 1);
	vec4 r2 = f(b, 2);
	vec4 c = f(b, 3);
	vec4 prm = f(b, 4);
	vec4 s1 = f(b, 5);
	vec4 q1 = f(b, 6);
	vec4 q2 = f(b, 7);
	float sigma = max(prm.x, aa * 0.5);
	float d0 = shape_sd(v_pos, s0, r1, r2);
	float g = 1.0 / (1.0 + exp(clamp(1.702 * d0 / sigma, -30.0, 30.0)));
	float m = cov(shape_sd(v_pos, s1, q1, q2), aa);
	float a = prm.y > 0.5 ? (1.0 - g) * m : g * (1.0 - m);
	return vec4(c.rgb, c.a * a);
}

vec4 stop_color(ivec2 b, int i) {
	ivec2 q = b + ivec2(0, 1);
	return f(q, i);
}

float stop_pos(ivec2 b, int i) {
	return comp(f(b, 7 + i / 4), i - (i / 4) * 4);
}

vec4 gradient_at(ivec2 b, float t, int n) {
	float p0 = stop_pos(b, 0);
	vec4 c0 = stop_color(b, 0);
	if (t <= p0) {
		return c0;
	}
	for (int i = 1; i < 16; i++) {
		if (i >= n) {
			break;
		}
		float p1 = stop_pos(b, i);
		vec4 c1 = stop_color(b, i);
		if (t <= p1) {
			float k = (p1 - p0) <= 0.000001 ? 1.0 : (t - p0) / (p1 - p0);
			vec4 a = vec4(c0.rgb * c0.a, c0.a);
			vec4 d = vec4(c1.rgb * c1.a, c1.a);
			vec4 mixed = mix(a, d, k);
			if (mixed.a <= 0.0) {
				return vec4(0.0);
			}
			return vec4(mixed.rgb / mixed.a, mixed.a);
		}
		p0 = p1;
		c0 = c1;
	}
	return c0;
}

vec4 draw_gradient(ivec2 b, float aa) {
	vec4 s = f(b, 0);
	vec4 r1 = f(b, 1);
	vec4 r2 = f(b, 2);
	vec4 hd = f(b, 3);
	vec4 tile = f(b, 4);
	vec4 prm = f(b, 5);
	vec4 rp = f(b, 6);
	float clip = cov(shape_sd(v_pos, s, r1, r2), aa);
	vec2 lp = v_pos - tile.xy;
	if (rp.x > 0.5) {
		lp.x = mod(lp.x, tile.z);
	} else if (lp.x < 0.0 || lp.x > tile.z) {
		return vec4(0.0);
	}
	if (rp.y > 0.5) {
		lp.y = mod(lp.y, tile.w);
	} else if (lp.y < 0.0 || lp.y > tile.w) {
		return vec4(0.0);
	}
	float t = 0.0;
	int kind = int(hd.x + 0.5);
	if (kind == 0) {
		t = dot(lp - tile.zw * 0.5, prm.xy) / max(prm.z, 0.0001) + 0.5;
	} else if (kind == 1) {
		t = length((lp - prm.xy) / max(prm.zw, vec2(0.0001)));
	} else {
		float ang = atan(lp.x - prm.x, -(lp.y - prm.y));
		t = (ang - prm.z) / 6.28318530718;
		t = t - floor(t);
	}
	if (hd.y > 0.5) {
		float span = max(rp.w - rp.z, 0.000001);
		t = rp.z + mod(t - rp.z, span);
	}
	vec4 col = gradient_at(b, t, int(hd.z + 0.5));
	col.a *= clip;
	return col;
}

void fragment() {
	if (v_op.x >= 2.0) {
		ivec2 sz = textureSize(ops, 0);
		ivec2 b = ivec2(floor((v_op - vec2(4.0, 0.0)) * vec2(sz) + vec2(0.5)));
		float aa = max(0.5 * (length(dFdx(v_pos)) + length(dFdy(v_pos))), 0.0001);
		int kind = int(fl(b, 60) + 0.5);
		vec4 res;
		if (kind == 0) {
			res = draw_box(b, aa);
		} else if (kind == 1) {
			res = draw_shadow(b, aa);
		} else {
			res = draw_gradient(b, aa);
		}
		COLOR = res * v_mod;
	}
}
)";

// The shader of a rounded clip's mask item. A canvas group in CLIP_ONLY mode composites its children through the OWNER's draw:
// with no material the engine uses its own clip shader (the owner's alpha masks the group's picture), but a custom material
// replaces that shader, so the owner's own shape was drawn on top and the children never appeared. This variant is the painter
// shader with the engine's clip-children body: the colour is the group's picture (screen texture), the alpha the rounded
// shape's coverage. It is a separate shader because using the screen texture makes the engine copy the back buffer for every
// item that has the material.
static String mask_shader_code() {
	String code = PAINTER_SHADER;
	code = code.replace("uniform sampler2D ops : filter_nearest, repeat_disable;", "uniform sampler2D ops : filter_nearest, repeat_disable;\nuniform sampler2D screen_texture : hint_screen_texture, repeat_disable, filter_nearest;");
	code = code.replace("COLOR = res * v_mod;", "COLOR = vec4(textureLod(screen_texture, SCREEN_UV, 0.0).rgb, res.a * v_mod.a);");
	return code;
}

static RID shared_shader;
static RID shared_mask_shader;

static RID get_shared_shader() {
	if (!shared_shader.is_valid() && RenderingServer::get_singleton()) {
		shared_shader = RenderingServer::get_singleton()->shader_create();
		RenderingServer::get_singleton()->shader_set_code(shared_shader, PAINTER_SHADER);
	}
	return shared_shader;
}

void CanvasPainter::free_shared_shader() {
	if (shared_shader.is_valid() && RenderingServer::get_singleton()) {
		RenderingServer::get_singleton()->free_rid(shared_shader);
	}
	shared_shader = RID();
	if (shared_mask_shader.is_valid() && RenderingServer::get_singleton()) {
		RenderingServer::get_singleton()->free_rid(shared_mask_shader);
	}
	shared_mask_shader = RID();
}

static RID get_shared_mask_shader() {
	if (!shared_mask_shader.is_valid() && RenderingServer::get_singleton()) {
		shared_mask_shader = RenderingServer::get_singleton()->shader_create();
		RenderingServer::get_singleton()->shader_set_code(shared_mask_shader, mask_shader_code());
	}
	return shared_mask_shader;
}

bool CanvasPainter::is_available() const {
	return RenderingServer::get_singleton() && get_shared_shader().is_valid();
}

void CanvasPainter::free_resources() {
	RenderingServer *rs = RenderingServer::get_singleton();
	if (!rs) {
		return;
	}
	if (material.is_valid()) {
		rs->free_rid(material);
	}
	if (ops_texture.is_valid()) {
		rs->free_rid(ops_texture);
	}
	if (mask_material.is_valid()) {
		rs->free_rid(mask_material);
	}
	material = RID();
	mask_material = RID();
	ops_texture = RID();
	tex_pages = 0;
	tex_rows = 0;
}

void CanvasPainter::clear() {
	RenderingServer *rs = RenderingServer::get_singleton();
	if (rs) {
		// Children first is not required: freeing an item detaches its children, which are freed in the same loop.
		for (const RID &item : items) {
			rs->free_rid(item);
		}
	}
	items.clear();
	stack.clear();
}

RID CanvasPainter::_new_item(RID p_parent) {
	RenderingServer *rs = RenderingServer::get_singleton();
	RID item = rs->canvas_item_create();
	rs->canvas_item_set_parent(item, p_parent);
	// Sibling canvas items are sorted by draw index (unstable otherwise): keep creation order, or clip/layer items
	// created later can draw under earlier siblings.
	rs->canvas_item_set_draw_index(item, (int)items.size());
	items.push_back(item);
	return item;
}

RID CanvasPainter::_run() {
	Level &lv = stack[stack.size() - 1];
	if (lv.draws_on_item) {
		return lv.item;
	}
	if (!lv.run.is_valid()) {
		lv.run = _new_item(lv.item);
		RenderingServer::get_singleton()->canvas_item_set_material(lv.run, material);
	}
	return lv.run;
}

void CanvasPainter::_ensure_capacity(int p_rows) {
	p_rows = MAX(p_rows, 1);
	int rows_per_page = 64;
	while (rows_per_page < p_rows && rows_per_page < 4096) {
		rows_per_page *= 2;
	}
	const int pages = (p_rows + rows_per_page - 1) / rows_per_page;
	if (ops_texture.is_valid() && rows_per_page == tex_rows && pages == tex_pages) {
		return;
	}
	// A bigger (or first) texture: recreate it. Items from before are gone: replay() always starts from clear().
	RenderingServer *rs = RenderingServer::get_singleton();
	if (ops_texture.is_valid()) {
		rs->free_rid(ops_texture);
	}
	tex_rows = rows_per_page;
	tex_pages = pages;
	const int width = 64 * tex_pages;
	ops_bytes.resize((int64_t)width * tex_rows * 4);
	ops_bytes.fill(0);
	Ref<Image> img = Image::create_from_data(width, tex_rows, false, Image::FORMAT_RGBA8, ops_bytes);
	ops_texture = rs->texture_2d_create(img);
	if (!material.is_valid()) {
		material = rs->material_create();
		rs->material_set_shader(material, get_shared_shader());
	}
	rs->material_set_param(material, "ops", ops_texture);
	if (mask_material.is_valid()) {
		rs->material_set_param(mask_material, "ops", ops_texture);
	}
}

float *CanvasPainter::_alloc_rows(int p_count, int &r_row) {
	// A two-row op must not straddle a page boundary.
	if (p_count > 1 && (next_row % tex_rows) + p_count > tex_rows) {
		next_row += tex_rows - (next_row % tex_rows);
	}
	ERR_FAIL_COND_V_MSG(next_row + p_count > tex_rows * tex_pages, nullptr, "html_ui: display list exceeds the ops texture.");
	r_row = next_row;
	next_row += p_count;
	const int width = 64 * tex_pages;
	const int page = r_row / tex_rows;
	const int y = r_row % tex_rows;
	float *base = reinterpret_cast<float *>(ops_bytes.ptrw()) + (size_t)y * width + (size_t)page * 64;
	// Rows are reused across replays: clear the ones handed out.
	for (int r = 0; r < p_count; r++) {
		float *row = base + (size_t)r * width;
		for (int i = 0; i < 64; i++) {
			row[i] = 0.0f;
		}
	}
	return base;
}

static _FORCE_INLINE_ void put4(float *p_row, int p_slot, float a, float b, float c, float d) {
	p_row[p_slot * 4 + 0] = a;
	p_row[p_slot * 4 + 1] = b;
	p_row[p_slot * 4 + 2] = c;
	p_row[p_slot * 4 + 3] = d;
}

static _FORCE_INLINE_ void put_color(float *p_row, int p_slot, const Color &p_color) {
	put4(p_row, p_slot, p_color.r, p_color.g, p_color.b, p_color.a);
}

static void put_shape(float *p_row, int p_slot, const RoundedRect &p_shape) {
	const Vector2 hs = p_shape.rect.size * 0.5f;
	const Vector2 c = p_shape.rect.position + hs;
	put4(p_row, p_slot, c.x, c.y, hs.x, hs.y);
	put4(p_row, p_slot + 1, p_shape.radii[0].x, p_shape.radii[0].y, p_shape.radii[1].x, p_shape.radii[1].y);
	put4(p_row, p_slot + 2, p_shape.radii[2].x, p_shape.radii[2].y, p_shape.radii[3].x, p_shape.radii[3].y);
}

void CanvasPainter::_draw_quad(RID p_item, const Rect2 &p_rect, int p_row) {
	const int width = 64 * tex_pages;
	const int page = p_row / tex_rows;
	const int y = p_row % tex_rows;
	// The engine multiplies this source rectangle (pixels) by 1 / texture size to make the UV the shader reads back as the row
	// address. Left of 4 * width means "an op": plain draws have UV in [0, 1].
	const Rect2 src(Vector2(4.0f * width + page * 64, (float)y), Vector2());
	RenderingServer::get_singleton()->canvas_item_add_texture_rect_region(p_item, p_rect, ops_texture, src, Color(1, 1, 1, 1));
}

void CanvasPainter::_draw_box(const PaintOp &p_op) {
	int row;
	float *f = _alloc_rows(1, row);
	ERR_FAIL_NULL(f);
	put_shape(f, 0, p_op.shape);
	put4(f, 3, p_op.border_widths[0], p_op.border_widths[1], p_op.border_widths[2], p_op.border_widths[3]);
	put_color(f, 4, p_op.color);
	for (int i = 0; i < 4; i++) {
		put_color(f, 5 + i, p_op.border_colors[i]);
	}
	put4(f, 9, p_op.border_styles[0], p_op.border_styles[1], p_op.border_styles[2], p_op.border_styles[3]);
	put4(f, 15, 0, 0, 0, 0);
	_draw_quad(_run(), p_op.shape.rect.grow(1.0f), row);
}

void CanvasPainter::_draw_shadow(const PaintOp &p_op) {
	const Shadow &sh = p_op.shadow;
	if (sh.color.a <= 0.0f) {
		return;
	}
	int row;
	float *f = _alloc_rows(1, row);
	ERR_FAIL_NULL(f);
	const float sigma = MAX(sh.blur, 0.0f) * 0.5f;
	RoundedRect caster;
	Rect2 quad;
	if (!sh.inset) {
		// The shadow of the border box: moved by the offset, grown by the spread (corners grow with it unless square).
		caster.rect = Rect2(p_op.shape.rect.position + Vector2(sh.offset_x, sh.offset_y), p_op.shape.rect.size).grow(sh.spread);
		for (int i = 0; i < 4; i++) {
			const Vector2 r = p_op.shape.radii[i];
			caster.radii[i] = Vector2((r.x > 0 && r.y > 0) ? MAX(r.x + sh.spread, 0.0f) : 0.0f, (r.x > 0 && r.y > 0) ? MAX(r.y + sh.spread, 0.0f) : 0.0f);
		}
		quad = caster.rect.grow(3.0f * sigma + 1.0f);
	} else {
		// The hole the light shines through: the padding box moved by the offset and SHRUNK by the spread.
		caster.rect = Rect2(p_op.shape.rect.position + Vector2(sh.offset_x, sh.offset_y), p_op.shape.rect.size).grow(-sh.spread);
		for (int i = 0; i < 4; i++) {
			const Vector2 r = p_op.shape.radii[i];
			caster.radii[i] = Vector2(MAX(r.x - sh.spread, 0.0f), MAX(r.y - sh.spread, 0.0f));
		}
		quad = p_op.shape.rect.grow(1.0f);
	}
	put_shape(f, 0, caster);
	put_color(f, 3, sh.color);
	put4(f, 4, sigma, sh.inset ? 1.0f : 0.0f, 0, 0);
	put_shape(f, 5, p_op.shape);
	put4(f, 15, 1, 0, 0, 0);
	_draw_quad(_run(), quad, row);
}

struct ResolvedStop {
	Color color;
	float pos = 0.0f;
};

// Fills in omitted stop positions (CSS Images 3 "color stop fixup") and makes them non-decreasing. Colour hints are dropped
// (the transition is linear instead of biased).
static void resolve_stops(const Gradient &p_gradient, float p_reference, bool p_conic, LocalVector<ResolvedStop> &r_stops) {
	LocalVector<bool> has_pos;
	for (const ColorStop &cs : p_gradient.stops) {
		if (cs.is_hint) {
			continue;
		}
		ResolvedStop rs;
		rs.color = cs.color;
		const bool specified = cs.position.kind != Length::AUTO;
		if (specified) {
			if (p_conic) {
				rs.pos = cs.position.px / 360.0f + cs.position.percent / 100.0f;
			} else {
				rs.pos = (p_reference > 0.0f ? cs.position.px / p_reference : 0.0f) + cs.position.percent / 100.0f;
			}
		}
		r_stops.push_back(rs);
		has_pos.push_back(specified);
	}
	const int n = r_stops.size();
	if (n == 0) {
		return;
	}
	if (!has_pos[0]) {
		r_stops[0].pos = 0.0f;
		has_pos[0] = true;
	}
	if (!has_pos[n - 1]) {
		r_stops[n - 1].pos = MAX(1.0f, r_stops[0].pos);
		has_pos[n - 1] = true;
	}
	float last = r_stops[0].pos;
	for (int i = 1; i < n; i++) {
		if (has_pos[i]) {
			r_stops[i].pos = MAX(r_stops[i].pos, last);
			last = r_stops[i].pos;
		}
	}
	int i = 1;
	while (i < n) {
		if (has_pos[i]) {
			i++;
			continue;
		}
		int j = i;
		while (j < n && !has_pos[j]) {
			j++;
		}
		const float a = r_stops[i - 1].pos;
		const float b = r_stops[j].pos;
		for (int k = i; k < j; k++) {
			r_stops[k].pos = a + (b - a) * (float)(k - i + 1) / (float)(j - i + 1);
		}
		i = j;
	}
}

void CanvasPainter::_draw_gradient(const PaintOp &p_op) {
	ERR_FAIL_INDEX(p_op.gradient_index, list->gradients.size());
	const Gradient &g = list->gradients[p_op.gradient_index];
	const Rect2 tile = p_op.src_rect;
	if (tile.size.x <= 0.0f || tile.size.y <= 0.0f || g.stops.size() < 1) {
		return;
	}
	int row;
	float *f = _alloc_rows(2, row);
	ERR_FAIL_NULL(f);
	const int width = 64 * tex_pages;

	float params[4] = { 0, 0, 0, 0 };
	float reference = 1.0f;
	int kind = 0;
	if (g.kind == Gradient::LINEAR) {
		float angle = Math::deg_to_rad(g.angle_deg);
		if (g.to_corner != 0) {
			// `to <corner>`: the angle whose 50% line passes through the two other corners (CSS Images 3 section 3.1.1).
			const float base = Math::atan2(tile.size.y, tile.size.x);
			const bool top = g.to_corner & 1, right = g.to_corner & 2, bottom = g.to_corner & 4, left = g.to_corner & 8;
			if (top && right) {
				angle = base;
			} else if (bottom && right) {
				angle = (float)Math::PI - base;
			} else if (bottom && left) {
				angle = (float)Math::PI + base;
			} else if (top && left) {
				angle = -base;
			} else if (top) {
				angle = 0.0f;
			} else if (right) {
				angle = (float)Math::PI * 0.5f;
			} else if (bottom) {
				angle = (float)Math::PI;
			} else {
				angle = (float)Math::PI * 1.5f;
			}
		}
		const Vector2 dir(Math::sin(angle), -Math::cos(angle));
		const float len = Math::abs(tile.size.x * dir.x) + Math::abs(tile.size.y * dir.y);
		params[0] = dir.x;
		params[1] = dir.y;
		params[2] = len;
		reference = len;
		kind = 0;
	} else if (g.kind == Gradient::RADIAL) {
		const float cx = g.center[0].resolve(tile.size.x);
		const float cy = g.center[1].resolve(tile.size.y);
		float rx, ry;
		if (g.radial_size[0].kind != Length::AUTO) {
			rx = g.radial_size[0].resolve(tile.size.x);
			ry = g.radial_circle || g.radial_size[1].kind == Length::AUTO ? rx : g.radial_size[1].resolve(tile.size.y);
		} else {
			const float dl = cx, dr = tile.size.x - cx, dt = cy, db = tile.size.y - cy;
			const float cs_x = MIN(Math::abs(dl), Math::abs(dr)), cs_y = MIN(Math::abs(dt), Math::abs(db));
			const float fs_x = MAX(Math::abs(dl), Math::abs(dr)), fs_y = MAX(Math::abs(dt), Math::abs(db));
			switch (g.radial_extent) {
				case 0:
					rx = g.radial_circle ? MIN(cs_x, cs_y) : cs_x;
					ry = g.radial_circle ? rx : cs_y;
					break;
				case 1:
					if (g.radial_circle) {
						rx = ry = Math::sqrt(cs_x * cs_x + cs_y * cs_y);
					} else {
						rx = cs_x * (float)Math::SQRT2;
						ry = cs_y * (float)Math::SQRT2;
					}
					break;
				case 2:
					rx = g.radial_circle ? MAX(fs_x, fs_y) : fs_x;
					ry = g.radial_circle ? rx : fs_y;
					break;
				default:
					if (g.radial_circle) {
						rx = ry = Math::sqrt(fs_x * fs_x + fs_y * fs_y);
					} else {
						rx = fs_x * (float)Math::SQRT2;
						ry = fs_y * (float)Math::SQRT2;
					}
					break;
			}
		}
		params[0] = cx;
		params[1] = cy;
		params[2] = MAX(rx, 0.001f);
		params[3] = MAX(ry, 0.001f);
		reference = params[2];
		kind = 1;
	} else {
		params[0] = g.center[0].resolve(tile.size.x);
		params[1] = g.center[1].resolve(tile.size.y);
		params[2] = Math::deg_to_rad(g.angle_deg);
		reference = 1.0f;
		kind = 2;
	}

	LocalVector<ResolvedStop> stops;
	resolve_stops(g, reference, g.kind == Gradient::CONIC, stops);
	if (stops.is_empty()) {
		return;
	}
	const int n = MIN((int)stops.size(), 16);
	// Too many stops: keep the first 15 and the last.
	if ((int)stops.size() > 16) {
		stops[15] = stops[stops.size() - 1];
	}

	put_shape(f, 0, p_op.shape);
	put4(f, 3, (float)kind, g.repeating ? 1.0f : 0.0f, (float)n, 0);
	put4(f, 4, tile.position.x, tile.position.y, tile.size.x, tile.size.y);
	put4(f, 5, params[0], params[1], params[2], params[3]);
	put4(f, 6, (p_op.repeat_flags & 1) ? 1.0f : 0.0f, (p_op.repeat_flags & 2) ? 1.0f : 0.0f, stops[0].pos, stops[n - 1].pos);
	float positions[16] = {};
	for (int i = 0; i < n; i++) {
		positions[i] = stops[i].pos;
	}
	for (int i = 0; i < 4; i++) {
		put4(f, 7 + i, positions[i * 4], positions[i * 4 + 1], positions[i * 4 + 2], positions[i * 4 + 3]);
	}
	put4(f, 15, 2, 0, 0, 0);
	float *colors = f + width;
	for (int i = 0; i < n; i++) {
		put_color(colors, i, stops[i].color);
	}
	_draw_quad(_run(), p_op.shape.rect.grow(1.0f), row);
}

void CanvasPainter::_draw_image(const PaintOp &p_op) {
	if (!p_op.texture.is_valid()) {
		return;
	}
	RenderingServer::get_singleton()->canvas_item_add_texture_rect_region(_run(), p_op.shape.rect, p_op.texture, p_op.src_rect, p_op.color);
}

void CanvasPainter::_draw_text(const PaintOp &p_op) {
	ERR_FAIL_UNSIGNED_INDEX(p_op.box, tree->boxes.size());
	const Box &box = tree->boxes[p_op.box];
	ERR_FAIL_INDEX(p_op.text_fragment, box.text_fragments.size());
	const TextFragment &frag = box.text_fragments[p_op.text_fragment];
	if (!frag.shaped.is_valid()) {
		return;
	}
	const ComputedStyle *style = box.style;
	RID run = _run();
	const Vector2 origin(frag.rect.position.x, frag.baseline);
	// Layout measures letter- and word-spacing itself (inline_layout.cpp keeps the TextServer's spacing at 0), so the glyphs
	// are given the same spacing here, rounded to whole pixels as the TextServer takes it; the stretch below absorbs the rest.
	if (style && (style->letter_spacing != 0.0f || style->word_spacing != 0.0f)) {
		TS->shaped_text_set_spacing(frag.shaped, TextServer::SPACING_GLYPH, (int64_t)Math::round(style->letter_spacing));
		TS->shaped_text_set_spacing(frag.shaped, TextServer::SPACING_SPACE, (int64_t)Math::round(style->word_spacing));
	}
	// Layout places text at fractional font sizes by scaling the advances, but the glyphs were shaped at the rounded integer
	// size: stretch the run horizontally about its origin so it fills the laid-out width exactly (only for the small
	// differences that rounding causes; letter-spacing, justification or ellipsis make the widths differ on purpose).
	RenderingServer *rs_text = RenderingServer::get_singleton();
	bool scaled = false;
	if (!frag.ellipsis) {
		const float shaped_w = (float)TS->shaped_text_get_size(frag.shaped).x;
		if (shaped_w > 1.0f && frag.rect.size.x > 1.0f) {
			const float ratio = frag.rect.size.x / shaped_w;
			if (Math::abs(ratio - 1.0f) > 0.0005f && Math::abs(ratio - 1.0f) < 0.03f) {
				Transform2D t;
				t.columns[0].x = ratio;
				t.columns[2].x = origin.x * (1.0f - ratio);
				rs_text->canvas_item_add_set_transform(run, t);
				scaled = true;
			}
		}
	}
	if (style) {
		// Blur is not drawn: a text-shadow is the glyphs again, offset, in the shadow's colour (first shadow on top).
		for (int i = style->text_shadow.size() - 1; i >= 0; i--) {
			const Shadow &sh = style->text_shadow[i];
			TS->shaped_text_draw(frag.shaped, run, origin + Vector2(sh.offset_x, sh.offset_y), -1, -1, sh.color);
		}
	}
	TS->shaped_text_draw(frag.shaped, run, origin, -1, -1, p_op.color);
	if (scaled) {
		rs_text->canvas_item_add_set_transform(run, Transform2D());
	}
	if (style && style->text_decoration_line != 0 && frag.rect.size.x > 0.0f) {
		RenderingServer *rs = RenderingServer::get_singleton();
		float thickness = MAX(1.0f, (float)TS->shaped_text_get_underline_thickness(frag.shaped));
		if (style->text_decoration_thickness.kind == Length::FIXED && style->text_decoration_thickness.px > 0.0f) {
			thickness = style->text_decoration_thickness.px;
		}
		const float ascent = (float)TS->shaped_text_get_ascent(frag.shaped);
		const Color color = style->text_decoration_color;
		const float x = frag.rect.position.x, w = frag.rect.size.x;
		if (style->text_decoration_line & TEXT_DECORATION_UNDERLINE) {
			const float y = frag.baseline + (float)TS->shaped_text_get_underline_position(frag.shaped);
			rs->canvas_item_add_rect(run, Rect2(x, y - thickness * 0.5f, w, thickness), color);
		}
		if (style->text_decoration_line & TEXT_DECORATION_OVERLINE) {
			rs->canvas_item_add_rect(run, Rect2(x, frag.baseline - ascent, w, thickness), color);
		}
		if (style->text_decoration_line & TEXT_DECORATION_LINE_THROUGH) {
			rs->canvas_item_add_rect(run, Rect2(x, frag.baseline - ascent * 0.32f - thickness * 0.5f, w, thickness), color);
		}
	}
}

void CanvasPainter::_push_clip(const PaintOp &p_op) {
	RenderingServer *rs = RenderingServer::get_singleton();
	Level &top = stack[stack.size() - 1];
	top.run = RID();
	RID item = _new_item(top.item);
	Level lv;
	lv.item = item;
	if (!p_op.shape.is_rounded()) {
		// A scissor: the item has no commands of its own, so its clip rectangle is given explicitly.
		rs->canvas_item_set_clip(item, true);
		rs->canvas_item_set_custom_rect(item, true, p_op.shape.rect);
	} else {
		// A rounded clip: the item draws the shape itself and, as a clip-only canvas group, masks its children with it.
		if (!mask_material.is_valid()) {
			mask_material = rs->material_create();
			rs->material_set_shader(mask_material, get_shared_mask_shader());
			rs->material_set_param(mask_material, "ops", ops_texture);
		}
		rs->canvas_item_set_material(item, mask_material);
		rs->canvas_item_set_canvas_group_mode(item, RSE::CANVAS_GROUP_MODE_CLIP_ONLY, 5.0f, false, 0.0f, false);
		PaintOp mask;
		mask.shape = p_op.shape;
		mask.color = Color(1, 1, 1, 1);
		lv.draws_on_item = true;
		stack.push_back(lv);
		_draw_box(mask);
		stack[stack.size() - 1].draws_on_item = false;
		return;
	}
	stack.push_back(lv);
}

void CanvasPainter::_push_layer(const PaintOp &p_op) {
	RenderingServer *rs = RenderingServer::get_singleton();
	Level &top = stack[stack.size() - 1];
	top.run = RID();
	RID item = _new_item(top.item);
	rs->canvas_item_set_transform(item, p_op.transform);
	if (p_op.opacity < 1.0f) {
		// Group opacity (the whole subtree fades as one picture), not per-draw alpha.
		rs->canvas_item_set_canvas_group_mode(item, RSE::CANVAS_GROUP_MODE_TRANSPARENT, 5.0f, false, 0.0f, false);
		rs->canvas_item_set_modulate(item, Color(1, 1, 1, p_op.opacity));
	}
	Level lv;
	lv.item = item;
	stack.push_back(lv);
}

void CanvasPainter::_pop() {
	if (stack.size() > 1) {
		stack.remove_at(stack.size() - 1);
	}
}

void CanvasPainter::replay(const LayoutTree &p_tree, const DisplayList &p_list, RID p_parent) {
	clear();
	tree = &p_tree;
	list = &p_list;
	parent_item = p_parent;
	if (!is_available() || !p_parent.is_valid()) {
		return;
	}
	int rows = 1;
	for (const PaintOp &op : p_list.ops) {
		switch (op.type) {
			case PAINT_BOX:
			case PAINT_SHADOW:
			case PAINT_OUTLINE:
			case PAINT_FOCUS_RING:
				rows += 1;
				break;
			case PAINT_GRADIENT:
				rows += 3; // two rows, plus possible padding to a page boundary
				break;
			case PAINT_PUSH_CLIP:
				rows += 1;
				break;
			default:
				break;
		}
	}
	_ensure_capacity(rows);
	next_row = 0;

	Level root;
	root.item = _new_item(p_parent);
	stack.push_back(root);

	for (const PaintOp &op : p_list.ops) {
		switch (op.type) {
			case PAINT_BOX:
			case PAINT_OUTLINE:
			case PAINT_FOCUS_RING:
				_draw_box(op);
				break;
			case PAINT_SHADOW:
				_draw_shadow(op);
				break;
			case PAINT_GRADIENT:
				_draw_gradient(op);
				break;
			case PAINT_IMAGE:
				_draw_image(op);
				break;
			case PAINT_TEXT:
				_draw_text(op);
				break;
			case PAINT_PUSH_CLIP:
				_push_clip(op);
				break;
			case PAINT_PUSH_LAYER:
				_push_layer(op);
				break;
			case PAINT_POP_CLIP:
			case PAINT_POP_LAYER:
				_pop();
				break;
			case PAINT_SLOT:
				break; // The view positions the Control; nothing is drawn.
		}
	}
	// Anything left open (an unbalanced list) closes with the replay.
	stack.clear();
	_upload();
}

void CanvasPainter::_upload() {
	if (!ops_texture.is_valid()) {
		return;
	}
	const int width = 64 * tex_pages;
	Ref<Image> img = Image::create_from_data(width, tex_rows, false, Image::FORMAT_RGBA8, ops_bytes);
	RenderingServer::get_singleton()->texture_2d_update(ops_texture, img);
}

} // namespace HtmlUI
