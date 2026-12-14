/**************************************************************************/
/*  test_html_ui_inline_decoration.h                                      */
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

#include "core/io/image.h"
#include "core/os/os.h"
#include "tests/test_macros.h"

#include "modules/html_ui/layout/layout_tree.h"
#include "modules/html_ui/paint/display_list.h"
#include "modules/html_ui/tests/test_html_ui_style.h"
#include "modules/html_ui/view/html_element.h"
#include "modules/html_ui/view/html_view.h"

// box-decoration-break (slice and clone) on boxes cut over lines, border-image on inline fragments (the strip Blink draws for slice, a
// whole one per fragment for clone) and on tables with collapsed borders (ignored). Chrome holds the geometry and the pixels:
// parity inline_decoration_break, pixel bi_inline and bi_table_collapse.

namespace TestHtmlUIInlineDecoration {

using namespace HtmlUI;

static String frame_png() {
	Ref<Image> img = Image::create_empty(48, 48, false, Image::FORMAT_RGBA8);
	for (int y = 0; y < 48; y++) {
		for (int x = 0; x < 48; x++) {
			img->set_pixel(x, y, Color::from_rgba8(x * 5, y * 5, 128, 255));
		}
	}
	const String path = OS::get_singleton()->get_temp_path().path_join("html_ui_inline_decoration_frame.png");
	img->save_png(path);
	return path;
}

static HtmlView *make_view(const String &p_html, Size2 p_size = Size2(400, 300)) {
	HtmlView *view = memnew(HtmlView);
	view->set_content_minimum_size(false);
	view->set_size(p_size);
	view->set_allowed_roots(PackedStringArray({ "res://", OS::get_singleton()->get_temp_path() }));
	view->load_html_string("<body style='margin:0;font:16px/20px sans-serif'>" + p_html + "</body>");
	view->update_now();
	return view;
}

static int count_ops(HtmlView *p_view, PaintOpType p_type) {
	int n = 0;
	for (const PaintOp &op : p_view->get_display_list().ops) {
		n += op.type == p_type ? 1 : 0;
	}
	return n;
}

TEST_CASE("[HtmlUI][InlineDecoration] box-decoration-break parses, serialises, takes its prefixed name and does not inherit") {
	using TestHtmlUIStyle::value_of;
	CHECK(value_of("box-decoration-break", "slice") == "slice");
	CHECK(value_of("box-decoration-break", "clone") == "clone");
	CHECK(value_of("-webkit-box-decoration-break", "clone") == "clone");
	CHECK(value_of("box-decoration-break", "both") == "<invalid>");
	HtmlView *view = make_view("<p id=p style='box-decoration-break:clone'><span id=s>x</span></p>");
	CHECK(view->get_computed_style(view->get_element_by_id("p"), "box-decoration-break") == "clone");
	CHECK(view->get_computed_style(view->get_element_by_id("s"), "box-decoration-break") == "slice");
	memdelete(view);
}

static Vector<Rect2> fragments_of(HtmlView *p_view, const String &p_id) {
	Vector<Rect2> out;
	const LayoutTree &tree = p_view->get_layout_tree();
	const BoxId box = tree.node_to_box[p_view->get_element_by_id(p_id)->get_node()];
	for (const InlineFragment &f : tree.boxes[box].inline_fragments) {
		out.push_back(f.border_rect);
	}
	return out;
}

TEST_CASE("[HtmlUI][InlineDecoration] a cloned box repeats its start edge at the start of every line it is cut over") {
	const String text = "one two three four five six seven eight nine ten eleven twelve";
	const String span = "<span id=s style='padding:0 10px 0 6px;border:2px solid #36c;margin:0 5px;box-decoration-break:%s'>" + text + "</span>";
	HtmlView *slice = make_view("<p style='width:160px;margin:0'>" + span.replace("%s", "slice") + "</p>");
	HtmlView *clone = make_view("<p style='width:160px;margin:0'>" + span.replace("%s", "clone") + "</p>");
	const Vector<Rect2> a = fragments_of(slice, "s"), c = fragments_of(clone, "s");
	REQUIRE(a.size() >= 3);
	REQUIRE(c.size() >= 3);
	// Sliced: the continuation lines start at the left edge. Cloned: after the margin (5), where the border box starts again.
	CHECK(a[1].position.x == doctest::Approx(0.0f));
	CHECK(c[1].position.x == doctest::Approx(5.0f));
	// A fragment of a cloned box has both of its sides: the box is as wide as its content plus 8 + 6 + 10 + 2... padding and borders.
	CHECK(c[1].size.x > a[1].size.x + 15.0f);
	// The edge it repeats at the start takes room from the line, so the cloned box needs at least as many lines.
	CHECK(c.size() >= a.size());
	memdelete(slice);
	memdelete(clone);
}

TEST_CASE("[HtmlUI][InlineDecoration] border-image on a box cut over lines: one strip, clipped to each fragment, or one image a fragment") {
	const String frame = frame_png();
	const String style = "<style>.w{width:150px;line-height:44px} i{display:inline-block;width:40px;height:14px;margin-right:4px}"
						 " .s{border:12px solid #f0f;border-image:url(" +
			frame + ") 16;padding:0 6px;margin:0 4px}</style>";
	const String content = "<span class='s' %s><i></i><i></i><i></i><i></i><i></i></span>";
	HtmlView *slice = make_view(style + "<div class=w>" + content.replace("%s", "") + "</div>");
	HtmlView *clone = make_view(style + "<div class=w>" + content.replace("%s", "style='box-decoration-break:clone'") + "</div>");
	// Both draw the image (nothing is left of the plain border), and what slice draws it with is a clip per fragment.
	CHECK(count_ops(slice, PAINT_IMAGE) > 0);
	CHECK(count_ops(clone, PAINT_IMAGE) > 0);
	CHECK(count_ops(slice, PAINT_PUSH_CLIP) >= 2);
	CHECK(count_ops(clone, PAINT_PUSH_CLIP) == 0);
	// A cloned box has the whole frame on every fragment, so no piece is wider than its fragment; the strip of a sliced one is as wide as all
	// the fragments together, so its top and bottom pieces reach past the fragment they are clipped to.
	auto widest_piece = [](HtmlView *p_view) {
		float w = 0.0f;
		for (const PaintOp &op : p_view->get_display_list().ops) {
			w = op.type == PAINT_IMAGE ? MAX(w, op.shape.rect.size.x) : w;
		}
		return w;
	};
	float widest_fragment = 0.0f;
	for (const Box &b : slice->get_layout_tree().boxes) {
		for (const InlineFragment &f : b.inline_fragments) {
			widest_fragment = MAX(widest_fragment, f.border_rect.size.x);
		}
	}
	CHECK(widest_piece(slice) > widest_fragment);
	CHECK(widest_piece(clone) <= widest_fragment + 0.01f);
	memdelete(slice);
	memdelete(clone);
}

TEST_CASE("[HtmlUI][InlineDecoration] a table with collapsed borders ignores border-image, a separated one draws it") {
	const String frame = frame_png();
	const String table = "<style>table{border:12px solid #36c;border-image:url(" + frame + ") 16} td{width:30px;height:20px;padding:0;border:6px solid #36c;border-image:url(" + frame + ") 16}</style>"
																																														 "<table style='border-collapse:%s'><tr><td></td><td></td></tr></table>";
	HtmlView *collapsed = make_view(table.replace("%s", "collapse"));
	HtmlView *separate = make_view(table.replace("%s", "separate"));
	CHECK(count_ops(collapsed, PAINT_IMAGE) == 0);
	CHECK(count_ops(separate, PAINT_IMAGE) > 0);
	memdelete(collapsed);
	memdelete(separate);
}

} // namespace TestHtmlUIInlineDecoration
