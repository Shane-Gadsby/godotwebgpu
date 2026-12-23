/**************************************************************************/
/*  test_html_ui_text_shadow.h                                            */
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

#include "modules/html_ui/paint/display_list.h"
#include "modules/html_ui/view/html_view.h"

// A block of plain text with a filter that is a chain of blur-free drop-shadows draws its text again in each shadow's colour, moved by the
// offsets, under the text, with no canvas group (task 560). The pixels are tests/text_shadow_run's; this is what the display list holds.

namespace TestHtmlUITextShadow {

using namespace HtmlUI;

static HtmlView *make_view(const String &p_html) {
	HtmlView *view = memnew(HtmlView);
	view->set_async_image_decode(false);
	view->set_content_minimum_size(false);
	view->set_size(Size2(400, 300));
	view->load_html_string("<body style='margin:0'>" + p_html + "</body>");
	view->update_now();
	return view;
}

static const char *STROKE = "drop-shadow(2px 0 #123456) drop-shadow(-2px 0 #123456) drop-shadow(0 2px #123456) drop-shadow(0 -2px #123456)";

static HtmlView *make_text(const String &p_style, const String &p_wrap_style = String(), const String &p_content = "12") {
	return make_view(vformat("<div style='%s'><span id='t' style='position:absolute;left:20px;top:30px;font-size:20px;%s'>%s</span></div>", p_wrap_style, p_style, p_content));
}

struct Counts {
	int texts = 0;
	int shadows = 0;
	int filter_layers = 0;
};

static Counts count(HtmlView *p_view) {
	Counts c;
	for (const PaintOp &op : p_view->get_display_list().ops) {
		c.texts += op.type == PAINT_TEXT ? 1 : 0;
		c.shadows += (op.type == PAINT_TEXT && op.text_part == 3) ? 1 : 0;
		c.filter_layers += (op.type == PAINT_PUSH_LAYER && op.x().filter_index >= 0) ? 1 : 0;
	}
	return c;
}

TEST_CASE("[HtmlUI][TextShadow] Tuckr's four shadow outline on text is fifteen moved copies under it and no group") {
	HtmlView *view = make_text(String("filter:") + STROKE);
	const Counts c = count(view);
	CHECK(c.filter_layers == 0);
	CHECK(c.texts == 16);
	CHECK(c.shadows == 15);
	Vector<PaintOp> texts;
	for (const PaintOp &op : view->get_display_list().ops) {
		if (op.type == PAINT_TEXT) {
			texts.push_back(op);
		}
	}
	REQUIRE(texts.size() == 16);
	// The text is the last draw, every copy comes before it in the shadow's colour, opaque, moved by at most two pixels
	CHECK(texts[15].text_part == 0);
	CHECK(texts[15].x().text_shift == Vector2());
	HashSet<Vector2i> shifts;
	for (int i = 0; i < 15; i++) {
		CHECK(texts[i].text_part == 3);
		CHECK(texts[i].color.is_equal_approx(Color::hex(0x123456ff)));
		CHECK(MAX(Math::abs(texts[i].x().text_shift.x), Math::abs(texts[i].x().text_shift.y)) <= 2.0f);
		shifts.insert(Vector2i(texts[i].x().text_shift));
	}
	CHECK(shifts.size() == 9); // the eight neighbours and the text's own place
	memdelete(view);
}

TEST_CASE("[HtmlUI][TextShadow] a line per fragment: every line's copies come before the first line's text") {
	HtmlView *view = make_text("width:40px;filter:drop-shadow(2px 0 #f00)", String(), "ab cd ef");
	int first_text = -1, last_shadow = -1, i = 0;
	for (const PaintOp &op : view->get_display_list().ops) {
		if (op.type == PAINT_TEXT && op.text_part == 3) {
			last_shadow = i;
		}
		if (op.type == PAINT_TEXT && op.text_part == 0 && first_text < 0) {
			first_text = i;
		}
		i++;
	}
	CHECK(count(view).shadows >= 2);
	CHECK(last_shadow >= 0);
	CHECK(last_shadow < first_text);
	memdelete(view);
}

TEST_CASE("[HtmlUI][TextShadow] what the shortcut would change keeps the filter group") {
	const char *keep[] = {
		"filter:drop-shadow(2px 2px 2px #000)", // a blur
		"opacity:.6;filter:drop-shadow(2px 2px #000)", // a fade
		"filter:drop-shadow(1px 0 #000) drop-shadow(-1px 0 rgba(0,0,0,.5))", // a translucent later shadow
		"filter:brightness(.5) drop-shadow(2px 2px #000)", // another filter
		"filter:drop-shadow(2px 2px #000);background:#fc0", // a background
		"filter:drop-shadow(2px 2px #000);border:2px solid #000", // a border
		"filter:drop-shadow(2px 2px #000);text-decoration:underline", // a decoration
		"filter:drop-shadow(2px 2px #000);text-shadow:1px 1px #f00", // a text-shadow
		"filter:drop-shadow(2px 2px #000);-webkit-text-stroke:1px #f00", // a stroke
		"filter:drop-shadow(2px 2px #000);color:rgba(0,0,0,.5)", // translucent text
		"filter:drop-shadow(2px 2px #000);transform:scale(1.5)", // a scale
		"filter:drop-shadow(2px 2px #000);width:20px;overflow:hidden;text-overflow:ellipsis;white-space:nowrap", // an ellipsis
	};
	for (const char *style : keep) {
		HtmlView *view = make_text(style, String(), "Long text");
		const Counts c = count(view);
		CHECK_MESSAGE(c.shadows == 0, style);
		CHECK_MESSAGE(c.filter_layers == 1, style);
		memdelete(view);
	}
	HtmlView *scaled = make_text("filter:drop-shadow(2px 2px #000)", "transform:scale(1.5)");
	CHECK(count(scaled).shadows == 0);
	CHECK(count(scaled).filter_layers == 1);
	memdelete(scaled);
	// Text with an element inside it is not plain text
	HtmlView *inner = make_text("filter:drop-shadow(2px 2px #000)", String(), "a<b>b</b>");
	CHECK(count(inner).shadows == 0);
	CHECK(count(inner).filter_layers == 1);
	memdelete(inner);
}

TEST_CASE("[HtmlUI][TextShadow] a faded parent of such text is one group, since the shadows overlap the text") {
	HtmlView *view = make_text(String("filter:") + STROKE, "opacity:.5");
	const Counts c = count(view);
	CHECK(c.filter_layers == 0);
	CHECK(c.shadows == 15);
	int groups = 0;
	for (const PaintOp &op : view->get_display_list().ops) {
		groups += (op.type == PAINT_PUSH_LAYER && op.group_opacity) ? 1 : 0;
	}
	CHECK(groups == 1);
	memdelete(view);
}

} // namespace TestHtmlUITextShadow
