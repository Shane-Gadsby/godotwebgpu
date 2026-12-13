/**************************************************************************/
/*  test_html_ui_layout_perf.h                                            */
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

#include "core/math/random_pcg.h"
#include "tests/test_macros.h"

#include "modules/html_ui/tests/test_html_ui_perf.h"
#include "modules/html_ui/tests/test_html_ui_perf_incremental.h"
#include "modules/html_ui/view/html_element.h"
#include "modules/html_ui/view/html_view.h"

// What the layout prerequisites for the optimisation task (board task 203) cost, measured through HtmlView::update_now(): a viewport
// change, and a child added to or taken from a big owner. Prints the numbers when HTML_UI_PERF=1 (medians, milliseconds, native thread).

namespace TestHtmlUILayoutPerf {

using namespace HtmlUI;
using TestHtmlUIPerf::Sample;

struct Row {
	double total = 0, style = 0, layout = 0, other = 0;
};

static double ms(const Dictionary &p_d, const char *p_key) {
	return double((int64_t)p_d[p_key]) / 1000.0;
}

// Runs p_step before each of p_runs updates and takes the median of each stage.
template <typename F>
static Row measure(HtmlView *p_view, int p_runs, F p_step) {
	LocalVector<double> total, style, layout, other;
	for (int i = 0; i < p_runs + 4; i++) {
		p_step(i);
		const uint64_t t0 = OS::get_singleton()->get_ticks_usec();
		p_view->update_now();
		const double t = double(OS::get_singleton()->get_ticks_usec() - t0) / 1000.0;
		if (i < 4) {
			continue;
		}
		const Dictionary d = p_view->get_update_timings();
		const double listed = ms(d, "sheets") + ms(d, "style") + ms(d, "layout") + ms(d, "display_list") + ms(d, "paint");
		total.push_back(t);
		style.push_back(ms(d, "style"));
		layout.push_back(ms(d, "layout"));
		other.push_back(t - listed);
	}
	Row r;
	r.total = Sample::median(total);
	r.style = Sample::median(style);
	r.layout = Sample::median(layout);
	r.other = Sample::median(other);
	return r;
}

static void print_row(const String &p_what, const Row &p_r) {
	print_line(vformat("| %-58s | %7.3f | %7.3f | %7.3f | %7.3f |", p_what, p_r.total, p_r.style, p_r.layout, p_r.other));
}

struct PageSpec {
	const char *name;
	String html;
	String css;
};

static HtmlView *load_page(const PageSpec &p_page, bool p_min_size = true) {
	HtmlView *view = memnew(HtmlView);
	view->set_size(Size2(1280, 720));
	view->set_content_minimum_size(p_min_size);
	view->add_stylesheet_string(p_page.css);
	view->load_html_string(p_page.html);
	view->update_now();
	if (p_min_size) {
		(void)view->get_combined_minimum_size();
	}
	return view;
}

static Vector<PageSpec> perf_pages() {
	Vector<PageSpec> pages;
	PageSpec game;
	game.name = "game UI";
	game.html = "<html><body>" + TestHtmlUIPerf::build_html() + "</body></html>";
	game.css = TestHtmlUIPerf::build_css().replace("PerfInter", "sans-serif");
	pages.push_back(game);
	PageSpec list;
	list.name = "2,000 row list";
	list.html = "<html><body>" + TestHtmlUIPerf::build_list_html(2000) + "</body></html>";
	list.css = TestHtmlUIPerf::build_list_css().replace("PerfInter", "sans-serif");
	pages.push_back(list);
	PageSpec plain = list; // the same rows with no structural selector (:nth-child, :first-child) to restyle after a change of the child list
	plain.name = "2,000 row list, no structural selectors";
	plain.css = plain.css.replace(".entry:nth-child(odd) { background: #181e2b; }", "").replace(".entry:first-child { border-top: 1px solid #44506c; }", "");
	pages.push_back(plain);
	return pages;
}

TEST_CASE("[HtmlUI][Perf][LayoutPrereq] a viewport change") {
	const bool print = OS::get_singleton()->get_environment("HTML_UI_PERF") == "1";
	const int RUNS = print ? 30 : 2;
	if (print) {
		print_line("");
		print_line("html_ui perf, viewport change (HtmlView::update_now after set_size), median ms");
		print_line("| page                                                       |   total |   style |  layout |   other |");
	}
	Vector<PageSpec> pages = perf_pages();
	for (const PageSpec &pg : pages) {
		for (int mode = 0; mode < 2; mode++) {
			HtmlView *view = load_page(pg, mode == 0);
			const Row r = measure(view, RUNS, [&](int i) { view->set_size((i & 1) == 0 ? Size2(1281, 720) : Size2(1280, 720)); });
			if (print) {
				print_row(String(pg.name) + (mode == 0 ? ", min size measured" : ", min size off"), r);
			}
			CHECK(r.total > 0.0);
			memdelete(view);
		}
	}
}

TEST_CASE("[HtmlUI][Perf][LayoutPrereq] a child added to and taken from a big owner") {
	const bool print = OS::get_singleton()->get_environment("HTML_UI_PERF") == "1";
	const int RUNS = print ? 30 : 2;
	if (print) {
		print_line("");
		print_line("html_ui perf, owner edits (HtmlView::update_now), median ms");
		print_line("| edit                                                       |   total |   style |  layout |   other |");
	}
	{
		// 100 rows of the game UI: a div appended to the list, and taken from it.
		HtmlView *view = load_page(perf_pages()[0]);
		Ref<HtmlElement> list = view->get_element_by_id("list");
		Ref<HtmlElement> added;
		auto make = [&]() {
			added = view->create_element("div");
			added->set_attribute("class", "row");
			added->set_text_content("a new quest");
		};
		const Row add = measure(view, RUNS, [&](int) {
			if (added.is_valid()) {
				added->remove();
				view->update_now();
			}
			make();
			list->append_child(added);
		});
		const Row rem = measure(view, RUNS, [&](int) {
			make();
			list->append_child(added);
			view->update_now();
			added->remove();
		});
		if (print) {
			print_row("game UI, a row appended to the 100 row list", add);
			print_row("game UI, a row removed from the 100 row list", rem);
		}
		CHECK(add.total > 0.0);
		memdelete(view);
	}
	for (int which = 1; which <= 2; which++) {
		// 2,000 list items: one appended to the <ul>, and taken from it; one hidden and shown (the control that already rebuilds alone).
		const PageSpec pg = perf_pages()[which];
		HtmlView *view = load_page(pg);
		Ref<HtmlElement> list = view->get_element_by_id("board");
		Ref<HtmlElement> added;
		auto make = [&]() {
			added = view->create_element("li");
			added->set_attribute("class", "entry");
			added->set_text_content("a new entry");
		};
		const uint32_t inc0 = view->get_layout_tree().incremental_layouts, own0 = view->get_layout_tree().owner_rebuilds;
		const Row add = measure(view, RUNS, [&](int) {
			if (added.is_valid()) {
				added->remove();
				view->update_now();
			}
			make();
			list->append_child(added);
		});
		const Row rem = measure(view, RUNS, [&](int) {
			make();
			list->append_child(added);
			view->update_now();
			added->remove();
		});
		const uint32_t inc1 = view->get_layout_tree().incremental_layouts, own1 = view->get_layout_tree().owner_rebuilds;
		if (print) {
			print_line(vformat("(the <li> edits, with the ones that are not timed: %d layouts incremental, %d owners rebuilt whole)", (int)(inc1 - inc0), (int)(own1 - own0)));
		}
		Ref<HtmlElement> row = view->get_element_by_id("e1500");
		const Row hide = measure(view, RUNS, [&](int i) { row->set_attribute("class", (i & 1) == 0 ? "entry gone" : "entry"); });
		Ref<HtmlElement> mid = view->get_element_by_id("e1000");
		const Row edit = measure(view, RUNS, [&](int i) { mid->set_attribute("class", (i & 1) == 0 ? "entry tall" : "entry"); });
		if (print) {
			print_row(String(pg.name) + ", an <li> appended to the <ul>", add);
			print_row(String(pg.name) + ", an <li> removed from the <ul>", rem);
			print_row(String(pg.name) + ", row 1500 hidden / shown (control)", hide);
			print_row(String(pg.name) + ", row 1000 taller / back (control)", edit);
		}
		CHECK(add.total > 0.0);
		memdelete(view);
	}
}

// A child that is added to or taken from an owner is built (or doomed) alone: the siblings keep their boxes and their layout cache, and
// the result equals a layout from scratch. `owners` is how many owners were rebuilt whole: it must not move on the edits that go child by
// child (task 303).
TEST_CASE("[HtmlUI][Perf][Incremental] a child added to or taken from an owner is rebuilt alone") {
	using namespace TestHtmlUIIncremental;
	String rows = "<div id='ow' class='card'>";
	for (int i = 0; i < 30; i++) {
		rows += vformat("<div id='r%d' class='item'>row %d</div>", i, i);
	}
	rows += "</div><div id='after' class='card'>after</div>";
	IncPage page(rows, "");
	CHECK(page.diff_from_scratch().is_empty());
	auto check = [&](const String &p_what) {
		page.update();
		const String d = page.diff_from_scratch();
		CHECK_MESSAGE(d.is_empty(), vformat("%s: %s", p_what, d));
	};
	auto make_row = [&](const char *p_text) {
		NodeId e = page.dom.create_element("div");
		page.dom.set_attribute(e, "class", "item");
		page.dom.append_child(e, page.dom.create_text(p_text));
		return e;
	};
	const uint32_t owners0 = page.tree.owner_rebuilds;
	const uint32_t inserted0 = page.tree.child_kind_counts[2];
	const uint32_t removed0 = page.tree.child_kind_counts[1];
	const uint32_t inc0 = page.tree.incremental_layouts;

	page.dom.append_child(page.id("ow"), make_row("appended"));
	check("append at the end");
	page.dom.insert_before(page.id("ow"), make_row("inserted"), page.id("r10"));
	check("insert in the middle");
	page.dom.destroy_subtree(page.id("r3"));
	check("remove from the middle");
	page.dom.destroy_subtree(page.dom.get(page.id("ow")).last_child);
	check("remove the last");
	page.dom.destroy_subtree(page.id("r0"));
	check("remove the first");
	page.dom.destroy_subtree(page.id("r4"));
	page.dom.destroy_subtree(page.id("r5"));
	check("remove two");
	page.dom.append_child(page.id("ow"), make_row(LONG_TEXT));
	check("append a tall one");
	page.dom.set_attribute(page.id("r8"), "style", "display: none");
	check("hide one");
	page.dom.append_child(page.id("ow"), make_row("after the hidden one"));
	check("append beside a hidden one");

	CHECK_MESSAGE(page.tree.owner_rebuilds == owners0, vformat("%d owners were rebuilt whole", (int)(page.tree.owner_rebuilds - owners0)));
	CHECK_MESSAGE(page.tree.child_kind_counts[2] - inserted0 >= 4, "children were not inserted one by one");
	CHECK_MESSAGE(page.tree.child_kind_counts[1] - removed0 >= 4, "children were not removed one by one");
	CHECK(page.tree.incremental_layouts - inc0 >= 9);

	// Random edits on the same page, with the same check.
	run_random("owner of rows", rows, 77, 150, false);
	run_random("owner of rows, risky", rows, 78, 100, true);
}

// A resize restyles nothing while nothing styled has read the viewport's size, and restyles everything once something has (task 303).
TEST_CASE("[HtmlUI][Perf] a resize restyles only a page that reads the viewport") {
	{
		HtmlView *view = memnew(HtmlView);
		view->set_size(Size2(800, 600));
		view->add_stylesheet_string("body{margin:0} #a{width:50%;height:20px} #b{width:120px;height:20px}");
		view->load_html_string("<div id='a'></div><div id='b'></div>");
		view->update_now();
		view->set_size(Size2(600, 400));
		view->update_now();
		CHECK_MESSAGE((int)view->get_update_stats()["restyled_elements"] == 0, "a page that never read the viewport was restyled by a resize");
		CHECK(view->get_element_by_id("a")->get_bounding_rect().size.x == doctest::Approx(300.0f));
		memdelete(view);
	}
	{
		HtmlView *view = memnew(HtmlView);
		view->set_size(Size2(800, 600));
		view->add_stylesheet_string("body{margin:0} #a{width:50vw;height:20px} #b{width:120px;height:20px} @media (max-width: 700px){#b{width:60px}}");
		view->load_html_string("<div id='a'></div><div id='b'></div>");
		view->update_now();
		CHECK(view->get_element_by_id("b")->get_bounding_rect().size.x == doctest::Approx(120.0f));
		view->set_size(Size2(600, 400));
		view->update_now();
		CHECK_MESSAGE((int)view->get_update_stats()["restyled_elements"] > 0, "a page that reads the viewport was not restyled by a resize");
		CHECK(view->get_element_by_id("a")->get_bounding_rect().size.x == doctest::Approx(300.0f));
		CHECK(view->get_element_by_id("b")->get_bounding_rect().size.x == doctest::Approx(60.0f));
		memdelete(view);
	}
	{
		// What env() reads moves with the view: a page that uses it restyles too.
		HtmlView *view = memnew(HtmlView);
		view->set_size(Size2(800, 600));
		view->add_stylesheet_string("body{margin:0} #a{width:calc(100px + env(safe-area-inset-left, 0px));height:20px}");
		view->load_html_string("<div id='a'></div>");
		view->update_now();
		view->set_size(Size2(600, 400));
		view->update_now();
		CHECK_MESSAGE((int)view->get_update_stats()["restyled_elements"] > 0, "a page that reads env() was not restyled by a resize");
		memdelete(view);
	}
}

// A child put in or taken from a list restyles the siblings the structural selectors read, and no others: after every edit the styles equal
// those of a restyle of everything. The Dom marks only the neighbour of a child added at the end, so the selectors that count from the end
// (:nth-last-child, :last-of-type, :only-of-type) are the ones the engine must restyle every sibling for.
TEST_CASE("[HtmlUI][Style][Incremental] children added and taken at either end or between restyle what structural selectors read") {
	// The first sheet reads from the end too, the second only from the start and the neighbours (the engine restyles no sibling for it:
	// the Dom's marks must be enough).
	const char *sheets_css[2] = { R"(
li:nth-last-child(2) { width: 10px; }
li:last-of-type { width: 20px; }
li:only-of-type { width: 30px; }
li:last-child { width: 40px; }
li:first-child { width: 50px; }
li:nth-child(odd) { height: 7px; }
li:nth-last-of-type(odd) { margin-top: 9px; }
li + li { margin-left: 3px; }
li ~ .x { margin-bottom: 2px; }
:is(div:nth-last-child(3)) { padding-left: 6px; }
)",
		R"(
li:last-child { width: 40px; }
li:first-child { width: 50px; }
li:only-child { width: 30px; }
li:nth-child(odd) { height: 7px; }
li:first-of-type { margin-top: 9px; }
li + li { margin-left: 3px; }
li ~ .x { margin-bottom: 2px; }
div:nth-child(2n+1) { padding-left: 6px; }
)" };
	for (uint32_t seed = 1; seed <= 12; seed++) {
		const char *css = sheets_css[seed & 1];
		Dom dom;
		StyleEngine engine;
		StyleResult result;
		CssStyleSheetData sheet;
		html_parse_document("<html><body><ul id='u'><li>a</li> <li class='x'>b</li>\n<div>c</div><li>d</li></ul></body></html>", dom);
		css_parse_stylesheet(css, sheet);
		Vector<StyleSheetEntry> sheets;
		StyleSheetEntry e;
		e.sheet = &sheet;
		sheets.push_back(e);
		engine.set_sheets(sheets);
		MediaEnvironment env;
		env.viewport_size = Vector2(800, 600);
		engine.set_environment(env);
		engine.update(dom, result, true);
		const NodeId ul = dom.get_element_by_id(StringName("u"));
		RandomPCG rng(seed);
		int checked = 0;
		for (int step = 0; step < 150; step++) {
			LocalVector<NodeId> kids;
			for (NodeId c = dom.get(ul).first_child; c != INVALID_NODE; c = dom.get(c).next_sibling) {
				kids.push_back(c);
			}
			const int op = rng.rand() % 6;
			NodeId made = INVALID_NODE;
			if (op <= 2 || kids.size() < 2) {
				const int kind = rng.rand() % 4;
				made = kind == 0 ? dom.create_text(" ") : dom.create_element(StringName(kind == 1 ? "div" : "li"));
				if (kind == 3) {
					dom.set_attribute(made, StringName("class"), "x");
				}
			}
			if (made != INVALID_NODE) {
				if (op == 0 || kids.is_empty()) {
					dom.append_child(ul, made);
				} else if (op == 1) {
					dom.insert_before(ul, made, kids[0]);
				} else {
					dom.insert_before(ul, made, kids[rng.rand() % kids.size()]);
				}
			} else if (op == 3) {
				dom.destroy_subtree(kids[kids.size() - 1]);
			} else if (op == 4) {
				dom.destroy_subtree(kids[0]);
			} else {
				dom.destroy_subtree(kids[rng.rand() % kids.size()]);
			}
			engine.update(dom, result);
			// What every element looks like now, then after a restyle of everything.
			LocalVector<NodeId> nodes;
			Vector<ComputedStyle> before;
			for (uint32_t i = 0; i < dom.size(); i++) {
				if (dom.is_alive(i) && dom.get(i).type == NODE_ELEMENT && dom.get(i).style_index >= 0) {
					nodes.push_back(i);
					before.push_back(result.styles[dom.get(i).style_index]);
				}
			}
			engine.update(dom, result, true);
			for (uint32_t i = 0; i < nodes.size(); i++) {
				const ComputedStyle &after = result.styles[dom.get(nodes[i]).style_index];
				CHECK_MESSAGE(css_diff_styles(before[i], after) == 0, vformat("seed %d step %d op %d: node %d (%s) is styled differently from a full restyle", (int)seed, step, op, (int)nodes[i], String(dom.get(nodes[i]).tag)));
				checked++;
			}
		}
		CHECK(checked > 100);
	}
}

// A resize is laid out from the initial containing block with every box that is asked what it was asked before answering from its
// cache, not from scratch, and the result is a full layout's: random edits and random viewports (media queries and viewport units
// restyling too, a percentage height and a fixed box reading the view) against a layout of the whole page from scratch.
static const char *VIEWPORT_PAGE =
		"<div class='card' id='c1'><p id='t1'>A paragraph of text that wraps at some widths and not at others, with <b>bold</b> and <span>spans</span>.</p></div>"
		"<div class='flex' id='f1'><div class='item grow' id='i1'>one flexible item with some words in it</div><div class='item' id='i2'>fixed</div><div class='item grow' id='i3'>another</div></div>"
		"<div class='grid' id='g1'><div id='g2'>a</div><div id='g3'>bb</div><div id='g4'>ccc</div><div id='g5'>dddd</div></div>"
		"<div id='h1' style='width:300px;height:80px;overflow:auto'><p id='t2'>content in a box of fixed size, which does not care about the page</p></div>"
		"<div class='pad' id='p1'><div class='fl' id='fl1'></div><span id='t3'>text beside a float, wrapping around it when the page is narrow enough to need it</span></div>"
		"<div class='rel' id='r1' style='height:50%'><div class='abs' id='a1'>abs</div>percentage height</div>"
		"<table id='tb1' style='border-collapse:separate'><tr><td id='td1'>cell one</td><td id='td2'>cell two with more</td></tr></table>";

TEST_CASE("[HtmlUI][Perf][Incremental] a change of the viewport equals a full layout, alone and between random edits") {
	const char *css = R"(
.card { max-width: 90vw; }
section { min-height: 20px; }
@media (max-width: 500px) { section { padding: 3px; } .card { border: 2px solid #444; } }
@media (min-height: 650px) { .pad { padding: 20px; } }
#vp_fixed { position: fixed; right: 10px; bottom: 10px; width: 40px; height: 30px; }
#vp_abs { position: absolute; left: 5%; top: 2%; width: 20vw; height: 10px; }
)";
	static const int WIDTHS[] = { 320, 480, 500, 501, 640, 800, 801, 1024, 1280 };
	static const int HEIGHTS[] = { 400, 600, 649, 650, 720 };
	int resizes = 0, incremental_resizes = 0;
	for (uint32_t seed = 1; seed <= 4; seed++) {
		const String html = String("<div id='vp_fixed'>f</div><div id='vp_abs'>a</div>") + (seed <= 2 ? String(VIEWPORT_PAGE) : TestHtmlUIIncremental::all_docs_html(seed & 1));
		TestHtmlUIIncremental::IncPage page(html, css);
		RandomPCG rng(seed);
		const int steps = 60 * TestHtmlUIIncremental::soak_factor();
		for (int i = 0; i < steps; i++) {
			String what;
			const int mode = rng.rand() % 4;
			if (mode != 0) {
				what = TestHtmlUIIncremental::random_edit(page, rng, false);
			}
			const bool resize = mode != 1;
			if (resize) {
				page.viewport = Vector2(WIDTHS[rng.rand() % 9], HEIGHTS[rng.rand() % 5]);
				MediaEnvironment env;
				env.viewport_size = page.viewport;
				page.engine.set_environment(env);
				what += vformat(" resize to %s", String(page.viewport));
			}
			const int before = page.incremental_count;
			page.update();
			if (mode == 1 && seed <= 2 && page.relaid_out) {
				resizes++;
				incremental_resizes += page.incremental_count - before;
			}
			const String diff = page.diff_from_scratch();
			if (!diff.is_empty()) {
				TestHtmlUIIncremental::dump_both(page);
			}
			REQUIRE_MESSAGE(diff.is_empty(), vformat("seed %d step %d (%s, incremental %d): %s", (int)seed, i, what, (int)page.layout_was_incremental, diff));
		}
	}
	CHECK_MESSAGE(resizes > 20, "few resizes were laid out");
	// (Only the resizes with nothing else edited, on the page this test writes, are counted: an edit of the root or a collapsed table is laid out in full.)
	CHECK_MESSAGE(incremental_resizes * 10 >= resizes * 6, vformat("only %d of %d layouts after a resize were incremental", incremental_resizes, resizes));
}

} // namespace TestHtmlUILayoutPerf
