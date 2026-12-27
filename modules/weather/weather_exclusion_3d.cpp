/**************************************************************************/
/*  weather_exclusion_3d.cpp                                              */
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

#ifndef _3D_DISABLED

#include "weather_exclusion_3d.h"

#include "core/object/class_db.h"

LocalVector<WeatherExclusion3D *> WeatherExclusion3D::instances;

void WeatherExclusion3D::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_ENTER_TREE: {
			instances.push_back(this);
		} break;
		case NOTIFICATION_EXIT_TREE: {
			instances.erase(this);
		} break;
		default:
			break;
	}
}

void WeatherExclusion3D::set_size(const Vector3 &p_size) {
	size = p_size.max(Vector3(0.01f, 0.01f, 0.01f));
}

Vector3 WeatherExclusion3D::get_size() const {
	return size;
}

void WeatherExclusion3D::set_edge_fade(float p_metres) {
	edge_fade = MAX(p_metres, 0.0f);
}

float WeatherExclusion3D::get_edge_fade() const {
	return edge_fade;
}

Transform3D WeatherExclusion3D::get_volume_transform() const {
	const Transform3D global = get_global_transform();
	const Vector3 scale = global.basis.get_scale_abs();
	Basis basis = global.basis.orthonormalized();
	basis.scale_local(size * 0.5f * scale);
	return Transform3D(basis, global.origin);
}

bool WeatherExclusion3D::has_point(const Vector3 &p_world_position) const {
	const Vector3 local = get_volume_transform().affine_inverse().xform(p_world_position);
	return Math::abs(local.x) <= 1.0f && Math::abs(local.y) <= 1.0f && Math::abs(local.z) <= 1.0f;
}

void WeatherExclusion3D::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_size", "size"), &WeatherExclusion3D::set_size);
	ClassDB::bind_method(D_METHOD("get_size"), &WeatherExclusion3D::get_size);
	ClassDB::bind_method(D_METHOD("set_edge_fade", "metres"), &WeatherExclusion3D::set_edge_fade);
	ClassDB::bind_method(D_METHOD("get_edge_fade"), &WeatherExclusion3D::get_edge_fade);
	ClassDB::bind_method(D_METHOD("has_point", "world_position"), &WeatherExclusion3D::has_point);

	ADD_PROPERTY(PropertyInfo(Variant::VECTOR3, "size", PROPERTY_HINT_RANGE, "0.01,100,0.01,or_greater,suffix:m"), "set_size", "get_size");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "edge_fade", PROPERTY_HINT_RANGE, "0,5,0.01,or_greater,suffix:m"), "set_edge_fade", "get_edge_fade");
}

#endif // _3D_DISABLED
