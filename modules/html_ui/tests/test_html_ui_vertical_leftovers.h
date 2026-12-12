/**************************************************************************/
/*  test_html_ui_vertical_leftovers.h                                             */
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

#pragma once

#include "core/math/random_pcg.h"
#include "core/os/os.h"
#include "core/string/print_string.h"
#include "tests/test_macros.h"

#include "modules/html_ui/layout/layout_tree.h"
#include "modules/html_ui/tests/test_html_ui_perf_incremental.h"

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

} // namespace TestHtmlUIVerticalLeftovers
