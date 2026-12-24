/**************************************************************************/
/*  element_draw.h                                                        */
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

#pragma once

#include "core/object/ref_counted.h"
#include "core/variant/callable.h"
#include "scene/resources/style_box.h"
#include "scene/resources/texture.h"
#include "servers/text/text_server.h"

// HtmlElement.on_draw() (task 641): drawing inside an element, with CanvasItem's calls. A page's graph, radial meter or minimap draws
// with draw_line(), draw_arc() and the rest of what a Control's _draw() has, and what it draws is part of the page: it sits where the
// element's background sits (over the background, under the border, the text and the children), in the element's stacking context,
// under the clips of the elements around it (a rounded overflow: hidden too), and in the layers of its ancestors (a transform, an
// opacity, a filter). That is what a <godot-slot> cannot do: its Control is drawn over the page, whatever the z-index.
//
// The element's callback is held by an HtmlElementDraw, which is a StyleBox so that it goes through the paint ops of -godot-stylebox
// (PAINT_STYLEBOX: the same place in the order of the box, the same chunks, clips and layers). The painter calls draw() when it records the
// element's chunk, and draw() calls the script with an HtmlDrawContext on the canvas item the painter hands it. queue_draw() raises
// serial, which the painter's hash of the op takes in, so the element's chunk is recorded again and nothing else.

class Font;

class HtmlDrawContext : public RefCounted {
	GDCLASS(HtmlDrawContext, RefCounted);

	RID item;
	Size2 size;
	Transform2D origin; // the border box's corner: (0, 0) of what the script draws
	bool live = false;

	bool _guard(const char *p_method) const;

protected:
	static void _bind_methods();

public:
	// The painter's calls around the script's callback.
	void begin(RID p_item, const Rect2 &p_rect);
	void end();

	Size2 get_size() const { return size; }

	void draw_line(const Point2 &p_from, const Point2 &p_to, const Color &p_color, real_t p_width = -1.0, bool p_antialiased = false);
	void draw_dashed_line(const Point2 &p_from, const Point2 &p_to, const Color &p_color, real_t p_width = -1.0, real_t p_dash = 2.0, bool p_aligned = true, bool p_antialiased = false);
	void draw_polyline(const Vector<Point2> &p_points, const Color &p_color, real_t p_width = -1.0, bool p_antialiased = false);
	void draw_polyline_colors(const Vector<Point2> &p_points, const Vector<Color> &p_colors, real_t p_width = -1.0, bool p_antialiased = false);
	void draw_arc(const Point2 &p_center, real_t p_radius, real_t p_start_angle, real_t p_end_angle, int p_point_count, const Color &p_color, real_t p_width = -1.0, bool p_antialiased = false);
	void draw_multiline(const Vector<Point2> &p_points, const Color &p_color, real_t p_width = -1.0, bool p_antialiased = false);
	void draw_multiline_colors(const Vector<Point2> &p_points, const Vector<Color> &p_colors, real_t p_width = -1.0, bool p_antialiased = false);
	void draw_rect(const Rect2 &p_rect, const Color &p_color, bool p_filled = true, real_t p_width = -1.0, bool p_antialiased = false);
	void draw_circle(const Point2 &p_pos, real_t p_radius, const Color &p_color, bool p_filled = true, real_t p_width = -1.0, bool p_antialiased = false);
	void draw_ellipse(const Point2 &p_pos, real_t p_major, real_t p_minor, const Color &p_color, bool p_filled = true, real_t p_width = -1.0, bool p_antialiased = false);
	void draw_colored_polygon(const Vector<Point2> &p_points, const Color &p_color, const Vector<Point2> &p_uvs = Vector<Point2>(), const Ref<Texture2D> &p_texture = Ref<Texture2D>());
	void draw_polygon(const Vector<Point2> &p_points, const Vector<Color> &p_colors, const Vector<Point2> &p_uvs = Vector<Point2>(), const Ref<Texture2D> &p_texture = Ref<Texture2D>());
	void draw_primitive(const Vector<Point2> &p_points, const Vector<Color> &p_colors, const Vector<Point2> &p_uvs = Vector<Point2>(), const Ref<Texture2D> &p_texture = Ref<Texture2D>());
	void draw_texture(const Ref<Texture2D> &p_texture, const Point2 &p_pos, const Color &p_modulate = Color(1, 1, 1, 1));
	void draw_texture_rect(const Ref<Texture2D> &p_texture, const Rect2 &p_rect, bool p_tile = false, const Color &p_modulate = Color(1, 1, 1, 1), bool p_transpose = false);
	void draw_texture_rect_region(const Ref<Texture2D> &p_texture, const Rect2 &p_rect, const Rect2 &p_src_rect, const Color &p_modulate = Color(1, 1, 1, 1), bool p_transpose = false, bool p_clip_uv = true);
	void draw_style_box(const Ref<StyleBox> &p_style_box, const Rect2 &p_rect);
	void draw_string(const Ref<Font> &p_font, const Point2 &p_pos, const String &p_text, HorizontalAlignment p_alignment = HORIZONTAL_ALIGNMENT_LEFT, float p_width = -1.0f, int p_font_size = 16, const Color &p_modulate = Color(1, 1, 1, 1), BitField<TextServer::JustificationFlag> p_jst_flags = TextServer::JUSTIFICATION_KASHIDA | TextServer::JUSTIFICATION_WORD_BOUND, TextServer::Direction p_direction = TextServer::DIRECTION_AUTO, TextServer::Orientation p_orientation = TextServer::ORIENTATION_HORIZONTAL);
	void draw_multiline_string(const Ref<Font> &p_font, const Point2 &p_pos, const String &p_text, HorizontalAlignment p_alignment = HORIZONTAL_ALIGNMENT_LEFT, float p_width = -1.0f, int p_font_size = 16, int p_max_lines = -1, const Color &p_modulate = Color(1, 1, 1, 1), BitField<TextServer::LineBreakFlag> p_brk_flags = TextServer::BREAK_MANDATORY | TextServer::BREAK_WORD_BOUND, BitField<TextServer::JustificationFlag> p_jst_flags = TextServer::JUSTIFICATION_KASHIDA | TextServer::JUSTIFICATION_WORD_BOUND, TextServer::Direction p_direction = TextServer::DIRECTION_AUTO, TextServer::Orientation p_orientation = TextServer::ORIENTATION_HORIZONTAL);
	void draw_set_transform(const Point2 &p_offset = Point2(), real_t p_rotation = 0.0, const Size2 &p_scale = Size2(1, 1));
	void draw_set_transform_matrix(const Transform2D &p_matrix);
};

class HtmlElementDraw : public StyleBox {
	GDCLASS(HtmlElementDraw, StyleBox);

	Callable callback;
	mutable Ref<HtmlDrawContext> context;
	mutable bool drawing = false;
	uint64_t serial = 1;

public:
	uint32_t node_generation = 0; // the element's generation: a box whose element is gone is not drawn

	void set_callback(const Callable &p_callback);
	const Callable &get_callback() const { return callback; }
	// The next recording of the element's chunk calls the script again.
	void invalidate() { serial++; }
	uint64_t get_serial() const { return serial; }

	virtual void draw(RID p_canvas_item, const Rect2 &p_rect) const override;
	virtual Rect2 get_draw_rect(const Rect2 &p_rect) const override { return p_rect; }
};
