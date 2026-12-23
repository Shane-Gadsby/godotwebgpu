/**************************************************************************/
/*  buoyancy_common.cpp                                                   */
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

#ifndef _3D_DISABLED // it finds a WaterSurface3D, a 3D node: a build without 3D has none

#include "buoyancy_common.h"

#include "core/os/os.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"

#include "modules/water/water_surface_3d.h"

#ifndef PHYSICS_3D_DISABLED
#include "scene/3d/physics/rigid_body_3d.h"
#include "servers/physics_3d/physics_server_3d.h"
#endif

WaterSurface3D *BuoyancyCommon::find_water(Node *p_from, const NodePath &p_path, ObjectID &r_cache, uint64_t &r_last_search_msec) {
	if (!p_from || !p_from->is_inside_tree()) {
		return nullptr;
	}
	if (!p_path.is_empty()) {
		return Object::cast_to<WaterSurface3D>(p_from->get_node_or_null(p_path));
	}
	WaterSurface3D *cached = r_cache.is_valid() ? ObjectDB::get_instance<WaterSurface3D>(r_cache) : nullptr;
	if (cached && cached->is_inside_tree()) {
		return cached;
	}
	const uint64_t now = OS::get_singleton()->get_ticks_msec();
	if (r_last_search_msec != 0 && now - r_last_search_msec < 1000) {
		return nullptr;
	}
	r_last_search_msec = MAX(now, (uint64_t)1);
	r_cache = ObjectID();
	SceneTree *tree = p_from->get_tree();
	Window *root = tree ? tree->get_root() : nullptr;
	if (!root) {
		return nullptr;
	}
	TypedArray<Node> found = root->find_children("*", "WaterSurface3D", true, false);
	if (found.is_empty()) {
		return nullptr;
	}
	WaterSurface3D *water = Object::cast_to<WaterSurface3D>((Object *)found[0]);
	if (water) {
		r_cache = water->get_instance_id();
	}
	return water;
}

float BuoyancyCommon::water_height_at(WaterSurface3D *p_water, const Vector3 &p_world_position, float p_fallback_level) {
	return p_water ? p_water->get_height_at(p_world_position) : p_fallback_level;
}

#ifndef PHYSICS_3D_DISABLED
Vector3 BuoyancyCommon::get_center_of_mass_world(RigidBody3D *p_body) {
	PhysicsServer3D *ps = PhysicsServer3D::get_singleton();
	PhysicsDirectBodyState3D *state = ps ? ps->body_get_direct_state(p_body->get_rid()) : nullptr;
	if (state) {
		return p_body->get_global_position() + state->get_center_of_mass();
	}
	return p_body->to_global(p_body->get_center_of_mass());
}
#endif

#endif // _3D_DISABLED
