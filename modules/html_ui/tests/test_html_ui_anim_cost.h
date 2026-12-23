/**************************************************************************/
/*  test_html_ui_anim_cost.h                                              */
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

#include "core/os/os.h"
#include "tests/test_macros.h"

#include "modules/html_ui/style/css_values.h"
#include "modules/html_ui/style/style_engine.h"
#include "modules/html_ui/tests/test_html_ui_animate_in_place.h"
#include "modules/html_ui/tests/test_html_ui_style.h"
#include "modules/html_ui/view/html_view.h"

// Tasks 685 and 686: what a declared transition or animation costs while nothing runs, and what a tick of a running one costs. Counted, not
// timed: the counters are StyleEngine::get_animation_tick_stats() (the change_*, keyframe_builds, segment_builds and entries_ticked
// fields are these tasks'), the engine's restyled-element count, the style pool's size and the view's update passes. The values at fixed
// times are test_html_ui_anim_golden.h's. Set HTML_UI_BENCH_685_686 to run the timing case for real.

namespace TestHtmlUIAnimCost {

using namespace HtmlUI;
using TestHtmlUIStyle::Page;

#undef CHECK_NEAR
#define CHECK_NEAR(m_got, m_want) CHECK_MESSAGE(Math::abs((double)(m_got) - (double)(m_want)) < 0.01, "got ", (double)(m_got), ", expected ", (double)(m_want))

// A page of p_rows rows of two elements each (a row and a span in it), inside one wrapper whose class a test flips.
static String rows_page(int p_rows) {
	String h = "<div id=w class=wrap>";
	for (int i = 0; i < p_rows; i++) {
		h += vformat("<div id=r%d class=row><span>%d</span></div>", i, i);
	}
	return h + "</div>";
}

static const char *ROWS_PLAIN = ".row { height: 10px; background-color: #123456 } .wrap.on .row { color: #ff0000 } .wrap.cur .row { cursor: pointer }";
static const char *ROWS_BG = ".wrap.bg .row { background-color: #654321 }";

static String with_transition(const String &p_transition) {
	return String(ROWS_PLAIN) + ROWS_BG + " .row { transition: " + p_transition + " }";
}

// The code as it was before tasks 685 and 686, for the span of a scope (what the "before" numbers of these tests are measured with).
struct Before {
	Before() { html_ui_set_animation_legacy_for_test(true); }
	~Before() { html_ui_set_animation_legacy_for_test(false); }
};

// The pool slots in use and what one class change of the wrapper costs, for a page with and one without the declaration.
struct Run {
	int64_t slots = 0;
	uint64_t restyled = 0;
	StyleEngine::AnimationTickStats stats;
	bool active = false;
};

static Run flip(const String &p_css, int p_rows, const String &p_class, bool p_pooling = true) {
	Page p(rows_page(p_rows), p_css);
	p.engine.set_style_pooling_enabled(p_pooling);
	p.restyle(p_css); // (a full pass with the setting)
	p.engine.animate(p.dom, p.result, 0.0);
	p.engine.reset_animation_tick_stats();
	const uint64_t before = p.engine.get_restyled_element_count();
	p.set_attr("w", "class", "wrap " + p_class);
	p.engine.animate(p.dom, p.result, 0.016);
	Run r;
	r.slots = p.result.styles.used_count();
	r.restyled = p.engine.get_restyled_element_count() - before;
	r.stats = p.engine.get_animation_tick_stats();
	r.active = p.engine.has_active_animations();
	return r;
}

TEST_CASE("[HtmlUI][AnimCost] rows that declare a transition and are at rest share one style, as they do without it") {
	const int rows = 1000;
	int32_t before_slots = 0;
	{
		Before legacy;
		Page declared(rows_page(rows), with_transition("background-color 0.15s ease"));
		before_slots = declared.result.styles.used_count();
	}
	Page declared(rows_page(rows), with_transition("background-color 0.15s ease"));
	Page plain(rows_page(rows), String(ROWS_PLAIN) + ROWS_BG);
	MESSAGE("style slots at rest: with the declaration ", declared.result.styles.used_count(), " (before: ", before_slots, "), without ", plain.result.styles.used_count());
	CHECK(before_slots > rows); // one each, as they were
	CHECK(declared.result.styles.used_count() <= plain.result.styles.used_count() + 2);
}

TEST_CASE("[HtmlUI][AnimCost] an ordinary class change on rows that declare a transition costs what it costs without the declaration") {
	const int rows = 1000;
	Run was;
	{
		Before legacy;
		was = flip(with_transition("background-color 0.15s ease"), rows, "on");
	}
	MESSAGE("before: slots ", was.slots, ", entries made ", was.stats.change_entries_made, ", whole styles ", was.stats.change_style_copies);
	CHECK(was.stats.change_entries_made > 0);
	CHECK(was.stats.change_style_copies > 0);
	const Run declared = flip(with_transition("background-color 0.15s ease"), rows, "on");
	const Run plain = flip(String(ROWS_PLAIN) + ROWS_BG, rows, "on");
	MESSAGE("restyled ", declared.restyled, " / ", plain.restyled, "; slots after ", declared.slots, " / ", plain.slots, "; entries made ", declared.stats.change_entries_made, ", whole styles ", declared.stats.change_style_copies, ", compares ", declared.stats.change_longhand_compares, ", of them text ", declared.stats.change_text_compares);
	CHECK(declared.restyled == plain.restyled);
	CHECK(declared.slots <= plain.slots + 2);
	CHECK(declared.stats.change_entries_made == 0);
	CHECK(declared.stats.change_style_copies == 0);
	CHECK(declared.stats.change_text_compares == 0);
	CHECK_FALSE(declared.active);
}

TEST_CASE("[HtmlUI][AnimCost] with the style pool off, the restyle of a row that only declares a transition makes no entry and copies no style") {
	const int rows = 300;
	for (const char *decl : { "background-color 0.15s ease", "all 0.2s ease-in", "transform 1s, opacity 1s, box-shadow 1s, filter 1s" }) {
		Run was;
		{
			Before legacy;
			was = flip(with_transition(decl), rows, "cur", false);
		}
		MESSAGE(decl, " before: entries made ", was.stats.change_entries_made, ", whole styles ", was.stats.change_style_copies, ", longhand compares ", was.stats.change_longhand_compares, ", text compares ", was.stats.change_text_compares);
		CHECK_MESSAGE(was.stats.change_entries_made >= (uint64_t)rows, decl);
		CHECK_MESSAGE(was.stats.change_style_copies >= (uint64_t)rows * 4, decl);
		const Run r = flip(with_transition(decl), rows, "cur", false);
		MESSAGE(decl, ": restyled ", r.restyled, ", entries made ", r.stats.change_entries_made, ", whole styles ", r.stats.change_style_copies, ", longhand compares ", r.stats.change_longhand_compares, ", text compares ", r.stats.change_text_compares);
		CHECK(r.restyled > (uint64_t)rows);
		CHECK_MESSAGE(r.stats.change_entries_made == 0, decl);
		CHECK_MESSAGE(r.stats.change_style_copies == 0, decl);
		// (`transition: all` still serialises the 26 or so animatable longhands that have no typed comparison yet: 304 a row before, 26 now.)
		const bool all = String(decl).begins_with("all");
		CHECK_MESSAGE(r.stats.change_text_compares <= (all ? (uint64_t)rows * 30 : 0), decl);
		if (all) {
			CHECK_MESSAGE(was.stats.change_text_compares > (uint64_t)rows * 250, decl);
		}
		CHECK_FALSE(r.active);
	}
}

TEST_CASE("[HtmlUI][AnimCost] a change of a transitioned property still starts the transition on rows that shared a style") {
	const int rows = 50;
	for (bool pooling : { true, false }) {
		Page p(rows_page(rows), with_transition("background-color 1s linear"));
		p.engine.set_style_pooling_enabled(pooling);
		p.restyle(with_transition("background-color 1s linear"));
		p.engine.animate(p.dom, p.result, 0.0);
		CHECK_FALSE(p.engine.has_active_animations());
		p.set_attr("w", "class", "wrap bg");
		CHECK(p.engine.has_active_animations());
		p.engine.animate(p.dom, p.result, 0.0);
		p.engine.animate(p.dom, p.result, 0.5);
		const ComputedStyle &mid = p.style("r7");
		const Color from = Color::hex(0x123456ff), to = Color::hex(0x654321ff);
		CHECK_NEAR(mid.background_color.r, from.r + (to.r - from.r) * 0.5);
		CHECK_NEAR(mid.background_color.b, from.b + (to.b - from.b) * 0.5);
		p.engine.animate(p.dom, p.result, 1.0);
		CHECK_NEAR(p.style("r7").background_color.r, to.r);
		CHECK_FALSE(p.engine.has_active_animations());
		// and back, from where the rows are now, while the others are not on their own style either
		p.set_attr("w", "class", "wrap");
		CHECK(p.engine.has_active_animations());
		p.engine.animate(p.dom, p.result, 1.0);
		p.engine.animate(p.dom, p.result, 1.5);
		CHECK_NEAR(p.style("r3").background_color.r, to.r + (from.r - to.r) * 0.5);
	}
}

TEST_CASE("[HtmlUI][AnimCost] a pooled page and an unpooled one show the same styles through changes, transitions and their ends") {
	const int rows = 20;
	const String css = with_transition("background-color 1s linear, color 0.5s ease");
	Page a(rows_page(rows), css);
	Page b(rows_page(rows), css);
	b.engine.set_style_pooling_enabled(false);
	b.restyle(css);
	const char *classes[] = { "wrap", "wrap on", "wrap bg", "wrap on bg", "wrap", "wrap bg", "wrap on", "wrap" };
	double t = 0.0;
	for (const char *c : classes) {
		a.set_attr("w", "class", c);
		b.set_attr("w", "class", c);
		for (int k = 0; k < 4; k++) {
			a.engine.animate(a.dom, a.result, t);
			b.engine.animate(b.dom, b.result, t);
			for (int i = 0; i < rows; i += 3) {
				const ComputedStyle &sa = a.style(vformat("r%d", i));
				const ComputedStyle &sb = b.style(vformat("r%d", i));
				CHECK_MESSAGE(css_diff_styles(sa, sb) == 0, "row ", i, " at ", t, " after ", c);
				CHECK(sa.background_color == sb.background_color);
				CHECK(sa.color == sb.color);
			}
			CHECK(a.engine.has_active_animations() == b.engine.has_active_animations());
			t += 0.37;
		}
	}
}

TEST_CASE("[HtmlUI][AnimCost] animations that ended with fill-forwards are not ticked again while another runs") {
	String html;
	for (int i = 0; i < 40; i++) {
		html += vformat("<div class=done id=d%d></div>", i);
	}
	html += "<div id=spin></div>";
	Page p(html, "@keyframes fade { from { opacity: 0.2 } to { opacity: 0.6 } } @keyframes spin { from { transform: rotate(0deg) } to { transform: rotate(360deg) } }"
				 ".done { animation: fade 1s linear forwards } #spin { animation: spin 2s linear infinite }");
	for (double t : { 0.0, 0.5, 1.0, 1.5, 2.0 }) {
		p.engine.animate(p.dom, p.result, t); // the 40 end at 1 s; one more tick settles them
	}
	CHECK_NEAR(p.style("d5").opacity, 0.6);
	p.engine.reset_animation_tick_stats();
	for (int i = 0; i < 10; i++) {
		p.engine.animate(p.dom, p.result, 2.0 + i * 0.1);
	}
	MESSAGE("entries ticked in 10 frames: ", p.engine.get_animation_tick_stats().entries_ticked);
	CHECK(p.engine.get_animation_tick_stats().entries_ticked == 10);
	{
		Before legacy;
		Page q(html, "@keyframes fade { from { opacity: 0.2 } to { opacity: 0.6 } } @keyframes spin { from { transform: rotate(0deg) } to { transform: rotate(360deg) } }"
					 ".done { animation: fade 1s linear forwards } #spin { animation: spin 2s linear infinite }");
		for (double t : { 0.0, 0.5, 1.0, 1.5, 2.0 }) {
			q.engine.animate(q.dom, q.result, t);
		}
		q.engine.reset_animation_tick_stats();
		for (int i = 0; i < 10; i++) {
			q.engine.animate(q.dom, q.result, 2.0 + i * 0.1);
		}
		MESSAGE("before: ", q.engine.get_animation_tick_stats().entries_ticked);
		CHECK(q.engine.get_animation_tick_stats().entries_ticked == 410);
	}
	CHECK_NEAR(p.style("d5").opacity, 0.6);
	// A restyle of a settled element takes it back: its class changes the animation, and it runs again.
	p.dom.set_attribute(p.id("d5"), "class", "other");
	p.update();
	CHECK_NEAR(p.style("d5").opacity, 1.0);
}

TEST_CASE("[HtmlUI][AnimCost] a tick samples the keyframes of a property from a list built once") {
	Page p("<div id=a></div><div id=b></div>",
			"@keyframes k { from { opacity: 0.2; width: 10px } 50% { opacity: 0.9; width: 70px } to { opacity: 0.4; width: 30px } }"
			"#a, #b { animation: k 1s linear infinite }");
	p.engine.animate(p.dom, p.result, 0.0);
	p.engine.reset_animation_tick_stats();
	for (int i = 1; i <= 20; i++) {
		p.engine.animate(p.dom, p.result, i * 0.05);
	}
	MESSAGE("segment lists built in 20 ticks of 2 elements with 2 properties: ", p.engine.get_animation_tick_stats().segment_builds);
	CHECK(p.engine.get_animation_tick_stats().segment_builds <= 4);
	CHECK_NEAR(p.style("a").opacity, 0.2);
	p.engine.animate(p.dom, p.result, 1.25);
	CHECK_NEAR(p.style("a").opacity, 0.55);
	{
		Before legacy;
		Page q("<div id=a></div><div id=b></div>",
				"@keyframes k { from { opacity: 0.2; width: 10px } 50% { opacity: 0.9; width: 70px } to { opacity: 0.4; width: 30px } }"
				"#a, #b { animation: k 1s linear infinite }");
		q.engine.animate(q.dom, q.result, 0.0);
		q.engine.reset_animation_tick_stats();
		for (int i = 1; i <= 20; i++) {
			q.engine.animate(q.dom, q.result, i * 0.05);
		}
		MESSAGE("before: ", q.engine.get_animation_tick_stats().segment_builds);
		CHECK(q.engine.get_animation_tick_stats().segment_builds == 80);
	}
}

TEST_CASE("[HtmlUI][AnimCost] a style change of an animating element builds its keyframes again only when they read the element") {
	const char *plain = "@keyframes k { from { opacity: 0.2; transform: translateX(0px) } 40% { opacity: 0.9 } to { opacity: 0.4; transform: translateX(40px) rotate(20deg) } }"
						".p.hover { cursor: pointer } .p { animation: k 1s linear infinite }";
	const char *relative = "@keyframes k { from { opacity: 0.2; width: 1em } to { opacity: 0.4; width: 4em } }"
						   ".p.hover { font-size: 30px } .p { font-size: 10px; animation: k 1s linear infinite }";
	{
		Page p("<div id=a class=p></div>", plain);
		p.engine.animate(p.dom, p.result, 0.0);
		p.engine.animate(p.dom, p.result, 0.3);
		p.engine.reset_animation_tick_stats();
		p.set_attr("a", "class", "p hover");
		MESSAGE("keyframe styles built by a change that is not the keyframes': ", p.engine.get_animation_tick_stats().keyframe_builds);
		CHECK(p.engine.get_animation_tick_stats().keyframe_builds == 0);
		{
			Before legacy;
			Page q("<div id=a class=p></div>", plain);
			q.engine.animate(q.dom, q.result, 0.0);
			q.engine.animate(q.dom, q.result, 0.3);
			q.engine.reset_animation_tick_stats();
			q.set_attr("a", "class", "p hover");
			MESSAGE("before: ", q.engine.get_animation_tick_stats().keyframe_builds);
			CHECK(q.engine.get_animation_tick_stats().keyframe_builds == 3);
		}
		p.engine.animate(p.dom, p.result, 0.4);
		CHECK_NEAR(p.style("a").opacity, 0.9); // 40% of the way: the second keyframe
	}
	{
		// Reading the font size, they are built again: the width follows the new size.
		Page p("<div id=a class=p></div>", relative);
		p.engine.animate(p.dom, p.result, 0.0);
		p.engine.animate(p.dom, p.result, 0.5);
		CHECK_NEAR(p.style("a").width.px, 25.0);
		p.engine.reset_animation_tick_stats();
		p.set_attr("a", "class", "p hover");
		CHECK(p.engine.get_animation_tick_stats().keyframe_builds > 0);
		p.engine.animate(p.dom, p.result, 0.5);
		CHECK_NEAR(p.style("a").width.px, 75.0);
	}
}

TEST_CASE("[HtmlUI][AnimCost] script animations of longhands that animate in place tick in place, and equal the whole-style tick") {
	TestHtmlUIAnimateInPlace::Pair p("<div id=a></div><div id=b></div>", "#a { opacity: 1; width: 100px; transform: translateY(5px) } #b { opacity: 0.5 }");
	p.step(0.0);
	String error;
	Vector<AnimationKeyframeSpec> kfs;
	AnimationKeyframeSpec k0, k1, k2;
	k0.offset = 0.0;
	k0.properties.push_back(::Pair<StringName, String>("opacity", "0.1"));
	k0.properties.push_back(::Pair<StringName, String>("transform", "translateX(0px)"));
	k1.offset = 0.6;
	k1.composite = "add";
	k1.properties.push_back(::Pair<StringName, String>("opacity", "0.5"));
	k1.properties.push_back(::Pair<StringName, String>("transform", "translateX(50px)"));
	k2.offset = 1.0;
	k2.properties.push_back(::Pair<StringName, String>("opacity", "0.9"));
	k2.properties.push_back(::Pair<StringName, String>("width", "30px"));
	kfs.push_back(k0);
	kfs.push_back(k1);
	kfs.push_back(k2);
	AnimationTimingSpec timing;
	timing.duration = 1000.0;
	timing.iterations = 2.0;
	timing.direction = "alternate";
	timing.fill = "both";
	timing.easing = "ease-in-out";
	Page *pages[2] = { &p.fast, &p.whole };
	for (Page *page : pages) {
		CHECK(page->engine.create_script_animation(page->dom, page->id("a"), kfs, timing, "x", error) != 0);
		Vector<AnimationKeyframeSpec> one;
		AnimationKeyframeSpec e;
		e.properties.push_back(::Pair<StringName, String>("opacity", "0.3"));
		one.push_back(e);
		AnimationTimingSpec t2;
		t2.duration = 800.0;
		t2.composite = "accumulate";
		page->engine.create_script_animation(page->dom, page->id("b"), one, t2, "y", error);
		page->update();
	}
	p.fast.engine.reset_animation_tick_stats();
	p.run({ 0.0, 0.1, 0.35, 0.6, 0.99, 1.0, 1.3, 1.9, 2.0, 2.4, 3.0 });
	MESSAGE("script animations: in place ticks ", p.fast.engine.get_animation_tick_stats().ticks_in_place, ", whole-style ticks ", p.fast.engine.get_animation_tick_stats().ticks_whole_style, ", whole styles copied ", p.fast.engine.get_animation_tick_stats().style_copies, " / ", p.whole.engine.get_animation_tick_stats().style_copies);
	CHECK(p.fast.engine.get_animation_tick_stats().ticks_in_place > 0);
	CHECK(p.fast.engine.get_animation_tick_stats().ticks_whole_style == 0);
	CHECK(p.fast.engine.get_animation_tick_stats().style_copies == 0);
	CHECK(p.whole.engine.get_animation_tick_stats().ticks_whole_style > 0);
	{
		// as it was, they took the whole-style path
		Before legacy;
		TestHtmlUIAnimateInPlace::Pair q("<div id=a></div><div id=b></div>", "#a { opacity: 1; width: 100px; transform: translateY(5px) } #b { opacity: 0.5 }");
		q.step(0.0);
		Page *qs[2] = { &q.fast, &q.whole };
		for (Page *page : qs) {
			page->engine.create_script_animation(page->dom, page->id("a"), kfs, timing, "x", error);
			page->update();
		}
		q.fast.engine.reset_animation_tick_stats();
		q.run({ 0.0, 0.1, 0.35, 0.6, 0.99 });
		MESSAGE("before: whole-style ticks ", q.fast.engine.get_animation_tick_stats().ticks_whole_style);
		CHECK(q.fast.engine.get_animation_tick_stats().ticks_whole_style > 0);
		CHECK(q.fast.engine.get_animation_tick_stats().ticks_in_place == 0);
	}
}

} // namespace TestHtmlUIAnimCost
