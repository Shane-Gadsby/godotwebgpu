/**************************************************************************/
/*  metahuman_hair_shadow_import.h                                        */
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

#include "../metahuman_strand_data.h"
#include "metahuman_groom.h"

#include "core/io/image.h"

// What the importer makes of the grooms for hair shadows: density grids and the scalp mask.
namespace MetaHumanHairShadowImport {

// Grooms gathered into the arrays MetaHumanHairDensity::build() takes.
struct Strands {
	PackedFloat32Array points; // x, y, z, width (meters).
	PackedInt32Array attributes; // Marks each strand's last point.
	LocalVector<Vector3> roots;

	void append(const MetaHumanGroom &p_groom);
	bool is_empty() const { return attributes.is_empty(); }
};

// p_head, its vertices p_head_scale times meters, fills the head in; null leaves it empty.
Ref<MetaHumanHairDensity> build_density(const Strands &p_strands, const Ref<TriangleMesh> &p_head, float p_head_scale);

// How thickly strands grow from each texel of the head's UV layout: R the scalp's, G the brows', 1 where
// they are as dense as most of the groom is. p_arrays are a triangle mesh's (vertices, UVs, indices).
Ref<Image> bake_root_mask(const Array &p_arrays, const LocalVector<Vector3> &p_scalp_roots, const LocalVector<Vector3> &p_brow_roots, int p_size);

} // namespace MetaHumanHairShadowImport
