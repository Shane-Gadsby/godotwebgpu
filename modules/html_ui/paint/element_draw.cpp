/**************************************************************************/
/*  element_draw.cpp                                                      */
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

#include "element_draw.h"

#include "core/object/class_db.h"
#include "scene/resources/atlas_texture.h"
#include "scene/resources/font.h"
#include "scene/resources/texture.h"
#include "scene/theme/theme_db.h"
#include "servers/rendering/rendering_server.h"

// ---- HtmlDrawContext ----

bool HtmlDrawContext::_guard(const char *p_method) const {
	ERR_FAIL_COND_V_MSG(!live || !item.is_valid(), false, vformat("HtmlDrawContext.%s() only works inside the callback given to HtmlElement.on_draw().", p_method));
	return true;
}

void HtmlDrawContext::begin(RID p_item, const Rect2 &p_rect) {
	item = p_item;
	size = p_rect.size;
	origin = Transform2D(0.0, p_rect.position);
	live = true;
	RenderingServer::get_singleton()->canvas_item_add_set_transform(item, origin);
}

void HtmlDrawContext::end() {
	if (live && item.is_valid()) {
		RenderingServer::get_singleton()->canvas_item_add_set_transform(item, Transform2D()); // the painter's runs are drawn with none
	}
	live = false;
	item = RID();
}

#define DRAW_GUARD(m_name) \
	if (!_guard(m_name)) { \
		return; \
	}

void HtmlDrawContext::draw_line(const Point2 &p_from, const Point2 &p_to, const Color &p_color, real_t p_width, bool p_antialiased) {
	DRAW_GUARD("draw_line");
	RenderingServer::get_singleton()->canvas_item_add_line(item, p_from, p_to, p_color, p_width, p_antialiased);
}

void HtmlDrawContext::draw_dashed_line(const Point2 &p_from, const Point2 &p_to, const Color &p_color, real_t p_width, real_t p_dash, bool p_aligned, bool p_antialiased) {
	DRAW_GUARD("draw_dashed_line");
	ERR_FAIL_COND(p_dash <= 0.0);
	RenderingServer *rs = RenderingServer::get_singleton();
	const float length = (p_to - p_from).length();
	const Vector2 step = p_dash * (p_to - p_from).normalized();
	if (length < p_dash || step == Vector2()) {
		rs->canvas_item_add_line(item, p_from, p_to, p_color, p_width, p_antialiased);
		return;
	}
	int steps = p_aligned ? (int)Math::ceil(length / p_dash) : (int)Math::floor(length / p_dash);
	if (steps % 2 == 0) {
		steps--;
	}
	Point2 off = p_from;
	if (p_aligned) {
		off += (p_to - p_from).normalized() * (length - steps * p_dash) / 2.0;
	}
	Vector<Vector2> points;
	points.resize(steps + 1);
	for (int i = 0; i < steps; i += 2) {
		points.write[i] = (i == 0) ? p_from : off;
		points.write[i + 1] = (p_aligned && i == steps - 1) ? p_to : (off + step);
		off += step * 2;
	}
	Vector<Color> colors = { p_color };
	rs->canvas_item_add_multiline(item, points, colors, p_width, p_antialiased);
}

void HtmlDrawContext::draw_polyline(const Vector<Point2> &p_points, const Color &p_color, real_t p_width, bool p_antialiased) {
	DRAW_GUARD("draw_polyline");
	Vector<Color> colors = { p_color };
	RenderingServer::get_singleton()->canvas_item_add_polyline(item, p_points, colors, p_width, p_antialiased);
}

void HtmlDrawContext::draw_polyline_colors(const Vector<Point2> &p_points, const Vector<Color> &p_colors, real_t p_width, bool p_antialiased) {
	DRAW_GUARD("draw_polyline_colors");
	RenderingServer::get_singleton()->canvas_item_add_polyline(item, p_points, p_colors, p_width, p_antialiased);
}

void HtmlDrawContext::draw_arc(const Point2 &p_center, real_t p_radius, real_t p_start_angle, real_t p_end_angle, int p_point_count, const Color &p_color, real_t p_width, bool p_antialiased) {
	DRAW_GUARD("draw_arc");
	ERR_FAIL_COND_MSG(p_point_count < 2, "HtmlDrawContext.draw_arc() needs point_count of at least 2.");
	Vector<Point2> points;
	points.resize(p_point_count);
	Point2 *points_ptr = points.ptrw();
	// A difference of more than a full circle is clamped to one, so the arc does not overlap itself (as CanvasItem.draw_arc() does).
	const real_t delta_angle = CLAMP(p_end_angle - p_start_angle, -Math::TAU, Math::TAU);
	for (int i = 0; i < p_point_count; i++) {
		const real_t theta = (i / (p_point_count - 1.0f)) * delta_angle + p_start_angle;
		points_ptr[i] = p_center + Vector2(p_radius * Math::cos(theta), p_radius * Math::sin(theta));
	}
	Vector<Color> colors = { p_color };
	RenderingServer::get_singleton()->canvas_item_add_polyline(item, points, colors, p_width, p_antialiased);
}

void HtmlDrawContext::draw_multiline(const Vector<Point2> &p_points, const Color &p_color, real_t p_width, bool p_antialiased) {
	DRAW_GUARD("draw_multiline");
	Vector<Color> colors = { p_color };
	RenderingServer::get_singleton()->canvas_item_add_multiline(item, p_points, colors, p_width, p_antialiased);
}

void HtmlDrawContext::draw_multiline_colors(const Vector<Point2> &p_points, const Vector<Color> &p_colors, real_t p_width, bool p_antialiased) {
	DRAW_GUARD("draw_multiline_colors");
	RenderingServer::get_singleton()->canvas_item_add_multiline(item, p_points, p_colors, p_width, p_antialiased);
}

void HtmlDrawContext::draw_rect(const Rect2 &p_rect, const Color &p_color, bool p_filled, real_t p_width, bool p_antialiased) {
	DRAW_GUARD("draw_rect");
	RenderingServer *rs = RenderingServer::get_singleton();
	const Rect2 rect = p_rect.abs();
	if (p_filled) {
		rs->canvas_item_add_rect(item, rect, p_color, p_antialiased);
	} else if (p_width >= rect.size.width || p_width >= rect.size.height) {
		rs->canvas_item_add_rect(item, rect.grow(0.5f * p_width), p_color, p_antialiased);
	} else {
		Vector<Vector2> points;
		points.resize(5);
		points.write[0] = rect.position;
		points.write[1] = rect.position + Vector2(rect.size.x, 0);
		points.write[2] = rect.position + rect.size;
		points.write[3] = rect.position + Vector2(0, rect.size.y);
		points.write[4] = rect.position;
		Vector<Color> colors = { p_color };
		rs->canvas_item_add_polyline(item, points, colors, p_width, p_antialiased);
	}
}

void HtmlDrawContext::draw_ellipse(const Point2 &p_pos, real_t p_major, real_t p_minor, const Color &p_color, bool p_filled, real_t p_width, bool p_antialiased) {
	DRAW_GUARD("draw_ellipse");
	RenderingServer *rs = RenderingServer::get_singleton();
	if (p_filled) {
		rs->canvas_item_add_ellipse(item, p_pos, p_major, p_minor, p_color, p_antialiased);
	} else if (p_width >= 2.0 * MAX(p_major, p_minor)) {
		rs->canvas_item_add_ellipse(item, p_pos, p_major + 0.5 * p_width, p_minor + 0.5 * p_width, p_color, p_antialiased);
	} else {
		const int circle_segments = 64;
		Vector<Vector2> points;
		points.resize(circle_segments + 1);
		Vector2 *points_ptr = points.ptrw();
		const real_t circle_point_step = Math::TAU / circle_segments;
		for (int i = 0; i < circle_segments; i++) {
			const float angle = i * circle_point_step;
			points_ptr[i] = Vector2(Math::cos(angle) * p_major, Math::sin(angle) * p_minor) + p_pos;
		}
		points_ptr[circle_segments] = points_ptr[0];
		Vector<Color> colors = { p_color };
		rs->canvas_item_add_polyline(item, points, colors, p_width, p_antialiased);
	}
}

void HtmlDrawContext::draw_circle(const Point2 &p_pos, real_t p_radius, const Color &p_color, bool p_filled, real_t p_width, bool p_antialiased) {
	draw_ellipse(p_pos, p_radius, p_radius, p_color, p_filled, p_width, p_antialiased);
}

void HtmlDrawContext::draw_polygon(const Vector<Point2> &p_points, const Vector<Color> &p_colors, const Vector<Point2> &p_uvs, const Ref<Texture2D> &p_texture) {
	DRAW_GUARD("draw_polygon");
	const Ref<AtlasTexture> atlas = p_texture;
	if (atlas.is_valid() && atlas->get_atlas().is_valid()) {
		const Ref<Texture2D> &texture = atlas->get_atlas();
		const Vector2 atlas_size = texture->get_size();
		const Vector2 remap_min = atlas->get_region().position / atlas_size;
		const Vector2 remap_max = atlas->get_region().get_end() / atlas_size;
		PackedVector2Array uvs = p_uvs;
		for (Vector2 &p : uvs) {
			p.x = Math::remap(p.x, 0, 1, remap_min.x, remap_max.x);
			p.y = Math::remap(p.y, 0, 1, remap_min.y, remap_max.y);
		}
		RenderingServer::get_singleton()->canvas_item_add_polygon(item, p_points, p_colors, uvs, texture->get_rid());
	} else {
		RenderingServer::get_singleton()->canvas_item_add_polygon(item, p_points, p_colors, p_uvs, p_texture.is_valid() ? p_texture->get_rid() : RID());
	}
}

void HtmlDrawContext::draw_colored_polygon(const Vector<Point2> &p_points, const Color &p_color, const Vector<Point2> &p_uvs, const Ref<Texture2D> &p_texture) {
	draw_polygon(p_points, { p_color }, p_uvs, p_texture);
}

void HtmlDrawContext::draw_primitive(const Vector<Point2> &p_points, const Vector<Color> &p_colors, const Vector<Point2> &p_uvs, const Ref<Texture2D> &p_texture) {
	DRAW_GUARD("draw_primitive");
	RenderingServer::get_singleton()->canvas_item_add_primitive(item, p_points, p_colors, p_uvs, p_texture.is_valid() ? p_texture->get_rid() : RID());
}

void HtmlDrawContext::draw_texture(const Ref<Texture2D> &p_texture, const Point2 &p_pos, const Color &p_modulate) {
	DRAW_GUARD("draw_texture");
	ERR_FAIL_COND(p_texture.is_null());
	p_texture->draw(item, p_pos, p_modulate, false);
}

void HtmlDrawContext::draw_texture_rect(const Ref<Texture2D> &p_texture, const Rect2 &p_rect, bool p_tile, const Color &p_modulate, bool p_transpose) {
	DRAW_GUARD("draw_texture_rect");
	ERR_FAIL_COND(p_texture.is_null());
	p_texture->draw_rect(item, p_rect, p_tile, p_modulate, p_transpose);
}

void HtmlDrawContext::draw_texture_rect_region(const Ref<Texture2D> &p_texture, const Rect2 &p_rect, const Rect2 &p_src_rect, const Color &p_modulate, bool p_transpose, bool p_clip_uv) {
	DRAW_GUARD("draw_texture_rect_region");
	ERR_FAIL_COND(p_texture.is_null());
	p_texture->draw_rect_region(item, p_rect, p_src_rect, p_modulate, p_transpose, p_clip_uv);
}

void HtmlDrawContext::draw_style_box(const Ref<StyleBox> &p_style_box, const Rect2 &p_rect) {
	DRAW_GUARD("draw_style_box");
	ERR_FAIL_COND(p_style_box.is_null());
	p_style_box->draw(item, p_rect);
}

static Ref<Font> _font_or_fallback(const Ref<Font> &p_font) {
	if (p_font.is_valid()) {
		return p_font;
	}
	return ThemeDB::get_singleton()->get_fallback_font();
}

void HtmlDrawContext::draw_string(const Ref<Font> &p_font, const Point2 &p_pos, const String &p_text, HorizontalAlignment p_alignment, float p_width, int p_font_size, const Color &p_modulate, BitField<TextServer::JustificationFlag> p_jst_flags, TextServer::Direction p_direction, TextServer::Orientation p_orientation) {
	DRAW_GUARD("draw_string");
	const Ref<Font> font = _font_or_fallback(p_font);
	ERR_FAIL_COND(font.is_null());
	font->draw_string(item, p_pos, p_text, p_alignment, p_width, p_font_size, p_modulate, p_jst_flags, p_direction, p_orientation);
}

void HtmlDrawContext::draw_multiline_string(const Ref<Font> &p_font, const Point2 &p_pos, const String &p_text, HorizontalAlignment p_alignment, float p_width, int p_font_size, int p_max_lines, const Color &p_modulate, BitField<TextServer::LineBreakFlag> p_brk_flags, BitField<TextServer::JustificationFlag> p_jst_flags, TextServer::Direction p_direction, TextServer::Orientation p_orientation) {
	DRAW_GUARD("draw_multiline_string");
	const Ref<Font> font = _font_or_fallback(p_font);
	ERR_FAIL_COND(font.is_null());
	font->draw_multiline_string(item, p_pos, p_text, p_alignment, p_width, p_font_size, p_max_lines, p_modulate, p_brk_flags, p_jst_flags, p_direction, p_orientation);
}

void HtmlDrawContext::draw_set_transform(const Point2 &p_offset, real_t p_rotation, const Size2 &p_scale) {
	draw_set_transform_matrix(Transform2D(p_rotation, p_scale, 0.0, p_offset));
}

void HtmlDrawContext::draw_set_transform_matrix(const Transform2D &p_matrix) {
	DRAW_GUARD("draw_set_transform_matrix");
	RenderingServer::get_singleton()->canvas_item_add_set_transform(item, origin * p_matrix);
}

void HtmlDrawContext::_bind_methods() {
	ClassDB::bind_method(D_METHOD("get_size"), &HtmlDrawContext::get_size);
	ClassDB::bind_method(D_METHOD("draw_line", "from", "to", "color", "width", "antialiased"), &HtmlDrawContext::draw_line, DEFVAL(-1.0), DEFVAL(false));
	ClassDB::bind_method(D_METHOD("draw_dashed_line", "from", "to", "color", "width", "dash", "aligned", "antialiased"), &HtmlDrawContext::draw_dashed_line, DEFVAL(-1.0), DEFVAL(2.0), DEFVAL(true), DEFVAL(false));
	ClassDB::bind_method(D_METHOD("draw_polyline", "points", "color", "width", "antialiased"), &HtmlDrawContext::draw_polyline, DEFVAL(-1.0), DEFVAL(false));
	ClassDB::bind_method(D_METHOD("draw_polyline_colors", "points", "colors", "width", "antialiased"), &HtmlDrawContext::draw_polyline_colors, DEFVAL(-1.0), DEFVAL(false));
	ClassDB::bind_method(D_METHOD("draw_arc", "center", "radius", "start_angle", "end_angle", "point_count", "color", "width", "antialiased"), &HtmlDrawContext::draw_arc, DEFVAL(-1.0), DEFVAL(false));
	ClassDB::bind_method(D_METHOD("draw_multiline", "points", "color", "width", "antialiased"), &HtmlDrawContext::draw_multiline, DEFVAL(-1.0), DEFVAL(false));
	ClassDB::bind_method(D_METHOD("draw_multiline_colors", "points", "colors", "width", "antialiased"), &HtmlDrawContext::draw_multiline_colors, DEFVAL(-1.0), DEFVAL(false));
	ClassDB::bind_method(D_METHOD("draw_rect", "rect", "color", "filled", "width", "antialiased"), &HtmlDrawContext::draw_rect, DEFVAL(true), DEFVAL(-1.0), DEFVAL(false));
	ClassDB::bind_method(D_METHOD("draw_circle", "position", "radius", "color", "filled", "width", "antialiased"), &HtmlDrawContext::draw_circle, DEFVAL(true), DEFVAL(-1.0), DEFVAL(false));
	ClassDB::bind_method(D_METHOD("draw_ellipse", "position", "major", "minor", "color", "filled", "width", "antialiased"), &HtmlDrawContext::draw_ellipse, DEFVAL(true), DEFVAL(-1.0), DEFVAL(false));
	ClassDB::bind_method(D_METHOD("draw_colored_polygon", "points", "color", "uvs", "texture"), &HtmlDrawContext::draw_colored_polygon, DEFVAL(PackedVector2Array()), DEFVAL(Variant()));
	ClassDB::bind_method(D_METHOD("draw_polygon", "points", "colors", "uvs", "texture"), &HtmlDrawContext::draw_polygon, DEFVAL(PackedVector2Array()), DEFVAL(Variant()));
	ClassDB::bind_method(D_METHOD("draw_primitive", "points", "colors", "uvs", "texture"), &HtmlDrawContext::draw_primitive, DEFVAL(PackedVector2Array()), DEFVAL(Variant()));
	ClassDB::bind_method(D_METHOD("draw_texture", "texture", "position", "modulate"), &HtmlDrawContext::draw_texture, DEFVAL(Color(1, 1, 1, 1)));
	ClassDB::bind_method(D_METHOD("draw_texture_rect", "texture", "rect", "tile", "modulate", "transpose"), &HtmlDrawContext::draw_texture_rect, DEFVAL(false), DEFVAL(Color(1, 1, 1, 1)), DEFVAL(false));
	ClassDB::bind_method(D_METHOD("draw_texture_rect_region", "texture", "rect", "src_rect", "modulate", "transpose", "clip_uv"), &HtmlDrawContext::draw_texture_rect_region, DEFVAL(Color(1, 1, 1, 1)), DEFVAL(false), DEFVAL(true));
	ClassDB::bind_method(D_METHOD("draw_style_box", "style_box", "rect"), &HtmlDrawContext::draw_style_box);
	ClassDB::bind_method(D_METHOD("draw_string", "font", "position", "text", "alignment", "width", "font_size", "modulate", "justification_flags", "direction", "orientation"), &HtmlDrawContext::draw_string, DEFVAL(HORIZONTAL_ALIGNMENT_LEFT), DEFVAL(-1.0f), DEFVAL(16), DEFVAL(Color(1, 1, 1, 1)), DEFVAL(TextServer::JUSTIFICATION_KASHIDA | TextServer::JUSTIFICATION_WORD_BOUND), DEFVAL(TextServer::DIRECTION_AUTO), DEFVAL(TextServer::ORIENTATION_HORIZONTAL));
	ClassDB::bind_method(D_METHOD("draw_multiline_string", "font", "position", "text", "alignment", "width", "font_size", "max_lines", "modulate", "brk_flags", "justification_flags", "direction", "orientation"), &HtmlDrawContext::draw_multiline_string, DEFVAL(HORIZONTAL_ALIGNMENT_LEFT), DEFVAL(-1.0f), DEFVAL(16), DEFVAL(-1), DEFVAL(Color(1, 1, 1, 1)), DEFVAL(TextServer::BREAK_MANDATORY | TextServer::BREAK_WORD_BOUND), DEFVAL(TextServer::JUSTIFICATION_KASHIDA | TextServer::JUSTIFICATION_WORD_BOUND), DEFVAL(TextServer::DIRECTION_AUTO), DEFVAL(TextServer::ORIENTATION_HORIZONTAL));
	ClassDB::bind_method(D_METHOD("draw_set_transform", "position", "rotation", "scale"), &HtmlDrawContext::draw_set_transform, DEFVAL(Point2()), DEFVAL(0.0), DEFVAL(Size2(1, 1)));
	ClassDB::bind_method(D_METHOD("draw_set_transform_matrix", "xform"), &HtmlDrawContext::draw_set_transform_matrix);
}

// ---- HtmlElementDraw ----

void HtmlElementDraw::set_callback(const Callable &p_callback) {
	callback = p_callback;
	serial++;
}

void HtmlElementDraw::draw(RID p_canvas_item, const Rect2 &p_rect) const {
	// (The painter asks for a rectangle of rows with no item when it only rewrites the rows of what it drew before.)
	if (!p_canvas_item.is_valid() || !callback.is_valid() || drawing || p_rect.size.x <= 0.0f || p_rect.size.y <= 0.0f) {
		return;
	}
	if (context.is_null()) {
		context.instantiate();
	}
	drawing = true;
	Ref<HtmlDrawContext> ctx = context; // (kept alive over the call: the script may drop the callback)
	ctx->begin(p_canvas_item, p_rect);
	const Variant arg = ctx;
	const Variant *args[1] = { &arg };
	Callable::CallError err;
	Variant ret;
	callback.callp(args, 1, ret, err);
	ctx->end();
	drawing = false;
	if (err.error != Callable::CallError::CALL_OK) {
		ERR_PRINT_ONCE(vformat("HtmlElement.on_draw(): the callback could not be called with one argument (%s).", Variant::get_callable_error_text(callback, args, 1, err)));
	}
}
