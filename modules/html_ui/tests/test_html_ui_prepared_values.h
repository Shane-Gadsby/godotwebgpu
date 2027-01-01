/**************************************************************************/
/*  test_html_ui_prepared_values.h                                        */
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

#include "modules/html_ui/dom/html_parser.h"
#include "modules/html_ui/style/css_values.h"
#include "modules/html_ui/style/style_engine.h"
#include "modules/html_ui/tests/test_html_ui_invalidation_sets.h"

// Task 678: a declared value is parsed once, not once for each element it reaches. Counts of the parses (css_longhand_parse_count()) and of the
// longhands the cascade looks at, never times; the answers are held against the engine parsing every declaration for every element
// (set_prepared_values_for_test(false)), and the rule that says which values may be typed ahead of time is held against applying the
// value to many different styles.

namespace TestHtmlUIPreparedValues {

using namespace HtmlUI;
using TestHtmlUIInvalidationSets::FuzzRig;
using TestHtmlUIInvalidationSets::Lcg;

static String rows_html(int p_count) {
	String h = "<div id='root'>";
	for (int i = 0; i < p_count; i++) {
		h += vformat("<div id='r%d' class='row k%d'><span class='t'>x</span></div>", i, i % 7);
	}
	return h + "</div>";
}

// Seven declarations a rule gives every row, and some that cannot be typed ahead of time (an em, a var(), currentcolor).
static const char *ROW_CSS =
		".row { display: flex; width: 120px; padding-left: 3px; margin-top: 2%; color: #345678; background-color: rgba(10, 20, 30, 0.5); "
		"box-shadow: 0 0 2px red, inset 0 0 1px #000; font-family: Arial, sans-serif; transition: opacity 1s ease, color 2s linear; "
		"border-top-width: 2px; border-top-style: solid; border-top-color: #123456; opacity: 0.8; grid-template-columns: repeat(2, 1fr); "
		"transform: translate(5px, 6px) rotate(3deg); filter: blur(1px); }\n"
		".row .t { margin-left: 1em; padding-top: var(--p, 4px); border-bottom-color: currentcolor; width: calc(50% - 2em); }\n";

TEST_CASE("[HtmlUI][PreparedValues] the value of a declaration is parsed once, not for each element it reaches") {
	const int rows = 600;
	// (no style sharing: every element runs its own cascade, as a page of elements that differ does)
	FuzzRig typed(rows_html(rows), ROW_CSS, true, false);
	FuzzRig untyped(rows_html(rows), ROW_CSS, true, false);
	untyped.engine.set_prepared_values_for_test(false);
	// The first update: the index is made (and the rules' values typed, which is counted too) and every element is computed.
	const uint64_t typed_before = css_longhand_parse_count();
	typed.update(true);
	const uint64_t typed_parses = css_longhand_parse_count() - typed_before;
	const uint64_t untyped_before = css_longhand_parse_count();
	untyped.update(true);
	const uint64_t untyped_parses = css_longhand_parse_count() - untyped_before;
	print_line(vformat("prepared values: first update of %d elements: %d value parses typed ahead, %d parsing each declaration for each element; %d banks", rows * 2, (int)typed_parses, (int)untyped_parses, (int)typed.engine.get_prepared_bank_count_for_test()));
	// The control: without the typed values every row parses its sixteen or so declarations (the parses a restyle makes are about 1,200 rows x 15).
	CHECK_MESSAGE(untyped_parses > (uint64_t)rows * 10, "value parses without typed values: ", (int)untyped_parses);
	// With them the rows parse only what depends on the element: the `.t` span's em, var() and currentcolor, and the five transition longhands (lists
	// of transitions are not typed), 8 declarations in 600 rows and spans, 4,800 at most.
	CHECK_MESSAGE(typed_parses <= (uint64_t)rows * 10, "value parses with typed values: ", (int)typed_parses);
	CHECK_MESSAGE(typed_parses * 2 < untyped_parses, "typed ", (int)typed_parses, " against untyped ", (int)untyped_parses);
	const String diff = TestHtmlUIInvalidationSets::compare_fuzz_rigs(typed, untyped);
	CHECK_MESSAGE(diff.is_empty(), diff);
	CHECK(typed.engine.get_computed_value_text(typed.dom, typed.result, typed.dom.get_element_by_id("r5"), StringName("width")) == "120px");
	CHECK(typed.engine.get_computed_value_text(typed.dom, typed.result, typed.dom.get_element_by_id("r5"), StringName("color")) == "rgb(52, 86, 120)");
}

TEST_CASE("[HtmlUI][PreparedValues] a small page types nothing, and a page that grows past the limit types its rules") {
	// A bank is a style of 5.7 KB: a HUD of a few elements would pay more for it than it saves.
	FuzzRig small(rows_html(20), ROW_CSS, true, false);
	small.update(true);
	CHECK(small.engine.get_prepared_bank_count_for_test() == 0);
	FuzzRig grown(rows_html(20), ROW_CSS, true, false);
	grown.update(true);
	CHECK(grown.engine.get_prepared_bank_count_for_test() == 0);
	const NodeId root = grown.dom.get_element_by_id("root");
	for (int i = 0; i < 300; i++) {
		const NodeId row = grown.dom.create_element("div");
		grown.dom.set_attribute(row, "class", "row");
		grown.dom.append_child(root, row);
	}
	grown.update();
	CHECK(grown.engine.get_prepared_bank_count_for_test() > 0);
	FuzzRig forced(rows_html(20), ROW_CSS, true, false);
	forced.engine.set_prepare_min_elements_for_test(0);
	forced.update(true);
	CHECK(forced.engine.get_prepared_bank_count_for_test() > 0);
	CHECK(TestHtmlUIInvalidationSets::compare_fuzz_rigs(forced, small).is_empty());
}

TEST_CASE("[HtmlUI][PreparedValues] a small page types none of the user agent sheet, and a large one types it once") {
	// Typing the sheet costs the first update of a small page more than it saves (on the web every parser it names is compiled then).
	StyleEngine::release_shared_sheets(); // (an index no other test has typed)
	const String form = "<div id='root'><h1>t</h1><ul><li>a</li></ul><table><tr><td>x</td></tr></table><button>b</button></div>";
	FuzzRig small(form, "", true, false);
	small.update(true);
	CHECK(StyleEngine::get_ua_prepared_bank_count_for_test(false) == 0);
	String rows = "<div id='root'>";
	for (int i = 0; i < 100; i++) {
		rows += "<h1>t</h1><ul><li>a</li></ul>";
	}
	rows += "</div>";
	FuzzRig large(rows, "", true, false);
	FuzzRig untyped(rows, "", true, false);
	untyped.engine.set_prepared_values_for_test(false);
	untyped.update(true);
	CHECK(StyleEngine::get_ua_prepared_bank_count_for_test(false) == 0);
	large.update(true);
	const uint32_t banks = StyleEngine::get_ua_prepared_bank_count_for_test(false);
	CHECK(banks > 0);
	CHECK(TestHtmlUIInvalidationSets::compare_fuzz_rigs(large, untyped).is_empty());
	FuzzRig again(rows, "", true, false);
	again.update(true);
	CHECK(StyleEngine::get_ua_prepared_bank_count_for_test(false) == banks); // (once for the process)
	CHECK(TestHtmlUIInvalidationSets::compare_fuzz_rigs(again, untyped).is_empty());
}

TEST_CASE("[HtmlUI][PreparedValues] the longhands the cascade looks at are the declared ones, not all 361") {
	const int rows = 300;
	FuzzRig every(rows_html(rows), ROW_CSS, true, false);
	FuzzRig declared(rows_html(rows), ROW_CSS, true, false);
	every.engine.set_visit_every_longhand_for_test(true);
	const uint64_t every_before = every.engine.get_compute_visits();
	every.update(true);
	const uint64_t every_visits = every.engine.get_compute_visits() - every_before;
	const uint64_t declared_before = declared.engine.get_compute_visits();
	declared.update(true);
	const uint64_t declared_visits = declared.engine.get_compute_visits() - declared_before;
	print_line(vformat("prepared values: longhands looked at in the first update of %d elements: %d (every one), %d (declared ones)", rows * 2 + 6, (int)every_visits, (int)declared_visits));
	CHECK(every_visits >= (uint64_t)CSS_PROP_LONGHAND_COUNT * rows);
	CHECK_MESSAGE(declared_visits * 8 < every_visits, "longhands looked at: ", (int)declared_visits, " against ", (int)every_visits);
	const String diff = TestHtmlUIInvalidationSets::compare_fuzz_rigs(declared, every);
	CHECK_MESSAGE(diff.is_empty(), diff);
}

TEST_CASE("[HtmlUI][PreparedValues] a value that depends on the element is not typed ahead of time") {
	// The em, rem, %, currentcolor, var(), vw and a system colour each mean something else to elements of another font, colour or size.
	const String css = ".a { width: 2em; height: 3rem; margin-left: 10vw; border-left-color: currentcolor; outline-color: canvastext; padding-top: var(--p, 5px); "
					   "box-shadow: 0 0 2px; font-size: 20px; } .b { width: 2em; height: 3rem; margin-left: 10vw; font-size: 30px; color: #ff0000; border-left-color: currentcolor; "
					   "outline-color: canvastext; box-shadow: 0 0 2px; --p: 9px; }";
	const String html = "<div id='x' class='a'><div id='y' class='b'></div></div>";
	FuzzRig typed(html, css, true, false);
	typed.engine.set_prepare_min_elements_for_test(0); // (a small page types nothing by default)
	FuzzRig untyped(html, css, true, false);
	untyped.engine.set_prepared_values_for_test(false);
	typed.update(true);
	untyped.update(true);
	const String diff = TestHtmlUIInvalidationSets::compare_fuzz_rigs(typed, untyped);
	CHECK_MESSAGE(diff.is_empty(), diff);
	auto text = [&](const char *p_id, const char *p_prop) {
		return typed.engine.get_computed_value_text(typed.dom, typed.result, typed.dom.get_element_by_id(p_id), StringName(p_prop));
	};
	CHECK(text("x", "width") == "40px");
	CHECK(text("y", "width") == "60px");
	CHECK(text("x", "margin-left") == "128px");
	CHECK(text("y", "border-left-color") == "rgb(255, 0, 0)");
	CHECK(text("y", "box-shadow") == untyped.engine.get_computed_value_text(untyped.dom, untyped.result, untyped.dom.get_element_by_id("y"), StringName("box-shadow")));
	// A resize reaches what reads the viewport, whether or not other values were typed.
	MediaEnvironment env;
	env.viewport_size = Vector2(500, 400);
	typed.engine.set_environment(env);
	untyped.engine.set_environment(env);
	typed.update();
	untyped.update();
	CHECK(text("x", "margin-left") == "50px");
	CHECK_MESSAGE(TestHtmlUIInvalidationSets::compare_fuzz_rigs(typed, untyped).is_empty(), "after a resize");
}

TEST_CASE("[HtmlUI][PreparedValues] a quirks document types its values as quirks mode reads them") {
	// Quirks mode takes a unitless length (px) and a hashless colour: the typed value must be the one the document's mode makes.
	const String css = ".a { width: 40; color: 123456; margin-left: 5px; }";
	const String html = "<div id='x' class='a'></div>";
	FuzzRig typed(html, css, false, false);
	typed.engine.set_prepare_min_elements_for_test(0);
	FuzzRig untyped(html, css, false, false);
	untyped.engine.set_prepared_values_for_test(false);
	typed.update(true);
	untyped.update(true);
	CHECK(typed.engine.get_computed_value_text(typed.dom, typed.result, typed.dom.get_element_by_id("x"), StringName("width")) == "40px");
	CHECK(typed.engine.get_computed_value_text(typed.dom, typed.result, typed.dom.get_element_by_id("x"), StringName("color")) == "rgb(18, 52, 86)");
	CHECK_MESSAGE(TestHtmlUIInvalidationSets::compare_fuzz_rigs(typed, untyped).is_empty(), "quirks");
}

// ---- Which values may be typed ahead of time ----

static const char *VALUE_POOL[] = {
	"0",
	"1",
	"2.5",
	"-3",
	"10px",
	"1.5px",
	"-2px",
	"50%",
	"100%",
	"12pt",
	"1in",
	"2cm",
	"1em",
	"2rem",
	"50vw",
	"10vh",
	"3ex",
	"2ch",
	"1lh",
	"calc(10px + 5px)",
	"calc(100% - 20px)",
	"calc(1em + 2px)",
	"calc(1rem * 2)",
	"min(10px, 5%)",
	"max(1em, 10px)",
	"clamp(1px, 2em, 30px)",
	"calc(2 * 3)",
	"auto",
	"none",
	"normal",
	"inherit",
	"initial",
	"unset",
	"revert",
	"currentcolor",
	"transparent",
	"red",
	"Red",
	"#abc",
	"#a1b2c3",
	"#a1b2c3d4",
	"rgb(1 2 3)",
	"rgb(10, 20, 30)",
	"rgba(10,20,30,.5)",
	"hsl(120 50% 50%)",
	"oklch(0.5 0.1 120)",
	"color-mix(in srgb, red, blue)",
	"canvas",
	"canvastext",
	"buttonface",
	"accentcolor",
	"-webkit-link",
	"light-dark(red, blue)",
	"color(srgb 1 0 0)",
	"bold",
	"bolder",
	"lighter",
	"700",
	"italic",
	"larger",
	"smaller",
	"medium",
	"thin",
	"thick",
	"start",
	"end",
	"center",
	"left",
	"right",
	"justify",
	"match-parent",
	"inline-start",
	"block",
	"flex",
	"grid",
	"inline-block",
	"contents",
	"hidden",
	"visible",
	"scroll",
	"absolute",
	"fixed",
	"relative",
	"sticky",
	"solid",
	"dashed",
	"pointer",
	"text",
	"uppercase",
	"nowrap",
	"pre",
	"break-word",
	"row",
	"column",
	"wrap",
	"space-between",
	"stretch",
	"baseline",
	"0 0 2px red",
	"inset 0 0 1px #000, 1px 1px 2px 3px rgba(0,0,0,.3)",
	"2px 2px",
	"0 0 1px",
	"1px 1px 1px currentcolor",
	"0 0 2px canvastext",
	"linear-gradient(red, blue)",
	"linear-gradient(to right, #fff 0%, #000 100%)",
	"radial-gradient(circle at 10px 10px, red, transparent)",
	"url(a.png)",
	"url('b.png') no-repeat",
	"image-set(url(a.png) 1x)",
	"linear-gradient(currentcolor, blue)",
	"Arial, sans-serif",
	"'Helvetica Neue', Arial",
	"system-ui",
	"monospace",
	"translate(10px, 20px)",
	"rotate(45deg)",
	"scale(1.5)",
	"translate(1em, 0)",
	"matrix(1,0,0,1,0,0)",
	"perspective(100px)",
	"blur(2px)",
	"drop-shadow(0 0 2px red)",
	"drop-shadow(0 0 2px)",
	"brightness(1.2) contrast(.9)",
	"1s ease",
	"opacity 1s ease-in-out 0.5s",
	"all .3s",
	"cubic-bezier(.1,.2,.3,.4)",
	"steps(4, end)",
	"linear(0, 0.5, 1)",
	"1s",
	"100ms",
	"repeat(3, 1fr)",
	"1fr 2fr",
	"repeat(auto-fill, minmax(100px, 1fr))",
	"[a] 100px [b] auto",
	"'a b' 'c d'",
	"1 / 2",
	"16 / 9",
	"2 1 auto",
	"1 1 0",
	"row dense",
	"span 2",
	"1 / span 2",
	"10px 20px",
	"1px 2px 3px 4px",
	"center center",
	"left 10px top 20px",
	"cover",
	"contain",
	"auto 100px",
	"none auto",
	"thin solid red",
	"1px solid",
	"dotted 2px",
	"underline",
	"underline dotted red",
	"line-through",
	"overline wavy",
	"red blue",
	"#000 #fff",
	"\"x\"",
	"'abc'",
	"counter(a)",
	"attr(x)",
	"var(--x)",
	"env(safe-area-inset-top)",
	"1e3",
	"10deg",
	"0.5turn",
	"200Q",
	"12PX",
	"3PT",
	"1dppx",
	"1.5x",
	"xx-large",
	"ltr",
	"rtl",
	"vertical-rl",
	"light dark",
	"inline-end",
	"bottom",
	"top",
	"sub",
	"super",
	"small-caps",
	"ease-in",
	"infinite",
	"alternate",
};
static const int VALUE_POOL_COUNT = sizeof(VALUE_POOL) / sizeof(VALUE_POOL[0]);

static void tokens_of(const String &p_text, CssTokenList &r_out) {
	r_out.clear();
	css_tokenize(p_text, r_out);
	while (!r_out.is_empty() && (r_out[r_out.size() - 1].type == CSS_TOKEN_EOF || r_out[r_out.size() - 1].type == CSS_TOKEN_WHITESPACE)) {
		r_out.resize(r_out.size() - 1);
	}
	int first = 0;
	while (first < r_out.size() && r_out[first].type == CSS_TOKEN_WHITESPACE) {
		first++;
	}
	if (first > 0) {
		CssTokenList trimmed;
		for (int i = first; i < r_out.size(); i++) {
			trimmed.push_back(r_out[i]);
		}
		r_out = trimmed;
	}
}

// A style with some properties set from the pool: a parent or an element in the middle of its declarations.
static void scribble(Lcg &p_rng, ComputedStyle &r_style, StyleContext &p_ctx, int p_count, const Vector<CssTokenList> &p_pool_tokens) {
	for (int i = 0; i < p_count; i++) {
		const CssProp prop = (CssProp)p_rng.next(CSS_PROP_LONGHAND_COUNT);
		if (css_is_logical(prop)) {
			continue;
		}
		const CssTokenList &t = p_pool_tokens[p_rng.next(p_pool_tokens.size())];
		StyleContext c = p_ctx;
		c.style = &r_style;
		css_apply_longhand(prop, t.ptr(), t.size(), c);
	}
}

TEST_CASE("[HtmlUI][PreparedValues] a value judged context free is the same copied into any style as parsed into it") {
	Vector<CssTokenList> pool;
	for (int i = 0; i < VALUE_POOL_COUNT; i++) {
		CssTokenList t;
		tokens_of(VALUE_POOL[i], t);
		pool.push_back(t);
	}
	Lcg rng(4242);
	int judged_free = 0, judged_not = 0, checked = 0;
	String first_failure; // (one line for each property that has a value that fails)
	for (int p = 0; p < CSS_PROP_LONGHAND_COUNT; p++) {
		const CssProp prop = (CssProp)p;
		bool failed = false;
		for (int v = 0; v < VALUE_POOL_COUNT && !failed; v++) {
			const CssTokenList &toks = pool[v];
			if (toks.is_empty()) {
				continue;
			}
			// (the engine asks only of values that apply: a value the property refuses is not a declaration)
			ComputedStyle probe = css_initial_style();
			StyleContext pc;
			pc.style = &probe;
			if (!css_apply_longhand(prop, toks.ptr(), toks.size(), pc)) {
				continue;
			}
			if (!css_value_is_context_free(prop, toks.ptr(), toks.size())) {
				judged_not++;
				continue;
			}
			judged_free++;
			ComputedStyle bank = css_initial_style();
			StyleContext bc;
			bc.style = &bank;
			REQUIRE(css_apply_longhand(prop, toks.ptr(), toks.size(), bc));
			for (int k = 0; k < 6; k++) {
				// A parent and an element of their own font, colour, direction and size, and some other properties already set on it.
				ComputedStyle parent = css_initial_style();
				StyleContext xc;
				xc.root_font_size = (k % 2) ? 20.0f : 16.0f;
				xc.viewport_w = 300.0f + 211.0f * k;
				xc.viewport_h = 200.0f + 97.0f * k;
				xc.prefers_dark = (k % 3) == 0;
				xc.rtl = (k % 2) == 1;
				xc.wm = (uint8_t)(k == 5 ? 1 : 0);
				xc.cq_width = k == 4 ? 321.0f : -1.0f;
				xc.cq_height = k == 4 ? 123.0f : -1.0f;
				scribble(rng, parent, xc, 12, pool);
				parent.font_size = 9.0f + 5.0f * k;
				parent.color = Color(0.1f * k, 0.9f - 0.1f * k, 0.3f, 1.0f);
				parent.direction = (k % 2) ? DIRECTION_RTL : DIRECTION_LTR;
				ComputedStyle base = css_initial_style();
				css_style_inherit_from(parent, base);
				xc.parent = &parent;
				scribble(rng, base, xc, 10, pool);
				base.font_size = 11.0f + 6.0f * k;
				base.color = Color(0.7f - 0.1f * k, 0.2f * k, 0.5f, 1.0f);
				ComputedStyle direct = base;
				xc.style = &direct;
				xc.font_basis = nullptr;
				const bool ok = css_apply_longhand(prop, toks.ptr(), toks.size(), xc);
				ComputedStyle copied = base;
				css_copy_property(prop, bank, copied);
				checked++;
				String why;
				if (!ok) {
					why = "it did not apply in a style the typed one did";
				}
				for (int q = 0; q < CSS_PROP_LONGHAND_COUNT && why.is_empty(); q++) {
					if (!css_styles_equal_property((CssProp)q, direct, copied)) {
						why = vformat("%s differs in %s", String(css_property_table[q].name), String(css_serialize_property((CssProp)q, direct)) + " against " + css_serialize_property((CssProp)q, copied));
					}
				}
				if (why.is_empty() && css_diff_styles(direct, copied) != 0) {
					why = vformat("css_diff_styles %d", (int)css_diff_styles(direct, copied));
				}
				if (!why.is_empty()) {
					first_failure += vformat("%s: %s (context %d): %s\n", String(css_property_table[p].name), String(VALUE_POOL[v]), k, why);
					failed = true;
					break;
				}
			}
		}
	}
	print_line(vformat("prepared values: %d (property, value) pairs judged context free, %d not, %d copies checked", judged_free, judged_not, checked));
	CHECK_MESSAGE(first_failure.is_empty(), first_failure);
	CHECK(judged_free > 500);
	CHECK(judged_not > 500);
}

TEST_CASE("[HtmlUI][PreparedValues] the values the engine types are never judged context free for the wrong reason") {
	// The kinds the task names are typed, and the ones that read the element are not.
	auto free = [](CssProp p_prop, const char *p_value) {
		CssTokenList t;
		tokens_of(p_value, t);
		return css_value_is_context_free(p_prop, t.ptr(), t.size());
	};
	CHECK(free(CSS_PROP_WIDTH, "10px"));
	CHECK(free(CSS_PROP_WIDTH, "50%"));
	CHECK(free(CSS_PROP_WIDTH, "calc(100% - 20px)"));
	CHECK(free(CSS_PROP_DISPLAY, "flex"));
	CHECK(free(CSS_PROP_BACKGROUND_COLOR, "#123456"));
	CHECK(free(CSS_PROP_BACKGROUND_COLOR, "rgba(1, 2, 3, 0.5)"));
	CHECK(free(CSS_PROP_OPACITY, "0.5"));
	CHECK(free(CSS_PROP_BOX_SHADOW, "0 0 2px red, inset 0 0 1px #000"));
	CHECK(free(CSS_PROP_FONT_FAMILY, "Arial, sans-serif"));
	CHECK(!free(CSS_PROP_TRANSITION_DURATION, "1s, 200ms")); // (the lists of transitions and animations are not typed)
	CHECK(free(CSS_PROP_OPACITY, "0.25"));
	CHECK(!free(CSS_PROP_WIDTH, "2em"));
	CHECK(!free(CSS_PROP_WIDTH, "calc(1em + 2px)"));
	CHECK(!free(CSS_PROP_WIDTH, "10vw"));
	CHECK(!free(CSS_PROP_WIDTH, "var(--w)"));
	CHECK(!free(CSS_PROP_WIDTH, "inherit"));
	CHECK(free(CSS_PROP_COLOR, "red"));
	CHECK(!free(CSS_PROP_FONT_SIZE, "12px"));
	CHECK(!free(CSS_PROP_FONT_WEIGHT, "bolder"));
	CHECK(!free(CSS_PROP_BACKGROUND_COLOR, "currentcolor"));
	CHECK(!free(CSS_PROP_BACKGROUND_COLOR, "canvas"));
	CHECK(!free(CSS_PROP_BOX_SHADOW, "0 0 2px"));
	CHECK(!free(CSS_PROP_BOX_SHADOW, "0 0 2px red, 1px 1px"));
	CHECK(!free(CSS_PROP_BACKGROUND_IMAGE, "url(a.png)"));
	CHECK(!free(CSS_PROP_MARGIN_INLINE_START, "10px"));
}

// ---- The same answers as parsing each declaration for each element ----

static const char *VALUE_RULES[] = {
	".a { width: 10px; height: 50%; display: flex; color: #112233; }",
	".b { margin-left: 3px; padding-top: 2px; border-top-width: 2px; border-top-style: solid; border-top-color: #445566; }",
	".c { background-color: rgba(1, 2, 3, 0.5); opacity: .5; box-shadow: 0 0 2px red; }",
	"div { font-family: Arial, sans-serif; line-height: 1.5; text-align: center; }",
	"span.a { width: 2em; height: calc(10px + 1em); border-left-color: currentcolor; }",
	"li { list-style-type: square; font-weight: bold; }",
	".a .b { transition: opacity 1s ease, color 2s linear; transform: translate(4px, 5px); }",
	".c i { filter: blur(2px); font-size: 14px; letter-spacing: 1px; }",
	"ul > li:first-child { margin-top: 7px; z-index: 3; }",
	"[data-k] { outline-color: red; outline-width: 2px; outline-style: dashed; }",
	"[data-k=x] { grid-template-columns: repeat(2, 1fr); gap: 4px 6px; }",
	"i { font-size: 1.25em; padding-left: var(--p, 3px); background-image: linear-gradient(red, blue); }",
	".d { float: left; clear: both; direction: rtl; text-indent: 4px; }",
	".a, .d { width: 30px !important; } .b { margin-left: 9px !important; }",
	"span { color: red; border-top-color: currentcolor; margin-inline-start: 6px; padding-inline-end: 3px; }",
	".c:hover { color: #abcdef; width: 40px; } .a:focus-within { height: 8px; }",
	":root { --p: 5px; font-size: 18px; }",
	".b > .c { max-width: 11px; min-height: 4px; flex-grow: 2; order: 3; }",
	"ul { writing-mode: horizontal-tb; box-sizing: border-box; overflow-x: hidden; }",
	"@media (min-width: 400px) { .a { width: 77px; } .b { color: #010203; } }",
	"@layer base { .a { margin-top: 1px; } } @layer top { .a { margin-top: 2px; } }",
	"@supports (display: grid) { .c { padding-left: 9px; } }",
};

TEST_CASE("[HtmlUI][PreparedValues][Random] random pages and sheets give the styles the engine gives when it parses every declaration for every element") {
	for (uint64_t run = 2; run <= 101; run++) {
		const uint64_t seed = run / 2;
		const bool sharing = run % 2 == 0;
		const bool standards = seed % 3 != 0;
		Lcg rng(seed + 7000);
		String css;
		const int rules = 5 + rng.next(9);
		for (int i = 0; i < rules; i++) {
			css += VALUE_RULES[rng.next(sizeof(VALUE_RULES) / sizeof(VALUE_RULES[0]))];
			css += "\n";
		}
		if (!standards) {
			css += ".A { width: 31; color: 345678; } .B { margin-left: 5; }\n";
		}
		int count = 0;
		const String html = TestHtmlUIInvalidationSets::fuzz_html(rng, count);
		FuzzRig typed(html, css, standards, sharing);
		typed.engine.set_prepare_min_elements_for_test(0);
		FuzzRig untyped(html, css, standards, sharing);
		untyped.engine.set_prepared_values_for_test(false);
		typed.update(true);
		untyped.update(true);
		String diff = TestHtmlUIInvalidationSets::compare_fuzz_rigs(typed, untyped);
		if (!diff.is_empty()) {
			print_line(vformat("VALUES seed %d %s %s: %s\n%s", (int)seed, String(standards ? "standards" : "quirks"), String(sharing ? "sharing" : "no sharing"), diff, css));
		}
		CHECK(diff.is_empty());
		if (!diff.is_empty()) {
			break;
		}
		int next_a = count + 100, next_b = count + 100;
		for (int step = 0; step < 8; step++) {
			TestHtmlUIInvalidationSets::FuzzEdit fe;
			fe.kind = rng.next(5);
			fe.a = rng.next(count);
			fe.b = rng.next(60);
			fe.c = rng.next(9);
			TestHtmlUIInvalidationSets::apply_edit(typed.dom, fe, next_a);
			TestHtmlUIInvalidationSets::apply_edit(untyped.dom, fe, next_b);
			typed.update();
			untyped.update();
			diff = TestHtmlUIInvalidationSets::compare_fuzz_rigs(typed, untyped);
			if (!diff.is_empty()) {
				print_line(vformat("VALUES seed %d step %d: %s\n%s", (int)seed, step, diff, css));
			}
			CHECK(diff.is_empty());
			if (!diff.is_empty()) {
				break;
			}
		}
	}
}

// ---- Colour names and units ----

TEST_CASE("[HtmlUI][PreparedValues] a colour name is found in a few comparisons, and is the colour the scan finds") {
	const Vector<String> names = css_get_named_color_names();
	REQUIRE(names.size() > 100);
	const uint64_t before = css_named_color_compare_count();
	int lookups = 0;
	for (const String &n : names) {
		for (const String &spelling : { n, n.to_upper(), n.capitalize() }) {
			Color a, b;
			const bool found = css_named_color(spelling, a);
			const bool scanned = css_named_color_by_scan(spelling, b);
			CHECK_MESSAGE(found == scanned, spelling);
			if (found && scanned) {
				CHECK_MESSAGE(a == b, spelling);
			}
			lookups++;
		}
	}
	const double per_lookup = double(css_named_color_compare_count() - before) / double(lookups);
	print_line(vformat("prepared values: %d colour name lookups, %f comparisons each (the scan makes %d on average)", lookups, per_lookup, names.size() / 2));
	CHECK_MESSAGE(per_lookup < 10.0, "comparisons per lookup: ", per_lookup);
	for (const char *not_a_colour : { "", "redd", "re", "rebeccapurplex", "currentcolor", "transparent", "a-very-long-name-that-is-not-a-colour-at-all", "\xc3\xa9" }) {
		Color c;
		CHECK_MESSAGE(!css_named_color(String::utf8(not_a_colour), c), not_a_colour);
		CHECK_MESSAGE(!css_named_color_by_scan(String::utf8(not_a_colour), c), not_a_colour);
	}
}

TEST_CASE("[HtmlUI][PreparedValues] every length unit gives the same pixels in any case, and an unknown one is refused") {
	StyleContext ctx;
	ComputedStyle style;
	style.font_size = 20.0f;
	ctx.style = &style;
	ctx.root_font_size = 10.0f;
	ctx.viewport_w = 1000.0f;
	ctx.viewport_h = 500.0f;
	struct Expect {
		const char *unit;
		float px;
	};
	const Expect expected[] = {
		{ "px", 2 },
		{ "cm", 2 * 96.0f / 2.54f },
		{ "mm", 2 * 96.0f / 25.4f },
		{ "q", 2 * 96.0f / 101.6f },
		{ "in", 192 },
		{ "pt", 2 * 96.0f / 72.0f },
		{ "pc", 32 },
		{ "em", 40 },
		{ "rem", 20 },
		{ "vw", 20 },
		{ "vh", 10 },
		{ "vi", 20 },
		{ "vb", 10 },
		{ "vmin", 10 },
		{ "vmax", 20 },
		{ "svw", 20 },
		{ "lvh", 10 },
		{ "dvmin", 10 },
		{ "dvmax", 20 },
		{ "svi", 20 },
		{ "dvb", 10 },
	};
	for (const Expect &e : expected) {
		for (const String &spelling : { String(e.unit), String(e.unit).to_upper() }) {
			float px = -1.0f;
			CHECK_MESSAGE(css_length_unit_to_px(spelling, 2.0, ctx, px), spelling);
			CHECK_MESSAGE(Math::is_equal_approx(px, e.px), spelling, " is ", px, " not ", e.px);
		}
	}
	float px = 0.0f;
	// cq units with no container are the small viewport.
	CHECK(css_length_unit_to_px("cqw", 2.0, ctx, px));
	CHECK(Math::is_equal_approx(px, 20.0f));
	for (const char *unknown : { "", "pxx", "p", "vwx", "sv", "xvw", "emm", "deg", "fr", "verylongunit1" }) {
		CHECK_MESSAGE(!css_length_unit_to_px(unknown, 2.0, ctx, px), unknown);
	}
}

// ---- A registered property's value, and the style a condition is read in ----

TEST_CASE("[HtmlUI][PreparedValues] the value of a registered property is tokenised once for all the elements that have it") {
	const String css = "@property --w { syntax: '<length>'; inherits: false; initial-value: 0px; } @property --c { syntax: '<color>'; inherits: false; initial-value: red; } "
					   ".row { --w: 10px; --c: #123456; width: var(--w); color: var(--c); } .row.k3 { --w: 22px; }";
	FuzzRig r(rows_html(500), css, true, false);
	const uint64_t before = css_registered_value_tokenise_count();
	const uint64_t asks_before = css_registered_value_token_asks();
	r.update(true);
	const uint64_t tokenised = css_registered_value_tokenise_count() - before;
	const uint64_t asks = css_registered_value_token_asks() - asks_before;
	print_line(vformat("prepared values: first update of 1,000 elements with two registered properties each: %d texts asked for, %d tokenised", (int)asks, (int)tokenised));
	CHECK_MESSAGE(asks >= 1000, "the restyle asked for ", (int)asks); // (the control: each of these was a tokenisation)
	CHECK_MESSAGE(tokenised < 10, "texts tokenised: ", (int)tokenised);
	CHECK(r.engine.get_computed_value_text(r.dom, r.result, r.dom.get_element_by_id("r5"), StringName("width")) == "10px");
	CHECK(r.engine.get_computed_value_text(r.dom, r.result, r.dom.get_element_by_id("r5"), StringName("color")) == "rgb(18, 52, 86)");
	CHECK(r.engine.get_computed_value_text(r.dom, r.result, r.dom.get_element_by_id("r3"), StringName("width")) == "22px");
}

TEST_CASE("[HtmlUI][PreparedValues] a media or container condition is not evaluated in a style of its own each time") {
	CssTokenList media, container;
	tokens_of("(min-width: 400px) and (max-width: 3000px)", media);
	tokens_of("(min-width: 20em) and (max-height: 90rem)", container);
	MediaEnvironment env;
	env.viewport_size = Vector2(1280, 720);
	ContainerQueryInput in;
	in.width = 500.0f;
	in.height = 300.0f;
	in.font_size = 20.0f;
	const uint64_t before = css_condition_style_make_count();
	int matched = 0;
	for (int i = 0; i < 1000; i++) {
		matched += css_media_query_matches(media, env) ? 1 : 0;
		matched += css_container_query_matches(container, false, in, env, 16.0f) ? 1 : 0;
	}
	const uint64_t made = css_condition_style_make_count() - before;
	print_line(vformat("prepared values: 2,000 condition evaluations made %d styles", (int)made));
	CHECK(matched == 2000); // (the container's font is 20px: 20em = 400px <= 500px, 90rem = 1440px >= 300px)
	CHECK_MESSAGE(made < 4, "styles made: ", (int)made);
	// The font of the container is its own for one evaluation and not the next one's.
	in.font_size = 30.0f; // 20em = 600px > 500px
	CHECK(!css_container_query_matches(container, false, in, env, 16.0f));
	in.font_size = 20.0f;
	CHECK(css_container_query_matches(container, false, in, env, 16.0f));
}

} // namespace TestHtmlUIPreparedValues
