/**************************************************************************/
/*  test_html_ui_box_tree_work.h                                          */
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

#include "modules/html_ui/tests/test_html_ui_perf_incremental.h"

// Task 697: white space between tags gets no box. Counts, never times: every layout is also held against one from scratch, so the numbers
// cannot be had by laying out wrongly, and the white space that matters (inline-block gaps, pre, text between inlines) keeps its box.

namespace TestHtmlUIBoxTreeWork {

using namespace HtmlUI;
using TestHtmlUIIncremental::IncPage;

static const char *WORK_CSS = R"(
.row { padding: 3px; border: 1px solid #999; }
.panel { width: 400px; }
.wide { padding: 9px 11px; }
.tall { height: 48px; }
.flexrow { display: flex; gap: 4px; }
.ib { display: inline-block; width: 20px; height: 10px; background: #888; }
)";

// How many boxes are reachable from the root box, and of those how many are text boxes of white space only.
struct Reach {
	uint32_t boxes = 0;
	uint32_t white_space_text = 0;
};

static Reach reach_of(const IncPage &p_page) {
	Reach r;
	LocalVector<BoxId> stack;
	stack.push_back(0);
	while (!stack.is_empty()) {
		const BoxId id = stack[stack.size() - 1];
		stack.resize(stack.size() - 1);
		const Box &b = p_page.tree.boxes[id];
		r.boxes++;
		if (b.type == BOX_TEXT && b.node != INVALID_NODE && p_page.dom.get(b.node).text.strip_edges().is_empty()) {
			r.white_space_text++;
		}
		for (BoxId c = b.first_child; c != INVALID_BOX; c = p_page.tree.boxes[c].next_sibling) {
			stack.push_back(c);
		}
	}
	return r;
}

static uint32_t dropped_boxes_of(const IncPage &p_page) {
	uint32_t n = 0;
	for (const KeyValue<BoxId, LocalVector<BoxId>> &kv : p_page.tree.dropped_children) {
		n += kv.value.size();
	}
	return n;
}

// Markup written one element per line, as an author writes it: blocks in a block, items in a flex row, rows in a table.
static String indented_page(int p_items) {
	String h = "<div id='list'>\n";
	for (int i = 0; i < p_items; i++) {
		h += vformat("\t<div class='row' id='r%d'>\n\t\t<div class='flexrow'>\n\t\t\t<div>a%d</div>\n\t\t\t<div>b</div>\n\t\t</div>\n\t\t<p>text %d</p>\n\t</div>\n", i, i, i);
	}
	h += "</div>\n<table id='t'>\n\t<tbody>\n\t\t<tr>\n\t\t\t<td>1</td>\n\t\t\t<td>2</td>\n\t\t</tr>\n\t</tbody>\n</table>\n";
	return h;
}

TEST_CASE("[HtmlUI][Perf][Counts][BoxTree] white space between tags makes no box") {
	const int items = 100;
	IncPage page(indented_page(items), WORK_CSS);
	REQUIRE_MESSAGE(page.diff_from_scratch().is_empty(), page.diff_from_scratch());
	const Reach reach = reach_of(page);
	const uint32_t dropped = dropped_boxes_of(page);
	const uint64_t slots = page.tree.boxes.size();
	print_line(vformat("COUNTS box tree: %d items: %d boxes in the array, %d reachable, %d white space text boxes reachable, %d dropped, %d made, %d dropped by the builder, %d skipped", items, (int)slots, (int)reach.boxes, (int)reach.white_space_text, (int)dropped, (int)page.tree.boxes_built_total, (int)page.tree.boxes_dropped_total, (int)page.tree.white_space_skipped_total));
	CHECK_MESSAGE(reach.white_space_text == 0, "white space between blocks, flex items and table parts has a box in the tree: ", reach.white_space_text);
	CHECK_MESSAGE(dropped == 0, "boxes were made for white space and then dropped: ", dropped);
	CHECK_MESSAGE(slots == reach.boxes, "the array holds boxes nothing reaches: ", slots, " against ", reach.boxes);
}

TEST_CASE("[HtmlUI][Perf][Counts][BoxTree] white space that is part of the content keeps its box and its effect") {
	// Between inline-blocks it is the gap of a space; in `pre` and `pre-wrap` it is text; beside inline content in a block that holds blocks it
	// stays with the line it is in.
	IncPage page(R"(
<div id='gap'><span class='ib' id='g1'></span> <span class='ib' id='g2'></span></div>
<div id='pre' style='white-space: pre'>
  <div id='p1'>x</div>
</div>
<div id='prew' style='white-space: pre-wrap'>
  <div id='w1'>y</div>
</div>
<div id='mixed'>
  lead text <b>bold</b> <div id='m1'>block</div>
  trailing text
</div>
)",
			WORK_CSS);
	REQUIRE_MESSAGE(page.diff_from_scratch().is_empty(), page.diff_from_scratch());
	const Rect2 g1 = page.tree.boxes[page.tree.node_to_box[page.id("g1")]].border_rect;
	const Rect2 g2 = page.tree.boxes[page.tree.node_to_box[page.id("g2")]].border_rect;
	CHECK_MESSAGE(g2.position.x > g1.position.x + g1.size.x + 1.0f, "the space between two inline-blocks is gone: ", g1.position.x + g1.size.x, " then ", g2.position.x);
	const Box &pre_box = page.tree.boxes[page.tree.node_to_box[page.id("pre")]];
	const Box &p1_box = page.tree.boxes[page.tree.node_to_box[page.id("p1")]];
	CHECK_MESSAGE(p1_box.border_rect.position.y - pre_box.border_rect.position.y >= 10.0f, "the line break in a pre block holds no line: ", p1_box.border_rect.position.y - pre_box.border_rect.position.y);
	const Box &mixed_box = page.tree.boxes[page.tree.node_to_box[page.id("mixed")]];
	const Box &m1_box = page.tree.boxes[page.tree.node_to_box[page.id("m1")]];
	CHECK_MESSAGE(m1_box.border_rect.position.y - mixed_box.border_rect.position.y >= 10.0f, "the text before a block in a block is gone: ", m1_box.border_rect.position.y - mixed_box.border_rect.position.y);
	// The kept white space: the one between the inline-blocks, and the one between the two inlines of `mixed`.
	const Reach reach = reach_of(page);
	CHECK_MESSAGE(reach.white_space_text >= 2, "white space that counts lost its box: ", reach.white_space_text);
}

} // namespace TestHtmlUIBoxTreeWork
