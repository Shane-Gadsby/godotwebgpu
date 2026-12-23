/**************************************************************************/
/*  test_html_ui_list_marker_shapes.h                                     */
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

#include "tests/test_macros.h"

#include "modules/html_ui/view/html_element.h"
#include "modules/html_ui/view/html_view.h"

// list-style disc, circle and square are shapes, as Blink's ListMarkerPainter draws them (never a glyph): a square of
// (ascent * 2 / 3 + 1) / 2 px on whole pixels, at (1, 3 * (ascent - ascent * 2 / 3) / 2) from the start of the marker's fragment.

namespace TestHtmlUIListMarkerShapes {

using namespace HtmlUI;

static HtmlView *make(const String &p_html) {
	HtmlView *view = memnew(HtmlView);
	view->set_size(Size2(400, 300));
	view->load_html_string("<style>html{font-size:16px} body{margin:0} ul{margin:0;padding:0 0 0 60px}</style>" + p_html);
	view->update_now();
	return view;
}

// The marker text box (the one drawn as a shape when it has a shape), with the box it sits in.
struct Marker {
	BoxId text = INVALID_BOX;
	const Box *box = nullptr;
};

static Marker find_marker(HtmlView *p_view) {
	const LayoutTree &tree = p_view->get_layout_tree();
	Marker m;
	for (BoxId i = 0; i < (BoxId)tree.boxes.size(); i++) {
		const Box &bx = tree.boxes[i];
		if (bx.type == BOX_TEXT && bx.pseudo == PSEUDO_ELEMENT_MARKER) {
			m.text = i;
			m.box = &bx;
			return m;
		}
	}
	return m;
}

static int blink_size(int p_ascent) {
	return (p_ascent * 2 / 3 + 1) / 2;
}

static Vector<PaintOp> ops_of_box(HtmlView *p_view, BoxId p_box) {
	Vector<PaintOp> out;
	for (const PaintOp &op : p_view->get_display_list().ops) {
		if (op.box == p_box) {
			out.push_back(op);
		}
	}
	return out;
}

TEST_CASE("[HtmlUI][ListMarker] disc, circle and square are drawn as shapes of Blink's size, not as glyphs") {
	// What Chrome 159 measured with Inter at 10, 13, 16, 20, 24, 32 and 40 px: the ascent and the square's side.
	const int chrome_ascent[] = { 10, 13, 16, 19, 23, 31, 39 };
	const int chrome_side[] = { 3, 4, 5, 6, 8, 10, 13 };
	for (int i = 0; i < 7; i++) {
		CHECK(blink_size(chrome_ascent[i]) == chrome_side[i]);
	}
	for (const char *type : { "disc", "circle", "square" }) {
		HtmlView *view = make(vformat("<ul style='list-style:%s'><li id=a style='font-size:24px'>x</li></ul>", type));
		const Marker m = find_marker(view);
		REQUIRE(m.box != nullptr);
		CHECK(m.box->marker_shape == (String(type) == "disc" ? 1 : (String(type) == "circle" ? 2 : 3)));
		const Vector<PaintOp> ops = ops_of_box(view, m.text);
		REQUIRE(ops.size() == 1);
		const int side = blink_size(m.box->rare().marker_ascent);
		CHECK(ops[0].type == PAINT_BOX); // (no PAINT_TEXT: the glyph is not drawn)
		const Rect2 r = ops[0].shape.rect;
		if (m.box->marker_shape == 2) {
			CHECK(Math::is_equal_approx(r.size.x, (real_t)side + 2)); // stroked 1 px on the square's edge: the border box is a pixel past it each side
			CHECK(ops[0].border_widths[0] == 1.0f);
			CHECK(ops[0].color.a == 0.0f); // not filled
		} else {
			CHECK(Math::is_equal_approx(r.size.x, (real_t)side));
			CHECK(ops[0].color.a == 1.0f);
		}
		CHECK(Math::is_equal_approx(r.size.x, r.size.y));
		memdelete(view);
	}
}

TEST_CASE("[HtmlUI][ListMarker] the shape sits where Blink puts it, outside and inside") {
	HtmlView *view = make("<ul><li id=a style='font-size:20px;list-style:square'>x</li></ul>"
						  "<ul><li id=b style='font-size:20px;list-style:square inside'>x</li></ul>");
	const LayoutTree &tree = view->get_layout_tree();
	Dom &dom = view->get_dom();
	int found = 0;
	for (BoxId i = 0; i < (BoxId)tree.boxes.size(); i++) {
		const Box &bx = tree.boxes[i];
		if (bx.type != BOX_TEXT || bx.pseudo != PSEUDO_ELEMENT_MARKER || bx.marker_shape == 0) {
			continue;
		}
		const Vector<PaintOp> ops = ops_of_box(view, i);
		REQUIRE(ops.size() == 1);
		const int asc = bx.rare().marker_ascent;
		const NodeId li = tree.boxes[bx.parent].node; // the marker's holder: the item's pseudo-element box
		const bool inside = li == dom.get_element_by_id(StringName("b"));
		const Rect2 item = tree.boxes[tree.node_to_box[li]].border_rect;
		const float left = item.position.x; // 60: the list's padding
		const Rect2 r = ops[0].shape.rect;
		// Outside, the marker's fragment starts (ascent * 2 / 3 + 7 + 1) before the item, and the square 1 px into it; inside the fragment
		// starts 1 px before the item (a margin of -1).
		CHECK(Math::abs(r.position.x - (inside ? left : left - (asc * 2 / 3 + 8) + 1)) < 0.51f);
		// Vertically it is baseline - ascent + 3 * (ascent - ascent * 2 / 3) / 2 from the line.
		const TextFragment &f = bx.text_fragments[0];
		CHECK(Math::abs(r.position.y - (f.baseline - asc + 3 * (asc - asc * 2 / 3) / 2)) < 0.51f);
		CHECK(r.position.x == Math::floor(r.position.x)); // whole pixels
		CHECK(r.position.y == Math::floor(r.position.y));
		found++;
	}
	CHECK(found == 2);
	memdelete(view);
}

TEST_CASE("[HtmlUI][ListMarker] the shape takes the marker's colour, and a marker with content or another type is text") {
	HtmlView *view = make("<ul style='list-style:disc'><li style='color:#336699'>x</li></ul>");
	Marker m = find_marker(view);
	REQUIRE(m.box != nullptr);
	Vector<PaintOp> ops = ops_of_box(view, m.text);
	REQUIRE(ops.size() == 1);
	CHECK(ops[0].color.is_equal_approx(Color::hex(0x336699ff)));
	memdelete(view);
	view = make("<style>li::marker{color:#ff0000}</style><ul><li>x</li></ul>");
	m = find_marker(view);
	ops = ops_of_box(view, m.text);
	REQUIRE(ops.size() == 1);
	CHECK(ops[0].color.is_equal_approx(Color(1, 0, 0)));
	memdelete(view);
	// Not shapes: a decimal number, a disclosure triangle (a glyph in Blink too), a string and ::marker { content }.
	for (const char *css : { "list-style:decimal", "list-style:disclosure-closed", "list-style-type:'ab'", "" }) {
		const String page = String(css).is_empty() ? String("<style>li::marker{content:'*'}</style><ul><li>x</li></ul>") : vformat("<ul style=\"%s\"><li>x</li></ul>", css);
		view = make(page);
		m = find_marker(view);
		REQUIRE(m.box != nullptr);
		CHECK(m.box->marker_shape == 0);
		ops = ops_of_box(view, m.text);
		REQUIRE(ops.size() >= 1);
		CHECK(ops[0].type == PAINT_TEXT);
		memdelete(view);
	}
}

TEST_CASE("[HtmlUI][ListMarker] in vertical writing the shape is turned a quarter, above the item") {
	HtmlView *view = make("<ul style='position:absolute;left:100px;top:0;writing-mode:vertical-rl;list-style:disc;padding:60px 0 0 0'><li style='font-size:20px'>x</li></ul>");
	const Marker m = find_marker(view);
	REQUIRE(m.box != nullptr);
	REQUIRE(m.box->marker_shape == 1);
	const Vector<PaintOp> ops = ops_of_box(view, m.text);
	REQUIRE(ops.size() == 1);
	const TextFragment &f = m.box->text_fragments[0];
	const int asc = m.box->rare().marker_ascent;
	const int side = blink_size(asc);
	CHECK(f.baseline_x);
	// Along the line the shape is 1 px into the fragment; across it, the ascent runs from the right edge (the top of the glyphs).
	CHECK(Math::abs(ops[0].shape.rect.position.x - (f.rect.get_end().x - 3 * (asc - asc * 2 / 3) / 2 - side)) < 0.51f);
	CHECK(Math::abs(ops[0].shape.rect.position.y - (f.rect.position.y + 1)) < 0.51f);
	CHECK(ops[0].shape.rect.position.y < 60.0f); // in the padding before the item's first line
	CHECK(Math::is_equal_approx(ops[0].shape.rect.size.x, (real_t)side));
	memdelete(view);
}

} // namespace TestHtmlUIListMarkerShapes
