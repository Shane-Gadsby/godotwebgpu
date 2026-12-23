/**************************************************************************/
/*  style_box_css.cpp                                                     */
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

#include "style_box_css.h"

#include "core/object/class_db.h"
#include "core/templates/local_vector.h"
#include "servers/rendering/rendering_server.h"

namespace {

// Every rounded rectangle contour has the same number of points (a corner with no radius is nine copies of the same point), so two
// contours can always be joined point to point, however their radii changed between them.
constexpr int CORNER_POINTS = 9;
constexpr int BLUR_RINGS = 8;

struct RoundRect {
	Rect2 rect;
	float r[4] = {}; // top left, top right, bottom right, bottom left (circular)
};

static void rr_fit(RoundRect &r_rr) {
	float f = 1.0f;
	const float sums[4] = { r_rr.r[0] + r_rr.r[1], r_rr.r[3] + r_rr.r[2], r_rr.r[0] + r_rr.r[3], r_rr.r[1] + r_rr.r[2] };
	const float sizes[4] = { (float)r_rr.rect.size.x, (float)r_rr.rect.size.x, (float)r_rr.rect.size.y, (float)r_rr.rect.size.y };
	for (int i = 0; i < 4; i++) {
		if (sums[i] > sizes[i] && sums[i] > 0.0f) {
			f = MIN(f, MAX(0.0f, sizes[i]) / sums[i]);
		}
	}
	if (f < 1.0f) {
		for (int i = 0; i < 4; i++) {
			r_rr.r[i] *= f;
		}
	}
}

// The contour g px further out (g < 0: further in). A corner that was square stays square; a round one keeps its centre.
static RoundRect rr_grow(const RoundRect &p_rr, float p_g) {
	RoundRect out;
	const float gx = MAX(p_g, -p_rr.rect.size.x * 0.5f);
	const float gy = MAX(p_g, -p_rr.rect.size.y * 0.5f);
	out.rect = Rect2(p_rr.rect.position - Vector2(gx, gy), p_rr.rect.size + Vector2(gx, gy) * 2.0f);
	for (int i = 0; i < 4; i++) {
		out.r[i] = p_rr.r[i] > 0.0f ? MAX(0.0f, p_rr.r[i] + p_g) : 0.0f;
	}
	rr_fit(out);
	return out;
}

// Clockwise on the screen from the top left corner's arc.
static void rr_points(const RoundRect &p_rr, LocalVector<Vector2> &r_points) {
	r_points.clear();
	const Rect2 &b = p_rr.rect;
	const Vector2 centres[4] = {
		Vector2(b.position.x + p_rr.r[0], b.position.y + p_rr.r[0]),
		Vector2(b.position.x + b.size.x - p_rr.r[1], b.position.y + p_rr.r[1]),
		Vector2(b.position.x + b.size.x - p_rr.r[2], b.position.y + b.size.y - p_rr.r[2]),
		Vector2(b.position.x + p_rr.r[3], b.position.y + b.size.y - p_rr.r[3]),
	};
	const float starts[4] = { Math::PI, Math::PI * 1.5f, 0.0f, Math::PI * 0.5f };
	for (int c = 0; c < 4; c++) {
		for (int k = 0; k < CORNER_POINTS; k++) {
			const float a = starts[c] + (Math::PI * 0.5f) * (float)k / (float)(CORNER_POINTS - 1);
			r_points.push_back(centres[c] + Vector2(Math::cos(a), Math::sin(a)) * p_rr.r[c]);
		}
	}
}

static float rr_max_radius(const RoundRect &p_rr) {
	return MAX(MAX(p_rr.r[0], p_rr.r[1]), MAX(p_rr.r[2], p_rr.r[3]));
}

struct Vert {
	Vector2 p;
	Color c;
	Vector2 uv;
};
typedef Vector<Vert> Poly;

static Vert vert_lerp(const Vert &p_a, const Vert &p_b, float p_t) {
	Vert v;
	v.p = p_a.p.lerp(p_b.p, p_t);
	v.c = p_a.c.lerp(p_b.c, p_t);
	v.uv = p_a.uv.lerp(p_b.uv, p_t);
	return v;
}

// Sutherland-Hodgman against one edge of a clockwise convex contour: keeps the side the contour's inside is on, or the other one.
static void clip_edge(const Poly &p_in, Poly &r_out, const Vector2 &p_a, const Vector2 &p_b, bool p_keep_inside) {
	r_out.clear();
	const Vector2 d = p_b - p_a;
	const Vector2 n = Vector2(-d.y, d.x) * (p_keep_inside ? 1.0f : -1.0f);
	const uint32_t count = p_in.size();
	for (uint32_t i = 0; i < count; i++) {
		const Vert &cur = p_in[i];
		const Vert &nxt = p_in[(i + 1) % count];
		const float dc = n.dot(cur.p - p_a);
		const float dn = n.dot(nxt.p - p_a);
		if (dc >= 0.0f) {
			r_out.push_back(cur);
		}
		if ((dc >= 0.0f) != (dn >= 0.0f)) {
			r_out.push_back(vert_lerp(cur, nxt, dc / (dc - dn)));
		}
	}
}

// What a triangle meets on its way into the mesh: nothing, or a convex contour it is clipped to (keep what is inside) or cut by
// (keep what is outside).
struct Clip {
	enum Mode { NONE,
		KEEP_INSIDE,
		CUT_OUT };
	Mode mode = NONE;
	LocalVector<Vector2> points;
	Rect2 bounds;
	Rect2 inner; // everything in it is inside the contour
};

static Clip make_clip(Clip::Mode p_mode, const RoundRect &p_rr) {
	Clip c;
	c.mode = p_mode;
	rr_points(p_rr, c.points);
	c.bounds = p_rr.rect;
	const float m = rr_max_radius(p_rr);
	c.inner = Rect2(p_rr.rect.position + Vector2(m, m), (p_rr.rect.size - Vector2(m, m) * 2.0f).max(Vector2()));
	return c;
}

struct MeshBuf {
	StyleBoxCss::Triangles &out;
	bool with_uv = false;
	const Clip *clip = nullptr;

	void add_poly(const Poly &p_poly) {
		if (p_poly.size() < 3) {
			return;
		}
		const int base = out.points.size();
		for (const Vert &v : p_poly) {
			out.points.push_back(v.p);
			out.colors.push_back(v.c);
			if (with_uv) {
				out.uvs.push_back(v.uv);
			}
		}
		for (uint32_t i = 1; i + 1 < p_poly.size(); i++) {
			out.indices.push_back(base);
			out.indices.push_back(base + (int)i);
			out.indices.push_back(base + (int)i + 1);
		}
	}

	void tri(const Vert &p_a, const Vert &p_b, const Vert &p_c) {
		Poly poly;
		poly.push_back(p_a);
		poly.push_back(p_b);
		poly.push_back(p_c);
		if (!clip || clip->mode == Clip::NONE) {
			add_poly(poly);
			return;
		}
		Rect2 box(p_a.p, Vector2());
		box.expand_to(p_b.p);
		box.expand_to(p_c.p);
		if (!box.intersects(clip->bounds)) {
			if (clip->mode == Clip::CUT_OUT) {
				add_poly(poly);
			}
			return;
		}
		if (clip->inner.size.x > 0.0f && clip->inner.size.y > 0.0f && clip->inner.encloses(box)) {
			if (clip->mode == Clip::KEEP_INSIDE) {
				add_poly(poly);
			}
			return;
		}
		const uint32_t n = clip->points.size();
		if (clip->mode == Clip::KEEP_INSIDE) {
			Poly a = poly;
			Poly b;
			for (uint32_t i = 0; i < n && a.size() >= 3; i++) {
				const Vector2 &p0 = clip->points[i];
				const Vector2 &p1 = clip->points[(i + 1) % n];
				if (p0.is_equal_approx(p1)) {
					continue;
				}
				clip_edge(a, b, p0, p1, true);
				a = b;
			}
			add_poly(a);
		} else {
			// Cutting a convex contour out: what is outside each edge in turn, then the rest is inside and goes.
			Poly rest = poly;
			Poly piece;
			Poly next;
			for (uint32_t i = 0; i < n && rest.size() >= 3; i++) {
				const Vector2 &p0 = clip->points[i];
				const Vector2 &p1 = clip->points[(i + 1) % n];
				if (p0.is_equal_approx(p1)) {
					continue;
				}
				clip_edge(rest, piece, p0, p1, false);
				add_poly(piece);
				clip_edge(rest, next, p0, p1, true);
				rest = next;
			}
		}
	}

	// Two contours of the same number of points, joined.
	void ring(const LocalVector<Vector2> &p_a, const Color &p_ca, const LocalVector<Vector2> &p_b, const Color &p_cb, const Rect2 &p_uv_rect = Rect2()) {
		const uint32_t n = p_a.size();
		for (uint32_t j = 0; j < n; j++) {
			const uint32_t k = (j + 1) % n;
			const Vert a0 = vert(p_a[j], p_ca, p_uv_rect);
			const Vert a1 = vert(p_a[k], p_ca, p_uv_rect);
			const Vert b0 = vert(p_b[j], p_cb, p_uv_rect);
			const Vert b1 = vert(p_b[k], p_cb, p_uv_rect);
			tri(a0, a1, b1);
			tri(a0, b1, b0);
		}
	}

	void fan(const Vector2 &p_centre, const LocalVector<Vector2> &p_points, const Color &p_color, const Rect2 &p_uv_rect = Rect2()) {
		const uint32_t n = p_points.size();
		const Vert c = vert(p_centre, p_color, p_uv_rect);
		for (uint32_t j = 0; j < n; j++) {
			tri(c, vert(p_points[j], p_color, p_uv_rect), vert(p_points[(j + 1) % n], p_color, p_uv_rect));
		}
	}

	static Vert vert(const Vector2 &p_p, const Color &p_c, const Rect2 &p_uv_rect) {
		Vert v;
		v.p = p_p;
		v.c = p_c;
		if (p_uv_rect.size.x > 0.0f && p_uv_rect.size.y > 0.0f) {
			v.uv = (p_p - p_uv_rect.position) / p_uv_rect.size;
		}
		return v;
	}
};

// A Gaussian's rising edge (the logistic that stands in for it is within 1% of it), from 0 to 1 over -blur to +blur, scaled so the
// ends are exactly 0 and 1; sigma is half the blur radius.
static float edge_profile(float p_s, float p_blur) {
	const float sigma = p_blur * 0.5f;
	return 1.0f / (1.0f + Math::exp(-1.702f * p_s / sigma));
}

static void outer_shadow(MeshBuf &p_mesh, const RoundRect &p_box, const StyleBoxCss::ShadowSpec &p_shadow) {
	if (p_shadow.color.a <= 0.0f) {
		return;
	}
	RoundRect shifted = p_box;
	shifted.rect.position += p_shadow.offset;
	const RoundRect shape = rr_grow(shifted, p_shadow.spread);
	if (shape.rect.size.x <= 0.0f && shape.rect.size.y <= 0.0f) {
		return;
	}
	LocalVector<Vector2> prev;
	if (p_shadow.blur <= 0.01f) {
		rr_points(shape, prev);
		p_mesh.fan(shape.rect.get_center(), prev, p_shadow.color);
		return;
	}
	const float blur = p_shadow.blur;
	const float at_outside = edge_profile(blur, blur);
	const float at_inside = edge_profile(-blur, blur);
	LocalVector<Vector2> next;
	Color prev_color;
	for (int i = 0; i <= BLUR_RINGS; i++) {
		const float s = -blur + 2.0f * blur * (float)i / (float)BLUR_RINGS;
		const RoundRect contour = rr_grow(shape, s);
		rr_points(contour, next);
		// Outside the shape the shadow fades: alpha is 1 minus the rising edge.
		const float a = p_shadow.color.a * (1.0f - (edge_profile(s, blur) - at_inside) / (at_outside - at_inside));
		const Color color(p_shadow.color.r, p_shadow.color.g, p_shadow.color.b, CLAMP(a, 0.0f, 1.0f));
		if (i == 0) {
			p_mesh.fan(contour.rect.get_center(), next, color);
		} else {
			p_mesh.ring(prev, prev_color, next, color);
		}
		prev = next;
		prev_color = color;
	}
}

static void inner_shadow(MeshBuf &p_mesh, const RoundRect &p_padding, const StyleBoxCss::ShadowSpec &p_shadow) {
	if (p_shadow.color.a <= 0.0f || p_padding.rect.size.x <= 0.0f || p_padding.rect.size.y <= 0.0f) {
		return;
	}
	RoundRect hole_base = p_padding;
	hole_base.rect.position += p_shadow.offset;
	const RoundRect hole = rr_grow(hole_base, -p_shadow.spread);
	const float blur = p_shadow.blur;
	const float reach = blur > 0.01f ? blur : 0.0f;
	// Everything outside the last contour is the full colour: a square contour far enough out to hold the padding box.
	const float far_away = p_padding.rect.size.x + p_padding.rect.size.y + Math::abs(p_shadow.offset.x) + Math::abs(p_shadow.offset.y) + Math::abs(p_shadow.spread) + reach + 4.0f;
	const RoundRect outermost = rr_grow(hole, reach);
	RoundRect far_shape;
	far_shape.rect = outermost.rect.grow(far_away);
	LocalVector<Vector2> far_points;
	rr_points(far_shape, far_points);

	LocalVector<Vector2> prev;
	LocalVector<Vector2> next;
	if (blur <= 0.01f) {
		rr_points(hole, prev);
		p_mesh.ring(prev, p_shadow.color, far_points, p_shadow.color);
		return;
	}
	const float low = edge_profile(-blur, blur);
	const float high = edge_profile(blur, blur);
	Color prev_color;
	for (int i = 0; i <= BLUR_RINGS; i++) {
		const float s = -blur + 2.0f * blur * (float)i / (float)BLUR_RINGS;
		rr_points(rr_grow(hole, s), next);
		const float a = p_shadow.color.a * (edge_profile(s, blur) - low) / (high - low);
		const Color color(p_shadow.color.r, p_shadow.color.g, p_shadow.color.b, CLAMP(a, 0.0f, 1.0f));
		if (i > 0) {
			p_mesh.ring(prev, prev_color, next, color);
		}
		prev = next;
		prev_color = color;
	}
	p_mesh.ring(prev, p_shadow.color, far_points, p_shadow.color);
}

// A texture over the padding box with a half pixel anti-aliased rim.
static void layer_mesh(MeshBuf &p_mesh, const RoundRect &p_padding) {
	const RoundRect inner = rr_grow(p_padding, -0.5f);
	const RoundRect outer = rr_grow(p_padding, 0.5f);
	LocalVector<Vector2> inner_points;
	LocalVector<Vector2> outer_points;
	rr_points(inner, inner_points);
	rr_points(outer, outer_points);
	p_mesh.fan(inner.rect.get_center(), inner_points, Color(1, 1, 1, 1), p_padding.rect);
	p_mesh.ring(inner_points, Color(1, 1, 1, 1), outer_points, Color(1, 1, 1, 0), p_padding.rect);
}

static RoundRect border_box(const Ref<StyleBoxFlat> &p_base, const Rect2 &p_rect) {
	static const Corner corners[4] = { CORNER_TOP_LEFT, CORNER_TOP_RIGHT, CORNER_BOTTOM_RIGHT, CORNER_BOTTOM_LEFT };
	RoundRect rr;
	rr.rect = p_rect;
	for (int i = 0; i < 4; i++) {
		rr.r[i] = (float)p_base->get_corner_radius(corners[i]);
	}
	rr_fit(rr);
	return rr;
}

static RoundRect padding_box(const Ref<StyleBoxFlat> &p_base, const RoundRect &p_border_box) {
	const float top = p_base->get_border_width(SIDE_TOP);
	const float right = p_base->get_border_width(SIDE_RIGHT);
	const float bottom = p_base->get_border_width(SIDE_BOTTOM);
	const float left = p_base->get_border_width(SIDE_LEFT);
	RoundRect rr;
	rr.rect = Rect2(p_border_box.rect.position + Vector2(left, top), (p_border_box.rect.size - Vector2(left + right, top + bottom)).max(Vector2()));
	// The inner radius is the outer one less the border beside it; a corner between borders of different widths takes the wider.
	rr.r[0] = MAX(0.0f, p_border_box.r[0] - MAX(top, left));
	rr.r[1] = MAX(0.0f, p_border_box.r[1] - MAX(top, right));
	rr.r[2] = MAX(0.0f, p_border_box.r[2] - MAX(bottom, right));
	rr.r[3] = MAX(0.0f, p_border_box.r[3] - MAX(bottom, left));
	rr_fit(rr);
	return rr;
}

} // namespace

void StyleBoxCss::_bind_methods() {
	ClassDB::bind_method(D_METHOD("get_shadow_count"), &StyleBoxCss::get_shadow_count);
	ClassDB::bind_method(D_METHOD("get_layer_count"), &StyleBoxCss::get_layer_count);
	ClassDB::bind_method(D_METHOD("is_shadow_inset", "index"), &StyleBoxCss::is_shadow_inset);
	ClassDB::bind_method(D_METHOD("get_shadow_color", "index"), &StyleBoxCss::get_shadow_color);
}

float StyleBoxCss::get_style_margin(Side p_side) const {
	return base.is_valid() ? (float)base->get_border_width(p_side) : 0.0f;
}

void StyleBoxCss::_rebuild() {
	mesh_cache.clear();
	fill.unref();
	outline.unref();
	if (base.is_valid()) {
		fill = base->duplicate();
		for (int s = 0; s < 4; s++) {
			fill->set_border_width((Side)s, 0);
		}
		fill->set_shadow_size(0);
		outline = base->duplicate();
		outline->set_draw_center(false);
		outline->set_shadow_size(0);
	}
	emit_changed();
}

void StyleBoxCss::set_base(const Ref<StyleBoxFlat> &p_base) {
	base = p_base;
	if (base.is_valid()) {
		for (int s = 0; s < 4; s++) {
			set_content_margin((Side)s, base->get_content_margin((Side)s));
		}
	}
	_rebuild();
}

void StyleBoxCss::set_shadows(const Vector<ShadowSpec> &p_shadows) {
	shadows = p_shadows;
	mesh_cache.clear();
	emit_changed();
}

void StyleBoxCss::set_layers(const Vector<Ref<Texture2D>> &p_layers) {
	layers = p_layers;
	mesh_cache.clear();
	emit_changed();
}

bool StyleBoxCss::is_shadow_inset(int p_index) const {
	ERR_FAIL_INDEX_V(p_index, shadows.size(), false);
	return shadows[p_index].inset;
}

Color StyleBoxCss::get_shadow_color(int p_index) const {
	ERR_FAIL_INDEX_V(p_index, shadows.size(), Color());
	return shadows[p_index].color;
}

bool StyleBoxCss::MeshKey::operator==(const MeshKey &p_other) const {
	if (size != p_other.size || part != p_other.part || see_through != p_other.see_through) {
		return false;
	}
	for (int i = 0; i < 8; i++) {
		if (numbers[i] != p_other.numbers[i]) {
			return false;
		}
	}
	return true;
}

void StyleBoxCss::build_meshes(const Rect2 &p_rect, int p_part, Vector<Triangles> &r_meshes) const {
	ERR_FAIL_COND(base.is_null());
	MeshKey key;
	key.size = p_rect.size;
	key.part = p_part;
	for (int i = 0; i < 4; i++) {
		key.numbers[i] = (float)base->get_corner_radius((Corner)i);
		key.numbers[4 + i] = (float)base->get_border_width((Side)i);
	}
	key.see_through = base->get_bg_color().a < 0.999f || !base->is_draw_center_enabled();
	for (const MeshCacheEntry &entry : mesh_cache) {
		if (entry.key == key) {
			const Vector2 shift = p_rect.position - entry.origin;
			for (const Triangles &t : entry.meshes) {
				Triangles moved = t;
				if (shift != Vector2()) {
					Vector2 *points = moved.points.ptrw();
					for (int i = 0; i < moved.points.size(); i++) {
						points[i] += shift;
					}
				}
				r_meshes.push_back(moved);
			}
			return;
		}
	}
	mesh_builds++;
	MeshCacheEntry made;
	made.key = key;
	made.origin = p_rect.position;
	_build_meshes_uncached(p_rect, p_part, made.meshes);
	for (const Triangles &t : made.meshes) {
		r_meshes.push_back(t);
	}
	if (mesh_cache.size() >= 6) {
		mesh_cache.remove_at(0);
	}
	mesh_cache.push_back(made);
}

void StyleBoxCss::_build_meshes_uncached(const Rect2 &p_rect, int p_part, Vector<Triangles> &r_meshes) const {
	const RoundRect box = border_box(base, p_rect);
	const RoundRect padding = padding_box(base, box);
	if (p_part == 0) {
		// The box is not opaque: the shadows of CSS are not drawn under it.
		Clip cut;
		const bool see_through = base->get_bg_color().a < 0.999f || !base->is_draw_center_enabled();
		if (see_through) {
			cut = make_clip(Clip::CUT_OUT, box);
		}
		for (int i = shadows.size() - 1; i >= 0; i--) {
			if (shadows[i].inset) {
				continue;
			}
			Triangles t;
			MeshBuf mesh{ t, false, see_through ? &cut : nullptr };
			outer_shadow(mesh, box, shadows[i]);
			if (!t.indices.is_empty()) {
				r_meshes.push_back(t);
			}
		}
	} else if (p_part == 1) {
		if (padding.rect.size.x <= 0.0f || padding.rect.size.y <= 0.0f) {
			return;
		}
		for (int i = layers.size() - 1; i >= 0; i--) {
			if (layers[i].is_null()) {
				continue;
			}
			Triangles t;
			t.texture_layer = i;
			MeshBuf mesh{ t, true, nullptr };
			layer_mesh(mesh, padding);
			r_meshes.push_back(t);
		}
	} else {
		Clip keep = make_clip(Clip::KEEP_INSIDE, padding);
		for (int i = shadows.size() - 1; i >= 0; i--) {
			if (!shadows[i].inset) {
				continue;
			}
			Triangles t;
			MeshBuf mesh{ t, false, &keep };
			inner_shadow(mesh, padding, shadows[i]);
			if (!t.indices.is_empty()) {
				r_meshes.push_back(t);
			}
		}
	}
}

void StyleBoxCss::draw(RID p_canvas_item, const Rect2 &p_rect) const {
	ERR_FAIL_COND(base.is_null());
	RenderingServer *rs = RenderingServer::get_singleton();
	for (int part = 0; part < 3; part++) {
		if (part == 1 && base->get_bg_color().a > 0.0f && base->is_draw_center_enabled()) {
			fill->draw(p_canvas_item, p_rect);
		}
		Vector<Triangles> meshes;
		build_meshes(p_rect, part, meshes);
		for (const Triangles &t : meshes) {
			RID texture;
			if (t.texture_layer >= 0) {
				texture = layers[t.texture_layer]->get_rid();
			}
			rs->canvas_item_add_triangle_array(p_canvas_item, t.indices, t.points, t.colors, t.uvs, Vector<int>(), Vector<float>(), texture);
		}
	}
	for (int s = 0; s < 4; s++) {
		if (base->get_border_width((Side)s) > 0) {
			outline->draw(p_canvas_item, p_rect);
			break;
		}
	}
}

Rect2 StyleBoxCss::get_draw_rect(const Rect2 &p_rect) const {
	Rect2 rect = base.is_valid() ? base->get_draw_rect(p_rect) : p_rect;
	for (const ShadowSpec &s : shadows) {
		if (s.inset) {
			continue;
		}
		const float reach = MAX(0.0f, s.blur + s.spread);
		rect = rect.merge(Rect2(p_rect.position + s.offset, p_rect.size).grow(reach));
	}
	return rect;
}
