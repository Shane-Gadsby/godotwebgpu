/**************************************************************************/
/*  test_html_ui_frame_cost.h                                             */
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

#include "core/config/project_settings.h"
#include "core/os/os.h"
#include "tests/test_macros.h"

#include "modules/html_ui/tests/test_html_ui_event_cost.h"
#include "modules/html_ui/view/form_controls.h"
#include "modules/html_ui/view/html_screens.h"
#include "modules/html_ui/view/html_view.h"

// Task 722 (the fixed costs of a frame). Counted: how often an idle focused view looks its input actions up, how often a touch drag and a
// layout read a project setting from the ProjectSettings table, and which screens of a stack are still drawn and updated under a screen
// that covers them.

namespace TestHtmlUIFrameCost {

using namespace HtmlUI;

static HtmlView *make_view(const String &p_html) {
	return TestHtmlUIEventCost::make_view(p_html);
}

TEST_CASE("[HtmlUI][FrameCost][SceneTree] an idle view with the focus does not look its input actions up every frame") {
	HtmlView *view = make_view("<button id='a'>a</button><button id='b'>b</button>");
	view->get_element_by_id("a")->focus();
	view->process_frame_for_test(0.016);
	const uint64_t before = HtmlView::get_input_action_checks_for_test();
	const int frames = 100;
	for (int i = 0; i < frames; i++) {
		view->process_frame_for_test(0.016);
	}
	MESSAGE("idle frames ", frames, ": input action look-ups ", HtmlView::get_input_action_checks_for_test() - before);
	CHECK(HtmlView::get_input_action_checks_for_test() - before == 0);
	memdelete(view);
}

TEST_CASE("[HtmlUI][FrameCost] a touch drag and a layout read project settings once, and a changed setting is seen at once") {
	HtmlView *view = make_view(TestHtmlUIEventCost::PAGE);
	TestHtmlUIEventCost::drag_by_touch(view, 20); // the first drag reads each setting it needs
	const uint64_t before = interaction_setting_reads_for_test();
	TestHtmlUIEventCost::drag_by_touch(view, 20);
	MESSAGE("a 20 step touch drag: project settings read ", interaction_setting_reads_for_test() - before);
	CHECK(interaction_setting_reads_for_test() - before == 0);

	String boxes;
	for (int i = 0; i < 10; i++) {
		boxes += vformat("<div style='overflow:auto;height:40px;width:100px'><div style='height:200px'>%d</div></div>", i);
	}
	HtmlView *list = make_view(boxes);
	const uint64_t before_layout = interaction_setting_reads_for_test();
	for (int i = 0; i < 5; i++) {
		list->set_size(Size2(400 + i, 300));
		list->update_now();
	}
	MESSAGE("5 layouts of 10 scroll containers: project settings read ", interaction_setting_reads_for_test() - before_layout);
	CHECK(interaction_setting_reads_for_test() - before_layout == 0);
	memdelete(list);

	// A project that changes a setting at run time still reaches the next drag: with a touch slop of 500 px a 60 px drag scrolls nothing.
	Ref<HtmlElement> s = view->get_element_by_id("s");
	ProjectSettings *ps = ProjectSettings::get_singleton();
	const Variant slop = ps->get_setting("html_ui/gestures/touch_slop");
	for (int i = 0; i < 80; i++) {
		view->process_frame_for_test(0.1); // the fling of the drags above is over
	}
	const float start = s->get_scroll_position().y;
	TestHtmlUIEventCost::drag_by_touch(view, 20);
	CHECK(Math::abs(s->get_scroll_position().y - start) > 30.0f); // the normal slop: it scrolled (the drag runs 60 px up)
	ps->set_setting("html_ui/gestures/touch_slop", 500.0);
	for (int i = 0; i < 80; i++) {
		view->process_frame_for_test(0.1);
	}
	const float at = s->get_scroll_position().y;
	TestHtmlUIEventCost::drag_by_touch(view, 20);
	CHECK(Math::abs(s->get_scroll_position().y - at) < 10.0f); // the slop of 500 px is read again: the drag stays a tap
	ps->set_setting("html_ui/gestures/touch_slop", slop);
	memdelete(view);
}

static Ref<HtmlDocument> screen_doc(const String &p_background) {
	Ref<HtmlDocument> d;
	d.instantiate();
	d->set_source("<style>html,body{margin:0;background:" + p_background + "}</style><button>b</button>");
	return d;
}

// Pushes a screen and gives its view the whole stack, as the stack's anchors do once it is in the tree (here it is not, so nothing lays it out).
static HtmlView *push_filling(HtmlScreenStack *p_stack, const Ref<HtmlDocument> &p_doc, const Dictionary &p_options = Dictionary()) {
	HtmlView *v = p_stack->push(p_doc, p_options);
	REQUIRE(v != nullptr);
	v->set_position(Point2());
	v->set_size(p_stack->get_size());
	return v;
}

static void settle(HtmlScreenStack *p_stack) {
	for (int i = 0; i < 4; i++) {
		p_stack->process_for_test(0.016);
	}
}

TEST_CASE("[HtmlUI][FrameCost] screens under an opaque screen that fills the stack are not drawn or updated") {
	HtmlScreenStack *stack = memnew(HtmlScreenStack);
	stack->set_size(Size2(400, 300));
	HtmlView *hud = push_filling(stack, screen_doc("transparent"));
	settle(stack);
	HtmlView *menu = push_filling(stack, screen_doc("#123456"));
	settle(stack);
	HtmlView *pause = push_filling(stack, screen_doc("#654321"));
	settle(stack);
	MESSAGE("three screens, the upper two opaque: visible ", hud->is_visible(), menu->is_visible(), pause->is_visible());
	CHECK_FALSE(hud->is_visible());
	CHECK_FALSE(menu->is_visible());
	CHECK(pause->is_visible());
	// The top one leaves: what it covered shows again at once.
	stack->pop();
	CHECK(menu->is_visible());
	CHECK_FALSE(hud->is_visible()); // the menu covers it

	// A screen smaller than the stack covers nothing, opaque or not.
	HtmlScreenStack *s3 = memnew(HtmlScreenStack);
	s3->set_size(Size2(400, 300));
	HtmlView *low = push_filling(s3, screen_doc("transparent"));
	settle(s3);
	HtmlView *small_view = s3->push(screen_doc("#abcdef"));
	small_view->set_size(Size2(80, 60));
	settle(s3);
	CHECK(low->is_visible());
	memdelete(s3);

	// A screen that is see-through, or one that asked for hide_below: false, covers nothing.
	HtmlScreenStack *s2 = memnew(HtmlScreenStack);
	s2->set_size(Size2(400, 300));
	HtmlView *a = push_filling(s2, screen_doc("transparent"));
	settle(s2);
	HtmlView *b = push_filling(s2, screen_doc("rgba(0,0,0,0.5)"));
	settle(s2);
	CHECK(a->is_visible());
	Dictionary keep;
	keep["hide_below"] = false;
	HtmlView *c = push_filling(s2, screen_doc("#fff"), keep);
	settle(s2);
	CHECK(a->is_visible());
	CHECK(b->is_visible());
	CHECK(c->is_visible());
	// Asking for it still hides below a screen that is not opaque.
	Dictionary force;
	force["hide_below"] = true;
	HtmlView *d = push_filling(s2, screen_doc("transparent"), force);
	settle(s2);
	CHECK_FALSE(c->is_visible());
	CHECK(d->is_visible());
	memdelete(s2);
	memdelete(stack);
}

// Idle frame cost (tasks 722 and 726): what a frame costs when nothing changes on a HUD page, on a page whose focused text field blinks its
// caret, and on a form page where one field is typed into and the page is scrolled. Set HTMLUI_BENCH=1 to run it for real (it prints
// `BENCH {...}`: microseconds a round, median and 90th percentile); without it a few rounds run.
TEST_CASE("[HtmlUI][FrameCost][FrameBench] benchmark: an idle HUD, a blinking caret and a form page (tasks 722 and 726)") {
	const bool real = OS::get_singleton()->has_environment("HTMLUI_BENCH");
	String hud = "<style>body{margin:0;font:14px sans-serif} .row{height:24px;display:flex;gap:4px} .row b{width:60px}</style><div id='hud'>";
	for (int i = 0; i < 120; i++) {
		hud += vformat("<div class='row'><b>%d</b><i>item %d</i><span>score</span></div>", i, i);
	}
	hud += "</div><button id='a'>a</button>";
	HtmlView *hud_view = make_view(hud);
	hud_view->get_element_by_id("a")->focus();

	String fields = "<style>body{margin:0;font:14px sans-serif} input,textarea,select{display:block;width:300px;height:24px;margin:2px 0;box-sizing:border-box}</style><form id='f'>";
	for (int i = 0; i < 40; i++) {
		fields += vformat("<input id='t%d' type='text' value='field %d' placeholder='p'>", i, i);
	}
	for (int i = 0; i < 10; i++) {
		fields += vformat("<input type='radio' name='g%d' value='x'><input type='radio' name='g%d' value='y'>", i % 3, i % 3);
	}
	fields += "<input id='p' type='text' pattern='[a-z]+' required><select id='sel'><option>A<option>B</select></form><ul id='list'></ul>";
	HtmlView *caret_view = make_view(fields);
	caret_view->get_forms().set_caret_blink_enabled(true);
	caret_view->get_element_by_id("t3")->focus();
	caret_view->process_frame_for_test(0.016);
	HtmlView *form_view = make_view(fields);
	form_view->get_forms().set_caret_blink_enabled(true);
	form_view->get_element_by_id("p")->focus();
	form_view->process_frame_for_test(0.016);

	const int rounds = real ? 41 : 3;
	const int warmup = real ? 5 : 1;
	Vector<double> hud_times, caret_times, form_times;
	const auto elapsed = [](uint64_t p_start) { return (double)(OS::get_singleton()->get_ticks_usec() - p_start); };
	for (int round = 0; round < rounds; round++) {
		uint64_t t = OS::get_singleton()->get_ticks_usec();
		for (int i = 0; i < 120; i++) {
			hud_view->process_frame_for_test(0.016); // two seconds of nothing happening
		}
		const double t_hud = elapsed(t);
		t = OS::get_singleton()->get_ticks_usec();
		for (int i = 0; i < 20; i++) {
			caret_view->process_frame_for_test(0.54); // ten seconds of the caret on and off
		}
		const double t_caret = elapsed(t);
		t = OS::get_singleton()->get_ticks_usec();
		for (int i = 0; i < 10; i++) {
			const char32_t c = U'a' + (i % 26);
			Ref<InputEventKey> k;
			k.instantiate();
			k->set_keycode((Key)((int)Key::A + (c - U'a')));
			k->set_unicode(c);
			k->set_pressed(true);
			form_view->gui_input(k);
			form_view->process_frame_for_test(0.016);
			form_view->get_element_by_id("list")->set_inner_html(vformat("<li>row %d</li>", i)); // a list that changes beside the form
			form_view->process_frame_for_test(0.016);
		}
		const double t_form = elapsed(t);
		form_view->get_element_by_id("p")->set_attribute("value", "");
		form_view->process_frame_for_test(0.016);
		if (round >= warmup) {
			hud_times.push_back(t_hud);
			caret_times.push_back(t_caret);
			form_times.push_back(t_form);
		}
	}
	if (real) {
		const auto p50 = [](Vector<double> &p_values) {
			p_values.sort();
			return (int64_t)p_values[p_values.size() / 2];
		};
		const auto p90 = [](Vector<double> &p_values) {
			return (int64_t)p_values[p_values.size() * 9 / 10];
		};
		print_line(vformat("BENCH {\"hud\":{\"p50\":%d,\"p90\":%d},\"caret\":{\"p50\":%d,\"p90\":%d},\"form\":{\"p50\":%d,\"p90\":%d}}",
				p50(hud_times), p90(hud_times), p50(caret_times), p90(caret_times), p50(form_times), p90(form_times)));
	}
	memdelete(hud_view);
	memdelete(caret_view);
	memdelete(form_view);
}

} // namespace TestHtmlUIFrameCost
