/**************************************************************************/
/*  test_html_ui_world_extras.h                                           */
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

#include "scene/gui/color_rect.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
#include "scene/resources/3d/primitive_meshes.h"
#include "tests/test_macros.h"

#include "modules/html_ui/view/html_view.h"
#include "modules/html_ui/view/html_view_3d.h"

// Task 237's leftovers: a held pointer carries on past the edge of a custom mesh, and the Controls in a page's slots follow paper white.

namespace TestHtmlUIWorldExtras {

TEST_CASE("[SceneTree][HtmlUI][World] a pointer holding a button carries on past the edge of a custom mesh") {
	HtmlView3D *panel = memnew(HtmlView3D);
	panel->set_size(Vector2(2, 1));
	panel->set_resolution(Vector2i(800, 400));
	panel->set_shape(HtmlView3D::SHAPE_CUSTOM);
	Ref<PlaneMesh> plane;
	plane.instantiate();
	plane->set_orientation(PlaneMesh::FACE_Z);
	plane->set_size(Vector2(4, 2));
	panel->set_custom_mesh(plane);
	SceneTree::get_singleton()->get_root()->add_child(panel);
	panel->get_view()->set_manual_clock(true);
	panel->load_html_string("<body style='margin:0;background:#333'>x</body>");
	panel->get_view()->update_now();

	const Vector3 front(0, 0, 3), dir(0, 0, -1);
	REQUIRE(panel->pointer_move(0, front + Vector3(0.5f, 0, 0), dir));
	const Vector2 inside = panel->get_pointer_position(0);
	panel->pointer_button(0, MouseButton::LEFT, true);
	// Right past the mesh's edge (it ends at x = 2): the page position goes on in the same direction, to where the mesh's UVs would
	// put it, and stays in step with the ray (1.5 m further along is as far as 1.5 m on the surface).
	REQUIRE(panel->pointer_move(0, front + Vector3(3.0f, 0, 0), dir));
	const Vector2 beyond = panel->get_pointer_position(0);
	const Vector2 per_metre = (panel->get_pointer_position(0) - inside) / 2.5f;
	CHECK(beyond.x > inside.x);
	CHECK(Math::abs(beyond.y - inside.y) < 1.0f);
	CHECK(Math::abs(per_metre.x) > 50.0f); // the mesh is 4 m for a page 800 px wide: it moved by pixels, not a hair
	const Vector2 further = [&]() {
		panel->pointer_move(0, front + Vector3(5.0f, 0, 0), dir);
		return panel->get_pointer_position(0);
	}();
	CHECK(further.x > beyond.x); // and keeps moving
	CHECK(panel->is_pointer_inside(0));
	panel->pointer_button(0, MouseButton::LEFT, false);
	CHECK_FALSE(panel->is_pointer_inside(0)); // let go off the surface: the pointer is gone
	SceneTree::get_singleton()->get_root()->remove_child(panel);
	memdelete(panel);
}

TEST_CASE("[SceneTree][HtmlUI][World] a pointer that never touched a custom mesh has nothing to carry on from") {
	HtmlView3D *panel = memnew(HtmlView3D);
	panel->set_shape(HtmlView3D::SHAPE_CUSTOM);
	Ref<PlaneMesh> plane;
	plane.instantiate();
	plane->set_orientation(PlaneMesh::FACE_Z);
	panel->set_custom_mesh(plane);
	SceneTree::get_singleton()->get_root()->add_child(panel);
	CHECK_FALSE(panel->pointer_move(0, Vector3(9, 0, 3), Vector3(0, 0, -1)));
	CHECK_FALSE(panel->is_pointer_inside(0));
	SceneTree::get_singleton()->get_root()->remove_child(panel);
	memdelete(panel);
}

TEST_CASE("[SceneTree][HtmlUI][World] a Control in a slot is scaled by paper white as the page around it is") {
	HtmlView *view = memnew(HtmlView);
	view->set_size(Size2(300, 200));
	ColorRect *rect = memnew(ColorRect);
	rect->set_name("box");
	rect->set_modulate(Color(1, 0.5f, 0.5f, 0.8f));
	view->add_child(rect);
	view->load_html_string("<body style='margin:0'><godot-slot name='box' style='display:block;width:100px;height:50px'></godot-slot></body>");
	SceneTree::get_singleton()->get_root()->add_child(view);
	view->update_now();
	CHECK(view->get_slot_brightness(rect) == 1.0f);

	view->set_paper_white(400.0f);
	view->set_hdr_test_environment(true, true, 200.0f);
	CHECK(view->get_hdr_multiplier() == doctest::Approx(2.0f));
	CHECK(view->get_slot_brightness(rect) == doctest::Approx(2.0f));
	CHECK(rect->get_modulate().is_equal_approx(Color(1, 0.5f, 0.5f, 0.8f))); // the script's own value is left alone
	view->update_now();
	CHECK(view->get_slot_brightness(rect) == doctest::Approx(2.0f)); // a new placement keeps it

	view->set_hdr_test_environment(true, false, 200.0f); // HDR output off: back to what the script set
	CHECK(view->get_slot_brightness(rect) == 1.0f);

	// A Control that is not named by a slot is not scaled.
	ColorRect *other = memnew(ColorRect);
	other->set_name("other");
	view->add_child(other);
	view->set_hdr_test_environment(true, true, 200.0f);
	view->update_now();
	CHECK(view->get_slot_brightness(rect) == doctest::Approx(2.0f));
	CHECK(view->get_slot_brightness(other) == 1.0f);
	SceneTree::get_singleton()->get_root()->remove_child(view);
	memdelete(view);
}

} // namespace TestHtmlUIWorldExtras

#endif // _3D_DISABLED
