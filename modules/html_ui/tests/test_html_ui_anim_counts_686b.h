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
}

TEST_CASE("[HtmlUI][AnimCount686b] 10 elements animating transform, filter and shadow lists: allocations a frame") {
	Page p(leaves(10), "@keyframes l { from { transform: translate(0px, 0px) scale(1) rotate(0deg); filter: blur(0px) brightness(1); box-shadow: 0 0 0 0 #000000; text-shadow: 1px 1px 2px #ff0000 } to { transform: translate(40px, 10px) scale(1.5) rotate(30deg); filter: blur(4px) brightness(0.5); box-shadow: 2px 3px 4px 1px #336699, 5px 5px 0 #ff0000; text-shadow: 3px 3px 4px #00ff00 } } .c { width: 10px; height: 10px; animation: l 10s linear infinite }");
	const Counts c = run_frames(p, 0.0);
	MESSAGE("lists: allocations a frame ", c.allocs_per_frame, " (10 elements), restyled a frame ", c.restyled_per_frame, ", in place ticks ", c.stats.ticks_in_place);
}

TEST_CASE("[HtmlUI][AnimCount686b] 200 rows with view() timelines: ancestors walked a frame of scrolling") {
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
	memdelete(view);
}

} // namespace TestHtmlUIAnimCounts686b
