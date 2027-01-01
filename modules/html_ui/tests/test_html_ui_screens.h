/**************************************************************************/
/*  test_html_ui_screens.h                                                */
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

#include "core/input/input.h"
#include "core/input/input_event.h"
#include "core/input/input_map.h"
#include "core/object/callable_mp.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
#include "scene/resources/image_texture.h"
#include "tests/test_macros.h"

#include "modules/gdscript/gdscript.h"
#include "modules/html_ui/css/css_types.h"
#include "modules/html_ui/view/html_document.h"
#include "modules/html_ui/view/html_element.h"
#include "modules/html_ui/view/html_event.h"
#include "modules/html_ui/view/html_input_glyphs.h"
#include "modules/html_ui/view/html_screens.h"
#include "modules/html_ui/view/html_view.h"

// Screens and input: inert, dialogs, focus groups and wrapping, the screen stack, action routing, hold to confirm, device aware
// prompts, stick scrolling, the virtual cursor, haptics.

namespace TestHtmlUIScreens {

using namespace HtmlUI;

struct Recorder : public Object {
	Vector<String> log;
	void on(const Ref<HtmlEvent> &p_event, const String &p_name) {
		log.push_back(p_name);
	}
	void on_stop(const Ref<HtmlEvent> &p_event, const String &p_name) {
		log.push_back(p_name);
		p_event->stop_propagation();
	}
	void on_prevent(const Ref<HtmlEvent> &p_event, const String &p_name) {
		log.push_back(p_name);
		p_event->prevent_default();
	}
	void on_progress(const Ref<HtmlEvent> &p_event, const String &p_name) {
		log.push_back(p_name + ":" + String::num(p_event->get_progress(), 2));
	}
	void on_close(const Ref<HtmlEvent> &p_event, const String &p_name) {
		log.push_back(p_name + ":" + p_event->get_return_value());
	}
	void on_haptic(const String &p_preset, int p_device) {
		log.push_back("haptic:" + p_preset);
	}
	String joined() const { return String(",").join(log); }
};

// The InputMap and Input singletons a headless test run does not create: made for one test, with the actions it adds, and gone
// again after it.
struct ActionGuard {
	Vector<StringName> added;
	InputMap *owned_map = nullptr;
	Input *owned_input = nullptr;
	ActionGuard() {
		if (!InputMap::get_singleton()) {
			owned_map = memnew(InputMap);
			owned_map->load_default(); // the ui_* actions
		}
		HtmlView::ensure_input_actions();
		if (!Input::get_singleton()) {
			owned_input = memnew(Input);
		}
	}
	void add(const StringName &p_action, const Ref<InputEvent> &p_event) {
		InputMap *map = InputMap::get_singleton();
		if (!map->has_action(p_action)) {
			map->add_action(p_action, 0.2f);
			added.push_back(p_action);
		}
		if (added.has(p_action)) {
			map->action_add_event(p_action, p_event);
		}
	}
	~ActionGuard() {
		for (const StringName &a : added) {
			InputMap::get_singleton()->erase_action(a);
		}
		if (owned_input) {
			memdelete(owned_input);
		}
		if (owned_map) {
			memdelete(owned_map);
		}
	}
};

static HtmlView *make_view(const String &p_html, Size2 p_size = Size2(400, 300)) {
	HtmlView *view = memnew(HtmlView);
	view->set_size(p_size);
	view->load_html_string(p_html);
	view->update_now();
	return view;
}

static Ref<InputEventKey> key(Key p_key, bool p_pressed = true) {
	Ref<InputEventKey> k;
	k.instantiate();
	k->set_keycode(p_key);
	k->set_physical_keycode(p_key);
	k->set_pressed(p_pressed);
	return k;
}

static Ref<InputEventJoypadButton> joy_button(JoyButton p_button, bool p_pressed, int p_device = 0) {
	Ref<InputEventJoypadButton> jb;
	jb.instantiate();
	jb->set_button_index(p_button);
	jb->set_pressed(p_pressed);
	jb->set_device(p_device);
	return jb;
}

static Ref<InputEventMouseButton> mouse(const Vector2 &p_pos, bool p_pressed) {
	Ref<InputEventMouseButton> mb;
	mb.instantiate();
	mb->set_position(p_pos);
	mb->set_global_position(p_pos);
	mb->set_button_index(MouseButton::LEFT);
	mb->set_pressed(p_pressed);
	return mb;
}

static String focused_id(HtmlView *p_view) {
	Ref<HtmlElement> f = p_view->get_focused_element();
	return f.is_valid() ? f->get_id() : String();
}

static const char *BUTTON_STYLE = "display:block;width:100px;height:30px;margin:0;padding:0;border:0";

// ---------------------------------------------------------------------------------------------------------------------
// inert

TEST_CASE("[HtmlUI][Screens] inert: no focus, no events, :-godot-inert") {
	HtmlView *view = make_view(vformat("<style>button { %s } button:-godot-inert { color: #ff0000 }</style><button id='a'>a</button><div id='box' inert><button id='b'>b</button></div><button id='c'>c</button>", BUTTON_STYLE));
	Ref<HtmlElement> a = view->get_element_by_id("a"), b = view->get_element_by_id("b"), c = view->get_element_by_id("c");
	CHECK(b->is_inert());
	CHECK_FALSE(a->is_inert());
	CHECK(b->get_computed_style("color") != a->get_computed_style("color"));

	b->focus();
	CHECK(focused_id(view).is_empty()); // focus() on inert content does nothing
	a->focus();
	CHECK(view->navigate_tab(false));
	CHECK(focused_id(view) == "c"); // the tab order skips the inert subtree
	CHECK(view->navigate_tab(true));
	CHECK(focused_id(view) == "a");

	Recorder rec;
	b->add_event_listener("click", callable_mp(&rec, &Recorder::on).bind("b"));
	c->add_event_listener("click", callable_mp(&rec, &Recorder::on).bind("c"));
	view->gui_input(mouse(b->get_bounding_rect().get_center(), true));
	view->gui_input(mouse(b->get_bounding_rect().get_center(), false));
	CHECK(rec.joined() == ""); // no hit testing on inert elements
	view->gui_input(mouse(c->get_bounding_rect().get_center(), true));
	view->gui_input(mouse(c->get_bounding_rect().get_center(), false));
	CHECK(rec.joined() == "c");

	view->get_element_by_id("box")->remove_attribute("inert");
	view->update_now();
	CHECK_FALSE(b->is_inert());
	b->focus();
	CHECK(focused_id(view) == "b");
	CHECK(b->get_computed_style("color") == a->get_computed_style("color"));
	memdelete(view);
}

// ---------------------------------------------------------------------------------------------------------------------
// dialogs

TEST_CASE("[HtmlUI][Screens] dialog: modal makes the rest inert, traps focus, Escape cancels, focus returns") {
	HtmlView *view = make_view(vformat("<style>button { %s }</style><button id='opener'>open</button><p id='p'>page</p><dialog id='dlg'><button id='ok'>ok</button><button id='no' autofocus>no</button></dialog>", BUTTON_STYLE), Size2(500, 400));
	Ref<HtmlElement> opener = view->get_element_by_id("opener"), dlg = view->get_element_by_id("dlg");
	Recorder rec;
	dlg->add_event_listener("cancel", callable_mp(&rec, &Recorder::on).bind("cancel"));
	dlg->add_event_listener("close", callable_mp(&rec, &Recorder::on_close).bind("close"));

	CHECK_FALSE(dlg->is_open());
	opener->focus();
	dlg->show_modal();
	CHECK(dlg->is_open());
	CHECK(dlg->is_modal());
	CHECK(dlg->matches(":modal"));
	// The user agent style centres it in the view (a height of fit-content is not stretched by top and bottom).
	const Rect2 box = dlg->get_bounding_rect();
	CHECK(box.size.y < 200.0f);
	CHECK(box.get_center().y == doctest::Approx(200.0f).epsilon(0.01));
	CHECK(box.get_center().x == doctest::Approx(250.0f).epsilon(0.01));
	CHECK(focused_id(view) == "no"); // `autofocus` inside the dialog
	CHECK(opener->is_inert());
	CHECK(view->get_element_by_id("p")->is_inert());
	CHECK_FALSE(dlg->is_inert());
	CHECK_FALSE(view->get_element_by_id("ok")->is_inert());

	// Tab stays inside, wrapping at both ends.
	CHECK(view->navigate_tab(false));
	CHECK(focused_id(view) == "ok");
	CHECK(view->navigate_tab(false));
	CHECK(focused_id(view) == "no");
	CHECK(view->navigate_tab(true));
	CHECK(focused_id(view) == "ok");
	CHECK(view->navigate_tab(true));
	CHECK(focused_id(view) == "no");
	// So does the D-pad (the dialog wraps by default), and nothing outside takes focus.
	CHECK(view->navigate_spatial(HtmlView::DIR_DOWN));
	CHECK(focused_id(view) == "ok");
	opener->focus();
	CHECK(focused_id(view) == "ok");
	// A modal dialog hides nothing from the page's own listeners but takes none of the pointer's.
	Recorder clicks;
	opener->add_event_listener("click", callable_mp(&clicks, &Recorder::on).bind("opener"));
	view->gui_input(mouse(opener->get_bounding_rect().get_center(), true));
	view->gui_input(mouse(opener->get_bounding_rect().get_center(), false));
	CHECK(clicks.joined() == "");

	// Escape: `cancel`, then close, then `close`; focus is back on the opener.
	view->gui_input(key(Key::ESCAPE));
	CHECK(rec.joined() == "cancel,close:");
	CHECK_FALSE(dlg->is_open());
	CHECK_FALSE(opener->is_inert());
	CHECK(focused_id(view) == "opener");

	// A page that prevents `cancel` keeps the dialog open.
	rec.log.clear();
	Recorder prevent;
	dlg->add_event_listener("cancel", callable_mp(&prevent, &Recorder::on_prevent).bind("prevented"));
	dlg->show_modal();
	CHECK(focused_id(view) == "no");
	view->gui_input(key(Key::ESCAPE));
	CHECK(dlg->is_open());
	CHECK(prevent.joined() == "prevented");
	CHECK(rec.joined() == "cancel");

	// close(value) sets returnValue, which the `close` event carries.
	rec.log.clear();
	dlg->close("confirmed");
	CHECK_FALSE(dlg->is_open());
	CHECK(dlg->get_return_value() == "confirmed");
	CHECK(rec.joined() == "close:confirmed");
	CHECK(focused_id(view) == "opener");

	// show() opens in place without making anything inert.
	dlg->show();
	CHECK(dlg->is_open());
	CHECK_FALSE(dlg->is_modal());
	CHECK_FALSE(opener->is_inert());
	dlg->close();
	CHECK(focused_id(view) == "opener");
	memdelete(view);
}

TEST_CASE("[HtmlUI][Screens] dialog: nested modals unwind, one Escape each") {
	HtmlView *view = make_view(vformat("<style>button { %s }</style><button id='base'>b</button><dialog id='d1'><button id='b1'>1</button></dialog><dialog id='d2'><button id='b2'>2</button></dialog>", BUTTON_STYLE), Size2(500, 400));
	Ref<HtmlElement> d1 = view->get_element_by_id("d1"), d2 = view->get_element_by_id("d2");
	view->get_element_by_id("base")->focus();
	d1->show_modal();
	d2->show_modal();
	CHECK(focused_id(view) == "b2");
	CHECK(d1->is_inert()); // the lower dialog is part of the page now
	view->gui_input(key(Key::ESCAPE));
	CHECK_FALSE(d2->is_open());
	CHECK(d1->is_open());
	CHECK(focused_id(view) == "b1");
	view->gui_input(key(Key::ESCAPE));
	CHECK_FALSE(d1->is_open());
	CHECK(focused_id(view) == "base");
	memdelete(view);
}

// ---------------------------------------------------------------------------------------------------------------------
// focus wrap, groups and memory

TEST_CASE("[HtmlUI][Screens] -godot-focus-wrap wraps the arrow navigation at the edges of a container") {
	HtmlView *view = make_view(vformat("<style>button { %s }</style><div id='list' style='-godot-focus-wrap:wrap'><button id='a'>a</button><button id='b'>b</button><button id='c'>c</button></div><button id='z'>z</button>", BUTTON_STYLE));
	view->get_element_by_id("c")->focus();
	CHECK(view->navigate_spatial(HtmlView::DIR_DOWN)); // z is below, but the list keeps the focus: it wraps
	CHECK(focused_id(view) == "a");
	CHECK(view->navigate_spatial(HtmlView::DIR_UP));
	CHECK(focused_id(view) == "c");
	CHECK(view->navigate_spatial(HtmlView::DIR_UP));
	CHECK(focused_id(view) == "b");
	// A column has nothing across it: sideways does not wrap, and nothing is there.
	CHECK_FALSE(view->navigate_spatial(HtmlView::DIR_RIGHT));
	CHECK(focused_id(view) == "b");
	// Without the property focus leaves the list as ever.
	view->get_element_by_id("list")->set_style("-godot-focus-wrap", "none");
	view->get_element_by_id("c")->focus();
	CHECK(view->navigate_spatial(HtmlView::DIR_DOWN));
	CHECK(focused_id(view) == "z");
	CHECK(view->get_computed_style(view->get_element_by_id("list"), "-godot-focus-wrap") == "none");
	memdelete(view);
}

TEST_CASE("[HtmlUI][Screens] -godot-focus-group keeps the arrows inside until an exit direction, and remembers the last child") {
	HtmlView *view = make_view(vformat("<style>button { %s } #row { display:flex; width:400px } #g1 { width:100px; -godot-focus-group: group right } #g2 { width:100px; margin-left:100px; -godot-focus-group: group left }</style>"
									   "<div id='row'><div id='g1'><button id='a1'>a</button><button id='a2'>a</button></div><div id='g2'><button id='b1'>b</button><button id='b2'>b</button></div></div>",
			BUTTON_STYLE));
	CHECK(view->get_computed_style(view->get_element_by_id("g1"), "-godot-focus-group") == "group right");
	view->get_element_by_id("a1")->focus();
	CHECK(view->navigate_spatial(HtmlView::DIR_DOWN));
	CHECK(focused_id(view) == "a2");
	CHECK_FALSE(view->navigate_spatial(HtmlView::DIR_DOWN)); // no exit down: stays inside
	CHECK_FALSE(view->navigate_spatial(HtmlView::DIR_LEFT));
	CHECK(focused_id(view) == "a2");
	// Right is an exit: it lands in the other group, on the row it was on.
	CHECK(view->navigate_spatial(HtmlView::DIR_RIGHT));
	CHECK(focused_id(view) == "b2");
	CHECK_FALSE(view->navigate_spatial(HtmlView::DIR_RIGHT)); // g2 exits only left
	CHECK(view->navigate_spatial(HtmlView::DIR_UP));
	CHECK(focused_id(view) == "b1"); // g2 remembers b1 now
	view->get_element_by_id("a2")->focus(); // focus moved elsewhere by the page
	CHECK(view->navigate_spatial(HtmlView::DIR_RIGHT));
	CHECK(focused_id(view) == "b1"); // entering g2 resumes at the remembered child, not the nearest one (b2)
	CHECK(view->navigate_spatial(HtmlView::DIR_LEFT));
	CHECK(focused_id(view) == "a2"); // the left exit finds a1 on b1's row, but g1 remembers a2 and resumes there
	memdelete(view);
}

// ---------------------------------------------------------------------------------------------------------------------
// the screen stack

TEST_CASE("[HtmlUI][Screens] stack: push, pop, events, classes, focus restore, input to lower screens blocked") {
	HtmlScreenStack *stack = memnew(HtmlScreenStack);
	stack->set_size(Size2(400, 300));
	Ref<CssStyleSheet> sheet;
	sheet.instantiate();
	sheet->set_source(vformat("button { %s } html { opacity: 1 } html.-godot-screen-entering { opacity: 0 } html.-godot-screen-leaving { opacity: 0; transition: opacity 0.3s linear }", BUTTON_STYLE));
	TypedArray<CssStyleSheet> sheets;
	sheets.push_back(sheet);
	stack->set_stylesheets(sheets);

	Ref<HtmlDocument> doc1, doc2;
	doc1.instantiate();
	doc1->set_source("<button id='a1'>1</button><button id='a2'>2</button>");
	doc2.instantiate();
	doc2->set_source("<button id='b1'>1</button><button id='b2'>2</button>");

	HtmlView *v1 = stack->push(doc1);
	REQUIRE(v1 != nullptr);
	Recorder rec;
	v1->get_document_element()->add_event_listener("screen-enter", callable_mp(&rec, &Recorder::on).bind("v1-enter"));
	v1->get_document_element()->add_event_listener("screen-leave", callable_mp(&rec, &Recorder::on).bind("v1-leave"));
	CHECK(stack->get_depth() == 1);
	CHECK(v1->get_document_element()->get_attribute("data-state") == "entering");
	CHECK(v1->get_document_element()->has_class("-godot-screen-entering"));
	CHECK(v1->get_document_element()->get_computed_style("opacity") == "0"); // the entering look is computed before the active one
	stack->process_for_test(0.016);
	stack->process_for_test(0.016);
	CHECK(v1->get_document_element()->get_attribute("data-state") == "active");
	CHECK(stack->get_screen_state(v1) == HtmlScreenStack::STATE_ACTIVE);
	CHECK(focused_id(v1) == "a1"); // the first focusable element has the focus
	v1->get_element_by_id("a2")->focus();
	CHECK(focused_id(v1) == "a2");

	HtmlView *v2 = stack->push(doc2);
	REQUIRE(v2 != nullptr);
	v2->get_document_element()->add_event_listener("screen-enter", callable_mp(&rec, &Recorder::on).bind("v2-enter"));
	CHECK(rec.joined() == "v1-leave");
	CHECK(stack->get_depth() == 2);
	CHECK(stack->get_top() == v2);
	CHECK(v1->is_inert());
	CHECK_FALSE(v2->is_inert());
	CHECK(v1->get_document_element()->get_attribute("data-state") == "inactive");
	CHECK(focused_id(v1).is_empty()); // it keeps what it had focused for later, but has no focus now
	CHECK(focused_id(v2) == "b1");

	// Input to the lower screen is dropped.
	Recorder clicks;
	v1->get_element_by_id("a1")->add_event_listener("click", callable_mp(&clicks, &Recorder::on).bind("a1"));
	const Rect2 a1 = v1->get_element_by_id("a1")->get_bounding_rect();
	v1->gui_input(mouse(a1.get_center(), true));
	v1->gui_input(mouse(a1.get_center(), false));
	v1->gui_input(key(Key::TAB));
	CHECK(clicks.joined() == "");
	CHECK(focused_id(v1).is_empty());

	// Back: the top screen is asked first (`cancel`), and pops unless that is prevented.
	Recorder cancels;
	v2->get_document_element()->add_event_listener("cancel", callable_mp(&cancels, &Recorder::on_prevent).bind("cancel"));
	CHECK(stack->back());
	CHECK(stack->get_depth() == 2); // v2 handled it
	v2->get_document_element()->remove_event_listener("cancel", callable_mp(&cancels, &Recorder::on_prevent).bind("cancel"));
	CHECK(stack->back());
	CHECK(stack->get_depth() == 1);
	CHECK(stack->get_top() == v1);
	CHECK(rec.joined() == "v1-leave,v1-enter");
	CHECK(focused_id(v1) == "a2"); // focus restored where it was
	CHECK_FALSE(v1->is_inert());
	CHECK(v2->get_document_element()->get_attribute("data-state") == "leaving");
	// The popped screen stays while its leave transition runs, then goes.
	const ObjectID v2_id = v2->get_instance_id();
	stack->process_for_test(0.1);
	CHECK(ObjectDB::get_instance(v2_id) != nullptr);
	CHECK(stack->get_screen_state(v2) == HtmlScreenStack::STATE_LEAVING);
	stack->process_for_test(0.1);
	stack->process_for_test(0.2);
	stack->process_for_test(0.1);
	CHECK(ObjectDB::get_instance(v2_id) == nullptr);

	// The last screen is not popped by back() unless allowed.
	CHECK_FALSE(stack->back());
	CHECK(stack->get_depth() == 1);
	memdelete(stack);
}

struct StackClearer : public Object {
	HtmlScreenStack *stack = nullptr;
	void on(const Ref<HtmlEvent> &p_event) { stack->clear(); }
};

TEST_CASE("[HtmlUI][Screens][SceneTree] stack: clear() from the click of a button on the screen being cleared does not free the screen under its handler") {
	HtmlScreenStack *stack = memnew(HtmlScreenStack);
	stack->set_size(Size2(400, 300));
	SceneTree::get_singleton()->get_root()->add_child(stack);
	Ref<HtmlDocument> doc;
	doc.instantiate();
	doc->set_source("<button id='go'>Play</button>");
	HtmlView *view = stack->push(doc);
	REQUIRE(view != nullptr);
	const ObjectID view_id = view->get_instance_id();
	StackClearer clearer;
	clearer.stack = stack;
	view->get_element_by_id("go")->add_event_listener("click", callable_mp(&clearer, &StackClearer::on));
	view->get_element_by_id("go")->click();
	CHECK(stack->get_depth() == 0);
	// The screen outlives its own handler and goes with the frame.
	CHECK(ObjectDB::get_instance(view_id) != nullptr);
	CHECK(view->get_parent() == nullptr);
	SceneTree::get_singleton()->process(0.016);
	CHECK(ObjectDB::get_instance(view_id) == nullptr);
	memdelete(stack);
}

// Task 583: a full rectangle stack with no screens on it took every click (MOUSE_FILTER_STOP, the Control default), so a game's own controls
// under it never got one. The stack itself takes none; its screens do.
TEST_CASE("[HtmlUI][Screens][SceneTree] stack: the stack itself takes no mouse input, so an empty one passes a click to what is under it") {
	Window *root = SceneTree::get_singleton()->get_root();
	Control *under = memnew(Control);
	under->set_size(Size2(100, 100));
	root->add_child(under);
	HtmlScreenStack *stack = memnew(HtmlScreenStack);
	stack->set_size(Size2(100, 100));
	root->add_child(stack);
	CHECK(stack->get_mouse_filter() == Control::MOUSE_FILTER_IGNORE);
	CHECK(root->gui_find_control(Point2(20, 20)) == under); // no screens: the click reaches the control below
	Ref<HtmlDocument> doc;
	doc.instantiate();
	doc->set_source("<style>button { display: block; width: 80px; height: 40px; margin: 0; padding: 0; border: 0 }</style><button id='b'>b</button>"); // a view only takes the mouse where it has content (HUD): the button is at (8, 8)
	HtmlView *view = stack->push(doc);
	CHECK(view->get_mouse_filter() == Control::MOUSE_FILTER_STOP);
	CHECK(root->gui_find_control(Point2(20, 20)) == view); // a screen still takes its own
	stack->clear();
	SceneTree::get_singleton()->process(0.016);
	CHECK(root->gui_find_control(Point2(20, 20)) == under);
	memdelete(stack);
	memdelete(under);
}

// Task 584: a popped screen is on top until its leave transition ends, and took the clicks meant for the screen it uncovered.
TEST_CASE("[HtmlUI][Screens][SceneTree] stack: a screen that is leaving lets the pointer through to the one under it") {
	Window *root = SceneTree::get_singleton()->get_root();
	HtmlScreenStack *stack = memnew(HtmlScreenStack);
	stack->set_size(Size2(100, 100));
	root->add_child(stack);
	Ref<HtmlDocument> doc;
	doc.instantiate();
	doc->set_source("<style>button { display: block; width: 80px; height: 40px; margin: 0; padding: 0; border: 0 } html { transition: opacity 1s } html.-godot-screen-leaving { opacity: 0 }</style><button id='b'>b</button>");
	HtmlView *low = stack->push(doc);
	HtmlView *high = stack->push(doc);
	CHECK(root->gui_find_control(Point2(20, 20)) == high);
	stack->pop();
	CHECK(stack->get_screen_state(high) == HtmlScreenStack::STATE_LEAVING);
	CHECK(root->gui_find_control(Point2(20, 20)) == low); // the leaving screen is still there, and still on top, but inert to the mouse
	CHECK(low->get_mouse_filter() == Control::MOUSE_FILTER_STOP);
	stack->clear();
	SceneTree::get_singleton()->process(0.016);
	memdelete(stack);
}

// Task 585: the press that closed the last screen was seen and its release was not (the stack returned early with no screens), so the action
// stayed "held" and the next real press was taken for a repeat and lost: the second time a player paused, the first Escape did nothing.
TEST_CASE("[HtmlUI][Screens][SceneTree] stack: a key that closes the last screen can open and close it again, every time") {
	ActionGuard guard;
	HtmlScreenStack *stack = memnew(HtmlScreenStack);
	stack->set_size(Size2(400, 300));
	stack->set_allow_pop_root(true);
	SceneTree::get_singleton()->get_root()->add_child(stack);
	Ref<HtmlDocument> doc;
	doc.instantiate();
	doc->set_source("<button id='b'>b</button>");
	for (int round = 0; round < 3; round++) {
		stack->push(doc);
		REQUIRE(stack->get_depth() == 1);
		stack->input(key(Key::ESCAPE, true));
		CHECK(stack->get_depth() == 0); // the press closes it (round 2 and 3 are the ones that failed)
		stack->input(key(Key::ESCAPE, false)); // no screen to hear the release
	}
	stack->clear();
	SceneTree::get_singleton()->process(0.016);
	memdelete(stack);
}

TEST_CASE("[HtmlUI][Screens] stack: a modal dialog on the top screen takes the back action first; replace swaps the top") {
	HtmlScreenStack *stack = memnew(HtmlScreenStack);
	stack->set_size(Size2(400, 300));
	Ref<HtmlDocument> doc1, doc2, doc3;
	doc1.instantiate();
	doc1->set_source("<button id='a'>a</button>");
	doc2.instantiate();
	doc2->set_source(vformat("<style>button { %s }</style><button id='b'>b</button><dialog id='dlg'><button id='yes'>y</button></dialog>", BUTTON_STYLE));
	doc3.instantiate();
	doc3->set_source("<button id='c'>c</button>");
	stack->push(doc1);
	HtmlView *v2 = stack->push(doc2);
	v2->get_element_by_id("dlg")->show_modal();
	CHECK(focused_id(v2) == "yes");
	CHECK(stack->back()); // closes the dialog, does not pop
	CHECK(stack->get_depth() == 2);
	CHECK_FALSE(v2->get_element_by_id("dlg")->is_open());
	CHECK(focused_id(v2) == "b");
	HtmlView *v3 = stack->replace(doc3);
	CHECK(stack->get_depth() == 2);
	CHECK(stack->get_top() == v3);
	CHECK(stack->get_screen_state(v2) == HtmlScreenStack::STATE_LEAVING);
	CHECK(focused_id(v3) == "c");
	stack->clear();
	CHECK(stack->get_depth() == 0);
	memdelete(stack);
}

TEST_CASE("[HtmlUI][Screens] a transition that starts on its own keeps the view animating (screen enter and leave)") {
	HtmlView *view = make_view("<style>html { opacity: 1; transition: opacity 0.3s linear } html.gone { opacity: 0 }</style><p>x</p>");
	Ref<HtmlElement> root = view->get_document_element();
	CHECK(root->get_computed_style("opacity") == "1");
	root->add_class("gone"); // nothing else changes: the displayed style is the same until the transition has run
	view->update_now();
	CHECK(view->is_animating());
	view->process_frame_for_test(0.15);
	const double half = root->get_computed_style("opacity").to_float();
	CHECK(half > 0.0);
	CHECK(half < 1.0);
	view->process_frame_for_test(0.2);
	CHECK(root->get_computed_style("opacity") == "0");
	root->remove_class("gone");
	view->update_now();
	view->process_frame_for_test(0.2);
	const double back = root->get_computed_style("opacity").to_float();
	CHECK(back > 0.0);
	CHECK(back < 1.0);
	memdelete(view);
}

// ---------------------------------------------------------------------------------------------------------------------
// actions

TEST_CASE("[HtmlUI][Screens] actions reach the top screen first and go down through active ones; stopPropagation stops") {
	HtmlScreenStack *stack = memnew(HtmlScreenStack);
	stack->set_size(Size2(400, 300));
	Ref<HtmlDocument> doc;
	doc.instantiate();
	doc->set_source("<button id='x'>x</button>");
	HtmlView *low = stack->push(doc);
	HtmlView *high = stack->push(doc, Dictionary()); // blocks input by default: the screen below is inert
	Recorder rec;
	low->get_document_element()->add_event_listener("action", callable_mp(&rec, &Recorder::on).bind("low"));
	high->get_document_element()->add_event_listener("action", callable_mp(&rec, &Recorder::on).bind("high"));
	stack->route_action("ui_accept");
	CHECK(rec.joined() == "high"); // the lower screen is inert, so it never hears it

	Dictionary open;
	open["blocks_input"] = false; // a HUD-like overlay: the screen below stays active
	HtmlView *over = stack->push(doc, open);
	over->get_document_element()->add_event_listener("action", callable_mp(&rec, &Recorder::on).bind("over"));
	rec.log.clear();
	stack->route_action("ui_accept");
	CHECK(rec.joined() == "over,high"); // top first, then down while the screens are active
	Recorder stop;
	over->get_document_element()->add_event_listener("action", callable_mp(&stop, &Recorder::on_stop).bind("stop"));
	rec.log.clear();
	CHECK(stack->route_action("ui_accept"));
	CHECK(rec.joined() == "over");
	memdelete(stack);
}

TEST_CASE("[HtmlUI][Screens] actions: the modal dialog hears an action before the page, on:action.<name> binds one action") {
	GDScriptLanguage::get_singleton()->init();
	Ref<GDScript> script;
	script.instantiate();
	script->set_source_code("extends HtmlView\nvar log = []\nfunc _on_accept(e):\n\tlog.append(\"accept:\" + e.action + \":\" + str(e.strength))\nfunc _on_up(e):\n\tlog.append(\"up:\" + e.action)\n");
	REQUIRE(script->reload() == OK);
	HtmlView *view = memnew(HtmlView);
	view->set_script(script);
	view->set_size(Size2(400, 300));
	view->load_html_string("<body on:action.ui_accept='_on_accept' on:actionup.ui_accept='_on_up'><button id='b'>b</button><dialog id='dlg'><button id='d'>d</button></dialog></body>");
	view->update_now();
	view->get_element_by_id("b")->focus();
	view->route_action("ui_accept", true, 0.5);
	view->route_action("ui_accept", false);
	view->route_action("ui_cancel", true); // another action: the attribute does not see it
	Array log = view->get("log");
	CHECK(log.size() == 2);
	CHECK(String(log[0]) == "accept:ui_accept:0.5");
	CHECK(String(log[1]) == "up:ui_accept");

	// Within a view the modal dialog is the first listener, then what is above it in the tree.
	Recorder rec;
	view->get_element_by_id("dlg")->add_event_listener("action", callable_mp(&rec, &Recorder::on).bind("dialog"));
	view->get_body()->add_event_listener("action", callable_mp(&rec, &Recorder::on).bind("body"));
	view->get_element_by_id("dlg")->show_modal();
	view->route_action("ui_accept");
	CHECK(rec.joined() == "dialog,body");
	memdelete(view);
	script.unref();
	GDScriptLanguage::get_singleton()->finish();
}

TEST_CASE("[HtmlUI][Screens] actions: an InputMap action pressed by a key or a button is routed once, and held keys do not repeat as presses") {
	ActionGuard guard;
	guard.add("test_confirm", key(Key::F9));
	guard.add("test_confirm", joy_button(JoyButton::X, true));
	HtmlView *view = make_view("<button id='b'>b</button>");
	view->get_element_by_id("b")->focus();
	Recorder rec;
	view->get_element_by_id("b")->add_event_listener("action", callable_mp(&rec, &Recorder::on).bind("action"));
	view->get_element_by_id("b")->add_event_listener("actionup", callable_mp(&rec, &Recorder::on).bind("up"));
	view->gui_input(key(Key::F9, true));
	view->gui_input(key(Key::F9, false));
	view->gui_input(joy_button(JoyButton::X, true));
	view->gui_input(joy_button(JoyButton::X, false));
	CHECK(rec.joined() == "action,up,action,up");
	memdelete(view);
}

TEST_CASE("[HtmlUI][Screens] without gamepad bindings the bottom button accepts and the right one cancels") {
	ActionGuard guard;
	Ref<HtmlInputGlyphs> g;
	g.instantiate();
	CHECK(String(g->describe_action("ui_accept", "gamepad", "xbox")["label"]) == "A");
	CHECK(String(g->describe_action("ui_cancel", "gamepad", "playstation")["label"]) == "Circle");
	CHECK(String(g->describe_action("ui_cancel", "keyboard", "playstation")["label"]) == "Escape");

	HtmlView *view = make_view(vformat("<style>button { %s }</style><button id='b'>b</button><dialog id='d'><button id='x'>x</button></dialog>", BUTTON_STYLE), Size2(400, 300));
	Ref<HtmlElement> d = view->get_element_by_id("d");
	view->get_element_by_id("b")->focus();
	d->show_modal();
	CHECK(d->is_open());
	view->gui_input(joy_button(JoyButton::B, true));
	view->gui_input(joy_button(JoyButton::B, false));
	CHECK_FALSE(d->is_open()); // B is ui_cancel
	CHECK(focused_id(view) == "b");
	Recorder rec;
	view->get_element_by_id("b")->add_event_listener("action", callable_mp(&rec, &Recorder::on).bind("action"));
	view->get_element_by_id("b")->add_event_listener("click", callable_mp(&rec, &Recorder::on).bind("click"));
	view->gui_input(joy_button(JoyButton::A, true));
	view->gui_input(joy_button(JoyButton::A, false));
	CHECK(rec.joined() == "action,click"); // A is ui_accept
	HtmlView::set_input_device("keyboard");
	memdelete(view);
}

TEST_CASE("[HtmlUI][Screens] the back button of the platform goes back like ui_cancel") {
	ActionGuard guard;
	HtmlScreenStack *stack = memnew(HtmlScreenStack);
	stack->set_size(Size2(400, 300));
	Ref<HtmlDocument> doc;
	doc.instantiate();
	doc->set_source("<button id='a'>a</button>");
	stack->push(doc);
	stack->push(doc);
	CHECK(stack->get_depth() == 2);
	stack->notification(::Node::NOTIFICATION_WM_GO_BACK_REQUEST);
	CHECK(stack->get_depth() == 1);
	stack->set_handle_back(false);
	stack->notification(::Node::NOTIFICATION_WM_GO_BACK_REQUEST);
	CHECK(stack->get_depth() == 1);
	stack->clear();
	memdelete(stack);
}

// ---------------------------------------------------------------------------------------------------------------------
// hold to confirm

TEST_CASE("[HtmlUI][Screens] hold to confirm: progress, complete and cancel, driven by manual time") {
	HtmlView *view = make_view("<button id='h' style='-godot-hold-duration:1s'>hold</button><button id='plain'>x</button>");
	Ref<HtmlElement> h = view->get_element_by_id("h");
	Recorder rec;
	h->add_event_listener("holdstart", callable_mp(&rec, &Recorder::on_progress).bind("start"));
	h->add_event_listener("holdprogress", callable_mp(&rec, &Recorder::on_progress).bind("progress"));
	h->add_event_listener("holdcomplete", callable_mp(&rec, &Recorder::on_progress).bind("complete"));
	h->add_event_listener("holdcancel", callable_mp(&rec, &Recorder::on_progress).bind("cancel"));
	h->add_event_listener("click", callable_mp(&rec, &Recorder::on).bind("click"));
	h->focus();

	// Released early: cancel, and no click.
	view->gui_input(key(Key::ENTER, true));
	CHECK(view->is_hold_active());
	view->process_frame_for_test(0.4);
	CHECK(view->get_computed_style(h, "--hold-progress") == "0.4");
	CHECK(h->matches(":-godot-holding"));
	view->gui_input(key(Key::ENTER, false));
	CHECK_FALSE(view->is_hold_active());
	CHECK(rec.joined() == "start:0.0,progress:0.4,cancel:0.4");
	CHECK(view->get_computed_style(h, "--hold-progress") == "0.0");
	CHECK_FALSE(h->matches(":-godot-holding"));

	// Held to the end: complete, then the activation (click) once.
	rec.log.clear();
	view->gui_input(key(Key::ENTER, true));
	view->process_frame_for_test(0.5);
	view->process_frame_for_test(0.4);
	CHECK(rec.joined() == "start:0.0,progress:0.5,progress:0.9");
	view->process_frame_for_test(0.3);
	CHECK(rec.joined() == "start:0.0,progress:0.5,progress:0.9,progress:1.0,complete:1.0,click");
	view->process_frame_for_test(0.5);
	view->gui_input(key(Key::ENTER, false));
	CHECK(rec.log.size() == 6); // releasing after completion cancels nothing, and nothing fires twice

	// The pointer: pressing starts the hold, leaving the element cancels it, the release is no click.
	rec.log.clear();
	const Vector2 inside = h->get_bounding_rect().get_center();
	view->gui_input(mouse(inside, true));
	view->process_frame_for_test(0.2);
	view->gui_input(mouse(inside, false));
	CHECK(rec.joined() == "start:0.0,progress:0.2,cancel:0.2");

	// The duration can come from an attribute instead, in s or ms.
	view->get_element_by_id("plain")->set_attribute("hold-duration", "250ms");
	view->get_element_by_id("plain")->focus();
	rec.log.clear();
	view->get_element_by_id("plain")->add_event_listener("holdcomplete", callable_mp(&rec, &Recorder::on_progress).bind("plain-complete"));
	view->gui_input(key(Key::SPACE, true));
	view->process_frame_for_test(0.3);
	CHECK(rec.joined() == "plain-complete:1.0");
	memdelete(view);
}

TEST_CASE("[HtmlUI][Screens] hold to confirm: hold-action holds one action anywhere in the page") {
	HtmlView *view = make_view("<button id='b'>b</button><div id='skip' hold-action='ui_cancel' hold-duration='2s'>skip</div>");
	Ref<HtmlElement> skip = view->get_element_by_id("skip");
	view->get_element_by_id("b")->focus();
	Recorder rec;
	skip->add_event_listener("holdprogress", callable_mp(&rec, &Recorder::on_progress).bind("p"));
	skip->add_event_listener("holdcomplete", callable_mp(&rec, &Recorder::on_progress).bind("done"));
	skip->add_event_listener("holdcancel", callable_mp(&rec, &Recorder::on_progress).bind("cancel"));
	view->route_action("ui_accept", true); // another action: nothing
	CHECK_FALSE(view->is_hold_active());
	CHECK(view->route_action("ui_cancel", true));
	CHECK(view->is_hold_active());
	view->process_frame_for_test(1.0);
	view->route_action("ui_cancel", false);
	CHECK(rec.joined() == "p:0.5,cancel:0.5");
	rec.log.clear();
	view->route_action("ui_cancel", true);
	view->process_frame_for_test(1.0);
	view->process_frame_for_test(1.1);
	CHECK(rec.joined() == "p:0.5,p:1.0,done:1.0");
	view->route_action("ui_cancel", false);
	memdelete(view);
}

// ---------------------------------------------------------------------------------------------------------------------
// device aware prompts

TEST_CASE("[HtmlUI][Screens] joypad families come from the name and the SDL GUID") {
	CHECK(HtmlInputDevice::family_for("Xbox Wireless Controller", "") == HtmlInputDevice::FAMILY_XBOX);
	CHECK(HtmlInputDevice::family_for("PS5 Controller", "") == HtmlInputDevice::FAMILY_PLAYSTATION);
	CHECK(HtmlInputDevice::family_for("Nintendo Switch Pro Controller", "") == HtmlInputDevice::FAMILY_SWITCH);
	CHECK(HtmlInputDevice::family_for("", "030000005e040000130b000005050000") == HtmlInputDevice::FAMILY_XBOX); // vendor 045e
	CHECK(HtmlInputDevice::family_for("Wireless Controller", "030000004c050000cc09000000006800") == HtmlInputDevice::FAMILY_PLAYSTATION); // 054c
	CHECK(HtmlInputDevice::family_for("", "030000007e0500000920000000000000") == HtmlInputDevice::FAMILY_SWITCH); // 057e
	CHECK(HtmlInputDevice::family_for("Generic USB Joystick", "03000000010000000100000000000000") == HtmlInputDevice::FAMILY_GENERIC);
}

TEST_CASE("[HtmlUI][Screens] <godot-input> shows the glyph of the device in use and follows it") {
	ActionGuard guard;
	guard.add("test_confirm", key(Key::ENTER));
	guard.add("test_confirm", joy_button(JoyButton::A, true));
	HtmlView::set_input_device("keyboard");
	HtmlView *view = make_view("<style>godot-input { color: #000000 } :-godot-device(gamepad) godot-input { color: #00ff00 }</style><p><godot-input id='p' action='test_confirm'></godot-input></p>");
	Ref<HtmlElement> prompt = view->get_element_by_id("p");
	CHECK(prompt->get_attribute("data-glyph-label") == "Enter");
	CHECK(prompt->get_attribute("data-glyph-family") == "keyboard");
	const String keyboard_color = prompt->get_computed_style("color");

	// A pad button press switches to the glyphs of the pad's family; the key set returns with the next key.
	HtmlView::set_input_device("gamepad", "playstation");
	view->update_now();
	CHECK(prompt->get_attribute("data-glyph-label") == "Cross");
	CHECK(prompt->get_attribute("data-glyph-family") == "playstation");
	CHECK(prompt->get_computed_style("color") != keyboard_color); // :-godot-device(gamepad)
	HtmlView::set_input_device("gamepad", "xbox");
	view->update_now();
	CHECK(prompt->get_attribute("data-glyph-label") == "A");
	HtmlView::set_input_device("gamepad", "switch");
	view->update_now();
	CHECK(prompt->get_attribute("data-glyph-label") == "B"); // the Switch's bottom button is B
	view->gui_input(joy_button(JoyButton::B, true, 0)); // a pad press from a pad the engine does not know keeps the family
	CHECK(HtmlView::get_input_device() == "gamepad");
	CHECK(HtmlView::get_gamepad_family() == "switch");
	HtmlView::set_input_device("keyboard");
	view->gui_input(joy_button(JoyButton::B, true, 0));
	CHECK(HtmlView::get_gamepad_family() == "generic");
	view->update_now();
	CHECK(prompt->get_attribute("data-glyph-label") == "A");
	view->gui_input(key(Key::SHIFT));
	CHECK(HtmlView::get_input_device() == "keyboard");
	view->update_now();
	CHECK(prompt->get_attribute("data-glyph-label") == "Enter");
	CHECK(prompt->get_computed_style("color") == keyboard_color);

	// An action with no key shows its button even on the keyboard, and touch hides the prompts.
	guard.add("test_pad_only", joy_button(JoyButton::Y, true));
	prompt->set_attribute("action", "test_pad_only");
	view->update_now();
	CHECK(prompt->get_attribute("data-glyph-label") == "Y");
	HtmlView::set_input_device("touch");
	view->update_now();
	CHECK(prompt->get_computed_style("display") == "none");

	HtmlView::set_input_device("keyboard");
	memdelete(view);
}

TEST_CASE("[HtmlUI][Screens] <godot-input> draws a texture when the glyph set has one") {
	ActionGuard guard;
	guard.add("test_tex", joy_button(JoyButton::A, true));
	Ref<Image> image = Image::create_empty(24, 16, false, Image::FORMAT_RGBA8);
	image->fill(Color(1, 0, 0));
	Ref<ImageTexture> tex = ImageTexture::create_from_image(image);
	Ref<HtmlInputGlyphs> glyphs = HtmlInputGlyphs::get_default();
	glyphs->set_texture("xbox", "south", tex);
	HtmlView::set_input_device("gamepad", "xbox");
	HtmlView *view = make_view("<godot-input id='p' action='test_tex'></godot-input>");
	CHECK(view->get_element_by_id("p")->get_attribute("data-glyph-kind") == "texture");
	Ref<HtmlElement> img = view->query_selector("godot-input > img");
	REQUIRE(img.is_valid());
	CHECK(img->get_bounding_rect().size.y > 0.0f);
	HtmlView::set_input_device("gamepad", "playstation"); // no texture for this family: the text glyph
	view->update_now();
	CHECK(view->get_element_by_id("p")->get_attribute("data-glyph-kind") == (HtmlInputGlyphs::has_builtin_glyphs() ? "svg" : "text"));
	CHECK(view->get_element_by_id("p")->get_attribute("data-glyph-label") == "Cross");
	glyphs->set_texture("xbox", "south", Ref<Texture2D>());
	HtmlView::set_input_device("keyboard");
	memdelete(view);
}

TEST_CASE("[HtmlUI][Screens] the glyph set describes an action per device, with the built-in labels as the fallback") {
	ActionGuard guard;
	guard.add("test_describe", key(Key::E));
	guard.add("test_describe", joy_button(JoyButton::X, true));
	Ref<HtmlInputGlyphs> g;
	g.instantiate();
	Dictionary d = g->describe_action("test_describe", "keyboard", "xbox");
	CHECK(String(d["kind"]) == (HtmlInputGlyphs::has_builtin_glyphs() ? "svg" : "text")); // text in a build without the bundled art
	CHECK(String(d["label"]) == "E");
	d = g->describe_action("test_describe", "gamepad", "playstation");
	CHECK(String(d["label"]) == "Square");
	g->set_label("playstation", "west", "[]");
	d = g->describe_action("test_describe", "gamepad", "playstation");
	CHECK(String(d["label"]) == "[]");
	d = g->describe_action("no_such_action", "gamepad", "xbox");
	CHECK(String(d["kind"]) == "none");
}

TEST_CASE("[HtmlUI][Screens] selectors: :-godot-device() and ::-godot-virtual-cursor parse") {
	SelectorList list;
	CHECK(css_parse_selector_list(":-godot-device(gamepad) .a", list));
	CHECK(css_parse_selector_list("::-godot-virtual-cursor", list));
	CHECK(css_parse_selector_list(":-godot-inert, :modal, :-godot-holding", list));
	CHECK(css_parse_selector_list(":-godot-device(playstation) .a, :-godot-device(xbox), :-godot-device(switch), :-godot-device(generic), :-godot-device(mouse)", list));
	CHECK_FALSE(css_parse_selector_list(":-godot-device(tablet)", list));
}

// ---------------------------------------------------------------------------------------------------------------------
// gamepad comfort

TEST_CASE("[HtmlUI][Screens] a slanted right stick leaves an overflow-x: hidden axis alone") {
	ActionGuard guard;
	HtmlView::set_input_device("gamepad");
	HtmlView *view = make_view("<div id='box' style='overflow-x:hidden;overflow-y:auto;height:100px;width:200px'><div style='height:600px;width:900px'><button id='b' style='display:block;height:20px'>b</button></div></div>", Size2(300, 200));
	view->set_stick_scroll_speed(1000.0f);
	view->get_element_by_id("b")->focus();
	Input *input = Input::get_singleton();
	input->action_press("html_ui_scroll_down", 0.7f);
	input->action_press("html_ui_scroll_right", 0.7f);
	view->process_frame_for_test(0.1);
	const Vector2 scrolled = view->get_element_by_id("box")->get_scroll_position();
	CHECK(scrolled.y > 10.0f);
	CHECK(scrolled.x == 0.0f);
	input->action_release("html_ui_scroll_down");
	input->action_release("html_ui_scroll_right");
	memdelete(view);
}

TEST_CASE("[HtmlUI][Screens] the right stick scrolls the container under the focus") {
	ActionGuard guard;
	HtmlView::set_input_device("gamepad");
	HtmlView *view = make_view("<div id='box' style='overflow:auto;height:100px;width:200px'><div style='height:600px'><button id='b' style='display:block;height:20px'>b</button></div></div><div style='height:900px'></div>", Size2(300, 200));
	view->set_stick_scroll_speed(1000.0f);
	view->get_element_by_id("b")->focus();
	Input *input = Input::get_singleton();
	input->action_press("html_ui_scroll_down", 1.0f);
	view->process_frame_for_test(0.1);
	const BoxId box = view->get_layout_tree().node_to_box[view->get_element_by_id("box")->get_node()];
	const float inner = view->get_layout_tree().boxes[box].scroll_offset.y;
	CHECK(inner == doctest::Approx(100.0f).epsilon(0.02)); // speed 1000 at full deflection for 0.1 s
	CHECK(view->get_scroll_offset().y == 0.0f); // the container under the focus, not the page

	// The speed follows the square of the deflection, and a stick inside the InputMap's dead zone does nothing.
	input->action_press("html_ui_scroll_down", 0.5f);
	view->process_frame_for_test(0.1);
	// (the InputMap's dead zone, 0.2, is taken off: half a push is (0.5 - 0.2) / 0.8 = 0.375, squared, of the full speed)
	CHECK(view->get_layout_tree().boxes[box].scroll_offset.y - inner == doctest::Approx(100.0f * 0.375f * 0.375f).epsilon(0.05));
	input->action_release("html_ui_scroll_down");
	const float settled = view->get_layout_tree().boxes[box].scroll_offset.y;
	input->action_press("html_ui_scroll_down", 0.1f);
	view->process_frame_for_test(0.1);
	CHECK(view->get_layout_tree().boxes[box].scroll_offset.y == settled);
	input->action_release("html_ui_scroll_down");

	// Up scrolls back, and with the container at its end the page takes over.
	view->set_stick_scroll_speed(100000.0f);
	input->action_press("html_ui_scroll_down", 1.0f);
	view->process_frame_for_test(0.1);
	input->action_release("html_ui_scroll_down");
	CHECK(view->get_layout_tree().boxes[box].scroll_offset.y > 0.0f);
	view->set_stick_scroll_enabled(false);
	const float before = view->get_layout_tree().boxes[box].scroll_offset.y;
	input->action_press("html_ui_scroll_up", 1.0f);
	view->process_frame_for_test(0.1);
	input->action_release("html_ui_scroll_up");
	CHECK(view->get_layout_tree().boxes[box].scroll_offset.y == before);
	HtmlView::set_input_device("keyboard");
	memdelete(view);
}

TEST_CASE("[HtmlUI][Screens] the right stick drives the same action from a joypad motion event") {
	ActionGuard guard;
	HtmlView::set_input_device("gamepad");
	HtmlView *view = make_view("<button id='b'>b</button><div style='height:900px'></div>", Size2(300, 200));
	view->get_element_by_id("b")->focus();
	view->set_stick_scroll_speed(1000.0f);
	view->process_frame_for_test(0.01); // registers the html_ui_scroll_* actions
	Ref<InputEventJoypadMotion> jm;
	jm.instantiate();
	jm->set_axis(JoyAxis::RIGHT_Y);
	jm->set_axis_value(1.0f);
	Input::get_singleton()->parse_input_event(jm);
	Input::get_singleton()->flush_buffered_events();
	view->process_frame_for_test(0.1);
	CHECK(view->get_scroll_offset().y == doctest::Approx(100.0f).epsilon(0.05));
	jm = jm->duplicate();
	jm->set_axis_value(0.0f);
	Input::get_singleton()->parse_input_event(jm);
	Input::get_singleton()->flush_buffered_events();
	view->process_frame_for_test(0.1);
	CHECK(view->get_scroll_offset().y == doctest::Approx(100.0f).epsilon(0.05));
	HtmlView::set_input_device("keyboard");
	memdelete(view);
}

TEST_CASE("[HtmlUI][Screens] scroll-margin and scroll-behavior: smooth on focus") {
	HtmlView *view = make_view("<style>.far { margin-top: 700px; display:block; height:30px; width:100px; scroll-margin: 10px 0 60px 0 } html.smooth { scroll-behavior: smooth }</style><button id='b' class='far'>b</button><div style='height:200px'></div>", Size2(300, 200));
	Ref<HtmlElement> b = view->get_element_by_id("b");
	CHECK(view->get_computed_style(b, "scroll-margin-bottom") == "60px");
	CHECK(view->get_computed_style(b, "scroll-margin") == "10px 0px 60px");
	b->scroll_into_view();
	// Instant: the margin below the button is visible too (button bottom at 730, plus 60, in a 200 px view).
	CHECK(view->get_scroll_offset().y == doctest::Approx(730.0f + 60.0f - 200.0f));
	view->set_scroll_offset(Vector2());
	view->get_document_element()->add_class("smooth");
	view->update_now();
	view->get_element_by_id("b")->scroll_into_view();
	CHECK(view->get_scroll_offset().y == 0.0f); // not yet
	for (int i = 0; i < 4; i++) {
		view->process_frame_for_test(0.05);
	}
	const float mid = view->get_scroll_offset().y;
	CHECK(mid > 0.0f);
	CHECK(mid < 590.0f);
	for (int i = 0; i < 40; i++) {
		view->process_frame_for_test(0.05);
	}
	CHECK(view->get_scroll_offset().y == doctest::Approx(590.0f));
	memdelete(view);
}

TEST_CASE("[HtmlUI][Screens] virtual cursor: the left stick moves it, slows over buttons, A clicks") {
	ActionGuard guard;
	HtmlView::set_input_device("gamepad");
	HtmlView *view = make_view("<button id='b' style='position:absolute;left:150px;top:100px;width:60px;height:40px'>b</button><div id='free' style='position:absolute;left:0;top:0;width:60px;height:40px'></div>", Size2(300, 200));
	view->set_virtual_cursor_enabled(true);
	view->set_virtual_cursor_speed(500.0f);
	view->update_now();
	Ref<HtmlElement> cursor = view->query_selector("godot-virtual-cursor");
	REQUIRE(cursor.is_valid());
	CHECK_FALSE(cursor->has_attribute("hidden"));
	view->set_virtual_cursor_position(Vector2(20, 20));
	view->process_frame_for_test(0.01);
	const Vector2 start = view->get_virtual_cursor_position();
	Input *input = Input::get_singleton();
	input->action_press("html_ui_cursor_right", 1.0f);
	view->process_frame_for_test(0.1);
	const float free_move = view->get_virtual_cursor_position().x - start.x;
	CHECK(free_move == doctest::Approx(50.0f).epsilon(0.05));
	input->action_release("html_ui_cursor_right");

	// Over the button the same push moves the cursor less.
	view->set_virtual_cursor_position(Vector2(160, 110));
	view->process_frame_for_test(0.01);
	const float x0 = view->get_virtual_cursor_position().x;
	input->action_press("html_ui_cursor_right", 1.0f);
	view->process_frame_for_test(0.1);
	input->action_release("html_ui_cursor_right");
	CHECK(view->get_virtual_cursor_position().x - x0 < free_move * 0.5f);

	// At rest over the button it settles on its centre; A clicks it.
	for (int i = 0; i < 30; i++) {
		view->process_frame_for_test(0.05);
	}
	const Vector2 center = view->get_element_by_id("b")->get_bounding_rect().get_center();
	CHECK(view->get_virtual_cursor_position().distance_to(center) < 2.0f);
	Recorder rec;
	view->get_element_by_id("b")->add_event_listener("click", callable_mp(&rec, &Recorder::on).bind("click"));
	view->gui_input(joy_button(JoyButton::A, true));
	view->gui_input(joy_button(JoyButton::A, false));
	CHECK(rec.joined() == "click");

	// The cursor follows the device: back to the keyboard it is hidden, off it is gone.
	HtmlView::set_input_device("keyboard");
	view->update_now();
	CHECK(cursor->has_attribute("hidden"));
	view->set_virtual_cursor_enabled(false);
	view->update_now();
	CHECK(view->query_selector("godot-virtual-cursor").is_null());
	memdelete(view);
}

TEST_CASE("[HtmlUI][Screens] the virtual cursor drags a scrollbar thumb: A holds it, the stick moves it, and the cursor does not settle elsewhere") {
	ActionGuard guard;
	HtmlView::set_input_device("gamepad");
	// A focusable scroll container: left alone, the cursor at rest over it would settle onto its centre.
	HtmlView *view = make_view("<div id='s' tabindex='0' style='position:absolute;left:0;top:0;overflow-y:auto;width:200px;height:100px'><div style='height:400px'></div></div>", Size2(300, 200));
	view->set_virtual_cursor_enabled(true);
	view->set_virtual_cursor_speed(500.0f);
	view->update_now();
	Ref<HtmlElement> s = view->get_element_by_id("s");
	const BoxId box = view->get_layout_tree().node_to_box[s->get_node()];
	ViewScrollbars::Geometry g;
	REQUIRE(view->get_scrollbars().geometry(box, g));
	const Vector2 on_thumb = g.bars[0].thumb.get_center();
	view->set_virtual_cursor_position(on_thumb);
	view->process_frame_for_test(0.01);
	view->gui_input(joy_button(JoyButton::A, true));
	CHECK(view->get_scroller().bar_dragging());
	Input *input = Input::get_singleton();
	input->action_press("html_ui_cursor_down", 1.0f);
	for (int i = 0; i < 4; i++) {
		view->process_frame_for_test(0.05); // 500 px a second down: 25 px a frame, the whole of the thumb's travel and more in four
	}
	input->action_release("html_ui_cursor_down");
	CHECK(s->get_scroll_position().y == doctest::Approx(300.0f)); // at the end
	// Held and at rest on the thumb: the cursor stays where it is (it would settle on the container's centre, 50 px up).
	const Vector2 resting = view->get_virtual_cursor_position();
	for (int i = 0; i < 30; i++) {
		view->process_frame_for_test(0.05);
	}
	CHECK(view->get_virtual_cursor_position().distance_to(resting) < 0.5f);
	view->gui_input(joy_button(JoyButton::A, false));
	CHECK_FALSE(view->get_scroller().bar_dragging());
	HtmlView::set_input_device("keyboard");
	memdelete(view);
}

TEST_CASE("[HtmlUI][Screens] -godot-haptic fires a preset on activation from the gamepad only") {
	ActionGuard guard;
	HtmlView::set_input_device("gamepad");
	HtmlView *view = make_view("<style>.menu { -godot-haptic: heavy } .quiet { -godot-haptic: none }</style><div class='menu'><button id='b'>b</button><button id='q' class='quiet'>q</button></div>");
	Recorder rec;
	view->connect("haptic_requested", callable_mp(&rec, &Recorder::on_haptic));
	CHECK(view->get_computed_style(view->get_element_by_id("b"), "-godot-haptic") == "heavy"); // inherited from the menu
	view->get_element_by_id("b")->focus();
	view->gui_input(joy_button(JoyButton::A, true));
	view->gui_input(joy_button(JoyButton::A, false));
	CHECK(rec.joined() == "haptic:heavy");
	rec.log.clear();
	view->get_element_by_id("q")->focus();
	view->gui_input(joy_button(JoyButton::A, true));
	view->gui_input(joy_button(JoyButton::A, false));
	CHECK(rec.joined() == "");
	HtmlView::set_input_device("keyboard");
	view->get_element_by_id("b")->focus();
	view->gui_input(key(Key::ENTER));
	CHECK(rec.joined() == ""); // a keyboard press does not rumble a pad
	view->haptic("light"); // the script call always reports
	CHECK(rec.joined() == "haptic:light");
	memdelete(view);
}

} // namespace TestHtmlUIScreens
