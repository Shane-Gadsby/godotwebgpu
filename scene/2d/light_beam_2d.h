/**************************************************************************/
/*  light_beam_2d.h                                                       */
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

#include "scene/2d/lighting_environment_2d.h"

// The volumetric beam of a PointLight2D (webgpu_site/LIGHTING_2D_DESIGN.md §6.4, board task 543): a canvas item child of the
// light's own, as large as the light's texture, drawn with a shader whose light() function shows the light and nothing
// else. The renderers light such an item with its light alone (RenderingServer.canvas_item_set_light_beam()), through the
// light's texture and shadow map, and the cull skips it unless the viewport's LightingEnvironment2D enables volumetric
// lighting, so a scene without one pays nothing. It is drawn where the light node is drawn: by its z_index and tree order.
class LightBeam2D {
	RID item;
	RID material;
	Rect2 rect;
	bool use_energy = false;

	static RID shader;

public:
	// The text of the one shader every beam uses, for the export's shader bake.
	static const char *get_shader_code();
	void set_rect(const Rect2 &p_rect);
	void set_intensity(float p_intensity);
	// Scales the beam by the light's energy too (PointLight2D.volumetric_use_energy).
	void set_use_energy(bool p_use_energy);
	bool get_use_energy() const { return use_energy; }
	void set_dust(const LightingEnvironment2D::Dust &p_dust);

	LightBeam2D(RID p_parent_item, RID p_light);
	~LightBeam2D();

	// Frees the shared shader (called when the scene types are unregistered).
	static void cleanup();
};
