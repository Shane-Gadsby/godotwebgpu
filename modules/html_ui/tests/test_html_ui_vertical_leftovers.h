/**************************************************************************/
/*  test_html_ui_vertical_leftovers.h                                     */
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
#include "core/os/os.h"
#include "core/string/print_string.h"
#include "tests/test_macros.h"

#include "modules/html_ui/layout/layout_tree.h"
#include "modules/html_ui/tests/test_html_ui_perf_incremental.h"
#include "modules/html_ui/view/html_element.h"
#include "modules/html_ui/view/html_view.h"

// What task 186 left (board task 253): incremental layout for pages with vertical boxes or ruby, and the vertical text details
// that followed. Every incremental check compares the retained box tree with one laid out from scratch.

namespace TestHtmlUIVerticalLeftovers {

using namespace HtmlUI;
using TestHtmlUIIncremental::IncPage;

static String paragraphs(int p_count, bool p_ruby) {
	String html = "<div id=\"doc\">";
	for (int i = 0; i < p_count; i++) {
		html += vformat("<p id=\"p%d\" class=\"%s\">paragraph %d of the vertical page with some latin words and ", i, i % 7 == 3 ? "tall" : "", i);
		html += String::utf8("日本語の縦書きの文章は右から左へ行が進みます。");
		if (p_ruby) {
			html += String::utf8("<ruby>漢字<rt>かんじ</rt></ruby>と<ruby>振<rt>ふ</rt>り<rt>り</rt></ruby>仮名");
		}
		html += "</p>";
	}
	return html + "</div>";
}

static const char *VCSS = R"(
#doc { writing-mode: vertical-rl; height: 300px; width: 760px; overflow: auto; }
#doc p { margin: 0 4px; }
.tall { font-size: 22px; }
)";

static const char *VCSS_ROOT = R"(
html { writing-mode: vertical-rl; }
p { margin: 0 4px; }
.tall { font-size: 22px; }
)";

TEST_CASE("[HtmlUI][Vertical][Incremental] 200 paragraphs of vertical text, one edit at a time are laid out incrementally") {
	for (int variant = 0; variant < 4; variant++) {
		const bool ruby = variant & 1;
		const bool root = variant & 2;
		IncPage page(paragraphs(200, ruby), root ? VCSS_ROOT : VCSS, Vector2(800, 600));
		CHECK(page.diff_from_scratch().is_empty());
#if defined(__linux__) && !defined(__ANDROID__)
		if (variant == 0 && OS::get_singleton()->get_environment("HTML_UI_PERF_PROFILE") == "vbench") {
			TestHtmlUIPerf::profile_fn([&](int p_iter) {
				NodeId t = page.dom.get(page.id(vformat("p%d", 60 + (p_iter % 5)).utf8().get_data())).first_child;
				page.dom.set_text(t, vformat("edited %d of the paragraph", p_iter));
				page.update();
			},
					OS::get_singleton()->get_environment("HTML_UI_PERF_PROFILE_OUT"));
			return;
		}
#endif
		LocalVector<double> times;
		int incremental = 0, relaid = 0;
		for (int i = 0; i < 24; i++) {
			const String id = vformat("p%d", 60 + (i % 5));
			NodeId n = page.id(id.utf8().get_data());
			NodeId t = page.dom.get(n).first_child;
			page.dom.set_text(t, vformat("edited %d of the paragraph, ", i) + String::utf8("日本語"));
			page.update();
			if (i >= 4) {
				times.push_back(page.t_layout);
				relaid += page.relaid_out ? 1 : 0;
				incremental += page.layout_was_incremental ? 1 : 0;
			}
			const String diff = page.diff_from_scratch();
			CHECK_MESSAGE(diff.is_empty(), vformat("variant %d edit %d: %s", variant, i, diff));
		}
		CHECK_MESSAGE(incremental == relaid, vformat("variant %d: %d of %d layouts were incremental", variant, incremental, relaid));
		print_line(vformat("vertical bench: ruby %d, root %d: %d boxes, layout median %.3f ms, incremental %d of %d", (int)ruby, (int)root, (int)page.tree.boxes.size(), TestHtmlUIPerf::Sample::median(times) / 1000.0, incremental, relaid));
	}
}

// ---- Incremental layout against a full one, on pages with vertical boxes and ruby.

static const char *FLOW_CSS[] = {
	// the page itself is vertical
	"html { writing-mode: vertical-rl; }",
	"html { writing-mode: vertical-lr; } .card { writing-mode: horizontal-tb; }",
	"html { writing-mode: sideways-lr; } .flex { writing-mode: horizontal-tb; }",
	// boxes inside a horizontal page
	".card { writing-mode: vertical-rl; } .flex { writing-mode: vertical-lr; } .item { writing-mode: sideways-rl; }",
	".ib { writing-mode: vertical-rl; } .big { writing-mode: vertical-lr; } .pad { writing-mode: sideways-lr; } .rel { writing-mode: vertical-rl; }",
	// nesting both ways
	"html { writing-mode: vertical-rl; } .card { writing-mode: horizontal-tb; } .item { writing-mode: vertical-lr; } .ib { writing-mode: horizontal-tb; }",
};

static const char *RUBY_HTML = "<div class=\"card\" id=\"rb1\"><ruby id=\"ru1\">base<rt>top</rt></ruby> and <ruby id=\"ru2\">more base text<rt>annotation text</rt><rt>second</rt></ruby> trailing words</div>"
							   "<div class=\"card flex\"><div class=\"item\"><ruby>x<rt>y</rt></ruby></div><div class=\"item\" id=\"rb2\">plain</div></div>";

static void run_random_flows(int p_css, const String &p_html, uint32_t p_seed, int p_edits, bool p_risky, int &r_laid_out, int &r_incremental) {
	// HTML_UI_VERT_ONLY=<seed>: only that run (a failure to look at).
	const String only = OS::get_singleton()->get_environment("HTML_UI_VERT_ONLY");
	if (!only.is_empty() && only.to_int() != (int)p_seed) {
		return;
	}
	IncPage page(p_html, FLOW_CSS[p_css]);
	RandomPCG rng(p_seed);
	const int edits = p_edits * TestHtmlUIIncremental::soak_factor();
	for (int i = 0; i < edits; i++) {
		const String what = TestHtmlUIIncremental::random_edit(page, rng, p_risky);
		page.update();
		const String diff = page.diff_from_scratch();
		if (!diff.is_empty()) {
			TestHtmlUIIncremental::dump_both(page);
		}
		REQUIRE_MESSAGE(diff.is_empty(), vformat("css %d seed %d edit %d (%s, incremental %d): %s", p_css, (int)p_seed, i, what, (int)page.layout_was_incremental, diff));
		r_laid_out += page.relaid_out ? 1 : 0;
	}
	r_incremental += page.incremental_count;
}

TEST_CASE("[HtmlUI][Vertical][Incremental] random edits on vertical pages equal a full layout") {
	int laid_out = 0, incremental = 0;
	uint32_t seed = 300;
	for (int css = 0; css < (int)(sizeof(FLOW_CSS) / sizeof(FLOW_CSS[0])); css++) {
		run_random_flows(css, TestHtmlUIIncremental::all_docs_html(true), seed++, 120, false, laid_out, incremental);
		run_random_flows(css, String(RUBY_HTML) + TestHtmlUIIncremental::all_docs_html(true), seed++, 120, false, laid_out, incremental);
	}
	print_line(vformat("vertical random edits: %d layouts, %d incremental", laid_out, incremental));
	CHECK_MESSAGE(incremental * 100 >= laid_out * 2, vformat("only %d of %d layouts were incremental", incremental, laid_out));
}

TEST_CASE("[HtmlUI][Vertical][Incremental] random edits, floats, tables and sticky boxes included") {
	int laid_out = 0, incremental = 0;
	uint32_t seed = 400;
	for (int css = 0; css < (int)(sizeof(FLOW_CSS) / sizeof(FLOW_CSS[0])); css++) {
		run_random_flows(css, String(RUBY_HTML) + TestHtmlUIIncremental::all_docs_html(false), seed++, 100, true, laid_out, incremental);
	}
}

TEST_CASE("[HtmlUI][Vertical] a horizontal box placed against a vertical page is as high as its text") {
	// It is measured twice before it is laid out, and each measurement turns what is inside it.
	for (const char *cls : { "card", "card grid" }) {
		IncPage page(vformat("<div class='%s'><div class='item' id='i' style='position:absolute;right:3px;bottom:3px'>abs</div></div>", cls), FLOW_CSS[1]);
		const Box &item = page.tree.boxes[page.tree.node_to_box[page.id("i")]];
		CHECK_MESSAGE(item.border_rect.size.y == doctest::Approx(25.0f), vformat("%s: %s", cls, String(item.border_rect)));
		CHECK_MESSAGE(item.border_rect.get_end().is_equal_approx(Vector2(795, 595)), vformat("%s: %s", cls, String(item.border_rect)));
	}
}

TEST_CASE("[HtmlUI][Vertical][Incremental] a vertical frame root inside a page, an absolutely positioned box in it, and a sibling edited") {
	// (The cases the random edits found: a box of another flow laid out again keeps the geometry below it turned into its own frame.)
	for (int css = 0; css < (int)(sizeof(FLOW_CSS) / sizeof(FLOW_CSS[0])); css++) {
		IncPage page(String("<div class='card' id='a'>one</div><div class='card' id='c'><div class='abs item' id='o'><div class='nowrap' id='n'>text <span class='abs' id='s'>x</span> more</div></div></div><div class='card' id='b'>two two</div>"), FLOW_CSS[css]);
		page.dom.set_attribute(page.id("b"), "style", "padding: 10px");
		page.update();
		CHECK_MESSAGE(page.diff_from_scratch().is_empty(), vformat("css %d: %s", css, page.diff_from_scratch()));
		page.dom.set_text(page.dom.get(page.id("a")).first_child, "changed text of a");
		page.update();
		CHECK_MESSAGE(page.diff_from_scratch().is_empty(), vformat("css %d, second edit: %s", css, page.diff_from_scratch()));
	}
}

static HtmlView *make_view(const String &p_html, const Size2 &p_size = Size2(800, 600)) {
	HtmlView *view = memnew(HtmlView);
	view->set_content_minimum_size(false);
	view->set_size(p_size);
	view->load_html_string(p_html);
	view->update_now();
	return view;
}

static Rect2 rect_of(HtmlView *p_view, const String &p_id) {
	Ref<HtmlElement> e = p_view->get_element_by_id(p_id);
	REQUIRE(e.is_valid());
	return e->get_bounding_rect();
}

static String style_of(HtmlView *p_view, const String &p_id, const String &p_prop) {
	Ref<HtmlElement> e = p_view->get_element_by_id(p_id);
	REQUIRE(e.is_valid());
	return e->get_computed_style(p_prop);
}

TEST_CASE("[HtmlUI][Ruby] ruby-overhang is inherited, and ruby-position takes over and under only, as Chrome") {
	HtmlView *view = make_view("<div id='a' style='ruby-overhang:none'><span id='b'>x</span></div><div id='c' style='ruby-position:under'><i id='d' style='ruby-position:alternate'>x</i><i id='e' style='ruby-position:inter-character'>x</i></div><div id='f' style='ruby-overhang:sideways'></div>");
	CHECK(style_of(view, "a", "ruby-overhang") == "none");
	CHECK(style_of(view, "b", "ruby-overhang") == "none");
	CHECK(style_of(view, "f", "ruby-overhang") == "auto");
	// alternate and inter-character are invalid in Chrome 159: the declaration is dropped and the inherited value stays
	CHECK(style_of(view, "d", "ruby-position") == "under");
	CHECK(style_of(view, "e", "ruby-position") == "under");
	memdelete(view);
}

TEST_CASE("[HtmlUI][Ruby] an annotation wider than its base reaches over the text beside the column, by half its font size at most") {
	const String text = String::utf8("あい<ruby id='r'>字<rt id='t'>ながいふりがな</rt></ruby>うえ");
	HtmlView *auto_view = make_view("<style>body{margin:0;font-size:20px;line-height:24px}rt{font-size:12px}</style><p id='p' style='margin:0'>" + text + "</p>");
	HtmlView *none_view = make_view("<style>body{margin:0;font-size:20px;line-height:24px;ruby-overhang:none}rt{font-size:12px}</style><p id='p' style='margin:0'>" + text + "</p>");
	const Rect2 ra = rect_of(auto_view, "r"), rn = rect_of(none_view, "r");
	const Rect2 ta = rect_of(auto_view, "t"), tn = rect_of(none_view, "t");
	CHECK(tn.size.x == doctest::Approx(rn.size.x)); // no overhang: the column is as wide as the annotation
	CHECK(ra.size.x == doctest::Approx(rn.size.x - 12.0f)); // 6 px each side: half the annotation's 12 px
	CHECK(ta.size.x == doctest::Approx(tn.size.x));
	CHECK(ta.position.x == doctest::Approx(ra.position.x - 6.0f)); // the annotation starts over the text before the column
	// the paragraph is that much shorter
	CHECK(rect_of(auto_view, "p").size.x == doctest::Approx(rect_of(none_view, "p").size.x)); // (a block takes the whole line: the line is the same)
	// a ruby with no text on one side overhangs on the other only
	HtmlView *edge = make_view("<style>body{margin:0;font-size:20px;line-height:24px}rt{font-size:12px}</style><p style='margin:0'><ruby id='r'>" + String::utf8("字<rt id='t'>ながいふりがな</rt></ruby>うえ") + "</p>");
	CHECK(rect_of(edge, "r").size.x == doctest::Approx(rect_of(edge, "t").size.x - 6.0f));
	CHECK(rect_of(edge, "t").position.x == doctest::Approx(rect_of(edge, "r").position.x));
	memdelete(auto_view);
	memdelete(none_view);
	memdelete(edge);
}

TEST_CASE("[HtmlUI][Vertical] vertical-align in vertical-lr: the over side is the right, as in vertical-rl") {
	const String body = String::utf8("日<span id='a' style='vertical-align:super'>上</span>本<span id='b' style='vertical-align:sub'>下</span>");
	HtmlView *lr = make_view("<style>body{margin:0;font-size:16px;line-height:24px}div{width:100px;height:100px}</style><div style='writing-mode:vertical-lr'>" + body + "</div>");
	HtmlView *rl = make_view("<style>body{margin:0;font-size:16px;line-height:24px}div{width:100px;height:100px}</style><div style='writing-mode:vertical-rl'>" + body + "</div>");
	// super is towards the right (over) and sub towards the left, in both
	CHECK(rect_of(lr, "a").position.x > rect_of(lr, "b").position.x);
	CHECK(rect_of(rl, "a").position.x > rect_of(rl, "b").position.x);
	memdelete(lr);
	memdelete(rl);
}

TEST_CASE("[HtmlUI][Vertical] percentage padding of a box of another flow is of its containing block's inline size") {
	// A vertical box in a horizontal one: 10% of the 300 px width, on all four sides. A horizontal box in a vertical one: 10% of its height.
	HtmlView *view = make_view("<style>body{margin:0}.o{position:absolute;width:300px;height:200px;line-height:18px}.v{writing-mode:vertical-rl;padding:10%}</style>"
							   "<div class='o' style='left:0;top:0'><div class='v' id='v'>x</div></div>"
							   "<div class='o' style='left:320px;top:0;writing-mode:vertical-lr'><div id='h' style='padding:10%'>x</div></div>");
	Ref<HtmlElement> v = view->get_element_by_id("v"), h = view->get_element_by_id("h");
	CHECK(v->get_computed_style("padding-left") == "30px"); // the used value: 10% of the 300 px width
	const Rect2 vr = rect_of(view, "v"), hr = rect_of(view, "h");
	CHECK(vr.size.x > 60.0f);
	CHECK(vr.size.x < 80.0f); // 2 * 30 + one line of text
	CHECK(vr.size.y > 60.0f);
	CHECK(hr.size.x > 40.0f); // 2 * 20 (10% of the 200 px height) + the text
	CHECK(hr.size.x < 80.0f);
	memdelete(view);
}

TEST_CASE("[HtmlUI][Vertical] scrollLeft counts from the right end in vertical-rl: zero at the start, negative towards the later lines") {
	const String kanji = String::utf8("日本語の縦書きの文章は右から左へ行が進みます。山川海空風花鳥月星光影人。");
	HtmlView *view = make_view("<style>body{margin:0}.c{position:absolute;left:0;top:0;width:100px;height:100px;overflow:auto;writing-mode:vertical-rl;font-size:16px;line-height:20px}</style>"
							   "<div class='c' id='d'>" +
			kanji + kanji + "<span id='late'>" + String::utf8("末") + "</span></div>");
	Ref<HtmlElement> d = view->get_element_by_id("d");
	CHECK(d->get_scroll_position().x == doctest::Approx(0.0f));
	const Vector2 size = d->get_scroll_size(), client = d->get_client_size();
	CHECK(size.x > client.x + 20.0f);
	const float far_edge = -(size.x - client.x);
	d->scroll_to(Vector2(-50.0f, 0.0f));
	view->update_now();
	CHECK(d->get_scroll_position().x == doctest::Approx(-50.0f));
	d->scroll_to(Vector2(-100000.0f, 0.0f));
	view->update_now();
	CHECK(d->get_scroll_position().x == doctest::Approx(far_edge));
	d->scroll_to(Vector2(40.0f, 0.0f)); // positive is past the start: clamped
	view->update_now();
	CHECK(d->get_scroll_position().x == doctest::Approx(0.0f));
	// an element out to the left is scrolled to
	view->get_element_by_id("late")->scroll_into_view();
	view->update_now();
	CHECK(d->get_scroll_position().x < -20.0f);
	const Rect2 late = rect_of(view, "late");
	CHECK(late.position.x >= -1.0f);
	CHECK(late.get_end().x <= 101.0f);
	memdelete(view);
}

TEST_CASE("[HtmlUI][Vertical] text-underline-offset and text-underline-position: values, inheritance, invalid values") {
	HtmlView *view = make_view("<div id='a' style='text-underline-offset:3px;text-underline-position:under right'><span id='b'>x</span></div>"
							   "<div id='c' style='text-underline-offset:20%;text-underline-position:from-font'></div>"
							   "<div id='d' style='text-underline-offset:red;text-underline-position:under from-font'></div>"
							   "<div id='e' style='text-underline-position:left right'></div><div id='f' style='text-underline-position:auto under'></div><div id='g' style='text-underline-position:left'></div>");
	CHECK(style_of(view, "a", "text-underline-offset") == "3px");
	CHECK(style_of(view, "a", "text-underline-position") == "under right");
	CHECK(style_of(view, "b", "text-underline-offset") == "3px"); // both are inherited
	CHECK(style_of(view, "b", "text-underline-position") == "under right");
	CHECK(style_of(view, "c", "text-underline-offset") == "20%");
	CHECK(style_of(view, "c", "text-underline-position") == "from-font");
	// invalid values are dropped
	CHECK(style_of(view, "d", "text-underline-offset") == "auto");
	CHECK(style_of(view, "d", "text-underline-position") == "auto");
	CHECK(style_of(view, "e", "text-underline-position") == "auto");
	CHECK(style_of(view, "f", "text-underline-position") == "auto");
	CHECK(style_of(view, "g", "text-underline-position") == "left");
	memdelete(view);
}

} // namespace TestHtmlUIVerticalLeftovers
