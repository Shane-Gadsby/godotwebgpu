/**************************************************************************/
/*  buoyancy_common.h                                                     */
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

#include "core/math/vector3.h"
#include "core/object/object.h"
#include "scene/main/node.h"

class WaterSurface3D;
class RigidBody3D;
class PhysicsDirectBodyState3D;

// What the buoyancy, ship and swim nodes share: finding the sea they float on and asking "how high is the water here"
// the same way, with a flat plane when the scene has no WaterSurface3D.
namespace BuoyancyCommon {

// The water that p_path names (relative to p_from), or when that is empty or wrong the first WaterSurface3D in the
// scene (searched at most once a second, the result cached in r_cache). Null when the scene has none.
WaterSurface3D *find_water(Node *p_from, const NodePath &p_path, ObjectID &r_cache, uint64_t &r_last_search_msec);

// The height of the water surface at a world position: the waves of p_water, or the flat p_fallback_level without one.
float water_height_at(WaterSurface3D *p_water, const Vector3 &p_world_position, float p_fallback_level);

// The centre of mass of a rigid body in world space, for any physics engine (the body's own property is only set in
// custom mode; the direct state knows the automatic one).
Vector3 get_center_of_mass_world(RigidBody3D *p_body);

} // namespace BuoyancyCommon
