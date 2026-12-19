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
