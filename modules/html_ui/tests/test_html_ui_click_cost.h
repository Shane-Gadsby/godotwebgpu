/**************************************************************************/
/*  test_html_ui_click_cost.h                                             */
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
#include "tests/test_macros.h"

#include "modules/html_ui/view/html_element.h"
#include "modules/html_ui/view/html_event.h"
#include "modules/html_ui/view/html_view.h"

// A press on a focusable element does not run the style and layout pass for the :active it just set before the click reaches the page
// (HtmlView::_mouse_button() asks _focus_node() for the pass only when the page changed under it): the click's handler waits for
// nothing but the dispatch, and the next frame's pass draws the pressed look as before.

namespace TestHtmlUIClickCost {

using namespace HtmlUI;

struct Clicked : public Object {
	int count = 0;
	void on(const Ref<HtmlEvent> &p_event) { count++; }
};

struct Mutator : public Object {
	Ref<HtmlElement> target;
	void on(const Ref<HtmlEvent> &p_event) { target->set_attribute("title", "changed"); }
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

static void move_to(HtmlView *p_view, const Vector2 &p_pos) {
	Ref<InputEventMouseMotion> mm;
	mm.instantiate();
	mm->set_position(p_pos);
	mm->set_global_position(p_pos);
	p_view->gui_input(mm);
	p_view->update_now();
	p_view->process_frame_for_test(0.0); // the clock is the test's from here
	p_view->process_frame_for_test(2.0); // the hover transitions run out
	p_view->process_frame_for_test(0.0);
}

static int64_t passes(HtmlView *p_view) {
	return (int64_t)p_view->get_paint_stats()["updates"];
}

static HtmlView *make_view() {
	HtmlView *view = memnew(HtmlView);
	view->set_size(Size2(400, 300));
	view->load_html_string("<style>body{margin:0} button{position:absolute;left:20px;top:20px;width:100px;height:40px} button:active{background:red} #o{position:absolute;left:200px;top:20px}</style><button id='b'>Go</button><div id='o'>other</div>");
	view->update_now();
	return view;
}

TEST_CASE("[HtmlUI][Input][ClickCost] a press focuses the button without a pass of its own") {
	HtmlView *view = make_view();
	Clicked clicked;
	view->get_element_by_id("b")->add_event_listener("click", callable_mp(&clicked, &Clicked::on));
	const Vector2 pos(60, 40);
	move_to(view, pos);
	const int64_t before = passes(view);
	view->gui_input(button(pos, true));
	CHECK(passes(view) == before);
	CHECK(view->get_focused_node() == view->get_element_by_id("b")->get_node()); // focused all the same
	view->gui_input(button(pos, false));
	CHECK(clicked.count == 1);
	CHECK(passes(view) == before);
	view->process_frame_for_test(0.0); // the frame: the :active and :focus changes are drawn by it
	CHECK(passes(view) >= before + 1);
	memdelete(view);
}

TEST_CASE("[HtmlUI][Input][ClickCost] a pointerdown listener that changes the page still gets the pass before the focus") {
	HtmlView *view = make_view();
	Mutator mutator;
	mutator.target = view->get_element_by_id("o");
	view->get_element_by_id("b")->add_event_listener("pointerdown", callable_mp(&mutator, &Mutator::on));
	const Vector2 pos(60, 40);
	move_to(view, pos);
	const int64_t before = passes(view);
	view->gui_input(button(pos, true));
	CHECK(passes(view) == before + 1);
	CHECK(view->get_focused_node() == view->get_element_by_id("b")->get_node());
	memdelete(view);
}

TEST_CASE("[HtmlUI][Input][ClickCost] a change between the press and the release is in the layout the release hits") {
	HtmlView *view = make_view();
	Clicked clicked;
	view->get_element_by_id("b")->add_event_listener("click", callable_mp(&clicked, &Clicked::on));
	const Vector2 pos(60, 40);
	move_to(view, pos);
	view->gui_input(button(pos, true));
	// The page moves the button away from under the pointer before the button is released.
	view->get_element_by_id("b")->set_style("left", "300px");
	const int64_t before = passes(view);
	view->gui_input(button(pos, false));
	CHECK(passes(view) == before + 1); // the release asked for the pass
	CHECK(clicked.count == 0); // the pointer went up over something else: the click goes to the common ancestor, not the button
	memdelete(view);
}

} // namespace TestHtmlUIClickCost
