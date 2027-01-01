/**************************************************************************/
/*  weather_exclusion_3d.h                                                */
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

#include "core/templates/local_vector.h"
#include "scene/3d/node_3d.h"

// A box that rain and wetness stay out of: a room, a porch, the inside of a tunnel. Weather3D collects the ones in its
// world each frame and hands them to the rain shader and to the renderer's wet surfaces, which test against them.
class WeatherExclusion3D : public Node3D {
	GDCLASS(WeatherExclusion3D, Node3D);

	Vector3 size = Vector3(4.0f, 3.0f, 4.0f);
	float edge_fade = 0.0f;

	static LocalVector<WeatherExclusion3D *> instances;

protected:
	void _notification(int p_what);
	static void _bind_methods();

public:
	// The most boxes the shaders test; with more in a world, Weather3D keeps the nearest to the camera.
	static const int MAX_VOLUMES = 32;

	void set_size(const Vector3 &p_size);
	Vector3 get_size() const;
	void set_edge_fade(float p_metres);
	float get_edge_fade() const;

	// The box as a transform that takes the unit cube (-1 to 1) to the world, without shear.
	Transform3D get_volume_transform() const;
	bool has_point(const Vector3 &p_world_position) const;

	static const LocalVector<WeatherExclusion3D *> &get_instances() { return instances; }
};
