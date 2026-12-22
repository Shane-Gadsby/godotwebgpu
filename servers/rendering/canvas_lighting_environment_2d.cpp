/**************************************************************************/
/*  canvas_lighting_environment_2d.cpp                                    */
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

#include "canvas_lighting_environment_2d.h"

#include "core/math/math_funcs.h"
#include "core/variant/variant.h"

CanvasLightingEnvironment2D CanvasLightingEnvironment2D::from_dictionary(const Dictionary &p_settings) {
	CanvasLightingEnvironment2D env;
	env.ambient_occlusion = p_settings.get(String("ambient_occlusion_enabled"), env.ambient_occlusion);
	env.ambient_occlusion_radius = MAX(0.0f, float(p_settings.get(String("ambient_occlusion_radius"), env.ambient_occlusion_radius)));
	env.ambient_occlusion_intensity = CLAMP(float(p_settings.get(String("ambient_occlusion_intensity"), env.ambient_occlusion_intensity)), 0.0f, 1.0f);
	env.ambient_occlusion_power = MAX(0.01f, float(p_settings.get(String("ambient_occlusion_power"), env.ambient_occlusion_power)));
	env.volumetric = p_settings.get(String("volumetric_enabled"), env.volumetric);
	env.gi_enabled = p_settings.get(String("gi_enabled"), env.gi_enabled);
	env.gi_bounce_strength = MAX(0.0f, float(p_settings.get(String("gi_bounce_strength"), env.gi_bounce_strength)));
	env.gi_item_mask = int(p_settings.get(String("gi_item_mask"), env.gi_item_mask));
	return env;
}

bool CanvasLightingEnvironment2D::operator==(const CanvasLightingEnvironment2D &p_other) const {
	return ambient_occlusion == p_other.ambient_occlusion &&
			ambient_occlusion_radius == p_other.ambient_occlusion_radius &&
			ambient_occlusion_intensity == p_other.ambient_occlusion_intensity &&
			ambient_occlusion_power == p_other.ambient_occlusion_power &&
			volumetric == p_other.volumetric &&
			gi_enabled == p_other.gi_enabled &&
			gi_bounce_strength == p_other.gi_bounce_strength &&
			gi_item_mask == p_other.gi_item_mask;
}
