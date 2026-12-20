/**************************************************************************/
/*  walk_2d.h                                                             */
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

#include "core/math/a_star_grid_2d.h"
#include "core/object/ref_counted.h"
#include "core/templates/local_vector.h"

class Node2D;

// What Node2D.walk_to() returns: a walk along a route, at a speed. One at a time for a node.
class Walk2D : public RefCounted {
	GDCLASS(Walk2D, RefCounted);

public:
	enum Status {
		STATUS_WALKING,
		STATUS_ARRIVED,
		STATUS_NO_ROUTE,
		STATUS_CANCELLED,
	};

private:
	static LocalVector<Ref<Walk2D>> active;

	ObjectID node_id;
	ObjectID target_id;
	bool target_is_node = false;
	Vector2 target;

	real_t speed = 100;
	real_t stop_distance = 0;
	bool partial = false;
	uint32_t navigation_layers = 1;
	Ref<AStarGrid2D> grid;
	bool straight = false;
	PackedVector2Array given_path;

	Vector<Vector2> route;
	int next = 0;
	Vector2 planned_for;
	double since_planned = 0;
	bool planned = false;
	double waited = 0;
	Vector2 direction;
	Status status = STATUS_WALKING;

	static Vector2i _cell_at(const AStarGrid2D &p_grid, const Vector2 &p_position);
	static bool _is_clear(AStarGrid2D &p_grid, const Vector2i &p_from, const Vector2i &p_to);
	bool _plan(const Vector2 &p_from, const Vector2 &p_to);
	bool _is_waiting_for_map() const;
	void _end(Status p_status);
	void _advance(double p_delta);

protected:
	static void _bind_methods();

public:
	static Ref<Walk2D> start(Node2D *p_node, const Variant &p_target, const Dictionary &p_options);
	static Ref<Walk2D> get_walk_of(const Node2D *p_node);
	static void process_all(double p_delta);
	static void finalize();

	// The route over a grid's free cells, with the corners a straight line can cut taken out.
	static Vector<Vector2> find_grid_route(const Ref<AStarGrid2D> &p_grid, const Vector2 &p_from, const Vector2 &p_to, bool p_partial, bool &r_reaches);

	Status get_status() const { return status; }
	bool is_walking() const { return status == STATUS_WALKING; }
	Vector2 get_direction() const { return direction; }
	PackedVector2Array get_route() const;
	real_t get_remaining_distance() const;
	void set_speed(real_t p_speed) { speed = MAX(p_speed, (real_t)0); }
	real_t get_speed() const { return speed; }
	void cancel();
};

VARIANT_ENUM_CAST(Walk2D::Status);
