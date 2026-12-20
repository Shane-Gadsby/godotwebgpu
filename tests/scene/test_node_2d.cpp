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

#include "core/config/project_settings.h"
#include "core/input/input_map.h"
#include "core/object/callable_mp.h"
#include "scene/2d/animated_sprite_2d.h"
#include "scene/2d/drop_zone_2d.h"
#include "scene/2d/line_2d.h"
#include "scene/2d/node_2d.h"
#include "scene/2d/polygon_2d.h"
#include "scene/2d/sprite_2d.h"
#include "scene/gui/box_container.h"
#include "scene/gui/control.h"
#include "scene/gui/label.h"
#include "scene/gui/popup.h"
#include "scene/main/canvas_layer.h"
#include "scene/main/scene_tree.h"
#include "scene/main/viewport.h"
#include "scene/main/window.h"
#include "scene/resources/2d/circle_shape_2d.h"
#include "scene/resources/atlas_texture.h"
#include "scene/resources/image_texture.h"
#include "scene/resources/packed_scene.h"
#include "scene/resources/placeholder_textures.h"
#include "tests/display_server_mock.h"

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
		// Size, origin and box (5), fitting the children (2), the anchors preset (1), anchors, offsets and the aspect hidden
		// without anchors (11).
		CHECK(checked == 19);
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

// A texture whose pixels can be missing, as on the web until a readback arrives.
class LateTexture2D : public Texture2D {
	GDCLASS(LateTexture2D, Texture2D);

public:
	Ref<Image> image;

	virtual int get_width() const override { return 20; }
	virtual int get_height() const override { return 10; }
	virtual RID get_rid() const override { return RID(); }
	virtual bool has_alpha() const override { return true; }
	virtual Ref<Image> get_image() const override { return image; }
	virtual void draw_rect_region(RID p_canvas_item, const Rect2 &p_rect, const Rect2 &p_src_rect, const Color &p_modulate = Color(1, 1, 1), bool p_transpose = false, bool p_clip_uv = true) const override {}
};

TEST_CASE("[SceneTree][Node2D] Size from the children (layout_fit_children)") {
	Window *root = SceneTree::get_singleton()->get_root();
	Node2D *group = memnew(Node2D);
	group->set_position(Vector2(100, 100));
	root->add_child(group);

	Node2D *a = memnew(Node2D);
	a->set_position(Vector2(10, 20));
	a->set_layout_box_size(Size2(30, 40));
	group->add_child(a);
	Sprite2D *b = memnew(Sprite2D);
	Ref<PlaceholderTexture2D> texture;
	texture.instantiate();
	texture->set_size(Size2(20, 20));
	b->set_texture(texture); // Centered: (-10, -10) to (10, 10) around its position.
	b->set_position(Vector2(100, 0));
	group->add_child(b);

	SUBCASE("Off by default: a box without a size") {
		CHECK(group->get_layout_rect() == Rect2());
	}

	SUBCASE("The box covers the children that have a size, and follows them") {
		group->set_layout_fit_children(true);
		CHECK(group->get_layout_rect() == Rect2(10, -10, 100, 70));
		CHECK(group->get_layout_size() == Size2(100, 70));

		b->set_scale(Vector2(2, 2));
		CHECK(group->get_layout_rect() == Rect2(10, -20, 110, 80));
		b->hide();
		CHECK(group->get_layout_rect() == Rect2(10, 20, 30, 40));
		b->show();
		a->set_position(Vector2(-50, 0));
		CHECK(group->get_layout_rect() == Rect2(-50, -20, 170, 60));

		// A child without a size takes no room.
		Node2D *empty = memnew(Node2D);
		empty->set_position(Vector2(-500, -500));
		group->add_child(empty);
		CHECK(group->get_layout_rect() == Rect2(-50, -20, 170, 60));
		memdelete(empty);

		// Nested: a fitting child is measured by what it covers.
		Node2D *inner = memnew(Node2D);
		inner->set_layout_fit_children(true);
		inner->set_position(Vector2(0, 100));
		Node2D *leaf = memnew(Node2D);
		leaf->set_layout_box_size(Size2(10, 10));
		inner->add_child(leaf);
		group->add_child(inner);
		CHECK(group->get_layout_rect() == Rect2(-50, -20, 170, 130));
		leaf->set_position(Vector2(0, 20));
		CHECK(group->get_layout_rect() == Rect2(-50, -20, 170, 150));
		memdelete(inner);

		// The size is read-only while it comes from the children.
		ERR_PRINT_OFF;
		group->set_layout_width(5);
		ERR_PRINT_ON;
		CHECK(group->get_layout_size() == Size2(170, 60));
	}

	SUBCASE("Top-left Controls are measured from the origin; anchored children fill the result") {
		group->set_layout_fit_children(true);
		Control *label = memnew(Control);
		label->set_position(Vector2(0, 100));
		label->set_size(Size2(50, 10));
		group->add_child(label);
		CHECK(label->get_position() == Vector2(0, 100));
		CHECK(group->get_layout_rect() == Rect2(0, -10, 110, 120));
		// Placing it from the box's corner would move it with every measure; it stays put.
		MessageQueue::get_singleton()->flush();
		CHECK(label->get_position() == Vector2(0, 100));

		Control *background = memnew(Control);
		group->add_child(background);
		background->set_anchors_and_offsets_preset(Control::PRESET_FULL_RECT);
		MessageQueue::get_singleton()->flush();
		CHECK(group->get_layout_rect() == Rect2(0, -10, 110, 120));
		CHECK(background->get_rect() == Rect2(0, -10, 110, 120));

		Node2D *panel = memnew(Node2D);
		group->add_child(panel);
		panel->set_layout_anchors_and_offsets_preset(Control::PRESET_FULL_RECT);
		MessageQueue::get_singleton()->flush();
		CHECK(panel->get_layout_rect().size.is_equal_approx(Size2(110, 120)));
		CHECK(group->get_layout_rect() == Rect2(0, -10, 110, 120));

		// The anchored children follow when the measured children change.
		a->set_layout_box_size(Size2(30, 200));
		MessageQueue::get_singleton()->flush();
		CHECK(group->get_layout_rect() == Rect2(0, -10, 110, 230));
		CHECK(background->get_rect() == Rect2(0, -10, 110, 230));
		CHECK(panel->get_layout_rect().size.is_equal_approx(Size2(110, 230)));
	}

	SUBCASE("What is inside children without a size counts, and is followed") {
		group->set_layout_fit_children(true);
		MessageQueue::get_singleton()->flush();
		Node2D *plain = memnew(Node2D);
		plain->set_position(Vector2(200, 0));
		Node2D *leaf = memnew(Node2D);
		leaf->set_layout_box_size(Size2(10, 10));
		plain->add_child(leaf);
		group->add_child(plain);
		CHECK(group->get_layout_rect() == Rect2(10, -10, 200, 70));
		leaf->set_position(Vector2(50, 0));
		CHECK(group->get_layout_rect() == Rect2(10, -10, 250, 70));
		leaf->reparent(b, false); // Inside a sprite, and reaching outside of it.
		CHECK(group->get_layout_rect() == Rect2(10, -10, 150, 70));
		leaf->hide();
		CHECK(group->get_layout_rect() == Rect2(10, -10, 100, 70));
	}

	SUBCASE("Pixel perfect: only what can be seen of a sprite") {
		// 20x10, seen from (4, 2) to (10, 5).
		Ref<Image> image = Image::create_empty(20, 10, false, Image::FORMAT_RGBA8);
		image->fill_rect(Rect2i(4, 2, 6, 3), Color(1, 1, 1));
		Ref<ImageTexture> sheet = ImageTexture::create_from_image(image);
		a->hide();
		b->set_texture(sheet);
		b->set_centered(false);
		group->set_layout_fit_children(true);
		CHECK(group->get_layout_rect() == Rect2(100, 0, 20, 10));
		group->set_layout_fit_pixel_perfect(true);
		CHECK(group->get_layout_rect().is_equal_approx(Rect2(104, 2, 6, 3)));

		b->set_flip_h(true);
		CHECK(group->get_layout_rect().is_equal_approx(Rect2(110, 2, 6, 3)));
		b->set_flip_v(true);
		CHECK(group->get_layout_rect().is_equal_approx(Rect2(110, 5, 6, 3)));
		b->set_flip_h(false);
		b->set_flip_v(false);
		b->set_scale(Vector2(2, 3));
		CHECK(group->get_layout_rect().is_equal_approx(Rect2(108, 6, 12, 9)));
		b->set_scale(Vector2(1, 1));

		// Regions and frames of a sheet.
		b->set_region_rect(Rect2(8, 0, 10, 10));
		b->set_region_enabled(true);
		CHECK(group->get_layout_rect().is_equal_approx(Rect2(100, 2, 2, 3)));
		b->set_region_enabled(false);
		CHECK(group->get_layout_rect().is_equal_approx(Rect2(104, 2, 6, 3)));
		b->set_hframes(2);
		b->set_frame(1); // Nothing to see in this half.
		CHECK(group->get_layout_rect() == Rect2());
		b->set_hframes(1);

		// An atlas: the part from (3, 1) on, 5x5, at (3, 1) in a texture of 11x7.
		Ref<AtlasTexture> atlas;
		atlas.instantiate();
		atlas->set_atlas(sheet);
		atlas->set_region(Rect2(3, 1, 5, 5));
		atlas->set_margin(Rect2(3, 1, 6, 2));
		b->set_texture(atlas);
		CHECK(group->get_layout_rect().is_equal_approx(Rect2(104, 2, 4, 3)));

		group->set_layout_fit_pixel_perfect(false);
		CHECK(group->get_layout_rect() == Rect2(100, 0, 11, 7));
	}

	SUBCASE("Pixel perfect: pixels that change, and pixels that come late") {
		Ref<Image> image = Image::create_empty(20, 10, false, Image::FORMAT_RGBA8);
		image->fill_rect(Rect2i(4, 2, 6, 3), Color(1, 1, 1));
		Ref<LateTexture2D> late;
		late.instantiate();

		// As from a scene file: everything is set before the node is in the tree.
		Node2D *loaded = memnew(Node2D);
		loaded->set_layout_fit_children(true);
		loaded->set_layout_fit_pixel_perfect(true);
		Sprite2D *sprite = memnew(Sprite2D);
		sprite->set_centered(false);
		sprite->set_texture(late);
		loaded->add_child(sprite);
		CHECK(loaded->get_layout_rect() == Rect2(0, 0, 20, 10)); // The rectangle, until there are pixels.
		root->add_child(loaded);
		SceneTree::get_singleton()->process(0);
		CHECK(loaded->get_layout_rect() == Rect2(0, 0, 20, 10));
		late->image = image; // Without a signal, as a readback.
		SceneTree::get_singleton()->process(0);
		SceneTree::get_singleton()->process(0);
		CHECK(loaded->get_layout_rect().is_equal_approx(Rect2(4, 2, 6, 3)));

		image->fill_rect(Rect2i(0, 0, 1, 1), Color(1, 1, 1));
		late->emit_changed();
		CHECK(loaded->get_layout_rect().is_equal_approx(Rect2(0, 0, 10, 5)));
		memdelete(loaded);
	}

	SUBCASE("Pixel perfect: tight around a rotated child, inside a plain node, and frame by frame") {
		// A diamond: turned by 45 degrees, its bounds are half those of its turned rectangle.
		Ref<Image> image = Image::create_empty(20, 20, false, Image::FORMAT_RGBA8);
		for (int y = 0; y < 20; y++) {
			for (int x = 0; x < 20; x++) {
				if (Math::abs(x - 9.5) + Math::abs(y - 9.5) <= 10) {
					image->set_pixel(x, y, Color(1, 1, 1));
				}
			}
		}
		a->hide();
		Node2D *plain = memnew(Node2D);
		group->add_child(plain);
		b->reparent(plain, false);
		b->set_position(Vector2());
		b->set_texture(ImageTexture::create_from_image(image));
		plain->set_rotation(Math::PI / 4);
		group->set_layout_fit_children(true);
		CHECK(group->get_layout_rect().size.is_equal_approx(Size2(20, 20) * Math::SQRT2));
		group->set_layout_fit_pixel_perfect(true);
		CHECK(group->get_layout_rect().size.is_equal_approx(Size2(11, 11) * Math::SQRT2));
		b->hide();

		Ref<SpriteFrames> frames;
		frames.instantiate();
		Ref<Image> dot = Image::create_empty(10, 10, false, Image::FORMAT_RGBA8);
		dot->set_pixel(3, 4, Color(1, 1, 1));
		frames->add_frame("default", ImageTexture::create_from_image(dot));
		dot->set_pixel(9, 4, Color(1, 1, 1));
		frames->add_frame("default", ImageTexture::create_from_image(dot));
		AnimatedSprite2D *animated = memnew(AnimatedSprite2D);
		animated->set_centered(false);
		animated->set_sprite_frames(frames);
		group->add_child(animated);
		CHECK(group->get_layout_rect().is_equal_approx(Rect2(3, 4, 1, 1)));
		animated->set_frame(1);
		CHECK(group->get_layout_rect().is_equal_approx(Rect2(3, 4, 7, 1)));
	}

	SUBCASE("Pointer input hits the whole group") {
		group->set_layout_fit_children(true);
		group->set_pointer_filter(Control::MOUSE_FILTER_STOP);
		// (50, 0) in the group is outside both children but inside their extent.
		CHECK(group->pointer_has_point(Vector2(50, 0)));
		CHECK(root->pointer_find_node_2d(Vector2(150, 100)) == group);
	}

	memdelete(group);
}

// Pointer input on Node2D (pointer_filter): hover, clicks, touches and capture, in one hit order with the GUI.

class PointerNode2D : public Node2D {
	GDCLASS(PointerNode2D, Node2D);

public:
	static inline Vector<String> log;
	Ref<InputEvent> last_event;

	void _entered() { log.push_back(String(get_name()) + ":enter"); }
	void _exited() { log.push_back(String(get_name()) + ":exit"); }
	void watch() {
		connect(SNAME("pointer_entered"), callable_mp(this, &PointerNode2D::_entered));
		connect(SNAME("pointer_exited"), callable_mp(this, &PointerNode2D::_exited));
	}

protected:
	virtual void pointer_input(const Ref<InputEvent> &p_event) override {
		last_event = p_event;
		String kind = "other";
		Ref<InputEventMouseButton> mb = p_event;
		Ref<InputEventScreenTouch> st = p_event;
		if (mb.is_valid()) {
			kind = mb->is_pressed() ? "press" : "release";
		} else if (Ref<InputEventMouseMotion>(p_event).is_valid()) {
			kind = "motion";
		} else if (st.is_valid()) {
			kind = st->is_pressed() ? "touch" : "untouch";
		}
		log.push_back(String(get_name()) + ":" + kind);
	}
};

class PointerControl : public Control {
	GDCLASS(PointerControl, Control);

public:
	void _entered() { PointerNode2D::log.push_back(String(get_name()) + ":enter"); }
	void _exited() { PointerNode2D::log.push_back(String(get_name()) + ":exit"); }
	virtual void gui_input(const Ref<InputEvent> &p_event) override {
		Ref<InputEventMouseButton> mb = p_event;
		if (mb.is_valid() && mb->is_pressed()) {
			PointerNode2D::log.push_back(String(get_name()) + ":press");
		}
	}
};

static PointerNode2D *_make_pointer_node(const String &p_name, const Rect2 &p_rect, Control::MouseFilter p_filter = Control::MOUSE_FILTER_STOP) {
	PointerNode2D *node = memnew(PointerNode2D);
	node->set_name(p_name);
	node->set_position(p_rect.position);
	node->set_layout_box_size(p_rect.size);
	node->set_pointer_filter(p_filter);
	node->watch();
	return node;
}

TEST_CASE("[SceneTree][Node2D] Pointer input") {
	Window *root = SceneTree::get_singleton()->get_root();
	Vector<String> &log = PointerNode2D::log;
	log.clear();
	SEND_GUI_MOUSE_MOTION_EVENT(Point2i(500, 500), MouseButtonMask::NONE, Key::NONE);

	SUBCASE("Ignore by default, so nothing is hit") {
		PointerNode2D *node = _make_pointer_node("a", Rect2(10, 10, 100, 100), Control::MOUSE_FILTER_IGNORE);
		root->add_child(node);
		CHECK_EQ(node->get_pointer_filter(), Control::MOUSE_FILTER_IGNORE);
		SEND_GUI_MOUSE_MOTION_EVENT(Point2i(50, 50), MouseButtonMask::NONE, Key::NONE);
		SEND_GUI_MOUSE_BUTTON_EVENT(Point2i(50, 50), MouseButton::LEFT, MouseButtonMask::LEFT, Key::NONE);
		SEND_GUI_MOUSE_BUTTON_RELEASED_EVENT(Point2i(50, 50), MouseButton::LEFT, MouseButtonMask::NONE, Key::NONE);
		CHECK(log.is_empty());
		CHECK_FALSE(node->is_pointer_hovered());
		memdelete(node);
	}

	SUBCASE("Hover, click in local coordinates, and leave") {
		PointerNode2D *node = _make_pointer_node("a", Rect2(10, 10, 100, 100));
		root->add_child(node);
		SEND_GUI_MOUSE_MOTION_EVENT(Point2i(50, 60), MouseButtonMask::NONE, Key::NONE);
		CHECK(node->is_pointer_hovered());
		SEND_GUI_MOUSE_BUTTON_EVENT(Point2i(50, 60), MouseButton::LEFT, MouseButtonMask::LEFT, Key::NONE);
		Ref<InputEventMouseButton> mb = node->last_event;
		REQUIRE(mb.is_valid());
		CHECK(mb->get_position().is_equal_approx(Vector2(40, 50)));
		CHECK(mb->get_global_position().is_equal_approx(Vector2(50, 60)));
		SEND_GUI_MOUSE_BUTTON_RELEASED_EVENT(Point2i(50, 60), MouseButton::LEFT, MouseButtonMask::NONE, Key::NONE);
		SEND_GUI_MOUSE_MOTION_EVENT(Point2i(300, 300), MouseButtonMask::NONE, Key::NONE);
		CHECK_FALSE(node->is_pointer_hovered());
		CHECK_EQ(log, Vector<String>({ "a:enter", "a:motion", "a:press", "a:release", "a:exit" }));
		memdelete(node);
	}

	SUBCASE("A rotated and scaled node is hit in its own space") {
		PointerNode2D *node = _make_pointer_node("a", Rect2(100, 100, 50, 10));
		node->set_rotation(Math::PI / 2.0);
		node->set_scale(Vector2(2, 2));
		root->add_child(node);
		// Local (0..50, 0..10) becomes x in 80..100, y in 100..200.
		SEND_GUI_MOUSE_BUTTON_EVENT(Point2i(90, 150), MouseButton::LEFT, MouseButtonMask::LEFT, Key::NONE);
		SEND_GUI_MOUSE_BUTTON_RELEASED_EVENT(Point2i(90, 150), MouseButton::LEFT, MouseButtonMask::NONE, Key::NONE);
		SEND_GUI_MOUSE_BUTTON_EVENT(Point2i(130, 105), MouseButton::LEFT, MouseButtonMask::LEFT, Key::NONE);
		SEND_GUI_MOUSE_BUTTON_RELEASED_EVENT(Point2i(130, 105), MouseButton::LEFT, MouseButtonMask::NONE, Key::NONE);
		CHECK_EQ(log, Vector<String>({ "a:enter", "a:press", "a:release", "a:exit" }));
		memdelete(node);
	}

	SUBCASE("The node drawn on top gets the click, Control or Node2D") {
		PointerControl *control = memnew(PointerControl);
		control->set_name("c");
		control->set_position(Point2(0, 0));
		control->set_size(Size2(200, 200));
		root->add_child(control);
		PointerNode2D *node = _make_pointer_node("a", Rect2(10, 10, 100, 100));
		root->add_child(node);

		// The Node2D comes after the Control, so it is drawn over it.
		SEND_GUI_MOUSE_BUTTON_EVENT(Point2i(50, 50), MouseButton::LEFT, MouseButtonMask::LEFT, Key::NONE);
		SEND_GUI_MOUSE_BUTTON_RELEASED_EVENT(Point2i(50, 50), MouseButton::LEFT, MouseButtonMask::NONE, Key::NONE);
		CHECK_EQ(log, Vector<String>({ "a:enter", "a:press", "a:release" }));
		log.clear();

		// Outside the Node2D, the Control.
		SEND_GUI_MOUSE_BUTTON_EVENT(Point2i(150, 150), MouseButton::LEFT, MouseButtonMask::LEFT, Key::NONE);
		SEND_GUI_MOUSE_BUTTON_RELEASED_EVENT(Point2i(150, 150), MouseButton::LEFT, MouseButtonMask::NONE, Key::NONE);
		CHECK_EQ(log, Vector<String>({ "a:exit", "c:press" }));
		log.clear();

		// Moved before the Control, it is drawn under it.
		root->move_child(node, control->get_index());
		SEND_GUI_MOUSE_BUTTON_EVENT(Point2i(50, 50), MouseButton::LEFT, MouseButtonMask::LEFT, Key::NONE);
		SEND_GUI_MOUSE_BUTTON_RELEASED_EVENT(Point2i(50, 50), MouseButton::LEFT, MouseButtonMask::NONE, Key::NONE);
		CHECK_EQ(log, Vector<String>({ "c:press" }));
		log.clear();

		// A higher z_index draws it over the Control again.
		node->set_z_index(1);
		SEND_GUI_MOUSE_BUTTON_EVENT(Point2i(50, 50), MouseButton::LEFT, MouseButtonMask::LEFT, Key::NONE);
		SEND_GUI_MOUSE_BUTTON_RELEASED_EVENT(Point2i(50, 50), MouseButton::LEFT, MouseButtonMask::NONE, Key::NONE);
		CHECK_EQ(log, Vector<String>({ "a:enter", "a:press", "a:release" }));
		log.clear();
		node->set_z_index(0);
		root->move_child(node, -1);

		// A Control inside the Node2D is drawn over it.
		PointerControl *inner = memnew(PointerControl);
		inner->set_name("inner");
		inner->set_position(Point2(0, 0));
		inner->set_size(Size2(20, 20));
		node->add_child(inner);
		SEND_GUI_MOUSE_BUTTON_EVENT(Point2i(15, 15), MouseButton::LEFT, MouseButtonMask::LEFT, Key::NONE);
		SEND_GUI_MOUSE_BUTTON_RELEASED_EVENT(Point2i(15, 15), MouseButton::LEFT, MouseButtonMask::NONE, Key::NONE);
		CHECK_EQ(log, Vector<String>({ "a:exit", "inner:press" }));
		log.clear();

		// Hovering: only the one on top is hovered.
		control->connect(SceneStringName(mouse_entered), callable_mp(control, &PointerControl::_entered));
		control->connect(SceneStringName(mouse_exited), callable_mp(control, &PointerControl::_exited));
		SEND_GUI_MOUSE_MOTION_EVENT(Point2i(150, 150), MouseButtonMask::NONE, Key::NONE);
		CHECK_FALSE(node->is_pointer_hovered());
		SEND_GUI_MOUSE_MOTION_EVENT(Point2i(60, 60), MouseButtonMask::NONE, Key::NONE);
		CHECK(node->is_pointer_hovered());
		SEND_GUI_MOUSE_MOTION_EVENT(Point2i(150, 150), MouseButtonMask::NONE, Key::NONE);
		CHECK_FALSE(node->is_pointer_hovered());
		CHECK_EQ(log, Vector<String>({ "c:enter", "c:exit", "a:enter", "a:motion", "a:exit", "c:enter" }));
		log.clear();

		memdelete(node);
		memdelete(control);
	}

	SUBCASE("Overlapping nodes: later siblings, y-sort and drawn behind the parent") {
		Node2D *parent = memnew(Node2D);
		root->add_child(parent);
		PointerNode2D *a = _make_pointer_node("a", Rect2(0, 0, 100, 100));
		PointerNode2D *b = _make_pointer_node("b", Rect2(50, 0, 100, 100));
		parent->add_child(a);
		parent->add_child(b);
		SEND_GUI_MOUSE_BUTTON_EVENT(Point2i(75, 50), MouseButton::LEFT, MouseButtonMask::LEFT, Key::NONE);
		SEND_GUI_MOUSE_BUTTON_RELEASED_EVENT(Point2i(75, 50), MouseButton::LEFT, MouseButtonMask::NONE, Key::NONE);
		CHECK_EQ(log, Vector<String>({ "b:enter", "b:press", "b:release" }));
		log.clear();

		// Y-sorted: the lower one (larger y) is drawn on top.
		parent->set_y_sort_enabled(true);
		a->set_position(Vector2(0, 10));
		SEND_GUI_MOUSE_BUTTON_EVENT(Point2i(75, 50), MouseButton::LEFT, MouseButtonMask::LEFT, Key::NONE);
		SEND_GUI_MOUSE_BUTTON_RELEASED_EVENT(Point2i(75, 50), MouseButton::LEFT, MouseButtonMask::NONE, Key::NONE);
		CHECK_EQ(log, Vector<String>({ "b:exit", "a:enter", "a:press", "a:release" }));
		log.clear();
		parent->set_y_sort_enabled(false);

		// A child drawn behind its parent is under it.
		PointerNode2D *child = _make_pointer_node("child", Rect2(0, 0, 50, 50));
		b->add_child(child);
		SEND_GUI_MOUSE_BUTTON_EVENT(Point2i(75, 25), MouseButton::LEFT, MouseButtonMask::LEFT, Key::NONE);
		SEND_GUI_MOUSE_BUTTON_RELEASED_EVENT(Point2i(75, 25), MouseButton::LEFT, MouseButtonMask::NONE, Key::NONE);
		CHECK_EQ(log, Vector<String>({ "a:exit", "child:enter", "child:press", "child:release" }));
		log.clear();
		child->set_draw_behind_parent(true);
		SEND_GUI_MOUSE_BUTTON_EVENT(Point2i(75, 25), MouseButton::LEFT, MouseButtonMask::LEFT, Key::NONE);
		SEND_GUI_MOUSE_BUTTON_RELEASED_EVENT(Point2i(75, 25), MouseButton::LEFT, MouseButtonMask::NONE, Key::NONE);
		CHECK_EQ(log, Vector<String>({ "child:exit", "b:enter", "b:press", "b:release" }));

		memdelete(parent);
	}

	SUBCASE("Pass goes to the parent, Stop ends it") {
		PointerNode2D *outer = _make_pointer_node("outer", Rect2(0, 0, 200, 200));
		PointerNode2D *inner = _make_pointer_node("inner", Rect2(10, 10, 50, 50), Control::MOUSE_FILTER_PASS);
		root->add_child(outer);
		outer->add_child(inner);
		SEND_GUI_MOUSE_MOTION_EVENT(Point2i(20, 20), MouseButtonMask::NONE, Key::NONE);
		CHECK(inner->is_pointer_hovered());
		CHECK(outer->is_pointer_hovered());
		SEND_GUI_MOUSE_BUTTON_EVENT(Point2i(20, 20), MouseButton::LEFT, MouseButtonMask::LEFT, Key::NONE);
		CHECK_EQ(log, Vector<String>({ "outer:enter", "inner:enter", "inner:motion", "outer:motion", "inner:press", "outer:press" }));
		Ref<InputEventMouseButton> mb = outer->last_event;
		REQUIRE(mb.is_valid());
		CHECK(mb->get_position().is_equal_approx(Vector2(20, 20)));
		SEND_GUI_MOUSE_BUTTON_RELEASED_EVENT(Point2i(20, 20), MouseButton::LEFT, MouseButtonMask::NONE, Key::NONE);
		log.clear();

		inner->set_pointer_filter(Control::MOUSE_FILTER_STOP);
		SEND_GUI_MOUSE_BUTTON_EVENT(Point2i(20, 20), MouseButton::LEFT, MouseButtonMask::LEFT, Key::NONE);
		SEND_GUI_MOUSE_BUTTON_RELEASED_EVENT(Point2i(20, 20), MouseButton::LEFT, MouseButtonMask::NONE, Key::NONE);
		CHECK_EQ(log, Vector<String>({ "outer:exit", "inner:press", "inner:release" }));
		memdelete(outer);
	}

	SUBCASE("A pressed pointer stays with the node until it is released") {
		PointerNode2D *node = _make_pointer_node("a", Rect2(10, 10, 100, 100));
		root->add_child(node);
		SEND_GUI_MOUSE_BUTTON_EVENT(Point2i(50, 50), MouseButton::LEFT, MouseButtonMask::LEFT, Key::NONE);
		SEND_GUI_MOUSE_MOTION_EVENT(Point2i(300, 300), MouseButtonMask::LEFT, Key::NONE);
		Ref<InputEventMouseMotion> mm = node->last_event;
		REQUIRE(mm.is_valid());
		CHECK(mm->get_position().is_equal_approx(Vector2(290, 290)));
		SEND_GUI_MOUSE_BUTTON_RELEASED_EVENT(Point2i(300, 300), MouseButton::LEFT, MouseButtonMask::NONE, Key::NONE);
		SEND_GUI_MOUSE_MOTION_EVENT(Point2i(310, 310), MouseButtonMask::NONE, Key::NONE);
		CHECK_EQ(log, Vector<String>({ "a:enter", "a:press", "a:exit", "a:motion", "a:release" }));
		memdelete(node);
	}

	SUBCASE("Touch") {
		PointerNode2D *node = _make_pointer_node("a", Rect2(10, 10, 100, 100));
		root->add_child(node);
		SEND_GUI_TOUCH_EVENT(Point2i(50, 50), true, false);
		CHECK(log.has("a:touch"));
		SEND_GUI_TOUCH_EVENT(Point2i(300, 300), false, false);
		CHECK(log.has("a:untouch")); // Captured: released outside, still delivered.
		memdelete(node);
	}

	SUBCASE("A Control that clips its contents clips the Node2D") {
		Control *clip = memnew(Control);
		clip->set_size(Size2(50, 50));
		clip->set_clip_contents(true);
		clip->set_mouse_filter(Control::MOUSE_FILTER_IGNORE);
		root->add_child(clip);
		PointerNode2D *node = _make_pointer_node("a", Rect2(0, 0, 100, 100));
		clip->add_child(node);
		SEND_GUI_MOUSE_BUTTON_EVENT(Point2i(75, 75), MouseButton::LEFT, MouseButtonMask::LEFT, Key::NONE);
		SEND_GUI_MOUSE_BUTTON_RELEASED_EVENT(Point2i(75, 75), MouseButton::LEFT, MouseButtonMask::NONE, Key::NONE);
		CHECK(log.is_empty());
		SEND_GUI_MOUSE_BUTTON_EVENT(Point2i(25, 25), MouseButton::LEFT, MouseButtonMask::LEFT, Key::NONE);
		SEND_GUI_MOUSE_BUTTON_RELEASED_EVENT(Point2i(25, 25), MouseButton::LEFT, MouseButtonMask::NONE, Key::NONE);
		CHECK_EQ(log, Vector<String>({ "a:enter", "a:press", "a:release" }));
		memdelete(clip);
	}

	SUBCASE("Removing or hiding a hovered, pressed node") {
		PointerNode2D *node = _make_pointer_node("a", Rect2(10, 10, 100, 100));
		root->add_child(node);
		SEND_GUI_MOUSE_MOTION_EVENT(Point2i(50, 50), MouseButtonMask::NONE, Key::NONE);
		SEND_GUI_MOUSE_BUTTON_EVENT(Point2i(50, 50), MouseButton::LEFT, MouseButtonMask::LEFT, Key::NONE);
		root->remove_child(node);
		CHECK_FALSE(node->is_pointer_hovered());
		SEND_GUI_MOUSE_BUTTON_RELEASED_EVENT(Point2i(50, 50), MouseButton::LEFT, MouseButtonMask::NONE, Key::NONE);
		CHECK_EQ(log, Vector<String>({ "a:enter", "a:motion", "a:press", "a:exit" }));
		log.clear();

		root->add_child(node);
		node->hide();
		SEND_GUI_MOUSE_BUTTON_EVENT(Point2i(50, 50), MouseButton::LEFT, MouseButtonMask::LEFT, Key::NONE);
		SEND_GUI_MOUSE_BUTTON_RELEASED_EVENT(Point2i(50, 50), MouseButton::LEFT, MouseButtonMask::NONE, Key::NONE);
		CHECK(log.is_empty());
		memdelete(node);
	}

	log.clear();
}

class DragNode2D : public PointerNode2D {
	GDCLASS(DragNode2D, PointerNode2D);

public:
	Variant offered;
	Variant received;
	Point2 received_at;
	String accepts;
	void _focused(const Ref<InputEvent> &p_event) {
		Ref<InputEventKey> key = p_event;
		if (key.is_valid() && key->is_pressed()) {
			log.push_back(String(get_name()) + ":key");
		}
	}
	virtual Variant get_drag_data(const Point2 &p_point) override { return offered; }
	virtual bool can_drop_data(const Point2 &p_point, const Variant &p_data) const override { return !accepts.is_empty() && p_data == Variant(accepts); }
	virtual void drop_data(const Point2 &p_point, const Variant &p_data) override {
		received = p_data;
		received_at = p_point;
	}
};

class DragControl : public Control {
	GDCLASS(DragControl, Control);

public:
	Variant offered;
	Variant received;
	String accepts;
	virtual Variant get_drag_data(const Point2 &p_point) override { return offered; }
	virtual bool can_drop_data(const Point2 &p_point, const Variant &p_data) const override { return !accepts.is_empty() && p_data == Variant(accepts); }
	virtual void drop_data(const Point2 &p_point, const Variant &p_data) override { received = p_data; }
};

static DragNode2D *_make_drag_node(const String &p_name, const Rect2 &p_rect) {
	DragNode2D *node = memnew(DragNode2D);
	node->set_name(p_name);
	node->set_position(p_rect.position);
	node->set_layout_box_size(p_rect.size);
	node->set_pointer_filter(Control::MOUSE_FILTER_STOP);
	return node;
}

TEST_CASE("[SceneTree][Node2D] Pointer input: pixels, tooltips, drag and drop, focus") {
	Window *root = SceneTree::get_singleton()->get_root();
	Vector<String> &log = PointerNode2D::log;
	log.clear();
	SEND_GUI_MOUSE_MOTION_EVENT(Point2i(900, 500), MouseButtonMask::NONE, Key::NONE);

	SUBCASE("A sprite can be hit on its opaque pixels only") {
		Ref<Image> image = memnew(Image(8, 8, false, Image::FORMAT_RGBA8));
		image->fill(Color(1, 1, 1, 0));
		image->set_pixel(6, 6, Color(1, 1, 1, 1));
		Sprite2D *sprite = memnew(Sprite2D);
		sprite->set_texture(ImageTexture::create_from_image(image));
		sprite->set_centered(false);
		sprite->set_pointer_filter(Control::MOUSE_FILTER_STOP);
		root->add_child(sprite);
		CHECK(sprite->pointer_has_point(Vector2(1, 1)));
		sprite->set_pointer_pixel_perfect(true);
		CHECK_FALSE(sprite->pointer_has_point(Vector2(1, 1)));
		CHECK(sprite->pointer_has_point(Vector2(6.5, 6.5)));
		sprite->set_flip_h(true);
		CHECK_FALSE(sprite->pointer_has_point(Vector2(6.5, 6.5)));
		CHECK(sprite->pointer_has_point(Vector2(1.5, 6.5)));
		memdelete(sprite);
	}

	SUBCASE("A tooltip appears over a node after the delay") {
		DragNode2D *node = _make_drag_node("a", Rect2(10, 10, 100, 100));
		node->set_pointer_tooltip_text("Hello");
		root->add_child(node);
		CHECK(node->get_pointer_tooltip(Vector2()) == "Hello");
		// The delay runs on the unscaled process step, which unit tests do not advance.
		const Variant old_delay = GLOBAL_GET("gui/timers/tooltip_delay_sec");
		ProjectSettings::get_singleton()->set_setting("gui/timers/tooltip_delay_sec", 0.0);
		SEND_GUI_MOUSE_MOTION_EVENT(Point2i(50, 50), MouseButtonMask::NONE, Key::NONE);
		SceneTree::get_singleton()->process(0.1);
		Label *label = nullptr;
		for (int i = 0; i < node->get_child_count(true); i++) {
			if (PopupPanel *panel = Object::cast_to<PopupPanel>(node->get_child(i, true))) {
				label = Object::cast_to<Label>(panel->get_child(0, false));
			}
		}
		CHECK(label != nullptr);
		CHECK((label && label->get_text() == "Hello"));
		// Leaving the node takes it away.
		SEND_GUI_MOUSE_MOTION_EVENT(Point2i(500, 500), MouseButtonMask::NONE, Key::NONE);
		SceneTree::get_singleton()->process(0.1);
		bool still_there = false;
		for (int i = 0; i < node->get_child_count(true); i++) {
			PopupPanel *panel = Object::cast_to<PopupPanel>(node->get_child(i, true));
			still_there = still_there || (panel && !panel->is_queued_for_deletion());
		}
		CHECK_FALSE(still_there);
		ProjectSettings::get_singleton()->set_setting("gui/timers/tooltip_delay_sec", old_delay);
		memdelete(node);
	}

	SUBCASE("Dragging from one node onto another") {
		DragNode2D *source = _make_drag_node("source", Rect2(0, 0, 100, 100));
		DragNode2D *target = _make_drag_node("target", Rect2(200, 0, 100, 100));
		source->offered = "apple";
		target->accepts = "apple";
		root->add_child(source);
		root->add_child(target);

		SEND_GUI_MOUSE_BUTTON_EVENT(Point2i(50, 50), MouseButton::LEFT, MouseButtonMask::LEFT, Key::NONE);
		SEND_GUI_MOUSE_MOTION_EVENT(Point2i(70, 50), MouseButtonMask::LEFT, Key::NONE);
		CHECK(root->gui_is_dragging());
		SEND_GUI_MOUSE_MOTION_EVENT(Point2i(250, 60), MouseButtonMask::LEFT, Key::NONE);
		SEND_GUI_MOUSE_BUTTON_RELEASED_EVENT(Point2i(250, 60), MouseButton::LEFT, MouseButtonMask::NONE, Key::NONE);
		CHECK_FALSE(root->gui_is_dragging());
		CHECK(root->gui_is_drag_successful());
		CHECK(target->received == Variant("apple"));
		CHECK(target->received_at.is_equal_approx(Vector2(50, 60)));

		// Data the target refuses is not dropped.
		target->received = Variant();
		source->offered = "pear";
		SEND_GUI_MOUSE_BUTTON_EVENT(Point2i(50, 50), MouseButton::LEFT, MouseButtonMask::LEFT, Key::NONE);
		SEND_GUI_MOUSE_MOTION_EVENT(Point2i(70, 50), MouseButtonMask::LEFT, Key::NONE);
		SEND_GUI_MOUSE_MOTION_EVENT(Point2i(250, 60), MouseButtonMask::LEFT, Key::NONE);
		SEND_GUI_MOUSE_BUTTON_RELEASED_EVENT(Point2i(250, 60), MouseButton::LEFT, MouseButtonMask::NONE, Key::NONE);
		CHECK_FALSE(root->gui_is_drag_successful());
		CHECK(target->received == Variant());

		// Between a Node2D and a Control, both ways.
		DragControl *control = memnew(DragControl);
		control->set_position(Vector2(400, 0));
		control->set_size(Vector2(100, 100));
		control->accepts = "apple";
		control->offered = "plum";
		root->add_child(control);
		source->offered = "apple";
		SEND_GUI_MOUSE_BUTTON_EVENT(Point2i(50, 50), MouseButton::LEFT, MouseButtonMask::LEFT, Key::NONE);
		SEND_GUI_MOUSE_MOTION_EVENT(Point2i(70, 50), MouseButtonMask::LEFT, Key::NONE);
		SEND_GUI_MOUSE_MOTION_EVENT(Point2i(450, 50), MouseButtonMask::LEFT, Key::NONE);
		SEND_GUI_MOUSE_BUTTON_RELEASED_EVENT(Point2i(450, 50), MouseButton::LEFT, MouseButtonMask::NONE, Key::NONE);
		CHECK(control->received == Variant("apple"));
		target->accepts = "plum";
		SEND_GUI_MOUSE_BUTTON_EVENT(Point2i(450, 50), MouseButton::LEFT, MouseButtonMask::LEFT, Key::NONE);
		SEND_GUI_MOUSE_MOTION_EVENT(Point2i(470, 50), MouseButtonMask::LEFT, Key::NONE);
		CHECK(root->gui_is_dragging());
		SEND_GUI_MOUSE_MOTION_EVENT(Point2i(250, 50), MouseButtonMask::LEFT, Key::NONE);
		SEND_GUI_MOUSE_BUTTON_RELEASED_EVENT(Point2i(250, 50), MouseButton::LEFT, MouseButtonMask::NONE, Key::NONE);
		CHECK(root->gui_is_drag_successful());
		CHECK(target->received == Variant("plum"));
		memdelete(control);

		// No data: no drag, the node keeps getting the motion.
		source->offered = Variant();
		SEND_GUI_MOUSE_BUTTON_EVENT(Point2i(50, 50), MouseButton::LEFT, MouseButtonMask::LEFT, Key::NONE);
		SEND_GUI_MOUSE_MOTION_EVENT(Point2i(80, 50), MouseButtonMask::LEFT, Key::NONE);
		CHECK_FALSE(root->gui_is_dragging());
		SEND_GUI_MOUSE_BUTTON_RELEASED_EVENT(Point2i(80, 50), MouseButton::LEFT, MouseButtonMask::NONE, Key::NONE);

		memdelete(source);
		memdelete(target);
	}

	SUBCASE("Keyboard and gamepad focus, by click and by direction") {
		DragNode2D *a = _make_drag_node("a", Rect2(0, 0, 50, 50));
		DragNode2D *b = _make_drag_node("b", Rect2(200, 0, 50, 50));
		DragNode2D *c = _make_drag_node("c", Rect2(0, 200, 50, 50));
		for (DragNode2D *n : { a, b, c }) {
			n->set_input_focus_mode(Control::FOCUS_ALL);
			n->connect(SNAME("focused_input"), callable_mp(n, &DragNode2D::_focused));
			root->add_child(n);
		}
		SEND_GUI_MOUSE_BUTTON_EVENT(Point2i(25, 25), MouseButton::LEFT, MouseButtonMask::LEFT, Key::NONE);
		SEND_GUI_MOUSE_BUTTON_RELEASED_EVENT(Point2i(25, 25), MouseButton::LEFT, MouseButtonMask::NONE, Key::NONE);
		CHECK(a->has_input_focus());
		log.clear();

		SEND_GUI_ACTION("ui_right");
		CHECK(b->has_input_focus());
		CHECK_FALSE(a->has_input_focus());
		SEND_GUI_ACTION("ui_down");
		CHECK(c->has_input_focus());
		SEND_GUI_ACTION("ui_focus_next");
		CHECK(a->has_input_focus());
		CHECK(log.has("a:key")); // The focused node sees the keys first.

		// A Control taking the focus takes it from the node, and the other way round.
		Control *control = memnew(Control);
		control->set_focus_mode(Control::FOCUS_ALL);
		root->add_child(control);
		control->grab_focus();
		CHECK_FALSE(a->has_input_focus());
		b->grab_input_focus();
		CHECK(b->has_input_focus());
		CHECK_FALSE(control->has_focus());
		memdelete(control);

		// Leaving the tree drops it.
		root->remove_child(b);
		CHECK_FALSE(b->has_input_focus());
		memdelete(b);
		memdelete(a);
		memdelete(c);
	}

	log.clear();
}

#ifndef PHYSICS_2D_DISABLED
class DropZoneLog : public Object {
	GDSOFTCLASS(DropZoneLog, Object);

public:
	Vector<String> log;
	bool takes = true;
	void started(const Variant &p_data) { log.push_back("started:" + String(p_data)); }
	void ended() { log.push_back("ended"); }
	void entered(const Variant &p_data) { log.push_back("entered:" + String(p_data)); }
	void exited() { log.push_back("exited"); }
	void dropped(const Variant &p_data, const Vector2 &p_position) { log.push_back("dropped:" + String(p_data) + String(p_position.round())); }
	bool check(const Variant &p_data) { return takes && p_data == Variant("apple"); }
	String take() {
		const String s = String(" ").join(log);
		log.clear();
		return s;
	}
	void watch(DropZone2D *p_zone) {
		p_zone->connect("drag_started", callable_mp(this, &DropZoneLog::started));
		p_zone->connect("drag_ended", callable_mp(this, &DropZoneLog::ended));
		p_zone->connect("drag_entered", callable_mp(this, &DropZoneLog::entered));
		p_zone->connect("drag_exited", callable_mp(this, &DropZoneLog::exited));
		p_zone->connect("dropped", callable_mp(this, &DropZoneLog::dropped));
		p_zone->set_accept_check(callable_mp(this, &DropZoneLog::check));
	}
};

TEST_CASE("[SceneTree][DropZone2D] Drops from a Control, with a moved and zoomed world") {
	Window *root = SceneTree::get_singleton()->get_root();
	const Transform2D canvas_before = root->get_canvas_transform();
	DropZoneLog log;
	SEND_GUI_MOUSE_MOTION_EVENT(Point2i(900, 500), MouseButtonMask::NONE, Key::NONE);

	CanvasLayer *hud = memnew(CanvasLayer);
	root->add_child(hud);
	DragControl *source = memnew(DragControl);
	source->set_size(Vector2(100, 100));
	source->offered = "apple";
	hud->add_child(source);

	// A circle of 20 around (100, 50) in a world drawn at twice its size and moved by (200, 0): 40 around (400, 100).
	root->set_canvas_transform(Transform2D(0, Size2(2, 2), 0, Vector2(200, 0)));
	DropZone2D *zone = memnew(DropZone2D);
	Ref<CircleShape2D> circle;
	circle.instantiate();
	circle->set_radius(20);
	zone->set_shape(circle);
	zone->set_position(Vector2(100, 50));
	Node2D *arrow = memnew(Node2D);
	arrow->set_name("Arrow");
	zone->add_child(arrow);
	zone->set_highlight(NodePath("Arrow"));
	log.watch(zone);
	root->add_child(zone);
	CHECK_FALSE(arrow->is_visible());

	SUBCASE("Over the shape, out again and dropped") {
		SEND_GUI_MOUSE_BUTTON_EVENT(Point2i(50, 50), MouseButton::LEFT, MouseButtonMask::LEFT, Key::NONE);
		SEND_GUI_MOUSE_MOTION_EVENT(Point2i(70, 50), MouseButtonMask::LEFT, Key::NONE);
		CHECK(log.take() == "started:apple");
		CHECK(arrow->is_visible());
		CHECK(zone->is_drag_possible());
		// Inside the shape's box, outside the circle.
		SEND_GUI_MOUSE_MOTION_EVENT(Point2i(365, 65), MouseButtonMask::LEFT, Key::NONE);
		CHECK(log.take() == "");
		SEND_GUI_MOUSE_MOTION_EVENT(Point2i(410, 100), MouseButtonMask::LEFT, Key::NONE);
		CHECK(log.take() == "entered:apple");
		CHECK(zone->is_drag_over());
		SEND_GUI_MOUSE_MOTION_EVENT(Point2i(600, 300), MouseButtonMask::LEFT, Key::NONE);
		CHECK(log.take() == "exited");
		SEND_GUI_MOUSE_MOTION_EVENT(Point2i(410, 100), MouseButtonMask::LEFT, Key::NONE);
		SEND_GUI_MOUSE_BUTTON_RELEASED_EVENT(Point2i(410, 100), MouseButton::LEFT, MouseButtonMask::NONE, Key::NONE);
		CHECK(log.take() == "entered:apple exited dropped:apple(5.0, 0.0) ended");
		CHECK(root->gui_is_drag_successful());
		CHECK_FALSE(arrow->is_visible());
	}

	SUBCASE("What it does not take, and a check that changes its mind") {
		source->offered = "pear";
		SEND_GUI_MOUSE_BUTTON_EVENT(Point2i(50, 50), MouseButton::LEFT, MouseButtonMask::LEFT, Key::NONE);
		SEND_GUI_MOUSE_MOTION_EVENT(Point2i(70, 50), MouseButtonMask::LEFT, Key::NONE);
		SEND_GUI_MOUSE_MOTION_EVENT(Point2i(400, 100), MouseButtonMask::LEFT, Key::NONE);
		CHECK_FALSE(arrow->is_visible());
		SEND_GUI_MOUSE_BUTTON_RELEASED_EVENT(Point2i(400, 100), MouseButton::LEFT, MouseButtonMask::NONE, Key::NONE);
		CHECK_FALSE(root->gui_is_drag_successful());
		CHECK(log.take() == "");

		source->offered = "apple";
		log.takes = false;
		SEND_GUI_MOUSE_BUTTON_EVENT(Point2i(50, 50), MouseButton::LEFT, MouseButtonMask::LEFT, Key::NONE);
		SEND_GUI_MOUSE_MOTION_EVENT(Point2i(70, 50), MouseButtonMask::LEFT, Key::NONE);
		CHECK(log.take() == "");
		log.takes = true;
		SceneTree::get_singleton()->process(0.01);
		CHECK(log.take() == "started:apple");
		SEND_GUI_MOUSE_MOTION_EVENT(Point2i(400, 100), MouseButtonMask::LEFT, Key::NONE);
		log.takes = false;
		SceneTree::get_singleton()->process(0.01);
		CHECK(log.take() == "entered:apple exited ended");
		SEND_GUI_MOUSE_BUTTON_RELEASED_EVENT(Point2i(400, 100), MouseButton::LEFT, MouseButtonMask::NONE, Key::NONE);
		CHECK_FALSE(root->gui_is_drag_successful());
	}

	SUBCASE("It stays out of the way of clicks and of drags it does not take") {
		CHECK(root->gui_find_control(Point2(400, 100)) == nullptr);
		DragControl *behind = memnew(DragControl);
		behind->set_position(Vector2(350, 50));
		behind->set_size(Vector2(100, 100));
		behind->accepts = "pear";
		source->offered = "pear";
		hud->add_child(behind);
		hud->set_layer(-1);
		CHECK(root->gui_find_control(Point2(400, 100)) == behind);
		SEND_GUI_MOUSE_BUTTON_EVENT(Point2i(50, 50), MouseButton::LEFT, MouseButtonMask::LEFT, Key::NONE);
		SEND_GUI_MOUSE_MOTION_EVENT(Point2i(70, 50), MouseButtonMask::LEFT, Key::NONE);
		SEND_GUI_MOUSE_MOTION_EVENT(Point2i(400, 100), MouseButtonMask::LEFT, Key::NONE);
		SEND_GUI_MOUSE_BUTTON_RELEASED_EVENT(Point2i(400, 100), MouseButton::LEFT, MouseButtonMask::NONE, Key::NONE);
		CHECK(behind->received == Variant("pear"));
	}

	SUBCASE("Disabled, hidden, or with no shape") {
		CHECK(zone->accepts("apple"));
		zone->set_disabled(true);
		CHECK_FALSE(zone->accepts("apple"));
		zone->set_disabled(false);
		zone->hide();
		CHECK_FALSE(zone->accepts("apple"));
		zone->show();
		zone->set_shape(Ref<Shape2D>());
		CHECK_FALSE(zone->accepts("apple"));
		CHECK(zone->get_configuration_warnings().size() == 1);
	}

	SUBCASE("The highlight while it is over") {
		zone->set_highlight_when(DropZone2D::HIGHLIGHT_WHEN_OVER);
		SEND_GUI_MOUSE_BUTTON_EVENT(Point2i(50, 50), MouseButton::LEFT, MouseButtonMask::LEFT, Key::NONE);
		SEND_GUI_MOUSE_MOTION_EVENT(Point2i(70, 50), MouseButtonMask::LEFT, Key::NONE);
		CHECK_FALSE(arrow->is_visible());
		SEND_GUI_MOUSE_MOTION_EVENT(Point2i(400, 100), MouseButtonMask::LEFT, Key::NONE);
		CHECK(arrow->is_visible());
		root->gui_cancel_drag();
		CHECK_FALSE(arrow->is_visible());
		SEND_GUI_MOUSE_BUTTON_RELEASED_EVENT(Point2i(400, 100), MouseButton::LEFT, MouseButtonMask::NONE, Key::NONE);
	}

	memdelete(zone);
	memdelete(hud);
	root->set_canvas_transform(canvas_before);
}
#endif // PHYSICS_2D_DISABLED

TEST_CASE("[SceneTree][Node2D] Pointer input: the spatial index for many targets") {
	Window *root = SceneTree::get_singleton()->get_root();
	SEND_GUI_MOUSE_MOTION_EVENT(Point2i(900, 500), MouseButtonMask::NONE, Key::NONE);
	Node2D *holder = memnew(Node2D);
	root->add_child(holder);
	Vector<DragNode2D *> grid;
	// 10 x 10 cells of 20 x 20, 40 apart.
	for (int y = 0; y < 10; y++) {
		for (int x = 0; x < 10; x++) {
			DragNode2D *n = _make_drag_node(vformat("n%d_%d", x, y), Rect2(x * 40, y * 40, 20, 20));
			holder->add_child(n);
			grid.push_back(n);
		}
	}
	auto settle = [&]() {
		for (int i = 0; i < 4; i++) {
			SEND_GUI_MOUSE_MOTION_EVENT(Point2i(900, 500 + i), MouseButtonMask::NONE, Key::NONE);
		}
	};
	settle();
	CHECK(root->pointer2d_get_indexed_count() == 100);
	CHECK(root->pointer_find_node_2d(Vector2(45, 85)) == grid[2 * 10 + 1]);
	CHECK(root->pointer_find_node_2d(Vector2(30, 30)) == nullptr);

	SUBCASE("A target that moves is found at once, and goes back into the index when it keeps still") {
		DragNode2D *n = grid[0];
		n->set_position(Vector2(500, 500));
		CHECK(root->pointer2d_get_indexed_count() == 99);
		CHECK(root->pointer_find_node_2d(Vector2(505, 505)) == n);
		CHECK(root->pointer_find_node_2d(Vector2(5, 5)) == nullptr);
		settle();
		CHECK(root->pointer2d_get_indexed_count() == 100);
		CHECK(root->pointer_find_node_2d(Vector2(505, 505)) == n);
		// Moving the parent moves every child's bounds.
		holder->set_position(Vector2(1000, 0));
		CHECK(root->pointer_find_node_2d(Vector2(1045, 85)) == grid[2 * 10 + 1]);
		settle();
		CHECK(root->pointer_find_node_2d(Vector2(1045, 85)) == grid[2 * 10 + 1]);
		CHECK(root->pointer_find_node_2d(Vector2(45, 85)) == nullptr);
	}

	SUBCASE("A bigger rectangle is hit at once") {
		DragNode2D *n = grid[0];
		n->set_layout_box_size(Vector2(35, 35));
		CHECK(root->pointer_find_node_2d(Vector2(30, 30)) == n);
		settle();
		CHECK(root->pointer_find_node_2d(Vector2(30, 30)) == n);
	}

	SUBCASE("Targets on a canvas layer are found through the layer's transform, which may change freely") {
		CanvasLayer *layer = memnew(CanvasLayer);
		root->add_child(layer);
		DragNode2D *n = grid[5];
		n->reparent(layer, false);
		layer->set_offset(Vector2(0, 600));
		settle();
		CHECK(root->pointer2d_get_indexed_count() == 100);
		CHECK(root->pointer_find_node_2d(Vector2(205, 605)) == n);
		layer->set_offset(Vector2(0, 700));
		CHECK(root->pointer_find_node_2d(Vector2(205, 705)) == n);
		CHECK(root->pointer_find_node_2d(Vector2(205, 605)) == nullptr);
		memdelete(layer);
	}

	SUBCASE("Freeing targets keeps the index consistent") {
		for (int i = 0; i < 60; i++) {
			memdelete(grid[i * 3 % 100 == 0 ? i : (i * 7) % 100]);
			grid.write[i * 3 % 100 == 0 ? i : (i * 7) % 100] = nullptr;
		}
		settle();
		for (int i = 0; i < 100; i++) {
			const Vector2 center(i % 10 * 40 + 10, i / 10 * 40 + 10);
			CHECK(root->pointer_find_node_2d(center) == grid[i]);
		}
	}

	memdelete(holder);
	CHECK(root->pointer2d_get_indexed_count() == 0);
}

static Control *_make_z_control(Node *p_parent, const String &p_name, const Rect2 &p_rect) {
	Control *c = memnew(Control);
	c->set_name(p_name);
	c->set_position(p_rect.position);
	c->set_size(p_rect.size);
	p_parent->add_child(c);
	return c;
}

TEST_CASE("[SceneTree][Viewport][Control] Clicks follow z_index (gui/common/input_follows_z_index)") {
	Window *root = SceneTree::get_singleton()->get_root();
	const Variant old_setting = ProjectSettings::get_singleton()->get_setting("gui/common/input_follows_z_index");
	Control *base = memnew(Control);
	base->set_size(Size2(400, 400));
	base->set_mouse_filter(Control::MOUSE_FILTER_IGNORE);
	root->add_child(base);
	Control *a = _make_z_control(base, "a", Rect2(0, 0, 100, 100));
	Control *b = _make_z_control(base, "b", Rect2(0, 0, 100, 100));
	a->set_z_index(1); // Drawn over b, though b comes later in the tree.

	SUBCASE("Off: the tree decides, as in official Godot") {
		ProjectSettings::get_singleton()->set_setting("gui/common/input_follows_z_index", false);
		CHECK(root->gui_find_control(Point2(50, 50)) == b);
	}

	SUBCASE("On: the Control drawn on top gets the click") {
		ProjectSettings::get_singleton()->set_setting("gui/common/input_follows_z_index", true);
		CHECK(root->gui_find_control(Point2(50, 50)) == a);
		a->set_z_index(0);
		CHECK(root->gui_find_control(Point2(50, 50)) == b);
		a->set_z_index(1);
		CHECK(root->gui_find_control(Point2(50, 50)) == a);
		a->hide();
		CHECK(root->gui_find_control(Point2(50, 50)) == b);
		a->show();
		a->set_mouse_filter(Control::MOUSE_FILTER_IGNORE);
		CHECK(root->gui_find_control(Point2(50, 50)) == b);
		a->set_mouse_filter(Control::MOUSE_FILTER_STOP);
		// Leaving the tree and coming back keeps the viewport's list right.
		base->remove_child(a);
		CHECK(root->gui_find_control(Point2(50, 50)) == b);
		base->add_child(a);
		CHECK(root->gui_find_control(Point2(50, 50)) == a);
		CHECK(root->gui_find_control(Point2(150, 150)) == nullptr);
		// z_as_relative off puts it at its own z, whatever the parent's.
		base->set_z_index(-5);
		CHECK(root->gui_find_control(Point2(50, 50)) == a);
		a->set_z_as_relative(false);
		a->set_z_index(-10);
		CHECK(root->gui_find_control(Point2(50, 50)) == b);
		base->set_z_index(0);
	}

	SUBCASE("A child drawn behind its parent loses to it") {
		a->set_z_index(0);
		Control *d = _make_z_control(b, "d", Rect2(0, 0, 100, 100));
		d->set_z_index(-1);
		ProjectSettings::get_singleton()->set_setting("gui/common/input_follows_z_index", false);
		CHECK(root->gui_find_control(Point2(50, 50)) == d);
		ProjectSettings::get_singleton()->set_setting("gui/common/input_follows_z_index", true);
		CHECK(root->gui_find_control(Point2(50, 50)) == b);
	}

	SUBCASE("A Control that clips its contents still clips a raised child") {
		ProjectSettings::get_singleton()->set_setting("gui/common/input_follows_z_index", true);
		Control *clipper = _make_z_control(base, "clipper", Rect2(200, 200, 50, 50));
		clipper->set_clip_contents(true);
		Control *r = _make_z_control(clipper, "r", Rect2(0, 0, 100, 100));
		r->set_z_index(5);
		CHECK(root->gui_find_control(Point2(240, 240)) == r);
		CHECK(root->gui_find_control(Point2(280, 280)) == nullptr);
	}

	SUBCASE("A Control under a Node2D with a z_index of its own, between Controls") {
		a->set_z_index(0);
		Node2D *holder = memnew(Node2D);
		holder->set_z_index(3);
		base->add_child(holder);
		base->move_child(holder, 0);
		Control *e = _make_z_control(holder, "e", Rect2(0, 0, 100, 100));
		ProjectSettings::get_singleton()->set_setting("gui/common/input_follows_z_index", false);
		CHECK(root->gui_find_control(Point2(50, 50)) == b);
		ProjectSettings::get_singleton()->set_setting("gui/common/input_follows_z_index", true);
		CHECK(root->gui_find_control(Point2(50, 50)) == e);
		holder->set_z_index(0);
		CHECK(root->gui_find_control(Point2(50, 50)) == b);
	}

	SUBCASE("A real click goes to the Control on top") {
		ProjectSettings::get_singleton()->set_setting("gui/common/input_follows_z_index", true);
		static Vector<String> pressed;
		pressed.clear();
		a->connect(SceneStringName(gui_input), callable_mp_static(+[](const Ref<InputEvent> &p_event, const String &p_name) {
			if (Ref<InputEventMouseButton>(p_event).is_valid() && p_event->is_pressed()) {
				pressed.push_back(p_name);
			}
		}).bind("a"));
		b->connect(SceneStringName(gui_input), callable_mp_static(+[](const Ref<InputEvent> &p_event, const String &p_name) {
			if (Ref<InputEventMouseButton>(p_event).is_valid() && p_event->is_pressed()) {
				pressed.push_back(p_name);
			}
		}).bind("b"));
		SEND_GUI_MOUSE_BUTTON_EVENT(Point2i(50, 50), MouseButton::LEFT, MouseButtonMask::LEFT, Key::NONE);
		SEND_GUI_MOUSE_BUTTON_RELEASED_EVENT(Point2i(50, 50), MouseButton::LEFT, MouseButtonMask::NONE, Key::NONE);
		CHECK(pressed == Vector<String>({ "a" }));
	}

	memdelete(base);
	ProjectSettings::get_singleton()->set_setting("gui/common/input_follows_z_index", old_setting);
}

TEST_CASE("[SceneTree][Node2D] Focus moves between Node2Ds and Controls") {
	Window *root = SceneTree::get_singleton()->get_root();
	Node *holder = memnew(Node);
	root->add_child(holder);
	auto make_control = [&](const String &p_name, const Rect2 &p_rect, Node *p_parent) {
		Control *c = _make_z_control(p_parent, p_name, p_rect);
		c->set_focus_mode(Control::FOCUS_ALL);
		return c;
	};
	auto make_node = [&](const String &p_name, const Rect2 &p_rect, Node *p_parent) {
		DragNode2D *n = _make_drag_node(p_name, p_rect);
		n->set_input_focus_mode(Control::FOCUS_ALL);
		p_parent->add_child(n);
		return n;
	};

	SUBCASE("By direction, both ways, to whichever is nearer") {
		Control *c1 = make_control("c1", Rect2(0, 0, 50, 50), holder);
		DragNode2D *n = make_node("n", Rect2(150, 0, 50, 50), holder);
		Control *c2 = make_control("c2", Rect2(300, 0, 50, 50), holder);
		c1->grab_focus();
		SEND_GUI_ACTION("ui_right");
		CHECK(n->has_input_focus());
		CHECK_FALSE(c1->has_focus());
		SEND_GUI_ACTION("ui_right");
		CHECK(c2->has_focus());
		CHECK_FALSE(n->has_input_focus());
		SEND_GUI_ACTION("ui_left");
		CHECK(n->has_input_focus());
		SEND_GUI_ACTION("ui_left");
		CHECK(c1->has_focus());
	}

	SUBCASE("Next and previous in tree order, wrapping around") {
		Control *c1 = make_control("c1", Rect2(0, 0, 50, 50), holder);
		DragNode2D *n = make_node("n", Rect2(0, 100, 50, 50), holder);
		Control *c2 = make_control("c2", Rect2(0, 200, 50, 50), holder);
		c1->grab_focus();
		SEND_GUI_ACTION("ui_focus_next");
		CHECK(n->has_input_focus());
		SEND_GUI_ACTION("ui_focus_next");
		CHECK(c2->has_focus());
		SEND_GUI_ACTION("ui_focus_next");
		CHECK(c1->has_focus());
		SEND_GUI_ACTION("ui_focus_prev");
		CHECK(c2->has_focus());
		SEND_GUI_ACTION("ui_focus_prev");
		CHECK(n->has_input_focus());
	}

	SUBCASE("Not into another canvas by itself, but a neighbor path crosses anywhere") {
		CanvasLayer *layer = memnew(CanvasLayer);
		holder->add_child(layer);
		Control *hud = make_control("hud", Rect2(200, 0, 50, 50), layer);
		DragNode2D *n = make_node("n", Rect2(0, 0, 50, 50), holder);
		n->grab_input_focus();
		SEND_GUI_ACTION("ui_right");
		CHECK(n->has_input_focus());
		SEND_GUI_ACTION("ui_focus_next");
		CHECK(n->has_input_focus());
		hud->grab_focus();
		SEND_GUI_ACTION("ui_left");
		CHECK(hud->has_focus());

		n->set_input_focus_neighbor(SIDE_RIGHT, n->get_path_to(hud));
		hud->set_focus_neighbor(SIDE_LEFT, hud->get_path_to(n));
		hud->set_focus_next(hud->get_path_to(n));
		n->grab_input_focus();
		SEND_GUI_ACTION("ui_right");
		CHECK(hud->has_focus());
		ERR_PRINT_OFF; // A Node2D neighbor is no error (it used to be "not a control").
		SEND_GUI_ACTION("ui_left");
		ERR_PRINT_ON;
		CHECK(n->has_input_focus());
		hud->grab_focus();
		SEND_GUI_ACTION("ui_focus_next");
		CHECK(n->has_input_focus());
		CHECK(hud->find_valid_focus_neighbor(SIDE_LEFT) == nullptr);
	}

	memdelete(holder);
}

} // namespace TestNode2D
