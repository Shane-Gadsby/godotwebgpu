/**************************************************************************/
/*  metahuman_hair_shadow_import.cpp                                      */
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

#include "metahuman_hair_shadow_import.h"

namespace {

// The voxel size of the strand pass's grid (metahuman_strand_import.cpp), and of Unreal's hair voxels.
constexpr float VOXEL = 0.003f;
// Groom files with no widths: a hair is about a tenth of a millimeter.
constexpr float DEFAULT_WIDTH = 0.0001f;
} // namespace

void MetaHumanHairShadowImport::Strands::append(const MetaHumanGroom &p_groom) {
	const bool has_widths = !p_groom.widths.is_empty();
	for (uint32_t c = 0; c < p_groom.get_curve_count(); c++) {
		const uint32_t size = p_groom.get_curve_size(c);
		if (p_groom.is_guide[c] || size < 2) {
			continue;
		}
		const uint32_t first = p_groom.curve_offsets[c];
		roots.push_back(p_groom.points[first]);
		for (uint32_t i = 0; i < size; i++) {
			const Vector3 p = p_groom.points[first + i];
			points.push_back(p.x);
			points.push_back(p.y);
			points.push_back(p.z);
			points.push_back(has_widths ? p_groom.widths[first + i] : DEFAULT_WIDTH);
			attributes.push_back(i + 1 == size ? int32_t(MetaHumanStrandData::ATTRIBUTE_END) : 0);
		}
	}
}

Ref<MetaHumanHairDensity> MetaHumanHairShadowImport::build_density(const Strands &p_strands, const Ref<TriangleMesh> &p_head, float p_head_scale) {
	if (p_strands.is_empty()) {
		return Ref<MetaHumanHairDensity>();
	}
	return MetaHumanHairDensity::build(p_strands.points, p_strands.attributes, p_head, p_head_scale, VOXEL);
}
