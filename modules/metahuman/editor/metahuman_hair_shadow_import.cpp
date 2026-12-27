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

#include "core/math/math_funcs.h"
#include "scene/resources/mesh.h"

namespace {

// The voxel size of the strand pass's grid (metahuman_strand_import.cpp), and of Unreal's hair voxels.
constexpr float VOXEL = 0.003f;
// Groom files with no widths: a hair is about a tenth of a millimeter.
constexpr float DEFAULT_WIDTH = 0.0001f;
// How far around a root the mask counts it, as the Gaussian's standard deviation (meters).
constexpr float SCALP_SIGMA = 0.0025f;
constexpr float BROW_SIGMA = 0.001f;
// Roots further than this many deviations add nothing that shows.
constexpr float REACH = 2.5f;
// "Full" is the density only this share of the hairy texels is under: skin under a groom is hidden well before
// the roots are at their thickest, and the parting and the hairline stay under 1.
constexpr float FULL_PERCENTILE = 0.3f;
// Texels the mask is grown past the UV islands' edges, for the mipmaps.
constexpr int DILATION = 4;

struct RootCells {
	HashMap<Vector3i, LocalVector<Vector3>> cells;
	float reach = 0.0f;
	float sigma = 0.0f;

	RootCells(const LocalVector<Vector3> &p_roots, float p_sigma) :
			reach(p_sigma * REACH), sigma(p_sigma) {
		for (const Vector3 &root : p_roots) {
			cells[Vector3i((root / reach).floor())].push_back(root);
		}
	}

	float density(const Vector3 &p_point) const {
		const Vector3i center = Vector3i((p_point / reach).floor());
		float sum = 0.0f;
		for (int z = -1; z <= 1; z++) {
			for (int y = -1; y <= 1; y++) {
				for (int x = -1; x <= 1; x++) {
					const LocalVector<Vector3> *cell = cells.getptr(center + Vector3i(x, y, z));
					if (!cell) {
						continue;
					}
					for (const Vector3 &root : *cell) {
						const float d = root.distance_squared_to(p_point);
						if (d < reach * reach) {
							sum += Math::exp(-d / (2.0f * sigma * sigma));
						}
					}
				}
			}
		}
		return sum;
	}
};

// Scales a channel so that FULL_PERCENTILE of its hairy texels are below 1.
void _normalize(LocalVector<float> &r_field) {
	LocalVector<float> values;
	for (float v : r_field) {
		if (v > 0.5f) { // Half a root's weight: stray edges don't count.
			values.push_back(v);
		}
	}
	if (values.is_empty()) {
		for (float &v : r_field) {
			v = 0.0f;
		}
		return;
	}
	values.sort();
	const float full = values[int(FULL_PERCENTILE * (values.size() - 1))];
	for (float &v : r_field) {
		v = MIN(v / full, 1.0f);
	}
}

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

Ref<Image> MetaHumanHairShadowImport::bake_root_mask(const Array &p_arrays, const LocalVector<Vector3> &p_scalp_roots, const LocalVector<Vector3> &p_brow_roots, int p_size) {
	const PackedVector3Array vertices = p_arrays[Mesh::ARRAY_VERTEX];
	const PackedVector2Array uvs = p_arrays[Mesh::ARRAY_TEX_UV];
	const PackedInt32Array indices = p_arrays[Mesh::ARRAY_INDEX];
	ERR_FAIL_COND_V(p_size <= 0 || vertices.is_empty() || uvs.size() != vertices.size() || indices.is_empty(), Ref<Image>());

	const RootCells scalp(p_scalp_roots, SCALP_SIGMA);
	const RootCells brows(p_brow_roots, BROW_SIGMA);
	LocalVector<float> field[2];
	LocalVector<uint8_t> covered;
	field[0].resize_initialized(size_t(p_size) * p_size);
	field[1].resize_initialized(size_t(p_size) * p_size);
	covered.resize_initialized(size_t(p_size) * p_size);

	for (int t = 0; t + 2 < indices.size(); t += 3) {
		const int a = indices[t];
		const int b = indices[t + 1];
		const int c = indices[t + 2];
		const Vector2 pa = uvs[a] * p_size;
		const Vector2 pb = uvs[b] * p_size;
		const Vector2 pc = uvs[c] * p_size;
		const float area = (pb - pa).cross(pc - pa);
		if (Math::is_zero_approx(area)) {
			continue;
		}
		const int x0 = MAX(0, int(Math::floor(MIN(pa.x, MIN(pb.x, pc.x)))));
		const int x1 = MIN(p_size - 1, int(Math::ceil(MAX(pa.x, MAX(pb.x, pc.x)))));
		const int y0 = MAX(0, int(Math::floor(MIN(pa.y, MIN(pb.y, pc.y)))));
		const int y1 = MIN(p_size - 1, int(Math::ceil(MAX(pa.y, MAX(pb.y, pc.y)))));
		for (int y = y0; y <= y1; y++) {
			for (int x = x0; x <= x1; x++) {
				const Vector2 p(x + 0.5f, y + 0.5f);
				const float wb = (p - pa).cross(pc - pa) / area;
				const float wc = (pb - pa).cross(p - pa) / area;
				if (wb < -0.001f || wc < -0.001f || wb + wc > 1.001f || covered[y * p_size + x]) {
					continue;
				}
				const Vector3 point = vertices[a] + (vertices[b] - vertices[a]) * wb + (vertices[c] - vertices[a]) * wc;
				covered[y * p_size + x] = 1;
				field[0][y * p_size + x] = scalp.density(point);
				field[1][y * p_size + x] = brows.density(point);
			}
		}
	}
	_normalize(field[0]);
	_normalize(field[1]);

	for (int pass = 0; pass < DILATION; pass++) {
		LocalVector<uint8_t> grown;
		grown = covered;
		for (int y = 0; y < p_size; y++) {
			for (int x = 0; x < p_size; x++) {
				const int i = y * p_size + x;
				if (covered[i]) {
					continue;
				}
				static const int STEPS[4][2] = { { -1, 0 }, { 1, 0 }, { 0, -1 }, { 0, 1 } };
				for (const int *step : STEPS) {
					const int nx = x + step[0];
					const int ny = y + step[1];
					if (nx >= 0 && ny >= 0 && nx < p_size && ny < p_size && covered[ny * p_size + nx]) {
						field[0][i] = field[0][ny * p_size + nx];
						field[1][i] = field[1][ny * p_size + nx];
						grown[i] = 1;
						break;
					}
				}
			}
		}
		covered = grown;
	}

	PackedByteArray data;
	data.resize(size_t(p_size) * p_size * 2);
	uint8_t *out = data.ptrw();
	for (size_t i = 0; i < size_t(p_size) * p_size; i++) {
		out[i * 2] = uint8_t(Math::round(field[0][i] * 255.0f));
		out[i * 2 + 1] = uint8_t(Math::round(field[1][i] * 255.0f));
	}
	return Image::create_from_data(p_size, p_size, false, Image::FORMAT_RG8, data);
}
