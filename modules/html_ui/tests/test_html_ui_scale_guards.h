/**************************************************************************/
/*  test_html_ui_scale_guards.h                                           */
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

#include "scene/gui/control.h"
#include "tests/test_macros.h"

#include "modules/html_ui/dom/html_fixed_work.h"
#include "modules/html_ui/view/html_element.h"
#include "modules/html_ui/view/html_view.h"

// Scaling guards (task 627): an operation whose work grows faster than its input fails here, on every change, with no GPU and no quiet
// machine. A guard counts, never times: for each page feature (a typewriter, a text effect, a blend mode, CSS counters, input prompts,
// slots, find in page) the same change is made on a page of 250 elements and on one of 8,000 (32 times as many), and what it cost (elements
// restyled, boxes laid out again, blocks laid out, chunks and display ops recorded, nodes walked) must not have grown with the page. The
// first update of such a page may grow with the page, but not faster (a quadratic one is 1,000 times, not 32). The audit's items 12 to 15
// each have a counter test of their own beside the code they fixed (`[FlexNesting]`, `[Chunks]`, `[Scale][Has]` and the rest); these are
// the matrix that is run the same way for every feature, so a feature added later is one more row.

namespace TestHtmlUIScaleGuards {

using namespace HtmlUI;

// What one change cost, read from the view after the update that followed it.
struct Work {
	int64_t restyled = 0; // elements restyled
	int64_t relaid = 0; // boxes laid out again (every box when the layout was a full one)
	int64_t blocks = 0; // blocks, flex and grid boxes whose own layout ran
	int64_t chunks = 0; // display list chunks recorded again
	int64_t ops = 0; // display ops recorded again
	int64_t walked = 0; // nodes visited by the whole-page scans and the id index
	bool full = false; // the layout or the display list was made from nothing

	void fold_max(const Work &p_other) {
		restyled = MAX(restyled, p_other.restyled);
		relaid = MAX(relaid, p_other.relaid);
		blocks = MAX(blocks, p_other.blocks);
		chunks = MAX(chunks, p_other.chunks);
		ops = MAX(ops, p_other.ops);
		walked = MAX(walked, p_other.walked);
		full = full || p_other.full;
	}

	String text() const {
		return vformat("restyled %d, relaid %d, blocks %d, chunks %d, ops %d, walked %d%s", (int)restyled, (int)relaid, (int)blocks, (int)chunks, (int)ops, (int)walked, full ? ", from nothing" : "");
	}
};

// The allowed growth of a cost that must stay flat while the page grows 32 times: half as much again, and a little for the extra rows
// a bigger page puts inside one chunk or one culling margin. A cost that follows the page is 32 times as much.
static bool grew_beyond(int64_t p_small, int64_t p_big) {
	return p_big > p_small * 3 / 2 + 16;
}

static String grown(const Work &p_small, const Work &p_big) {
	String out;
	const struct {
		const char *name;
		int64_t small;
		int64_t big;
	} columns[] = {
		{ "restyled", p_small.restyled, p_big.restyled },
		{ "relaid", p_small.relaid, p_big.relaid },
		{ "blocks", p_small.blocks, p_big.blocks },
		{ "chunks", p_small.chunks, p_big.chunks },
		{ "ops", p_small.ops, p_big.ops },
		{ "walked", p_small.walked, p_big.walked },
	};
	for (const auto &c : columns) {
		if (grew_beyond(c.small, c.big)) {
			out += vformat(" %s %d -> %d;", c.name, (int)c.small, (int)c.big);
		}
	}
	if (p_big.full) {
		out += " the big page was laid out or recorded from nothing;"; // (what is made from nothing is made for the whole page)
	}
	return out;
}

// What a page costs to show for the first time may follow the page, not outrun it: p_ratio is how many times as many elements the big page has.
static String outran(int64_t p_small, int64_t p_big, double p_ratio, const char *p_name) {
	if ((double)p_big > (double)MAX(p_small, (int64_t)1) * p_ratio * 1.35 + 64.0) {
		return vformat(" %s %d -> %d for %.1f times the elements;", p_name, (int)p_small, (int)p_big, p_ratio);
	}
	return String();
}

// Doubling the levels of a nest may double the blocks laid out, and half as much again: more is the work doubling with each level.
static bool nesting_outran(int64_t p_shallow, int64_t p_deep) {
	return p_deep > p_shallow * 2 * 3 / 2 + 8;
}

static String rows_html(int p_count) {
	String h = "<div id='list'>";
	for (int i = 0; i < p_count; i++) {
		h += vformat("<div class='row' id='r%d'><span id='t%d'>%d</span></div>", i, i, i);
	}
	return h + "</div>";
}

struct Feature {
	const char *name;
	String css;
	String before; // markup above the rows
	String after; // markup below them
	bool settle = false; // run the clock until the typewriters and effects are done before measuring
	bool frames = false; // a frame of the clock is one of the changes
	bool find = false; // find in page is on, and going to the next match is one of the changes
};

static Vector<Feature> features() {
	Vector<Feature> v;
	const String base_css = ".row { height: 24px; margin: 2px; background: #223; color: #ddd; } p { margin: 4px; }";
	auto add = [&](const char *p_name, const String &p_css, const String &p_before, const String &p_after) -> Feature & {
		Feature f;
		f.name = p_name;
		f.css = base_css + p_css;
		f.before = p_before;
		f.after = p_after;
		v.push_back(f);
		return v.write[v.size() - 1];
	};
	add("plain", "", "", "");
	add("typewriter running", "", "<p id='tw' style='-godot-typewriter: 40ms'>Hello there, this is a line of dialogue that types itself, one letter at a time, for a good while.</p>", "").frames = true;
	{
		Feature &f = add("typewriter finished", "", "<p id='tw' style='-godot-typewriter: 20ms'>A short line.</p>", "");
		f.settle = true;
	}
	add("text effect", "", "<p id='fx' style='-godot-text-effect: wave() rainbow()'>Waving words of a title</p>", "").frames = true;
	add("blend mode", "", "<div id='bl' style='width: 50px; height: 20px; background: #e80; mix-blend-mode: multiply'></div>", "");
	// (Task 745: with counters a text edit or a new row laid out the whole page, 503 blocks at 1,000 elements and 4,003 at 8,000.)
	add("css counters", "#list { counter-reset: n; } .row::before { counter-increment: n; content: counter(n) '. '; }", "", "");
	add("input prompts", "", "<p><godot-input action='ui_accept'></godot-input> <godot-input action='ui_cancel'></godot-input></p>", "<p><godot-input action='ui_accept'></godot-input></p>");
	add("slots", "", "<godot-slot name='a'></godot-slot><godot-slot name='b'></godot-slot>", "<godot-slot name='c'></godot-slot>");
	add("find in page", "", "<p id='n1'>one needle here</p>", "<p id='n2'>another needle there</p>").find = true;
	add("video controls", "video { display: block; width: 200px; height: 100px; }", "<video id='vid' controls></video>", "");
	add("selectors :nth-child()", ".row:nth-child(even) { background: #232a3a; }", "", "");
	// (Task 746: a new row on a page whose last row is styled by :last-child laid the whole page out, 1,509 boxes at 1,000 elements and 12,009 at 8,000.)
	add("selectors :last-child", ".row:last-child { border-bottom: 1px solid #fff; }", "", "");
	add("selectors :has()", ".row:has(> .hot) { color: #f88; }", "", "");
	return v;
}

static HtmlView *make_view(const Feature &p_feature, int p_rows) {
	HtmlView *view = memnew(HtmlView);
	view->set_content_minimum_size(false);
	view->set_size(Size2(700, 600));
	view->set_manual_clock(true);
	view->set_update_budget_ms(0); // a slow build must not skip work, which is what the budget is for
	view->load_html_string("<!DOCTYPE html><style>" + p_feature.css + "</style>" + p_feature.before + rows_html(p_rows) + p_feature.after);
	view->update_now();
	return view;
}

static void settle(HtmlView *p_view, const Feature &p_feature) {
	// The id index is made by the first lookup: that walk is not the cost of a change.
	p_view->get_element_by_id("t5");
	p_view->get_element_by_id("r7");
	p_view->get_element_by_id("t9");
	p_view->get_element_by_id("list");
	if (p_feature.settle) {
		for (int i = 0; i < 60; i++) {
			p_view->process_frame_for_test(0.1);
		}
	}
	if (p_feature.find) {
		p_view->find_text("needle", false);
	}
	p_view->update_now();
	p_view->update_now();
}

struct Probe {
	HtmlView *view = nullptr;
	int64_t blocks0 = 0;
	uint64_t walk0 = 0;

	explicit Probe(HtmlView *p_view) :
			view(p_view) {}

	void mark() {
		blocks0 = int64_t(view->get_update_stats()["blocks_laid_out_total"]);
		walk0 = view->get_dom().get_page_walk_steps() + view->get_dom().get_id_index_walk_steps();
	}

	Work read() {
		const Dictionary s = view->get_update_stats();
		const PaintCache &pc = view->get_paint_cache();
		Work w;
		w.restyled = int64_t(s["restyled_elements"]);
		w.relaid = int64_t(s["relaid_boxes"]);
		w.blocks = int64_t(s["blocks_laid_out_total"]) - blocks0;
		w.chunks = pc.chunks_rebuilt;
		w.ops = pc.ops_rebuilt;
		w.walked = int64_t(view->get_dom().get_page_walk_steps() + view->get_dom().get_id_index_walk_steps()) - walk0;
		w.full = bool(s["full_layout"]) || pc.full_rebuild;
		return w;
	}
};

enum Op {
	OP_TEXT,
	OP_STYLE,
	OP_CLASS,
	OP_APPEND,
	OP_FRAME,
	OP_NEXT_MATCH,
	OP_COUNT,
};

static const char *op_name(int p_op) {
	static const char *names[] = { "a text edit", "a style change", "a class toggled", "an appended row", "a frame of the clock", "next match" };
	return names[p_op];
}

static bool op_applies(const Feature &p_feature, int p_op) {
	return (p_op != OP_FRAME || p_feature.frames) && (p_op != OP_NEXT_MATCH || p_feature.find);
}

// One change, made `p_repeats` times (the worst one counts), on a view the caller has settled.
static Work change(HtmlView *p_view, int p_op, int p_repeats = 4) {
	Probe probe(p_view);
	Work worst;
	for (int i = 0; i < p_repeats; i++) {
		probe.mark();
		switch (p_op) {
			case OP_TEXT: {
				p_view->get_element_by_id("t5")->set_text_content(vformat("%d", 1000 + i));
				p_view->update_now();
			} break;
			case OP_STYLE: {
				p_view->get_element_by_id("r7")->set_style("background", i % 2 ? "#322" : "#232");
				p_view->update_now();
			} break;
			case OP_CLASS: {
				p_view->get_element_by_id("t9")->set_attribute("class", i % 2 ? "" : "hot");
				p_view->update_now();
			} break;
			case OP_APPEND: {
				Ref<HtmlElement> row = p_view->create_element("div");
				row->set_attribute("class", "row");
				row->set_text_content(vformat("added %d", i));
				p_view->get_element_by_id("list")->append_child(row);
				p_view->update_now();
			} break;
			case OP_FRAME: {
				p_view->process_frame_for_test(0.05);
			} break;
			case OP_NEXT_MATCH: {
				p_view->find_next();
				p_view->update_now();
			} break;
		}
		worst.fold_max(probe.read());
	}
	return worst;
}

static const int SMALL_ROWS = 125; // 250 elements
static const int MID_ROWS = 500; // 1,000 elements: where the paint cache and culling work as they do on a big page
static const int BIG_ROWS = 4000; // 8,000 elements

// A change is made on pages of 250, 1,000 and 8,000 elements. The small ones are the reference: a chunk of the display list holds a fixed number
// of ops, so a page that is too small to cull rebuilds its one chunk of 250 and a big one a chunk of 65, which is not growth.
static String check_one_change(const Feature &p_feature) {
	String report;
	HtmlView *views[3] = { make_view(p_feature, SMALL_ROWS), make_view(p_feature, MID_ROWS), make_view(p_feature, BIG_ROWS) };
	for (HtmlView *v : views) {
		settle(v, p_feature);
	}
	for (int op = 0; op < OP_COUNT; op++) {
		if (!op_applies(p_feature, op)) {
			continue;
		}
		const Work ws = change(views[0], op);
		Work reference = change(views[1], op);
		const Work wb = change(views[2], op);
		reference.fold_max(ws);
		print_line(vformat("COUNTS scale guard, %s, %s: 250 elements: %s; 1,000: %s; 8,000: %s", p_feature.name, op_name(op), ws.text(), reference.text(), wb.text()));
		const String bad = grown(reference, wb);
		if (!bad.is_empty()) {
			report += vformat("%s, %s: the work grew with the page:%s\n", p_feature.name, op_name(op), bad);
		}
	}
	for (HtmlView *v : views) {
		memdelete(v);
	}
	return report;
}

TEST_CASE("[HtmlUI][Scale][Guard] one change costs the same on a page of 250 elements and of 8,000, with each page feature") {
	for (const Feature &f : features()) {
		const String bad = check_one_change(f);
		CHECK_MESSAGE(bad.is_empty(), bad);
	}
}

TEST_CASE("[HtmlUI][Scale][Guard] the first update of a page follows its size and does not outrun it, with each page feature") {
	for (const Feature &f : features()) {
		int64_t restyled[2];
		int64_t blocks[2];
		int64_t elements[2];
		for (int k = 0; k < 2; k++) {
			HtmlView *view = make_view(f, k ? BIG_ROWS : SMALL_ROWS);
			const Dictionary s = view->get_update_stats();
			restyled[k] = int64_t(s["restyled_elements_total"]);
			blocks[k] = int64_t(s["blocks_laid_out_total"]);
			elements[k] = int64_t(s["elements"]);
			memdelete(view);
		}
		const double ratio = (double)elements[1] / (double)MAX(elements[0], (int64_t)1);
		print_line(vformat("COUNTS scale guard, first update, %s: %d elements restyled %d blocks %d; %d elements restyled %d blocks %d", f.name, (int)elements[0], (int)restyled[0], (int)blocks[0], (int)elements[1], (int)restyled[1], (int)blocks[1]));
		const String bad = outran(restyled[0], restyled[1], ratio, "restyled") + outran(blocks[0], blocks[1], ratio, "blocks");
		CHECK_MESSAGE(bad.is_empty(), f.name, ": the first update grew faster than the page:", bad);
	}
}

// The control that shows the guard can fail on the real counters: a change that does reach every row (the font size of the list) costs
// 32 times as much on the big page, and grown() must say so.
TEST_CASE("[HtmlUI][Scale][Guard] a change that reaches every row is seen as growing with the page") {
	const Feature f = features()[0];
	HtmlView *small = make_view(f, SMALL_ROWS);
	HtmlView *big = make_view(f, BIG_ROWS);
	settle(small, f);
	settle(big, f);
	Work ws;
	Work wb;
	for (int k = 0; k < 2; k++) {
		HtmlView *view = k ? big : small;
		Probe probe(view);
		probe.mark();
		view->get_element_by_id("list")->set_style("font-size", "21px");
		view->update_now();
		(k ? wb : ws) = probe.read();
	}
	print_line(vformat("COUNTS scale guard, control, font-size of the whole list: 250 elements: %s; 8,000: %s", ws.text(), wb.text()));
	CHECK_MESSAGE(wb.restyled >= 20 * MAX(ws.restyled, (int64_t)1) / 2, "the control change restyled ", wb.restyled, " against ", ws.restyled);
	CHECK_FALSE(grown(ws, wb).is_empty());
	memdelete(big);
	memdelete(small);
}

TEST_CASE("[HtmlUI][Scale][Guard] the checks themselves: flat work passes, work that follows or squares the page does not") {
	Work flat_small;
	flat_small.restyled = 3;
	flat_small.relaid = 4;
	flat_small.chunks = 2;
	flat_small.ops = 30;
	Work flat_big = flat_small;
	flat_big.relaid = 5;
	flat_big.ops = 38;
	CHECK(grown(flat_small, flat_big).is_empty());
	Work linear = flat_small;
	linear.relaid = 4 * 32;
	CHECK_FALSE(grown(flat_small, linear).is_empty());
	Work from_nothing = flat_small;
	from_nothing.full = true;
	CHECK_FALSE(grown(flat_small, from_nothing).is_empty());
	CHECK_FALSE(grown(from_nothing, from_nothing).is_empty()); // (a page made from nothing is made whole, whatever the small one did)
	CHECK(nesting_outran(317, 20477));
	CHECK(nesting_outran(77, 5117));
	CHECK_FALSE(nesting_outran(8, 20));
	CHECK_FALSE(nesting_outran(20, 38));
	CHECK(outran(250, 8000, 32.0, "x").is_empty());
	CHECK(outran(250, 250 * 32 * 1.3, 32.0, "x").is_empty());
	CHECK_FALSE(outran(250, 250 * 1024, 32.0, "x").is_empty());
}

// Task 998: with 200 views all updating every frame, what an update does whatever changed is paid 200 times a frame. A page with
// nothing scrolled, no sheet edited and no subtree scan made skips those walks; the second half shows each counter still counts.
TEST_CASE("[HtmlUI][Scale][Guard] an update skips the walks its page has no use for (task 998)") {
	const String head = "<!DOCTYPE html><style>.card { position: relative; width: 92px; height: 104px; } .value { position: absolute; top: 55px; } .scroll { overflow: auto; height: 20px; }</style>";
	HtmlView *view = memnew(HtmlView);
	view->set_content_minimum_size(false);
	view->set_size(Size2(96, 108));
	view->set_manual_clock(true);
	view->set_update_budget_ms(0);
	view->load_html_string(head + "<div class='card'><div class='value' id='v'>HP 100</div></div>");
	view->update_now();
	view->get_element_by_id("v")->set_text_content("HP 1");
	view->update_now();

	const uint64_t sheets = FixedWork::sheet_checks;
	const uint64_t scans = FixedWork::scan_drop_walks;
	const uint64_t arms = FixedWork::scroll_keep_arms;
	for (int i = 0; i < 10; i++) {
		view->get_element_by_id("v")->set_text_content("HP " + itos(20 + i));
		view->update_now();
	}
	CHECK(FixedWork::sheet_checks == sheets);
	CHECK(FixedWork::scan_drop_walks == scans);
	CHECK(FixedWork::scroll_keep_arms == arms);

	// The controls: an edited sheet is looked for, a group opacity makes a scan that a change below drops, and a container that is
	// scrolled away from its start is anchored.
	view->load_html_string(head + "<div style='opacity: 0.5'><div id='v'>a</div><div>b</div></div><div class='scroll' id='s'><p>1</p><p>2</p><p id='w'>3</p></div>");
	view->update_now();
	view->get_element_by_id("s")->scroll_to(Vector2(0, 10), 1);
	view->update_now();
	view->add_stylesheet_string(".value { color: red; }");
	view->update_now();
	view->get_element_by_id("v")->set_text_content("a longer text");
	view->get_element_by_id("w")->set_text_content("three, and more");
	view->update_now();
	CHECK(FixedWork::sheet_checks > sheets);
	CHECK(FixedWork::scan_drop_walks > scans);
	CHECK(FixedWork::scroll_keep_arms > arms);
	memdelete(view);
}

// Task 998: what the built-in sheet's selectors read of siblings is worked out once, not by each view's first update.
TEST_CASE("[HtmlUI][Scale][Guard] a second view walks its own selectors for sibling reads, not the built-in sheet's (task 998)") {
	uint64_t walked[2];
	HtmlView *views[2];
	for (int i = 0; i < 2; i++) {
		const uint64_t before = FixedWork::sibling_read_selectors;
		views[i] = memnew(HtmlView);
		views[i]->set_size(Size2(96, 108));
		views[i]->set_update_budget_ms(0);
		views[i]->load_html_string("<!DOCTYPE html><style>.a { color: red; } .b + .c { color: blue; }</style><div class='a'>HP</div>");
		views[i]->update_now();
		walked[i] = FixedWork::sibling_read_selectors - before;
	}
	CHECK_MESSAGE(walked[1] <= 2, "the second view walked ", walked[1], " selectors"); // (its own two rules at most; the built-in sheet has hundreds)
	memdelete(views[0]);
	memdelete(views[1]);
}

// ---- Nesting: what a page costs as it goes deeper, not wider ----

// The counts before task 621, with a block between row flex levels: 2, 4, 6, 8, 10 and 12 levels laid out 17, 77, 317, 1,277, 5,117 and 20,477
// blocks (audit item 12). A guard that does not flag them would not have seen the bug: the layout cache makes a doubled layout cheap here, so
// the old numbers, not a doubled call, are what the check is tried on.

static String nest_flex(int p_levels) {
	String s = "<span>leaf</span>";
	for (int i = 0; i < p_levels; i++) {
		s = "<div style='display:flex'><div class='card'>" + s + "</div><div class='card'>b</div></div>";
	}
	return s;
}

// The nest 621 left: a stretched card holds a child with a percentage height, which reads the height it is stretched to.
static String nest_flex_percent(int p_levels) {
	String s = "<span>leaf</span>";
	for (int i = 0; i < p_levels; i++) {
		s = "<div style='display:flex'><div class='card'><div style='height:50%'>" + s + "</div></div><div class='card'>b</div></div>";
	}
	return s;
}

static String nest_blocks(int p_depth) {
	String s = "<span id='leaf'>leaf</span>";
	for (int i = 0; i < p_depth; i++) {
		s = "<div style='padding: 1px'>" + s + "</div>";
	}
	return s;
}

static HtmlView *make_nested(const String &p_body) {
	HtmlView *view = memnew(HtmlView);
	view->set_content_minimum_size(false);
	view->set_size(Size2(900, 600));
	view->set_manual_clock(true);
	view->set_update_budget_ms(0);
	view->load_html_string("<!DOCTYPE html>" + p_body);
	view->update_now();
	view->update_now();
	return view;
}

TEST_CASE("[HtmlUI][Scale][Guard] a page nested twice as deep costs about twice as much to show, flex in flex or block in block") {
	const int levels[3] = { 3, 6, 12 };
	int64_t flex[3];
	int64_t blocks[3];
	for (int i = 0; i < 3; i++) {
		HtmlView *a = make_nested(nest_flex(levels[i]));
		flex[i] = int64_t(a->get_update_stats()["blocks_laid_out_total"]);
		memdelete(a);
		HtmlView *b = make_nested(nest_blocks(levels[i] * 20));
		blocks[i] = int64_t(b->get_update_stats()["blocks_laid_out_total"]);
		memdelete(b);
	}
	print_line(vformat("COUNTS scale guard, nesting: flex 3, 6, 12 levels %d, %d, %d blocks; block 60, 120, 240 levels %d, %d, %d blocks", (int)flex[0], (int)flex[1], (int)flex[2], (int)blocks[0], (int)blocks[1], (int)blocks[2]));
	// Doubling the levels may double the work and a little more; the nested layouts of 621 were 4 times as much a level at 6 and 12.
	CHECK_MESSAGE(!nesting_outran(flex[0], flex[1]), "flex 3 levels ", flex[0], " blocks, 6 levels ", flex[1]);
	CHECK_MESSAGE(!nesting_outran(flex[1], flex[2]), "flex 6 levels ", flex[1], " blocks, 12 levels ", flex[2]);
	CHECK_MESSAGE(!nesting_outran(blocks[0], blocks[1]), "block 60 levels ", blocks[0], " blocks, 120 levels ", blocks[1]);
	CHECK_MESSAGE(!nesting_outran(blocks[1], blocks[2]), "block 120 levels ", blocks[1], " blocks, 240 levels ", blocks[2]);
}

// Task 621's own note named a child with a percentage height below a stretched card as laid out twice for each level; it is linear here.
TEST_CASE("[HtmlUI][Scale][Guard] a page nested twice as deep costs about twice as much to show, with a percentage height below each card") {
	const int levels[3] = { 3, 6, 12 };
	int64_t blocks[3];
	for (int i = 0; i < 3; i++) {
		HtmlView *a = make_nested(nest_flex_percent(levels[i]));
		blocks[i] = int64_t(a->get_update_stats()["blocks_laid_out_total"]);
		memdelete(a);
	}
	print_line(vformat("COUNTS scale guard, nesting with a percentage height: 3, 6, 12 levels %d, %d, %d blocks", (int)blocks[0], (int)blocks[1], (int)blocks[2]));
	CHECK_MESSAGE(!nesting_outran(blocks[0], blocks[1]), "3 levels ", blocks[0], " blocks, 6 levels ", blocks[1]);
	CHECK_MESSAGE(!nesting_outran(blocks[1], blocks[2]), "6 levels ", blocks[1], " blocks, 12 levels ", blocks[2]);
}

TEST_CASE("[HtmlUI][Scale][Guard] a text edit at the bottom of a deep page costs the same at 40 levels as at 240") {
	Work works[2];
	const int depths[2] = { 40, 240 };
	for (int k = 0; k < 2; k++) {
		HtmlView *view = make_nested(nest_blocks(depths[k]));
		view->get_element_by_id("leaf"); // (the id index is made by the first lookup)
		Probe probe(view);
		Work worst;
		for (int i = 0; i < 4; i++) {
			probe.mark();
			view->get_element_by_id("leaf")->set_text_content(vformat("leaf %d", i));
			view->update_now();
			worst.fold_max(probe.read());
		}
		works[k] = worst;
		memdelete(view);
	}
	print_line(vformat("COUNTS scale guard, deep edit: 40 levels: %s; 240: %s", works[0].text(), works[1].text()));
	const String bad = grown(works[0], works[1]);
	CHECK_MESSAGE(bad.is_empty(), "an edit of the leaf of a deep page grew with its depth:", bad);
}

} // namespace TestHtmlUIScaleGuards
