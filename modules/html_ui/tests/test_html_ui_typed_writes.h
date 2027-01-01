/**************************************************************************/
/*  test_html_ui_typed_writes.h                                           */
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

#include "modules/html_ui/css/css_stats.h"
#include "modules/html_ui/paint/canvas_painter.h"
#include "modules/html_ui/view/html_animation.h"
#include "modules/html_ui/view/html_css.h"
#include "modules/html_ui/view/html_element.h"
#include "modules/html_ui/view/html_view.h"

#include <limits>

// Task 690 (item 13 of the first-principles review: DOM-6, CASC-25, DATA-16): a number, a length, a colour or a pair a script writes into an
// element's style is a typed value from the script to the style, with no CSS text made of it, no tokens parsed from that text, no number
// read back out of the tokens, and no style attribute text made until something reads the attribute. The cases count what the CSS code did
// (css/css_stats.h) and assert counts, never time; the equivalence case holds the answers (what get_style() and the style attribute say,
// every computed value the writes can reach, the boxes, the drawn digest) to those of the string API on a second view.

namespace TestHtmlUITypedWrites {

using namespace HtmlUI;

static HtmlView *make_view(const String &p_html) {
	HtmlView *view = memnew(HtmlView);
	view->set_content_minimum_size(false);
	view->set_size(Size2(600, 400));
	view->get_painter().set_record_digest(true);
	view->load_html_string(p_html);
	view->update_now();
	return view;
}

struct Work {
	CssWorkSnapshot before;
	CssWorkSnapshot total; // summed over the measured stretches
	void begin() { before = css_work_snapshot(); }
	void end() {
		const CssWorkSnapshot a = css_work_snapshot();
		total.tokenize_runs += a.tokenize_runs - before.tokenize_runs;
		total.tokens_made += a.tokens_made - before.tokens_made;
		total.number_parses += a.number_parses - before.number_parses;
		total.validity_checks += a.validity_checks - before.validity_checks;
		total.value_texts += a.value_texts - before.value_texts;
		total.declaration_texts += a.declaration_texts - before.declaration_texts;
		total.style_attribute_sets += a.style_attribute_sets - before.style_attribute_sets;
	}
	String describe() const {
		return vformat("tokenizer runs %d, tokens %d, numbers parsed %d, validity checks %d, value texts %d, declaration texts %d, style attribute sets %d", (int64_t)total.tokenize_runs, (int64_t)total.tokens_made, (int64_t)total.number_parses, (int64_t)total.validity_checks, (int64_t)total.value_texts, (int64_t)total.declaration_texts, (int64_t)total.style_attribute_sets);
	}
};

static const char *TYPED_PAGE =
		"<style>body{margin:0}div{height:8px}</style>"
		"<div id='w' style='width:10px'></div>"
		"<div id='o' style='opacity:0.5'></div>"
		"<div id='c' style='color:rgba(1, 2, 3, 1)'></div>"
		"<div id='v' style='--w:5'></div>"
		"<div id='t' style='translate:1px 2px'></div>"
		"<div id='s' style='scale:1'></div>";

// Before the change (the counts of 30 writes of each kind, from the unchanged tree): see the pending note for the table.
TEST_CASE("[HtmlUI][TypedWrites] a number, a length, a colour or a pair written from script makes no text, no tokens and no attribute string") {
	HtmlView *view = make_view(TYPED_PAGE);
	struct Kind {
		const char *id;
		const char *property;
	};
	const Kind kinds[] = { { "w", "width" }, { "o", "opacity" }, { "c", "color" }, { "v", "--w" }, { "t", "translate" }, { "s", "scale" } };
	for (const Kind &k : kinds) {
		Ref<HtmlElement> el = view->get_element_by_id(k.id);
		REQUIRE(el.is_valid());
		Ref<HtmlCss> css = el->get_css();
		const auto value = [&](int i) -> Variant {
			switch (k.property[0]) {
				case 'w':
					return 20.0 + i * 1.5;
				case 'o':
					return 0.1 + i * 0.02;
				case 'c':
					return Color(i / 30.0f, 0.25f, 0.5f, 0.4f + i * 0.01f);
				case '-':
					return 0.25 + i * 0.5;
				case 't':
					return Vector2(3.0f + i, 4.5f + i * 2.0f);
				default:
					return 1.0 + i * 0.05;
			}
		};
		for (int i = 0; i < 3; i++) {
			// (the first write may make the style's entry from the attribute, and the first of each kind of number, whole or not, asks the
			// property once which unit it takes: both are paid before the count)
			css->set_value(k.property, value(i));
			view->update_now();
		}
		Work work;
		for (int i = 3; i < 33; i++) {
			work.begin();
			css->set_value(k.property, value(i));
			work.end();
			view->update_now();
		}
		const String label = String(k.property) + ", 30 writes: " + work.describe();
		MESSAGE(label);
		CHECK_MESSAGE(work.total.tokenize_runs == 0, label);
		CHECK_MESSAGE(work.total.tokens_made == 0, label);
		CHECK_MESSAGE(work.total.number_parses == 0, label);
		CHECK_MESSAGE(work.total.validity_checks == 0, label);
		CHECK_MESSAGE(work.total.value_texts == 0, label);
		CHECK_MESSAGE(work.total.declaration_texts == 0, label);
		CHECK_MESSAGE(work.total.style_attribute_sets == 0, label);
		// Reading the attribute makes its text, once, and it says the last value.
		const CssWorkSnapshot b = css_work_snapshot();
		const String text = el->get_attribute("style");
		CHECK_MESSAGE(text.contains(k.property), k.property, ": the style attribute says '", text, "'");
		CHECK(css_work_snapshot().declaration_texts - b.declaration_texts <= 1);
		CHECK(el->get_attribute("style") == text);
		CHECK(css_work_snapshot().declaration_texts - b.declaration_texts <= 1);
	}
	memdelete(view);
}

TEST_CASE("[HtmlUI][TypedWrites] a typed write of a length moves the box as the string write does") {
	HtmlView *view = make_view("<style>body{margin:0}</style><div id='w' style='width:10px;height:8px'></div><div id='x' style='width:5px;height:8px'></div>");
	Ref<HtmlElement> w = view->get_element_by_id("w");
	for (int i = 1; i <= 5; i++) {
		w->get_css()->set_value("width", 100.0 + i * 7.25);
		view->update_now();
		CHECK(w->get_bounding_rect().size.x == doctest::Approx(100.0 + i * 7.25));
		CHECK(w->get_computed_style("width").to_float() == doctest::Approx(100.0 + i * 7.25));
	}
	memdelete(view);
}

// ---- The answers are the string API's

struct Rng {
	uint64_t s = 0x2545F4914F6CDD1Dull;
	uint32_t next(uint32_t p_n) {
		s ^= s << 13;
		s ^= s >> 7;
		s ^= s << 17;
		return (uint32_t)((s >> 11) % p_n);
	}
};

static const char *EQUIV_PAGE_BODY =
		"<div class='row' id='r'>"
		"<div id='a' style='width:10px;opacity:0.5;color:rgba(1, 2, 3, 1);--w:5;translate:1px 2px;margin:3px'></div>"
		"<div id='b' style='height:12px;--c:rgba(9, 9, 9, 0.5);width:20px;scale:1;background-color:rgba(5, 6, 7, 1);padding-top:2px'></div>"
		"<div id='c' style='width:30px !important;left:4px;position:relative;line-height:12px;z-index:2;font-size:12px;flex-grow:1'></div>"
		"<div id='d' style='margin-left:6px;inline-size:25px;rotate:10deg'></div>"
		"<div id='e'></div>"
		"</div>";

// With and without rules that read the style attribute's text (they make the text, and make the engine look again at what a write touched).
static String equiv_page(bool p_attribute_rules) {
	String css = "body{margin:0}.row{display:flex;flex-wrap:wrap}.row>div{height:10px;margin:2px}";
	if (p_attribute_rules) {
		css += ".row>div[style*='7']{border-bottom:2px solid blue}.row>div[style*='opacity']{outline:1px solid red}#r:has([style*='-3']){padding-top:1px}";
	}
	return "<style>" + css + "</style>" + EQUIV_PAGE_BODY;
}

static const char *EQUIV_IDS[] = { "a", "b", "c", "d", "e" };

struct Prop {
	const char *name;
	int kind; // 0 number, 1 colour, 2 pair
};

static const Prop EQUIV_PROPS[] = {
	{ "width", 0 }, { "height", 0 }, { "left", 0 }, { "margin-left", 0 }, { "padding-top", 0 }, { "opacity", 0 }, { "flex-grow", 0 },
	{ "font-size", 0 }, { "line-height", 0 }, { "z-index", 0 }, { "rotate", 0 }, { "scale", 0 }, { "--w", 0 }, { "min-width", 0 }, { "order", 0 },
	{ "color", 1 }, { "background-color", 1 }, { "border-top-color", 1 }, { "--c", 1 }, { "translate", 2 }, { "inline-size", 0 }, { "margin", 0 }
};

static const char *COMPUTED[] = { "width", "height", "left", "margin-left", "margin-top", "padding-top", "opacity", "flex-grow", "font-size", "line-height", "z-index", "rotate", "scale", "translate", "min-width", "order", "color", "background-color", "border-top-color", "--w", "--c", "inline-size", "margin-right", "border-bottom-width", "outline-width", "padding-top" };

static Variant random_value(Rng &r_rng, int p_kind) {
	static const double numbers[] = { 0.0, 1.0, -1.0, 2.5, -3.25, 17.0, 100.123456789, 1e-7, 123456.789, 0.5, 33.333333, -0.0, 12.0, 1e9, 0.0001, 7.0 };
	if (p_kind == 1) {
		return Color(r_rng.next(256) / 255.0f, r_rng.next(256) / 255.0f, (float)r_rng.next(1000) / 1000.0f, r_rng.next(4) == 0 ? 1.0f : r_rng.next(1000) / 1000.0f);
	}
	if (p_kind == 2) {
		return Vector2((float)numbers[r_rng.next(16)], (float)numbers[r_rng.next(16)]);
	}
	switch (r_rng.next(8)) {
		case 0:
			return (int64_t)(r_rng.next(200) - 20);
		case 1:
			return std::numeric_limits<double>::quiet_NaN();
		case 2:
			return std::numeric_limits<double>::infinity();
		case 3:
			return r_rng.next(2) ? true : false;
		default:
			return numbers[r_rng.next(16)];
	}
}

static String describe(const Ref<HtmlElement> &p_el) {
	String out = p_el->get_attribute("style") + "|";
	for (const char *p : COMPUTED) {
		out += String(p) + "=" + p_el->get_computed_style(p) + ";";
	}
	const Rect2 r = p_el->get_bounding_rect();
	out += vformat("|%s", String::num(r.position.x, 3) + "," + String::num(r.position.y, 3) + "," + String::num(r.size.x, 3) + "," + String::num(r.size.y, 3));
	return out;
}

static void check_equivalent(bool p_attribute_rules) {
	const String page = equiv_page(p_attribute_rules);
	for (int seed = 1; seed <= 6; seed++) {
		HtmlView *typed = make_view(page);
		HtmlView *text = make_view(page);
		Rng rng;
		rng.s += seed * 7919;
		for (int step = 0; step < 160; step++) {
			const char *id = EQUIV_IDS[rng.next(5)];
			Ref<HtmlElement> a = typed->get_element_by_id(id);
			Ref<HtmlElement> b = text->get_element_by_id(id);
			const Prop &prop = EQUIV_PROPS[rng.next(sizeof(EQUIV_PROPS) / sizeof(EQUIV_PROPS[0]))];
			const uint32_t op = rng.next(10);
			String label = vformat("seed %d step %d #%s %s", seed, step, id, prop.name);
			if (op < 2) {
				// A string write, the same on both.
				static const char *strings[] = { "auto", "50%", "calc(10px + 2px)", "", "red", "inherit", "10px !important", "3em", "0", "7px", "0.25", "transparent" };
				const String value = strings[rng.next(12)];
				label += " string '" + value + "'";
				a->set_style(prop.name, value);
				b->set_style(prop.name, value);
			} else {
				const Variant value = random_value(rng, prop.kind);
				label += " typed " + String(value);
				a->get_css()->set_value(prop.name, value);
				b->set_style(html_css_property_name(prop.name), html_css_value_text(html_css_property_name(prop.name), value));
			}
			CHECK_MESSAGE(a->get_style(prop.name) == b->get_style(prop.name), label, ": get_style '", a->get_style(prop.name), "' vs '", b->get_style(prop.name), "'");
			if (rng.next(3) == 0 || step == 159) {
				typed->update_now();
				text->update_now();
				for (const char *other : EQUIV_IDS) {
					const String da = describe(typed->get_element_by_id(other));
					const String db = describe(text->get_element_by_id(other));
					CHECK_MESSAGE(da == db, label, " (#", other, ")\n  typed: ", da, "\n  text:  ", db);
				}
			}
		}
		CHECK_MESSAGE(typed->get_element_by_id("r")->get_outer_html() == text->get_element_by_id("r")->get_outer_html(), "seed ", seed, ": the markup");
		CHECK_MESSAGE(typed->get_painter().get_recorded_digest() == text->get_painter().get_recorded_digest(), "seed ", seed, ": the picture");
		memdelete(typed);
		memdelete(text);
	}
}

TEST_CASE("[HtmlUI][TypedWrites] typed and string writes give the same style, text, boxes and picture") {
	check_equivalent(false);
}

TEST_CASE("[HtmlUI][TypedWrites] the same, with rules that read the style attribute") {
	check_equivalent(true);
}

// ---- The attribute's text

TEST_CASE("[HtmlUI][TypedWrites] the style attribute is written when it is read, and a write of its own replaces what was waiting") {
	const char *page = "<style>body{margin:0}</style><div id='a' style='width:10px;height:5px;opacity:0.5'></div>";
	HtmlView *typed = make_view(page);
	HtmlView *text = make_view(page);
	Ref<HtmlElement> a = typed->get_element_by_id("a");
	Ref<HtmlElement> b = text->get_element_by_id("a");
	const auto write = [&](double p_width) {
		a->get_css()->set_value("width", p_width);
		b->set_style("width", html_css_value_text("width", p_width));
		typed->update_now();
		text->update_now();
	};
	write(33.0); // the first write may make the entry; the next ones do not
	write(34.5);
	Work work;
	work.begin();
	write(36.0);
	write(37.25);
	work.end();
	// Two writes and two updates: the typed view made no text; the other made one a write.
	CHECK_MESSAGE(work.total.style_attribute_sets == 2, work.describe());
	// Reading says what the string API says, and makes the text once.
	const CssWorkSnapshot before_read = css_work_snapshot();
	CHECK(a->get_attribute("style") == b->get_attribute("style"));
	CHECK(a->get_style("width") == b->get_style("width"));
	CHECK(a->get_outer_html() == b->get_outer_html());
	CHECK(css_work_snapshot().declaration_texts - before_read.declaration_texts <= 1);
	// A write of the attribute's own text over a waiting one replaces it, even when the old text is what it says.
	write(40.0);
	a->set_attribute("style", "width: 10px; height: 5px; opacity: 0.5;");
	b->set_attribute("style", "width: 10px; height: 5px; opacity: 0.5;");
	typed->update_now();
	text->update_now();
	CHECK(a->get_attribute("style") == b->get_attribute("style"));
	CHECK(a->get_computed_style("width") == b->get_computed_style("width"));
	CHECK(a->get_computed_style("width").to_float() == doctest::Approx(10.0));
	// Taking the attribute away over a waiting one leaves none.
	write(41.0);
	a->remove_attribute("style");
	b->remove_attribute("style");
	typed->update_now();
	text->update_now();
	CHECK(!a->has_attribute("style"));
	CHECK(a->get_computed_style("width") == b->get_computed_style("width"));
	// A typed write on an element with no style attribute is the string write (it makes the entry), and the ones after it are typed.
	a->get_css()->set_value("width", 12.0);
	b->set_style("width", "12px");
	typed->update_now();
	text->update_now();
	CHECK(a->get_attribute("style") == b->get_attribute("style"));
	memdelete(typed);
	memdelete(text);
}

TEST_CASE("[HtmlUI][TypedWrites] the style text stays right when only the number at its end is written, whatever else writes between") {
	HtmlView *view = memnew(HtmlView);
	view->set_size(Size2(300, 100));
	view->load_html_string("<div id=\"a\" style=\"height:9px;color:red\"></div>");
	view->update_now();
	Ref<HtmlElement> a = view->get_element_by_id("a");
	auto says = [&](const char *p_text) {
		CHECK(a->get_attribute("style") == p_text);
		view->update_now();
		CHECK(a->get_attribute("style") == p_text);
	};
	a->set_style("width", "5px");
	says("height: 9px; color: red; width: 5px;");
	a->set_style("width", "60px");
	says("height: 9px; color: red; width: 60px;");
	a->set_style("width", "7.5px");
	a->set_style("width", "123px"); // (twice before an update)
	says("height: 9px; color: red; width: 123px;");
	CHECK(a->get_computed_style("width") == "123px");
	// Another property goes behind it, and is now the one at the end.
	a->set_style("height", "20px");
	says("color: red; width: 123px; height: 20px;");
	a->set_style("height", "21px");
	a->set_style("height", "4px");
	says("color: red; width: 123px; height: 4px;");
	// The attribute written by hand, with the same property at its end: the text is made from what it says.
	a->set_attribute("style", "top:1px;height:4px");
	view->update_now();
	a->set_style("height", "33px");
	a->set_style("height", "34px");
	says("top: 1px; height: 34px;");
	// A typed write in between leaves its text for later.
	a->get_css()->set_value("height", 50.0);
	a->set_style("height", "51px");
	a->set_style("height", "6px");
	says("top: 1px; height: 6px;");
	CHECK(a->get_computed_style("height") == "6px");
	memdelete(view);
}

} // namespace TestHtmlUITypedWrites
