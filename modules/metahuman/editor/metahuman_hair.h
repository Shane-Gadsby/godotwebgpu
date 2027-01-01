/**************************************************************************/
/*  metahuman_hair.h                                                      */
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

#include "metahuman_groom.h"

#include "core/templates/hash_map.h"

// The skinned surface hair roots bind to (the head's LOD 0), with a spatial hash for nearest-vertex
// lookups. Bones are skeleton bone indices, 8 per vertex.
class MetaHumanSkinSurface {
	LocalVector<Vector3> positions;
	LocalVector<int> bones;
	LocalVector<float> weights;
	LocalVector<Vector3> normals;
	HashMap<Vector3i, LocalVector<uint32_t>> cells;
	float cell_size = 0.01;

	Vector3i _cell(const Vector3 &p_point) const;

public:
	void set_from_arrays(const Array &p_arrays);
	bool is_empty() const { return positions.is_empty(); }
	// Index of the vertex nearest p_point, or -1.
	int nearest(const Vector3 &p_point) const;
	void get_weights(int p_vertex, int *r_bones, float *r_weights) const;
	// The way out of the skin at p_vertex, zero if the surface came without normals.
	Vector3 get_normal(int p_vertex) const { return p_vertex >= 0 && p_vertex < (int)normals.size() ? normals[p_vertex] : Vector3(); }
};

namespace MetaHumanHair {

// What the importer draws a groom as, from the manifest component's name and its material's type.
enum GroomKind {
	GROOM_UNKNOWN,
	GROOM_SCALP,
	GROOM_EYEBROWS,
	GROOM_EYELASHES,
	GROOM_FUZZ,
	GROOM_BEARD,
	GROOM_MUSTACHE,
};
GroomKind groom_kind(const String &p_name, const String &p_material_type);

// Whether the groom file's per point groom_color can be painted as the hair's colour. MetaHuman stores
// masks or coordinates there (red and green from 0 to 1, blue 0; plain white on brows and lashes), which
// is not a colour.
bool groom_color_is_color(const MetaHumanGroom &p_groom);

// How much hair there is where, for the light lost inside it: the groom's strands in a voxel grid.
class HairVolume {
	Vector3i size;
	Vector3 origin;
	float voxel = 0.004;
	Vector3 center;
	LocalVector<float> field;

	float _sample(const Vector3 &p_point) const;

public:
	void build(const MetaHumanGroom &p_groom);
	bool is_empty() const { return field.is_empty(); }
	// The way out of the hair from p_point (a unit vector).
	Vector3 outward(const Vector3 &p_point) const;
	// The light that reaches p_point through the hair around it, 1 on the outside.
	float light_at(const Vector3 &p_point, const Vector3 &p_outward) const;
};

// Curve p_curve with a point count following how much it bends, p_average being the count a moderately
// curved strand gets: straight strands take fewer, curls more (at most twice p_average).
void resample_strand(const MetaHumanGroom &p_groom, uint32_t p_curve, int p_average, LocalVector<Vector3> &r_points, LocalVector<float> &r_widths, LocalVector<Color> &r_colors);

struct StrandSettings {
	// Fraction of the rendered (non-guide) curves to keep, picked evenly.
	float strand_fraction = 1.0;
	// The average points per curve after resample_strand() (0 keeps the curves as they are).
	int max_points = 0;
	// At most this many of those points a curve, evenly spaced by index with both ends kept (0, or under 2: all
	// of them). For fuzz: hairs a millimeter or two long, whose bends stay under a pixel.
	int kept_points = 0;
	// The hair around the strands: their normals point out of it and their alpha is the light that reaches
	// them. Without one the normals are arbitrary and the alpha 1.
	const HairVolume *volume = nullptr;
	// Points the normals out of the skin under each strand's root instead, for fuzz, which is lit as that
	// skin: among strands that lie flat, the hair's own outside says nothing.
	bool skin_normals = false;
	// Writes CUSTOM0 = (guide a, guide b, weight of a, position along the curve) from the groom's guide
	// interpolation, for MetaHumanHairSimulator's offsets.
	bool with_guides = false;
	// Writes CUSTOM1.x = the curve's place in the random order the curves are left out in, 0 to 1 over the
	// kept ones: the curves under f are exactly the set that strand_fraction * f keeps (the strand thinning
	// in HAIR_STRANDS).
	bool with_rank = false;
};

// Builds camera-facing ribbons, two vertices per curve point: VERTEX the curve point, TANGENT its
// direction, NORMAL the way out of the hair, TEX_UV (side, position along the curve), TEX_UV2
// (width / r_max_width, a per-curve random), COLOR the groom color and, in alpha, the light that
// reaches the point. Every vertex takes the skin weights of the scalp or skin vertex
// nearest its curve's root, so the strands follow the face joints with ordinary skinning.
bool build_strands(const MetaHumanGroom &p_groom, const MetaHumanSkinSurface &p_surface, const StrandSettings &p_settings, Array &r_arrays, float &r_max_width);

struct ShellSettings {
	float voxel_size = 0.003;
	int target_triangles = 8000;
	float strand_fraction = 0.35;
	// Voxels of closing (dilate then erode) that seal the gaps between strands.
	int closing = 3;
	// Blur passes over the closed volume: more makes a smoother, less clumpy surface.
	int smoothing = 4;
	// Connected pieces smaller than this fraction of the largest are dropped (stray strands).
	float min_piece_fraction = 0.02;
	// Passes of smoothing over the flow tangents.
	int flow_smoothing = 8;
	// Isosurface level in the smoothed 0..1 occupancy.
	float iso_level = 0.34;
	// When set (guide_count * guide_point_count points), each vertex follows its nearest guide point:
	// CUSTOM0 = (guide, guide, 1, position along it).
	const LocalVector<Vector3> *guide_points = nullptr;
	int guide_point_count = 0;
};

// Bakes the groom to one opaque mesh: the strands are voxelized, closed, smoothed, meshed with surface
// nets and simplified. TANGENT is the local strand direction (for an anisotropic highlight), COLOR the
// local groom color; skin weights come from the root of the curve that filled each voxel.
bool build_shell(const MetaHumanGroom &p_groom, const MetaHumanSkinSurface &p_surface, const ShellSettings &p_settings, Array &r_arrays);

// Curve p_curve resampled to exactly p_points points by arc length.
void resample_curve(const MetaHumanGroom &p_groom, uint32_t p_curve, int p_points, LocalVector<Vector3> &r_points);

} // namespace MetaHumanHair
