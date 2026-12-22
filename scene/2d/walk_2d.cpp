/**************************************************************************/
/*  walk_2d.cpp                                                           */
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

#include "walk_2d.h"

#include "core/object/class_db.h"
#include "scene/2d/node_2d.h"
#include "scene/resources/world_2d.h"

#ifndef NAVIGATION_2D_DISABLED
#include "servers/navigation_2d/navigation_server_2d.h"
#endif

LocalVector<Ref<Walk2D>> Walk2D::active;

Vector2i Walk2D::_cell_at(const AStarGrid2D &p_grid, const Vector2 &p_position) {
	const Vector2 cell = p_grid.get_cell_size();
	const Vector2 at = (p_position - p_grid.get_offset()) / cell;
	const Vector2 half = at * 2 - Vector2(1, 1); // isometric cells are placed by half cells
	switch (p_grid.get_cell_shape()) {
		case AStarGrid2D::CELL_SHAPE_ISOMETRIC_RIGHT:
			return Vector2i((Vector2(half.x - half.y, half.x + half.y) * 0.5).round());
		case AStarGrid2D::CELL_SHAPE_ISOMETRIC_DOWN:
			return Vector2i((Vector2(half.x + half.y, half.y - half.x) * 0.5).round());
		default:
			return Vector2i(at.round());
	}
}

// Every cell the straight line touches, if only at a corner, is free: it can be walked without the corners between.
bool Walk2D::_is_clear(AStarGrid2D &p_grid, const Vector2i &p_from, const Vector2i &p_to) {
	const Vector2i n = (p_to - p_from).abs();
	const Vector2i step = (p_to - p_from).sign();
	auto blocked = [&](const Vector2i &p_cell) {
		return !p_grid.is_in_boundsv(p_cell) || p_grid.is_point_solid(p_cell);
	};
	Vector2i at = p_from;
	Vector2i done;
	while (done != n) {
		// Which side of the cell the line leaves by: below 0 the next column, above 0 the next row, 0 exactly the corner.
		const int64_t side = int64_t(1 + 2 * done.x) * n.y - int64_t(1 + 2 * done.y) * n.x;
		if (side == 0 && (blocked(at + Vector2i(step.x, 0)) || blocked(at + Vector2i(0, step.y)))) {
			return false;
		}
		if (side <= 0) {
			at.x += step.x;
			done.x++;
		}
		if (side >= 0) {
			at.y += step.y;
			done.y++;
		}
		if (blocked(at)) {
			return false;
		}
	}
	return true;
}

Vector<Vector2> Walk2D::find_grid_route(const Ref<AStarGrid2D> &p_grid, const Vector2 &p_from, const Vector2 &p_to, bool p_partial, bool &r_reaches) {
	Vector<Vector2> out;
	r_reaches = false;
	AStarGrid2D &grid = **p_grid;
	ERR_FAIL_COND_V_MSG(grid.is_dirty(), out, "walk_to(): the AStarGrid2D has changed. Call update() on it first.");
	const Rect2i region = grid.get_region();
	const Vector2i from = _cell_at(grid, p_from).clamp(region.position, region.get_end() - Vector2i(1, 1));
	const Vector2i wanted = _cell_at(grid, p_to);
	const bool inside = grid.is_in_boundsv(wanted);
	if (!inside && !p_partial) {
		return out;
	}
	const Vector2i to = wanted.clamp(region.position, region.get_end() - Vector2i(1, 1));
	const TypedArray<Vector2i> cells = grid.get_id_path(from, to, p_partial);
	if (cells.is_empty()) {
		return out;
	}
	r_reaches = inside && Vector2i(cells[cells.size() - 1]) == wanted;
	int at = 0;
	while (at < cells.size() - 1) {
		int furthest = cells.size() - 1;
		while (furthest > at + 1 && !_is_clear(grid, cells[at], cells[furthest])) {
			furthest--;
		}
		out.push_back(grid.get_point_position(cells[furthest]));
		at = furthest;
	}
	if (r_reaches) {
		// The exact spot, not the middle of its cell.
		if (!out.is_empty()) {
			out.remove_at(out.size() - 1);
		}
		out.push_back(p_to);
	}
	return out;
}

bool Walk2D::_is_waiting_for_map() const {
#ifndef NAVIGATION_2D_DISABLED
	const Node2D *node = ObjectDB::get_instance<Node2D>(node_id);
	if (grid.is_valid() || straight || !given_path.is_empty()) {
		return false;
	}
	const RID map = node->get_world_2d()->get_navigation_map();
	const NavigationServer2D *server = NavigationServer2D::get_singleton();
	// Regions are there but not put together yet: the first frames of a scene.
	return server->map_get_iteration_id(map) == 0 && !server->map_get_regions(map).is_empty();
#else
	return false;
#endif
}

bool Walk2D::_plan(const Vector2 &p_from, const Vector2 &p_to) {
	planned = true;
	planned_for = p_to;
	since_planned = 0;
	next = 0;
	route.clear();
	if (!given_path.is_empty()) {
		route = given_path;
		return true;
	}
	if (grid.is_valid()) {
		bool reaches = false;
		route = find_grid_route(grid, p_from, p_to, partial, reaches);
		return reaches || (partial && !route.is_empty());
	}
#ifndef NAVIGATION_2D_DISABLED
	if (!straight) {
		const RID map = ObjectDB::get_instance<Node2D>(node_id)->get_world_2d()->get_navigation_map();
		NavigationServer2D *server = NavigationServer2D::get_singleton();
		if (!server->map_get_regions(map).is_empty()) {
			route = server->map_get_path(map, p_from, p_to, true, navigation_layers);
			if (route.is_empty()) {
				return false;
			}
			// The server goes as near as it can: near enough is a route.
			return partial || route[route.size() - 1].distance_to(p_to) <= MAX(stop_distance, (real_t)2);
		}
	}
#endif
	route.push_back(p_to);
	return true;
}

Ref<Walk2D> Walk2D::start(Node2D *p_node, const Variant &p_target, const Dictionary &p_options) {
	static const Vector<String> known = { "speed", "route", "stop_distance", "partial", "navigation_layers" };
	for (const KeyValue<Variant, Variant> &kv : p_options) {
		if (!known.has(String(kv.key))) {
			WARN_PRINT(vformat("walk_to(): there is no option \"%s\". The options are: %s.", kv.key, String(", ").join(known)));
		}
	}
	ERR_FAIL_COND_V_MSG(!p_node->is_inside_tree(), Ref<Walk2D>(), "walk_to() needs the node inside the scene tree.");
	Ref<Walk2D> walk;
	walk.instantiate();
	Walk2D &w = **walk;
	w.node_id = p_node->get_instance_id();
	if (p_target.get_type() == Variant::VECTOR2 || p_target.get_type() == Variant::VECTOR2I) {
		w.target = p_target;
	} else {
		const Node2D *node = Object::cast_to<Node2D>(p_target.get_validated_object());
		ERR_FAIL_COND_V_MSG(!node || !node->is_inside_tree(), Ref<Walk2D>(), "walk_to(): the target must be a position or a Node2D in the scene tree.");
		w.target_is_node = true;
		w.target_id = node->get_instance_id();
		w.target = node->get_global_position();
	}
	w.speed = p_options.get("speed", 100.0);
	ERR_FAIL_COND_V_MSG(!(w.speed > 0), Ref<Walk2D>(), "walk_to(): the speed must be above 0 pixels a second.");
	w.stop_distance = p_options.get("stop_distance", 0.0);
	w.partial = p_options.get("partial", false);
	w.navigation_layers = p_options.get("navigation_layers", 1);
	const Variant route = p_options.get("route", Variant());
	if (route.get_type() == Variant::OBJECT) {
		w.grid = route;
		ERR_FAIL_COND_V_MSG(w.grid.is_null(), Ref<Walk2D>(), "walk_to(): the route must be an AStarGrid2D, a PackedVector2Array of points, or \"straight\".");
	} else if (route.get_type() == Variant::PACKED_VECTOR2_ARRAY || route.get_type() == Variant::ARRAY) {
		w.given_path = route;
		if (w.given_path.is_empty() || !w.given_path[w.given_path.size() - 1].is_equal_approx(w.target)) {
			w.given_path.push_back(w.target);
		}
	} else if (route.is_string()) {
		ERR_FAIL_COND_V_MSG(String(route) != "straight", Ref<Walk2D>(), "walk_to(): the route must be an AStarGrid2D, a PackedVector2Array of points, or \"straight\".");
		w.straight = true;
	} else {
		ERR_FAIL_COND_V_MSG(route.get_type() != Variant::NIL, Ref<Walk2D>(), "walk_to(): the route must be an AStarGrid2D, a PackedVector2Array of points, or \"straight\".");
	}
	const Ref<Walk2D> before = get_walk_of(p_node);
	if (before.is_valid()) {
		before->cancel(); // Sent elsewhere halfway.
	}
	active.push_back(walk);
	return walk;
}

Ref<Walk2D> Walk2D::get_walk_of(const Node2D *p_node) {
	for (const Ref<Walk2D> &walk : active) {
		if (walk->is_walking() && walk->node_id == p_node->get_instance_id()) {
			return walk;
		}
	}
	return Ref<Walk2D>();
}

void Walk2D::_end(Status p_status) {
	if (status != STATUS_WALKING) {
		return;
	}
	status = p_status;
	if (direction != Vector2()) {
		direction = Vector2();
		emit_signal(SNAME("direction_changed"), direction);
	}
	emit_signal(SNAME("finished"), p_status == STATUS_ARRIVED);
}

void Walk2D::_advance(double p_delta) {
	const Ref<Walk2D> keep(this);
	Node2D *node = ObjectDB::get_instance<Node2D>(node_id);
	if (!node || !node->is_inside_tree()) {
		_end(STATUS_CANCELLED);
		return;
	}
	if (!node->can_process()) {
		return;
	}
	if (target_is_node) {
		const Node2D *goal = ObjectDB::get_instance<Node2D>(target_id);
		if (goal && goal->is_inside_tree()) {
			target = goal->get_global_position();
		}
	}
	Vector2 at = node->get_global_position();
	since_planned += p_delta;
	if (!planned) {
		if (_is_waiting_for_map() && waited < 1) {
			waited += p_delta;
			return;
		}
		if (!_plan(at, target)) {
			_end(STATUS_NO_ROUTE);
			return;
		}
	} else if (target_is_node && given_path.is_empty() && planned_for.distance_squared_to(target) > 16 && since_planned > 0.2) {
		if (!_plan(at, target)) {
			_end(STATUS_NO_ROUTE);
			return;
		}
	} else if (target_is_node && !route.is_empty() && given_path.is_empty() && route[route.size() - 1].is_equal_approx(planned_for)) {
		route.write[route.size() - 1] = target; // Small steps of the target between two plans.
		planned_for = target;
	}

	double left = speed * p_delta;
	const Vector2 before = at;
	bool arrived = false;
	while (left > 0) {
		if (next >= route.size()) {
			arrived = true;
			break;
		}
		// Stop short of the target, not of a corner on the way to it.
		const bool last = next == route.size() - 1;
		const Vector2 way = route[next] - at;
		const real_t distance = way.length();
		const real_t go = last ? MAX((real_t)0, distance - stop_distance) : distance;
		if (go <= left) {
			at = last && stop_distance > 0 ? at + (distance > 0 ? way / distance * go : Vector2()) : route[next];
			left -= go;
			next++;
		} else {
			at += way / distance * left;
			left = 0;
		}
	}
	if (next >= route.size()) {
		arrived = true;
	}
	if (at != before) {
		node->set_global_position(at);
		const Vector2 now = (at - before).normalized();
		if (!now.is_equal_approx(direction)) {
			direction = now;
			emit_signal(SNAME("direction_changed"), direction);
		}
	}
	if (arrived) {
		_end(STATUS_ARRIVED);
	}
}

void Walk2D::process_all(double p_delta) {
	if (likely(active.is_empty())) {
		return;
	}
	const LocalVector<Ref<Walk2D>> now(active);
	for (const Ref<Walk2D> &walk : now) {
		if (walk->is_walking()) {
			walk->_advance(p_delta);
		}
	}
	for (uint32_t i = 0; i < active.size();) {
		if (active[i]->is_walking()) {
			i++;
		} else {
			active.remove_at(i);
		}
	}
}

void Walk2D::finalize() {
	active.clear();
}

PackedVector2Array Walk2D::get_route() const {
	PackedVector2Array out;
	for (int i = next; i < route.size(); i++) {
		out.push_back(route[i]);
	}
	return out;
}

real_t Walk2D::get_remaining_distance() const {
	const Node2D *node = ObjectDB::get_instance<Node2D>(node_id);
	if (!is_walking() || !node || !node->is_inside_tree()) {
		return 0;
	}
	Vector2 at = node->get_global_position();
	real_t sum = 0;
	for (int i = next; i < route.size(); i++) {
		sum += at.distance_to(route[i]);
		at = route[i];
	}
	return MAX((real_t)0, sum - stop_distance);
}

void Walk2D::cancel() {
	_end(STATUS_CANCELLED);
}

void Walk2D::_bind_methods() {
	ClassDB::bind_method(D_METHOD("get_status"), &Walk2D::get_status);
	ClassDB::bind_method(D_METHOD("is_walking"), &Walk2D::is_walking);
	ClassDB::bind_method(D_METHOD("get_direction"), &Walk2D::get_direction);
	ClassDB::bind_method(D_METHOD("get_route"), &Walk2D::get_route);
	ClassDB::bind_method(D_METHOD("get_remaining_distance"), &Walk2D::get_remaining_distance);
	ClassDB::bind_method(D_METHOD("set_speed", "speed"), &Walk2D::set_speed);
	ClassDB::bind_method(D_METHOD("get_speed"), &Walk2D::get_speed);
	ClassDB::bind_method(D_METHOD("cancel"), &Walk2D::cancel);

	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "speed"), "set_speed", "get_speed");
	ADD_PROPERTY_DEFAULT("speed", 100.0); // An abstract class has no instance to read it from.

	ADD_SIGNAL(MethodInfo("direction_changed", PropertyInfo(Variant::VECTOR2, "direction")));
	ADD_SIGNAL(MethodInfo("finished", PropertyInfo(Variant::BOOL, "arrived")));

	BIND_ENUM_CONSTANT(STATUS_WALKING);
	BIND_ENUM_CONSTANT(STATUS_ARRIVED);
	BIND_ENUM_CONSTANT(STATUS_NO_ROUTE);
	BIND_ENUM_CONSTANT(STATUS_CANCELLED);
}
