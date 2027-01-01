/**************************************************************************/
/*  test_html_ui_dragdrop.h                                               */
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
#include "core/input/input_event.h"
#include "core/input/input_map.h"
#include "core/io/file_access.h"
#include "core/io/json.h"
#include "core/object/callable_mp.h"
#include "scene/2d/drop_zone_2d.h"
#include "scene/gui/control.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
#include "scene/resources/2d/rectangle_shape_2d.h"
#include "tests/test_macros.h"

#include "modules/html_ui/view/html_data_transfer.h"
#include "modules/html_ui/view/html_element.h"
#include "modules/html_ui/view/html_event.h"
#include "modules/html_ui/view/html_view.h"

// Drag and drop: the HTML processing model (event order, acceptance by cancelling dragover), the data transfer, the drag image,
// auto-scroll, touch and gamepad drags, pointer capture and touch-action, and the hand-off to and from Godot's Controls.

namespace TestHtmlUIDragDrop {

using namespace HtmlUI;

// Logs every drag event as "type@element" and plays the part of the page: the elements named in `accept` cancel dragover.
struct DndLog : public Object {
	Vector<String> log;
	HashSet<String> accept;
	Ref<RefCounted> payload; // set in dragstart when valid
	String effect_allowed;
	Variant dropped; // what a drop read
	String end_effect;
	String start_effect;

	void on(const Ref<HtmlEvent> &p_event, const String &p_name) {
		log.push_back(p_event->get_type() + "@" + p_name);
		Ref<HtmlDataTransfer> dt = p_event->get_data_transfer();
		if (p_event->get_type() == "dragstart" && payload.is_valid() && dt.is_valid()) {
			dt->set_data("application/x-item", payload);
			dt->set_data("text/plain", "an item");
			if (!effect_allowed.is_empty()) {
				dt->set_effect_allowed(effect_allowed);
			}
		}
		if ((p_event->get_type() == "dragover" || p_event->get_type() == "dragenter") && accept.has(p_name)) {
			p_event->prevent_default();
		}
		if (p_event->get_type() == "drop" && dt.is_valid()) {
			dropped = dt->get_data("application/x-item");
		}
		if (p_event->get_type() == "dragend" && dt.is_valid()) {
			end_effect = dt->get_drop_effect();
		}
	}
	// Prevents the default of whatever it hears.
	void on_prevent(const Ref<HtmlEvent> &p_event, const String &p_name) {
		log.push_back(p_event->get_type() + "@" + p_name);
		p_event->prevent_default();
	}
	void on_capture(const Ref<HtmlEvent> &p_event, const String &p_name) {
		log.push_back(p_event->get_type() + "@" + p_name);
		if (p_event->get_type() == "pointerdown") {
			p_event->get_current_target()->set_pointer_capture(p_event->get_pointer_id());
		}
	}
	String joined() const { return String(",").join(log); }
	void clear() { log.clear(); }
};

static const char *drag_types[] = { "dragstart", "drag", "dragend", "dragenter", "dragover", "dragleave", "drop" };

static void watch(HtmlView *p_view, DndLog &p_log, const Vector<String> &p_ids) {
	for (const String &id : p_ids) {
		Ref<HtmlElement> el = p_view->get_element_by_id(id);
		REQUIRE(el.is_valid());
		for (const char *t : drag_types) {
			el->add_event_listener(t, callable_mp(&p_log, &DndLog::on).bind(id), false);
		}
	}
}

static Vector<String> ids(const char *p_a, const char *p_b = nullptr, const char *p_c = nullptr, const char *p_d = nullptr) {
	Vector<String> v;
	for (const char *s : { p_a, p_b, p_c, p_d }) {
		if (s) {
			v.push_back(s);
		}
	}
	return v;
}

static HtmlView *make_view(const String &p_html, Size2 p_size = Size2(400, 400)) {
	HtmlView *view = memnew(HtmlView);
	view->set_size(p_size);
	view->load_html_string(p_html);
	view->update_now();
	view->process_frame_for_test(0.0); // from here on time is the test's: process_frame_for_test advances it
	return view;
}

// Three 100 px rows: a (draggable), b, c.
static const char *ROWS = "<style>body{margin:0} .r{width:100px;height:100px}</style>"
						  "<div class='r' id='a' draggable='true'>A</div><div class='r' id='b'>B</div><div class='r' id='c'>C</div>";

static Ref<InputEventMouseMotion> motion(const Vector2 &p_pos, bool p_down = true) {
	Ref<InputEventMouseMotion> mm;
	mm.instantiate();
	mm->set_position(p_pos);
	mm->set_global_position(p_pos);
	mm->set_button_mask(p_down ? MouseButtonMask::LEFT : MouseButtonMask::NONE);
	return mm;
}

static Ref<InputEventMouseButton> button(const Vector2 &p_pos, bool p_pressed) {
	Ref<InputEventMouseButton> mb;
	mb.instantiate();
	mb->set_position(p_pos);
	mb->set_global_position(p_pos);
	mb->set_button_index(MouseButton::LEFT);
	mb->set_pressed(p_pressed);
	mb->set_button_mask(p_pressed ? MouseButtonMask::LEFT : MouseButtonMask::NONE);
	return mb;
}

static Ref<InputEventScreenTouch> touch(int p_index, const Vector2 &p_pos, bool p_pressed) {
	Ref<InputEventScreenTouch> t;
	t.instantiate();
	t->set_index(p_index);
	t->set_position(p_pos);
	t->set_pressed(p_pressed);
	return t;
}

static Ref<InputEventScreenDrag> touch_drag(int p_index, const Vector2 &p_pos, const Vector2 &p_relative) {
	Ref<InputEventScreenDrag> d;
	d.instantiate();
	d->set_index(p_index);
	d->set_position(p_pos);
	d->set_relative(p_relative);
	return d;
}

static Ref<InputEventAction> action(const char *p_name) {
	Ref<InputEventAction> a;
	a.instantiate();
	a->set_action(p_name);
	a->set_pressed(true);
	return a;
}

// Restores a project setting when it goes out of scope.
struct SettingScope {
	String name;
	Variant old;
	SettingScope(const String &p_name, const Variant &p_value) :
			name(p_name) {
		old = ProjectSettings::get_singleton()->get_setting(p_name);
		ProjectSettings::get_singleton()->set_setting(p_name, p_value);
	}
	~SettingScope() { ProjectSettings::get_singleton()->set_setting(name, old); }
};

// ---------------------------------------------------------------------------------------------------------------------

TEST_CASE("[HtmlUI][DragDrop] data transfer: types, effects and wrapping") {
	Ref<HtmlDataTransfer> dt;
	dt.instantiate();
	dt->set_data("Text", "hello");
	CHECK(dt->has_data("text/plain"));
	CHECK(dt->get_data("TEXT/PLAIN") == Variant("hello"));
	dt->set_data("application/x-thing", 42);
	CHECK(dt->get_types() == PackedStringArray({ "text/plain", "application/x-thing" }));
	dt->clear_data("text");
	CHECK_FALSE(dt->has_data("text/plain"));
	dt->clear_data();
	CHECK(dt->get_types().is_empty());

	CHECK(HtmlDataTransfer::effect_permits("uninitialized", "move"));
	CHECK(HtmlDataTransfer::effect_permits("copyMove", "copy"));
	CHECK_FALSE(HtmlDataTransfer::effect_permits("copyMove", "link"));
	CHECK_FALSE(HtmlDataTransfer::effect_permits("none", "copy"));
	CHECK(HtmlDataTransfer::default_drop_effect("copyLink", false, false, false) == "copy");
	CHECK(HtmlDataTransfer::default_drop_effect("all", true, false, false) == "copy");
	CHECK(HtmlDataTransfer::default_drop_effect("copy", false, true, false) == "copy"); // shift asks for move, which is not allowed
	CHECK(HtmlDataTransfer::default_drop_effect("none", false, false, false) == "none");

	// A Control's value becomes a transfer; one that is already a transfer passes through.
	Dictionary d;
	d["application/x-item"] = 7;
	d["text/plain"] = "seven";
	Ref<HtmlDataTransfer> wrapped = HtmlDataTransfer::from_variant(d);
	CHECK(wrapped->get_data("application/x-item") == Variant(7));
	CHECK(wrapped->get_data("application/x-godot-variant") == Variant(d));
	CHECK(HtmlDataTransfer::from_variant(wrapped) == wrapped);
}

TEST_CASE("[HtmlUI][DragDrop] event order and acceptance by cancelling dragover") {
	HtmlView *view = make_view(ROWS);
	DndLog log;
	log.accept.insert("b");
	watch(view, log, ids("a", "b", "c"));

	view->gui_input(button(Vector2(50, 50), true));
	view->gui_input(motion(Vector2(50, 52)));
	CHECK(log.joined() == ""); // below the threshold
	CHECK_FALSE(view->is_dragging());

	view->gui_input(motion(Vector2(50, 150)));
	CHECK(view->is_dragging());
	CHECK(log.joined() == "dragstart@a,drag@a,dragenter@b,dragover@b");

	log.clear();
	view->gui_input(motion(Vector2(50, 160)));
	CHECK(log.joined() == "drag@a,dragover@b");

	// Leaving b for c: dragenter on the new element before dragleave on the old one; c does not cancel dragover.
	log.clear();
	view->gui_input(motion(Vector2(50, 250)));
	CHECK(log.joined() == "drag@a,dragenter@c,dragleave@b"); // Chrome: dragover waits for the next update, which has no drag before it
	log.clear();
	view->gui_input(motion(Vector2(50, 251)));
	CHECK(log.joined() == "dragover@c");

	// Released over c, which accepts nothing: the release is one more update, then drag and dragleave, then dragend with no operation.
	log.clear();
	view->gui_input(button(Vector2(50, 251), false));
	CHECK(log.joined() == "drag@a,dragover@c,drag@a,dragleave@c,dragend@a");
	CHECK(log.end_effect == "none");
	CHECK_FALSE(view->is_dragging());

	// Over b: drop, then dragend with the operation.
	log.clear();
	view->gui_input(button(Vector2(50, 50), true));
	view->gui_input(motion(Vector2(50, 150)));
	log.clear();
	view->gui_input(button(Vector2(50, 150), false));
	CHECK(log.joined() == "drag@a,dragover@b,drop@b,dragend@a");
	CHECK(log.end_effect == "copy"); // nothing was set: every effect is allowed, which Chrome resolves to a copy
	memdelete(view);
}

TEST_CASE("[HtmlUI][DragDrop] no drop without cancelling dragover, even when dragenter was cancelled") {
	HtmlView *view = make_view(ROWS);
	DndLog log;
	watch(view, log, ids("a", "b"));
	Ref<HtmlElement> b = view->get_element_by_id("b");
	b->add_event_listener("dragenter", callable_mp(&log, &DndLog::on_prevent).bind("b-enter"));
	view->gui_input(button(Vector2(50, 50), true));
	view->gui_input(motion(Vector2(50, 150)));
	view->gui_input(button(Vector2(50, 150), false));
	CHECK_FALSE(log.joined().contains("drop@"));
	CHECK(log.end_effect == "none");
	memdelete(view);
}

TEST_CASE("[HtmlUI][DragDrop] dragstart cancelled: no drag, and the page keeps its mouse events") {
	HtmlView *view = make_view(ROWS);
	DndLog log;
	Ref<HtmlElement> a = view->get_element_by_id("a");
	a->add_event_listener("dragstart", callable_mp(&log, &DndLog::on_prevent).bind("a"));
	a->add_event_listener("mousemove", callable_mp(&log, &DndLog::on).bind("a"));
	view->gui_input(button(Vector2(50, 50), true));
	view->gui_input(motion(Vector2(50, 150)));
	CHECK_FALSE(view->is_dragging());
	CHECK(log.joined() == "dragstart@a");
	view->gui_input(motion(Vector2(50, 70))); // back over a: an ordinary move again
	CHECK(log.joined() == "dragstart@a,mousemove@a");
	memdelete(view);
}

TEST_CASE("[HtmlUI][DragDrop] data carries any Variant, an Object too, from dragstart to drop") {
	HtmlView *view = make_view(ROWS);
	DndLog log;
	log.accept.insert("b");
	Ref<RefCounted> item;
	item.instantiate();
	log.payload = item;
	log.effect_allowed = "copyMove";
	watch(view, log, ids("a", "b"));
	view->gui_input(button(Vector2(50, 50), true));
	view->gui_input(motion(Vector2(50, 150)));
	view->gui_input(button(Vector2(50, 150), false));
	REQUIRE(log.dropped.get_type() == Variant::OBJECT);
	CHECK(log.dropped.operator Object *() == item.ptr());
	CHECK(log.end_effect == "move"); // copyMove with no modifier: move

	// Control held: copy.
	log.clear();
	Ref<InputEventMouseMotion> held = motion(Vector2(50, 150));
	held->set_ctrl_pressed(true);
	view->gui_input(button(Vector2(50, 50), true));
	view->gui_input(motion(Vector2(50, 120)));
	view->gui_input(held);
	Ref<InputEventMouseButton> up = button(Vector2(50, 150), false);
	up->set_ctrl_pressed(true);
	view->gui_input(up);
	CHECK(log.end_effect == "copy");
	memdelete(view);
}

TEST_CASE("[HtmlUI][DragDrop] :-godot-dragging and :-godot-drop-target follow the drag") {
	HtmlView *view = make_view("<style>body{margin:0} .r{width:100px;height:100px} #a:-godot-dragging{opacity:0.5}</style>"
							   "<div class='r' id='a' draggable='true'>A</div><div class='r' id='b'>B</div><div class='r' id='c'>C</div>");
	DndLog log;
	log.accept.insert("b");
	watch(view, log, ids("a", "b", "c"));
	Ref<HtmlElement> a = view->get_element_by_id("a");
	Ref<HtmlElement> b = view->get_element_by_id("b");
	Ref<HtmlElement> c = view->get_element_by_id("c");
	view->gui_input(button(Vector2(50, 50), true));
	view->gui_input(motion(Vector2(50, 150)));
	CHECK(a->matches(":-godot-dragging"));
	CHECK(b->matches(":-godot-drop-target"));
	CHECK_FALSE(c->matches(":-godot-drop-target"));
	view->update_now();
	CHECK(a->get_computed_style("opacity") == "0.5");
	view->gui_input(motion(Vector2(50, 250)));
	CHECK_FALSE(b->matches(":-godot-drop-target")); // c does not accept
	CHECK_FALSE(c->matches(":-godot-drop-target"));
	view->gui_input(button(Vector2(50, 250), false));
	CHECK_FALSE(a->matches(":-godot-dragging"));
	view->update_now();
	CHECK(a->get_computed_style("opacity") == "1");
	memdelete(view);
}

TEST_CASE("[HtmlUI][DragDrop] the drop target is the element that cancelled dragover, not the one under the pointer") {
	HtmlView *view = make_view("<style>body{margin:0} #zone{width:200px;height:200px} #inner{width:50px;height:50px} #a{width:100px;height:100px}</style>"
							   "<div id='a' draggable='true'>A</div><div id='zone'><div id='inner'>x</div></div>");
	DndLog log;
	log.accept.insert("zone");
	watch(view, log, ids("a", "zone", "inner"));
	view->gui_input(button(Vector2(50, 50), true));
	view->gui_input(motion(Vector2(20, 120))); // over inner, a child of zone
	CHECK(view->get_element_by_id("zone")->matches(":-godot-drop-target"));
	CHECK_FALSE(view->get_element_by_id("inner")->matches(":-godot-drop-target"));
	view->gui_input(button(Vector2(20, 120), false));
	CHECK(log.joined().contains("drop@inner,drop@zone")); // dispatched at inner, bubbling to zone
	memdelete(view);
}

TEST_CASE("[HtmlUI][DragDrop] the drag image is a snapshot of the source, styled through :-godot-drag-image") {
	HtmlView *view = make_view("<style>body{margin:0} #a{width:100px;height:100px;background:rgb(0,0,255)} #a:-godot-drag-image{background:rgb(255,0,0)}"
							   " #b{width:100px;height:100px} #img{width:30px;height:30px;background:rgb(0,255,0)}</style>"
							   "<div id='a' draggable='true'>A</div><div id='b'>B</div><div id='img'></div>");
	view->gui_input(button(Vector2(50, 50), true));
	view->gui_input(motion(Vector2(50, 150)));
	REQUIRE(view->is_dragging());
	DragDrop &dd = view->get_drag_drop();
	CHECK(dd.get_ghost_op_count() > 0);
	bool red = false, blue = false;
	for (const PaintOp &op : dd.get_ghost_list().ops) {
		red = red || (op.type == PAINT_BOX && op.color.is_equal_approx(Color(1, 0, 0)));
	}
	// The page itself never shows the drag-image style.
	view->update_now();
	for (const PaintOp &op : view->get_display_list().ops) {
		blue = blue || (op.type == PAINT_BOX && op.color.is_equal_approx(Color(0, 0, 1)));
		CHECK_FALSE((op.type == PAINT_BOX && op.color.is_equal_approx(Color(1, 0, 0))));
	}
	CHECK(red);
	CHECK(blue);
	view->gui_input(button(Vector2(50, 150), false));
	CHECK(dd.get_ghost_op_count() == 0);

	// set_drag_image(element, offset) uses another element.
	struct Starter : public Object {
		void on(const Ref<HtmlEvent> &p_event, const Ref<HtmlElement> &p_image) { p_event->get_data_transfer()->set_drag_image(p_image, Vector2(5, 5)); }
	} starter;
	view->get_element_by_id("a")->add_event_listener("dragstart", callable_mp(&starter, &Starter::on).bind(view->get_element_by_id("img")));
	view->gui_input(button(Vector2(50, 50), true));
	view->gui_input(motion(Vector2(50, 150)));
	bool green = false;
	for (const PaintOp &op : dd.get_ghost_list().ops) {
		green = green || (op.type == PAINT_BOX && op.color.is_equal_approx(Color(0, 1, 0)));
		CHECK_FALSE((op.type == PAINT_BOX && op.color.is_equal_approx(Color(0, 0, 1))));
	}
	CHECK(green);
	view->cancel_drag();
	memdelete(view);
}

TEST_CASE("[HtmlUI][DragDrop] a drag near the edge of a scroll container scrolls it") {
	HtmlView *view = make_view("<style>body{margin:0} #a{width:100px;height:40px} #s{width:200px;height:100px;overflow:auto} #in{height:600px}</style>"
							   "<div id='a' draggable='true'>A</div><div id='s'><div id='in'></div></div>");
	DndLog log;
	log.accept.insert("in");
	watch(view, log, ids("a", "in"));
	Ref<HtmlElement> s = view->get_element_by_id("s");
	const BoxId box = view->get_layout_tree().node_to_box[s->get_node()];
	view->gui_input(button(Vector2(50, 20), true));
	view->gui_input(motion(Vector2(50, 136))); // the scroll container spans y 40..140: 4 px from its bottom edge
	REQUIRE(view->is_dragging());
	CHECK(view->get_layout_tree().boxes[box].scroll_offset.y == 0.0f);
	view->process_frame_for_test(0.1);
	view->process_frame_for_test(0.1);
	CHECK(view->get_layout_tree().boxes[box].scroll_offset.y > 20.0f);
	// Not near an edge: it rests.
	const real_t at = view->get_layout_tree().boxes[box].scroll_offset.y;
	view->gui_input(motion(Vector2(50, 90)));
	view->process_frame_for_test(0.1);
	CHECK(view->get_layout_tree().boxes[box].scroll_offset.y == at);
	view->cancel_drag();
	memdelete(view);
}

TEST_CASE("[HtmlUI][DragDrop] cancel_drag ends a drag with no drop") {
	HtmlView *view = make_view(ROWS);
	DndLog log;
	log.accept.insert("b");
	watch(view, log, ids("a", "b"));
	view->gui_input(button(Vector2(50, 50), true));
	view->gui_input(motion(Vector2(50, 150)));
	log.clear();
	view->cancel_drag();
	CHECK(log.joined() == "drag@a,dragleave@b,dragend@a");
	CHECK(log.end_effect == "none");
	CHECK_FALSE(view->is_dragging());
	// The button is still down: the rest of the gesture does nothing.
	log.clear();
	view->gui_input(motion(Vector2(50, 160)));
	view->gui_input(button(Vector2(50, 160), false));
	CHECK(log.joined() == "");
	memdelete(view);
}

TEST_CASE("[SceneTree][HtmlUI][DragDrop] keyboard and gamepad: pick up, move between accepting targets, put down or cancel") {
	REQUIRE(InputMap::get_singleton());
	if (!InputMap::get_singleton()->has_action("ui_accept")) {
		return; // no default actions in this run
	}
	HtmlView *view = make_view("<style>body{margin:0} .s{width:100px;height:100px;float:left}</style>"
							   "<div class='s' id='s1' tabindex='0'><div id='i1' draggable='true' style='width:50px;height:50px'>i</div></div>"
							   "<div class='s' id='s2' tabindex='0'></div><div class='s' id='s3' tabindex='0'></div>");
	DndLog log;
	log.accept.insert("s1");
	log.accept.insert("s3"); // s2 takes nothing
	watch(view, log, ids("i1", "s1", "s2", "s3"));
	view->get_element_by_id("s1")->focus();

	view->gui_input(action("ui_accept")); // pick up what the focused slot holds
	CHECK(view->is_dragging());
	CHECK(log.joined().begins_with("dragstart@i1,dragstart@s1,drag@i1,drag@s1,dragenter@i1,dragenter@s1,dragover@i1,dragover@s1"));
	CHECK(view->get_element_by_id("s1")->matches(":-godot-drop-target"));

	log.clear();
	view->gui_input(action("ui_right")); // s2 does not accept, so the move lands on s3
	CHECK(view->get_focused_element()->get_id() == "s3");
	CHECK(view->get_element_by_id("s3")->matches(":-godot-drop-target"));
	CHECK(log.joined().contains("dragenter@s3"));
	CHECK(log.joined().contains("dragleave@i1"));
	CHECK(log.joined().contains("dragover@s2")); // asked, and said no

	log.clear();
	view->gui_input(action("ui_accept")); // put down
	CHECK(log.joined() == "drop@s3,dragend@i1,dragend@s1");
	CHECK(log.end_effect == "copy");
	CHECK_FALSE(view->is_dragging());
	CHECK_FALSE(view->get_element_by_id("s3")->matches(":-godot-drop-target"));
	CHECK_FALSE(view->get_element_by_id("i1")->matches(":-godot-dragging"));

	// Cancel: the drag ends with no operation.
	log.clear();
	view->get_element_by_id("s1")->focus();
	view->gui_input(action("ui_accept"));
	CHECK(view->is_dragging());
	view->gui_input(action("ui_cancel"));
	CHECK_FALSE(view->is_dragging());
	CHECK(log.end_effect == "none");
	CHECK_FALSE(log.joined().contains("drop@"));

	// A pad's bottom face button does the same as ui_accept.
	Ref<InputEventJoypadButton> jb;
	jb.instantiate();
	jb->set_button_index(JoyButton::A);
	jb->set_pressed(true);
	view->get_element_by_id("s1")->focus();
	view->gui_input(jb);
	CHECK(view->is_dragging());
	view->cancel_drag();
	memdelete(view);
}

TEST_CASE("[SceneTree][HtmlUI][DragDrop] a project action ui_html_pick_up takes over from ui_accept") {
	if (!InputMap::get_singleton() || !InputMap::get_singleton()->has_action("ui_accept")) {
		return;
	}
	HtmlView *view = make_view("<div id='i1' draggable='true' tabindex='0' style='width:50px;height:50px'>i</div>");
	view->get_element_by_id("i1")->focus();
	InputMap::get_singleton()->add_action("ui_html_pick_up");
	view->gui_input(action("ui_accept"));
	CHECK_FALSE(view->is_dragging()); // ui_accept now only clicks
	view->gui_input(action("ui_html_pick_up"));
	CHECK(view->is_dragging());
	view->cancel_drag();
	InputMap::get_singleton()->erase_action("ui_html_pick_up");
	memdelete(view);
}

TEST_CASE("[HtmlUI][DragDrop] pick_up and put_down from script") {
	HtmlView *view = make_view(ROWS);
	DndLog log;
	log.accept.insert("a");
	watch(view, log, ids("a", "b"));
	CHECK_FALSE(view->pick_up(view->get_element_by_id("b"))); // nothing draggable there
	CHECK(view->pick_up(view->get_element_by_id("a")));
	CHECK(view->is_dragging());
	CHECK(view->put_down());
	CHECK(log.joined().contains("drop@a,dragend@a"));
	CHECK_FALSE(view->put_down());
	memdelete(view);
}

TEST_CASE("[HtmlUI][DragDrop] touch: touch-action none drags at once, a long press picks up otherwise") {
	HtmlView *view = make_view("<style>body{margin:0} .r{width:100px;height:100px}</style>"
							   "<div class='r' id='a' draggable='true' style='touch-action:none'>A</div><div class='r' id='b'>B</div>"
							   "<div class='r' id='c' draggable='true'>C</div><div class='r' id='d'>D</div>");
	DndLog log;
	log.accept.insert("b");
	log.accept.insert("d");
	watch(view, log, ids("a", "b", "c", "d"));
	// touch-action: none: past the drag threshold it is a drag.
	view->gui_input(touch(0, Vector2(50, 50), true));
	view->gui_input(touch_drag(0, Vector2(50, 150), Vector2(0, 100)));
	CHECK(view->is_dragging());
	CHECK(log.joined() == "dragstart@a,drag@a,dragenter@b,dragover@b");
	log.clear();
	view->gui_input(touch(0, Vector2(50, 150), false));
	CHECK(log.joined() == "drag@a,dragover@b,drop@b,dragend@a");

	// Default touch-action: moving first scrolls (nothing here), a hold picks the element up.
	log.clear();
	view->gui_input(touch(0, Vector2(50, 250), true));
	view->process_frame_for_test(0.6);
	CHECK(view->is_dragging());
	CHECK(log.joined().begins_with("dragstart@c"));
	view->gui_input(touch_drag(0, Vector2(50, 350), Vector2(0, 100)));
	CHECK(log.joined().contains("dragenter@d"));
	log.clear();
	view->gui_input(touch(0, Vector2(50, 350), false));
	CHECK(log.joined() == "dragover@d,drop@d,dragend@c");

	// Moving before the hold is over is a scroll, not a drag.
	log.clear();
	view->gui_input(touch(0, Vector2(50, 250), true));
	view->gui_input(touch_drag(0, Vector2(50, 300), Vector2(0, 50)));
	view->process_frame_for_test(0.6);
	CHECK_FALSE(view->is_dragging());
	view->gui_input(touch(0, Vector2(50, 300), false));
	memdelete(view);
}

// ---------------------------------------------------------------------------------------------------------------------
// Pointer capture and pointer events

TEST_CASE("[HtmlUI][Pointer] mouse capture: moves and the release go to the capturing element") {
	HtmlView *view = make_view("<style>body{margin:0} .r{width:100px;height:100px}</style><div class='r' id='cap'>c</div><div class='r' id='other'>o</div>");
	DndLog log;
	Ref<HtmlElement> cap = view->get_element_by_id("cap");
	Ref<HtmlElement> other = view->get_element_by_id("other");
	cap->add_event_listener("pointerdown", callable_mp(&log, &DndLog::on_capture).bind("cap"));
	for (const char *t : { "pointermove", "pointerup", "mousemove", "mouseup", "gotpointercapture", "lostpointercapture" }) {
		cap->add_event_listener(t, callable_mp(&log, &DndLog::on).bind("cap"));
		other->add_event_listener(t, callable_mp(&log, &DndLog::on).bind("other"));
	}
	view->gui_input(button(Vector2(50, 50), true));
	CHECK(cap->has_pointer_capture(1));
	CHECK(log.joined() == "pointerdown@cap,gotpointercapture@cap");
	log.clear();
	view->gui_input(motion(Vector2(50, 150)));
	CHECK(log.joined() == "pointermove@cap,mousemove@cap");
	log.clear();
	view->gui_input(button(Vector2(50, 150), false));
	CHECK(log.joined() == "pointerup@cap,mouseup@cap,lostpointercapture@cap");
	CHECK_FALSE(cap->has_pointer_capture(1));
	// Without capture the same moves go to what is under the pointer.
	log.clear();
	view->gui_input(motion(Vector2(50, 160), false));
	CHECK(log.joined() == "pointermove@other,mousemove@other");
	memdelete(view);
}

TEST_CASE("[HtmlUI][Pointer] release_pointer_capture ends the capture; a pointer that is not down cannot capture") {
	HtmlView *view = make_view("<style>body{margin:0} .r{width:100px;height:100px}</style><div class='r' id='cap'>c</div><div class='r' id='other'>o</div>");
	DndLog log;
	Ref<HtmlElement> cap = view->get_element_by_id("cap");
	Ref<HtmlElement> other = view->get_element_by_id("other");
	cap->add_event_listener("pointerdown", callable_mp(&log, &DndLog::on_capture).bind("cap"));
	cap->add_event_listener("lostpointercapture", callable_mp(&log, &DndLog::on).bind("cap"));
	other->add_event_listener("pointermove", callable_mp(&log, &DndLog::on).bind("other"));
	ERR_PRINT_OFF;
	cap->set_pointer_capture(1);
	ERR_PRINT_ON;
	CHECK_FALSE(cap->has_pointer_capture(1));
	view->gui_input(button(Vector2(50, 50), true));
	CHECK(cap->has_pointer_capture(1));
	cap->release_pointer_capture(1);
	CHECK(log.joined().contains("lostpointercapture@cap"));
	log.clear();
	view->gui_input(motion(Vector2(50, 150)));
	CHECK(log.joined() == "pointermove@other");
	memdelete(view);
}

TEST_CASE("[HtmlUI][Pointer] touch fires pointer events, captured by the element it landed on") {
	HtmlView *view = make_view("<style>body{margin:0} .r{width:100px;height:100px}</style><div class='r' id='a'>a</div><div class='r' id='b'>b</div>");
	struct Seen : public Object {
		Vector<String> log;
		void on(const Ref<HtmlEvent> &p_event, const String &p_name) {
			log.push_back(vformat("%s@%s:%d:%s", p_event->get_type(), p_name, p_event->get_pointer_id(), p_event->get_pointer_type()));
		}
	} seen;
	for (const char *id : { "a", "b" }) {
		Ref<HtmlElement> el = view->get_element_by_id(id);
		for (const char *t : { "pointerdown", "pointermove", "pointerup", "gotpointercapture", "lostpointercapture" }) {
			el->add_event_listener(t, callable_mp(&seen, &Seen::on).bind(String(id)));
		}
	}
	view->gui_input(touch(0, Vector2(50, 50), true));
	view->gui_input(touch_drag(0, Vector2(50, 60), Vector2(0, 10)));
	view->gui_input(touch_drag(0, Vector2(50, 150), Vector2(0, 90))); // over b: still a's
	view->gui_input(touch(0, Vector2(50, 150), false));
	CHECK(String(",").join(seen.log) == "pointerdown@a:2:touch,gotpointercapture@a:2:touch,pointermove@a:2:touch,pointermove@a:2:touch,pointerup@a:2:touch,lostpointercapture@a:2:touch");
	// A second finger is another pointer.
	seen.log.clear();
	view->gui_input(touch(1, Vector2(50, 150), true));
	CHECK(seen.log[0] == "pointerdown@b:3:touch");
	view->gui_input(touch(1, Vector2(50, 150), false));
	memdelete(view);
}

TEST_CASE("[HtmlUI][Pointer] touch-action: a touch scrolls only where the page allows, and the page gets pointercancel when the view scrolls") {
	const char *html = "<style>body{margin:0} .s{width:200px;height:100px;overflow:auto} .in{height:600px}</style>"
					   "<div class='s' id='free'><div class='in'></div></div>"
					   "<div class='s' id='none' style='touch-action:none'><div class='in'></div></div>"
					   "<div class='s' id='px' style='touch-action:pan-x'><div class='in'></div></div>"
					   "<div class='s' id='py' style='touch-action:pan-y'><div class='in'></div></div>";
	HtmlView *view = make_view(html);
	struct Seen : public Object {
		Vector<String> log;
		void on(const Ref<HtmlEvent> &p_event, const String &p_name) { log.push_back(p_event->get_type() + "@" + p_name); }
	} seen;
	auto scroll_y = [&](const char *p_id) {
		return view->get_layout_tree().boxes[view->get_layout_tree().node_to_box[view->get_element_by_id(p_id)->get_node()]].scroll_offset.y;
	};
	auto swipe_up = [&](const char *p_id) {
		const Vector2 start = view->get_element_by_id(p_id)->get_bounding_rect().get_center();
		view->gui_input(touch(0, start, true));
		view->gui_input(touch_drag(0, start + Vector2(0, -30), Vector2(0, -30)));
		view->gui_input(touch_drag(0, start + Vector2(0, -50), Vector2(0, -20)));
		view->gui_input(touch(0, start + Vector2(0, -50), false));
	};
	for (const char *id : { "free", "none", "px", "py" }) {
		Ref<HtmlElement> el = view->get_element_by_id(id);
		el->add_event_listener("pointercancel", callable_mp(&seen, &Seen::on).bind(String(id)));
		el->add_event_listener("pointermove", callable_mp(&seen, &Seen::on).bind(String(id)));
	}
	CHECK(view->get_element_by_id("none")->get_computed_style("touch-action") == "none");
	CHECK(view->get_element_by_id("px")->get_computed_style("touch-action") == "pan-x");
	CHECK(view->get_element_by_id("free")->get_computed_style("touch-action") == "auto");

	swipe_up("free");
	CHECK(scroll_y("free") == 50.0f);
	// The first move reaches the page, then the view takes the touch to scroll it: pointercancel, and no more pointer events.
	CHECK(String(",").join(seen.log) == "pointermove@free,pointercancel@free");

	seen.log.clear();
	swipe_up("none");
	CHECK(scroll_y("none") == 0.0f);
	CHECK(String(",").join(seen.log) == "pointermove@none,pointermove@none"); // the page has the touch

	seen.log.clear();
	swipe_up("px");
	CHECK(scroll_y("px") == 0.0f); // only sideways
	swipe_up("py");
	CHECK(scroll_y("py") == 50.0f);
	memdelete(view);
}

// ---------------------------------------------------------------------------------------------------------------------
// Godot's drag and drop

class DropTarget : public Control {
	GDCLASS(DropTarget, Control);

protected:
	void _notification(int p_what) {
		if (p_what == NOTIFICATION_DRAG_BEGIN) {
			drag_begins++;
		} else if (p_what == NOTIFICATION_DRAG_END) {
			drag_ends++;
		}
	}

public:
	int drag_begins = 0, drag_ends = 0;
	Variant received;
	bool dropped = false;
	bool can_drop_data(const Point2 &p_point, const Variant &p_data) const override { return true; }
	void drop_data(const Point2 &p_point, const Variant &p_data) override {
		received = p_data;
		dropped = true;
	}
};

class DragSource : public Control {
	GDCLASS(DragSource, Control);
};

TEST_CASE("[SceneTree][HtmlUI][DragDrop] a drag from the page drops on a Control, which gets the data transfer") {
	Window *root = SceneTree::get_singleton()->get_root();
	HtmlView *view = make_view(ROWS);
	DropTarget *target = memnew(DropTarget);
	target->set_position(Point2(450, 0));
	target->set_size(Size2(100, 100));
	root->add_child(view);
	root->add_child(target);
	DndLog log;
	Ref<RefCounted> item;
	item.instantiate();
	log.payload = item;
	log.accept.insert("b");
	watch(view, log, ids("a", "b"));

	view->gui_input(button(Vector2(50, 50), true));
	view->gui_input(motion(Vector2(50, 150)));
	CHECK_FALSE(root->gui_is_dragging());
	log.clear();
	view->gui_input(motion(Vector2(450, 50))); // outside the view: Godot's drag and drop takes the drag
	CHECK(root->gui_is_dragging());
	CHECK(view->get_drag_drop().is_native());
	CHECK(log.joined().contains("dragleave@b"));
	Ref<HtmlDataTransfer> carried = root->gui_get_drag_data();
	REQUIRE(carried.is_valid());
	CHECK(carried->get_data("application/x-item").operator Object *() == item.ptr());
	CHECK(carried->get_source()->get_id() == "a");

	log.clear();
	root->gui_perform_drop_at(Point2(10, 10), target);
	REQUIRE(target->dropped);
	Ref<HtmlDataTransfer> got = target->received;
	REQUIRE(got.is_valid());
	CHECK(got == carried);
	CHECK(got->get_data("application/x-item").operator Object *() == item.ptr());
	CHECK(log.joined() == "dragend@a");
	CHECK(log.end_effect == "copy"); // the Control took it: the operation the drag had, Chrome's default for every effect allowed
	CHECK_FALSE(view->is_dragging());
	root->remove_child(view);
	root->remove_child(target);
	memdelete(view);
	memdelete(target);
}

TEST_CASE("[SceneTree][HtmlUI][DragDrop] a drag from the page that nobody takes ends with dragend and no operation") {
	Window *root = SceneTree::get_singleton()->get_root();
	HtmlView *view = make_view(ROWS);
	root->add_child(view);
	DndLog log;
	watch(view, log, ids("a", "b"));
	view->gui_input(button(Vector2(50, 50), true));
	view->gui_input(motion(Vector2(50, 150)));
	view->gui_input(motion(Vector2(450, 50)));
	REQUIRE(root->gui_is_dragging());
	log.clear();
	root->gui_perform_drop_at(Point2(), nullptr); // dropped nowhere
	CHECK(log.joined() == "dragend@a");
	CHECK(log.end_effect == "none");
	CHECK_FALSE(view->is_dragging());
	root->remove_child(view);
	memdelete(view);
}

TEST_CASE("[SceneTree][HtmlUI][DragDrop] a Control's drag drops into the page") {
	Window *root = SceneTree::get_singleton()->get_root();
	HtmlView *view = make_view(ROWS);
	DragSource *source = memnew(DragSource);
	source->set_size(Size2(10, 10));
	root->add_child(view);
	root->add_child(source);
	DndLog log;
	log.accept.insert("b");
	watch(view, log, ids("a", "b", "c"));
	Ref<RefCounted> item;
	item.instantiate();
	Dictionary data;
	data["application/x-item"] = item;
	data["text/plain"] = "from a control";
	source->force_drag(data, nullptr);
	REQUIRE(root->gui_is_dragging());

	// The Viewport asks while the pointer moves over the page.
	CHECK_FALSE(view->can_drop_data(Point2(50, 250), data)); // over c: not accepted
	CHECK(log.joined() == "dragenter@c,dragover@c");
	log.clear();
	CHECK(view->can_drop_data(Point2(50, 150), data));
	CHECK(log.joined() == "dragenter@b,dragleave@c,dragover@b");
	CHECK(view->get_element_by_id("b")->matches(":-godot-drop-target"));
	CHECK(view->is_dragging());

	log.clear();
	root->gui_perform_drop_at(Point2(50, 150), view);
	CHECK(log.joined().ends_with("drop@b"));
	CHECK(log.dropped.operator Object *() == item.ptr());
	CHECK_FALSE(view->is_dragging());
	CHECK_FALSE(view->get_element_by_id("b")->matches(":-godot-drop-target"));
	root->remove_child(view);
	root->remove_child(source);
	memdelete(view);
	memdelete(source);
}

TEST_CASE("[SceneTree][HtmlUI][DragDrop] a Control's drag that leaves or is cancelled gives the page dragleave") {
	Window *root = SceneTree::get_singleton()->get_root();
	HtmlView *view = make_view(ROWS);
	DragSource *source = memnew(DragSource);
	root->add_child(view);
	root->add_child(source);
	DndLog log;
	log.accept.insert("b");
	watch(view, log, ids("b"));
	source->force_drag(String("plain text"), nullptr);
	CHECK(view->can_drop_data(Point2(50, 150), String("plain text")));
	log.clear();
	root->gui_cancel_drag();
	CHECK(log.joined() == "dragleave@b");
	CHECK_FALSE(view->is_dragging());
	root->remove_child(view);
	root->remove_child(source);
	memdelete(view);
	memdelete(source);
}

// ---------------------------------------------------------------------------------------------------------------------
// Chrome's drag and drop, recorded: dragdrop_trace/record.mjs drives Chrome 159 with real pointer input (Input.dispatchMouseEvent
// and Input.dispatchDragEvent) over dragdrop_trace/fixture.html and stores, per scenario, every drag event the page saw as
// "type@target dropEffect" (and " cancelled" when a listener cancelled it). The same page and the same pointer path are replayed on
// a HtmlView here, and the events must be the same, in the same order, with the same dropEffect.

struct TraceListener : public Object {
	Dictionary cfg;
	Vector<String> events;
	String prop(const String &p_group, const String &p_id) const {
		Dictionary g = cfg.get(p_group, Dictionary());
		return g.has(p_id) ? String(g[p_id]) : String();
	}
	bool flag(const String &p_group, const String &p_id) const {
		Dictionary g = cfg.get(p_group, Dictionary());
		return g.has(p_id) && bool(g[p_id]);
	}
	// What each element of the fixture does about each event (fixture.html's listeners).
	void act(const Ref<HtmlEvent> &p_event, const String &p_id) {
		const String t = p_event->get_type();
		Ref<HtmlDataTransfer> dt = p_event->get_data_transfer();
		if (t == "dragstart") {
			dt->set_data("text/plain", "item");
			if (cfg.has("effectAllowed") && cfg["effectAllowed"].get_type() == Variant::STRING) {
				dt->set_effect_allowed(cfg["effectAllowed"]);
			}
			if (bool(cfg.get("dragstartPrevent", false))) {
				p_event->prevent_default();
			}
		}
		if (t == "dragenter" && flag("enter", p_id)) {
			p_event->prevent_default();
		}
		if (t == "dragover" && flag("over", p_id)) {
			p_event->prevent_default();
			const String effect = prop("effect", p_id);
			if (!effect.is_empty()) {
				dt->set_drop_effect(effect);
			}
		}
		if (t == "drop" && flag("drop", p_id)) {
			p_event->prevent_default();
		}
	}
	// The document's listener in the page: one line per event, after every element had its say.
	void log(const Ref<HtmlEvent> &p_event) {
		Ref<HtmlElement> target = p_event->get_target();
		Ref<HtmlDataTransfer> dt = p_event->get_data_transfer();
		events.push_back(vformat("%s@%s %s%s", p_event->get_type(), target->get_id(), dt->get_drop_effect(), p_event->get_default_prevented() ? " cancelled" : ""));
	}
};

TEST_CASE("[HtmlUI][DragDrop][ChromeTrace] the drag events are the ones Chrome 159 sent for the same pointer path") {
	const String dir = String(__FILE__).get_base_dir().path_join("dragdrop_trace");
	Ref<FileAccess> fa = FileAccess::open(dir.path_join("chrome_trace.json"), FileAccess::READ);
	REQUIRE_MESSAGE(fa.is_valid(), "chrome_trace.json is missing: node dragdrop_trace/record.mjs --out dragdrop_trace/chrome_trace.json");
	Variant parsed = JSON::parse_string(fa->get_as_text());
	REQUIRE(parsed.get_type() == Variant::DICTIONARY);
	Dictionary scenarios = Dictionary(parsed)["scenarios"];
	Ref<FileAccess> fx = FileAccess::open(dir.path_join("fixture.html"), FileAccess::READ);
	REQUIRE(fx.is_valid());
	const String fixture = fx->get_as_text();
	CHECK(scenarios.size() >= 20);

	for (const Variant &key : scenarios.keys()) {
		const String name = key;
		Dictionary sc = scenarios[key];
		INFO(name);
		HtmlView *view = make_view(fixture, Size2(800, 600));
		TraceListener listener;
		listener.cfg = sc["cfg"];
		static const char *types[] = { "dragstart", "drag", "dragenter", "dragover", "dragleave", "drop", "dragend" };
		for (const char *id : { "html", "body", "a", "b", "c", "p", "q", "t" }) {
			Ref<HtmlElement> el = view->get_element_by_id(id);
			REQUIRE(el.is_valid());
			for (const char *t : types) {
				el->add_event_listener(t, callable_mp(&listener, &TraceListener::act).bind(String(id)));
			}
		}
		Ref<HtmlElement> html = view->get_element_by_id("html");
		for (const char *t : types) {
			html->add_event_listener(t, callable_mp(&listener, &TraceListener::log));
		}

		Vector<String> steps;
		for (const Variant &st : Array(sc["steps"])) {
			steps.push_back(st);
		}
		Vector2 at;
		for (int i = 0; i < steps.size(); i++) {
			const Vector<String> parts = steps[i].split(" ");
			const Vector2 p(parts.size() > 1 ? parts[1].to_float() : 0, parts.size() > 2 ? parts[2].to_float() : 0);
			const String op = parts[0];
			if (op == "down") {
				view->gui_input(button(p, true));
			} else if (op == "move") {
				// Chrome's drag started here and the page heard nothing until the first dragEnter; the first move that matters is that one.
				if (i + 1 >= steps.size() || !steps[i + 1].begins_with("over")) {
					view->gui_input(motion(p));
				}
			} else if (op == "over") {
				view->gui_input(motion(p));
			} else if (op == "drop") {
				view->gui_input(button(p, false));
			} else if (op == "cancel") {
				view->cancel_drag();
			}
			at = p;
		}
		Vector<String> got = listener.events;
		if (view->is_dragging()) {
			view->cancel_drag(); // the scenario stops mid-drag
		}
		Vector<String> want;
		for (const Variant &e : Array(sc["events"])) {
			want.push_back(e);
		}
		if (name == "cancel") {
			// Input.dispatchDragEvent's dragCancel only ends the source's side. A cancelled drag in a browser (Escape) is Blink's
			// CancelDragAndDrop: `drag` and dragleave on the element the pointer was over, then dragend.
			want.insert(want.size() - 1, "dragleave@b none");
			want.insert(want.size() - 2, "drag@a none");
		}
		CHECK_MESSAGE(String(",").join(got) == String(",").join(want), vformat("%s\n  ours:   %s\n  chrome: %s", name, String(", ").join(got), String(", ").join(want)));
		memdelete(view);
	}
}

TEST_CASE("[HtmlUI][DragDrop][ChromeTrace] dragenter is not repeated at the body when nothing accepts the drag") {
	// The HTML spec has dragenter fall back to the body; Chrome 159 does not (dragdrop_trace: nothing_accepts, enter_only): the
	// element under the pointer gets dragenter once, and the body only hears it by bubbling.
	struct BodyEars : public Object {
		Vector<String> targets;
		void on(const Ref<HtmlEvent> &p_event) { targets.push_back(p_event->get_target()->get_id()); }
	} ears;
	HtmlView *view = make_view(ROWS);
	Ref<HtmlElement> body = view->get_element_by_id("a")->get_parent();
	REQUIRE(body.is_valid());
	body->add_event_listener("dragenter", callable_mp(&ears, &BodyEars::on));
	view->gui_input(button(Vector2(50, 50), true));
	view->gui_input(motion(Vector2(50, 150)));
	view->gui_input(motion(Vector2(50, 250)));
	view->gui_input(button(Vector2(50, 250), false));
	CHECK(String(",").join(ears.targets) == "b,c");
	memdelete(view);
}

TEST_CASE("[SceneTree][HtmlUI][DragDrop] the drag image follows the transforms of the element's ancestors, 2D and 3D") {
	// The boxes are what Chrome gives getBoundingClientRect() for the same pages (dragdrop_trace/bbox.mjs).
	struct Case {
		const char *name;
		const char *html;
		Rect2 chrome;
		bool projected; // the ghost carries a projected (3D) layer
	};
	static const Case cases[] = {
		{ "rotate90", "<style>body{margin:0}#w{position:absolute;left:100px;top:100px;width:200px;height:100px;transform:rotate(90deg)}#a{width:100px;height:50px;background:#36f}</style><div id=w><div id=a draggable=true></div></div>", Rect2(200, 50, 50, 100), false },
		{ "rotate30_nested", "<style>body{margin:0}#w{position:absolute;left:100px;top:100px;width:200px;height:100px;transform:rotate(30deg)}#m{margin:10px 20px;transform:scale(1.5)}#a{width:100px;height:50px;background:#36f}</style><div id=w><div id=m><div id=a draggable=true></div></div></div>", Rect2(84.83f, 44.53f, 167.4f, 139.95f), false },
		{ "tilt_y", "<style>body{margin:0}#w{position:absolute;left:100px;top:50px;width:300px;height:200px;perspective:500px}#in{width:300px;height:200px;transform:rotateY(50deg)}#a{width:100px;height:100px;margin-left:20px;background:#36f}</style><div id=w><div id=in><div id=a draggable=true></div></div></div>", Rect2(145.66f, 25.13f, 84.13f, 124.87f), true },
		{ "tilt_x_preserve", "<style>body{margin:0}#w{position:absolute;left:100px;top:50px;width:300px;height:200px;perspective:600px;transform-style:preserve-3d;transform:rotateX(40deg)}#a{width:100px;height:100px;margin:20px;background:#36f;transform:translateZ(30px)}</style><div id=w><div id=a draggable=true></div></div>", Rect2(113.16f, 65.19f, 105.26f, 80.64f), true },
	};
	Window *root = SceneTree::get_singleton()->get_root();
	for (const Case &c : cases) {
		INFO(c.name);
		HtmlView *view = make_view(c.html, Size2(600, 400));
		root->add_child(view);
		const Vector2 grab_point = c.chrome.get_center();
		view->gui_input(button(grab_point, true));
		view->gui_input(motion(grab_point + Vector2(0, 8)));
		REQUIRE(view->is_dragging());
		DragDrop &dd = view->get_drag_drop();
		Control *ghost = dd.get_ghost(*view);
		REQUIRE(ghost != nullptr);
		// The snapshot is the box as drawn, and it sits over it: moved with the pointer from there.
		CHECK(Math::abs(ghost->get_size().x - c.chrome.size.x) < 1.5f);
		CHECK(Math::abs(ghost->get_size().y - c.chrome.size.y) < 1.5f);
		CHECK(Math::abs(ghost->get_position().x - c.chrome.position.x) < 1.5f);
		CHECK(Math::abs(ghost->get_position().y - c.chrome.position.y) < 1.5f);
		bool moving_layer = false, projected = false;
		for (const PaintOp &op : dd.get_ghost_list().ops) {
			if (op.type == PAINT_PUSH_LAYER) {
				moving_layer = moving_layer || op.x().viewport_index >= 0 || op.x().transform != Transform2D();
				projected = projected || op.x().viewport_index >= 0;
			}
		}
		CHECK(moving_layer);
		CHECK(projected == c.projected);
		view->gui_input(motion(grab_point + Vector2(40, 108)));
		CHECK(Math::abs(ghost->get_position().x - (c.chrome.position.x + 40)) < 1.5f);
		CHECK(Math::abs(ghost->get_position().y - (c.chrome.position.y + 100)) < 1.5f);
		view->cancel_drag();
		root->remove_child(view);
		memdelete(view);
	}
}

// What the lead of a gamepad drag sees: the page's rows on the left, a Control on the right.
static const char *PAD_ROWS = "<style>body{margin:0} .r{width:100px;height:100px}</style>"
							  "<div class='r' id='a' draggable='true' tabindex='0'>A</div><div class='r' id='b' tabindex='0'>B</div>";

TEST_CASE("[SceneTree][HtmlUI][DragDrop] gamepad: a drag moves onto a Control, back to the page, and drops on either") {
	Window *root = SceneTree::get_singleton()->get_root();
	HtmlView *view = make_view(PAD_ROWS, Size2(300, 300));
	DropTarget *target = memnew(DropTarget);
	target->set_position(Point2(450, 20));
	target->set_size(Size2(100, 100));
	root->add_child(view);
	root->add_child(target);
	DndLog log;
	log.accept.insert("b");
	Ref<RefCounted> item;
	item.instantiate();
	log.payload = item;
	watch(view, log, ids("a", "b"));
	DragDrop &dd = view->get_drag_drop();

	view->get_element_by_id("a")->focus();
	view->gui_input(action("ui_accept"));
	REQUIRE(view->is_dragging());
	CHECK_FALSE(dd.is_native());
	CHECK(target->drag_begins == 0);

	// Right of the page there is the Control, which takes drops: the page's target is left, Godot's drag begins.
	log.clear();
	view->gui_input(action("ui_right"));
	CHECK(dd.get_control_target() == target->get_instance_id());
	CHECK(dd.is_native());
	CHECK(root->gui_is_dragging());
	CHECK(target->drag_begins == 1);
	CHECK(log.joined().contains("dragleave@a"));
	CHECK(dd.is_accepting());
	CHECK(dd.has_ghost());

	// Back to the left: the row that accepts takes it, and the Control is left.
	log.clear();
	view->gui_input(action("ui_left"));
	CHECK(dd.get_control_target() == ObjectID());
	CHECK(view->get_element_by_id("b")->matches(":-godot-drop-target"));
	CHECK(log.joined().contains("dragenter@b"));

	// And onto the Control again, which is where it is put down.
	view->gui_input(action("ui_right"));
	REQUIRE(dd.get_control_target() == target->get_instance_id());
	log.clear();
	view->gui_input(action("ui_accept"));
	CHECK(target->dropped);
	CHECK(HtmlDataTransfer::from_variant(target->received)->get_data("application/x-item").operator Object *() == item.ptr());
	CHECK(log.joined() == "dragend@a");
	CHECK(log.end_effect == "copy");
	CHECK(target->drag_ends == 1);
	CHECK_FALSE(root->gui_is_dragging());
	CHECK_FALSE(view->is_dragging());

	// Again, and this time put down on the page after visiting the Control.
	target->dropped = false;
	view->get_element_by_id("a")->focus();
	view->gui_input(action("ui_accept"));
	view->gui_input(action("ui_right"));
	REQUIRE(dd.get_control_target() == target->get_instance_id());
	view->gui_input(action("ui_left"));
	log.clear();
	view->gui_input(action("ui_accept"));
	CHECK_FALSE(target->dropped);
	CHECK(log.joined().contains("drop@b"));
	CHECK(log.joined().ends_with("dragend@a"));
	CHECK(target->drag_ends == 2);
	CHECK_FALSE(root->gui_is_dragging());
	CHECK_FALSE(view->is_dragging());

	// Cancelled over the Control: nothing dropped, dragend with no operation.
	view->get_element_by_id("a")->focus();
	view->gui_input(action("ui_accept"));
	view->gui_input(action("ui_right"));
	REQUIRE(dd.get_control_target() == target->get_instance_id());
	log.clear();
	view->gui_input(action("ui_cancel"));
	CHECK_FALSE(target->dropped);
	CHECK(log.joined() == "dragend@a");
	CHECK(log.end_effect == "none");
	CHECK_FALSE(root->gui_is_dragging());
	root->remove_child(view);
	root->remove_child(target);
	memdelete(view);
	memdelete(target);
}

#ifndef PHYSICS_2D_DISABLED
TEST_CASE("[SceneTree][HtmlUI][DragDrop] a DropZone2D in the world takes drags by gamepad and pointer, and knows of them from the start") {
	Window *root = SceneTree::get_singleton()->get_root();
	HtmlView *view = make_view(PAD_ROWS, Size2(300, 300));
	root->add_child(view);
	Ref<RectangleShape2D> rect;
	rect.instantiate();
	rect->set_size(Size2(100, 100));
	DropZone2D *zones[2];
	for (int i = 0; i < 2; i++) {
		zones[i] = memnew(DropZone2D);
		zones[i]->set_shape(rect);
		zones[i]->set_position(Vector2(500 + i * 150, 70));
		root->add_child(zones[i]);
	}
	DndLog log;
	Ref<RefCounted> item;
	item.instantiate();
	log.payload = item;
	watch(view, log, ids("a", "b"));

	SUBCASE("Gamepad") {
		view->get_element_by_id("a")->focus();
		view->gui_input(action("ui_accept"));
		REQUIRE(view->is_dragging());
		CHECK_FALSE(root->gui_is_dragging()); // Still the page's own drag.
		CHECK(zones[0]->is_drag_possible());
		CHECK_FALSE(zones[0]->is_drag_over());
		view->gui_input(action("ui_right"));
		CHECK(zones[0]->is_drag_over());
		view->gui_input(action("ui_right"));
		CHECK_FALSE(zones[0]->is_drag_over());
		CHECK(zones[1]->is_drag_over());
		view->gui_input(action("ui_accept"));
		CHECK(log.end_effect == "copy");
		CHECK_FALSE(zones[1]->is_drag_over());
		CHECK_FALSE(zones[1]->is_drag_possible());
	}

	SUBCASE("A drag that never leaves the page") {
		view->get_element_by_id("a")->focus();
		view->gui_input(action("ui_accept"));
		CHECK(zones[1]->is_drag_possible());
		view->cancel_drag();
		CHECK_FALSE(zones[1]->is_drag_possible());
	}

	SUBCASE("The page goes away in the middle") {
		view->get_element_by_id("a")->focus();
		view->gui_input(action("ui_accept"));
		CHECK(zones[0]->is_drag_possible());
		memdelete(view);
		view = nullptr;
		SceneTree::get_singleton()->process(0.01);
		CHECK_FALSE(zones[0]->is_drag_possible());
	}

	for (DropZone2D *zone : zones) {
		memdelete(zone);
	}
	if (view) {
		memdelete(view);
	}
}
#endif // PHYSICS_2D_DISABLED

TEST_CASE("[SceneTree][HtmlUI][DragDrop] gamepad: a Control that takes nothing is not a target") {
	Window *root = SceneTree::get_singleton()->get_root();
	HtmlView *view = make_view(PAD_ROWS, Size2(300, 300));
	DragSource *plain = memnew(DragSource); // can_drop_data is false
	plain->set_position(Point2(450, 20));
	plain->set_size(Size2(100, 100));
	root->add_child(view);
	root->add_child(plain);
	view->get_element_by_id("a")->focus();
	view->gui_input(action("ui_accept"));
	REQUIRE(view->is_dragging());
	view->gui_input(action("ui_right"));
	CHECK(view->get_drag_drop().get_control_target() == ObjectID());
	CHECK_FALSE(view->get_drag_drop().is_native());
	view->cancel_drag();
	root->remove_child(view);
	root->remove_child(plain);
	memdelete(view);
	memdelete(plain);
}

struct EmulationScope {
	bool old;
	EmulationScope(bool p_value) {
		old = Input::get_singleton()->is_emulating_mouse_from_touch();
		Input::get_singleton()->set_emulate_mouse_from_touch(p_value);
	}
	~EmulationScope() { Input::get_singleton()->set_emulate_mouse_from_touch(old); }
};

TEST_CASE("[SceneTree][HtmlUI][DragDrop] touch: a drag leaving the page reaches Controls without emulate_mouse_from_touch") {
	EmulationScope no_emulation(false);
	Window *root = SceneTree::get_singleton()->get_root();
	HtmlView *view = make_view("<style>body{margin:0} .r{width:100px;height:100px}</style>"
							   "<div class='r' id='a' draggable='true' style='touch-action:none'>A</div><div class='r' id='b'>B</div>",
			Size2(300, 300));
	DropTarget *target = memnew(DropTarget);
	target->set_position(Point2(450, 20));
	target->set_size(Size2(100, 100));
	root->add_child(view);
	root->add_child(target);
	DndLog log;
	Ref<RefCounted> item;
	item.instantiate();
	log.payload = item;
	watch(view, log, ids("a", "b"));

	view->gui_input(touch(0, Vector2(50, 50), true));
	view->gui_input(touch_drag(0, Vector2(50, 150), Vector2(0, 100)));
	REQUIRE(view->is_dragging());
	CHECK_FALSE(view->get_drag_drop().is_native());
	view->gui_input(touch_drag(0, Vector2(350, 60), Vector2(300, -90))); // out of the page
	CHECK(view->get_drag_drop().is_native());
	CHECK(root->gui_is_dragging());
	view->gui_input(touch_drag(0, Vector2(500, 60), Vector2(150, 0))); // over the Control
	log.clear();
	view->gui_input(touch(0, Vector2(500, 60), false));
	CHECK(target->dropped);
	CHECK(HtmlDataTransfer::from_variant(target->received)->get_data("application/x-item").operator Object *() == item.ptr());
	CHECK(log.joined() == "dragend@a");
	CHECK_FALSE(root->gui_is_dragging());
	CHECK_FALSE(view->is_dragging());

	// Lifting the finger over nothing: no drop, no operation.
	target->dropped = false;
	view->gui_input(touch(0, Vector2(50, 50), true));
	view->gui_input(touch_drag(0, Vector2(50, 150), Vector2(0, 100)));
	view->gui_input(touch_drag(0, Vector2(350, 260), Vector2(300, 110)));
	CHECK(view->get_drag_drop().is_native());
	log.clear();
	view->gui_input(touch(0, Vector2(350, 260), false));
	CHECK_FALSE(target->dropped);
	CHECK(log.end_effect == "none");
	CHECK_FALSE(root->gui_is_dragging());

	// Cancelled (the system took the touch): the Viewport's drag ends without a drop.
	view->gui_input(touch(0, Vector2(50, 50), true));
	view->gui_input(touch_drag(0, Vector2(50, 150), Vector2(0, 100)));
	view->gui_input(touch_drag(0, Vector2(500, 60), Vector2(450, -90)));
	REQUIRE(root->gui_is_dragging());
	view->cancel_drag();
	CHECK_FALSE(root->gui_is_dragging());
	CHECK_FALSE(target->dropped);

	// A stretched window (a phone, the project's canvas_items stretch): the mouse the touch hands over is in the Viewport's own
	// coordinates, so the drop still lands on the Control under the finger. Pushed as screen coordinates, it fell short by the scale.
	const Window::ContentScaleMode old_mode = root->get_content_scale_mode();
	const real_t old_factor = root->get_content_scale_factor();
	root->set_content_scale_mode(Window::CONTENT_SCALE_MODE_CANVAS_ITEMS);
	root->set_content_scale_factor(2.0);
	REQUIRE(root->get_final_transform() != Transform2D());
	view->gui_input(touch(0, Vector2(50, 50), true));
	view->gui_input(touch_drag(0, Vector2(50, 150), Vector2(0, 100)));
	view->gui_input(touch_drag(0, Vector2(350, 60), Vector2(300, -90)));
	view->gui_input(touch_drag(0, Vector2(500, 60), Vector2(150, 0)));
	view->gui_input(touch(0, Vector2(500, 60), false));
	CHECK(target->dropped);
	root->set_content_scale_factor(old_factor);
	root->set_content_scale_mode(old_mode);

	root->remove_child(view);
	root->remove_child(target);
	memdelete(view);
	memdelete(target);
}

// The picture's hand in the view (which lies at the canvas's origin): its top left and what it is held by.
static Control *ghost_of(HtmlView *p_view) {
	for (int i = p_view->get_viewport()->get_child_count(true) - 1; i >= 0; i--) {
		Control *c = Object::cast_to<Control>(p_view->get_viewport()->get_child(i, true));
		if (c && c != p_view && c->is_set_as_top_level()) {
			return c;
		}
	}
	return nullptr;
}

TEST_CASE("[SceneTree][HtmlUI][DragDrop] a drag that comes back over its own view keeps its picture and drag events moving") {
	Window *root = SceneTree::get_singleton()->get_root();
	HtmlView *view = make_view(ROWS);
	root->add_child(view);
	DndLog log;
	watch(view, log, ids("a", "b"));
	SEND_GUI_MOUSE_BUTTON_EVENT(Vector2(50, 50), MouseButton::LEFT, MouseButtonMask::LEFT, Key::NONE);
	SEND_GUI_MOUSE_MOTION_EVENT(Vector2(50, 150), MouseButtonMask::LEFT, Key::NONE);
	SEND_GUI_MOUSE_MOTION_EVENT(Vector2(450, 50), MouseButtonMask::LEFT, Key::NONE);
	REQUIRE(view->get_drag_drop().is_native());
	view->process_frame_for_test(0.02);
	REQUIRE(ghost_of(view));
	const Vector2 held = Vector2(450, 50) - ghost_of(view)->get_position();
	// Back over the page, onto rows that do not take it (the empty page beside them lets the pointer through), and on.
	for (const Vector2 &at : { Vector2(60, 170), Vector2(50, 130), Vector2(70, 150) }) {
		log.clear();
		SEND_GUI_MOUSE_MOTION_EVENT(at, MouseButtonMask::LEFT, Key::NONE);
		view->process_frame_for_test(0.02);
		REQUIRE(view->get_drag_drop().is_native());
		CHECK(ghost_of(view)->get_position().is_equal_approx(at - held));
		CHECK(log.log.count("drag@a") == 1);
		// A pointer that rests moves nothing.
		log.clear();
		view->process_frame_for_test(0.02);
		CHECK_FALSE(log.log.has("drag@a"));
	}
	SEND_GUI_MOUSE_BUTTON_RELEASED_EVENT(Vector2(60, 170), MouseButton::LEFT, MouseButtonMask::NONE, Key::NONE);
	CHECK_FALSE(view->is_dragging());
	root->remove_child(view);
	memdelete(view);
}

TEST_CASE("[SceneTree][HtmlUI][DragDrop] the picture glides back, trails and is pulled, when asked to") {
	HtmlView *view = make_view(ROWS);
	SceneTree::get_singleton()->get_root()->add_child(view);
	view->set_reduced_motion(HtmlView::MOTION_NO_PREFERENCE);
	view->update_now();
	const auto drag_to = [&](const Vector2 &p_to) {
		view->gui_input(button(Vector2(50, 50), true));
		view->gui_input(motion(Vector2(60, 60)));
		view->gui_input(motion(p_to));
	};

	SUBCASE("Off: it is gone at once") {
		drag_to(Vector2(50, 250));
		CHECK(ghost_of(view));
		view->gui_input(button(Vector2(50, 250), false));
		CHECK_FALSE(ghost_of(view));
	}
	SUBCASE("Refused: back to where it came from") {
		view->set_drag_glide(0.2);
		drag_to(Vector2(50, 250));
		view->gui_input(button(Vector2(50, 250), false));
		Control *ghost = ghost_of(view);
		REQUIRE(ghost);
		const real_t start = ghost->get_position().y;
		CHECK(start > 150);
		CHECK(view->get_element_by_id("a")->matches(":-godot-dragging"));
		view->process_frame_for_test(0.1);
		ghost = ghost_of(view);
		REQUIRE(ghost);
		CHECK(ghost->get_position().y < start * 0.3);
		view->process_frame_for_test(0.11);
		CHECK_FALSE(ghost_of(view));
		CHECK_FALSE(view->get_element_by_id("a")->matches(":-godot-dragging"));
	}
	SUBCASE("Less motion: gone at once") {
		view->set_drag_glide(0.2);
		view->set_reduced_motion(HtmlView::MOTION_REDUCE);
		drag_to(Vector2(50, 250));
		view->gui_input(button(Vector2(50, 250), false));
		CHECK_FALSE(ghost_of(view));
	}
	SUBCASE("Weight: it trails the pointer, leans, and arrives") {
		view->set_drag_weight(1);
		drag_to(Vector2(60, 60));
		view->process_frame_for_test(1);
		const Vector2 rest = ghost_of(view)->get_position();
		view->gui_input(motion(Vector2(260, 60)));
		view->process_frame_for_test(0.03);
		CHECK(ghost_of(view)->get_position().x > rest.x + 10);
		CHECK(ghost_of(view)->get_position().x < rest.x + 150);
		CHECK(ghost_of(view)->get_rotation() > 0.01);
		for (int i = 0; i < 100; i++) {
			view->process_frame_for_test(0.02);
		}
		CHECK(ghost_of(view)->get_position().is_equal_approx(rest + Vector2(200, 0)));
		CHECK(Math::abs(ghost_of(view)->get_rotation()) < 0.001);
		view->gui_input(button(Vector2(260, 60), false));
	}
	SUBCASE("Pull: over a slot that takes it, it leans to its middle, and lands there") {
		view->set_drag_pull(0.5);
		view->set_drag_glide(0.2);
		DndLog log;
		log.accept.insert("c");
		watch(view, log, ids("c"));
		drag_to(Vector2(50, 230)); // Held 60 below its top, it would be at 170; in c it would be at 200.
		for (int i = 0; i < 50; i++) {
			view->process_frame_for_test(0.02);
		}
		CHECK(ghost_of(view)->get_position().y == doctest::Approx(185).epsilon(0.001));
		view->gui_input(button(Vector2(50, 230), false));
		view->process_frame_for_test(0.199);
		REQUIRE(ghost_of(view));
		CHECK(ghost_of(view)->get_position().is_equal_approx(Vector2(0, 200)));
		view->process_frame_for_test(0.01);
		CHECK_FALSE(ghost_of(view));
	}
	memdelete(view);
}

} // namespace TestHtmlUIDragDrop
