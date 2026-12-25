/**************************************************************************/
/*  test_html_ui_animate_in_place.h                                       */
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

#pragma once

#include "tests/test_macros.h"

#include "modules/html_ui/style/css_values.h"
#include "modules/html_ui/style/style_engine.h"
#include "modules/html_ui/tests/test_html_ui_style.h"

// Animating in place: an element whose transitions and animations touch only longhands with a field of their own takes its tick by
// writing those fields into its style, not by copying and comparing the whole style. The whole-style tick stays as the reference
// (StyleEngine::set_animate_in_place(false)), and every case here runs both on the same page and demands the same styles, the same dirty
// bits and the same events at every step.

namespace TestHtmlUIAnimateInPlace {

using namespace HtmlUI;
using TestHtmlUIStyle::Page;

#undef CHECK_NEAR
#define CHECK_NEAR(m_got, m_want) CHECK_MESSAGE(Math::abs((double)(m_got) - (double)(m_want)) < 0.01, "got ", (double)(m_got), ", expected ", (double)(m_want))

// The same page twice: the first animates in place (the default), the second takes the whole-style path.
struct Pair {
	Page fast;
	Page whole;
	Pair(const String &p_html, const String &p_css) :
			fast(p_html, p_css), whole(p_html, p_css) {
		whole.engine.set_animate_in_place(false);
	}

	static void clear_dirty(Page &p_page) {
		for (NodeId n = 0; n < p_page.dom.size(); n++) {
			if (p_page.dom.is_alive(n)) {
				p_page.dom.get_mut(n).dirty = 0;
				p_page.dom.get_mut(n).dirty_paint_self = false;
			}
		}
	}

	// Everything the two pages show must be equal: the styles of every element, the dirty bits animate() left, the events.
	void compare(const String &p_what) {
		for (NodeId n = 0; n < fast.dom.size(); n++) {
			if (!fast.dom.is_alive(n) || fast.dom.get(n).type != NODE_ELEMENT) {
				continue;
			}
			const ComputedStyle *a = fast.result.get(fast.dom, n);
			const ComputedStyle *b = whole.result.get(whole.dom, n);
			REQUIRE_MESSAGE((a != nullptr) == (b != nullptr), p_what, ": node ", (int)n, " has a style in one page only");
			if (!a) {
				continue;
			}
			CHECK_MESSAGE(css_diff_styles(*a, *b) == 0, p_what, ": node ", (int)n, " (", String(fast.dom.get(n).tag), ") is styled differently, opacity ", a->opacity, " / ", b->opacity, ", width ", a->width.px, " / ", b->width.px);
			CHECK_MESSAGE(fast.dom.get(n).dirty == whole.dom.get(n).dirty, p_what, ": node ", (int)n, " is dirty ", (int)fast.dom.get(n).dirty, " / ", (int)whole.dom.get(n).dirty);
		}
		Vector<StyleEvent> ea = fast.engine.take_events();
		Vector<StyleEvent> eb = whole.engine.take_events();
		REQUIRE_MESSAGE(ea.size() == eb.size(), p_what, ": ", ea.size(), " events / ", eb.size());
		for (int i = 0; i < ea.size(); i++) {
			CHECK(ea[i].type == eb[i].type);
			CHECK(ea[i].name == eb[i].name);
			CHECK(ea[i].node == eb[i].node);
			CHECK_NEAR(ea[i].elapsed_time, eb[i].elapsed_time);
		}
	}

	void step(double p_time) {
		clear_dirty(fast);
		clear_dirty(whole);
		const bool ra = fast.engine.animate(fast.dom, fast.result, p_time);
		const bool rb = whole.engine.animate(whole.dom, whole.result, p_time);
		CHECK_MESSAGE(ra == rb, "running at ", p_time, ": ", ra, " / ", rb);
		compare(vformat("at %s s", rtos(p_time)));
	}

	void set_attr(const String &p_id, const String &p_name, const String &p_value) {
		fast.set_attr(p_id, p_name, p_value);
		whole.set_attr(p_id, p_name, p_value);
	}

	// Steps through p_times, each also checked against the expected value of p_check (an element id and a computed property).
	void run(const Vector<double> &p_times) {
		for (double t : p_times) {
			step(t);
		}
	}
};

static const char *CARD_CSS = "#a { opacity: 1; background-color: #000; transform: none; width: 100px; transition: opacity 1s linear, background-color 1s ease-in-out, transform 1s ease-in, width 1s linear }"
							  "#a.on { opacity: 0.2; background-color: #fff; transform: translateY(60px) scale(0.8); width: 200px }";

TEST_CASE("[HtmlUI][AnimateInPlace] transitions of opacity, colour, transform and width equal the whole-style tick at every time") {
	Pair p("<div id=a></div><div id=b></div>", CARD_CSS);
	p.step(0.0);
	p.set_attr("a", "class", "on");
	p.fast.engine.reset_animation_tick_stats();
	const double times[] = { 0.0, 0.05, 0.1, 0.33, 0.5, 0.75, 0.999, 1.0, 1.5 };
	for (double t : times) {
		p.step(t);
	}
	CHECK_NEAR(p.fast.style("a").opacity, 0.2);
	CHECK_NEAR(p.fast.style("a").width.px, 200.0);
	CHECK(p.fast.engine.get_animation_tick_stats().ticks_in_place > 0);
	CHECK(p.fast.engine.get_animation_tick_stats().ticks_whole_style == 0);
	CHECK(p.whole.engine.get_animation_tick_stats().ticks_in_place == 0);
}

TEST_CASE("[HtmlUI][AnimateInPlace] a mid-way value is the interpolated one") {
	Pair p("<div id=a></div>", "#a { opacity: 1; transition: opacity 1s linear } #a.on { opacity: 0 }");
	p.step(0.0);
	p.set_attr("a", "class", "on");
	p.step(0.25);
	CHECK_NEAR(p.fast.style("a").opacity, 0.75);
	p.step(0.5);
	CHECK_NEAR(p.fast.style("a").opacity, 0.5);
	p.step(1.0);
	CHECK_NEAR(p.fast.style("a").opacity, 0.0);
	CHECK_FALSE(p.fast.engine.has_active_animations());
}

TEST_CASE("[HtmlUI][AnimateInPlace] interrupted and reversed transitions") {
	Pair p("<div id=a></div>", CARD_CSS);
	p.step(0.0);
	p.set_attr("a", "class", "on");
	p.run({ 0.1, 0.3 });
	p.set_attr("a", "class", ""); // reverse at 0.3 s
	p.run({ 0.3, 0.35, 0.5, 0.6 });
	p.set_attr("a", "class", "on"); // and again before it got back
	p.run({ 0.6, 0.8, 1.2, 1.6, 2.5 });
	CHECK_NEAR(p.fast.style("a").opacity, 0.2);
	p.set_attr("a", "class", "");
	p.run({ 2.5, 3.0, 4.0 });
	CHECK_NEAR(p.fast.style("a").opacity, 1.0);
	CHECK_FALSE(p.fast.engine.has_active_animations());
}

TEST_CASE("[HtmlUI][AnimateInPlace] a transition ending puts the end value in and reports transitionend") {
	Pair p("<div id=a></div>", "#a { opacity: 1; transition: opacity 0.5s linear } #a.on { opacity: 0.4 }");
	p.step(0.0);
	p.set_attr("a", "class", "on");
	p.step(0.2);
	p.step(0.6);
	CHECK_NEAR(p.fast.style("a").opacity, 0.4);
	CHECK_FALSE(p.fast.engine.animate(p.fast.dom, p.fast.result, 0.7));
	CHECK_NEAR(p.fast.style("a").opacity, 0.4);
	// A tick after the end changes nothing and marks nothing.
	Pair::clear_dirty(p.fast);
	p.fast.engine.animate(p.fast.dom, p.fast.result, 0.9);
	CHECK(p.fast.dom.get(p.fast.id("a")).dirty == 0);
}

TEST_CASE("[HtmlUI][AnimateInPlace] keyframe animations with every fill mode") {
	const char *modes[] = { "none", "forwards", "backwards", "both" };
	for (const char *mode : modes) {
		Pair p("<div id=a></div>",
				vformat("@keyframes k { from { opacity: 0.2; width: 10px } to { opacity: 0.8; width: 50px } }"
						"#a { opacity: 0.5; width: 30px; animation: k 1s linear 1s %s }",
						mode));
		p.run({ 0.0, 0.5, 1.0, 1.25, 1.5, 1.99, 2.0, 2.5, 3.0, 5.0 });
		CHECK_MESSAGE(p.fast.engine.get_animation_tick_stats().ticks_in_place > 0, mode);
		CHECK_MESSAGE(p.fast.engine.get_animation_tick_stats().ticks_whole_style == 0, mode);
	}
}

TEST_CASE("[HtmlUI][AnimateInPlace] animation direction, iterations and a paused play state") {
	const char *setups[] = {
		"animation: k 1s linear 2 alternate",
		"animation: k 1s ease-in-out 3 reverse",
		"animation: k 1s steps(4) infinite alternate-reverse",
		"animation: k 1s linear infinite; animation-play-state: paused",
		"animation: k 2s linear 0.5s 2 both, k2 0.7s linear infinite",
	};
	for (const char *setup : setups) {
		Pair p("<div id=a></div>",
				String("@keyframes k { from { opacity: 0.2; background-color: #f00 } 50% { opacity: 0.9 } to { opacity: 0.4; background-color: #00f } }"
					   "@keyframes k2 { from { transform: translateX(0px) } to { transform: translateX(40px) } }"
					   "#a { opacity: 1; ") +
						setup + " }");
		p.run({ 0.0, 0.1, 0.5, 0.99, 1.0, 1.3, 1.75, 2.0, 2.9, 3.4, 6.0 });
		CHECK_MESSAGE(p.fast.engine.get_animation_tick_stats().ticks_in_place > 0, setup);
		CHECK_MESSAGE(p.fast.engine.get_animation_tick_stats().ticks_whole_style == 0, setup);
	}
}

TEST_CASE("[HtmlUI][AnimateInPlace] two animations on one property: the later wins, and an ended one steps aside") {
	Pair p("<div id=a></div>",
			"@keyframes x { from { opacity: 0 } to { opacity: 0.5 } }"
			"@keyframes y { from { opacity: 1 } to { opacity: 0.9 } }"
			"#a { opacity: 0.7; animation: x 2s linear, y 1s linear }");
	p.run({ 0.0, 0.5, 0.99, 1.0, 1.5, 2.0, 2.5 });
	CHECK_NEAR(p.fast.style("a").opacity, 0.7); // both ended with no fill: the base
}

TEST_CASE("[HtmlUI][AnimateInPlace] @starting-style transitions from the starting value") {
	Pair p("<div id=a></div>",
			"#a { opacity: 1; background-color: #00f; transition: opacity 1s linear, background-color 1s linear }"
			"@starting-style { #a { opacity: 0; background-color: #f00 } }");
	p.run({ 0.0, 0.25, 0.5, 1.0, 1.5 });
	CHECK_NEAR(p.fast.style("a").opacity, 1.0);
	CHECK(p.fast.engine.get_animation_tick_stats().ticks_in_place > 0);
}

TEST_CASE("[HtmlUI][AnimateInPlace] a property that does not transition changes at once in the middle of a transition") {
	Pair p("<div id=a></div>",
			"#a { opacity: 1; margin-left: 5px; color: #f00; transition: opacity 1s linear }"
			"#a.on { opacity: 0.2 } #a.more { opacity: 0.2; margin-left: 40px; color: #00f }");
	p.step(0.0);
	p.set_attr("a", "class", "on");
	p.run({ 0.0, 0.3 });
	p.set_attr("a", "class", "more"); // opacity keeps heading for 0.2; margin-left and color jump
	CHECK_NEAR(p.fast.style("a").margin[3].px, 40.0);
	p.run({ 0.3, 0.5, 0.9, 1.3, 2.0 });
	CHECK_NEAR(p.fast.style("a").margin[3].px, 40.0);
	CHECK(p.fast.style("a").color == Color(0, 0, 1));
	CHECK_NEAR(p.fast.style("a").opacity, 0.2);
}

TEST_CASE("[HtmlUI][AnimateInPlace] a restyle that moves the end of a running transition retargets it") {
	Pair p("<div id=a></div>",
			"#a { width: 100px; transition: width 1s linear } #a.p { width: 200px } #a.q { width: 50px }");
	p.step(0.0);
	p.set_attr("a", "class", "p");
	p.run({ 0.0, 0.4 });
	p.set_attr("a", "class", "q");
	p.run({ 0.4, 0.6, 1.0, 1.6, 2.0 });
	CHECK_NEAR(p.fast.style("a").width.px, 50.0);
}

TEST_CASE("[HtmlUI][AnimateInPlace] a transition on a longhand that cannot animate in place takes the whole-style path, and the next one goes back") {
	Pair p("<div id=a></div>",
			"#a { opacity: 1; line-height: 10px; transition: line-height 0.5s linear, opacity 1s linear }"
			"#a.on { line-height: 30px } #a.dim { opacity: 0.3 }");
	p.step(0.0);
	p.set_attr("a", "class", "on");
	p.fast.engine.reset_animation_tick_stats();
	p.run({ 0.0, 0.2, 0.6, 0.8 });
	CHECK(p.fast.engine.get_animation_tick_stats().ticks_whole_style > 0);
	CHECK(p.fast.engine.get_animation_tick_stats().ticks_in_place == 0);
	p.set_attr("a", "class", "dim");
	p.fast.engine.reset_animation_tick_stats();
	p.run({ 0.8, 1.0, 1.4, 1.9, 2.5 });
	CHECK(p.fast.engine.get_animation_tick_stats().ticks_in_place > 0);
	CHECK_NEAR(p.fast.style("a").opacity, 0.3);
	CHECK_NEAR(p.fast.style("a").line_height.value, p.whole.style("a").line_height.value);
}

TEST_CASE("[HtmlUI][AnimateInPlace] an opacity transition and a width transition mark only what they change") {
	Pair p("<div id=a></div><div id=b></div>",
			"#a { opacity: 1; transition: opacity 1s linear } #a.on { opacity: 0 }"
			"#b { width: 10px; transition: width 1s linear } #b.on { width: 90px }");
	p.step(0.0);
	p.set_attr("a", "class", "on");
	p.set_attr("b", "class", "on");
	p.step(0.0);
	Pair::clear_dirty(p.fast);
	p.fast.engine.animate(p.fast.dom, p.fast.result, 0.5);
	const uint8_t da = p.fast.dom.get(p.fast.id("a")).dirty;
	const uint8_t db = p.fast.dom.get(p.fast.id("b")).dirty;
	CHECK((da & DIRTY_PAINT) != 0);
	CHECK((da & DIRTY_LAYOUT) == 0); // opacity is paint only: no layout
	CHECK((db & DIRTY_LAYOUT) != 0);
}

TEST_CASE("[HtmlUI][AnimateInPlace] a filter coming and going changes the containing block of absolute descendants: layout") {
	Pair p("<div id=a><span id=s></span></div>",
			"#a { filter: none; transition: filter 1s linear 0.5s } #a.on { filter: blur(8px) }");
	p.step(0.0);
	p.set_attr("a", "class", "on");
	p.run({ 0.0, 0.3 }); // the delay: still no filter
	Pair::clear_dirty(p.fast);
	p.fast.engine.animate(p.fast.dom, p.fast.result, 0.6); // the transition starts: blur(0.8px), so a filter, so a containing block
	CHECK((p.fast.dom.get(p.fast.id("a")).dirty & DIRTY_LAYOUT) != 0);
	Pair::clear_dirty(p.whole);
	p.whole.engine.animate(p.whole.dom, p.whole.result, 0.6);
	p.compare("at the start of the delayed transition");
	Pair::clear_dirty(p.fast);
	p.fast.engine.animate(p.fast.dom, p.fast.result, 1.0); // a filter changing is paint only
	CHECK((p.fast.dom.get(p.fast.id("a")).dirty & DIRTY_LAYOUT) == 0);
	CHECK((p.fast.dom.get(p.fast.id("a")).dirty & DIRTY_PAINT) != 0);
	Pair::clear_dirty(p.whole);
	p.whole.engine.animate(p.whole.dom, p.whole.result, 1.0);
	p.compare("mid-way");
	p.run({ 1.2, 1.6, 2.0 });
	p.set_attr("a", "class", "");
	p.run({ 2.0, 2.3, 2.6, 3.0, 4.0 }); // and back to none: the containing block goes again
	CHECK(p.fast.style("a").effects().filter.is_empty());
}

TEST_CASE("[HtmlUI][AnimateInPlace] transform family, shadows, radii and borders animate the same either way") {
	Pair p("<div id=a></div>",
			"#a { translate: 0px 0px; rotate: 0deg; scale: 1; box-shadow: 0px 0px 0px #000; border-radius: 0px; border: 1px solid #000; outline: 1px solid #000; outline-offset: 0px;"
			" text-shadow: 0px 0px 0px #000; padding: 1px; margin: 2px; inset: auto; backdrop-filter: none;"
			" transition: translate 1s linear, rotate 1s linear, scale 1s linear, box-shadow 1s linear, border-radius 1s linear, border-color 1s linear, border-width 1s linear,"
			" outline-color 1s linear, outline-offset 1s linear, text-shadow 1s linear, padding 1s linear, margin 1s linear, backdrop-filter 1s linear }"
			"#a.on { translate: 30px 40px; rotate: 90deg; scale: 2; box-shadow: 10px 10px 4px #f00; border-radius: 20px; border-color: #0f0; border-width: 5px;"
			" outline-color: #00f; outline-offset: 6px; text-shadow: 2px 2px 1px #f0f; padding: 9px; margin: 12px; backdrop-filter: blur(3px) }");
	p.step(0.0);
	p.set_attr("a", "class", "on");
	p.fast.engine.reset_animation_tick_stats();
	p.run({ 0.0, 0.1, 0.5, 0.9, 1.0, 1.5 });
	CHECK(p.fast.engine.get_animation_tick_stats().ticks_whole_style == 0);
	p.set_attr("a", "class", "");
	p.run({ 1.5, 1.6, 2.0, 2.4, 3.0 });
}

TEST_CASE("[HtmlUI][AnimateInPlace] many elements, staggered starts, a restyle every few steps") {
	String html;
	String css = ".c { opacity: 1; background-color: #123; transform: none; transition: opacity 0.6s ease-in-out, background-color 0.6s ease-in-out, transform 0.6s ease-in-out } .c.on { opacity: 0.4; background-color: #a35bd6; transform: translateY(60px) scale(0.8) }";
	for (int i = 0; i < 12; i++) {
		html += vformat("<div class=c id=c%d></div>", i);
	}
	Pair p(html, css);
	p.step(0.0);
	double t = 0.0;
	for (int round = 0; round < 8; round++) {
		for (int i = 0; i < 12; i++) {
			if ((i + round) % 3 == 0) {
				p.set_attr(vformat("c%d", i), "class", (round % 2) ? "c" : "c on");
			}
		}
		for (int k = 0; k < 5; k++) {
			p.step(t);
			t += 0.17;
		}
	}
	p.run({ t + 1.0, t + 2.0 });
}

TEST_CASE("[HtmlUI][AnimateInPlace] a tick of an element whose transitions are all in place copies and compares no whole style") {
	String html;
	for (int i = 0; i < 20; i++) {
		html += vformat("<div class=c id=c%d></div>", i);
	}
	Pair p(html, ".c { opacity: 1; transform: none; background-color: #000; transition: opacity 1s linear, transform 1s linear, background-color 1s linear } .c.on { opacity: 0.2; transform: translateY(9px); background-color: #fff }");
	p.step(0.0);
	for (int i = 0; i < 20; i++) {
		p.set_attr(vformat("c%d", i), "class", "c on");
	}
	p.step(0.0);
	p.fast.engine.reset_animation_tick_stats();
	p.whole.engine.reset_animation_tick_stats();
	p.step(0.25);
	p.step(0.5);
	const StyleEngine::AnimationTickStats fast = p.fast.engine.get_animation_tick_stats();
	const StyleEngine::AnimationTickStats whole = p.whole.engine.get_animation_tick_stats();
	// Twenty elements, two frames.
	CHECK(fast.ticks_in_place == 40);
	CHECK(fast.ticks_whole_style == 0);
	CHECK(fast.style_copies == 0);
	CHECK(fast.style_diffs == 0);
	CHECK(fast.style_constructions == 0);
	CHECK(fast.property_diffs == 40 * 3);
	CHECK(whole.ticks_whole_style == 40);
	CHECK(whole.style_diffs == 40);
	CHECK(whole.style_constructions == 40);
	CHECK(whole.style_copies == 80); // the base copied into the new style, and the new style into the slot
}

// ---- The helpers behind it ----

static String sample_value(CssProp p_prop, bool p_second) {
	switch (p_prop) {
		case CSS_PROP_TRANSFORM:
			return p_second ? "translateX(2px)" : "translateX(1px)";
		case CSS_PROP_TRANSLATE:
			return p_second ? "2px 2px" : "1px 1px";
		case CSS_PROP_ROTATE:
			return p_second ? "20deg" : "10deg";
		case CSS_PROP_SCALE:
			return p_second ? "2" : "1.5";
		case CSS_PROP_FILTER:
		case CSS_PROP_BACKDROP_FILTER:
			return p_second ? "blur(2px)" : "blur(1px)";
		case CSS_PROP_BOX_SHADOW:
		case CSS_PROP_TEXT_SHADOW:
			return p_second ? "2px 2px 1px red" : "1px 1px 1px red";
		default:
			return String();
	}
}

TEST_CASE("[HtmlUI][AnimateInPlace] css_diff_animated_property says what css_diff_styles says, and a copy of the longhand moves nothing else") {
	int checked = 0;
	for (int i = 0; i < CSS_PROP_LONGHAND_COUNT; i++) {
		const CssProp p = (CssProp)i;
		if (!css_property_animates_in_place(p)) {
			continue;
		}
		ComputedStyle a;
		ComputedStyle b;
		const String sample = sample_value(p, false);
		if (!sample.is_empty()) {
			REQUIRE(TestHtmlUIStyle::apply_one(css_property_table[p].name, sample, a));
			REQUIRE(TestHtmlUIStyle::apply_one(css_property_table[p].name, sample_value(p, true), b));
		} else if (css_color_field(p, a)) {
			*css_color_field(p, a) = Color(0.1f, 0.2f, 0.3f, 1);
			*css_color_field(p, b) = Color(0.9f, 0.8f, 0.7f, 1);
		} else if (css_length_field(p, a)) {
			*css_length_field(p, a) = Length::make_px(3);
			*css_length_field(p, b) = Length::make_px(7);
		} else if (css_float_field(p, a)) {
			*css_float_field(p, a) = 3.0f;
			*css_float_field(p, b) = 7.0f;
		} else {
			REQUIRE(p >= CSS_PROP_BORDER_TOP_LEFT_RADIUS);
			REQUIRE(p <= CSS_PROP_BORDER_BOTTOM_LEFT_RADIUS);
			a.border_radius[p - CSS_PROP_BORDER_TOP_LEFT_RADIUS].vertical = Length::make_px(3);
			b.border_radius[p - CSS_PROP_BORDER_TOP_LEFT_RADIUS].vertical = Length::make_px(7);
		}
		const uint8_t whole = css_diff_styles(a, b);
		CHECK_MESSAGE(whole != 0, css_property_table[p].name, ": the sample values do not differ for css_diff_styles()");
		CHECK_MESSAGE(css_diff_animated_property(p, a, b) == whole, css_property_table[p].name, ": ", (int)css_diff_animated_property(p, a, b), " against the whole diff's ", (int)whole);
		CHECK(css_diff_animated_property(p, a, a) == 0);
		// Copying the longhand from a into b makes the two styles equal as a whole: it writes that field and no other.
		css_copy_property(p, a, b);
		CHECK_MESSAGE(css_diff_styles(a, b) == 0, css_property_table[p].name, ": css_copy_property() moved more or less than the longhand");
		checked++;
	}
	CHECK(checked > 40);
	for (CssProp p : { CSS_PROP_OPACITY, CSS_PROP_COLOR, CSS_PROP_BACKGROUND_COLOR, CSS_PROP_WIDTH, CSS_PROP_HEIGHT, CSS_PROP_TRANSFORM, CSS_PROP_TRANSLATE, CSS_PROP_ROTATE, CSS_PROP_SCALE, CSS_PROP_FILTER, CSS_PROP_BOX_SHADOW, CSS_PROP_BORDER_TOP_COLOR, CSS_PROP_BORDER_TOP_LEFT_RADIUS, CSS_PROP_MARGIN_TOP, CSS_PROP_PADDING_LEFT }) {
		CHECK_MESSAGE(css_property_animates_in_place(p), css_property_table[p].name);
	}
	// What stays on the whole-style path.
	for (CssProp p : { CSS_PROP_FONT_SIZE, CSS_PROP_LINE_HEIGHT, CSS_PROP_DISPLAY, CSS_PROP_VISIBILITY, CSS_PROP_Z_INDEX, CSS_PROP_TRANSFORM_ORIGIN, CSS_PROP_ASPECT_RATIO, CSS_PROP_BACKGROUND_POSITION_X, CSS_PROP_CLIP_PATH }) {
		CHECK_MESSAGE(!css_property_animates_in_place(p), css_property_table[p].name);
	}
	CHECK_FALSE(css_property_animates_in_place(CSS_PROP_CUSTOM));
}

TEST_CASE("[HtmlUI][AnimateInPlace] a custom property animation ticks in place (task 686: it was the whole-style path), and equals the whole-style tick") {
	Pair p("<div id=a></div>",
			"@property --k { syntax: '<number>'; inherits: false; initial-value: 0 }"
			"#a { --k: 0; opacity: 1; transition: --k 1s linear, opacity 1s linear } #a.on { --k: 10; opacity: 0.5 }");
	p.step(0.0);
	p.set_attr("a", "class", "on");
	p.fast.engine.reset_animation_tick_stats();
	p.run({ 0.0, 0.3, 0.7, 1.2 });
	CHECK(p.fast.engine.get_animation_tick_stats().ticks_in_place > 0);
	CHECK(p.fast.engine.get_animation_tick_stats().ticks_whole_style == 0);
	CHECK(p.whole.engine.get_animation_tick_stats().ticks_whole_style > 0);
}

} // namespace TestHtmlUIAnimateInPlace
