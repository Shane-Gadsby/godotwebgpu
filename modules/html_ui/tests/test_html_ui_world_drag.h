/**************************************************************************/
/*  test_html_ui_world_drag.h                                             */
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

#ifndef _3D_DISABLED // a world panel is a 3D node

#include "core/object/callable_mp.h"
#include "scene/3d/camera_3d.h"
#include "scene/gui/control.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
#include "tests/test_macros.h"

#include "modules/html_ui/view/html_data_transfer.h"
#include "modules/html_ui/view/html_element.h"
#include "modules/html_ui/view/html_event.h"
#include "modules/html_ui/view/html_view.h"
#include "modules/html_ui/view/html_view_3d.h"

// Drags through HtmlView3D panels (task 252): a drag that leaves one panel's page reaches another panel's page and the viewport's
// Controls, with the same HtmlDataTransfer, through the ray; a cancel lets go of both.

namespace TestHtmlUIWorldDrag {

static const char *SOURCE_PAGE = "<style>body{margin:0;background:#222} #card{position:absolute;left:50px;top:50px;width:100px;height:60px;background:#c93}</style>"
								 "<div id='card' draggable='true'>card</div>";
static const char *TARGET_PAGE = "<style>body{margin:0;background:#222} #slot{position:absolute;left:100px;top:100px;width:200px;height:100px;background:#444}</style>"
								 "<div id='slot'>slot</div>";

// What a page hears of a drag, and what the dragged data was when it got there.
struct Rec : public Object {
	Vector<String> log;
	bool accept = true;
	Ref<HtmlDataTransfer> seen;
	Ref<HtmlDataTransfer> dropped;
	String end_effect;
	void on(const Ref<HtmlEvent> &p_event, const String &p_where) {
		const String type = p_event->get_type();
		log.push_back(type + "@" + p_where);
		if (type == "dragstart") {
			p_event->get_data_transfer()->set_data("application/x-card", "c1");
		}
		if (type == "dragover" && accept) {
			p_event->prevent_default();
		}
		if (type == "dragenter" || type == "dragover") {
			seen = p_event->get_data_transfer();
		}
		if (type == "drop") {
			dropped = p_event->get_data_transfer();
		}
		if (type == "dragend") {
			end_effect = p_event->get_data_transfer()->get_drop_effect();
		}
	}
	String joined() const { return String(",").join(log); }
	int count(const String &p_entry) const {
		int n = 0;
		for (const String &s : log) {
			n += s == p_entry ? 1 : 0;
		}
		return n;
	}
};

template <typename T>
static T *obj(const Variant &p_value) {
	return p_value.get_type() == Variant::OBJECT ? Object::cast_to<T>(static_cast<Object *>(p_value)) : nullptr;
}

static void watch(HtmlView *p_view, Rec &p_rec, const String &p_id, const String &p_where) {
	Ref<HtmlElement> el = p_view->get_element_by_id(p_id);
	REQUIRE(el.is_valid());
	for (const char *t : { "dragstart", "dragend", "dragenter", "dragover", "dragleave", "drop" }) {
		el->add_event_listener(t, callable_mp(&p_rec, &Rec::on).bind(p_where), false);
	}
}

// A Control that takes the drag and counts what Godot's drag and drop tells it.
class DropControl : public Control {
	GDCLASS(DropControl, Control);

protected:
	void _notification(int p_what) {
		if (p_what == NOTIFICATION_DRAG_BEGIN) {
			begins++;
		} else if (p_what == NOTIFICATION_DRAG_END) {
			ends++;
		}
	}

public:
	int begins = 0, ends = 0;
	bool accept = true;
	Variant received;
	bool dropped = false;
	bool can_drop_data(const Point2 &p_point, const Variant &p_data) const override { return accept; }
	void drop_data(const Point2 &p_point, const Variant &p_data) override {
		received = p_data;
		dropped = true;
	}
};

// Panel A (the source) at x -1.5 and panel B at x +1.5, each 2 m by 1 m of 800 by 400 px, and a camera in front of both.
struct World {
	HtmlView3D *a = nullptr, *b = nullptr;
	Camera3D *camera = nullptr;
	Rec rec_a, rec_b;
	World(bool p_with_b = true, bool p_b_first = false) {
		Window *root = SceneTree::get_singleton()->get_root();
		a = make_panel(SOURCE_PAGE, Vector3(-1.5f, 0, 0));
		if (p_with_b && p_b_first) {
			b = make_panel(TARGET_PAGE, Vector3(1.5f, 0, 0));
			root->add_child(b); // its _input comes first
		}
		root->add_child(a);
		a->get_view()->set_manual_clock(true);
		a->load_html_string(SOURCE_PAGE);
		a->get_view()->update_now();
		watch(a->get_view(), rec_a, "card", "card");
		if (p_with_b) {
			if (!b) {
				b = make_panel(TARGET_PAGE, Vector3(1.5f, 0, 0));
				root->add_child(b);
			}
			b->get_view()->set_manual_clock(true);
			b->load_html_string(TARGET_PAGE);
			b->get_view()->update_now();
			watch(b->get_view(), rec_b, "slot", "slot");
		}
		camera = memnew(Camera3D);
		camera->set_position(Vector3(0, 0, 5));
		root->add_child(camera);
		camera->make_current();
	}
	~World() {
		Window *root = SceneTree::get_singleton()->get_root();
		root->remove_child(a);
		memdelete(a);
		if (b) {
			root->remove_child(b);
			memdelete(b);
		}
		root->remove_child(camera);
		memdelete(camera);
	}
	static HtmlView3D *make_panel(const char *, const Vector3 &p_at) {
		HtmlView3D *p = memnew(HtmlView3D);
		p->set_size(Vector2(2, 1));
		p->set_resolution(Vector2i(800, 400));
		p->set_position(p_at);
		return p;
	}
	// A ray straight at the page position of a panel.
	void aim(HtmlView3D *p_panel, const Vector2 &p_page, Vector3 &r_origin, Vector3 &r_direction) {
		r_origin = p_panel->page_to_world(p_page) + Vector3(0, 0, 3);
		r_direction = Vector3(0, 0, -1);
	}
	bool move(const Vector2 &p_page, HtmlView3D *p_panel, int p_id = 1) {
		Vector3 o, d;
		aim(p_panel, p_page, o, d);
		return a->pointer_move(p_id, o, d);
	}
	// A ray from the camera through a screen position.
	void aim_screen(const Vector2 &p_screen, int p_id = 1) {
		a->pointer_move(p_id, camera->project_ray_origin(p_screen), camera->project_ray_normal(p_screen));
	}
	// Picks the card up on A and drags it a little on its own page (past the drag threshold).
	void pick_up_card() {
		move(Vector2(100, 80), a);
		a->pointer_button(1, MouseButton::LEFT, true);
		move(Vector2(100, 160), a);
		REQUIRE(a->get_view()->is_dragging());
	}
};

TEST_CASE("[SceneTree][HtmlUI][World][DragRoute] a drag from one panel's page lands on another panel's page") {
	World w;
	w.pick_up_card();
	CHECK(w.a->get_drag_route(1).is_empty()); // on its own page: the page's own business
	CHECK_FALSE(w.b->get_view()->is_dragging());
	w.rec_a.log.clear();

	w.move(Vector2(200, 150), w.b); // the ray leaves A and points at B's slot
	Dictionary route = w.a->get_drag_route(1);
	REQUIRE_FALSE(route.is_empty());
	CHECK(obj<HtmlView3D>(route["target_panel"]) == w.b);
	CHECK(w.rec_b.joined().contains("dragenter@slot"));
	CHECK(w.rec_b.joined().contains("dragover@slot"));
	CHECK(w.rec_b.seen.is_valid()); // the page got the very transfer the source made
	CHECK(w.rec_b.seen->has_data("application/x-card"));
	CHECK(w.b->get_view()->is_dragging());
	CHECK(w.b->get_view()->get_drag_drop().is_accepting());
	CHECK(w.rec_a.count("drop@card") == 0); // the source page was never the target

	w.rec_b.log.clear();
	w.a->pointer_button(1, MouseButton::LEFT, false); // let go over B
	CHECK(w.rec_b.count("drop@slot") == 1);
	CHECK(w.rec_b.dropped == w.rec_b.seen);
	CHECK(w.rec_a.count("dragend@card") == 1);
	CHECK(w.rec_a.end_effect != "none"); // the source learns its drag was taken
	CHECK_FALSE(w.b->get_view()->is_dragging());
	CHECK_FALSE(w.a->get_view()->is_dragging());
	CHECK(w.a->get_drag_route(1).is_empty());
}

// The real mouse: every panel gets each event through its own input(), in tree order, and the pointer is one for all of them.
static void mouse_through(const Vector2 &p_screen, bool p_down, int p_what) {
	// p_what: 0 motion, 1 press, 2 release. Through the window, so each panel's input() is called in tree order until one takes it.
	Ref<InputEvent> ev;
	if (p_what == 0) {
		Ref<InputEventMouseMotion> mm;
		mm.instantiate();
		mm->set_position(p_screen);
		mm->set_global_position(p_screen);
		mm->set_button_mask(p_down ? BitField<MouseButtonMask>(MouseButtonMask::LEFT) : BitField<MouseButtonMask>());
		ev = mm;
	} else {
		Ref<InputEventMouseButton> mb;
		mb.instantiate();
		mb->set_position(p_screen);
		mb->set_global_position(p_screen);
		mb->set_button_index(MouseButton::LEFT);
		mb->set_pressed(p_what == 1);
		mb->set_button_mask(p_what == 1 ? BitField<MouseButtonMask>(MouseButtonMask::LEFT) : BitField<MouseButtonMask>());
		ev = mb;
	}
	SceneTree::get_singleton()->get_root()->push_input(ev);
}

TEST_CASE("[SceneTree][HtmlUI][World][DragRoute] the mouse drags across panels whichever hears the event first, and the panel under it sees no hover") {
	for (const bool a_first : { true, false }) {
		World w(true, !a_first);
		const Vector2 card = w.camera->unproject_position(w.a->page_to_world(Vector2(100, 80)));
		const Vector2 slot = w.camera->unproject_position(w.b->page_to_world(Vector2(200, 150)));
		const Vector2 nudge = card + Vector2(0, 40);
		// The mouse comes over the card, presses, and moves a little, then across to the slot of the other panel.
		mouse_through(card, false, 0);
		mouse_through(card, true, 1);
		mouse_through(nudge, true, 0);
		REQUIRE(w.a->get_view()->is_dragging());
		w.rec_b.log.clear();
		for (int i = 1; i <= 10; i++) {
			mouse_through(nudge.lerp(slot, float(i) / 10.0f), true, 0);
		}
		CHECK_FALSE(w.b->is_pointer_inside(0)); // B has no hover: the pointer belongs to A while it holds a button
		CHECK(w.rec_b.joined().contains("dragenter@slot"));
		CHECK(w.rec_b.joined().contains("dragover@slot"));
		CHECK(obj<HtmlView3D>(w.a->get_drag_route(0)["target_panel"]) == w.b);
		mouse_through(slot, false, 2);
		CHECK(w.rec_b.count("drop@slot") == 1);
		CHECK(w.rec_a.count("dragend@card") == 1);
		CHECK_FALSE(w.a->get_view()->is_dragging());
		CHECK_FALSE(w.b->get_view()->is_dragging());
	}
}

TEST_CASE("[SceneTree][HtmlUI][World][DragRoute] a page that does not accept the drag gets no drop, and the source ends with no operation") {
	World w;
	w.rec_b.accept = false;
	w.pick_up_card();
	w.move(Vector2(200, 150), w.b);
	CHECK(w.rec_b.joined().contains("dragover@slot"));
	CHECK_FALSE(w.b->get_view()->get_drag_drop().is_accepting());
	w.rec_b.log.clear();
	w.a->pointer_button(1, MouseButton::LEFT, false);
	CHECK(w.rec_b.count("drop@slot") == 0);
	CHECK(w.rec_b.count("dragleave@slot") == 1);
	CHECK(w.rec_a.end_effect == "none");
	CHECK_FALSE(w.b->get_view()->is_dragging());
}

TEST_CASE("[SceneTree][HtmlUI][World][DragRoute] moving from one panel to open space and back leaves and enters the page") {
	World w;
	w.pick_up_card();
	w.move(Vector2(200, 150), w.b);
	REQUIRE(w.b->get_view()->is_dragging());
	w.rec_b.log.clear();
	w.aim_screen(Vector2(256, 20)); // the sky above both panels
	CHECK(w.rec_b.count("dragleave@slot") == 1);
	CHECK_FALSE(w.b->get_view()->is_dragging());
	CHECK(obj<HtmlView3D>(w.a->get_drag_route(1)["target_panel"]) == nullptr);
	w.move(Vector2(200, 150), w.b);
	CHECK(w.b->get_view()->is_dragging());
	w.move(Vector2(120, 120), w.a); // and over its own page again: no route, B lets go
	CHECK_FALSE(w.b->get_view()->is_dragging());
	CHECK(w.a->get_view()->is_dragging());
	w.a->pointer_button(1, MouseButton::LEFT, false);
	CHECK_FALSE(w.a->get_view()->is_dragging());
}

TEST_CASE("[SceneTree][HtmlUI][World][DragRoute] a drag from a panel drops on a Control found by the ray's screen position") {
	World w(false);
	Window *root = SceneTree::get_singleton()->get_root();
	DropControl *target = memnew(DropControl);
	target->set_position(Point2());
	target->set_size(root->get_visible_rect().size);
	root->add_child(target);
	w.pick_up_card();
	CHECK(target->begins == 0); // still on its own page

	const Vector2 right(root->get_visible_rect().size.x * 0.85f, root->get_visible_rect().size.y * 0.5f);
	w.aim_screen(right);
	Dictionary route = w.a->get_drag_route(1);
	REQUIRE_FALSE(route.is_empty());
	CHECK(obj<Control>(route["target_control"]) == target);
	CHECK(target->begins == 1); // Godot's own drag and drop is on in the viewport: its Controls see it begin
	CHECK(root->gui_is_dragging());
	Ref<HtmlDataTransfer> carried = root->gui_get_drag_data();
	REQUIRE(carried.is_valid());
	CHECK(carried->has_data("application/x-card"));

	w.a->pointer_button(1, MouseButton::LEFT, false);
	REQUIRE(target->dropped);
	CHECK(target->received == Variant(carried));
	CHECK(target->ends == 1);
	CHECK_FALSE(root->gui_is_dragging());
	CHECK(w.rec_a.count("dragend@card") == 1);
	CHECK(w.rec_a.end_effect != "none");
	CHECK_FALSE(w.a->get_view()->is_dragging());
	root->remove_child(target);
	memdelete(target);
}

TEST_CASE("[SceneTree][HtmlUI][World][DragRoute] a Control that refuses the drag gets no drop") {
	World w(false);
	Window *root = SceneTree::get_singleton()->get_root();
	DropControl *target = memnew(DropControl);
	target->accept = false;
	target->set_size(root->get_visible_rect().size);
	root->add_child(target);
	w.pick_up_card();
	w.aim_screen(Vector2(root->get_visible_rect().size.x * 0.85f, 100));
	CHECK(obj<Control>(w.a->get_drag_route(1)["target_control"]) == nullptr);
	w.a->pointer_button(1, MouseButton::LEFT, false);
	CHECK_FALSE(target->dropped);
	CHECK(target->ends == 1);
	CHECK(w.rec_a.end_effect == "none");
	root->remove_child(target);
	memdelete(target);
}

TEST_CASE("[SceneTree][HtmlUI][World][DragRoute] a cancel lets go of the page and the Control the ray was over") {
	World w;
	Window *root = SceneTree::get_singleton()->get_root();
	DropControl *target = memnew(DropControl);
	target->set_size(Size2(10, 10)); // a corner of the screen
	root->add_child(target);
	w.pick_up_card();
	w.move(Vector2(200, 150), w.b);
	REQUIRE(w.b->get_view()->is_dragging());
	w.rec_b.log.clear();
	w.a->get_view()->cancel_drag();
	w.a->tick_drag_for_test(); // the frame after
	CHECK(w.rec_b.count("dragleave@slot") == 1);
	CHECK(w.rec_b.count("drop@slot") == 0);
	CHECK_FALSE(w.b->get_view()->is_dragging());
	CHECK(w.a->get_drag_route(1).is_empty());
	CHECK(w.rec_a.end_effect == "none");

	// And over a Control: the viewport's drag ends, its Controls get DRAG_END.
	w.a->pointer_button(1, MouseButton::LEFT, false);
	w.pick_up_card();
	w.aim_screen(Vector2(5, 5));
	REQUIRE(obj<Control>(w.a->get_drag_route(1)["target_control"]) == target);
	REQUIRE(root->gui_is_dragging());
	const int ends = target->ends;
	w.a->get_view()->cancel_drag();
	w.a->tick_drag_for_test();
	CHECK_FALSE(root->gui_is_dragging());
	CHECK(target->ends == ends + 1);
	CHECK_FALSE(target->dropped);
	CHECK(w.a->get_drag_route(1).is_empty());
	w.a->pointer_button(1, MouseButton::LEFT, false);
	root->remove_child(target);
	memdelete(target);
}

TEST_CASE("[SceneTree][HtmlUI][World][DragRoute] a panel that leaves the tree mid-drag lets go of the page it was over") {
	World w;
	Window *root = SceneTree::get_singleton()->get_root();
	w.pick_up_card();
	w.move(Vector2(200, 150), w.b);
	REQUIRE(w.b->get_view()->is_dragging());
	REQUIRE_FALSE(w.a->get_drag_route(1).is_empty());
	w.rec_b.log.clear();
	root->remove_child(w.a); // the scene changes under the drag
	CHECK(w.rec_b.count("dragleave@slot") == 1);
	CHECK_FALSE(w.b->get_view()->is_dragging());
	CHECK(w.a->get_drag_route(1).is_empty());
	root->add_child(w.a); // (the fixture takes it out again)
}

TEST_CASE("[SceneTree][HtmlUI][World][DragRoute] a panel that leaves the tree mid-drag ends the viewport's own drag") {
	World w(false);
	Window *root = SceneTree::get_singleton()->get_root();
	DropControl *target = memnew(DropControl);
	target->set_size(root->get_visible_rect().size);
	root->add_child(target);
	w.pick_up_card();
	w.aim_screen(Vector2(root->get_visible_rect().size.x * 0.85f, 100));
	REQUIRE(root->gui_is_dragging());
	root->remove_child(w.a);
	CHECK_FALSE(root->gui_is_dragging());
	CHECK_FALSE(target->dropped);
	CHECK(target->ends == 1);
	root->add_child(w.a);
	root->remove_child(target);
	memdelete(target);
}

TEST_CASE("[SceneTree][HtmlUI][World][DragRoute] the ghost rides a quad in the world where the ray points") {
	World w;
	w.pick_up_card();
	Vector3 o, d;
	w.aim(w.b, Vector2(200, 150), o, d);
	w.a->pointer_move(1, o, d);
	Dictionary route = w.a->get_drag_route(1);
	REQUIRE_FALSE(route.is_empty());
	Node3D *ghost = obj<Node3D>(route["ghost"]);
	REQUIRE(ghost != nullptr);
	const ObjectID ghost_id = ghost->get_instance_id();
	CHECK(ghost->is_visible());
	// The point the pointer holds on the card stays on the ray: the quad's plane is B's, so the ray meets it at B's slot.
	const Vector3 target = w.b->page_to_world(Vector2(200, 150));
	const Transform3D t = ghost->get_global_transform();
	CHECK(t.basis.get_column(2).is_equal_approx(w.b->get_global_transform().basis.get_column(2)));
	CHECK(Math::abs((target - t.origin).dot(t.basis.get_column(2))) < 0.05f);
	// It follows the ray.
	w.aim(w.b, Vector2(300, 250), o, d);
	w.a->pointer_move(1, o, d);
	const Vector3 moved = ghost->get_global_position() - t.origin;
	CHECK(moved.length() > 0.1f);
	// And it is gone with the drag.
	w.a->pointer_button(1, MouseButton::LEFT, false);
	CHECK(w.a->get_drag_route(1).is_empty());
	CHECK(ObjectDB::get_instance(ghost_id) == nullptr);
}

} // namespace TestHtmlUIWorldDrag

#endif // _3D_DISABLED
