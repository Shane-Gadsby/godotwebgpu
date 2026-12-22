/**************************************************************************/
/*  canvas_lighting_environment_2d.h                                      */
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

#include "core/variant/dictionary.h"

// The scene-wide 2D lighting settings of one viewport, set by the LightingEnvironment2D node through
// RenderingServer.viewport_set_canvas_lighting() (webgpu_site/LIGHTING_2D_DESIGN.md §6.4, board task 543). Phases 7 to 11
// add their settings here (global illumination, tiled lights); every field defaults to "off", so a viewport without an
// environment renders exactly as before.
struct CanvasLightingEnvironment2D {
	// Ambient occlusion: the ambient term (CanvasModulate) is darkened near occluders, from the canvas SDF.
	bool ambient_occlusion = false;
	float ambient_occlusion_radius = 48.0f; // In canvas units (pixels at zoom 1).
	float ambient_occlusion_intensity = 0.6f;
	float ambient_occlusion_power = 1.0f;

	// Volumetric beams: PointLight2Ds with a volumetric intensity draw their light as a beam over the scene.
	bool volumetric = false;

	// Global illumination (board task 545): the screen-space radiance cascade passes run for this viewport. The project setting
	// rendering/2d/gi/enabled turns it on for every viewport. Canvas items add the result to their direct light (phase 9): scaled by
	// gi_bounce_strength, and only those whose light mask meets gi_item_mask (like a light's item cull mask, layer 1 by default).
	bool gi_enabled = false;
	float gi_bounce_strength = 1.0f;
	int gi_item_mask = 1;

	// The keys of the dictionary RenderingServer.viewport_set_canvas_lighting() takes: the names of the node's properties
	// without the group prefix. Missing keys keep the defaults, unknown keys are ignored (later phases add their own).
	static CanvasLightingEnvironment2D from_dictionary(const Dictionary &p_settings);

	bool operator==(const CanvasLightingEnvironment2D &p_other) const;
	bool operator!=(const CanvasLightingEnvironment2D &p_other) const { return !(*this == p_other); }
};
