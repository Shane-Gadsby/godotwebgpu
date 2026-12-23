/**************************************************************************/
/*  test_html_ui_soft_regions.h                                           */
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

// Task 623: an incremental layout stops climbing at a box whose size came out as it was. A box whose size comes from its content (no
// fixed width and height) is laid out again with the inputs it had; when its size, baselines and min-content and max-content widths are
// the same, nothing above it can tell, and the boxes above it are not laid out. Counts, never times; every result is also held against a
// layout from scratch.

namespace TestHtmlUISoftRegions {

using namespace HtmlUI;
using TestHtmlUIIncremental::IncPage;

static const char *SOFT_CSS = R"(
.lv { padding: 2px; }
.row { padding: 3px; border: 1px solid #999; }
.fitbox { width: fit-content; border: 1px solid #333; }
.flexrow { display: flex; gap: 4px; }
.flexrow > div { padding: 2px; }
)";

// Depth wrappers of content-sized blocks around a list of rows.
static String nested_rows(int p_depth, int p_rows) {
	String list = "<div id='list'>";
	for (int i = 0; i < p_rows; i++) {
		list += vformat("<div class='row' id='r%d'><span id='n%d'>item %d</span> <b>value</b></div>", i, i, i);
	}
	list += "</div>";
	for (int d = 0; d < p_depth; d++) {
		list = "<div class='lv'>" + list + "</div>";
	}
	return list;
}

struct EditRun {
	int edits = 0;
	int soft = 0;
	int climbs = 0;
	int64_t blocks = 0;
	bool all_equal = true;
	String first_diff;
};

// Edits the text of one row (a different width, the same height), `p_edits` times, and keeps the counts.
static EditRun run_text_edits(IncPage &p_page, int p_edits, int p_row) {
	EditRun run;
	const NodeId span = p_page.id(vformat("n%d", p_row).utf8().get_data());
	REQUIRE(span != INVALID_NODE);
	const NodeId text = p_page.dom.get(span).first_child;
	REQUIRE(text != INVALID_NODE);
	p_page.update();
	for (int i = 0; i < p_edits; i++) {
		const uint32_t blocks = p_page.tree.blocks_laid_out;
		const uint32_t soft = p_page.tree.soft_region_layouts;
		const uint32_t climbs = p_page.tree.soft_region_climbs;
		p_page.dom.set_text(text, i % 2 == 0 ? "item with a good deal more text in it" : vformat("item %d", p_row));
		p_page.update();
		run.edits++;
		run.blocks += p_page.tree.blocks_laid_out - blocks;
		run.soft += p_page.tree.soft_region_layouts - soft;
		run.climbs += p_page.tree.soft_region_climbs - climbs;
		const String diff = p_page.diff_from_scratch();
		if (!diff.is_empty() && run.all_equal) {
			run.all_equal = false;
			run.first_diff = vformat("edit %d: %s", i, diff);
		}
	}
	return run;
}

TEST_CASE("[HtmlUI][Perf][Counts][SoftRegions] a text edit in a content-sized row lays out the row and nothing above it") {
	const int depth = 8;
	IncPage soft(nested_rows(depth, 120), SOFT_CSS);
	const EditRun with = run_text_edits(soft, 12, 60);
	IncPage control(nested_rows(depth, 120), SOFT_CSS);
	control.tree.soft_regions_enabled = false;
	const EditRun without = run_text_edits(control, 12, 60);
	print_line(vformat("COUNTS soft regions, %d levels over 120 rows, 12 text edits: %d block layouts a edit with them (%d soft), %d without", depth, (int)(with.blocks / with.edits), with.soft, (int)(without.blocks / without.edits)));
	CHECK_MESSAGE(with.all_equal, with.first_diff);
	CHECK_MESSAGE(without.all_equal, without.first_diff);
	CHECK_MESSAGE(with.soft >= 11, vformat("only %d of 12 edits stopped at a box of their own", with.soft));
	CHECK_MESSAGE(without.soft == 0, "the control run laid out soft regions");
	// Without them every level above the row is laid out again with the row; with them the row alone (and what is in it).
	CHECK_MESSAGE(with.blocks <= 12 * 3, vformat("%d block layouts for 12 edits, more than 3 an edit", (int)with.blocks));
	CHECK_MESSAGE(without.blocks >= 12 * (depth + 1), vformat("the control run laid out only %d blocks for 12 edits", (int)without.blocks));
}

TEST_CASE("[HtmlUI][Perf][Counts][SoftRegions] the work of an edit does not grow with the depth above it") {
	IncPage shallow(nested_rows(2, 60), SOFT_CSS);
	IncPage deep(nested_rows(14, 60), SOFT_CSS);
	const EditRun a = run_text_edits(shallow, 8, 30);
	const EditRun b = run_text_edits(deep, 8, 30);
	CHECK_MESSAGE(a.all_equal, a.first_diff);
	CHECK_MESSAGE(b.all_equal, b.first_diff);
	print_line(vformat("COUNTS soft regions: 2 levels %d, 14 levels %d block layouts for 8 edits", (int)a.blocks, (int)b.blocks));
	CHECK_MESSAGE(b.blocks <= a.blocks + 8, vformat("14 levels laid out %d blocks, 2 levels %d", (int)b.blocks, (int)a.blocks));
}

TEST_CASE("[HtmlUI][SoftRegions] an edit that changes the height goes on to the box above, and equals a full layout") {
	IncPage page(nested_rows(5, 40), SOFT_CSS);
	page.update();
	const NodeId span = page.id("n20");
	const NodeId text = page.dom.get(span).first_child;
	const uint32_t climbs = page.tree.soft_region_climbs;
	String many;
	for (int i = 0; i < 80; i++) {
		many += "word" + itos(i) + " ";
	}
	page.dom.set_text(text, many); // wraps onto lines: the row grows, and so does everything under it
	page.update();
	CHECK_MESSAGE(page.diff_from_scratch().is_empty(), page.diff_from_scratch());
	CHECK_MESSAGE(page.tree.soft_region_climbs > climbs, "the row came out taller and no box above it was tried");
	page.dom.set_text(text, "item 20");
	page.update();
	CHECK_MESSAGE(page.diff_from_scratch().is_empty(), page.diff_from_scratch());
}

TEST_CASE("[HtmlUI][SoftRegions] a box that its parent sizes by its content is not stopped at when its content width changed") {
	// The inner block fills the fit-content box: laid out again with the old width it comes out the same size, but its max-content width
	// is what the fit-content box read, so the box above has to grow.
	IncPage page("<div class='fitbox' id='fit'><div id='inner' class='row'><span id='t'>short</span></div></div><div id='after'>after</div>", SOFT_CSS);
	const NodeId text = page.dom.get(page.id("t")).first_child;
	const float width_before = page.tree.boxes[page.tree.node_to_box[page.id("fit")]].border_rect.size.x;
	page.dom.set_text(text, "a considerably longer piece of text");
	page.update();
	CHECK_MESSAGE(page.diff_from_scratch().is_empty(), page.diff_from_scratch());
	const float width_after = page.tree.boxes[page.tree.node_to_box[page.id("fit")]].border_rect.size.x;
	CHECK_MESSAGE(width_after > width_before + 50.0f, vformat("the fit-content box is %f px wide, was %f", width_after, width_before));
	page.dom.set_text(text, "short");
	page.update();
	CHECK_MESSAGE(page.diff_from_scratch().is_empty(), page.diff_from_scratch());
	CHECK_MESSAGE(Math::abs(page.tree.boxes[page.tree.node_to_box[page.id("fit")]].border_rect.size.x - width_before) < 0.01f, "the fit-content box did not shrink back");
}

TEST_CASE("[HtmlUI][SoftRegions] a flex item whose content width changed moves its siblings") {
	IncPage page("<div class='flexrow' id='fr'><div id='a'><span id='at'>one</span></div><div id='b'>two</div><div id='c'>three</div></div><div id='after'>after</div>", SOFT_CSS);
	const NodeId text = page.dom.get(page.id("at")).first_child;
	const float c_before = page.tree.boxes[page.tree.node_to_box[page.id("c")]].border_rect.position.x;
	page.dom.set_text(text, "one with much more text in it");
	page.update();
	CHECK_MESSAGE(page.diff_from_scratch().is_empty(), page.diff_from_scratch());
	CHECK_MESSAGE(page.tree.boxes[page.tree.node_to_box[page.id("c")]].border_rect.position.x > c_before + 50.0f, "the item after the edited one did not move");
}

TEST_CASE("[HtmlUI][SoftRegions] a baseline that moves is not stopped at") {
	IncPage page("<div class='flexrow' id='fr' style='align-items: baseline'><div id='a'><span id='at'>one</span></div><div id='b' style='font-size: 28px'>big</div></div><div id='after'>after</div>", SOFT_CSS);
	const NodeId text = page.dom.get(page.id("at")).first_child;
	page.dom.set_text(text, "two");
	page.update();
	CHECK_MESSAGE(page.diff_from_scratch().is_empty(), page.diff_from_scratch());
	page.dom.set_attribute(page.id("a"), "style", "font-size: 20px");
	page.update();
	CHECK_MESSAGE(page.diff_from_scratch().is_empty(), page.diff_from_scratch());
}

// Many kinds of edit on pages whose boxes are all sized by their content, held against a full layout each time.
static const char *KINDS_HTML = "<div class='lv' id='p1'><div class='row' id='q1'><span id='s1'>first</span> <b id='s2'>bold</b></div><div class='row' id='q2'>second <i>italic</i></div>"
								"<div class='flexrow' id='q3'><div id='f1'>x</div><div id='f2'>y y</div></div></div>"
								"<div class='fitbox' id='q4'><div class='row' id='q5'>fit <span id='s3'>content</span></div></div>"
								"<div class='lv'><div class='lv' id='p2'><div class='row' id='q6'>deep</div><div class='row' id='q7'>deeper</div></div></div>"
								"<div style='display:grid; grid-template-columns: auto auto' id='g'><div id='g1'><span id='s4'>cell</span></div><div id='g2'>cell two</div></div>";

TEST_CASE("[HtmlUI][Perf][SoftRegions] edits of every kind on content-sized pages equal a full layout, and most stop at a box of their own") {
	int soft = 0;
	int laid_out = 0;
	for (uint32_t seed = 1; seed <= 12; seed++) {
		IncPage page(String(KINDS_HTML) + nested_rows(4, 20), SOFT_CSS);
		RandomPCG rng(seed * 7919);
		const int edits = 80 * TestHtmlUIIncremental::soak_factor();
		for (int i = 0; i < edits; i++) {
			const String what = TestHtmlUIIncremental::random_edit(page, rng, false);
			page.update();
			const String diff = page.diff_from_scratch();
			if (!diff.is_empty()) {
				TestHtmlUIIncremental::dump_both_forward(page);
			}
			REQUIRE_MESSAGE(diff.is_empty(), vformat("seed %d edit %d (%s): %s", (int)seed, i, what, diff));
			laid_out += page.relaid_out ? 1 : 0;
		}
		soft += page.tree.soft_region_layouts;
	}
	print_line(vformat("COUNTS soft regions in random edits: %d soft regions in %d layouts", soft, laid_out));
	CHECK_MESSAGE(soft > 40, vformat("only %d soft regions were laid out in %d layouts", soft, laid_out));
}

TEST_CASE("[HtmlUI][SoftRegions] class toggles, inserts and removes inside rows equal a full layout") {
	IncPage page(nested_rows(6, 30), SOFT_CSS);
	page.update();
	const uint32_t soft0 = page.tree.soft_region_layouts;
	for (int i = 0; i < 20; i++) {
		const NodeId row = page.id(vformat("r%d", 5 + i).utf8().get_data());
		REQUIRE(row != INVALID_NODE);
		switch (i % 5) {
			case 0:
				page.dom.set_attribute(row, "class", "row hid");
				break;
			case 1:
				page.dom.set_attribute(row, "class", "row");
				break;
			case 2: {
				const NodeId e = page.dom.create_element("em");
				page.dom.append_child(e, page.dom.create_text("added"));
				page.dom.append_child(row, e);
			} break;
			case 3:
				page.dom.set_attribute(row, "style", "padding: 9px");
				break;
			default: {
				const NodeId last = page.dom.get(row).last_child;
				if (last != INVALID_NODE) {
					page.dom.destroy_subtree(last);
				}
			} break;
		}
		page.update();
		const String diff = page.diff_from_scratch();
		REQUIRE_MESSAGE(diff.is_empty(), vformat("edit %d: %s", i, diff));
	}
	CHECK_MESSAGE(page.tree.soft_region_layouts > soft0, "no edit stopped at a box of its own");
}

} // namespace TestHtmlUISoftRegions
