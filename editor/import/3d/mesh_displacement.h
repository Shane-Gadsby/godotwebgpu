/**************************************************************************/
/*  mesh_displacement.h                                                   */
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

#include "core/io/image.h"
#include "scene/resources/3d/importer_mesh.h"

// Displacement by a height map at import: every triangle surface of the mesh is tessellated until no edge is much longer
// than the target, and each vertex is moved along its normal. The cluster hierarchy of virtual geometry is then built
// from the result like from any other dense mesh, so nothing happens per frame.
class MeshDisplacement {
public:
	struct Settings {
		Ref<Image> height_map; // The red channel. Not compressed.
		float scale = 0.05f; // Meters between a height of 0 and of 1.
		float mid_level = 0.5f; // The height that stays where the surface was.
		float edge_length = 0.005f; // Meters.
		int64_t max_triangles = 5000000;
	};

	struct Result {
		float edge_length = 0.0f; // The one used: longer than asked for when the cap was reached.
		int64_t wanted_triangles = 0; // At the edge length asked for.
		int64_t triangles = 0;
		int64_t vertices = 0;
		bool capped = false;
	};

	// Bilinear, repeating, with texel centers at half texels as a GPU samples.
	static float sample_height(const Ref<Image> &p_height_map, const Vector2 &p_uv);

	// Replaces the mesh's surfaces. Leaves the mesh alone and returns why in r_error when it cannot be displaced.
	static Error displace(const Ref<ImporterMesh> &p_mesh, const Settings &p_settings, Result &r_result, String &r_error);
};
