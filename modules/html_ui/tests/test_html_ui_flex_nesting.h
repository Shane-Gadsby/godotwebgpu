/**************************************************************************/
/*  test_html_ui_flex_nesting.h                                           */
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

// Task 621: nested flex layouts. A row flex whose stretched, auto-height items hold a block that holds a row flex again (a menu written
// row, card, row) was laid out twice per level, so the work below a level doubled with each one (17, 317 and 5,117 block layouts at 2, 6
// and 10 levels). Counts, never times: the layout work must grow with the depth, not double with it.

namespace TestHtmlUIFlexNesting {

using namespace HtmlUI;

static String nest(int p_levels, bool p_wrapper, const String &p_extra = String()) {
	String s = "<span>leaf</span>";
	for (int i = 0; i < p_levels; i++) {
		if (p_wrapper) {
			s = "<div style='display:flex" + p_extra + "'><div class='card'>" + s + "</div><div class='card'>b</div></div>";
		} else {
			s = "<div style='display:flex" + p_extra + "'>" + s + "<div>b</div></div>";
		}
	}
	return s;
}

static int64_t count_blocks(const String &p_body, HtmlView **r_view = nullptr) {
	HtmlView *view = memnew(HtmlView);
	view->set_content_minimum_size(false);
	view->set_size(Size2(1200, 800));
	view->load_html_string("<!DOCTYPE html>" + p_body);
	view->update_now();
	const int64_t blocks = int64_t(view->get_update_stats()["blocks_laid_out_total"]);
	if (r_view) {
		*r_view = view;
	} else {
		memdelete(view);
	}
	return blocks;
}

TEST_CASE("[HtmlUI][Perf][Counts][FlexNesting] row, card, row nested: the block layouts grow with the depth") {
	// With a linear count each level adds a constant (about 8 to 13 block layouts); doubling gave 17, 77, 317, 1,277 and 5,117.
	const int64_t at2 = count_blocks(nest(2, true));
	const int64_t at6 = count_blocks(nest(6, true));
	const int64_t at10 = count_blocks(nest(10, true));
	print_line(vformat("COUNTS flex nesting with a block between: 2 levels %d, 6 levels %d, 10 levels %d block layouts", at2, at6, at10));
	CHECK_MESSAGE(at10 <= 16 * 10, "10 levels laid out ", at10, " blocks, more than a linear bound of 160");
	CHECK_MESSAGE(at6 <= 16 * 6, "6 levels laid out ", at6, " blocks, more than a linear bound of 96");
	CHECK_MESSAGE(at10 <= 3 * at6, "10 levels laid out ", at10, " blocks against ", at6, " at 6: it grows faster than the depth");
}

TEST_CASE("[HtmlUI][Perf][Counts][FlexNesting] the same nesting with align-items: flex-start and with a block between and a stretch") {
	const int64_t start10 = count_blocks(nest(10, true, ";align-items:flex-start"));
	const int64_t plain10 = count_blocks(nest(10, false));
	print_line(vformat("COUNTS flex nesting at 10 levels: flex-start %d, no wrapper %d block layouts", start10, plain10));
	CHECK_MESSAGE(start10 <= 160, "flex-start 10 levels laid out ", start10, " blocks");
	CHECK_MESSAGE(plain10 <= 160, "no wrapper 10 levels laid out ", plain10, " blocks");
}

TEST_CASE("[HtmlUI][Perf][Counts][FlexNesting] the nested item that is shorter than its sibling is not laid out twice either") {
	// The heavy item is stretched to the taller sibling's height: its own height changes, so it is not the equal-height shortcut.
	String s = "<span>leaf</span>";
	for (int i = 0; i < 10; i++) {
		s = "<div style='display:flex'><div class='card'>" + s + "</div><div class='card'>b<br>c<br>d</div></div>";
	}
	const int64_t at10 = count_blocks(s);
	print_line(vformat("COUNTS flex nesting, heavy item shorter than its sibling: 10 levels %d block layouts", at10));
	CHECK_MESSAGE(at10 <= 16 * 10, "10 levels laid out ", at10, " blocks, more than a linear bound of 160");
}

TEST_CASE("[HtmlUI][FlexNesting] a stretched card still gives its percentage-height child the stretched height") {
	// The second layout of a stretched item is what makes a percentage height below it resolve; skipping it must not lose that.
	HtmlView *view = memnew(HtmlView);
	view->set_content_minimum_size(false);
	view->set_size(Size2(600, 400));
	view->add_stylesheet_string("* { box-sizing: border-box; } body { margin: 0; } .row { display: flex; } .card { } .big { width: 50px; height: 100px; } .pct { height: 50%; background: red; }");
	view->load_html_string("<!DOCTYPE html><div class='row'><div class='card' id='a'><div class='pct' id='p'>x</div></div><div class='card big'></div></div>");
	view->update_now();
	const Array boxes = Dictionary(view->dump_layout())["boxes"];
	float h = -1.0f;
	for (int i = 0; i < boxes.size(); i++) {
		const Dictionary d = boxes[i];
		if (String(d.get("id", "")) == "p") {
			h = d["h"];
		}
	}
	CHECK_MESSAGE(Math::abs(h - 50.0f) < 0.01f, "the 50% child of a card stretched to 100px is ", h, " px high");
	memdelete(view);
}

} // namespace TestHtmlUIFlexNesting
