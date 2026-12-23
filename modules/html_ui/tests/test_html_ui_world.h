/**************************************************************************/
/*  test_html_ui_world.h                                                  */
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

#include "core/input/input_event.h"
#include "core/input/input_map.h"
#include "core/object/callable_mp.h"
#include "scene/3d/camera_3d.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
#include "scene/resources/3d/primitive_meshes.h"
#include "tests/test_macros.h"

#include "modules/html_ui/view/html_element.h"
#include "modules/html_ui/view/html_event.h"
#include "modules/html_ui/view/html_pointer_3d.h"
#include "modules/html_ui/view/html_view.h"
#include "modules/html_ui/view/html_view_3d.h"

// World-space UI (HtmlView3D, HtmlPointer3D) and HDR UI brightness: the ray to page mapping on a quad, a curved screen and a custom
// mesh, the redraw rules, the pointer events a page gets, focus and gamepad routing, and the brightness maths.

namespace TestHtmlUIWorld {

struct Counter : public Object {
	int clicks = 0, downs = 0, ups = 0, moves = 0, wheels = 0, overs = 0, outs = 0, keys = 0, dbls = 0;
	Vector2 last_up, last_down;
	void on_click(const Ref<HtmlEvent> &) { clicks++; }
	void on_dbl(const Ref<HtmlEvent> &) { dbls++; }
	void on_down(const Ref<HtmlEvent> &p_e) {
		downs++;
		last_down = p_e->get_position();
	}
	void on_up(const Ref<HtmlEvent> &p_e) {
		ups++;
		last_up = p_e->get_position();
	}
	void on_move(const Ref<HtmlEvent> &) { moves++; }
	void on_wheel(const Ref<HtmlEvent> &) { wheels++; }
	void on_over(const Ref<HtmlEvent> &) { overs++; }
	void on_out(const Ref<HtmlEvent> &) { outs++; }
	void on_key(const Ref<HtmlEvent> &) { keys++; }
};

static const char *PAGE = "<style>body{margin:0;background:#222;color:#fff} #a{position:absolute;left:100px;top:100px;width:200px;height:100px;background:#444}"
						  " #a:hover{background:#c33} #a:active{background:#3c3} #list{position:absolute;left:400px;top:50px;width:300px;height:200px;overflow:auto}"
						  " .row{height:50px} button{position:absolute;top:300px;width:100px;height:40px} #b1{left:50px} #b2{left:200px} #b3{left:350px}</style>"
						  "<div id='a'>panel</div><div id='list'><div class='row'>1</div><div class='row'>2</div><div class='row'>3</div><div class='row'>4</div><div class='row'>5</div>"
						  "<div class='row'>6</div><div class='row'>7</div><div class='row'>8</div></div><button id='b1'>one</button><button id='b2'>two</button><button id='b3'>three</button>";

// A panel 2 m by 1 m of 800 by 400 px (400 px per metre) in the scene tree, with the test page loaded and laid out.
struct Fixture {
	HtmlView3D *panel;
	Counter rec;
	Fixture(HtmlView3D::Shape p_shape = HtmlView3D::SHAPE_QUAD, const Transform3D &p_xform = Transform3D()) {
		panel = memnew(HtmlView3D);
		panel->set_size(Vector2(2, 1));
		panel->set_resolution(Vector2i(800, 400));
		panel->set_shape(p_shape);
		panel->set_transform(p_xform);
		SceneTree::get_singleton()->get_root()->add_child(panel);
		panel->get_view()->set_manual_clock(true);
		panel->load_html_string(PAGE);
		panel->get_view()->update_now();
	}
	~Fixture() {
		SceneTree::get_singleton()->get_root()->remove_child(panel);
		memdelete(panel);
	}
	HtmlView *view() { return panel->get_view(); }
	Ref<HtmlElement> el(const String &p_id) { return view()->get_element_by_id(p_id); }
	// A ray that lands on the page position from the front.
	void ray_to(const Vector2 &p_page, Vector3 &r_origin, Vector3 &r_direction) {
		const Vector3 target = panel->page_to_world(p_page);
		const Vector3 front = panel->get_global_transform().basis.get_column(2).normalized();
		r_origin = target + front * 2.0f;
		r_direction = -front;
	}
	bool move_to(const Vector2 &p_page, int p_id = 0) {
		Vector3 o, d;
		ray_to(p_page, o, d);
		return panel->pointer_move(p_id, o, d);
	}
	void frames(int p_count) {
		for (int i = 0; i < p_count; i++) {
			view()->process_frame_for_test(0.016);
		}
	}
	void listen_all(const Ref<HtmlElement> &p_el) {
		p_el->add_event_listener("click", callable_mp(&rec, &Counter::on_click));
		p_el->add_event_listener("mousedown", callable_mp(&rec, &Counter::on_down));
		p_el->add_event_listener("mouseup", callable_mp(&rec, &Counter::on_up));
		p_el->add_event_listener("mousemove", callable_mp(&rec, &Counter::on_move));
		p_el->add_event_listener("wheel", callable_mp(&rec, &Counter::on_wheel));
		p_el->add_event_listener("mouseover", callable_mp(&rec, &Counter::on_over));
		p_el->add_event_listener("mouseout", callable_mp(&rec, &Counter::on_out));
	}
};

// The test runner starts with an empty InputMap: give the pad the bindings a project has (and take them away again).
struct PadActions {
	Vector<StringName> added;
	void add(const StringName &p_action, JoyButton p_button) {
		InputMap *map = InputMap::get_singleton();
		if (!map->has_action(p_action)) {
			map->add_action(p_action);
			added.push_back(p_action);
		}
		Ref<InputEventJoypadButton> e;
		e.instantiate();
		e->set_button_index(p_button);
		if (!map->action_has_event(p_action, e)) {
			map->action_add_event(p_action, e);
			if (!added.has(p_action)) {
				added.push_back(p_action);
			}
		}
	}
	PadActions() {
		add("ui_right", JoyButton::DPAD_RIGHT);
		add("ui_left", JoyButton::DPAD_LEFT);
		add("ui_down", JoyButton::DPAD_DOWN);
		add("ui_up", JoyButton::DPAD_UP);
		add("ui_accept", JoyButton::A);
	}
	~PadActions() {
		InputMap *map = InputMap::get_singleton();
		for (const StringName &a : added) {
			map->erase_action(a);
		}
	}
};

static Transform3D placed() {
	// Turned, moved and scaled: the mapping must go through the whole transform.
	Transform3D t;
	t.basis = Basis(Vector3(0, 1, 0), 0.6f).scaled(Vector3(1.5f, 1.5f, 1.5f));
	t.origin = Vector3(3, 1, -2);
	return t;
}

// ---------------------------------------------------------------------------------------------------------------------
// The ray to page mapping

TEST_CASE("[HtmlUI][World][SceneTree] a ray on a quad lands on the page pixel under it") {
	Fixture f;
	Dictionary h = f.panel->raycast(Vector3(0, 0, 3), Vector3(0, 0, -1));
	REQUIRE(bool(h["hit"]));
	CHECK(Vector2(h["page_position"]).is_equal_approx(Vector2(400, 200)));
	CHECK(Vector2(h["uv"]).is_equal_approx(Vector2(0.5, 0.5)));
	CHECK(float(h["distance"]) == doctest::Approx(3.0f));
	CHECK(Vector3(h["normal"]).is_equal_approx(Vector3(0, 0, 1)));
	// Up and to the right of the middle is up and to the right on the page (v counts down).
	h = f.panel->raycast(Vector3(0.5f, 0.25f, 1), Vector3(0, 0, -1));
	CHECK(Vector2(h["page_position"]).is_equal_approx(Vector2(600, 100)));
	// The corners, the outside, the back, and a ray that starts behind the surface.
	CHECK(bool(f.panel->raycast(Vector3(-0.999f, 0.499f, 1), Vector3(0, 0, -1))["hit"]));
	CHECK_FALSE(bool(f.panel->raycast(Vector3(1.01f, 0, 1), Vector3(0, 0, -1))["hit"]));
	CHECK_FALSE(bool(f.panel->raycast(Vector3(0, 0, -1), Vector3(0, 0, 1))["hit"])); // from behind: one sided
	CHECK_FALSE(bool(f.panel->raycast(Vector3(0, 0, 1), Vector3(0, 0, 1))["hit"])); // facing away
	CHECK_FALSE(bool(f.panel->raycast(Vector3(0, 0, 3), Vector3(0, 0, -1), 2.0f)["hit"])); // past max_distance
	f.panel->set_double_sided(true);
	CHECK(bool(f.panel->raycast(Vector3(0, 0, -1), Vector3(0, 0, 1))["hit"]));
}

TEST_CASE("[HtmlUI][World][SceneTree] the mapping goes through the node's whole transform, and back") {
	Fixture f(HtmlView3D::SHAPE_QUAD, placed());
	for (const Vector2 &page : { Vector2(10, 10), Vector2(400, 200), Vector2(790, 395), Vector2(123, 321) }) {
		Vector3 o, d;
		f.ray_to(page, o, d);
		Dictionary h = f.panel->raycast(o, d);
		REQUIRE(bool(h["hit"]));
		CHECK(Vector2(h["page_position"]).is_equal_approx(page));
		CHECK(f.panel->world_to_page(f.panel->page_to_world(page)).is_equal_approx(page));
		CHECK(float(h["distance"]) == doctest::Approx(2.0f * d.length() * 1.0f).epsilon(0.001)); // 2 units out, along a unit direction
	}
	// A slanted ray, not along the normal.
	const Vector3 target = f.panel->page_to_world(Vector2(600, 100));
	const Vector3 origin = target + f.panel->get_global_transform().basis.xform(Vector3(1.0f, -0.5f, 3.0f));
	Dictionary h = f.panel->raycast(origin, (target - origin).normalized());
	REQUIRE(bool(h["hit"]));
	CHECK(Vector2(h["page_position"]).is_equal_approx(Vector2(600, 100)));
}

TEST_CASE("[HtmlUI][World][SceneTree] a curved screen maps by arc, concave and convex") {
	for (const float angle : { 90.0f, -90.0f, 160.0f }) {
		Fixture f(HtmlView3D::SHAPE_CURVED);
		f.panel->set_curve_angle(angle);
		for (const Vector2 &page : { Vector2(5, 20), Vector2(200, 100), Vector2(400, 200), Vector2(700, 300), Vector2(795, 390) }) {
			// From a point in front of the page position, along the surface normal there.
			Vector3 point = f.panel->page_to_world(page);
			const float s = angle > 0 ? 1.0f : -1.0f;
			const float a = Math::deg_to_rad(Math::abs(angle));
			const float theta = (page.x / 800.0f - 0.5f) * a;
			const Vector3 normal = Vector3(-s * Math::sin(theta), 0, Math::cos(theta));
			Dictionary h = f.panel->raycast(point + normal * 0.5f, -normal);
			REQUIRE(bool(h["hit"]));
			CHECK(Vector2(h["page_position"]).is_equal_approx(page));
			CHECK(Vector3(h["point"]).is_equal_approx(point));
			CHECK(Vector3(h["normal"]).is_equal_approx(normal));
			CHECK(f.panel->world_to_page(point).is_equal_approx(page));
		}
		// The arc is as long as the width: the left and right edges are 2 m apart along it.
		const float radius = 2.0f / Math::deg_to_rad(Math::abs(angle));
		const Vector3 left = f.panel->page_to_world(Vector2(0, 200)), right = f.panel->page_to_world(Vector2(800, 200));
		const float chord = 2.0f * radius * Math::sin(Math::deg_to_rad(Math::abs(angle)) * 0.5f);
		CHECK(left.distance_to(right) == doctest::Approx(chord).epsilon(0.001));
		// Beyond the arc and above the top it misses.
		CHECK_FALSE(bool(f.panel->raycast(Vector3(3, 0, 1), Vector3(0, 0, -1))["hit"]));
		CHECK_FALSE(bool(f.panel->raycast(Vector3(0, 0.6f, 1), Vector3(0, 0, -1))["hit"]));
	}
	// A concave screen is seen from inside: a ray from the centre of curvature out to the edge hits the inside of it.
	Fixture f(HtmlView3D::SHAPE_CURVED);
	f.panel->set_curve_angle(90);
	const float radius = 2.0f / Math::deg_to_rad(90.0f);
	const Vector3 centre(0, 0, radius);
	Dictionary h = f.panel->raycast(centre, Vector3(0, 0, -1));
	REQUIRE(bool(h["hit"]));
	CHECK(Vector2(h["page_position"]).is_equal_approx(Vector2(400, 200)));
	const float theta = Math::deg_to_rad(30.0f);
	h = f.panel->raycast(centre, Vector3(Math::sin(theta), 0, -Math::cos(theta)));
	REQUIRE(bool(h["hit"]));
	CHECK(Vector2(h["page_position"]).x == doctest::Approx(800.0f * (theta / Math::deg_to_rad(90.0f) + 0.5f)).epsilon(0.001));
	// From behind the convex side it misses, and double sided finds it.
	CHECK_FALSE(bool(f.panel->raycast(Vector3(0, 0, -5), Vector3(0, 0, 1))["hit"]));
	f.panel->set_double_sided(true);
	CHECK(bool(f.panel->raycast(Vector3(0, 0, -5), Vector3(0, 0, 1))["hit"]));
}

TEST_CASE("[HtmlUI][World][SceneTree] a custom mesh maps through its UVs") {
	Fixture f(HtmlView3D::SHAPE_CUSTOM);
	Ref<PlaneMesh> plane;
	plane.instantiate();
	plane->set_orientation(PlaneMesh::FACE_Z);
	plane->set_size(Vector2(4, 2));
	f.panel->set_custom_mesh(plane);
	Dictionary h = f.panel->raycast(Vector3(0, 0, 3), Vector3(0, 0, -1));
	REQUIRE(bool(h["hit"]));
	CHECK(Vector2(h["page_position"]).is_equal_approx(Vector2(400, 200)));
	h = f.panel->raycast(Vector3(1, 0.5f, 3), Vector3(0, 0, -1));
	REQUIRE(bool(h["hit"]));
	// Whatever way up this mesh's UVs run, the point maps back to the world point it came from.
	const Vector2 page = h["page_position"];
	CHECK(f.panel->page_to_world(page).is_equal_approx(Vector3(1, 0.5f, 0)));
	CHECK(f.panel->world_to_page(Vector3(1, 0.5f, 0)).is_equal_approx(page));
	CHECK_FALSE(bool(f.panel->raycast(Vector3(2.5f, 0, 3), Vector3(0, 0, -1))["hit"]));
	CHECK_FALSE(bool(f.panel->raycast(Vector3(0, 0, -3), Vector3(0, 0, 1))["hit"])); // the plane's front faces +Z
}

// ---------------------------------------------------------------------------------------------------------------------
// Redraw only when the page changed

TEST_CASE("[HtmlUI][World][SceneTree] the viewport redraws when the page painted, and not otherwise") {
	Fixture f;
	f.frames(3);
	const uint64_t settled = f.panel->get_redraw_count();
	CHECK(settled > 0);
	f.frames(40); // nothing changes: no update, no redraw
	CHECK(f.panel->get_redraw_count() == settled);
	f.panel->get_sub_viewport()->set_update_mode(SubViewport::UPDATE_DISABLED); // as the renderer leaves it after its one draw

	f.el("a")->set_style("background", "#00f"); // a repaint
	f.frames(2);
	CHECK(f.panel->get_redraw_count() == settled + 1);
	CHECK(f.panel->get_sub_viewport()->get_update_mode() == SubViewport::UPDATE_ONCE);

	f.el("a")->set_style("background", "#00f"); // the same value again changes nothing
	f.frames(5);
	CHECK(f.panel->get_redraw_count() == settled + 1);

	// An animation redraws every frame it paints.
	f.view()->add_stylesheet_string("@keyframes slide{from{left:100px}to{left:300px}} #a{animation:slide 1s linear infinite}");
	f.frames(2);
	const uint64_t before = f.panel->get_redraw_count();
	f.frames(10);
	CHECK(f.panel->get_redraw_count() >= before + 8);
}

TEST_CASE("[HtmlUI][World][SceneTree] redraw modes and the rate limit") {
	Fixture f;
	f.frames(3);
	f.panel->set_redraw_mode(HtmlView3D::REDRAW_MANUAL);
	const uint64_t manual = f.panel->get_redraw_count();
	f.el("a")->set_style("background", "#0f0");
	f.frames(3);
	CHECK(f.panel->get_redraw_count() == manual); // the page changed; manual mode does not look
	f.panel->request_redraw();
	CHECK(f.panel->get_redraw_count() == manual + 1);

	f.panel->set_redraw_mode(HtmlView3D::REDRAW_ALWAYS);
	CHECK(f.panel->get_sub_viewport()->get_update_mode() == SubViewport::UPDATE_ALWAYS);
	f.panel->set_redraw_mode(HtmlView3D::REDRAW_ON_CHANGE);
	CHECK(f.panel->get_sub_viewport()->get_update_mode() != SubViewport::UPDATE_ALWAYS);

	// A rate limit holds a change back until its time is up.
	f.frames(3);
	f.panel->set_max_redraw_rate(2.0f); // once in 0.5 s
	f.panel->request_redraw(); // starts the clock (the last redraw was just now: it waits)
	const uint64_t c = f.panel->get_redraw_count();
	f.el("a")->set_style("background", "#f0f");
	f.frames(3);
	CHECK(f.panel->get_redraw_count() == c); // too soon
	f.panel->notification(Node::NOTIFICATION_INTERNAL_PROCESS); // process ticks; it adds only a frame of time
	f.panel->set_max_redraw_rate(0.0f);
	f.panel->request_redraw();
	CHECK(f.panel->get_redraw_count() == c + 1);
}

TEST_CASE("[HtmlUI][World][SceneTree] a hidden panel does not redraw, and draws when shown") {
	Fixture f;
	f.frames(3);
	f.panel->hide();
	const uint64_t c = f.panel->get_redraw_count();
	f.el("a")->set_style("background", "#00f");
	f.frames(3);
	CHECK(f.panel->get_redraw_count() == c);
	f.panel->show();
	CHECK(f.panel->get_redraw_count() == c + 1);
}

TEST_CASE("[HtmlUI][World][SceneTree] a panel no camera sees keeps its picture and draws when it comes into view") {
	Fixture f;
	f.frames(3);
	f.panel->set_on_screen_for_test(false);
	CHECK_FALSE(f.panel->is_on_screen());
	CHECK(f.view()->get_process_mode() == Node::PROCESS_MODE_DISABLED); // and its page waits
	const uint64_t c = f.panel->get_redraw_count();
	f.el("a")->set_style("background", "#00f");
	f.frames(3);
	CHECK(f.panel->get_redraw_count() == c); // changed, but nobody is looking
	f.panel->set_on_screen_for_test(true);
	CHECK(f.view()->get_process_mode() == Node::PROCESS_MODE_INHERIT);
	CHECK(f.panel->get_redraw_count() == c + 1); // and one draw brings it up to date
	f.panel->set_on_screen_for_test(false);
	f.panel->set_redraw_when_offscreen(true); // opted in: it draws anyway
	f.el("a")->set_style("background", "#0f0");
	f.frames(2);
	CHECK(f.panel->get_redraw_count() == c + 2);
	// Always mode: the viewport stops updating while it is off screen.
	f.panel->set_redraw_when_offscreen(false);
	f.panel->set_redraw_mode(HtmlView3D::REDRAW_ALWAYS);
	CHECK(f.panel->get_sub_viewport()->get_update_mode() == SubViewport::UPDATE_DISABLED);
	f.panel->set_on_screen_for_test(true);
	CHECK(f.panel->get_sub_viewport()->get_update_mode() == SubViewport::UPDATE_ALWAYS);
}

// ---------------------------------------------------------------------------------------------------------------------
// Pointers: the same events and states as the 2D page

TEST_CASE("[HtmlUI][World][SceneTree] hover, press, click and :active follow a pointer ray") {
	Fixture f(HtmlView3D::SHAPE_QUAD, placed());
	Ref<HtmlElement> a = f.el("a");
	f.listen_all(a);
	CHECK(a->get_computed_style("background-color") == "rgb(68, 68, 68)");
	CHECK(f.move_to(Vector2(600, 300))); // on the panel, off the box
	CHECK(f.panel->is_pointer_inside(0));
	CHECK(f.rec.overs == 0);
	CHECK(f.move_to(Vector2(150, 150)));
	f.view()->update_now();
	CHECK(f.rec.overs == 1);
	CHECK(a->get_computed_style("background-color") == "rgb(204, 51, 51)"); // :hover
	CHECK(f.panel->get_pointer_position(0).is_equal_approx(Vector2(150, 150)));
	CHECK(f.panel->get_pointer_owner() == 0);

	CHECK(f.panel->pointer_button(0, MouseButton::LEFT, true));
	f.view()->update_now();
	CHECK(f.rec.downs == 1);
	CHECK(f.rec.last_down.is_equal_approx(Vector2(150, 150)));
	CHECK(a->get_computed_style("background-color") == "rgb(51, 204, 51)"); // :active
	CHECK(f.panel->pointer_button(0, MouseButton::LEFT, false));
	f.view()->update_now();
	CHECK(f.rec.ups == 1);
	CHECK(f.rec.clicks == 1);
	CHECK(a->get_computed_style("background-color") == "rgb(204, 51, 51)");

	// Moving off the box takes :hover away, and off the panel leaves the page.
	f.move_to(Vector2(600, 350));
	f.view()->update_now();
	CHECK(f.rec.outs == 1);
	CHECK(a->get_computed_style("background-color") == "rgb(68, 68, 68)");
	Vector3 o, d;
	f.ray_to(Vector2(150, 150), o, d);
	CHECK(f.panel->pointer_move(0, o + Vector3(100, 0, 0), d) == false); // aimed past the edge
	CHECK_FALSE(f.panel->is_pointer_inside(0));
	CHECK(f.panel->pointer_button(0, MouseButton::LEFT, true) == false); // a press with no pointer on the page goes nowhere
}

TEST_CASE("[HtmlUI][World][SceneTree] a double click on a panel runs on the view's interaction clock (task 312)") {
	Fixture f;
	Ref<HtmlElement> a = f.el("a");
	a->add_event_listener("dblclick", callable_mp(&f.rec, &Counter::on_dbl));
	CHECK(f.move_to(Vector2(150, 150)));
	auto click = [&]() {
		f.panel->pointer_button(0, MouseButton::LEFT, true);
		f.panel->pointer_button(0, MouseButton::LEFT, false);
	};
	// The view's clock is manual and stepped by the test: 100 ms apart is a double click however fast the machine is, and
	// 700 ms apart is two clicks however slow the test ran (the wall clock sees both pairs a few microseconds apart).
	f.view()->process_frame_for_test(0.0); // the view's clock is the test's from here on
	click();
	f.view()->process_frame_for_test(0.1);
	click();
	CHECK(f.rec.dbls == 1);
	f.view()->process_frame_for_test(0.1);
	click(); // the third press starts a new click
	CHECK(f.rec.dbls == 1);
	f.view()->process_frame_for_test(0.7);
	click();
	CHECK(f.rec.dbls == 1);
	f.view()->process_frame_for_test(0.2);
	click();
	CHECK(f.rec.dbls == 2);
	// Moved away between the presses: not a double click.
	f.view()->process_frame_for_test(1.0);
	click();
	CHECK(f.move_to(Vector2(250, 150)));
	f.view()->process_frame_for_test(0.1);
	click();
	CHECK(f.rec.dbls == 2);
}

TEST_CASE("[HtmlUI][World][SceneTree] a drag carries on past the edge and the release lands outside") {
	Fixture f;
	Ref<HtmlElement> a = f.el("a");
	f.listen_all(f.view()->get_document_element()); // what is under a pointer past the page's edge is the page itself
	f.move_to(Vector2(150, 150));
	f.panel->pointer_button(0, MouseButton::LEFT, true);
	const int moves = f.rec.moves;
	// Aim to the right of the panel: the pointer is no longer on the surface, but it holds a button, so the page follows it.
	Vector3 o, d;
	f.ray_to(Vector2(780, 150), o, d);
	CHECK(f.panel->pointer_move(0, o + Vector3(0.6f, 0, 0), d)); // 240 px past the right edge
	CHECK(f.panel->is_pointer_inside(0));
	CHECK(f.panel->get_pointer_position(0).x == doctest::Approx(1020.0f).epsilon(0.001));
	CHECK(f.rec.moves > moves);
	f.panel->pointer_button(0, MouseButton::LEFT, false);
	CHECK(f.rec.last_up.x == doctest::Approx(1020.0f).epsilon(0.001));
	CHECK_FALSE(f.panel->is_pointer_inside(0)); // let go off the page: it is gone
}

TEST_CASE("[HtmlUI][World][SceneTree] scrolling a pointer scrolls the box under it") {
	Fixture f;
	Ref<HtmlElement> list = f.el("list");
	f.listen_all(list);
	const float y0 = f.el("list")->get_first_child()->get_bounding_rect().position.y;
	f.move_to(Vector2(500, 150));
	CHECK(f.panel->pointer_scroll(0, Vector2(0, 2)));
	f.view()->update_now();
	CHECK(f.rec.wheels == 1);
	const float y1 = f.el("list")->get_first_child()->get_bounding_rect().position.y;
	CHECK(y1 == doctest::Approx(y0 - 96.0f)); // two notches of 48 px
	f.panel->pointer_scroll(0, Vector2(0, -1));
	f.view()->update_now();
	CHECK(f.el("list")->get_first_child()->get_bounding_rect().position.y == doctest::Approx(y0 - 48.0f));
	// Off the list the wheel scrolls nothing in it.
	f.move_to(Vector2(150, 150));
	f.panel->pointer_scroll(0, Vector2(0, 3));
	f.view()->update_now();
	CHECK(f.el("list")->get_first_child()->get_bounding_rect().position.y == doctest::Approx(y0 - 48.0f));
}

TEST_CASE("[HtmlUI][World][SceneTree] two pointers: the one holding a button keeps the page, the nearer panel takes the ray") {
	Fixture f;
	f.listen_all(f.el("a"));
	f.move_to(Vector2(150, 150), 0);
	f.panel->pointer_button(0, MouseButton::LEFT, true);
	f.move_to(Vector2(600, 300), 1); // a second pointer moves while the first holds
	CHECK(f.panel->get_pointer_owner() == 0);
	CHECK_FALSE(f.panel->pointer_button(1, MouseButton::LEFT, true));
	f.panel->pointer_button(0, MouseButton::LEFT, false);
	CHECK(f.rec.clicks == 1);
	f.move_to(Vector2(160, 160), 1); // now free: it takes over
	CHECK(f.panel->get_pointer_owner() == 1);

	// A panel in front of another on the same ray gets the pointer, the one behind does not.
	Fixture g;
	g.panel->set_position(Vector3(0, 0, -1));
	f.panel->set_position(Vector3(0, 0, 0));
	f.panel->pointer_exit(0);
	f.panel->pointer_exit(1);
	CHECK(f.panel->pointer_move(2, Vector3(0, 0, 3), Vector3(0, 0, -1)));
	CHECK_FALSE(g.panel->pointer_move(2, Vector3(0, 0, 3), Vector3(0, 0, -1)));
	f.panel->hide();
	CHECK(g.panel->pointer_move(3, Vector3(0, 0, 3), Vector3(0, 0, -1)));
}

TEST_CASE("[HtmlUI][World][SceneTree] the mouse through a camera") {
	Fixture f;
	Camera3D *camera = memnew(Camera3D);
	SceneTree::get_singleton()->get_root()->add_child(camera);
	camera->set_position(Vector3(0, 0, 3));
	camera->make_current();
	f.listen_all(f.el("a"));
	const Vector3 world = f.panel->page_to_world(Vector2(150, 150));
	const Vector2 screen = camera->unproject_position(world);
	Ref<InputEventMouseMotion> mm;
	mm.instantiate();
	mm->set_position(screen);
	f.panel->input(mm);
	CHECK(f.panel->is_pointer_inside(0));
	CHECK(f.panel->get_pointer_position(0).is_equal_approx(Vector2(150, 150)));
	Ref<InputEventMouseButton> mb;
	mb.instantiate();
	mb->set_position(screen);
	mb->set_button_index(MouseButton::LEFT);
	mb->set_pressed(true);
	f.panel->input(mb);
	mb = mb->duplicate();
	mb->set_pressed(false);
	f.panel->input(mb);
	CHECK(f.rec.clicks == 1);
	CHECK(SceneTree::get_singleton()->get_root()->is_input_handled()); // the page took the click: the game does not
	// A wheel notch from the real mouse.
	Ref<InputEventMouseButton> wheel;
	wheel.instantiate();
	wheel->set_position(camera->unproject_position(f.panel->page_to_world(Vector2(500, 150))));
	wheel->set_button_index(MouseButton::WHEEL_DOWN);
	wheel->set_pressed(true);
	wheel->set_factor(1.0f);
	f.panel->input(wheel);
	CHECK(f.rec.wheels == 0); // the listener is on #a, not the list
	CHECK(f.panel->is_pointer_inside(0));
	// Off the panel the mouse is not over it, and a click there releases focus.
	f.panel->grab_focus();
	Ref<InputEventMouseButton> away;
	away.instantiate();
	away->set_position(Vector2(1, 1));
	away->set_button_index(MouseButton::LEFT);
	away->set_pressed(true);
	f.panel->input(away);
	CHECK_FALSE(f.panel->is_pointer_inside(0));
	CHECK_FALSE(f.panel->has_focus());
	SceneTree::get_singleton()->get_root()->remove_child(camera);
	memdelete(camera);
}

TEST_CASE("[HtmlUI][World][SceneTree] a laser pointer node drives a panel: hover, trigger, thumbstick") {
	Fixture f(HtmlView3D::SHAPE_QUAD);
	f.listen_all(f.el("a"));
	HtmlPointer3D *laser = memnew(HtmlPointer3D);
	laser->set_show_ray(false);
	SceneTree::get_singleton()->get_root()->add_child(laser);
	const Vector3 target = f.panel->page_to_world(Vector2(150, 150));
	laser->set_position(target + Vector3(0.7f, 0.2f, 2.0f)); // off to one side, aimed at the page position
	laser->look_at(target);
	laser->tick_for_test(0.016);
	CHECK(laser->get_target() == f.panel);
	CHECK(laser->has_target_hit());
	CHECK(f.panel->get_pointer_position(1).is_equal_approx(Vector2(150, 150)));
	CHECK(f.rec.overs == 1);
	laser->set_pressed(true);
	laser->tick_for_test(0.016);
	CHECK(f.rec.downs == 1);
	laser->set_pressed(false);
	laser->tick_for_test(0.016);
	CHECK(f.rec.clicks == 1);
	// The thumbstick scrolls the list when the laser is on it.
	laser->look_at(f.panel->page_to_world(Vector2(500, 150)));
	laser->tick_for_test(0.016);
	const float y0 = f.el("list")->get_first_child()->get_bounding_rect().position.y;
	laser->set_scroll_input(Vector2(0, -1)); // stick pulled back: scroll down
	for (int i = 0; i < 10; i++) {
		laser->tick_for_test(0.1);
	}
	f.view()->update_now();
	CHECK(f.el("list")->get_first_child()->get_bounding_rect().position.y < y0 - 100.0f);
	// Turned away, it leaves the page.
	laser->set_scroll_input(Vector2());
	laser->look_at(laser->get_position() + Vector3(0, 5, 0), Vector3(0, 0, 1));
	laser->tick_for_test(0.016);
	CHECK(laser->get_target() == nullptr);
	CHECK_FALSE(f.panel->is_pointer_inside(1));
	SceneTree::get_singleton()->get_root()->remove_child(laser);
	memdelete(laser);
}

// ---------------------------------------------------------------------------------------------------------------------
// Focus, keyboard and gamepad

TEST_CASE("[HtmlUI][World][SceneTree] a focused panel takes the gamepad and keys, an unfocused one does not") {
	PadActions pad;
	Fixture f;
	Ref<HtmlElement> b1 = f.el("b1");
	Ref<HtmlElement> b2 = f.el("b2");
	f.listen_all(b1);
	Ref<InputEventJoypadButton> right;
	right.instantiate();
	right->set_button_index(JoyButton::DPAD_RIGHT);
	right->set_pressed(true);
	f.panel->input(right);
	CHECK_FALSE(f.view()->get_focused_element().is_valid()); // not focused: the event went nowhere

	f.panel->grab_focus();
	CHECK(f.panel->has_focus());
	f.view()->update_now();
	Ref<HtmlElement> first = f.view()->get_focused_element();
	REQUIRE(first.is_valid()); // the first focusable element, so the pad has somewhere to start
	CHECK(first->get_id() == "b1");
	right = right->duplicate();
	right->set_pressed(true);
	f.panel->input(right);
	right = right->duplicate();
	right->set_pressed(false);
	f.panel->input(right);
	f.view()->update_now();
	REQUIRE(f.view()->get_focused_element().is_valid());
	CHECK(f.view()->get_focused_element()->get_id() == "b2"); // spatial navigation to the next button on the right

	// Accept presses it.
	f.el("b2")->add_event_listener("click", callable_mp(&f.rec, &Counter::on_click));
	Ref<InputEventJoypadButton> accept;
	accept.instantiate();
	accept->set_button_index(JoyButton::A);
	accept->set_pressed(true);
	f.panel->input(accept);
	accept = accept->duplicate();
	accept->set_pressed(false);
	f.panel->input(accept);
	CHECK(f.rec.clicks == 1);

	// Keys do the same: Tab moves on.
	Ref<InputEventKey> tab;
	tab.instantiate();
	tab->set_keycode(Key::TAB);
	tab->set_physical_keycode(Key::TAB);
	tab->set_pressed(true);
	f.panel->input(tab);
	f.view()->update_now();
	CHECK(f.view()->get_focused_element()->get_id() == "b3");

	// Only one panel has focus at a time, and gamepad_input off keeps it out.
	Fixture g;
	g.panel->grab_focus();
	CHECK_FALSE(f.panel->has_focus());
	CHECK(g.panel->has_focus());
	g.panel->release_focus();
	CHECK_FALSE(g.panel->has_focus());
}

TEST_CASE("[HtmlUI][World][SceneTree] a press focuses the panel when focus_on_click is on") {
	Fixture f;
	f.move_to(Vector2(150, 150));
	f.panel->pointer_button(0, MouseButton::LEFT, true);
	f.panel->pointer_button(0, MouseButton::LEFT, false);
	CHECK(f.panel->has_focus());
	f.panel->release_focus();
	f.panel->set_focus_on_click(false);
	f.panel->pointer_button(0, MouseButton::LEFT, true);
	f.panel->pointer_button(0, MouseButton::LEFT, false);
	CHECK_FALSE(f.panel->has_focus());
}

// ---------------------------------------------------------------------------------------------------------------------
// HDR UI brightness

TEST_CASE("[HtmlUI][World][HdrMath] the HDR multiplier is paper white over the reference, and exactly 1 off HDR") {
	CHECK(HtmlView::compute_hdr_multiplier(400.0f, 200.0f, true) == doctest::Approx(2.0f));
	CHECK(HtmlView::compute_hdr_multiplier(100.0f, 200.0f, true) == doctest::Approx(0.5f));
	CHECK(HtmlView::compute_hdr_multiplier(400.0f, 200.0f, false) == 1.0f); // an SDR window
	CHECK(HtmlView::compute_hdr_multiplier(0.0f, 200.0f, true) == 1.0f); // no paper white asked for: the reference white
	CHECK(HtmlView::compute_hdr_multiplier(400.0f, 0.0f, true) == 1.0f); // no reference known
	CHECK(HtmlView::compute_hdr_multiplier(1e9f, 80.0f, true) <= 32.0f); // never absurd
}

TEST_CASE("[HtmlUI][World][SceneTree] a screen-space view scales its page by paper white on HDR and not otherwise") {
	HtmlView *view = memnew(HtmlView);
	view->set_size(Size2(200, 100));
	view->load_html_string("<body style='background:#888'>x</body>");
	view->update_now();
	SceneTree::get_singleton()->get_root()->add_child(view);
	CHECK(view->get_hdr_multiplier() == 1.0f);
	CHECK(view->get_painter().get_brightness() == 1.0f);
	view->set_paper_white(300.0f);
	CHECK(view->get_hdr_multiplier() == 1.0f); // no HDR window here: SDR is untouched, whatever paper white says
	view->set_hdr_test_environment(true, true, 200.0f);
	CHECK(view->get_hdr_multiplier() == doctest::Approx(1.5f));
	CHECK(view->get_painter().get_brightness() == doctest::Approx(1.5f));
	view->update_now();
	CHECK(view->get_painter().get_brightness() == doctest::Approx(1.5f)); // survives a repaint
	view->set_paper_white(0.0f);
	CHECK(view->get_hdr_multiplier() == 1.0f);
	view->set_paper_white(100.0f);
	CHECK(view->get_hdr_multiplier() == doctest::Approx(0.5f));
	view->set_hdr_test_environment(true, false, 200.0f); // HDR output switched off
	CHECK(view->get_hdr_multiplier() == 1.0f);
	CHECK(view->get_painter().get_brightness() == 1.0f);
	SceneTree::get_singleton()->get_root()->remove_child(view);
	memdelete(view);
}

TEST_CASE("[HtmlUI][World][HdrMath] the project setting is the default paper white") {
	ProjectSettings::get_singleton()->set_setting("html_ui/hdr/paper_white_nits", 500.0f);
	CHECK(HtmlView::compute_hdr_multiplier(0.0f, 250.0f, true) == doctest::Approx(2.0f));
	CHECK(HtmlView::compute_hdr_multiplier(125.0f, 250.0f, true) == doctest::Approx(0.5f)); // a view's own wins
	CHECK(HtmlView::compute_hdr_multiplier(0.0f, 250.0f, false) == 1.0f);
	ProjectSettings::get_singleton()->set_setting("html_ui/hdr/paper_white_nits", 0.0f);
}

TEST_CASE("[HtmlUI][World][SceneTree] an in-world panel's brightness takes paper white on HDR and is unchanged on SDR") {
	Fixture f;
	Ref<ShaderMaterial> mat = f.panel->get_mesh_instance()->get_material_override();
	REQUIRE(mat.is_valid());
	CHECK(float(mat->get_shader_parameter("brightness")) == 1.0f);
	f.panel->set_brightness(2.0f);
	f.panel->set_paper_white(400.0f);
	CHECK(float(mat->get_shader_parameter("brightness")) == 2.0f); // SDR
	f.panel->set_hdr_test_environment(true, true, 200.0f);
	CHECK(f.panel->get_hdr_multiplier() == doctest::Approx(2.0f));
	CHECK(float(mat->get_shader_parameter("brightness")) == doctest::Approx(4.0f));
	f.panel->set_hdr_test_environment(false);
	CHECK(float(mat->get_shader_parameter("brightness")) == 2.0f);
	// A lit surface is lit by the scene, and an emissive one is the light.
	CHECK(float(mat->get_shader_parameter("emission_amount")) == 1.0f);
	f.panel->set_shading(HtmlView3D::SHADING_LIT);
	CHECK(float(mat->get_shader_parameter("emission_amount")) == 0.0f);
	CHECK(float(mat->get_shader_parameter("albedo_amount")) == 1.0f);
	// The page inside is a plain SDR viewport's: it does not scale itself a second time.
	CHECK(f.view()->get_hdr_multiplier() == 1.0f);
}

} //namespace TestHtmlUIWorld

#endif // _3D_DISABLED
