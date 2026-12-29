/**************************************************************************/
/*  metahuman_strand_data.h                                               */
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

#include "core/io/resource.h"
#include "core/math/triangle_mesh.h"
#include "core/templates/local_vector.h"

class ImageTexture3D;

// How much hair there is where: a voxel grid of fibre area per volume (1/m) around a groom, with the head
// filled in as an opaque body. Integrating it along a ray gives the number of hairs the ray crosses, which
// is what self shadowing needs. The strand pass marches it; it is a resource of its own so that other hair
// (the ribbon shaders, the skin under the hair) can sample the same grid through get_texture().
class MetaHumanHairDensity : public Resource {
	GDCLASS(MetaHumanHairDensity, Resource);

	Vector3i size;
	Vector3 origin;
	Vector3 extent;
	// Half floats, x fastest, then y, then z.
	PackedByteArray data;
	mutable Ref<ImageTexture3D> texture;

protected:
	static void _bind_methods();

public:
	// What the inside of the head holds: enough that one march step behind the scalp is black.
	static constexpr float HEAD_DENSITY = 4000.0f;

	void set_size(const Vector3i &p_size);
	Vector3i get_size() const { return size; }
	void set_origin(const Vector3 &p_origin) { origin = p_origin; }
	Vector3 get_origin() const { return origin; }
	void set_extent(const Vector3 &p_extent) { extent = p_extent; }
	Vector3 get_extent() const { return extent; }
	void set_data(const PackedByteArray &p_data);
	PackedByteArray get_data() const { return data; }

	bool is_valid() const;
	// Trilinear, 0 outside the grid: what a shader sampling get_texture() reads.
	float sample(const Vector3 &p_point) const;
	Ref<ImageTexture3D> get_texture() const;

	// p_points holds x, y, z, width (meters) per point and p_attributes marks each strand's last point, as
	// in MetaHumanStrandData. p_head is the head, its vertices p_head_scale times the points' unit, or null.
	static Ref<MetaHumanHairDensity> build(const PackedFloat32Array &p_points, const PackedInt32Array &p_attributes, const Ref<TriangleMesh> &p_head, float p_head_scale, float p_voxel);
};

// A groom for the strand pass: every strand at its true width, 20 bytes a point. Strands are stored in the
// order decimation keeps them, so drawing a share of the groom is drawing a prefix of the points.
class MetaHumanStrandData : public Resource {
	GDCLASS(MetaHumanStrandData, Resource);

public:
	// Per point attributes: position along the strand (12 bits), a per strand random (10 bits), end of strand.
	static constexpr uint32_t ATTRIBUTE_T_MASK = 0xfff;
	static constexpr uint32_t ATTRIBUTE_SEED_SHIFT = 12;
	static constexpr uint32_t ATTRIBUTE_END = 0x80000000u;
	// Strands are ordered in this many random classes (spatially sorted within each), so decimation drops
	// whole classes and what is left stays even over the head.
	static constexpr int DECIMATION_CLASSES = 64;

	static uint32_t pack_attribute(float p_t, float p_seed, bool p_end);
	// Two simulation guides (12 bits each) and the first one's share (8 bits).
	static uint32_t pack_guides(int p_a, int p_b, float p_weight_a);
	// The points of a strand worth keeping: its ends, and enough in between that the kept segments stay
	// within p_tolerance of the curve and no longer than p_max_length (Douglas and Peucker's reduction).
	// Grooms carry several times the points their shapes need, and every point costs the raster pass.
	static void reduce_strand(const Vector3 *p_points, int p_count, float p_tolerance, float p_max_length, LocalVector<int> &r_kept);
	// The strands' order: by random class, then along a space filling curve of their roots.
	static void sort_strands(const LocalVector<Vector3> &p_roots, LocalVector<uint32_t> &r_order);

private:
	PackedFloat32Array points; // x, y, z, width per point.
	PackedInt32Array attributes;
	PackedInt32Array root_bindings; // Per strand: head LOD 0 triangle, then two unorm16 barycentrics.
	PackedInt32Array guide_bindings; // Per strand, for MetaHumanHairSimulator's guides (pack_guides()).
	Ref<MetaHumanHairDensity> density;
	// Face grooms: skinned by the head's bones, a strand rigidly, as its ribbons are. Strands with the same
	// weights share a cluster; guide_bindings then holds each strand's cluster.
	PackedInt32Array skin_bones; // 4 a cluster.
	PackedFloat32Array skin_weights; // 4 a cluster.
	PackedVector3Array skin_roots; // One a cluster, in the groom's space.
	// Where ambient light's "outwards" is from; zero for the groom's own centre.
	Vector3 head_center;
	AABB aabb;

	// Colors are kept in sRGB, as the inspector edits them; the strand pass converts them.
	Color root_color = Color(0.15, 0.13, 0.1);
	Color tip_color = Color(0.15, 0.13, 0.1);
	Color variation_a = Color(0.15, 0.13, 0.1);
	Color variation_b = Color(0.15, 0.13, 0.1);
	Color hair_color = Color(0.15, 0.13, 0.1);
	Color white_color = Color(0.74, 0.72, 0.7);
	float white_amount = 0.0;
	float roughness = 0.4;
	float specular = 0.5;
	float scatter = 0.35;
	float root_darkening = 0.5;
	float root_scale = 1.0;
	float tip_scale = 1.0;
	float width_scale = 1.0;

	// Made as the points arrive, so while the resource loads: the render thread only reads them.
	LocalVector<uint32_t> strand_ends; // One past each strand's last point.
	PackedInt32Array guide_words; // A guide word for each point, its strand's; zeros without guides.
	uint64_t revision = 0; // Counts changes to what the card holds.
	void _update_strands();
	void _update_guide_words();

protected:
	static void _bind_methods();

public:
	void set_points(const PackedFloat32Array &p_points);
	PackedFloat32Array get_points() const { return points; }
	void set_attributes(const PackedInt32Array &p_attributes);
	PackedInt32Array get_attributes() const { return attributes; }
	void set_root_bindings(const PackedInt32Array &p_bindings) { root_bindings = p_bindings; }
	PackedInt32Array get_root_bindings() const { return root_bindings; }
	void set_guide_bindings(const PackedInt32Array &p_bindings) {
		guide_bindings = p_bindings;
		_update_guide_words();
	}
	PackedInt32Array get_guide_bindings() const { return guide_bindings; }
	void set_skin_bones(const PackedInt32Array &p_bones) { skin_bones = p_bones; }
	PackedInt32Array get_skin_bones() const { return skin_bones; }
	void set_skin_weights(const PackedFloat32Array &p_weights) { skin_weights = p_weights; }
	PackedFloat32Array get_skin_weights() const { return skin_weights; }
	void set_skin_roots(const PackedVector3Array &p_roots) { skin_roots = p_roots; }
	PackedVector3Array get_skin_roots() const { return skin_roots; }
	int get_skin_cluster_count() const { return skin_roots.size(); }
	bool is_skinned() const { return !skin_roots.is_empty() && skin_bones.size() == skin_roots.size() * 4 && skin_weights.size() == skin_bones.size(); }
	// What the strand shaders move a skinned cluster by, four vectors a cluster: the root's offset and the
	// columns of the basis less the identity, so that all are small and fit half floats. A point p moves by
	// offset + D * (p - r), r being get_skin_root(). p_bones: each bone's pose against its rest, by bone index.
	PackedVector3Array get_skin_offsets(const LocalVector<Transform3D> &p_bones) const;
	// The cluster's root as the shaders read it, rounded to half floats.
	Vector3 get_skin_root(int p_cluster) const;
	void set_head_center(const Vector3 &p_center) { head_center = p_center; }
	Vector3 get_head_center() const { return head_center; }

	PackedInt32Array get_guide_words() const { return guide_words; }
	uint64_t get_revision() const { return revision; }

	void set_density(const Ref<MetaHumanHairDensity> &p_density) {
		density = p_density;
		revision++;
	}
	Ref<MetaHumanHairDensity> get_density() const { return density; }

#define STRAND_PARAMETER(m_type, m_name) \
	void set_##m_name(m_type p_value) { \
		m_name = p_value; \
		emit_changed(); \
	} \
	m_type get_##m_name() const { \
		return m_name; \
	}
	STRAND_PARAMETER(Color, root_color)
	STRAND_PARAMETER(Color, tip_color)
	STRAND_PARAMETER(Color, variation_a)
	STRAND_PARAMETER(Color, variation_b)
	STRAND_PARAMETER(Color, hair_color)
	STRAND_PARAMETER(Color, white_color)
	STRAND_PARAMETER(float, white_amount)
	STRAND_PARAMETER(float, roughness)
	STRAND_PARAMETER(float, specular)
	STRAND_PARAMETER(float, scatter)
	STRAND_PARAMETER(float, root_darkening)
	STRAND_PARAMETER(float, root_scale)
	STRAND_PARAMETER(float, tip_scale)
	STRAND_PARAMETER(float, width_scale)
#undef STRAND_PARAMETER

	bool is_valid() const { return !points.is_empty() && attributes.size() * 4 == points.size(); }
	int get_point_count() const { return attributes.size(); }
	int get_strand_count() const;
	AABB get_aabb() const { return aabb; }
	// How many leading points draw p_share of the strands (rounded up to whole random classes), and in
	// r_share the share that really is.
	int get_point_count_for_share(float p_share, float *r_share = nullptr) const;
};
