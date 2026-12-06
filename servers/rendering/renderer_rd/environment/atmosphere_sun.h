/**************************************************************************/
/*  atmosphere_sun.h                                                      */
/**************************************************************************/
/*                         This file is part of:                          */
/*                             GODOT ENGINE                               */
/*                        https://godotengine.org                         */
/**************************************************************************/
/* Copyright (c) 2014-present Godot Engine contributors (see AUTHORS.md). */
/* Copyright (c) 2007-2014 Juan Linietsky, Ariel Manzur.                  */
/*                                                                        */
/* Permission is hereby granted, free of charge, to any person obtaining  */
/* a copy of this software and associated documentation files (the       */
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

namespace RendererRD {

// What the lights need of the atmosphere: how much of a directional light reaches the camera. Plain data, so a
// RenderDataRD can carry it to the light buffers without anything depending on the atmosphere's renderer.
struct AtmosphereSunAttenuation {
	bool active = false;
	// Kilometers.
	float bottom_radius = 6360.0;
	float top_radius = 6460.0;
	float camera_radius = 6360.0;
	float rayleigh_scattering[3] = {};
	float rayleigh_exp_scale = -0.125;
	float mie_extinction[3] = {};
	float mie_exp_scale = -0.8333;
	float ozone_extinction[3] = {};

	// The fraction of a light shining from p_direction_to_light (world space, +Y up) that reaches the camera, per
	// color channel. Zero once the planet is in the way.
	Vector3 transmittance(const Vector3 &p_direction_to_light) const;
};

} // namespace RendererRD
