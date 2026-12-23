/**************************************************************************/
/*  test_html_ui_box_tree_keep.h                                          */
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

// Task 696: a change of geometry alone keeps the boxes of the element, and several children that come, go or change under one parent are each
// handled alone. Counts, never times: every layout is also held against one from scratch.

namespace TestHtmlUIBoxTreeKeep {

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

// A panel of rows: each has an inline span, a space that counts, and a bold. 6 boxes under it, with the row's own, besides its text.
static String rows_html(int p_rows) {
	String rows;
	for (int i = 0; i < p_rows; i++) {
		rows += vformat("<div class='row' id='r%d'><span>item %d</span> <b>value</b></div>", i, i);
	}
	return rows;
}

struct Work {
	uint64_t built = 0;
	uint32_t owners = 0;
	uint32_t children = 0;
	uint32_t keeps = 0;
	uint32_t batches = 0;
	uint32_t full = 0;
};

static Work work_of(const IncPage &p_page) {
	Work w;
	w.built = p_page.tree.boxes_built_total;
	w.owners = p_page.tree.owner_rebuilds;
	w.children = p_page.tree.child_rebuilds;
	w.keeps = p_page.tree.geometry_keeps;
	w.batches = p_page.tree.child_batches;
	w.full = p_page.tree.full_layouts;
	return w;
}

static String panel_page(int p_rows) {
	return "<p id='above'>above the panel</p><div id='panel' class='panel'>" + rows_html(p_rows) + "</div><p id='below'>below the panel</p>";
}

TEST_CASE("[HtmlUI][Perf][Counts][BoxTree] a change of geometry alone keeps the boxes and lays them out again") {
	const int rows = 300;
	IncPage page(panel_page(rows), WORK_CSS);
	REQUIRE_MESSAGE(page.diff_from_scratch().is_empty(), page.diff_from_scratch());
	const uint32_t boxes = page.tree.boxes.size();
	const NodeId panel = page.id("panel");
	// A class that only adds padding.
	Work w0 = work_of(page);
	page.dom.set_attribute(panel, "class", "panel wide");
	page.update();
	Work w1 = work_of(page);
	String diff = page.diff_from_scratch();
	print_line(vformat("COUNTS box tree: padding class on a panel of %d rows (%d boxes): %d boxes made, %d owners rebuilt whole, %d children rebuilt, %d kept for geometry, %d full layouts", rows, boxes, (int)(w1.built - w0.built), (int)(w1.owners - w0.owners), (int)(w1.children - w0.children), (int)(w1.keeps - w0.keeps), (int)(w1.full - w0.full)));
	CHECK_MESSAGE(diff.is_empty(), diff);
	CHECK_MESSAGE(w1.built - w0.built == 0, "boxes were made again for a change of padding: ", (int)(w1.built - w0.built));
	CHECK_MESSAGE(w1.keeps - w0.keeps == 1, "the panel did not keep its boxes: ", (int)(w1.keeps - w0.keeps));
	CHECK_MESSAGE(w1.owners == w0.owners, "an owner was rebuilt whole");
	// A height written every frame, as a transition does (the same element, a new height each time).
	w0 = work_of(page);
	for (int frame = 1; frame <= 20; frame++) {
		page.dom.set_attribute(panel, "style", vformat("height: %dpx", 100 + frame * 7));
		page.update();
		diff = page.diff_from_scratch();
		REQUIRE_MESSAGE(diff.is_empty(), vformat("frame %d: %s", frame, diff));
	}
	w1 = work_of(page);
	print_line(vformat("COUNTS box tree: 20 frames of a height on the same panel: %d boxes made, %d owners rebuilt whole, %d kept for geometry, %d full layouts", (int)(w1.built - w0.built), (int)(w1.owners - w0.owners), (int)(w1.keeps - w0.keeps), (int)(w1.full - w0.full)));
	CHECK_MESSAGE(w1.built - w0.built == 0, "a transition of height made boxes again: ", (int)(w1.built - w0.built));
	CHECK_MESSAGE(w1.keeps - w0.keeps >= 20, "the panel kept its boxes in only ", (int)(w1.keeps - w0.keeps), " of 20 frames");
	// A margin, a width and a border width of one row.
	const NodeId row = page.id("r7");
	const char *styles[] = { "margin: 6px 0", "width: 120px", "border-width: 4px", "padding: 7px 3px", "min-height: 40px", "max-width: 90px" };
	w0 = work_of(page);
	for (const char *st : styles) {
		page.dom.set_attribute(row, "style", st);
		page.update();
		diff = page.diff_from_scratch();
		REQUIRE_MESSAGE(diff.is_empty(), vformat("%s: %s", st, diff));
	}
	w1 = work_of(page);
	CHECK_MESSAGE(w1.built - w0.built == 0, "a size, a margin or a border width of a row made boxes again: ", (int)(w1.built - w0.built));
}

TEST_CASE("[HtmlUI][Perf][Counts][BoxTree] a change that may alter the boxes still rebuilds them") {
	// The control: display, a font size and a float are not geometry, and the counter moves.
	IncPage page(panel_page(100), WORK_CSS);
	const NodeId panel = page.id("panel");
	const char *styles[] = { "font-size: 20px", "display: flex", "float: left; width: 120px", "position: relative" };
	for (const char *st : styles) {
		const Work w0 = work_of(page);
		page.dom.set_attribute(panel, "style", st);
		page.update();
		const Work w1 = work_of(page);
		const String diff = page.diff_from_scratch();
		CHECK_MESSAGE(diff.is_empty(), vformat("%s: %s", st, diff));
		CHECK_MESSAGE((w1.built - w0.built > 0 || w1.full > w0.full), vformat("%s made no boxes and kept the old ones", st));
		page.dom.set_attribute(panel, "style", "");
		page.update();
	}
}

TEST_CASE("[HtmlUI][Perf][Counts][BoxTree] children added, removed or changed together under one parent are each handled alone") {
	const int rows = 400;
	// Two rows appended in one update, one row added and one removed, three removed, two inserted in the middle, a row moved to the end.
	struct Case {
		const char *name;
		int kind;
	};
	const Case cases[] = { { "two rows appended", 0 }, { "one added and one removed", 1 }, { "three removed", 2 }, { "two inserted in the middle", 3 }, { "a row moved to the end", 4 }, { "two rows with another padding", 5 }, { "one added, one changed in geometry", 6 } };
	for (const Case &c : cases) {
		IncPage page(panel_page(rows), WORK_CSS);
		REQUIRE_MESSAGE(page.diff_from_scratch().is_empty(), page.diff_from_scratch());
		const NodeId panel = page.id("panel");
		const Work w0 = work_of(page);
		auto new_row = [&](const char *p_text) {
			const NodeId e = page.dom.create_element("div");
			page.dom.set_attribute(e, "class", "row");
			const NodeId sp = page.dom.create_element("span");
			page.dom.append_child(sp, page.dom.create_text(p_text));
			page.dom.append_child(e, sp);
			return e;
		};
		switch (c.kind) {
			case 0:
				page.dom.append_child(panel, new_row("new one"));
				page.dom.append_child(panel, new_row("new two"));
				break;
			case 1:
				page.dom.append_child(panel, new_row("new one"));
				page.dom.destroy_subtree(page.id("r3"));
				break;
			case 2:
				page.dom.destroy_subtree(page.id("r1"));
				page.dom.destroy_subtree(page.id("r5"));
				page.dom.destroy_subtree(page.id("r9"));
				break;
			case 3:
				page.dom.insert_before(panel, new_row("mid one"), page.id("r100"));
				page.dom.insert_before(panel, new_row("mid two"), page.id("r200"));
				break;
			case 4: {
				const NodeId first = page.id("r0");
				page.dom.remove_child(first);
				page.dom.append_child(panel, first);
			} break;
			case 5:
				page.dom.set_attribute(page.id("r10"), "style", "padding: 9px");
				page.dom.set_attribute(page.id("r20"), "style", "margin: 5px 0");
				break;
			case 6:
				page.dom.append_child(panel, new_row("new one"));
				page.dom.set_attribute(page.id("r10"), "style", "padding: 9px");
				break;
		}
		page.update();
		const Work w1 = work_of(page);
		const String diff = page.diff_from_scratch();
		print_line(vformat("COUNTS box tree: %s in a panel of %d rows: %d boxes made, %d owners rebuilt whole, %d children rebuilt, %d batches, %d kept, %d full layouts", c.name, rows, (int)(w1.built - w0.built), (int)(w1.owners - w0.owners), (int)(w1.children - w0.children), (int)(w1.batches - w0.batches), (int)(w1.keeps - w0.keeps), (int)(w1.full - w0.full)));
		CHECK_MESSAGE(diff.is_empty(), vformat("%s: %s", c.name, diff));
		CHECK_MESSAGE(w1.owners == w0.owners, vformat("%s: an owner was rebuilt whole", c.name));
		// (A row moved inside its parent is rebuilt with the parent, as before: only that the layout is the same is asked of it.)
		CHECK_MESSAGE((c.kind == 4 || w1.built - w0.built <= 30), vformat("%s: %d boxes were made, the rows that changed have 5 each", c.name, (int)(w1.built - w0.built)));
	}
}

// Several edits in one update, hunted at random: the result is held against a layout from scratch every time.
TEST_CASE("[HtmlUI][Perf][Counts][BoxTree] several random edits in one update equal a layout from scratch") {
	{
		// (The first page of a run measures its text before the fonts are all there: one page is made and thrown away, as the other tests of this file do.)
		IncPage warm(panel_page(10), WORK_CSS);
		REQUIRE_MESSAGE(warm.diff_from_scratch().is_empty(), warm.diff_from_scratch());
	}
	Vector<TestHtmlUIIncremental::Doc> docs = TestHtmlUIIncremental::make_docs();
	const int soak = TestHtmlUIIncremental::soak_factor();
	uint32_t seed = 500;
	for (const TestHtmlUIIncremental::Doc &d : docs) {
		IncPage page(d.html, "");
		RandomPCG rng(seed++);
		for (int i = 0; i < 40 * soak; i++) {
			String what;
			const int edits = 2 + rng.rand() % 4;
			for (int k = 0; k < edits; k++) {
				what += TestHtmlUIIncremental::random_edit(page, rng, false) + "; ";
			}
			page.update();
			const String diff = page.diff_from_scratch();
			if (!diff.is_empty() && !OS::get_singleton()->get_environment("HTML_UI_BOX_DUMP").is_empty()) {
				OS::get_singleton()->set_environment("HTML_UI_INC_DUMP", "1");
				TestHtmlUIIncremental::dump_both(page);
			}
			REQUIRE_MESSAGE(diff.is_empty(), vformat("%s seed %d round %d (%s): %s", d.name, (int)seed - 1, i, what, diff));
		}
	}
}

} // namespace TestHtmlUIBoxTreeKeep
