/**************************************************************************/
/*  test_html_ui_anim_counts_686b.h                                       */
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

#include "modules/html_ui/style/style_engine.h"
#include "modules/html_ui/tests/test_html_ui_event_cost.h"
#include "modules/html_ui/tests/test_html_ui_shader_css.h"
#include "modules/html_ui/tests/test_html_ui_style.h"
#include "modules/html_ui/view/html_view.h"
#include "modules/html_ui/view/html_view_scroll.h"

// Task 686, the second round: what an animated custom property (VAL-4), an animated transform, filter or shadow list (VAL-9) and a
// scroll-driven animation (VIEW-21) cost a frame, as counts: elements restyled, heap allocations (Memory::get_thread_alloc_calls()) and
// the ancestors walked to find a timeline's source. The figures before the change are in webgpu_notes/pending/686.md. Public API only
// where it can be, so the same file runs on the tree before the change and prints what it did there.

namespace Memory {
uint64_t get_thread_alloc_calls();
} // namespace Memory

namespace TestHtmlUIAnimCounts686b {

using namespace HtmlUI;
using TestHtmlUIStyle::Page;

// The code as it was before this task, for the span of a scope (what the "before" numbers of these tests are measured with).
struct Before {
	Before() { html_ui_set_animation_legacy_for_test(true); }
	~Before() { html_ui_set_animation_legacy_for_test(false); }
};

struct Counts {
	double restyled_per_frame = 0.0;
	double allocs_per_frame = 0.0;
	StyleEngine::AnimationTickStats stats;
};

// 20 frames of animate() and update() on a page, the way a view runs them: counted after three frames have settled it.
static Counts run_frames(Page &p, double p_start) {
	for (int i = 0; i < 3; i++) {
		p.engine.animate(p.dom, p.result, p_start + 0.016 * i);
		p.update();
	}
	p.engine.reset_animation_tick_stats();
	const uint64_t restyled0 = p.engine.get_restyled_element_count();
	const uint64_t allocs0 = Memory::get_thread_alloc_calls();
	for (int i = 0; i < 20; i++) {
		p.engine.animate(p.dom, p.result, p_start + 0.048 + 0.016 * i);
		p.update();
	}
	Counts c;
	c.allocs_per_frame = double(Memory::get_thread_alloc_calls() - allocs0) / 20.0;
	c.restyled_per_frame = double(p.engine.get_restyled_element_count() - restyled0) / 20.0;
	c.stats = p.engine.get_animation_tick_stats();
	return c;
}

static String leaves(int p_count) {
	String h;
	for (int i = 0; i < p_count; i++) {
		h += vformat("<div id=e%d class=c></div>", i);
	}
	return h;
}

TEST_CASE("[HtmlUI][AnimCount686b] 10 leaf elements animating a shader uniform and a typed custom property: restyles and allocations a frame") {
	Page p(leaves(10), "@property --n { syntax: '<number>'; inherits: false; initial-value: 0 } @keyframes u { from { --shader-p: 0; --shader-c: #ff0000; --n: 0 } to { --shader-p: 1; --shader-c: #0000ff; --n: 10 } } .c { width: 10px; height: 10px; animation: u 10s linear infinite }");
	const Counts c = run_frames(p, 0.0);
	MESSAGE("uniforms: restyled a frame ", c.restyled_per_frame, ", allocations a frame ", c.allocs_per_frame, ", whole styles built ", c.stats.style_constructions, ", copied ", c.stats.style_copies, ", diffs ", c.stats.style_diffs, ", keyframe builds ", c.stats.keyframe_builds);
	// (--n is not a uniform: it keeps the element on the style pass, which is the point of the next cases; what falls is the tick's own cost)
	CHECK(c.stats.style_constructions == 0);
	CHECK(c.stats.style_diffs == 0);
	CHECK(c.stats.keyframe_builds == 0);
	CHECK(c.stats.custom_lerp_builds == 0);
	CHECK(c.allocs_per_frame < 1200.0); // (2,370 before)
}

TEST_CASE("[HtmlUI][AnimCount686b] before: the same 10 elements on the whole-style tick, and 10 elements with a uniform and nothing else") {
	Before legacy;
	Page p(leaves(10), "@property --n { syntax: '<number>'; inherits: false; initial-value: 0 } @keyframes u { from { --shader-p: 0; --shader-c: #ff0000; --n: 0 } to { --shader-p: 1; --shader-c: #0000ff; --n: 10 } } .c { width: 10px; height: 10px; animation: u 10s linear infinite }");
	const Counts c = run_frames(p, 0.0);
	MESSAGE("before, uniforms and --n: restyled a frame ", c.restyled_per_frame, ", allocations a frame ", c.allocs_per_frame, ", whole styles built ", c.stats.style_constructions, ", copied ", c.stats.style_copies, ", diffs ", c.stats.style_diffs, ", keyframe builds ", c.stats.keyframe_builds);
	CHECK(c.restyled_per_frame == 10.0);
	CHECK(c.stats.style_constructions == 200);
	Page q(leaves(10), "@keyframes u { from { --shader-p: 0; --shader-c: #ff0000 } to { --shader-p: 1; --shader-c: #0000ff } } .c { width: 10px; height: 10px; animation: u 10s linear infinite }");
	const Counts d = run_frames(q, 0.0);
	MESSAGE("before, uniforms alone: restyled a frame ", d.restyled_per_frame, ", allocations a frame ", d.allocs_per_frame, ", whole styles built ", d.stats.style_constructions, ", copied ", d.stats.style_copies, ", diffs ", d.stats.style_diffs, ", keyframe builds ", d.stats.keyframe_builds);
	CHECK(d.restyled_per_frame == 10.0);
}

TEST_CASE("[HtmlUI][AnimCount686b] 10 elements with a uniform and nothing else: no style pass, no style built") {
	Page q(leaves(10), "@keyframes u { from { --shader-p: 0; --shader-c: #ff0000 } to { --shader-p: 1; --shader-c: #0000ff } } .c { width: 10px; height: 10px; animation: u 10s linear infinite }");
	const Counts d = run_frames(q, 0.0);
	MESSAGE("uniforms alone: restyled a frame ", d.restyled_per_frame, ", allocations a frame ", d.allocs_per_frame, ", whole styles built ", d.stats.style_constructions, ", copied ", d.stats.style_copies, ", diffs ", d.stats.style_diffs, ", keyframe builds ", d.stats.keyframe_builds, ", paint only ", d.stats.custom_paint_only);
	CHECK(d.restyled_per_frame == 0.0);
	CHECK(d.stats.custom_paint_only == 200);
	CHECK(d.stats.style_constructions == 0);
	CHECK(d.stats.style_copies == 0);
}

TEST_CASE("[HtmlUI][AnimCount686b] 10 elements animating transform, filter and shadow lists: allocations a frame") {
	Page p(leaves(10), "@keyframes l { from { transform: translate(0px, 0px) scale(1) rotate(0deg); filter: blur(0px) brightness(1); box-shadow: 0 0 0 0 #000000; text-shadow: 1px 1px 2px #ff0000 } to { transform: translate(40px, 10px) scale(1.5) rotate(30deg); filter: blur(4px) brightness(0.5); box-shadow: 2px 3px 4px 1px #336699, 5px 5px 0 #ff0000; text-shadow: 3px 3px 4px #00ff00 } } .c { width: 10px; height: 10px; animation: l 10s linear infinite }");
	const Counts c = run_frames(p, 0.0);
	MESSAGE("lists: allocations a frame ", c.allocs_per_frame, " (10 elements), restyled a frame ", c.restyled_per_frame, ", in place ticks ", c.stats.ticks_in_place);
	// A list is one block now (1 + log2 of its length before): four lists a frame for each of the 10 elements, and a few others.
	CHECK(c.allocs_per_frame <= 42.0); // (51 before)
}

TEST_CASE("[HtmlUI][AnimCount686b] 200 rows with view() timelines walk no ancestors on a frame of scrolling") {
	String h = "<style>body{margin:0} .s{height:20px;width:100px;opacity:.2;animation:r linear both;animation-timeline:view()} @keyframes r{from{opacity:.2}to{opacity:1}}</style>";
	for (int i = 0; i < 200; i++) {
		h += vformat("<div class='s'>%d</div>", i);
	}
	HtmlView *view = TestHtmlUIEventCost::make_view(h);
	for (int i = 0; i < 4; i++) {
		view->process_frame_for_test(0.016);
	}
	html_ui_reset_timeline_counts();
	for (int i = 0; i < 10; i++) {
		view->scroll_to(Vector2(0, 5.0f * (i + 1)), HtmlView::SCROLL_BEHAVIOR_INSTANT);
		view->process_frame_for_test(0.016);
	}
	const TimelineCounts t = html_ui_timeline_counts();
	MESSAGE("scroll-driven: sources looked up a frame ", double(t.resolves) / 10.0, ", ancestors walked a frame ", double(t.ancestor_steps) / 10.0, ", answered by a kept source ", t.cache_hits);
	CHECK(t.resolves == 2000);
	CHECK(t.ancestor_steps == 0); // (400 a frame before)
	CHECK(t.cache_hits == 2000);
	memdelete(view);
}

// ---- VAL-4: what moves a uniform ----

// The same page twice: the first as it is, the second on the whole-style tick (the reference). A style pass after each tick, as a view makes one.
struct UniformPair {
	Page fast;
	Page whole;
	UniformPair(const String &p_html, const String &p_css) :
			fast(p_html, p_css), whole(p_html, p_css) {
		whole.engine.set_animate_in_place(false);
	}
	// Ticks both at each time and demands the same custom properties and the same opacity from both; returns the elements the first restyled.
	uint64_t run(const Vector<double> &p_times, const Vector<String> &p_ids, const Vector<String> &p_props, double p_first = 0.0) {
		const uint64_t restyled0 = fast.engine.get_restyled_element_count();
		for (double t : p_times) {
			Page *pages[2] = { &fast, &whole };
			for (Page *page : pages) {
				page->engine.animate(page->dom, page->result, p_first + t);
				page->update();
			}
			for (const String &id : p_ids) {
				for (const String &prop : p_props) {
					CHECK_MESSAGE(fast.computed(id, prop) == whole.computed(id, prop), id, " ", prop, " at ", t, ": ", fast.computed(id, prop), " against ", whole.computed(id, prop));
				}
			}
		}
		return fast.engine.get_restyled_element_count() - restyled0;
	}
};

static Vector<double> frames(int p_count, double p_step = 0.05) {
	Vector<double> v;
	for (int i = 0; i < p_count; i++) {
		v.push_back(i * p_step);
	}
	return v;
}

static const char *UNIFORM_CSS = "@keyframes u { from { --shader-p: 0; --shader-c: #ff0000 } to { --shader-p: 1; --shader-c: #0000ff } }"
								 ".c { width: 10px; height: 10px; --shader-p: 0.5; animation: u 2s linear infinite }";

TEST_CASE("[HtmlUI][AnimCount686b] an animated uniform on an element with nothing below it is written to the style and repainted: no style pass") {
	UniformPair p(leaves(3), UNIFORM_CSS);
	p.run(frames(4), { "e0", "e1", "e2" }, { "--shader-p", "--shader-c" }); // (the first tick styles the element with the animated values)
	p.fast.engine.reset_animation_tick_stats();
	const uint64_t restyled = p.run(frames(30, 0.05), { "e0", "e1", "e2" }, { "--shader-p", "--shader-c" }, 0.2);
	const StyleEngine::AnimationTickStats s = p.fast.engine.get_animation_tick_stats();
	MESSAGE("uniform on leaves: restyled in 30 frames ", restyled, ", paint-only ticks ", s.custom_paint_only, ", style passes asked ", s.custom_restyles, ", whole styles built ", s.style_constructions);
	CHECK(restyled == 0);
	CHECK(s.custom_paint_only == 90);
	CHECK(s.custom_restyles == 0);
	CHECK(s.style_constructions == 0);
	CHECK(s.style_copies == 0);
	CHECK(p.fast.computed("e0", "--shader-p") != "0.5");
}

TEST_CASE("[HtmlUI][AnimCount686b] a uniform that something can read besides the painter still restyles the element") {
	const String readers[4] = {
		// an element below it inherits the uniform
		"<div id=e0 class=c><span id=in>x</span></div>",
		// its own width reads it through var()
		"<div id=e0 class=c style='width: calc(var(--shader-p) * 100px)'></div>",
		// a ::before inherits it
		"<div id=e0 class=c></div>",
		// a custom property that is not a uniform moves with it
		"<div id=e0 class=c></div>",
	};
	const String sheets[4] = {
		UNIFORM_CSS,
		UNIFORM_CSS,
		String(UNIFORM_CSS) + " .c::before { content: ''; display: block }",
		"@keyframes u { from { --shader-p: 0; --other: 1 } to { --shader-p: 1; --other: 5 } } .c { width: 10px; height: 10px; animation: u 2s linear infinite }",
	};
	for (int i = 0; i < 4; i++) {
		UniformPair p(readers[i], sheets[i]);
		p.run(frames(4), { "e0" }, { "--shader-p", "--other" });
		p.fast.engine.reset_animation_tick_stats();
		const uint64_t restyled = p.run(frames(10, 0.05), { "e0" }, { "--shader-p", "--other" }, 0.2);
		MESSAGE("a reader ", i, ": restyled in 10 frames ", restyled, ", paint-only ticks ", p.fast.engine.get_animation_tick_stats().custom_paint_only);
		CHECK(restyled > 0);
		CHECK(p.fast.engine.get_animation_tick_stats().custom_paint_only == 0);
	}
}

TEST_CASE("[HtmlUI][AnimCount686b] an animated custom property makes no keyframe styles when its element restyles, and matches its values once") {
	Page p(leaves(2), "@property --n { syntax: '<number>'; inherits: false; initial-value: 0 } @keyframes u { from { --shader-p: 0; --n: 0 } to { --shader-p: 1; --n: 10 } } .c { width: 10px; animation: u 2s linear infinite } .c.x { cursor: pointer }");
	for (int i = 0; i < 4; i++) {
		p.engine.animate(p.dom, p.result, 0.05 * i);
		p.update();
	}
	p.engine.reset_animation_tick_stats();
	const uint64_t matches0 = css_syntax_lerp_set_count();
	for (int i = 0; i < 10; i++) {
		p.engine.animate(p.dom, p.result, 0.3 + 0.05 * i);
		p.update();
	}
	p.set_attr("e0", "class", "c x"); // an unrelated restyle of an element that animates
	const StyleEngine::AnimationTickStats s = p.engine.get_animation_tick_stats();
	MESSAGE("customs: pairs matched in 10 frames ", s.custom_lerp_builds, " (", css_syntax_lerp_set_count() - matches0, " matches), values mixed from one ", s.custom_lerp_ticks, ", keyframe builds ", s.keyframe_builds, ", serialisations ", s.custom_serialisations);
	CHECK(s.custom_lerp_builds == 0);
	CHECK(s.custom_lerp_ticks >= 40); // (a tick, and the style pass after it that works the animated values out again)
	CHECK(s.keyframe_builds == 0);
	CHECK(s.custom_serialisations == 0);
	CHECK(css_syntax_lerp_set_count() - matches0 == 0);
}

TEST_CASE("[HtmlUI][AnimCount686b] before: a tick matched the pair, and built the keyframes again on a restyle") {
	Before legacy;
	Page p(leaves(2), "@property --n { syntax: '<number>'; inherits: false; initial-value: 0 } @keyframes u { from { --shader-p: 0; --n: 0 } to { --shader-p: 1; --n: 10 } } .c { width: 10px; animation: u 2s linear infinite } .c.x { cursor: pointer }");
	for (int i = 0; i < 4; i++) {
		p.engine.animate(p.dom, p.result, 0.05 * i);
		p.update();
	}
	p.engine.reset_animation_tick_stats();
	for (int i = 0; i < 10; i++) {
		p.engine.animate(p.dom, p.result, 0.3 + 0.05 * i);
		p.update();
	}
	p.set_attr("e0", "class", "c x");
	const StyleEngine::AnimationTickStats s = p.engine.get_animation_tick_stats();
	MESSAGE("before: pairs matched in 10 frames ", s.custom_lerp_builds, ", keyframe builds ", s.keyframe_builds, ", serialisations ", s.custom_serialisations);
	CHECK(s.custom_lerp_builds >= 40);
	CHECK(s.custom_lerp_ticks == 0);
	CHECK(s.keyframe_builds > 0);
	CHECK(s.custom_serialisations > 0);
}

TEST_CASE("[HtmlUI][AnimCount686b] a transition of a uniform ticks the same on a leaf as on the whole-style path") {
	UniformPair p("<div id=e0 class=c></div>", ".c { width: 10px; --shader-p: 0; --shader-v: 1 2; transition: --shader-p 1s linear, --shader-v 1s ease } .c.on { --shader-p: 1; --shader-v: 5 10 }");
	p.run(frames(2), { "e0" }, { "--shader-p", "--shader-v" });
	for (Page *page : { &p.fast, &p.whole }) {
		page->set_attr("e0", "class", "c on");
	}
	p.fast.engine.reset_animation_tick_stats();
	const uint64_t restyled = p.run(frames(25, 0.05), { "e0" }, { "--shader-p", "--shader-v" }, 0.1);
	MESSAGE("transition of uniforms: restyled in 25 frames ", restyled, ", paint-only ticks ", p.fast.engine.get_animation_tick_stats().custom_paint_only);
	CHECK(p.fast.engine.get_animation_tick_stats().custom_paint_only > 0);
	CHECK(p.fast.computed("e0", "--shader-p") == "1");
}

TEST_CASE("[HtmlUI][AnimCount686b] an animated uniform reaches the shader of a leaf every frame and records nothing again") {
	const String shader = TestHtmlUIShaderCss::write_shader("686b.gdshader", TestHtmlUIShaderCss::ALL_KINDS);
	HtmlView *view = TestHtmlUIShaderCss::make_view("<style>@keyframes sweep { from { --shader-progress: 0 } to { --shader-progress: 1 } } #a{width:100px;height:40px;animation:sweep 1s linear both;background-image:shader(url(" + shader + "))}</style><div id=a></div><p>text</p>", String(), Size2(400, 300), true);
	view->process_frame_for_test(0.0);
	view->process_frame_for_test(0.016);
	float last = -1.0f;
	for (int i = 0; i < 8; i++) {
		view->process_frame_for_test(0.1);
		const float v = TestHtmlUIShaderCss::find_param(view->get_display_list().materials[0], "progress")->value;
		CHECK(v > last);
		last = v;
		CHECK(view->get_painter().get_stats().created == 0);
	}
	CHECK(last == doctest::Approx(0.9f).epsilon(0.1));
	memdelete(view);
}

// ---- VIEW-21: the source of a scroll-driven animation ----

static String timeline_page(int p_rows) {
	String h = "<style>body{margin:0} #w{width:300px} #w.scroll{overflow-y:auto;height:150px} .s{height:20px;width:100px;opacity:.2;animation:r linear both;animation-timeline:view()} @keyframes r{from{opacity:.2}to{opacity:1}}</style><div id='w'>";
	for (int i = 0; i < p_rows; i++) {
		h += vformat("<div class='s' id='s%d'>%d</div>", i, i);
	}
	return h + "</div>";
}

// The opacities of some rows, written as text, after the same scrolls and edits made to a view whose lookups are kept (the first) or are not
// (the second, `Before`).
static String timeline_run(bool p_legacy) {
	html_ui_set_animation_legacy_for_test(p_legacy);
	HtmlView *view = TestHtmlUIEventCost::make_view(timeline_page(60));
	String out;
	const auto sample = [&](const String &p_note) {
		for (int i = 0; i < 4; i++) {
			view->process_frame_for_test(0.016);
		}
		out += p_note + ":";
		for (int row : { 0, 5, 12, 25, 40 }) {
			out += " " + String(view->get_computed_style(view->get_element_by_id(vformat("s%d", row)), "opacity"));
		}
		out += "\n";
	};
	sample("at rest");
	for (float y : { 30.0f, 200.0f, 600.0f }) {
		view->scroll_to(Vector2(0, y), HtmlView::SCROLL_BEHAVIOR_INSTANT);
		sample(vformat("document scrolled to %d", int(y)));
	}
	view->get_element_by_id("w")->set_attribute("class", "scroll"); // the rows now have a scroller of their own
	sample("w scrolls");
	view->get_element_by_id("w")->scroll_to(Vector2(0, 260), HtmlView::SCROLL_BEHAVIOR_INSTANT);
	sample("w scrolled to 260");
	view->get_element_by_id("s3")->set_attribute("style", "height: 90px"); // the layout moves every box below it
	sample("a row grew");
	view->get_element_by_id("w")->set_attribute("class", "");
	sample("w does not scroll");
	memdelete(view);
	html_ui_set_animation_legacy_for_test(false);
	return out;
}

TEST_CASE("[HtmlUI][AnimCount686b] a scroll-driven animation keeps its source: the same opacities as looking it up every frame, through scrolls and edits that move it") {
	const String kept = timeline_run(false);
	const String looked_up = timeline_run(true);
	CHECK_MESSAGE(kept == looked_up, "kept:\n", kept, "looked up:\n", looked_up);
}

} // namespace TestHtmlUIAnimCounts686b
