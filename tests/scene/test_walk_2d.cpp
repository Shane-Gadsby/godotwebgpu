/**************************************************************************/
/*  test_walk_2d.cpp                                                      */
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

TEST_FORCE_LINK(test_walk_2d)

#include "core/math/a_star_grid_2d.h"
#include "core/math/random_pcg.h"
#include "scene/2d/node_2d.h"
#include "scene/2d/walk_2d.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
#include "tests/signal_watcher.h"

namespace TestWalk2D {

// 20 x 20 cells of 10 pixels with a wall at x = 10 that leaves y = 0 free.
static Ref<AStarGrid2D> walled(bool p_closed = false) {
	Ref<AStarGrid2D> grid;
	grid.instantiate();
	grid->set_region(Rect2i(0, 0, 20, 20));
	grid->set_cell_size(Size2(10, 10));
	grid->set_diagonal_mode(AStarGrid2D::DIAGONAL_MODE_ONLY_IF_NO_OBSTACLES);
	grid->update();
	grid->fill_solid_region(p_closed ? Rect2i(10, 0, 1, 20) : Rect2i(10, 1, 1, 19));
	return grid;
}

TEST_CASE("[SceneTree][Walk2D] walk_to: straight, at a speed, with its direction, and sent elsewhere") {
	Node2D *parent = memnew(Node2D);
	parent->set_position(Vector2(500, 0));
	Node2D *node = memnew(Node2D);
	parent->add_child(node);
	SceneTree::get_singleton()->get_root()->add_child(parent);
	node->set_global_position(Vector2(0, 0));

	Dictionary o;
	o["speed"] = 50;
	Ref<Walk2D> walk = node->walk_to(Vector2(100, 0), o);
	REQUIRE(walk.is_valid());
	SIGNAL_WATCH(*walk, "finished");
	SIGNAL_WATCH(*walk, "direction_changed");
	CHECK(node->get_walk() == walk);
	Walk2D::process_all(1);
	CHECK(node->get_global_position().is_equal_approx(Vector2(50, 0)));
	CHECK(walk->get_remaining_distance() == doctest::Approx(50));
	CHECK(walk->get_direction() == Vector2(1, 0));
	SIGNAL_CHECK("direction_changed", { { Vector2(1, 0) } });
	SIGNAL_CHECK_FALSE("finished");

	SUBCASE("It arrives") {
		Walk2D::process_all(1);
		CHECK(node->get_global_position().is_equal_approx(Vector2(100, 0)));
		SIGNAL_CHECK("finished", { { true } });
		SIGNAL_CHECK("direction_changed", { { Vector2() } });
		CHECK(walk->get_status() == Walk2D::STATUS_ARRIVED);
		CHECK(node->get_walk().is_null());
	}
	SUBCASE("Sent elsewhere") {
		Ref<Walk2D> other = node->walk_to(Vector2(50, 100), o);
		SIGNAL_CHECK("finished", { { false } });
		Walk2D::process_all(1);
		CHECK(node->get_global_position().is_equal_approx(Vector2(50, 50)));
		CHECK(node->get_walk() == other);
	}
	SUBCASE("Freed on the way") {
		memdelete(node);
		Walk2D::process_all(0.1);
		SIGNAL_CHECK("finished", { { false } });
	}
	SIGNAL_UNWATCH(*walk, "finished");
	SIGNAL_UNWATCH(*walk, "direction_changed");
	memdelete(parent);
	Walk2D::process_all(0);
}

TEST_CASE("[SceneTree][Walk2D] walk_to: round a wall on an AStarGrid2D, and no way there") {
	Node2D *node = memnew(Node2D);
	SceneTree::get_singleton()->get_root()->add_child(node);
	node->set_global_position(Vector2(52, 101));
	Dictionary o;
	o["speed"] = 10;

	SUBCASE("Through the gap, with few corners, to the exact spot") {
		Ref<AStarGrid2D> grid = walled();
		o["route"] = grid;
		Ref<Walk2D> walk = node->walk_to(Vector2(153, 99), o);
		Walk2D::process_all(0.01);
		const PackedVector2Array route = walk->get_route();
		CHECK(route.size() <= 4);
		CHECK(route[route.size() - 1].is_equal_approx(Vector2(153, 99)));
		bool through_wall = false;
		for (int i = 0; i < 1000 && walk->is_walking(); i++) {
			Walk2D::process_all(0.1);
			const Vector2i cell = Vector2i((node->get_global_position() / 10).round());
			through_wall = through_wall || (grid->is_in_boundsv(cell) && grid->is_point_solid(cell));
		}
		CHECK_FALSE(through_wall);
		CHECK(node->get_global_position().is_equal_approx(Vector2(153, 99)));
	}
	SUBCASE("Walled in") {
		o["route"] = walled(true);
		Ref<Walk2D> walk = node->walk_to(Vector2(153, 99), o);
		SIGNAL_WATCH(*walk, "finished");
		SIGNAL_CHECK_FALSE("finished"); // Not before it can be awaited.
		Walk2D::process_all(0.1);
		CHECK(walk->get_status() == Walk2D::STATUS_NO_ROUTE);
		SIGNAL_CHECK("finished", { { false } });
		SIGNAL_UNWATCH(*walk, "finished");
		CHECK(node->get_global_position().is_equal_approx(Vector2(52, 101)));
		o["partial"] = true; // As near as it gets.
		walk = node->walk_to(Vector2(153, 99), o);
		Walk2D::process_all(100);
		CHECK(node->get_global_position().x == doctest::Approx(90));
	}
	SUBCASE("No leg touches a blocked cell, not even at its corner") {
		RandomPCG rng(7);
		int legs = 0;
		for (int round = 0; round < 60; round++) {
			Ref<AStarGrid2D> grid;
			grid.instantiate();
			grid->set_region(Rect2i(0, 0, 12, 12));
			grid->set_cell_size(Size2(1, 1));
			grid->set_diagonal_mode(AStarGrid2D::DIAGONAL_MODE_ONLY_IF_NO_OBSTACLES);
			grid->update();
			LocalVector<Vector2i> solid;
			for (int i = 0; i < 30; i++) {
				const Vector2i cell(rng.rand(12), rng.rand(12));
				grid->set_point_solid(cell);
				solid.push_back(cell);
			}
			Vector2 from(rng.rand(12), rng.rand(12));
			const Vector2 to(rng.rand(12), rng.rand(12));
			if (grid->is_point_solid(from) || grid->is_point_solid(to)) {
				continue;
			}
			bool reaches = false;
			const Vector<Vector2> route = Walk2D::find_grid_route(grid, from, to, false, reaches);
			bool touched = false;
			for (const Vector2 &end : route) {
				legs++;
				for (int i = 0; i <= 1000; i++) {
					const Vector2 at = from.lerp(end, i / 1000.0);
					for (const Vector2i &cell : solid) {
						const Vector2 away = (at - Vector2(cell)).abs();
						touched = touched || MAX(away.x, away.y) < 0.52;
					}
				}
				from = end;
			}
			CHECK_MESSAGE(!touched, "round ", round);
		}
		CHECK(legs > 60);
	}
	SUBCASE("Isometric cells are found too") {
		for (const AStarGrid2D::CellShape shape : { AStarGrid2D::CELL_SHAPE_ISOMETRIC_RIGHT, AStarGrid2D::CELL_SHAPE_ISOMETRIC_DOWN }) {
			Ref<AStarGrid2D> grid;
			grid.instantiate();
			grid->set_cell_shape(shape);
			grid->set_cell_size(Size2(32, 16));
			grid->set_region(Rect2i(0, 0, 8, 8));
			grid->update();
			bool reaches = false;
			const Vector<Vector2> route = Walk2D::find_grid_route(grid, grid->get_point_position(Vector2i(1, 2)), grid->get_point_position(Vector2i(6, 5)), false, reaches);
			CHECK(reaches);
			REQUIRE(!route.is_empty());
			CHECK(route[route.size() - 1].is_equal_approx(grid->get_point_position(Vector2i(6, 5))));
		}
	}
	SUBCASE("After a node that moves, stopping short of it") {
		Node2D *goal = memnew(Node2D);
		SceneTree::get_singleton()->get_root()->add_child(goal);
		goal->set_position(Vector2(152, 101));
		o["stop_distance"] = 20;
		o["speed"] = 100;
		Ref<Walk2D> walk = node->walk_to(goal, o);
		Walk2D::process_all(0.5);
		goal->set_position(Vector2(102, 201));
		for (int i = 0; i < 100 && walk->is_walking(); i++) {
			Walk2D::process_all(0.05);
		}
		CHECK(walk->get_status() == Walk2D::STATUS_ARRIVED);
		CHECK(node->get_global_position().distance_to(Vector2(102, 201)) == doctest::Approx(20).epsilon(0.01));
		memdelete(goal);
	}
	SUBCASE("Given points") {
		o["route"] = PackedVector2Array({ Vector2(52, 151), Vector2(102, 151) });
		o["speed"] = 100;
		node->walk_to(Vector2(102, 101), o);
		Walk2D::process_all(0.75);
		CHECK(node->get_global_position().is_equal_approx(Vector2(77, 151)));
		Walk2D::process_all(1);
		CHECK(node->get_global_position().is_equal_approx(Vector2(102, 101)));
	}
	memdelete(node);
	Walk2D::process_all(0);
}

} // namespace TestWalk2D
