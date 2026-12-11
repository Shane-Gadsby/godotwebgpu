/**************************************************************************/
/*  test_html_ui_paint.h                                                  */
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

#include "modules/html_ui/view/html_view.h"

namespace TestHtmlUIPaint {

using namespace HtmlUI;

static HtmlView *make_view(const String &p_html) {
	HtmlView *view = memnew(HtmlView);
	view->set_size(Size2(400, 300));
	view->load_html_string(p_html);
	view->update_now();
	return view;
}

static int count_ops(const DisplayList &p_list, PaintOpType p_type) {
	int n = 0;
	for (const PaintOp &op : p_list.ops) {
		n += op.type == p_type ? 1 : 0;
	}
	return n;
}

TEST_CASE("[HtmlUI][Paint] text inside a stacking context, a transform or an overflow clip is still painted") {
	const char *wrappers[] = {
		"opacity:0.5",
		"transform:translateY(2px)",
		"position:relative;z-index:1",
		"overflow:hidden;border-radius:6px",
		"position:relative",
	};
	for (const char *w : wrappers) {
		HtmlView *view = make_view(String("<p><span style='") + w + "'>label</span></p><div style='" + w + "'>hello</div>");
		CHECK_MESSAGE(count_ops(view->get_display_list(), PAINT_TEXT) == 2, w);
		memdelete(view);
	}
}

TEST_CASE("[HtmlUI][Paint] a border-only box has a transparent fill") {
	HtmlView *view = make_view("<div style='height:20px;border-bottom:1px solid red'></div>");
	int found = 0;
	for (const PaintOp &op : view->get_display_list().ops) {
		if (op.type == PAINT_BOX && op.border_widths[2] > 0.0f) {
			found++;
			CHECK(op.color.a == doctest::Approx(0.0f));
		}
	}
	CHECK(found == 1);
	memdelete(view);
}

static String rows_html(int p_rows, const String &p_style) {
	String h;
	for (int i = 0; i < p_rows; i++) {
		h += vformat("<div style='height:20px;%s'>row %d</div>", p_style, i);
	}
	return h;
}

// The y of the top of every text fragment painted, sorted.
static Vector<int> text_tops(HtmlView *p_view, float p_from, float p_to) {
	Vector<int> tops;
	for (const PaintOp &op : p_view->get_display_list().ops) {
		if (op.type == PAINT_TEXT) {
			const float y = p_view->get_layout_tree().boxes[op.box].border_rect.position.y;
			if (y >= p_from && y < p_to) {
				tops.push_back((int)y);
			}
		}
	}
	tops.sort();
	return tops;
}

TEST_CASE("[HtmlUI][Paint] content-visibility: auto paints only what can be seen, and what it paints is what was painted without it") {
	HtmlView *plain = make_view(rows_html(300, ""));
	HtmlView *cv = make_view(rows_html(300, "content-visibility:auto"));
	CHECK(count_ops(plain->get_display_list(), PAINT_TEXT) == 300);
	CHECK(count_ops(cv->get_display_list(), PAINT_TEXT) < 40); // The 300 px view and a margin below it.
	for (float scroll : { 0.0f, 20.0f, 1000.0f, 3000.0f, 5700.0f }) {
		plain->set_scroll_offset(Vector2(0, scroll));
		cv->set_scroll_offset(Vector2(0, scroll));
		plain->update_now();
		cv->update_now();
		const Vector<int> want = text_tops(plain, scroll - 20.0f, scroll + 300.0f);
		const Vector<int> got = text_tops(cv, scroll - 20.0f, scroll + 300.0f);
		CHECK_MESSAGE(want.size() >= 15, "scroll ", scroll);
		CHECK_MESSAGE(got == want, "scroll ", scroll);
		CHECK_MESSAGE(count_ops(cv->get_display_list(), PAINT_TEXT) < 80, "scroll ", scroll);
	}
	memdelete(plain);
	memdelete(cv);
}

TEST_CASE("[HtmlUI][Paint] content-visibility: hidden paints the box and not its contents") {
	HtmlView *view = make_view("<div style='height:50px;background:red;content-visibility:hidden'>secret</div><p>shown</p>");
	CHECK(count_ops(view->get_display_list(), PAINT_TEXT) == 1);
	CHECK(count_ops(view->get_display_list(), PAINT_BOX) >= 1);
	CHECK(view->get_computed_style(view->query_selector("div"), "content-visibility") == "hidden");
	memdelete(view);
}

static HtmlView *make_digest_view(const String &p_html) {
	HtmlView *view = memnew(HtmlView);
	view->set_size(Size2(400, 300));
	view->get_painter().set_record_digest(true); // Before the first paint: every node of the tree carries a digest.
	view->load_html_string(p_html);
	view->update_now();
	return view;
}

TEST_CASE("[HtmlUI][Paint] scrolling the document moves the layer and records no row item again") {
	// No text: the digest of a glyph holds the font's RID, which is not the same in two views.
	String html;
	for (int i = 0; i < 300; i++) {
		html += vformat("<div style='height:20px;border-bottom:1px solid #444;background:#%d%d%d'></div>", i % 10, (i / 3) % 10, (i / 7) % 10);
	}
	HtmlView *view = make_digest_view(html);
	view->set_scroll_offset(Vector2(0, 100));
	view->update_now();
	const int items = view->get_painter().count_items();
	CHECK(items > 0);
	view->set_scroll_offset(Vector2(0, 160));
	view->update_now();
	const CanvasPainter::Stats stats = view->get_painter().get_stats();
	CHECK_MESSAGE(stats.created <= 2, "created ", stats.created); // At most the scroll bar thumb, which sits outside the layer.
	CHECK(stats.kept >= 1);
	CHECK(view->get_painter().count_items() == items);
	// Moved in place, it is what a fresh paint at that offset records.
	HtmlView *fresh = make_digest_view(html);
	fresh->set_scroll_offset(Vector2(0, 160));
	fresh->update_now();
	CHECK(view->get_painter().get_recorded_digest() == fresh->get_painter().get_recorded_digest());
	memdelete(fresh);
	memdelete(view);
}

} // namespace TestHtmlUIPaint
