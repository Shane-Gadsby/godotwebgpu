/**************************************************************************/
/*  test_html_ui_panel_gizmo.h                                            */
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

// Editor tooling (modules/html_ui/editor, language/): not in an export template, whose tests (dev_mode) would not link.
#ifdef TOOLS_ENABLED

#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
#include "tests/test_macros.h"

#include "modules/html_ui/editor/html_view_3d_gizmo_geometry.h"
#include "modules/html_ui/view/html_view_3d.h"

// The editor gizmo of an HtmlView3D panel (task 237), as geometry: it has to agree with where the node itself puts its surface, and a
// dragged handle has to give the size it points at.

namespace TestHtmlUIPanelGizmo {

using namespace HtmlUI::PanelGizmo;

static PanelShape quad(const Vector2 &p_size = Vector2(2, 1)) {
	PanelShape p;
	p.shape = SHAPE_QUAD;
	p.size = p_size;
	return p;
}

static PanelShape curved(float p_angle, const Vector2 &p_size = Vector2(2, 1)) {
	PanelShape p;
	p.shape = SHAPE_CURVED;
	p.size = p_size;
	p.curve_angle = p_angle;
	return p;
}

// A ray along z through (x, y), as the segment the editor hands over.
static void ray_at(const Vector3 &p_point, Vector3 &r_from, Vector3 &r_to) {
	r_from = p_point + Vector3(0, 0, 4);
	r_to = p_point - Vector3(0, 0, 4);
}

TEST_CASE("[HtmlUI][EditorTools][SceneTree] the outline sits where the node puts its surface") {
	for (const float angle : { 0.0f, 90.0f, -120.0f }) {
		HtmlView3D *node = memnew(HtmlView3D);
		node->set_size(Vector2(2, 1));
		node->set_resolution(Vector2i(800, 400));
		node->set_shape(angle == 0.0f ? HtmlView3D::SHAPE_QUAD : HtmlView3D::SHAPE_CURVED);
		node->set_curve_angle(angle);
		SceneTree::get_singleton()->get_root()->add_child(node);
		PanelShape p = angle == 0.0f ? quad() : curved(angle);
		const Vector<Vector3> lines = outline(p);
		REQUIRE(lines.size() >= 8);
		// Every corner of the page is on the outline, and the middle of the right edge is where the width handle is.
		for (const Vector2 &corner : { Vector2(0, 0), Vector2(800, 0), Vector2(800, 400), Vector2(0, 400) }) {
			const Vector3 world = node->page_to_world(corner);
			bool found = false;
			for (const Vector3 &v : lines) {
				found = found || v.is_equal_approx(world);
			}
			CHECK(found);
		}
		CHECK(handle_position(p, HANDLE_WIDTH).is_equal_approx(node->page_to_world(Vector2(800, 200))));
		CHECK(handle_position(p, HANDLE_HEIGHT).is_equal_approx(node->page_to_world(Vector2(400, 0))));
		SceneTree::get_singleton()->get_root()->remove_child(node);
		memdelete(node);
	}
}

TEST_CASE("[HtmlUI][EditorTools] a quad's handles resize it where the ray points") {
	const PanelShape p = quad();
	Vector3 from, to;
	ray_at(Vector3(1.5f, 0.1f, 0), from, to); // the width handle pulled out to x = 1.5: the panel is 3 m wide
	Vector2 size = size_from_ray(p, HANDLE_WIDTH, from, to);
	CHECK(size.x == doctest::Approx(3.0f));
	CHECK(size.y == doctest::Approx(1.0f));
	ray_at(Vector3(0.3f, 0.75f, 0), from, to);
	size = size_from_ray(p, HANDLE_HEIGHT, from, to);
	CHECK(size.y == doctest::Approx(1.5f));
	CHECK(size.x == doctest::Approx(2.0f));
	// The corner keeps the shape: pulled to twice the diagonal, both double.
	ray_at(Vector3(2.0f, 1.0f, 0), from, to);
	size = size_from_ray(p, HANDLE_CORNER, from, to);
	CHECK(size.x == doctest::Approx(4.0f).epsilon(0.001));
	CHECK(size.y == doctest::Approx(2.0f).epsilon(0.001));
	// A handle dragged through the middle or to the other side does not turn the panel inside out or make it vanish.
	ray_at(Vector3(0, 0, 0), from, to);
	CHECK(size_from_ray(p, HANDLE_WIDTH, from, to).x == doctest::Approx(MIN_SIZE));
	ray_at(Vector3(-1.5f, 0, 0), from, to);
	CHECK(size_from_ray(p, HANDLE_WIDTH, from, to).x == doctest::Approx(3.0f));
	// Snapping rounds to its steps.
	ray_at(Vector3(1.37f, 0, 0), from, to);
	CHECK(size_from_ray(p, HANDLE_WIDTH, from, to, 0.25f).x == doctest::Approx(2.75f));
	// A ray that is off to the side in z still reads the point on the handle's axis.
	from = Vector3(1.5f, 2.0f, 4);
	to = Vector3(1.5f, -2.0f, -4);
	CHECK(size_from_ray(p, HANDLE_WIDTH, from, to).x == doctest::Approx(3.0f));
}

TEST_CASE("[HtmlUI][EditorTools] a curved panel keeps its angle: the handle's chord gives the radius") {
	for (const float angle : { 60.0f, -90.0f }) {
		const PanelShape p = curved(angle);
		const Vector3 edge = handle_position(p, HANDLE_WIDTH);
		Vector3 from, to;
		ray_at(edge, from, to);
		CHECK(size_from_ray(p, HANDLE_WIDTH, from, to).x == doctest::Approx(2.0f).epsilon(0.001)); // on the handle: unchanged
		// Twice the half chord is twice the width at the same angle (radius and arc length both double).
		ray_at(Vector3(edge.x * 2.0f, 0, edge.z), from, to);
		const Vector2 wide = size_from_ray(p, HANDLE_WIDTH, from, to);
		CHECK(wide.x == doctest::Approx(4.0f).epsilon(0.001));
		const PanelShape again = curved(angle, wide);
		CHECK(handle_position(again, HANDLE_WIDTH).x == doctest::Approx(edge.x * 2.0f).epsilon(0.001));
		// The corner handle is for flat panels only.
		Vector<int> ids;
		handle_positions(p, ids);
		CHECK_FALSE(ids.has(HANDLE_CORNER));
	}
}

TEST_CASE("[HtmlUI][EditorTools] the reach handle sets how far a pointer reaches, and back to unlimited at the surface") {
	Vector3 from, to;
	ray_at(Vector3(0, 0, 2.3f), from, to);
	from = Vector3(0.5f, 1.0f, 2.3f);
	to = Vector3(-0.5f, -1.0f, 2.3f);
	CHECK(reach_from_ray(from, to) == doctest::Approx(2.3f).epsilon(0.001));
	CHECK(reach_from_ray(from, to, 0.5f) == doctest::Approx(2.5f));
	from = Vector3(0, 1, 0.01f);
	to = Vector3(0, -1, 0.01f);
	CHECK(reach_from_ray(from, to) == 0.0f);
	from = Vector3(0, 1, -3);
	to = Vector3(0, -1, -3);
	CHECK(reach_from_ray(from, to) == 0.0f); // behind the surface is no reach
	// Unlimited shows its handle at a marker distance, a set reach shows it at the reach and draws its line.
	PanelShape p = quad();
	CHECK(handle_position(p, HANDLE_REACH).z == doctest::Approx(UNLIMITED_REACH_MARKER));
	CHECK(reach_lines(p).is_empty());
	p.max_pointer_distance = 3.5f;
	CHECK(handle_position(p, HANDLE_REACH).z == doctest::Approx(3.5f));
	CHECK_FALSE(reach_lines(p).is_empty());
}

TEST_CASE("[HtmlUI][EditorTools] a double sided panel draws an arrow on each side, a custom mesh only the reach handle") {
	PanelShape p = quad();
	CHECK(front_arrows(p).size() == 10);
	p.double_sided = true;
	CHECK(front_arrows(p).size() == 20);
	PanelShape custom;
	custom.shape = SHAPE_CUSTOM;
	custom.custom_bounds = AABB(Vector3(-2, -1, 0), Vector3(4, 2, 0.5f));
	Vector<int> ids;
	handle_positions(custom, ids);
	REQUIRE(ids.size() == 1);
	CHECK(ids[0] == HANDLE_REACH);
	CHECK(outline(custom).size() == 24); // the mesh's box
}

} // namespace TestHtmlUIPanelGizmo

#endif // TOOLS_ENABLED
