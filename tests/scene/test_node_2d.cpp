/**************************************************************************/
/*  test_node_2d.cpp                                                      */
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

#include "tests/test_macros.h"

TEST_FORCE_LINK(test_node_2d)

#include "scene/2d/line_2d.h"
#include "scene/2d/node_2d.h"
#include "scene/2d/polygon_2d.h"
#include "scene/2d/sprite_2d.h"
#include "scene/gui/box_container.h"
#include "scene/gui/control.h"
#include "scene/main/scene_tree.h"
#include "scene/main/viewport.h"
#include "scene/main/window.h"
#include "scene/resources/packed_scene.h"
#include "scene/resources/placeholder_textures.h"

namespace TestNode2D {

TEST_CASE("[SceneTree][Node2D]") {
	SUBCASE("[Node2D][Global Transform] Global Transform should be accessible while not in SceneTree.") { // GH-79453
		Node2D *test_node = memnew(Node2D);
		test_node->set_name("node");
		Node2D *test_child = memnew(Node2D);
		test_child->set_name("child");
		test_node->add_child(test_child);

		test_node->set_global_position(Point2(1, 1));
		CHECK_EQ(test_node->get_global_position(), Point2(1, 1));
		CHECK_EQ(test_child->get_global_position(), Point2(1, 1));
		test_node->set_global_position(Point2(2, 2));
		CHECK_EQ(test_node->get_global_position(), Point2(2, 2));
		test_node->set_global_transform(Transform2D(0, Point2(3, 3)));
		CHECK_EQ(test_node->get_global_position(), Point2(3, 3));

		memdelete(test_child);
		memdelete(test_node);
	}

	SUBCASE("[Node2D][Global Transform] Global Transform should be correct after inserting node from detached tree into SceneTree.") { // GH-86841
		Node2D *main = memnew(Node2D);
		Node2D *outer = memnew(Node2D);
		Node2D *inner = memnew(Node2D);
		SceneTree::get_singleton()->get_root()->add_child(main);

		main->set_position(Point2(100, 100));
		outer->set_position(Point2(10, 0));
		inner->set_position(Point2(0, 10));

		outer->add_child(inner);
		// `inner` is still detached.
		CHECK_EQ(inner->get_global_position(), Point2(10, 10));

		main->add_child(outer);
		// `inner` is in scene tree.
		CHECK_EQ(inner->get_global_position(), Point2(110, 110));

		main->remove_child(outer);
		// `inner` is detached again.
		CHECK_EQ(inner->get_global_position(), Point2(10, 10));

		memdelete(inner);
		memdelete(outer);
		memdelete(main);
	}
}

TEST_CASE("[SceneTree][Node2D] Utility methods") {
	Node2D *test_node1 = memnew(Node2D);
	Node2D *test_node2 = memnew(Node2D);
	Node2D *test_node3 = memnew(Node2D);
	Node2D *test_sibling = memnew(Node2D);
	SceneTree::get_singleton()->get_root()->add_child(test_node1);

	test_node1->set_position(Point2(100, 100));
	test_node1->set_rotation(Math::deg_to_rad(30.0));
	test_node1->set_scale(Size2(1, 1));
	test_node1->add_child(test_node2);

	test_node2->set_position(Point2(10, 0));
	test_node2->set_rotation(Math::deg_to_rad(60.0));
	test_node2->set_scale(Size2(1, 1));
	test_node2->add_child(test_node3);
	test_node2->add_child(test_sibling);

	test_node3->set_position(Point2(0, 10));
	test_node3->set_rotation(Math::deg_to_rad(0.0));
	test_node3->set_scale(Size2(2, 2));

	test_sibling->set_position(Point2(5, 10));
	test_sibling->set_rotation(Math::deg_to_rad(90.0));
	test_sibling->set_scale(Size2(2, 1));

	SUBCASE("[Node2D] look_at") {
		test_node3->look_at(Vector2(1, 1));

		CHECK(test_node3->get_global_position().is_equal_approx(Point2(98.66026, 105)));
		CHECK(Math::is_equal_approx(test_node3->get_global_rotation(), real_t(-2.32477)));
		CHECK(test_node3->get_global_scale().is_equal_approx(Vector2(2, 2)));

		CHECK(test_node3->get_position().is_equal_approx(Vector2(0, 10)));
		CHECK(Math::is_equal_approx(test_node3->get_rotation(), real_t(2.38762)));
		CHECK(test_node3->get_scale().is_equal_approx(Vector2(2, 2)));

		test_node3->look_at(Vector2(0, 10));

		CHECK(test_node3->get_global_position().is_equal_approx(Vector2(98.66026, 105)));
		CHECK(Math::is_equal_approx(test_node3->get_global_rotation(), real_t(-2.37509)));
		CHECK(test_node3->get_global_scale().is_equal_approx(Vector2(2, 2)));

		CHECK(test_node3->get_position().is_equal_approx(Vector2(0, 10)));
		CHECK(Math::is_equal_approx(test_node3->get_rotation(), real_t(2.3373)));
		CHECK(test_node3->get_scale().is_equal_approx(Vector2(2, 2)));

		// Don't do anything if look_at own position.
		test_node3->look_at(test_node3->get_global_position());

		CHECK(test_node3->get_global_position().is_equal_approx(Vector2(98.66026, 105)));
		CHECK(Math::is_equal_approx(test_node3->get_global_rotation(), real_t(-2.37509)));
		CHECK(test_node3->get_global_scale().is_equal_approx(Vector2(2, 2)));

		CHECK(test_node3->get_position().is_equal_approx(Vector2(0, 10)));
		CHECK(Math::is_equal_approx(test_node3->get_rotation(), real_t(2.3373)));
		CHECK(test_node3->get_scale().is_equal_approx(Vector2(2, 2)));

		// Revert any rotation caused by look_at, must run after look_at tests
		test_node3->set_rotation(Math::deg_to_rad(0.0));
	}

	SUBCASE("[Node2D] get_angle_to") {
		CHECK(Math::is_equal_approx(test_node3->get_angle_to(Vector2(1, 1)), real_t(2.38762)));
		CHECK(Math::is_equal_approx(test_node3->get_angle_to(Vector2(0, 10)), real_t(2.3373)));
		CHECK(Math::is_equal_approx(test_node3->get_angle_to(Vector2(2, -5)), real_t(2.42065)));
		CHECK(Math::is_equal_approx(test_node3->get_angle_to(Vector2(-2, 5)), real_t(2.3529)));

		// Return 0 when get_angle_to own position.
		CHECK(Math::is_equal_approx(test_node3->get_angle_to(test_node3->get_global_position()), real_t(0)));
	}

	SUBCASE("[Node2D] to_local") {
		Point2 node3_local = test_node3->to_local(Point2(1, 2));
		CHECK(node3_local.is_equal_approx(Point2(-51.5, 48.83013)));

		node3_local = test_node3->to_local(Point2(-2, 1));
		CHECK(node3_local.is_equal_approx(Point2(-52, 50.33013)));

		node3_local = test_node3->to_local(Point2(0, 0));
		CHECK(node3_local.is_equal_approx(Point2(-52.5, 49.33013)));

		node3_local = test_node3->to_local(test_node3->get_global_position());
		CHECK(node3_local.is_equal_approx(Point2(0, 0)));
	}

	SUBCASE("[Node2D] to_global") {
		Point2 node3_global = test_node3->to_global(Point2(1, 2));
		CHECK(node3_global.is_equal_approx(Point2(94.66026, 107)));

		node3_global = test_node3->to_global(Point2(-2, 1));
		CHECK(node3_global.is_equal_approx(Point2(96.66026, 101)));

		node3_global = test_node3->to_global(Point2(0, 0));
		CHECK(node3_global.is_equal_approx(test_node3->get_global_position()));
	}

	SUBCASE("[Node2D] get_relative_transform_to_parent") {
		Transform2D relative_xform = test_node3->get_relative_transform_to_parent(test_node3);
		CHECK(relative_xform.is_equal_approx(Transform2D()));

		relative_xform = test_node3->get_relative_transform_to_parent(test_node2);
		CHECK(relative_xform.get_origin().is_equal_approx(Vector2(0, 10)));
		CHECK(Math::is_equal_approx(relative_xform.get_rotation(), real_t(0)));
		CHECK(relative_xform.get_scale().is_equal_approx(Vector2(2, 2)));

		relative_xform = test_node3->get_relative_transform_to_parent(test_node1);
		CHECK(relative_xform.get_origin().is_equal_approx(Vector2(1.339746, 5)));
		CHECK(Math::is_equal_approx(relative_xform.get_rotation(), real_t(1.0472)));
		CHECK(relative_xform.get_scale().is_equal_approx(Vector2(2, 2)));

		ERR_PRINT_OFF;
		// In case of a sibling all transforms until the root are accumulated.
		Transform2D xform = test_node3->get_relative_transform_to_parent(test_sibling);
		Transform2D return_xform = test_node1->get_global_transform().inverse() * test_node3->get_global_transform();
		CHECK(xform.is_equal_approx(return_xform));
		ERR_PRINT_ON;
	}

	memdelete(test_sibling);
	memdelete(test_node3);
	memdelete(test_node2);
	memdelete(test_node1);
}

TEST_CASE("[SceneTree][Node2D] Layout size") {
	SUBCASE("A node without content has a box, which the scale applies to") {
		Node2D *node = memnew(Node2D);
		CHECK(node->get_layout_size() == Size2());
		CHECK(node->get_anchorable_rect() == Rect2());

		node->set_layout_width(100);
		node->set_layout_height(50);
		CHECK(node->get_layout_size() == Size2(100, 50));
		CHECK(node->get_scale() == Size2(1, 1));
		CHECK(node->get_layout_rect() == Rect2(0, 0, 100, 50));
		CHECK(node->get_anchorable_rect() == Rect2(0, 0, 100, 50));

		node->set_layout_origin(Vector2(0.5, 1));
		CHECK(node->get_layout_rect() == Rect2(-50, -50, 100, 50));

		node->set_scale(Size2(-2, 0.5));
		CHECK(node->get_layout_size().is_equal_approx(Size2(200, 25)));
		node->set_layout_size(Size2(40, 40));
		CHECK(node->get_layout_size().is_equal_approx(Size2(40, 40)));
		CHECK(node->get_layout_box_size().is_equal_approx(Size2(20, 80)));
		CHECK(node->get_scale().is_equal_approx(Size2(-2, 0.5)));

		ERR_PRINT_OFF;
		node->set_layout_width(-1);
		ERR_PRINT_ON;
		CHECK(node->get_layout_width() == doctest::Approx(40));
		memdelete(node);
	}

	SUBCASE("A sprite's size is its texture's, and setting it changes the scale") {
		Sprite2D *sprite = memnew(Sprite2D);
		ERR_PRINT_OFF;
		sprite->set_layout_width(10); // Nothing to scale yet.
		ERR_PRINT_ON;
		CHECK(sprite->get_scale() == Size2(1, 1));

		Ref<PlaceholderTexture2D> texture;
		texture.instantiate();
		texture->set_size(Size2(64, 32));
		sprite->set_texture(texture);
		CHECK(sprite->get_layout_size() == Size2(64, 32));

		sprite->set_scale(Size2(1, -1));
		sprite->set_layout_size(Size2(128, 16));
		CHECK(sprite->get_scale().is_equal_approx(Size2(2, -0.5)));
		CHECK(sprite->get_layout_size().is_equal_approx(Size2(128, 16)));
		CHECK(sprite->property_get_revert("layout_width") == Variant(64.0));
		memdelete(sprite);
	}

	SUBCASE("Polygons and lines measure their points") {
		Polygon2D *polygon = memnew(Polygon2D);
		polygon->set_polygon({ Vector2(10, 10), Vector2(30, 10), Vector2(30, 50) });
		polygon->set_offset(Vector2(5, 0));
		CHECK(polygon->get_layout_rect() == Rect2(15, 10, 20, 40));
		memdelete(polygon);

		Line2D *line = memnew(Line2D);
		line->set_points({ Vector2(0, 0), Vector2(100, 0) });
		line->set_width(10);
		CHECK(line->get_layout_rect() == Rect2(-5, -5, 110, 10));
		CHECK(line->get_width() == doctest::Approx(10));
		memdelete(line);
	}

	SUBCASE("The box is saved with the scene, a sprite's size only as its scale") {
		Node2D *root = memnew(Node2D);
		root->set_scale(Size2(2, 2));
		root->set_layout_size(Size2(300, 200));
		root->set_layout_origin(Vector2(0.5, 0.5));
		Ref<PackedScene> scene;
		scene.instantiate();
		REQUIRE(scene->pack(root) == OK);
		Node2D *copy = Object::cast_to<Node2D>(scene->instantiate());
		REQUIRE(copy);
		CHECK(copy->get_layout_rect() == root->get_layout_rect());
		CHECK(copy->get_layout_size().is_equal_approx(Size2(300, 200)));
		memdelete(copy);
		memdelete(root);

		Sprite2D *sprite = memnew(Sprite2D);
		List<PropertyInfo> properties;
		sprite->get_property_list(&properties);
		int checked = 0;
		for (const PropertyInfo &property : properties) {
			// The layout mode is saved, but only when it is not the default.
			if (property.name.begins_with("layout_") && property.name != "layout_mode") {
				CHECK_FALSE_MESSAGE((property.usage & PROPERTY_USAGE_STORAGE), property.name);
				checked++;
			}
		}
		// Size, origin and box (5), the anchors preset (1), anchors, offsets and the aspect hidden without anchors (11).
		CHECK(checked == 17);
		memdelete(sprite);
	}
}

TEST_CASE("[SceneTree][Node2D] Alignment") {
	Control *panel = memnew(Control);
	SceneTree::get_singleton()->get_root()->add_child(panel);
	panel->set_position(Point2(1000, 1000));
	panel->set_size(Size2(400, 300));

	Node2D *node = memnew(Node2D);
	panel->add_child(node);
	node->set_layout_size(Size2(100, 50));
	node->set_position(Point2(7, 9));

	SUBCASE("All edges, inside a Control") {
		node->align_in_parent(Node2D::LAYOUT_ALIGN_BEGIN, Node2D::LAYOUT_ALIGN_BEGIN);
		CHECK(node->get_position().is_equal_approx(Point2(0, 0)));
		node->align_in_parent(Node2D::LAYOUT_ALIGN_CENTER, Node2D::LAYOUT_ALIGN_CENTER, Vector2(20, 20));
		CHECK(node->get_position().is_equal_approx(Point2(150, 125)));
		node->align_in_parent(Node2D::LAYOUT_ALIGN_END, Node2D::LAYOUT_ALIGN_END, Vector2(10, 20));
		CHECK(node->get_position().is_equal_approx(Point2(290, 230)));
		CHECK(node->get_layout_size() == Size2(100, 50));
	}

	SUBCASE("One axis keeps the other") {
		node->align_in_parent(Node2D::LAYOUT_ALIGN_END, Node2D::LAYOUT_ALIGN_KEEP);
		CHECK(node->get_position().is_equal_approx(Point2(300, 9)));
		node->align_in_parent(Node2D::LAYOUT_ALIGN_KEEP, Node2D::LAYOUT_ALIGN_END);
		CHECK(node->get_position().is_equal_approx(Point2(300, 250)));
	}

	SUBCASE("The origin, rotation and flips are taken into account") {
		node->set_layout_origin(Vector2(0.5, 0.5));
		node->align_in_parent(Node2D::LAYOUT_ALIGN_BEGIN, Node2D::LAYOUT_ALIGN_BEGIN);
		CHECK(node->get_position().is_equal_approx(Point2(50, 25)));
		node->set_rotation(Math::PI / 2);
		node->align_in_parent(Node2D::LAYOUT_ALIGN_BEGIN, Node2D::LAYOUT_ALIGN_BEGIN);
		CHECK(node->get_position().is_equal_approx(Point2(25, 50)));
		node->set_rotation(0);
		node->set_layout_origin(Vector2());
		node->set_scale(Size2(1, -1));
		node->align_in_parent(Node2D::LAYOUT_ALIGN_BEGIN, Node2D::LAYOUT_ALIGN_BEGIN);
		CHECK(node->get_position().is_equal_approx(Point2(0, 50)));
	}

	SUBCASE("Ancestors without a size are skipped, whatever their transform") {
		Node2D *pivot = memnew(Node2D);
		panel->add_child(pivot);
		pivot->set_position(Point2(30, 40));
		pivot->set_rotation(Math::PI / 2);
		pivot->set_scale(Size2(2, 2));
		node->reparent(pivot, false);
		node->align_in_parent(Node2D::LAYOUT_ALIGN_CENTER, Node2D::LAYOUT_ALIGN_END);
		// 50 x 100 as the panel sees it, because of the rotation, and twice that because of the scale.
		const Rect2 bounds = (pivot->get_transform() * node->get_transform()).xform(node->get_layout_rect());
		CHECK(bounds.is_equal_approx(Rect2(150, 100, 100, 200)));
	}

	SUBCASE("A Node2D with a box is aligned to") {
		Node2D *child = memnew(Node2D);
		node->add_child(child);
		child->align_in_parent(Node2D::LAYOUT_ALIGN_END, Node2D::LAYOUT_ALIGN_CENTER);
		CHECK(child->get_position().is_equal_approx(Point2(100, 25)));
	}

	SUBCASE("The viewport is used when no ancestor has a size") {
		Node2D *parent = memnew(Node2D);
		SceneTree::get_singleton()->get_root()->add_child(parent);
		parent->set_position(Point2(11, 13));
		node->reparent(parent, false);
		node->align_in_parent(Node2D::LAYOUT_ALIGN_END, Node2D::LAYOUT_ALIGN_END);
		const Size2 viewport_size = node->get_viewport()->get_visible_rect().size;
		CHECK(node->get_global_position().is_equal_approx(viewport_size - Size2(100, 50)));
		memdelete(parent);
		node = nullptr;
	}

	memdelete(panel);
}

TEST_CASE("[SceneTree][Node2D] Controls inside a Node2D") {
	Node2D *box = memnew(Node2D);
	SceneTree::get_singleton()->get_root()->add_child(box);
	box->set_position(Point2(500, 500));
	box->set_layout_size(Size2(200, 100));

	Control *control = memnew(Control);
	box->add_child(control);

	SUBCASE("Anchors stretch over the box and follow its size and origin") {
		control->set_anchors_and_offsets_preset(Control::PRESET_FULL_RECT);
		CHECK(control->get_rect().is_equal_approx(Rect2(0, 0, 200, 100)));
		box->set_layout_size(Size2(300, 120));
		CHECK(control->get_rect().is_equal_approx(Rect2(0, 0, 300, 120)));
		box->set_layout_origin(Vector2(0.5, 0.5));
		CHECK(control->get_rect().is_equal_approx(Rect2(-150, -60, 300, 120)));
	}

	SUBCASE("Presets, offsets and grow directions work as under a Control") {
		control->set_size(Size2(40, 20));
		control->set_anchors_and_offsets_preset(Control::PRESET_BOTTOM_RIGHT, Control::PRESET_MODE_KEEP_SIZE, 10);
		CHECK(control->get_rect().is_equal_approx(Rect2(150, 70, 40, 20)));
		control->set_anchors_and_offsets_preset(Control::PRESET_CENTER, Control::PRESET_MODE_KEEP_SIZE);
		CHECK(control->get_rect().is_equal_approx(Rect2(80, 40, 40, 20)));
		box->set_layout_size(Size2(400, 100));
		CHECK(control->get_rect().is_equal_approx(Rect2(180, 40, 40, 20)));
	}

	SUBCASE("A node's content is anchored to, and followed when it changes") {
		Polygon2D *polygon = memnew(Polygon2D);
		box->add_child(polygon);
		polygon->set_polygon({ Vector2(10, 10), Vector2(110, 10), Vector2(110, 60) });
		Control *label = memnew(Control);
		polygon->add_child(label);
		label->set_anchors_and_offsets_preset(Control::PRESET_FULL_RECT);
		CHECK(label->get_rect().is_equal_approx(Rect2(10, 10, 100, 50)));
		polygon->set_polygon({ Vector2(0, 0), Vector2(60, 0), Vector2(60, 30) });
		CHECK(label->get_rect().is_equal_approx(Rect2(0, 0, 60, 30)));

		Line2D *line = memnew(Line2D);
		box->add_child(line);
		Control *tag = memnew(Control);
		line->add_child(tag);
		tag->set_anchors_and_offsets_preset(Control::PRESET_FULL_RECT);
		line->set_points({ Vector2(0, 0), Vector2(100, 0) });
		line->set_width(10);
		CHECK(tag->get_rect().is_equal_approx(Rect2(-5, -5, 110, 10)));
	}

	SUBCASE("align_in_parent() lines a Control up inside a Node2D and keeps its anchors") {
		control->set_size(Size2(40, 20));
		control->align_in_parent(Control::LAYOUT_ALIGN_END, Control::LAYOUT_ALIGN_END, Vector2(5, 5));
		CHECK(control->get_position().is_equal_approx(Point2(155, 75)));
		control->align_in_parent(Control::LAYOUT_ALIGN_CENTER, Control::LAYOUT_ALIGN_KEEP);
		CHECK(control->get_position().is_equal_approx(Point2(80, 75)));
		CHECK(control->get_anchor(SIDE_LEFT) == 0);

		// Scaled and rotated Controls align by their visible edges.
		control->set_rotation(Math::PI / 2);
		control->align_in_parent(Control::LAYOUT_ALIGN_BEGIN, Control::LAYOUT_ALIGN_BEGIN);
		const Rect2 bounds = control->get_transform().xform(Rect2(Point2(), control->get_size()));
		CHECK(bounds.position.is_equal_approx(Point2()));
	}

	SUBCASE("A Control in a Container is not aligned") {
		HBoxContainer *container = memnew(HBoxContainer);
		box->add_child(container);
		control->reparent(container, false);
		const Point2 position = control->get_position();
		ERR_PRINT_OFF;
		control->align_in_parent(Control::LAYOUT_ALIGN_END, Control::LAYOUT_ALIGN_END);
		ERR_PRINT_ON;
		CHECK(control->get_position() == position);
	}

	memdelete(box);
}

TEST_CASE("[SceneTree][Node2D] Anchors") {
	Control *panel = memnew(Control);
	SceneTree::get_singleton()->get_root()->add_child(panel);
	panel->set_position(Point2(1000, 1000));
	panel->set_size(Size2(400, 300));

	Node2D *node = memnew(Node2D);
	panel->add_child(node);
	node->set_layout_size(Size2(100, 50));
	node->set_position(Point2(7, 9));

	SUBCASE("Full Rect fills the parent and follows its size") {
		node->set_layout_anchors_and_offsets_preset(Control::PRESET_FULL_RECT);
		CHECK(node->get_layout_mode() == Node2D::LAYOUT_MODE_ANCHORS);
		CHECK(node->get_position().is_equal_approx(Point2()));
		CHECK(node->get_layout_size().is_equal_approx(Size2(400, 300)));
		panel->set_size(Size2(640, 360));
		CHECK(node->get_layout_size().is_equal_approx(Size2(640, 360)));
		CHECK(node->get_position().is_equal_approx(Point2()));
		CHECK(node->get("layout_anchors_preset") == Variant(Control::PRESET_FULL_RECT));
	}

	SUBCASE("A margin, and the origin is kept where it is in the box") {
		node->set_layout_origin(Vector2(0.5, 0.5));
		node->set_layout_anchors_and_offsets_preset(Control::PRESET_FULL_RECT, 20);
		CHECK(node->get_layout_size().is_equal_approx(Size2(360, 260)));
		CHECK(node->get_position().is_equal_approx(Point2(200, 150)));
		panel->set_size(Size2(200, 100));
		CHECK(node->get_layout_size().is_equal_approx(Size2(160, 60)));
		CHECK(node->get_position().is_equal_approx(Point2(100, 50)));
	}

	SUBCASE("Corner and center presets keep the size and follow") {
		node->set_layout_anchors_and_offsets_preset(Control::PRESET_BOTTOM_RIGHT, 10);
		CHECK(node->get_position().is_equal_approx(Point2(290, 240)));
		panel->set_size(Size2(500, 400));
		CHECK(node->get_position().is_equal_approx(Point2(390, 340)));
		CHECK(node->get_layout_size().is_equal_approx(Size2(100, 50)));

		node->set_layout_anchors_and_offsets_preset(Control::PRESET_CENTER);
		CHECK(node->get_position().is_equal_approx(Point2(200, 175)));
		panel->set_size(Size2(300, 300));
		CHECK(node->get_position().is_equal_approx(Point2(100, 125)));

		node->set_layout_anchors_and_offsets_preset(Control::PRESET_TOP_WIDE, 5);
		CHECK(node->get_position().is_equal_approx(Point2(5, 5)));
		CHECK(node->get_layout_size().is_equal_approx(Size2(290, 50)));
	}

	SUBCASE("Moving or resizing an anchored node changes its offsets, not its anchors") {
		node->set_layout_anchors_and_offsets_preset(Control::PRESET_BOTTOM_RIGHT);
		node->set_position(node->get_position() - Vector2(5, 0));
		node->set_layout_width(120);
		CHECK(node->get_layout_anchor(SIDE_LEFT) == 1);
		CHECK(node->get_layout_offset(SIDE_LEFT) == doctest::Approx(-105));
		CHECK(node->get_layout_offset(SIDE_RIGHT) == doctest::Approx(15));
		panel->set_size(Size2(500, 300));
		CHECK(node->get_position().is_equal_approx(Point2(395, 250)));
	}

	SUBCASE("Switching the mode keeps the node in place, and Position stops following") {
		node->set_layout_mode(Node2D::LAYOUT_MODE_ANCHORS);
		CHECK(node->get_position().is_equal_approx(Point2(7, 9)));
		node->set_layout_anchor(SIDE_RIGHT, 1);
		node->set_layout_anchor(SIDE_BOTTOM, 1);
		CHECK(node->get_position().is_equal_approx(Point2(7, 9)));
		panel->set_size(Size2(500, 400));
		CHECK(node->get_layout_size().is_equal_approx(Size2(200, 150)));
		node->set_layout_mode(Node2D::LAYOUT_MODE_POSITION);
		panel->set_size(Size2(400, 300));
		CHECK(node->get_layout_size().is_equal_approx(Size2(200, 150)));
		CHECK(node->get_position().is_equal_approx(Point2(7, 9)));
	}

	SUBCASE("A sprite is scaled to fill, and keeps filling when its texture changes") {
		Sprite2D *sprite = memnew(Sprite2D);
		panel->add_child(sprite);
		Ref<PlaceholderTexture2D> texture;
		texture.instantiate();
		texture->set_size(Size2(100, 50));
		sprite->set_texture(texture);
		sprite->set_layout_anchors_and_offsets_preset(Control::PRESET_FULL_RECT);
		CHECK(sprite->get_scale().is_equal_approx(Size2(4, 6)));
		CHECK(sprite->get_position().is_equal_approx(Point2(200, 150)));
		panel->set_size(Size2(200, 100));
		CHECK(sprite->get_scale().is_equal_approx(Size2(2, 2)));
		CHECK(sprite->get_position().is_equal_approx(Point2(100, 50)));

		Ref<PlaceholderTexture2D> wide;
		wide.instantiate();
		wide->set_size(Size2(400, 50));
		sprite->set_texture(wide);
		CHECK(sprite->get_scale().is_equal_approx(Size2(0.5, 2)));
	}

	SUBCASE("Nested anchored boxes follow each other") {
		node->set_layout_anchors_and_offsets_preset(Control::PRESET_RIGHT_WIDE);
		Node2D *child = memnew(Node2D);
		node->add_child(child);
		child->set_layout_size(Size2(10, 10));
		child->set_layout_anchors_and_offsets_preset(Control::PRESET_CENTER_BOTTOM, 4);
		CHECK(child->get_position().is_equal_approx(Point2(45, 286)));
		panel->set_size(Size2(400, 500));
		CHECK(child->get_position().is_equal_approx(Point2(45, 486)));
	}

	SUBCASE("Presets set before the node is in the tree apply when it enters") {
		Node2D *late = memnew(Node2D);
		late->set_layout_size(Size2(40, 40));
		late->set_layout_anchors_and_offsets_preset(Control::PRESET_BOTTOM_LEFT, 8);
		panel->add_child(late);
		CHECK(late->get_position().is_equal_approx(Point2(8, 252)));
	}

	SUBCASE("Anchors and offsets are saved, and applied when the scene enters the tree") {
		node->set_layout_anchors_and_offsets_preset(Control::PRESET_FULL_RECT, 10);
		Ref<PackedScene> scene;
		scene.instantiate();
		REQUIRE(scene->pack(node) == OK);
		Node2D *copy = Object::cast_to<Node2D>(scene->instantiate());
		REQUIRE(copy);
		CHECK(copy->get_layout_mode() == Node2D::LAYOUT_MODE_ANCHORS);
		panel->set_size(Size2(300, 200));
		panel->add_child(copy);
		CHECK(copy->get_position().is_equal_approx(Point2(10, 10)));
		CHECK(copy->get_layout_size().is_equal_approx(Size2(280, 180)));
	}

#ifdef DEBUG_ENABLED
	SUBCASE("The editor's state restores the mode, anchors and offsets exactly") {
		const Dictionary state = node->_edit_get_state();
		node->set_layout_anchors_and_offsets_preset(Control::PRESET_FULL_RECT);
		node->_edit_set_state(state);
		CHECK(node->get_layout_mode() == Node2D::LAYOUT_MODE_POSITION);
		CHECK(node->get_position().is_equal_approx(Point2(7, 9)));
		CHECK(node->get_layout_size().is_equal_approx(Size2(100, 50)));
		panel->set_size(Size2(800, 800));
		CHECK(node->get_layout_size().is_equal_approx(Size2(100, 50)));
	}
#endif

	memdelete(panel);
}

TEST_CASE("[SceneTree][Node2D] Anchors to the viewport") {
	SubViewport *viewport = memnew(SubViewport);
	SceneTree::get_singleton()->get_root()->add_child(viewport);
	viewport->set_size(Size2i(400, 300));

	Node2D *pivot = memnew(Node2D);
	viewport->add_child(pivot);

	Sprite2D *background = memnew(Sprite2D);
	pivot->add_child(background);
	Ref<PlaceholderTexture2D> texture;
	texture.instantiate();
	texture->set_size(Size2(64, 64));
	background->set_texture(texture);
	background->set_centered(false);
	background->set_layout_anchors_and_offsets_preset(Control::PRESET_FULL_RECT);

	SUBCASE("Full Rect covers the viewport and follows its size") {
		CHECK(background->get_global_position().is_equal_approx(Point2()));
		CHECK(background->get_layout_size().is_equal_approx(Size2(400, 300)));
		viewport->set_size(Size2i(1280, 720));
		CHECK(background->get_layout_size().is_equal_approx(Size2(1280, 720)));
	}

	SUBCASE("An ancestor without a size that moves is followed") {
		pivot->set_position(Point2(50, 20));
		SceneTree::get_singleton()->flush_transform_notifications();
		CHECK(background->get_global_position().is_equal_approx(Point2()));
		CHECK(background->get_position().is_equal_approx(Point2(-50, -20)));
	}

	SUBCASE("Fit keeps the texture's ratio with a uniform scale, centered, and follows") {
		background->set_layout_aspect(CanvasItem::LAYOUT_ASPECT_FIT);
		CHECK(background->get_layout_size().is_equal_approx(Size2(300, 300)));
		CHECK(background->get_global_position().is_equal_approx(Point2(50, 0)));
		CHECK(background->get_scale().is_equal_approx(Vector2(300, 300) / 64));
		viewport->set_size(Size2i(1280, 720));
		CHECK(background->get_layout_size().is_equal_approx(Size2(720, 720)));
		CHECK(background->get_global_position().is_equal_approx(Point2(280, 0)));
		// The offsets still describe the whole viewport: Stretch fills it again.
		background->set_layout_aspect(CanvasItem::LAYOUT_ASPECT_STRETCH);
		CHECK(background->get_layout_size().is_equal_approx(Size2(1280, 720)));
		CHECK(background->get_global_position().is_equal_approx(Point2()));
	}

	SUBCASE("Cover, the width or the height in control, and the alignment") {
		background->set_layout_aspect(CanvasItem::LAYOUT_ASPECT_COVER);
		CHECK(background->get_layout_size().is_equal_approx(Size2(400, 400)));
		CHECK(background->get_global_position().is_equal_approx(Point2(0, -50)));
		background->set_layout_aspect(CanvasItem::LAYOUT_ASPECT_HEIGHT_CONTROLS_WIDTH);
		CHECK(background->get_layout_size().is_equal_approx(Size2(300, 300)));
		background->set_layout_aspect(CanvasItem::LAYOUT_ASPECT_WIDTH_CONTROLS_HEIGHT);
		CHECK(background->get_layout_size().is_equal_approx(Size2(400, 400)));
		background->set_layout_aspect(CanvasItem::LAYOUT_ASPECT_FIT);
		background->set_layout_aspect_alignment(Vector2(1, 0));
		CHECK(background->get_global_position().is_equal_approx(Point2(100, 0)));
		background->set_layout_aspect_alignment(Vector2(0, 0));
		CHECK(background->get_global_position().is_equal_approx(Point2(0, 0)));
	}

	SUBCASE("A ratio that is set wins, and the texture's ratio follows the texture") {
		background->set_layout_aspect(CanvasItem::LAYOUT_ASPECT_FIT);
		Ref<PlaceholderTexture2D> wide;
		wide.instantiate();
		wide->set_size(Size2(128, 64));
		background->set_texture(wide);
		CHECK(background->get_layout_size().is_equal_approx(Size2(400, 200)));
		CHECK(background->get_global_position().is_equal_approx(Point2(0, 50)));
		background->set_layout_aspect_ratio(1.0);
		CHECK(background->get_layout_size().is_equal_approx(Size2(300, 300)));
	}

	SUBCASE("A box keeps its own ratio") {
		Node2D *box = memnew(Node2D);
		pivot->add_child(box);
		box->set_layout_box_size(Size2(100, 50));
		box->set_layout_aspect(CanvasItem::LAYOUT_ASPECT_FIT);
		box->set_layout_anchors_and_offsets_preset(Control::PRESET_FULL_RECT);
		CHECK(box->get_layout_size().is_equal_approx(Size2(400, 200)));
		CHECK(box->get_global_position().is_equal_approx(Point2(0, 50)));
		viewport->set_size(Size2i(400, 100));
		CHECK(box->get_layout_size().is_equal_approx(Size2(200, 100)));
		CHECK(box->get_global_position().is_equal_approx(Point2(100, 0)));
	}

	memdelete(viewport);
}

} // namespace TestNode2D
