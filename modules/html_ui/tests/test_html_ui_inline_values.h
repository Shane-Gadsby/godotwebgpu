/**************************************************************************/
/*  test_html_ui_inline_values.h                                          */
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

#include "modules/html_ui/tests/test_html_ui_perf_incremental.h"

// StyleEngine::patch_inline(): values a script writes into an element's inline style go straight into the style it has, with no cascade.
// Every write here is followed by a whole restyle of the same page, which must find nothing to change. Layout, which gives the boxes it
// rebuilds the ids they had, is compared with one from scratch.

namespace TestHtmlUIInlineValues {

using namespace HtmlUI;
using TestHtmlUIIncremental::IncPage;

static LocalVector<ComputedStyle> styles_of(const IncPage &p_page) {
	LocalVector<ComputedStyle> out;
	for (uint32_t i = 0; i < p_page.dom.size(); i++) {
		const bool has = p_page.dom.is_alive(i) && p_page.dom.get(i).type == NODE_ELEMENT && p_page.dom.get(i).style_index >= 0;
		out.push_back(has ? p_page.result.styles[p_page.dom.get(i).style_index] : ComputedStyle());
	}
	return out;
}

// Styles the page whole and says which element's style that changed.
static String diff_from_cascade(IncPage &p_page) {
	const LocalVector<ComputedStyle> live = styles_of(p_page);
	p_page.engine.update(p_page.dom, p_page.result, true);
	p_page.tree.sync_styles(p_page.dom, p_page.result);
	const LocalVector<ComputedStyle> whole = styles_of(p_page);
	for (uint32_t i = 0; i < live.size(); i++) {
		const uint8_t d = css_diff_styles(live[i], whole[i]);
		if (d) {
			return vformat("node %d (%s): diff %d", i, p_page.dom.get(i).id, d);
		}
	}
	return String();
}

static uint64_t patches(const IncPage &p_page) {
	return p_page.engine.get_patched_element_count();
}

static void write(IncPage &p_page, const char *p_id, const char *p_property, const char *p_value) {
	p_page.engine.set_inline_property(p_page.dom, p_page.id(p_id), StringName(p_property), p_value);
}

TEST_CASE("[HtmlUI][InlineValues] a plain value goes into the style without a cascade") {
	const char *writes[][3] = {
		{ "width", "40px", "55px" }, { "height", "10px", "20%" }, { "left", "1px", "7.5px" }, { "margin-left", "2px", "-3px" },
		{ "padding-top", "2px", "5px" }, { "flex-grow", "1", "0.25" }, { "opacity", "0.5", "0.75" }, { "min-width", "3px", "9px" },
		{ "transform", "translate(1px, 2px)", "translate(4px, 5px) rotate(10deg)" }
	};
	for (const auto &w : writes) {
		IncPage page("<div class='flex'><div class='item' id='t'>a<b>c</b></div><div class='item'>b</div></div>", "");
		write(page, "t", w[0], w[1]);
		page.update();
		const uint64_t before = patches(page);
		write(page, "t", w[0], w[2]);
		page.update();
		CHECK_MESSAGE(patches(page) == before + 1, String(w[0]));
		if (String(w[0]) != "transform") { // (paint only, however it is written: the ink of the boxes above waits for the next layout)
			const String layout = page.diff_from_scratch();
			CHECK_MESSAGE(layout.is_empty(), String(w[0]), ": ", layout);
		}
		const String style = diff_from_cascade(page);
		CHECK_MESSAGE(style.is_empty(), String(w[0]), ": ", style);
	}
}

TEST_CASE("[HtmlUI][InlineValues] what only the cascade can answer goes through it") {
	struct Case {
		const char *css;
		const char *style;
		const char *property;
		const char *value;
	};
	const Case cases[] = {
		{ "#t { width: 33px !important; }", "width:10px", "width", "50px" },
		{ "#t { margin: 4px !important; }", "margin-left:10px", "margin-left", "50px" },
		{ "#t { inline-size: 33px !important; }", "width:10px", "width", "50px" },
		{ "#t[style*='50px'] { color: red; }", "width:10px", "width", "50px" },
		{ "#t:not([style*='50px']) { color: red; }", "width:10px", "width", "50px" },
		{ "#t[style*='50px'] + p { color: red; }", "width:10px", "width", "50px" },
		{ "body:has([style*='50px']) { color: red; }", "width:10px", "width", "50px" },
		{ "#t b { display: block; width: inherit; }", "width:10px", "width", "50px" },
		{ "#t { transition: width 1s; }", "width:10px", "width", "50px" },
		{ "", "width:10px !important", "width", "50px" },
		{ "", "width:10px !important; inline-size:20px", "width", "50px" },
		{ "", "width:10px", "width", "5em" },
		{ "", "width:10px", "width", "calc(50% - 3px)" },
		{ "", "width:10px", "inline-size", "50px" },
		{ "", "width:10px", "width", "" },
		{ "", "margin:10px", "margin-left", "50px" },
		{ "", "transform:none", "transform", "translate(1px, 1px)" },
		{ "", "opacity:0.5", "opacity", "1" },
	};
	for (const Case &c : cases) {
		IncPage page("<div style='" + String(c.style) + "' id='t'>a<b>c</b></div><p>after</p>", c.css);
		write(page, "t", c.property, c.value);
		// Compared with a page that had the attribute from the start: a whole restyle of this one would start the same transitions.
		page.update();
		if (!String(c.css).contains("transition")) {
			const String d = diff_from_cascade(page);
			CHECK_MESSAGE(d.is_empty(), String(c.css), " ", c.style, " ", c.property, ": ", c.value, " -> ", d);
		} else {
			CHECK(patches(page) == 0);
		}
	}
}

TEST_CASE("[HtmlUI][InlineValues] another change in the same frame is not lost") {
	const char *css = ".on { color: red; width: 70px !important; } .on b { color: blue; }";
	for (int order = 0; order < 2; order++) {
		IncPage page("<div style='width:10px' id='t'>a<b>c</b></div><p>after</p>", css);
		write(page, "t", "width", "20px");
		page.update();
		if (order == 0) {
			write(page, "t", "width", "30px");
		}
		page.dom.set_attribute(page.id("t"), "class", "on");
		if (order == 1) {
			write(page, "t", "width", "30px");
		}
		page.update();
		const String d = diff_from_cascade(page);
		CHECK_MESSAGE(d.is_empty(), order, ": ", d);
		// The important rule still matches: an inline value loses to it.
		write(page, "t", "width", "40px");
		page.update();
		const String d2 = diff_from_cascade(page);
		CHECK_MESSAGE(d2.is_empty(), order, ": ", d2);
	}
}

TEST_CASE("[HtmlUI][InlineValues] elements that share a style do not share what is written into one of them") {
	IncPage page("<p class='item' id='a'>a</p><p class='item' id='b'>b</p><p class='item' id='c'>c</p>", "");
	for (const char *id : { "a", "b", "c" }) {
		write(page, id, "width", "20px");
	}
	page.update();
	write(page, "b", "width", "60px");
	page.update();
	CHECK(page.result.styles[page.dom.get(page.id("a")).style_index].width.px == 20.0f);
	CHECK(page.result.styles[page.dom.get(page.id("b")).style_index].width.px == 60.0f);
	CHECK(page.result.styles[page.dom.get(page.id("c")).style_index].width.px == 20.0f);
}

TEST_CASE("[HtmlUI][InlineValues] any writes in any order are the page styled and laid out whole") {
	const char *ids[] = { "o", "t", "u", "v", "w" };
	const char *values[][2] = {
		{ "width", "40px" },
		{ "width", "75px" },
		{ "width", "50%" },
		{ "width", "3em" },
		{ "width", "" },
		{ "width", "90px !important" },
		{ "inline-size", "33px" },
		{ "height", "20px" },
		{ "height", "35px" },
		{ "height", "" },
		{ "left", "4px" },
		{ "left", "9px" },
		{ "inset", "2px" },
		{ "top", "3px" },
		{ "margin-left", "6px" },
		{ "margin", "1px" },
		{ "margin-left", "auto" },
		{ "padding-top", "4px" },
		{ "padding", "2px" },
		{ "flex-grow", "1" },
		{ "flex-grow", "0.3" },
		{ "flex", "1 1 0px" },
		{ "opacity", "0.4" },
		{ "opacity", "1" },
		{ "display", "none" },
		{ "display", "" },
		{ "position", "absolute" },
		{ "position", "" },
		{ "min-width", "30px" },
		{ "max-width", "60px" },
		{ "color", "red" },
	};
	const String body = "<div class='flex' id='o'><div class='item' id='t'>one <b id='u'>two</b></div><div class='grow' id='v'>three</div></div><div class='rel'><div class='abs' id='w'>four</div></div><p>after</p>";
	RandomPCG rng(203);
	uint64_t patched = 0;
	uint32_t reused = 0;
	for (int seed = 0; seed < 12; seed++) {
		IncPage page(body, "#v { height: 12px !important; } .hot { width: 44px !important; opacity: 0.9; }");
		for (int step = 0; step < 40; step++) {
			String log;
			const int writes = 1 + rng.rand() % 3;
			for (int i = 0; i < writes; i++) {
				const char *id = ids[rng.rand() % std_size(ids)];
				if (rng.rand() % 8 == 0) {
					const bool on = rng.rand() % 2;
					page.dom.set_attribute(page.id(id), "class", on ? "item hot" : "item");
					log += vformat("%s.class=%s ", id, on ? "item hot" : "item");
					continue;
				}
				const char *const *v = values[rng.rand() % std_size(values)];
				write(page, id, v[0], v[1]);
				log += vformat("%s.%s=%s ", id, v[0], v[1]);
			}
			page.update();
			const String layout = page.diff_from_scratch();
			REQUIRE_MESSAGE(layout.is_empty(), seed, "/", step, " ", log, ": ", layout);
			if (step % 4 == 3) {
				const String style = diff_from_cascade(page);
				REQUIRE_MESSAGE(style.is_empty(), seed, "/", step, " ", log, ": ", style);
			}
		}
		patched += patches(page);
		reused += page.tree.reused_boxes;
	}
	CHECK_MESSAGE(patched > 30, patched);
	CHECK_MESSAGE(reused > 30, reused);
}

TEST_CASE("[HtmlUI][InlineValues] a number written where the last one was leaves the attribute and the style a whole write leaves") {
	const char *props[] = { "width", "left", "padding-top", "opacity", "flex-grow", "z-index", "color", "margin-left", "Width", "transform", "padding", "--w" };
	const char *values[] = { "0", "1", "5", "40px", "12.5px", "100%", "57%", "057%", "1e2px", "0.333333333333px", "0.3333333333334px", "-3px", "+4px", " 7px ", "7px !important", "3em", "10PX", "10px 2px", "calc(1px + 2px)", "red", "", "1.50px", "1.5px", "99999999999999999999999999999999999999999px", "1%x", "0px" };
	RandomPCG rng(406);
	int in_place = 0;
	for (const char *attribute : { "", "width:10px", "left: 1px; width: 10%;", "width:10px; width:20px", "width:10px !important; left:2px", "color:red;opacity:.5" }) {
		const String body = vformat("<div class='rel'><div class='abs' id='t' style='%s'>a</div></div>", attribute);
		IncPage live(body, ""), whole(body, "");
		int wrong = 0;
		for (int k = 0; k < 400 && !wrong; k++) {
			static const char *prop = props[0];
			if (rng.rand() % 3 == 0) {
				prop = props[rng.rand() % std::size(props)]; // (runs of writes to one property: a script's usual day)
			}
			const char *value = values[rng.rand() % std::size(values)];
			const bool a = live.engine.set_inline_property(live.dom, live.id("t"), StringName(prop), value);
			StyleEngine fresh; // holds nothing of the attribute, so it parses and checks all of it
			const bool b = fresh.set_inline_property(whole.dom, whole.id("t"), StringName(prop), value);
			const String *at = live.dom.get_attribute(live.id("t"), "style"), *bt = whole.dom.get_attribute(whole.id("t"), "style");
			const String as = at ? *at : String("-"), bs = bt ? *bt : String("-");
			wrong += a != b || as != bs;
			CHECK_MESSAGE(a == b, prop, ": '", value, "'");
			CHECK_MESSAGE(as == bs, prop, ": '", value, "'\n  live  ", as, "\n  whole ", bs);
			if (rng.rand() % 4) {
				const uint64_t before = patches(live);
				live.update();
				in_place += patches(live) > before ? 1 : 0;
				const String style = diff_from_cascade(live);
				wrong += style.is_empty() ? 0 : 1;
				CHECK_MESSAGE(style.is_empty(), prop, ": '", value, "' ", style);
			}
		}
	}
	CHECK_MESSAGE(in_place > 100, in_place);
}

TEST_CASE("[HtmlUI][InlineValues] a bar that gets another width is the page laid out whole, with nothing laid out") {
	struct Case {
		const char *body; // #t is the bar
		bool patched; // the width has to go in place (false: it may not, something around it or in it can tell)
	};
	const Case cases[] = {
		{ "<div class='rel'><div style='position:absolute;left:4px;top:4px;width:200px;height:20px;border:1px solid'><div id='t' style='height:100%;overflow:hidden;white-space:nowrap;padding-left:7px'><span id='x'>HP 100</span></div></div></div>", true },
		{ "<div style='width:200px;overflow:hidden'><div id='t' style='height:10px'></div></div><p>after</p>", true },
		{ "<div style='width:200px'><div id='t' style='height:10px'></div></div><p>after</p>", true },
		{ "<div><div><div id='t' style='height:10px;min-width:20px;max-width:60%'></div></div></div><p>after</p>", true },
		{ "<div style='width:200px'><div id='t' style='box-sizing:border-box;padding:3px;border:2px solid;height:20px'></div><p>under</p></div>", true },
		{ "<div class='rel' style='height:40px'><div id='t' style='position:absolute;left:10px;top:3px;height:8px'></div></div>", true },
		{ "<div style='width:100px;height:30px;overflow:auto'><div id='t' style='height:10px;margin-left:5%'></div></div><p>after</p>", true },
		{ "<div style='width:200px'><div id='t' style='white-space:nowrap;padding:2px'>HP 100</div></div>", true },
		{ "<div style='width:200px'><div id='t'>HP 100 and more words to wrap</div></div><p>after</p>", false },
		{ "<div style='width:200px'><div id='t' style='white-space:nowrap;text-align:right'>HP 100</div></div>", false },
		{ "<div style='width:200px'><div id='t' style='white-space:nowrap;overflow:hidden;text-overflow:ellipsis'>HP 100</div></div>", false },
		{ "<div style='width:200px'><div id='t' style='white-space:nowrap'><span style='padding-left:10%'>HP 100</span></div></div>", false },
		{ "<div style='width:200px'><div id='t' style='white-space:nowrap'>a <b>b</b></div></div>", false },
		{ "<div style='float:left;border:1px solid'><div id='t' style='height:10px'></div></div><p>after</p>", false },
		{ "<div style='position:absolute;border:1px solid'><div id='t' style='height:10px'></div></div>", false },
		{ "<div class='flex'><div style='border:1px solid'><div id='t' style='height:10px'></div></div><div class='grow'>b</div></div>", false },
		{ "<div class='flex'><div id='t' style='height:10px'></div><div class='grow'>b</div></div>", false },
		{ "<div class='flex'><div style='width:100px'><div id='t' style='height:10px'></div></div><div class='grow'>b</div></div>", false },
		{ "<div class='grid'><div><div id='t' style='height:10px'></div></div><div>b</div></div>", false },
		{ "<span style='display:inline-block;border:1px solid'><div id='t' style='height:10px'></div></span> after", false },
		{ "<table><tr><td><div id='t' style='height:10px'></div></td><td>b</td></tr></table>", false },
		{ "<div style='width:200px'><div id='t' style='height:10px;margin:0 auto'></div></div>", false },
		{ "<div style='width:200px;direction:rtl'><div id='t' style='height:10px'></div></div>", false },
		{ "<div style='width:200px'><div id='t' style='aspect-ratio:4'></div></div><p>after</p>", false },
		{ "<div style='width:200px'><div id='t' style='height:20px'><p>a</p></div></div>", false },
		{ "<div style='width:200px'><div id='t' class='rel' style='height:20px'><div class='abs' style='right:0'>a</div></div></div>", false },
		{ "<div style='width:200px'><div style='float:left;width:50px;height:30px'></div><div id='t' style='height:10px;overflow:hidden'></div></div>", false },
		{ "<div style='width:200px;overflow:hidden'><div style='float:left;width:50px;height:30px'></div><div id='t' style='height:10px;overflow:hidden'></div></div>", false },
		{ "<div style='width:200px'><div id='t' style='height:10px;float:left'></div>text</div>", false },
		{ "<div style='columns:2'><div id='t' style='height:10px'></div><p>b</p></div>", false },
		{ "<div style='width:min-content'><div id='t' style='height:10px'></div></div><p>after</p>", false },
		{ "<div style='writing-mode:vertical-rl'><div id='t' style='height:10px'></div></div>", false },
	};
	const char *widths[] = { "10px", "57%", "0%", "100%", "33.3%", "250px", "150%", "0.7px", "41%" };
	RandomPCG rng(17);
	for (const Case &c : cases) {
		IncPage page(c.body, "");
		write(page, "t", "width", "50%");
		page.update();
		const uint32_t before = page.tree.width_patches;
		int writes = 0;
		String last;
		for (int k = 0; k < 40; k++) {
			const char *width = widths[rng.rand() % std::size(widths)];
			writes += last == width ? 0 : 1;
			last = width;
			write(page, "t", "width", width);
			const NodeId x = page.id("x");
			if (k % 3 == 0 && x != INVALID_NODE) {
				page.dom.set_text(page.dom.get(x).first_child, vformat("HP %d", k * 7));
			}
			bool alone = true;
			if (k % 7 == 3) {
				write(page, "t", "height", k % 2 ? "12px" : "9px"); // more than the width in one frame
				alone = false;
				writes--;
			}
			page.update();
			const String d = page.diff_from_scratch();
			CHECK_MESSAGE(d.is_empty(), c.body, " step ", k, " width ", width, alone ? "" : " and height", "\n", d);
			if (!d.is_empty()) {
				break;
			}
		}
		if (c.patched) {
			CHECK_MESSAGE((int)(page.tree.width_patches - before) >= writes - 6, c.body, ": ", (int)(page.tree.width_patches - before), " of ", writes);
		} else {
			CHECK_MESSAGE(page.tree.width_patches == before, c.body, ": ", (int)(page.tree.width_patches - before));
		}
	}
}

TEST_CASE("[HtmlUI][InlineValues] items of a row that grow in another way are the page laid out whole, with nothing laid out") {
	struct Case {
		const char *row; // the style of the row
		const char *thumb; // what is between the two items that grow (#t and #u)
		const char *item; // the style of both
		bool patched; // the row has to be shared out in place (false: it may not)
	};
	const char *plain = "flex:1 1 0%;min-width:0;height:100%;";
	const Case cases[] = {
		{ "width:201.3px;height:20px", "<div style='flex:none;width:16px;height:16px'></div>", plain, true },
		{ "width:200px;height:20px;padding:3px 7px;border:2px solid", "<div style='flex:none;width:16.7px;height:16px;margin:0 -3px 0 5px;border:1px solid'></div>", plain, true },
		{ "height:20px", "<div style='flex:none'>a <b>thumb</b></div>", plain, true },
		{ "height:20px;overflow:hidden", "", plain, true },
		{ "width:200px;height:20px", "<div style='flex:3 1 0px;min-width:0'></div>", plain, true },
		{ "width:200px", "<div style='flex:none;width:16px;height:16px;position:relative;left:3px'></div>", plain, false },
		{ "width:200px;gap:4px", "<div style='flex:none;width:16px;height:16px'></div>", plain, false },
		{ "width:200px;justify-content:center", "<div style='flex:none;width:16px;height:16px'></div>", plain, false },
		{ "width:200px;direction:rtl", "<div style='flex:none;width:16px;height:16px'></div>", plain, false },
		{ "width:200px;flex-direction:row-reverse", "<div style='flex:none;width:16px;height:16px'></div>", plain, false },
		{ "width:200px;height:90px;flex-direction:column", "<div style='flex:none;width:16px;height:16px'></div>", plain, false },
		{ "width:200px;flex-wrap:wrap", "<div style='flex:none;width:16px;height:16px'></div>", plain, false },
		{ "width:20px", "<div style='flex:none;width:36px;height:16px'></div>", plain, false },
		{ "width:200px", "<div style='flex:none;width:16px;height:16px;margin:0 auto'></div>", plain, false },
		{ "width:200px", "<div style='flex:none;width:16px;height:16px;order:2'></div>", plain, false },
		{ "width:200px;position:relative", "<div style='position:absolute;right:0;width:5px;height:5px'></div>", plain, false },
		{ "width:200px", "<div style='flex:none;width:16px;height:16px'></div>", "flex:1 1 10px;min-width:0;height:9px;", false },
		{ "width:200px", "<div style='flex:none;width:16px;height:16px'></div>", "flex:1 1 0%;min-width:30px;height:9px;", false },
		{ "width:200px", "<div style='flex:none;width:16px;height:16px'></div>", "flex:1 1 0%;min-width:0;max-width:60px;height:9px;", false },
		{ "width:200px", "<div style='flex:none;width:16px;height:16px'></div>", "flex:1 1 0%;min-width:0;padding:2px;", false },
		{ "width:200px", "<div style='flex:none;width:16px;height:16px'></div>", "flex:1 1 0%;min-width:0;aspect-ratio:4;", false },
	};
	const char *grows[] = { "0", "0.25", "0.3333", "0.5", "0.77", "1", "2.5", "0.001" };
	RandomPCG rng(23);
	for (const Case &c : cases) {
		const String body = vformat("<p>before</p><div id='o'><div id='r' style='display:flex;%s'><div id='t' style='%s'></div>%s<div id='u' style='%s'></div></div></div><p id='x'>after</p>", c.row, c.item, c.thumb, c.item);
		IncPage page(body.utf8().get_data(), "");
		write(page, "t", "flex-grow", "0.5");
		page.update();
		const uint32_t before = page.tree.grow_patches;
		int alone = 0;
		String was_t, was_u;
		for (int k = 0; k < 60; k++) {
			const char *t = grows[rng.rand() % std::size(grows)], *u = grows[rng.rand() % std::size(grows)];
			write(page, "t", "flex-grow", t);
			if (k % 4 != 1) {
				write(page, "u", "flex-grow", u);
			}
			const bool changed = was_t != t || (k % 4 != 1 && was_u != u);
			was_t = t;
			was_u = k % 4 != 1 ? String(u) : was_u;
			bool other = true;
			switch (k % 12) {
				case 3:
					write(page, "o", "width", k % 24 == 3 ? "150px" : "330px"); // the row is laid out again for another width
					break;
				case 5:
					write(page, "t", "height", k % 24 == 5 ? "7px" : "100%"); // more than the factor
					break;
				case 7:
					write(page, "r", "margin-left", k % 24 == 7 ? "9px" : "0px");
					break;
				case 9:
					page.dom.set_text(page.dom.get(page.id("x")).first_child, vformat("after %d", k * 1111)); // beside it
					break;
				default:
					other = false;
			}
			alone += changed && !other ? 1 : 0;
			page.update();
			const String d = page.diff_from_scratch();
			CHECK_MESSAGE(d.is_empty(), body, " step ", k, " ", t, " ", u, "\n", d);
			if (!d.is_empty()) {
				break;
			}
		}
		const int done = (int)(page.tree.grow_patches - before);
		if (c.patched) {
			CHECK_MESSAGE(done >= alone, body, ": ", done, " of ", alone);
		} else {
			CHECK_MESSAGE(done == 0, body, ": ", done);
		}
	}
}

TEST_CASE("[HtmlUI][InlineValues] an absolutely positioned box laid out alone is the page laid out whole") {
	// Where the box sits: in the page, in a positioned box, below a box that is not its containing block, in a scroller, in a clip, in a
	// flex container, with a fixed box or another positioned box inside.
	const char *bodies[] = {
		"<div id='t' class='p'>one <i id='u' class='p'>two</i></div><p>after</p>",
		"<div class='rel' style='left:3.3px;height:90px'><div id='t' class='p'>one <i id='u' class='p'>two</i></div></div><p>after</p>",
		"<div class='rel' style='height:90px'><div style='margin:7px'><div id='t' class='p'>one <i id='u' class='p'>two</i></div></div></div>",
		"<div style='overflow:hidden;height:40px'><div id='t' class='p'>one <i id='u' class='p'>two</i></div></div>",
		"<div class='rel' style='overflow:auto;width:150px;height:60px'><div id='t' class='p'>one <i id='u' class='p'>two</i></div><p>in</p></div>",
		"<div class='rel flex' style='height:80px'><div class='item'>a</div><div id='t' class='p'>one <i id='u' class='p'>two</i></div></div>",
		"<div class='rel' style='height:80px'><div id='t' class='p'>one <i id='u' style='position:fixed;left:5px;top:5px'>two</i></div></div>",
		"<div class='rel' style='transform:translate(4px,2px);height:80px'><div id='t' class='p'>one <i id='u' class='p'>two</i></div></div>",
	};
	const char *values[][2] = {
		{ "left", "4px" },
		{ "left", "30%" },
		{ "left", "auto" },
		{ "right", "12px" },
		{ "right", "auto" },
		{ "top", "9px" },
		{ "top", "auto" },
		{ "bottom", "3px" },
		{ "bottom", "auto" },
		{ "width", "80px" },
		{ "width", "40%" },
		{ "width", "auto" },
		{ "width", "max-content" },
		{ "height", "25px" },
		{ "height", "400px" },
		{ "height", "auto" },
		{ "margin-left", "5px" },
		{ "margin", "auto" },
		{ "padding-top", "6px" },
		{ "overflow", "hidden" },
		{ "overflow", "auto" },
		{ "overflow", "visible" },
		{ "display", "flex" },
		{ "display", "block" },
		{ "font-size", "20px" },
		{ "font-size", "11px" },
		{ "position", "static" },
		{ "position", "absolute" },
	};
	const char *texts[] = { "HP 100", "a much longer text that needs room", "", "x" };
	RandomPCG rng(406);
	for (const char *body : bodies) {
		IncPage page(body, ".p { position: absolute; left: 20px; top: 10px; }");
		for (int step = 0; step < 60; step++) {
			String log;
			if (step % 6 == 5) { // placed by its insets again, so the steps after this one have it laid out alone
				for (const char *const *v : { values[0], values[5], values[9], values[27] }) {
					write(page, "t", v[0], v[1]);
				}
				log += "t placed ";
			}
			const int writes = 1 + rng.rand() % 2;
			for (int i = 0; i < writes; i++) {
				const char *id = rng.rand() % 3 ? "t" : "u";
				if (rng.rand() % 3 == 0) {
					const char *text = texts[rng.rand() % std_size(texts)];
					page.dom.set_text(page.dom.get(page.id(id)).first_child, text);
					log += vformat("%s.text=%s ", id, text);
				} else {
					const char *const *v = values[rng.rand() % std_size(values)];
					write(page, id, v[0], v[1]);
					log += vformat("%s.%s=%s ", id, v[0], v[1]);
				}
			}
			page.update();
			const String d = page.diff_from_scratch();
			REQUIRE_MESSAGE(d.is_empty(), String(body), " ", step, " ", log, ": ", d);
		}
		// Laid out with the page: a box with a fixed one inside (placed against the page), and one in a clip that is not its containing block.
		if (!String(body).contains("fixed") && !String(body).contains("<div style='overflow")) {
			CHECK_MESSAGE(page.tree.positioned_regions > 5, String(body), ": ", page.tree.positioned_regions);
		}
	}
}

} // namespace TestHtmlUIInlineValues
