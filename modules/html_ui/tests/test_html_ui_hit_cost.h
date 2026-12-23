/**************************************************************************/
/*  test_html_ui_hit_cost.h                                               */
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

#include "core/input/input_event.h"
#include "core/os/os.h"
#include "tests/test_macros.h"

#include "modules/html_ui/view/html_element.h"
#include "modules/html_ui/view/html_view.h"

// Task 705: a mouse move hit-tests once, and no frame of an animation rebuilds the per-box table hit testing prunes by. Counters:
// LayoutTree::hit_test_count and hit_special_rebuilds. And the other half of the promise: the pruned test stays equal to the full one while
// styles and animations give boxes a transform, a fixed position or a hover transform.

namespace TestHtmlUIHitCost {

using namespace HtmlUI;

static Ref<InputEventMouseMotion> motion(const Vector2 &p_pos) {
	Ref<InputEventMouseMotion> mm;
	mm.instantiate();
	mm->set_position(p_pos);
	mm->set_global_position(p_pos);
	return mm;
}

// What Godot does for a mouse move: asks has_point() to find the Control under the pointer, then delivers the event to it.
static void godot_mouse_move(HtmlView *p_view, const Vector2 &p_pos) {
	p_view->has_point_for_test(p_pos);
	p_view->gui_input(motion(p_pos));
}

static String rows_page(int p_rows, bool p_spinner) {
	String html = "<style>body{margin:0} .row{height:20px;width:300px;background:#eee;border-bottom:1px solid #ccc} .row:hover{background:#cde}";
	if (p_spinner) {
		html += "@keyframes spin{to{transform:rotate(360deg)}} #sp{position:absolute;left:340px;top:10px;width:30px;height:30px;background:red;animation:spin 1s linear infinite}";
	}
	html += "</style>";
	if (p_spinner) {
		html += "<div id=sp></div>";
	}
	for (int i = 0; i < p_rows; i++) {
		html += "<div class=row id=r" + itos(i) + ">row " + itos(i) + "</div>";
	}
	return html;
}

static HtmlView *make_rows_view(int p_rows, bool p_spinner) {
	HtmlView *view = memnew(HtmlView);
	view->set_size(Size2(400, 600));
	view->set_manual_clock(true);
	view->load_html_string(rows_page(p_rows, p_spinner));
	view->update_now();
	view->process_frame_for_test(0.0);
	return view;
}

static int hovered_rows(HtmlView *p_view, int p_rows) {
	int n = 0;
	for (int i = 0; i < p_rows; i++) {
		n += (p_view->get_dom().get(p_view->get_element_by_id("r" + itos(i))->get_node()).state & STATE_HOVER) ? 1 : 0;
	}
	return n;
}

TEST_CASE("[HtmlUI][Input][HitCost] a mouse move on a still page hit-tests once") {
	HtmlView *view = make_rows_view(300, false);
	const LayoutTree &tree = view->get_layout_tree();
	const int moves = 30;
	const uint32_t tests_before = tree.hit_test_count;
	for (int i = 0; i < moves; i++) {
		view->process_frame_for_test(0.016);
		godot_mouse_move(view, Vector2(20 + (i % 7) * 30, 5 + i * 17));
	}
	const uint32_t tests = tree.hit_test_count - tests_before;
	CHECK_MESSAGE(tests <= (uint32_t)moves, tests, " hit tests for ", moves, " mouse moves");
	CHECK(hovered_rows(view, 300) == 1); // the moves did something
	memdelete(view);
}

TEST_CASE("[HtmlUI][Input][HitCost] a mouse move on a page where something animates hit-tests once and rebuilds nothing") {
	HtmlView *view = make_rows_view(300, true);
	REQUIRE(view->is_animating_for_test());
	const LayoutTree &tree = view->get_layout_tree();
	const int moves = 30;
	godot_mouse_move(view, Vector2(10, 10)); // (the first test may build the table)
	const uint32_t tests_before = tree.hit_test_count;
	const uint32_t rebuilds_before = tree.hit_special_rebuilds;
	for (int i = 0; i < moves; i++) {
		view->process_frame_for_test(0.016);
		godot_mouse_move(view, Vector2(20 + (i % 7) * 30, 5 + i * 17));
	}
	const uint32_t tests = tree.hit_test_count - tests_before;
	const uint32_t rebuilds = tree.hit_special_rebuilds - rebuilds_before;
	CHECK_MESSAGE(tests <= (uint32_t)moves, tests, " hit tests for ", moves, " mouse moves");
	CHECK_MESSAGE(rebuilds == 0, rebuilds, " rebuilds of the pruning table over ", moves, " animated frames");
	CHECK(hovered_rows(view, 300) == 1);
	memdelete(view);
}

// What the pruning table must stay equal to: a hit test that visits every child. Styles gain and lose a transform, a fixed position and
// a hover transform, and animations give a box one that its style never had, while the grid of points is asked after each step.
static int pruned_vs_full_mismatches(HtmlView *p_view, uint32_t p_stamp, bool p_frozen = false) {
	LayoutTree &tree = const_cast<LayoutTree &>(p_view->get_layout_tree());
	int mismatches = 0;
	if (p_frozen && tree.hit_special.size() == tree.boxes.size()) {
		// The control: the table is kept as it was first built, whatever the layout and the styles do (what no key moving would give).
		tree.hit_key_layout = tree.layout_stamp;
		tree.hit_key_style = p_stamp;
		tree.hit_key_boxes = tree.boxes.size();
	}
	for (float y = 3; y < 300; y += 14) {
		for (float x = 3; x < 400; x += 14) {
			tree.hit_pruning = true;
			const BoxId pruned = tree.hit_test(Vector2(x, y), p_stamp);
			tree.hit_pruning = false;
			const BoxId full = tree.hit_test(Vector2(x, y), p_stamp);
			tree.hit_pruning = true;
			mismatches += pruned != full ? 1 : 0;
		}
	}
	return mismatches;
}

static int run_pruning_steps(bool p_frozen) {
	const int boxes = 40;
	String html = "<style>body{margin:0} .c{position:relative;width:400px} .b{width:60px;height:40px;margin:2px;display:inline-block;background:#ccc} .m{transform:translate(120px,50px)} .f{position:fixed;left:200px;top:100px} "
				  ".s{animation:slide 0.5s linear infinite alternate} @keyframes slide{from{transform:translate(0,0)} to{transform:translate(100px,30px)}} .t:hover{transform:scale(2)} .v{backface-visibility:hidden;transform:rotateY(10deg)} "
				  ".a{animation:appear 1s linear forwards} @keyframes appear{0%{width:60px} 50%{transform:translate(0,60px)} 100%{transform:translate(0,90px)}}</style><div class=c>";
	for (int i = 0; i < boxes; i++) {
		html += "<div class=b id=b" + itos(i) + "></div>";
	}
	html += "</div>";
	HtmlView *view = memnew(HtmlView);
	view->set_size(Size2(420, 320));
	view->set_manual_clock(true);
	view->load_html_string(html);
	view->update_now();
	Vector<String> classes;
	classes.resize(boxes);
	const char *names[] = { "m", "f", "s", "t", "v", "a" };
	uint32_t seed = 12345;
	int mismatches = 0;
	for (int step = 0; step < 150; step++) {
		seed = seed * 1664525u + 1013904223u;
		const int op = (seed >> 16) % 10;
		const int box = (seed >> 8) % boxes;
		if (op < 6) {
			const String name = names[op];
			String &c = classes.write[box];
			const Vector<String> have = c.split(" ", false);
			String next;
			bool found = false;
			for (const String &h : have) {
				if (h == name) {
					found = true;
				} else {
					next += (next.is_empty() ? "" : " ") + h;
				}
			}
			if (!found) {
				next += (next.is_empty() ? "" : " ") + name;
			}
			c = next;
			view->get_element_by_id("b" + itos(box))->set_attribute("class", "b" + String(next.is_empty() ? "" : " ") + next);
		} else {
			// onto the middle of a box: where a hover transform (scale) moves what is hit without a layout
			const LayoutTree &tree = view->get_layout_tree();
			godot_mouse_move(view, tree.boxes[tree.node_to_box[view->get_element_by_id("b" + itos((seed >> 12) % boxes))->get_node()]].border_rect.get_center());
		}
		view->update_now();
		view->process_frame_for_test(0.05 + ((seed >> 20) % 5) * 0.1);
		mismatches += pruned_vs_full_mismatches(view, view->get_style_engine().get_hit_stamp(), p_frozen);
	}
	memdelete(view);
	return mismatches;
}

TEST_CASE("[HtmlUI][Input][HitCost] the pruned hit test stays equal to the full one while styles and animations give boxes transforms") {
	CHECK(run_pruning_steps(false) == 0);
}

TEST_CASE("[HtmlUI][Input][HitCost] the check can fail: a table that is not rebuilt when a style gives a box a transform gives other answers") {
	CHECK(run_pruning_steps(true) > 0);
}

// The timing job of task 705 (bq, machine media). Set HTMLUI_BENCH=1 to run it for real: it prints `BENCH705 {...}`, microseconds, the median of
// the rounds, of one mouse move (has_point(), then the event) on a page of about 3,000 boxes, still and with one CSS animation running; and the
// counts over the animated rounds. Without it a few rounds run as a test.
TEST_CASE("[HtmlUI][Input][HitBench] benchmark: a mouse move on a large page, still and with an animation (task 705)") {
	const bool real = OS::get_singleton()->has_environment("HTMLUI_BENCH");
	const int rounds = real ? 300 : 4;
	const auto elapsed = [](uint64_t p_from) { return double(OS::get_singleton()->get_ticks_usec() - p_from); };
	double hit_still = 0, hit_anim = 0;
	uint32_t anim_rebuilds = 0, anim_tests = 0;
	for (int animated = 0; animated < 2; animated++) {
		HtmlView *view = make_rows_view(3000, animated == 1);
		const LayoutTree &tree = view->get_layout_tree();
		Vector<double> times;
		godot_mouse_move(view, Vector2(10, 10));
		const uint32_t tests_before = tree.hit_test_count;
		const uint32_t rebuilds_before = tree.hit_special_rebuilds;
		for (int i = 0; i < rounds + 10; i++) {
			view->process_frame_for_test(0.016);
			const Vector2 at(20 + (i % 7) * 30, 5 + (i % 40) * 17);
			const uint64_t t = OS::get_singleton()->get_ticks_usec();
			godot_mouse_move(view, at);
			if (i >= 10) {
				times.push_back(elapsed(t));
			}
		}
		times.sort();
		(animated ? hit_anim : hit_still) = times[times.size() / 2];
		if (animated) {
			anim_rebuilds = tree.hit_special_rebuilds - rebuilds_before;
			anim_tests = tree.hit_test_count - tests_before;
		}
		memdelete(view);
	}
	if (real) {
		print_line(vformat("BENCH705 {\"hit_still\":{\"p50\":%d},\"hit_anim\":{\"p50\":%d},\"anim_rebuilds\":%d,\"anim_tests\":%d}", (int64_t)hit_still, (int64_t)hit_anim, (int64_t)anim_rebuilds, (int64_t)anim_tests));
	}
	CHECK(anim_tests > 0);
}

} // namespace TestHtmlUIHitCost
