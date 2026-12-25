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
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
#include "tests/test_macros.h"
#include "tests/test_tools.h"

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

struct Counter : public Object {
	int count = 0;
	HtmlView *view = nullptr;
	Callable add_on_first; // pointerdown: adds a mousedown listener
	Callable added;
	void on(const Ref<HtmlEvent> &p_event) { count++; }
	void on_add(const Ref<HtmlEvent> &p_event) {
		count++;
		if (view && added.is_valid()) {
			view->get_element_by_id("b")->add_event_listener("mousedown", added);
			added = Callable();
		}
	}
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

static uint32_t click_events(HtmlView *p_view, const Vector2 &p_pos) {
	const uint32_t before = p_view->get_mouse_events_made_for_test();
	p_view->gui_input(button(p_pos, true));
	p_view->gui_input(button(p_pos, false));
	return p_view->get_mouse_events_made_for_test() - before;
}

TEST_CASE("[HtmlUI][Input][ClickEvents] a click nothing listens to builds no event and still does what a click does") {
	HtmlView *view = memnew(HtmlView);
	view->set_size(Size2(400, 300));
	view->load_html_string("<style>body{margin:0} #c{position:absolute;left:20px;top:20px;width:30px;height:30px}</style><input id='c' type='checkbox'>");
	view->update_now();
	const Vector2 pos(30, 30);
	move_to(view, pos);
	const uint32_t first = click_events(view, pos);
	CHECK(first == 0);
	CHECK(view->get_element_by_id("c")->is_checked()); // the default action ran
	CHECK(view->get_focused_node() == view->get_element_by_id("c")->get_node()); // and so did the focus
	CHECK(click_events(view, pos) == 0);
	memdelete(view);
}

TEST_CASE("[HtmlUI][Input][ClickEvents] only the types something listens to are built") {
	HtmlView *view = make_view();
	Clicked clicked;
	const Vector2 pos(60, 40);
	move_to(view, pos);
	CHECK(click_events(view, pos) == 0);
	view->get_element_by_id("b")->add_event_listener("click", callable_mp(&clicked, &Clicked::on));
	CHECK(click_events(view, pos) == 1); // the click; not the press and release events
	CHECK(clicked.count == 1);
	view->get_element_by_id("b")->remove_event_listener("click", callable_mp(&clicked, &Clicked::on));
	CHECK(click_events(view, pos) == 0);
	CHECK(clicked.count == 1);
	memdelete(view);
}

TEST_CASE("[HtmlUI][Input][ClickEvents] a listener on an ancestor, capturing or not, counts") {
	HtmlView *view = make_view();
	Clicked up, down;
	const Vector2 pos(60, 40);
	move_to(view, pos);
	view->get_element_by_id("o")->add_event_listener("mouseup", callable_mp(&up, &Clicked::on)); // another element: the type is listened to
	CHECK(click_events(view, pos) == 1);
	CHECK(up.count == 0); // (it is not on the path)
	Ref<HtmlElement> body = view->get_element_by_id("b")->get_parent();
	REQUIRE(body.is_valid());
	body->add_event_listener("pointerdown", callable_mp(&down, &Clicked::on), true);
	CHECK(click_events(view, pos) == 2);
	CHECK(down.count == 1);
	memdelete(view);
}

TEST_CASE("[HtmlUI][Input][ClickEvents] a listener added while the click runs gets the events after it") {
	HtmlView *view = make_view();
	Counter first, later;
	first.view = view;
	first.added = callable_mp(&later, &Counter::on);
	view->get_element_by_id("b")->add_event_listener("pointerdown", callable_mp(&first, &Counter::on_add));
	const Vector2 pos(60, 40);
	move_to(view, pos);
	CHECK(click_events(view, pos) == 2); // pointerdown, then the mousedown the listener asked for
	CHECK(first.count == 1);
	CHECK(later.count == 1);
	memdelete(view);
}

TEST_CASE("[HtmlUI][Input][ClickEvents] a connection to html_event, an on: attribute and a removed element's listeners") {
	HtmlView *view = make_view();
	Clicked seen;
	const Vector2 pos(60, 40);
	move_to(view, pos);
	view->connect("html_event", callable_mp(&seen, &Clicked::on));
	CHECK(click_events(view, pos) == 5); // pointerdown, mousedown, pointerup, mouseup, click: the signal sees every one
	view->disconnect("html_event", callable_mp(&seen, &Clicked::on));
	CHECK(click_events(view, pos) == 0);
	// An on: attribute names its event: a method that is not there is reported, and the event is built for it.
	ERR_PRINT_OFF;
	view->get_element_by_id("b")->set_attribute("on:mouseup", "missing");
	CHECK(click_events(view, pos) == 1);
	ERR_PRINT_ON;
	view->set_script_handlers_enabled(false);
	CHECK(click_events(view, pos) == 0);
	view->set_script_handlers_enabled(true);
	// Listeners go with their element.
	view->get_element_by_id("b")->remove_attribute("on:mouseup");
	view->get_element_by_id("o")->add_event_listener("pointerup", callable_mp(&seen, &Clicked::on));
	CHECK(click_events(view, pos) == 2); // pointerup (listened to on another element), and mouseup: the page has had an on:mouseup, which is not forgotten
	view->get_element_by_id("o")->remove();
	view->free_detached_elements(); // the next frame: nothing holds it
	view->update_now();
	CHECK(click_events(view, pos) == 1); // the listener went with its element; only the on:mouseup the page once had is left
	memdelete(view);
}

TEST_CASE("[HtmlUI][Input][HitMemo] the element under the pointer follows the page, a scroll and a restyle between two questions about one point") {
	HtmlView *view = memnew(HtmlView);
	view->set_size(Size2(300, 200));
	String html = "<style>body{margin:0} #box{width:100px;height:100px;overflow:auto;position:absolute;left:0;top:0} .row{height:40px} #over{position:absolute;left:150px;top:0;width:50px;height:50px}</style><div id='box'>";
	for (int i = 0; i < 8; i++) {
		html += vformat("<div class='row' id='r%d'>row</div>", i);
	}
	html += "</div><div id='over'>x</div>";
	view->load_html_string(html);
	view->update_now();
	const Vector2 at(10, 10);
	auto id_at = [&](const Vector2 &p_pos) {
		Ref<HtmlElement> e = view->get_element_at_point(p_pos);
		return e.is_valid() ? e->get_id() : String();
	};
	CHECK(id_at(at) == "r0");
	CHECK(id_at(at) == "r0"); // asked again: the same
	// A wheel turn over the box scrolls it: what is at the point changes without any layout.
	Ref<InputEventMouseButton> wheel;
	wheel.instantiate();
	wheel->set_position(at);
	wheel->set_global_position(at);
	wheel->set_button_index(MouseButton::WHEEL_DOWN);
	wheel->set_pressed(true);
	view->gui_input(wheel);
	view->update_now();
	view->process_frame_for_test(0.0);
	view->process_frame_for_test(0.5);
	CHECK(id_at(at) != "r0");
	// Another change of the page moves things under the point.
	view->get_element_by_id("box")->set_style("top", "60px");
	CHECK(id_at(at) != "r1");
	CHECK(id_at(Vector2(160, 10)) == "over");
	view->get_element_by_id("over")->set_style("display", "none");
	CHECK(id_at(Vector2(160, 10)) != "over");
	memdelete(view);
}

TEST_CASE("[HtmlUI][Input][HitMemo] whatever a script, the pointer and the frames do, the kept answer is what a hit test of the page says") {
	HtmlView *view = memnew(HtmlView);
	view->set_size(Size2(300, 200));
	String html = "<style>body{margin:0} .c{position:absolute;width:60px;height:50px;transition:transform 0.1s} .c:active{transform:translateX(15px)} .c:hover{color:red} #s{position:absolute;left:200px;top:0;width:80px;height:100px;overflow:auto} .r{height:30px}</style>";
	for (int i = 0; i < 12; i++) {
		html += vformat("<div class='c' id='c%d' style='left:%dpx;top:%dpx'>%d</div>", i, (i % 4) * 25, (i / 4) * 20, i);
	}
	html += "<div id='s'>";
	for (int i = 0; i < 9; i++) {
		html += vformat("<div class='r' id='r%d'>row</div>", i);
	}
	view->load_html_string(html + "</div>");
	view->update_now();
	RandomPCG rng(5);
	const Vector2 points[] = { Vector2(20, 20), Vector2(70, 60), Vector2(110, 100), Vector2(230, 40), Vector2(290, 190) };
	int same = 0, changed = 0;
	NodeId last = INVALID_NODE;
	for (int k = 0; k < 3000; k++) {
		const int at_index = rng.rand() % 5;
		const Vector2 at = points[(rng.rand() % 4) ? 0 : at_index];
		Ref<HtmlElement> c = view->get_element_by_id(vformat("c%d", rng.rand() % 12));
		switch (rng.rand() % 9) {
			case 0:
				c->set_style("left", vformat("%dpx", rng.rand() % 50));
				break;
			case 1:
				c->set_style("transform", vformat("translate(%dpx,%dpx)", rng.rand() % 30, rng.rand() % 12));
				break;
			case 2:
				c->set_style("pointer-events", (rng.rand() % 4) ? "auto" : "none");
				break;
			case 3:
				c->set_style("z-index", itos(rng.rand() % 4));
				break;
			case 4:
			case 5: {
				Ref<InputEventMouseButton> e;
				e.instantiate();
				e->set_position(at);
				e->set_global_position(at);
				e->set_button_index((k % 5) ? MouseButton::LEFT : MouseButton::WHEEL_DOWN);
				e->set_pressed(true);
				view->gui_input(e);
				e = e->duplicate();
				e->set_pressed(false);
				view->gui_input(e);
			} break;
			case 6:
				view->process_frame_for_test(0.03);
				break;
			case 7:
				view->update_now();
				break;
			default:
				break;
		}
		for (int asked = 0; asked < 2; asked++) {
			const BoxId kept = view->hit_box_for_test(at);
			const BoxId fresh = view->get_layout_tree().hit_test(at, view->get_style_engine().get_computed_stamp());
			CHECK_MESSAGE(kept == fresh, "step ", k, ": ", (int)kept, " is kept, the page says ", (int)fresh);
			if (kept != fresh) {
				memdelete(view);
				return;
			}
		}
		const NodeId node = view->get_node_at(points[0]);
		(node == last ? same : changed)++;
		last = node;
	}
	CHECK_MESSAGE(changed > 30, "what is under the point changed ", changed, " times");
	CHECK(same > 30);
	memdelete(view);
}

TEST_CASE("[HtmlUI][Dom][MediaSeen] a page with no slot or media element is not walked for them") {
	HtmlView *view = memnew(HtmlView);
	view->set_size(Size2(400, 300));
	view->load_html_string("<img id='i' src='a.png'><div id='d'>x</div>");
	view->update_now();
	CHECK_FALSE(view->get_dom().has_seen_media_or_slot());
	view->get_element_by_id("i")->set_attribute("src", "anim.JSON?x=1"); // an <img> that names an animation is played
	CHECK(view->get_dom().has_seen_media_or_slot());
	memdelete(view);
	for (const char *tag : { "video", "iframe", "lottie", "godot-slot" }) {
		HtmlView *v = memnew(HtmlView);
		v->set_size(Size2(400, 300));
		v->load_html_string(vformat("<div>x</div><%s name='a'></%s>", tag, tag));
		CHECK(v->get_dom().has_seen_media_or_slot());
		memdelete(v);
	}
	view = memnew(HtmlView);
	view->set_size(Size2(400, 300));
	view->load_html_string("<div id='d'>x</div>");
	view->update_now();
	CHECK_FALSE(view->get_dom().has_seen_media_or_slot());
	view->get_element_by_id("d")->set_inner_html("<godot-slot name='s'></godot-slot>");
	CHECK(view->get_dom().has_seen_media_or_slot());
	memdelete(view);
}

// A view with FOCUS_NONE (a HUD) takes clicks quietly, like every other Control: grab_focus() on it prints an error.
TEST_CASE("[HtmlUI][Input][SceneTree] a click on a FOCUS_NONE view prints nothing and still fires its handlers") {
	HtmlView *view = make_view();
	view->set_focus_mode(Control::FOCUS_NONE);
	SceneTree::get_singleton()->get_root()->add_child(view);
	Clicked clicked;
	view->get_element_by_id("b")->add_event_listener("click", callable_mp(&clicked, &Clicked::on));
	const Vector2 pos(60, 40);
	move_to(view, pos);
	{
		ErrorDetector errors;
		view->gui_input(button(pos, true));
		view->gui_input(button(pos, false));
		CHECK_FALSE(errors.has_error);
	}
	CHECK(clicked.count == 1);
	CHECK_FALSE(view->has_focus());
	memdelete(view);
}

} // namespace TestHtmlUIClickCost
