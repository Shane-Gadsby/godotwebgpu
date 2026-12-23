/**************************************************************************/
/*  test_html_ui_region_cache.h                                           */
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

// Task 698: a region of a fixed size (a panel with a width and a height in px) is laid out again with the layout cache on. One changed row
// of a panel of S rows used to lay out all S rows and damage the whole panel; now the chain from the row to the panel is laid out, the
// other rows are only translated, and only the boxes that were laid out or moved are damaged. Counts, never times; every result is also
// held against a layout from scratch.

namespace TestHtmlUIRegionCache {

using namespace HtmlUI;
using TestHtmlUIIncremental::IncPage;

static const char *PANEL_CSS = R"(
.row { padding: 3px; border: 1px solid #999; }
.panel { width: 400px; height: 300px; overflow: auto; }
.tip { position: absolute; right: 2px; top: 2px; width: 30px; height: 12px; }
.fl { float: left; width: 24px; height: 16px; }
.frow { display: flex; gap: 4px; }
.frow > div { padding: 2px; }
)";

static String panel_rows(int p_rows) {
	String rows;
	for (int i = 0; i < p_rows; i++) {
		rows += vformat("<div class='row' id='r%d'><span id='n%d'>item %d</span> <b>value</b></div>", i, i, i);
	}
	return rows;
}

// A fixed-size panel among other content. (A flex item that scrolls, as a panel next to a sidebar is: a block in the flow is a region
// only when it has `contain: layout`, which keeps the inputs of its last layout.)
static String panel_page(int p_rows) {
	return "<p id='above'>above the panel</p><div style='display: flex' id='wrap'><div class='panel' id='panel'>" + panel_rows(p_rows) + "</div></div><p id='below'>below the panel</p>";
}

static uint32_t subtree_size(const LayoutTree &p_tree, BoxId p_box) {
	uint32_t n = 0;
	LocalVector<BoxId> stack;
	stack.push_back(p_box);
	while (!stack.is_empty()) {
		const BoxId id = stack[stack.size() - 1];
		stack.resize(stack.size() - 1);
		n++;
		for (BoxId c = p_tree.boxes[id].first_child; c != INVALID_BOX; c = p_tree.boxes[c].next_sibling) {
			stack.push_back(c);
		}
	}
	return n;
}

// The boxes the damage names, a subtree counted whole (all of them when the damage is the whole tree).
static uint32_t damaged_boxes(const LayoutTree &p_tree) {
	if (p_tree.damage.full) {
		return p_tree.boxes.size();
	}
	uint32_t n = p_tree.damage.self_boxes.size();
	for (const BoxId b : p_tree.damage.subtree_boxes) {
		n += subtree_size(p_tree, b);
	}
	return n;
}

struct EditRun {
	int edits = 0;
	int regions = 0;
	int cached_regions = 0;
	int64_t blocks = 0;
	int64_t damaged = 0;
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
		const uint32_t regions = p_page.tree.region_layouts;
		const uint32_t cached = p_page.tree.region_cache_layouts;
		p_page.tree.damage.clear();
		p_page.dom.set_text(text, i % 2 == 0 ? "item with a good deal more text in it" : vformat("item %d", p_row));
		p_page.update();
		run.edits++;
		run.blocks += p_page.tree.blocks_laid_out - blocks;
		run.regions += p_page.tree.region_layouts - regions;
		run.cached_regions += p_page.tree.region_cache_layouts - cached;
		run.damaged += damaged_boxes(p_page.tree);
		const String diff = p_page.diff_from_scratch();
		if (!diff.is_empty() && run.all_equal) {
			run.all_equal = false;
			run.first_diff = vformat("edit %d: %s", i, diff);
		}
	}
	return run;
}

// Rows added to the panel and taken out of it again (the panel itself is the owner of the change).
static EditRun run_row_churn(IncPage &p_page, int p_edits) {
	EditRun run;
	const NodeId panel = p_page.id("panel");
	REQUIRE(panel != INVALID_NODE);
	p_page.update();
	NodeId added = INVALID_NODE;
	for (int i = 0; i < p_edits; i++) {
		const uint32_t blocks = p_page.tree.blocks_laid_out;
		const uint32_t regions = p_page.tree.region_layouts;
		const uint32_t cached = p_page.tree.region_cache_layouts;
		p_page.tree.damage.clear();
		if (added == INVALID_NODE) {
			added = p_page.dom.create_element("div");
			p_page.dom.set_attribute(added, "class", "row");
			p_page.dom.append_child(added, p_page.dom.create_text("a new row"));
			p_page.dom.append_child(panel, added);
		} else {
			p_page.dom.destroy_subtree(added);
			added = INVALID_NODE;
		}
		p_page.update();
		run.edits++;
		run.blocks += p_page.tree.blocks_laid_out - blocks;
		run.regions += p_page.tree.region_layouts - regions;
		run.cached_regions += p_page.tree.region_cache_layouts - cached;
		run.damaged += damaged_boxes(p_page.tree);
		const String diff = p_page.diff_from_scratch();
		if (!diff.is_empty() && run.all_equal) {
			run.all_equal = false;
			run.first_diff = vformat("edit %d: %s", i, diff);
		}
	}
	return run;
}

// Edits the text of one row to one that wraps onto many lines and back: the row changes size, so a box that sizes by its content climbs.
static EditRun run_growing_edits(IncPage &p_page, int p_edits, int p_row) {
	EditRun run;
	const NodeId text = p_page.dom.get(p_page.id(vformat("n%d", p_row).utf8().get_data())).first_child;
	String many;
	for (int i = 0; i < 60; i++) {
		many += "word" + itos(i) + " ";
	}
	p_page.update();
	for (int i = 0; i < p_edits; i++) {
		const uint32_t blocks = p_page.tree.blocks_laid_out;
		const uint32_t regions = p_page.tree.region_layouts;
		const uint32_t cached = p_page.tree.region_cache_layouts;
		p_page.tree.damage.clear();
		p_page.dom.set_text(text, i % 2 == 0 ? many : vformat("item %d", p_row));
		p_page.update();
		run.edits++;
		run.blocks += p_page.tree.blocks_laid_out - blocks;
		run.regions += p_page.tree.region_layouts - regions;
		run.cached_regions += p_page.tree.region_cache_layouts - cached;
		run.damaged += damaged_boxes(p_page.tree);
		const String diff = p_page.diff_from_scratch();
		if (!diff.is_empty() && run.all_equal) {
			run.all_equal = false;
			run.first_diff = vformat("edit %d: %s", i, diff);
		}
	}
	return run;
}

// (A region that comes out with other baselines goes on to the page from the top, so p_stays says whether the edits must stay regions: the
// last baseline of a scroll container moves when the rows in it move or one comes. The page pass answers from the cache too.)
static void check_counts(const char *p_what, const EditRun &p_with, const EditRun &p_without, int p_rows, int p_blocks_per_edit, int p_damaged_per_edit, bool p_stays) {
	print_line(vformat("COUNTS region cache, %s, %d rows in a fixed-size panel, %d edits: %d block layouts and %d boxes damaged an edit with the cache (%d regions with it), %d and %d without", p_what, p_rows, p_with.edits, (int)(p_with.blocks / p_with.edits), (int)(p_with.damaged / p_with.edits), p_with.cached_regions, (int)(p_without.blocks / p_without.edits), (int)(p_without.damaged / p_without.edits)));
	CHECK_MESSAGE(p_with.all_equal, p_with.first_diff);
	CHECK_MESSAGE(p_without.all_equal, p_without.first_diff);
	if (p_stays) {
		CHECK_MESSAGE(p_with.regions >= p_with.edits - 1, vformat("%s: only %d of %d edits were laid out as a region", p_what, p_with.regions, p_with.edits));
		CHECK_MESSAGE(p_without.regions >= p_with.edits - 1, vformat("%s: the control run laid out only %d of %d edits as a region", p_what, p_without.regions, p_with.edits));
	}
	CHECK_MESSAGE(p_with.cached_regions >= p_with.edits - 1, vformat("%s: only %d of %d regions were laid out with the cache", p_what, p_with.cached_regions, p_with.edits));
	CHECK_MESSAGE(p_without.cached_regions == 0, vformat("%s: the control run laid a region out with the cache", p_what));
	// The chain from the row to the panel; the control run lays out every row.
	CHECK_MESSAGE(p_with.blocks <= (int64_t)p_with.edits * p_blocks_per_edit, vformat("%s: %d block layouts for %d edits, more than %d an edit", p_what, (int)p_with.blocks, p_with.edits, p_blocks_per_edit));
	CHECK_MESSAGE(p_without.blocks >= (int64_t)p_with.edits * p_rows, vformat("%s: the control run laid out only %d blocks for %d edits", p_what, (int)p_without.blocks, p_with.edits));
	if (p_damaged_per_edit > 0) {
		CHECK_MESSAGE(p_with.damaged <= (int64_t)p_with.edits * p_damaged_per_edit, vformat("%s: %d boxes were damaged by %d edits, more than %d an edit", p_what, (int)p_with.damaged, p_with.edits, p_damaged_per_edit));
	}
	CHECK_MESSAGE(p_without.damaged >= (int64_t)p_with.edits * p_rows, vformat("%s: the control run damaged only %d boxes by %d edits", p_what, (int)p_without.damaged, p_with.edits));
}

TEST_CASE("[HtmlUI][Perf][Counts][RegionCache] a text edit in a fixed-size panel lays out the row, not the panel") {
	const int rows = 150;
	IncPage cached(panel_page(rows), PANEL_CSS);
	cached.tree.soft_regions_enabled = false; // (the row would hold the edit itself: this is the rule for the panel, [SoftRegions] has the other)
	const EditRun with = run_text_edits(cached, 12, 75);
	IncPage control(panel_page(rows), PANEL_CSS);
	control.tree.soft_regions_enabled = false;
	control.tree.region_cache_enabled = false;
	const EditRun without = run_text_edits(control, 12, 75);
	check_counts("text", with, without, rows, 4, 24, true);
}

TEST_CASE("[HtmlUI][Perf][Counts][RegionCache] a row added to or taken out of a fixed-size panel lays out the new row, not the panel") {
	const int rows = 150;
	IncPage cached(panel_page(rows), PANEL_CSS);
	const EditRun with = run_row_churn(cached, 12);
	IncPage control(panel_page(rows), PANEL_CSS);
	control.tree.region_cache_enabled = false;
	const EditRun without = run_row_churn(control, 12);
	check_counts("insert and remove", with, without, rows, 8, 24, false);
}

TEST_CASE("[HtmlUI][Perf][Counts][RegionCache] a row that grows after a failed try of its own is laid out with the panel from the cache") {
	const int rows = 150;
	IncPage cached(panel_page(rows), PANEL_CSS);
	const EditRun with = run_growing_edits(cached, 12, 75);
	IncPage control(panel_page(rows), PANEL_CSS);
	control.tree.region_cache_enabled = false;
	const EditRun without = run_growing_edits(control, 12, 75);
	// (a box that comes out another size twice is skipped for its next two edits, so some edits go straight to the panel)
	check_counts("growing row", with, without, rows, 10, 0, false); // (the rows below it moved: they are all damaged, as they should be)
}

TEST_CASE("[HtmlUI][Perf][Counts][RegionCache] the work of a panel edit does not grow with the rows around it") {
	IncPage few(panel_page(30), PANEL_CSS);
	IncPage many(panel_page(300), PANEL_CSS);
	few.tree.soft_regions_enabled = false;
	many.tree.soft_regions_enabled = false;
	const EditRun a = run_text_edits(few, 8, 15);
	const EditRun b = run_text_edits(many, 8, 15);
	CHECK_MESSAGE(a.all_equal, a.first_diff);
	CHECK_MESSAGE(b.all_equal, b.first_diff);
	print_line(vformat("COUNTS region cache: 30 rows %d, 300 rows %d block layouts for 8 edits", (int)a.blocks, (int)b.blocks));
	CHECK_MESSAGE(b.blocks <= a.blocks + 8, vformat("300 rows laid out %d blocks, 30 rows %d", (int)b.blocks, (int)a.blocks));
}

TEST_CASE("[HtmlUI][RegionCache] an edit that moves the rows below it and one that changes the panel scroll size equal a full layout") {
	IncPage page(panel_page(60), PANEL_CSS);
	page.tree.soft_regions_enabled = false;
	page.update();
	const NodeId text = page.dom.get(page.id("n20")).first_child;
	String many;
	for (int i = 0; i < 60; i++) {
		many += "word" + itos(i) + " ";
	}
	const float row21_before = page.tree.boxes[page.tree.node_to_box[page.id("r21")]].border_rect.position.y;
	page.dom.set_text(text, many); // wraps: the row grows, the rows after it move down inside the panel, the panel's scroll height grows
	page.update();
	CHECK_MESSAGE(page.diff_from_scratch().is_empty(), page.diff_from_scratch());
	CHECK_MESSAGE(page.tree.boxes[page.tree.node_to_box[page.id("r21")]].border_rect.position.y > row21_before + 20.0f, "the row below did not move");
	page.dom.set_text(text, "item 20");
	page.update();
	CHECK_MESSAGE(page.diff_from_scratch().is_empty(), page.diff_from_scratch());
	CHECK_MESSAGE(Math::abs(page.tree.boxes[page.tree.node_to_box[page.id("r21")]].border_rect.position.y - row21_before) < 0.01f, "the row below did not move back");
	CHECK_MESSAGE(page.tree.region_cache_layouts > 0, "no region was laid out with the cache");
}

// Panels with what a cache cannot answer for: a positioned box whose containing block is outside the panel, a float, a flex row, a
// percentage height, a sub-panel, relative offsets and an inline-block.
static String mixed_panels() {
	String h = "<div class='row' id='head'>header <span id='ht'>x</span></div><div style='display:flex' id='fl'><div id='side' style='width:120px'><div class='row'>side</div></div><div class='panel' id='panel' style='position:relative; width:360px; height:240px'>";
	for (int i = 0; i < 24; i++) {
		switch (i % 6) {
			case 0:
				h += vformat("<div class='row'>row %d <span class='tip'>tip</span></div>", i);
				break;
			case 1:
				h += vformat("<div class='frow'><div>cell a %d</div><div style='flex: 1 1 0'>cell b</div><div>c</div></div>", i);
				break;
			case 2:
				h += vformat("<div class='row'><span class='fl'></span>float and text %d that goes on for a while to wrap around the float</div>", i);
				break;
			case 3:
				h += vformat("<div class='row' style='position: relative; top: 2px; left: 3px'>offset <span style='display: inline-block; height: 50%%; width: 20px; background: blue'>i</span> %d</div>", i);
				break;
			case 4:
				h += vformat("<div style='width: 200px; height: 60px; overflow: hidden'><div class='row'>sub %d</div><div class='row'>sub b</div><div class='row'>sub c</div></div>", i);
				break;
			default:
				h += vformat("<div class='row'><div style='height: 50%%'>percent %d</div> <em>em</em></div>", i);
				break;
		}
	}
	h += "</div></div>";
	// A panel whose positioned boxes are placed by the initial containing block (no box of the panel contains them).
	h += "<div style='display: flex' id='fl2'><div class='panel' id='panel2' style='width:300px; height:160px; overflow: hidden'>";
	for (int i = 0; i < 12; i++) {
		h += vformat("<div class='row'>plain %d <span style='position: absolute; left: %dpx; top: %dpx'>abs</span> <i>x</i></div>", i, 20 + i * 7, 10 + i * 3);
	}
	h += "</div></div>";
	// A block in the flow with `contain: layout` is a region too, and the containing block of what is positioned inside it.
	h += "<div class='panel' id='panel3' style='contain: layout; width: 300px; height: 120px'>";
	for (int i = 0; i < 8; i++) {
		h += vformat("<div class='row'>contained %d <span class='tip'>tip</span> <i>x</i></div>", i);
	}
	h += "</div><div class='row' id='foot'>footer</div>";
	return h;
}

TEST_CASE("[HtmlUI][Perf][RegionCache] random edits in pages of fixed-size panels equal a full layout") {
	int cached = 0;
	int laid_out = 0;
	for (uint32_t seed = 1; seed <= 12; seed++) {
		IncPage page(mixed_panels(), PANEL_CSS);
		RandomPCG rng(seed * 104729);
		const int edits = 80 * TestHtmlUIIncremental::soak_factor();
		for (int i = 0; i < edits; i++) {
			const String what = TestHtmlUIIncremental::random_edit(page, rng, seed % 3 == 0);
			page.update();
			const String diff = page.diff_from_scratch();
			if (!diff.is_empty()) {
				TestHtmlUIIncremental::dump_both_forward(page);
			}
			REQUIRE_MESSAGE(diff.is_empty(), vformat("seed %d edit %d (%s): %s", (int)seed, i, what, diff));
			laid_out += page.relaid_out ? 1 : 0;
		}
		cached += page.tree.region_cache_layouts;
	}
	print_line(vformat("COUNTS region cache in random edits: %d regions laid out with the cache in %d layouts", cached, laid_out));
	CHECK_MESSAGE(cached > 40, vformat("only %d regions were laid out with the cache in %d layouts", cached, laid_out));
}

TEST_CASE("[HtmlUI][RegionCache] scripted edits inside the panels equal a full layout") {
	IncPage page(mixed_panels(), PANEL_CSS);
	CHECK(page.diff_from_scratch().is_empty());
	LocalVector<NodeId> texts, elements;
	TestHtmlUIIncremental::collect_nodes(page, elements, texts);
	RandomPCG rng(77);
	int cached = 0;
	for (int i = 0; i < 60; i++) {
		const NodeId t = texts[rng.rand() % texts.size()];
		page.dom.set_text(t, i % 3 == 0 ? "short" : (i % 3 == 1 ? "a rather longer text that has to wrap in the narrow panel and then some more words" : ""));
		const uint32_t before = page.tree.region_cache_layouts;
		page.update();
		cached += page.tree.region_cache_layouts - before;
		const String diff = page.diff_from_scratch();
		REQUIRE_MESSAGE(diff.is_empty(), vformat("edit %d (text of node %d): %s", i, (int)t, diff));
	}
	CHECK_MESSAGE(cached > 10, vformat("only %d of 60 text edits were laid out as a region with the cache", cached));
}

// A timing run for the build queue (bq submit --machine media): a panel of rows with a badge each (a positioned box, so that no row holds
// an edit by itself: this is the rule of the panel), one row edited each frame. Does nothing unless HTML_UI_BENCH_REGION is set;
// HTML_UI_REGION_CACHE=0 is the baseline.
TEST_CASE("[HtmlUI][RegionCacheBench] a row edit in a panel of 2,000 rows, timed") {
	if (OS::get_singleton()->get_environment("HTML_UI_BENCH_REGION").is_empty()) {
		return;
	}
	const bool use_cache = OS::get_singleton()->get_environment("HTML_UI_REGION_CACHE") != "0";
	const int rows = 2000;
	String list;
	for (int i = 0; i < rows; i++) {
		list += vformat("<div class='row' style='position: relative' id='r%d'><span id='n%d'>item %d</span> <b>value</b><span class='tip'>new</span></div>", i, i, i);
	}
	IncPage page("<p id='above'>above the panel</p><div style='display: flex' id='wrap'><div class='panel' id='panel'>" + list + "</div></div><p id='below'>below the panel</p>", PANEL_CSS);
	page.tree.region_cache_enabled = use_cache;
	const NodeId text = page.dom.get(page.id("n1000")).first_child;
	Vector<double> layout_ms;
	Vector<double> total_ms;
	uint32_t regions = 0;
	for (int i = 0; i < 160; i++) {
		page.tree.damage.clear();
		const uint32_t before = page.tree.region_layouts;
		page.dom.set_text(text, i % 2 == 0 ? "item with a good deal more text in it" : "item 1000");
		page.update();
		regions += page.tree.region_layouts - before;
		if (i >= 10) {
			layout_ms.push_back(page.t_layout / 1000.0);
			total_ms.push_back((page.t_layout + page.t_style) / 1000.0);
		}
	}
	layout_ms.sort();
	total_ms.sort();
	print_line("BENCH " + vformat("{\"r\":{\"layout_ms\":%f,\"total_ms\":%f,\"regions\":%d}}", layout_ms[layout_ms.size() / 2], total_ms[total_ms.size() / 2], (int)regions));
}

} // namespace TestHtmlUIRegionCache
