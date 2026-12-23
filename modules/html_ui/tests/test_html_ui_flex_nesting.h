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

#include "modules/html_ui/tests/test_html_ui_perf_incremental.h"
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

// ---- Task 672: a stretched item with a percentage-height descendant, and grid items (the second layout of a level asked everything
// below it again: the card laid out at its stretched height gives its children a definite containing block height, which the measuring
// layout did not, so none of them answered from the first layout). Counts again, with the same linear bound.

static const char *NEST_CSS = ".card{padding:3px;border:1px solid #888} body{margin:0;font-size:14px}";

static String nest_t(int p_levels, const String &p_template, const String &p_leaf = "<span>leaf</span>") {
	String s = p_leaf;
	for (int i = 0; i < p_levels; i++) {
		s = p_template.replace("%S", s);
	}
	return s;
}

static int64_t count_nest(int p_levels, const String &p_template) {
	HtmlView *view = memnew(HtmlView);
	view->set_content_minimum_size(false);
	view->set_size(Size2(1200, 800));
	view->add_stylesheet_string(NEST_CSS);
	view->load_html_string("<!DOCTYPE html>" + nest_t(p_levels, p_template));
	view->update_now();
	const int64_t blocks = int64_t(view->get_update_stats()["blocks_laid_out_total"]);
	memdelete(view);
	return blocks;
}

struct NestCase {
	const char *name;
	const char *tmpl;
};

static const NestCase NEST_CASES[] = {
	{ "percentage child beside the next level", "<div style='display:flex'><div class='card'><div style='height:50%'>p</div>%S</div><div class='card'>b<br>c</div></div>" },
	{ "percentage height wrapper around the next level", "<div style='display:flex'><div class='card'><div><div style='height:100%'>%S</div></div></div><div class='card'>b<br>c</div></div>" },
	{ "percentage height on the stretched card itself", "<div style='display:flex'><div class='card' style='height:50%'>%S</div><div class='card'>b<br>c</div></div>" },
	{ "grid in grid", "<div style='display:grid;grid-template-columns:1fr 1fr'><div class='card'>%S</div><div class='card'>b<br>c</div></div>" },
	{ "grid in grid with a percentage child", "<div style='display:grid;grid-template-columns:1fr 1fr'><div class='card'><div style='height:50%'>p</div>%S</div><div class='card'>b<br>c</div></div>" },
	{ "grid in a block in a stretched flex item", "<div style='display:flex'><div class='card'><div style='display:grid;grid-template-columns:1fr 1fr'><div class='card'>%S</div><div class='card'>b<br>c</div></div></div><div class='card'>b<br>c</div></div>" },
	{ "column flex in a stretched flex item", "<div style='display:flex'><div class='card' style='display:flex;flex-direction:column'>%S<i>z</i></div><div class='card'>b<br>c</div></div>" },
};

TEST_CASE("[HtmlUI][Perf][Counts][FlexNesting] stretched flex items with a percentage height below them, and grid items: the block layouts grow with the depth") {
	for (const NestCase &c : NEST_CASES) {
		const int64_t at4 = count_nest(4, c.tmpl);
		const int64_t at8 = count_nest(8, c.tmpl);
		print_line(vformat("COUNTS %s: 4 levels %d, 8 levels %d block layouts", c.name, at4, at8));
		// Linear: each level adds a constant (6 to 9 block layouts). Doubling per level gave 108 and 1,788 for the first of these.
		CHECK_MESSAGE(at8 <= 12 * 8, c.name, ": 8 levels laid out ", at8, " blocks, more than a linear bound of 96");
		CHECK_MESSAGE(at8 <= 3 * at4, c.name, ": 8 levels laid out ", at8, " blocks against ", at4, " at 4: it grows faster than the depth");
	}
}

TEST_CASE("[HtmlUI][FlexNesting] a layout from scratch that answers a box laid out twice from its first layout equals one that does not") {
	using TestHtmlUIIncremental::IncPage;
	// Pages whose second layout of an item differs from the first only by the height it is stretched to, with what below it reading that
	// height or not: percentages, positioned boxes, floats, tables, multicol, aspect-ratio, buttons, overflow, margins that collapse.
	const char *pages[] = {
		"<div style='display:flex'><div class='card'><div style='height:50%;background:red'>p</div>%S</div><div class='card tall'>b<br>c</div></div>",
		"<div style='display:flex'><div class='card'><div><div style='height:100%'>%S</div></div></div><div class='card tall'>b<br>c</div></div>",
		"<div style='display:flex'><div class='card'><div style='position:absolute;bottom:0;right:0;height:20%'>abs</div>%S</div><div class='card tall'>b<br>c</div></div>",
		"<div style='display:flex'><div class='card' style='position:relative;top:3px'>%S</div><div class='card tall'>b<br>c</div></div>",
		"<div style='display:flex;height:200px'><div class='card' style='overflow:auto'>%S</div><div class='card tall'>b<br>c<br>d<br>e<br>f<br>g<br>h<br>i<br>j</div></div>",
		"<div style='display:flex'><div class='card' style='margin-bottom:17px'><p style='margin:10px 0'>%S</p></div><div class='card tall' style='margin-top:9px'>b<br>c</div></div>",
		"<div style='display:flex'><div class='card' style='min-height:150px;max-height:200px'>%S</div><div class='card tall' style='max-height:40px'>b<br>c</div></div>",
		"<div style='display:flex'><div class='card' style='display:flex;flex-direction:column;justify-content:space-between'>%S<i>z</i></div><div class='card tall'>b<br>c</div></div>",
		"<div style='display:flex'><div class='card'><div style='display:grid;grid-template-columns:1fr 1fr'><div>%S</div><div>g</div></div></div><div class='card tall'>b<br>c</div></div>",
		"<div style='display:flex'><div class='card'><table><tr><td>%S</td><td>t</td></tr></table></div><div class='card tall'>b<br>c</div></div>",
		"<div style='display:flex'><div class='card'><button style='height:100%'>x</button>%S</div><div class='card tall'>b<br>c</div></div>",
		"<div style='display:flex'><div class='card'><span style='display:inline-block;height:50%;width:20px;background:blue'>i</span>%S</div><div class='card tall'>b<br>c</div></div>",
		"<div style='display:flex'><div class='card'><div style='float:left;width:30px;height:60px'>f</div>%S</div><div class='card tall'>b<br>c</div></div>",
		"<div style='display:flex'><div class='card' style='columns:2'>%S<br>more<br>more<br>more</div><div class='card tall'>b<br>c</div></div>",
		"<div style='display:flex'><div class='card'><div style='aspect-ratio:2/1;width:50%'>a</div>%S</div><div class='card tall'>b<br>c</div></div>",
		"<div style='display:flex;gap:7px'><div class='card' style='flex:1'>%S</div><div class='card tall' style='flex:2'>b<br>c</div></div>",
		"<div style='display:flex;align-items:center'><div class='card'><div style='height:30%'>p</div>%S</div><div class='card tall'>b<br>c</div></div>",
		"<div style='display:grid;grid-template-columns:1fr 1fr'><div class='card'><div style='height:50%'>p</div>%S</div><div class='card tall'>b<br>c</div></div>",
		"<div style='display:grid;grid-template-rows:60px auto'><div class='card' style='height:50%'>%S</div><div class='card tall'>b<br>c</div></div>",
		"<div style='display:grid;grid-template-columns:1fr 1fr'><div class='card' style='position:relative'><div style='position:absolute;bottom:0;height:20%'>a</div>%S</div><div class='card tall'>b<br>c</div></div>",
	};
	const String css = ".card{padding:3px;border:1px solid #888} .tall{} body{margin:0;font-size:14px}";
	int memo_pages = 0;
	for (const char *page_template : pages) {
		const String html = nest_t(3, page_template);
		IncPage page(html, css, Vector2(900, 700));
		for (const bool quirks : { false, true }) {
			page.dom.set_compat_mode(quirks ? Dom::COMPAT_QUIRKS : Dom::COMPAT_NO_QUIRKS);
			LayoutTree with, without;
			without.pass_memo_enabled = false;
			LayoutEngine engine_with, engine_without;
			engine_with.layout(page.dom, page.result, page.viewport, with);
			engine_without.layout(page.dom, page.result, page.viewport, without);
			String d = TestHtmlUIPerf::compare_trees(with, without);
			if (d.is_empty()) {
				d = IncPage::more_differences(with, without);
			}
			CHECK_MESSAGE(d.is_empty(), vformat("%s (quirks %s): %s", page_template, quirks ? "yes" : "no", d));
			memo_pages += with.blocks_laid_out < without.blocks_laid_out ? 1 : 0;
		}
	}
	// The control must differ in work, or this compares a layout with itself.
	CHECK_MESSAGE(memo_pages > 0, "no page laid out fewer blocks with the memo: the control is the same layout");
}

} // namespace TestHtmlUIFlexNesting
