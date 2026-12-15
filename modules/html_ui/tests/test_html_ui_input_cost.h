/**************************************************************************/
/*  test_html_ui_input_cost.h                                             */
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
#include "core/string/print_string.h"
#include "tests/test_macros.h"

#include "modules/html_ui/tests/test_html_ui_perf.h"
#include "modules/html_ui/view/html_element.h"
#include "modules/html_ui/view/html_event.h"
#include "modules/html_ui/view/html_view.h"

// What one click costs HtmlView on the CPU, from the pointer event to the page's handler (the benchmark's "click: handler" row,
// task 203). HTML_UI_PERF_PROFILE=input_click with HTML_UI_PERF_PROFILE_OUT=<file> samples it for tests/perf_profile.py.

namespace TestHtmlUIInputCost {

using namespace HtmlUI;

struct Clicked : public Object {
	int count = 0;
	void on(const Ref<HtmlEvent> &p_event) { count++; }
};

static Ref<InputEventMouseButton> button(const Vector2 &p_pos, bool p_pressed) {
	Ref<InputEventMouseButton> e;
	e.instantiate();
	e->set_position(p_pos);
	e->set_global_position(p_pos);
	e->set_button_index(MouseButton::LEFT);
	e->set_pressed(p_pressed);
	if (p_pressed) {
		e->set_button_mask(MouseButtonMask::LEFT);
	}
	return e;
}

TEST_CASE("[HtmlUI][Perf][Input] a click reaches the page's handler") {
	HtmlView *view = memnew(HtmlView);
	view->set_size(Size2(800, 600));
	String html = "<style>body{margin:0} .b{width:100px;height:40px;position:absolute;left:40px;top:40px}</style>";
	for (int i = 0; i < 40; i++) {
		html += vformat("<div class='b' id='b%d' style='left:%dpx;top:%dpx'>b%d</div>", i, (i % 8) * 90, (i / 8) * 60, i);
	}
	view->load_html_string(html);
	view->update_now();
	view->process_frame_for_test(0.0);
	Clicked clicked;
	Ref<HtmlElement> target = view->get_element_by_id("b10");
	REQUIRE(target.is_valid());
	target->add_event_listener("click", callable_mp(&clicked, &Clicked::on));
	const Vector2 pos(190, 80); // inside #b10 (left 180, top 60, 100x40): y 100 is its bottom edge, outside
	auto one_click = [&]() {
		Ref<InputEventMouseMotion> mm;
		mm.instantiate();
		mm->set_position(pos);
		mm->set_global_position(pos);
		view->gui_input(mm);
		view->update_now();
		view->gui_input(button(pos, true));
		view->gui_input(button(pos, false));
	};
	for (int i = 0; i < 5; i++) {
		one_click();
	}
#if defined(__linux__) && !defined(__ANDROID__)
	if (OS::get_singleton()->get_environment("HTML_UI_PERF_PROFILE") == "input_click") {
		TestHtmlUIPerf::profile_fn([&](int) { one_click(); }, OS::get_singleton()->get_environment("HTML_UI_PERF_PROFILE_OUT"));
		memdelete(view);
		return;
	}
#endif
	CHECK(clicked.count == 5);
	LocalVector<double> press_release;
	for (int i = 0; i < 300; i++) {
		view->gui_input(button(pos, true)); // warm: not timed
		view->gui_input(button(pos, false));
		const uint64_t t0 = OS::get_singleton()->get_ticks_usec();
		view->gui_input(button(pos, true));
		view->gui_input(button(pos, false));
		press_release.push_back(double(OS::get_singleton()->get_ticks_usec() - t0));
	}
	CHECK(clicked.count == 5 + 600);
	print_line(vformat("click: press and release median %.1f us", TestHtmlUIPerf::Sample::median(press_release)));
	memdelete(view);
}

} // namespace TestHtmlUIInputCost
