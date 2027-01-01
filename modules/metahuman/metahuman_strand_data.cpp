/**************************************************************************/
/*  metahuman_strand_data.cpp                                             */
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

#include "metahuman_strand_data.h"

#include "core/math/math_funcs.h"
#include "core/object/class_db.h"
#include "scene/resources/image_texture.h"

// MetaHumanHairDensity --------------------------------------------------------------------------

void MetaHumanHairDensity::set_size(const Vector3i &p_size) {
	size = p_size;
	texture.unref();
}

void MetaHumanHairDensity::set_data(const PackedByteArray &p_data) {
	data = p_data;
	texture.unref();
}

bool MetaHumanHairDensity::is_valid() const {
	return size.x > 1 && size.y > 1 && size.z > 1 && data.size() == int64_t(size.x) * size.y * size.z * 2 &&
			extent.x > 0.0 && extent.y > 0.0 && extent.z > 0.0;
}

float MetaHumanHairDensity::sample(const Vector3 &p_point) const {
	ERR_FAIL_COND_V(!is_valid(), 0.0f);
	const Vector3 uvw = (p_point - origin) / extent;
	if (uvw.x < 0.0 || uvw.y < 0.0 || uvw.z < 0.0 || uvw.x > 1.0 || uvw.y > 1.0 || uvw.z > 1.0) {
		return 0.0f;
	}
	const Vector3 p = uvw * Vector3(size) - Vector3(0.5, 0.5, 0.5);
	const Vector3i base = Vector3i(p.floor());
	const Vector3 f = p - Vector3(base);
	const uint16_t *half = reinterpret_cast<const uint16_t *>(data.ptr());
	float sum = 0.0f;
	for (int k = 0; k < 8; k++) {
		const Vector3i c = (base + Vector3i(k & 1, (k >> 1) & 1, (k >> 2) & 1)).clamp(Vector3i(), size - Vector3i(1, 1, 1));
		const float w = ((k & 1) ? f.x : 1.0 - f.x) * ((k & 2) ? f.y : 1.0 - f.y) * ((k & 4) ? f.z : 1.0 - f.z);
		sum += w * Math::half_to_float(half[(size_t(c.z) * size.y + c.y) * size.x + c.x]);
	}
	return sum;
}

Ref<ImageTexture3D> MetaHumanHairDensity::get_texture() const {
	if (texture.is_null() && is_valid()) {
		Vector<Ref<Image>> slices;
		const int64_t slice_bytes = int64_t(size.x) * size.y * 2;
		for (int z = 0; z < size.z; z++) {
			slices.push_back(Image::create_from_data(size.x, size.y, false, Image::FORMAT_RH, data.slice(z * slice_bytes, (z + 1) * slice_bytes)));
		}
		texture.instantiate();
		texture->create(Image::FORMAT_RH, size.x, size.y, size.z, false, slices);
	}
	return texture;
}

namespace {

// Marks the voxels inside the head: along every row of voxels in X, between each pair of surfaces the
// ray crosses.
void _fill_head(const Ref<TriangleMesh> &p_head, float p_head_scale, const Vector3 &p_origin, float p_voxel, const Vector3i &p_size, LocalVector<uint8_t> &r_inside) {
	const float begin_x = (p_origin.x - p_voxel) * p_head_scale;
	const float end_x = (p_origin.x + (p_size.x + 1) * p_voxel) * p_head_scale;
	LocalVector<float> hits;
	for (int z = 0; z < p_size.z; z++) {
		for (int y = 0; y < p_size.y; y++) {
			const float ray_y = (p_origin.y + (y + 0.5) * p_voxel) * p_head_scale;
			const float ray_z = (p_origin.z + (z + 0.5) * p_voxel) * p_head_scale;
			hits.clear();
			Vector3 from(begin_x, ray_y, ray_z);
			Vector3 point, normal;
			while (hits.size() < 32 && from.x < end_x && p_head->intersect_segment(from, Vector3(end_x, ray_y, ray_z), point, normal)) {
				hits.push_back(point.x / p_head_scale);
				from.x = point.x + 0.01 * p_head_scale * 0.001;
			}
			if (hits.size() < 2) {
				continue;
			}
			// An odd count means a ray through an opening (the neck, an eye): take it as one span.
			const bool even = (hits.size() & 1) == 0;
			const int spans = even ? hits.size() / 2 : 1;
			for (int s = 0; s < spans; s++) {
				const float low = even ? hits[s * 2] : hits[0];
				const float high = even ? hits[s * 2 + 1] : hits[hits.size() - 1];
				// Half a voxel inside the surface, so that hair on the scalp is not shadowed by its own root.
				for (int x = MAX(0, int(Math::ceil((low - p_origin.x) / p_voxel))); x < p_size.x && p_origin.x + (x + 1) * p_voxel <= high; x++) {
					r_inside[(size_t(z) * p_size.y + y) * p_size.x + x] = 1;
				}
			}
		}
	}
}

} // namespace

Ref<MetaHumanHairDensity> MetaHumanHairDensity::build(const PackedFloat32Array &p_points, const PackedInt32Array &p_attributes, const Ref<TriangleMesh> &p_head, float p_head_scale, float p_voxel) {
	const int count = p_attributes.size();
	ERR_FAIL_COND_V(count == 0 || p_points.size() != count * 4 || p_voxel <= 0.0f, Ref<MetaHumanHairDensity>());
	const float *points = p_points.ptr();
	AABB bounds(Vector3(points[0], points[1], points[2]), Vector3());
	for (int i = 1; i < count; i++) {
		bounds.expand_to(Vector3(points[i * 4], points[i * 4 + 1], points[i * 4 + 2]));
	}
	const float voxel = MAX(p_voxel, float(bounds.get_longest_axis_size()) / 160.0f);
	const Vector3 origin = bounds.position - Vector3(2, 2, 2) * voxel;
	const Vector3i size = Vector3i((bounds.size / voxel).ceil()) + Vector3i(4, 4, 4);

	LocalVector<float> field;
	field.resize_initialized(size_t(size.x) * size.y * size.z);
	const double inverse_volume = 1.0 / (double(voxel) * voxel * voxel);
	for (int i = 0; i + 1 < count; i++) {
		if (uint32_t(p_attributes[i]) & MetaHumanStrandData::ATTRIBUTE_END) {
			continue;
		}
		const Vector3 a(points[i * 4], points[i * 4 + 1], points[i * 4 + 2]);
		const Vector3 b(points[i * 4 + 4], points[i * 4 + 5], points[i * 4 + 6]);
		const float width = 0.5f * (points[i * 4 + 3] + points[i * 4 + 7]);
		const float length = a.distance_to(b);
		const int steps = MAX(1, int(Math::ceil(length / (voxel * 0.5f))));
		const float area = width * length / steps * inverse_volume;
		for (int s = 0; s < steps; s++) {
			// Spread over the eight voxels around the sample, so the grid has no steps.
			const Vector3 p = (a.lerp(b, (s + 0.5f) / steps) - origin) / voxel - Vector3(0.5, 0.5, 0.5);
			const Vector3i base = Vector3i(p.floor());
			const Vector3 f = p - Vector3(base);
			for (int k = 0; k < 8; k++) {
				const Vector3i c = base + Vector3i(k & 1, (k >> 1) & 1, (k >> 2) & 1);
				if (c.x < 0 || c.y < 0 || c.z < 0 || c.x >= size.x || c.y >= size.y || c.z >= size.z) {
					continue;
				}
				const float w = ((k & 1) ? f.x : 1.0 - f.x) * ((k & 2) ? f.y : 1.0 - f.y) * ((k & 4) ? f.z : 1.0 - f.z);
				field[(size_t(c.z) * size.y + c.y) * size.x + c.x] += area * w;
			}
		}
	}
	if (p_head.is_valid()) {
		LocalVector<uint8_t> inside;
		inside.resize_initialized(field.size());
		_fill_head(p_head, p_head_scale, origin, voxel, size, inside);
		for (uint32_t i = 0; i < field.size(); i++) {
			if (inside[i]) {
				field[i] = HEAD_DENSITY;
			}
		}
	}

	PackedByteArray data;
	data.resize(field.size() * 2);
	uint16_t *half = reinterpret_cast<uint16_t *>(data.ptrw());
	for (uint32_t i = 0; i < field.size(); i++) {
		half[i] = Math::make_half_float(MIN(field[i], HEAD_DENSITY));
	}
	Ref<MetaHumanHairDensity> density;
	density.instantiate();
	density->size = size;
	density->origin = origin;
	density->extent = Vector3(size) * voxel;
	density->data = data;
	return density;
}

void MetaHumanHairDensity::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_size", "size"), &MetaHumanHairDensity::set_size);
	ClassDB::bind_method(D_METHOD("get_size"), &MetaHumanHairDensity::get_size);
	ClassDB::bind_method(D_METHOD("set_origin", "origin"), &MetaHumanHairDensity::set_origin);
	ClassDB::bind_method(D_METHOD("get_origin"), &MetaHumanHairDensity::get_origin);
	ClassDB::bind_method(D_METHOD("set_extent", "extent"), &MetaHumanHairDensity::set_extent);
	ClassDB::bind_method(D_METHOD("get_extent"), &MetaHumanHairDensity::get_extent);
	ClassDB::bind_method(D_METHOD("set_data", "data"), &MetaHumanHairDensity::set_data);
	ClassDB::bind_method(D_METHOD("get_data"), &MetaHumanHairDensity::get_data);
	ClassDB::bind_method(D_METHOD("sample", "point"), &MetaHumanHairDensity::sample);
	ClassDB::bind_method(D_METHOD("get_texture"), &MetaHumanHairDensity::get_texture);

	ADD_PROPERTY(PropertyInfo(Variant::VECTOR3I, "size"), "set_size", "get_size");
	ADD_PROPERTY(PropertyInfo(Variant::VECTOR3, "origin", PROPERTY_HINT_NONE, "suffix:m"), "set_origin", "get_origin");
	ADD_PROPERTY(PropertyInfo(Variant::VECTOR3, "extent", PROPERTY_HINT_NONE, "suffix:m"), "set_extent", "get_extent");
	ADD_PROPERTY(PropertyInfo(Variant::PACKED_BYTE_ARRAY, "data", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_STORAGE), "set_data", "get_data");
}

// MetaHumanStrandData ---------------------------------------------------------------------------

uint32_t MetaHumanStrandData::pack_attribute(float p_t, float p_seed, bool p_end) {
	const uint32_t t = uint32_t(Math::round(CLAMP(p_t, 0.0f, 1.0f) * ATTRIBUTE_T_MASK));
	const uint32_t seed = uint32_t(Math::round(CLAMP(p_seed, 0.0f, 1.0f) * 1023.0f));
	return t | (seed << ATTRIBUTE_SEED_SHIFT) | (p_end ? ATTRIBUTE_END : 0u);
}

uint32_t MetaHumanStrandData::pack_guides(int p_a, int p_b, float p_weight_a) {
	return uint32_t(CLAMP(p_a, 0, 0xfff)) | (uint32_t(CLAMP(p_b, 0, 0xfff)) << 12) | (uint32_t(CLAMP(p_weight_a, 0.0f, 1.0f) * 255.0f + 0.5f) << 24);
}

void MetaHumanStrandData::reduce_strand(const Vector3 *p_points, int p_count, float p_tolerance, float p_max_length, LocalVector<int> &r_kept) {
	r_kept.clear();
	if (p_count <= 0) {
		return;
	}
	LocalVector<bool> keep;
	keep.resize_initialized(p_count);
	keep[0] = true;
	keep[p_count - 1] = true;
	LocalVector<Vector2i> spans;
	spans.push_back(Vector2i(0, p_count - 1));
	while (!spans.is_empty()) {
		const Vector2i span = spans[spans.size() - 1];
		spans.resize(spans.size() - 1);
		if (span.y - span.x < 2) {
			continue;
		}
		const Vector3 a = p_points[span.x];
		const Vector3 chord = p_points[span.y] - a;
		const float chord_squared = chord.length_squared();
		float worst = -1.0f;
		int split = -1;
		for (int i = span.x + 1; i < span.y; i++) {
			const Vector3 relative = p_points[i] - a;
			const float along = chord_squared > 0.0f ? CLAMP(float(relative.dot(chord)) / chord_squared, 0.0f, 1.0f) : 0.0f;
			const float off = (relative - chord * along).length_squared();
			if (off > worst) {
				worst = off;
				split = i;
			}
		}
		if (worst <= p_tolerance * p_tolerance) {
			if (chord_squared <= p_max_length * p_max_length) {
				continue;
			}
			split = (span.x + span.y) / 2; // Straight but long: halve it.
		}
		keep[split] = true;
		spans.push_back(Vector2i(span.x, split));
		spans.push_back(Vector2i(split, span.y));
	}
	for (int i = 0; i < p_count; i++) {
		if (keep[i]) {
			r_kept.push_back(i);
		}
	}
}

void MetaHumanStrandData::sort_strands(const LocalVector<Vector3> &p_roots, LocalVector<uint32_t> &r_order) {
	struct SortKey {
		uint64_t key;
		uint32_t strand;
		bool operator<(const SortKey &p_other) const { return key == p_other.key ? strand < p_other.strand : key < p_other.key; }
	};
	LocalVector<SortKey> keys;
	keys.resize(p_roots.size());
	AABB bounds;
	for (uint32_t i = 0; i < p_roots.size(); i++) {
		if (i == 0) {
			bounds = AABB(p_roots[i], Vector3());
		} else {
			bounds.expand_to(p_roots[i]);
		}
	}
	const float scale = 1023.0f / MAX(1e-6f, float(bounds.get_longest_axis_size()));
	for (uint32_t i = 0; i < p_roots.size(); i++) {
		// The class comes from a hash of the strand's number; the position within it from the Morton code of
		// its root, so that neighbouring threads touch neighbouring pixels.
		uint32_t h = i * 0x9e3779b1u;
		h ^= h >> 16;
		h *= 0x7feb352du;
		h ^= h >> 15;
		const uint64_t decimation = h % DECIMATION_CLASSES;
		const Vector3i cell = Vector3i((p_roots[i] - bounds.position) * scale);
		uint64_t morton = 0;
		for (int bit = 0; bit < 10; bit++) {
			morton |= uint64_t((cell.x >> bit) & 1) << (bit * 3);
			morton |= uint64_t((cell.y >> bit) & 1) << (bit * 3 + 1);
			morton |= uint64_t((cell.z >> bit) & 1) << (bit * 3 + 2);
		}
		keys[i] = { (decimation << 32) | morton, i };
	}
	keys.sort();
	r_order.resize(p_roots.size());
	for (uint32_t i = 0; i < keys.size(); i++) {
		r_order[i] = keys[i].strand;
	}
}

void MetaHumanStrandData::set_points(const PackedFloat32Array &p_points) {
	points = p_points;
	revision++;
	aabb = AABB();
	const float *p = points.ptr();
	for (int i = 0; i + 3 < points.size(); i += 4) {
		const Vector3 v(p[i], p[i + 1], p[i + 2]);
		if (i == 0) {
			aabb.position = v;
		} else {
			aabb.expand_to(v);
		}
	}
	emit_changed();
}

void MetaHumanStrandData::set_attributes(const PackedInt32Array &p_attributes) {
	attributes = p_attributes;
	_update_strands();
	_update_guide_words();
	emit_changed();
}

void MetaHumanStrandData::_update_guide_words() {
	guide_words.resize(attributes.size());
	int32_t *write = guide_words.ptrw();
	const int32_t *a = attributes.ptr();
	const int32_t *bindings = guide_bindings.ptr();
	const int strands = guide_bindings.size();
	int strand = 0;
	for (int i = 0; i < attributes.size(); i++) {
		write[i] = strand < strands ? bindings[strand] : 0;
		if (uint32_t(a[i]) & ATTRIBUTE_END) {
			strand++;
		}
	}
	revision++;
}

void MetaHumanStrandData::_update_strands() {
	strand_ends.clear();
	const int32_t *a = attributes.ptr();
	for (int i = 0; i < attributes.size(); i++) {
		if (uint32_t(a[i]) & ATTRIBUTE_END) {
			strand_ends.push_back(i + 1);
		}
	}
}

int MetaHumanStrandData::get_strand_count() const {
	return strand_ends.size();
}

Vector3 MetaHumanStrandData::get_skin_root(int p_cluster) const {
	ERR_FAIL_INDEX_V(p_cluster, skin_roots.size(), Vector3());
	const Vector3 root = skin_roots[p_cluster];
	return Vector3(Math::half_to_float(Math::make_half_float(root.x)), Math::half_to_float(Math::make_half_float(root.y)), Math::half_to_float(Math::make_half_float(root.z)));
}

PackedVector3Array MetaHumanStrandData::get_skin_offsets(const LocalVector<Transform3D> &p_bones) const {
	ERR_FAIL_COND_V(!is_skinned(), PackedVector3Array());
	PackedVector3Array offsets;
	offsets.resize(skin_roots.size() * 4);
	Vector3 *write = offsets.ptrw();
	const int32_t *bones = skin_bones.ptr();
	const float *weights = skin_weights.ptr();
	for (int c = 0; c < skin_roots.size(); c++) {
		// Linear blend skinning, as the meshes have it: the weighted sum of the bones' transforms, less the identity.
		Vector3 columns[3];
		Vector3 origin;
		for (int k = 0; k < 4; k++) {
			const float weight = weights[c * 4 + k];
			const int bone = bones[c * 4 + k];
			if (weight <= 0.0f || bone < 0 || bone >= int(p_bones.size())) {
				continue;
			}
			const Transform3D &pose = p_bones[bone];
			for (int axis = 0; axis < 3; axis++) {
				Vector3 identity;
				identity[axis] = 1.0;
				columns[axis] += (pose.basis.get_column(axis) - identity) * weight;
			}
			origin += pose.origin * weight;
		}
		const Vector3 root = get_skin_root(c);
		write[c * 4] = origin + columns[0] * root.x + columns[1] * root.y + columns[2] * root.z;
		for (int axis = 0; axis < 3; axis++) {
			write[c * 4 + 1 + axis] = columns[axis];
		}
	}
	return offsets;
}

int MetaHumanStrandData::get_point_count_for_share(float p_share, float *r_share) const {
	const int64_t strands = strand_ends.size();
	if (strands == 0) {
		if (r_share) {
			*r_share = 1.0f;
		}
		return 0;
	}
	const int classes = CLAMP(int(Math::ceil(p_share * DECIMATION_CLASSES - 1e-4f)), 1, DECIMATION_CLASSES);
	const int64_t kept = MAX(int64_t(1), strands * classes / DECIMATION_CLASSES);
	if (r_share) {
		*r_share = float(kept) / float(strands);
	}
	return strand_ends[kept - 1];
}

void MetaHumanStrandData::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_points", "points"), &MetaHumanStrandData::set_points);
	ClassDB::bind_method(D_METHOD("get_points"), &MetaHumanStrandData::get_points);
	ClassDB::bind_method(D_METHOD("set_attributes", "attributes"), &MetaHumanStrandData::set_attributes);
	ClassDB::bind_method(D_METHOD("get_attributes"), &MetaHumanStrandData::get_attributes);
	ClassDB::bind_method(D_METHOD("set_root_bindings", "bindings"), &MetaHumanStrandData::set_root_bindings);
	ClassDB::bind_method(D_METHOD("get_root_bindings"), &MetaHumanStrandData::get_root_bindings);
	ClassDB::bind_method(D_METHOD("set_guide_bindings", "bindings"), &MetaHumanStrandData::set_guide_bindings);
	ClassDB::bind_method(D_METHOD("get_guide_bindings"), &MetaHumanStrandData::get_guide_bindings);
	ClassDB::bind_method(D_METHOD("set_skin_bones", "bones"), &MetaHumanStrandData::set_skin_bones);
	ClassDB::bind_method(D_METHOD("get_skin_bones"), &MetaHumanStrandData::get_skin_bones);
	ClassDB::bind_method(D_METHOD("set_skin_weights", "weights"), &MetaHumanStrandData::set_skin_weights);
	ClassDB::bind_method(D_METHOD("get_skin_weights"), &MetaHumanStrandData::get_skin_weights);
	ClassDB::bind_method(D_METHOD("set_skin_roots", "roots"), &MetaHumanStrandData::set_skin_roots);
	ClassDB::bind_method(D_METHOD("get_skin_roots"), &MetaHumanStrandData::get_skin_roots);
	ClassDB::bind_method(D_METHOD("set_head_center", "center"), &MetaHumanStrandData::set_head_center);
	ClassDB::bind_method(D_METHOD("get_head_center"), &MetaHumanStrandData::get_head_center);
	ClassDB::bind_method(D_METHOD("set_density", "density"), &MetaHumanStrandData::set_density);
	ClassDB::bind_method(D_METHOD("get_density"), &MetaHumanStrandData::get_density);
	ClassDB::bind_method(D_METHOD("get_point_count"), &MetaHumanStrandData::get_point_count);
	ClassDB::bind_method(D_METHOD("get_strand_count"), &MetaHumanStrandData::get_strand_count);
	ClassDB::bind_method(D_METHOD("get_aabb"), &MetaHumanStrandData::get_aabb);

	ADD_PROPERTY(PropertyInfo(Variant::PACKED_FLOAT32_ARRAY, "points", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_STORAGE), "set_points", "get_points");
	ADD_PROPERTY(PropertyInfo(Variant::PACKED_INT32_ARRAY, "attributes", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_STORAGE), "set_attributes", "get_attributes");
	ADD_PROPERTY(PropertyInfo(Variant::PACKED_INT32_ARRAY, "root_bindings", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_STORAGE), "set_root_bindings", "get_root_bindings");
	ADD_PROPERTY(PropertyInfo(Variant::PACKED_INT32_ARRAY, "guide_bindings", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_STORAGE), "set_guide_bindings", "get_guide_bindings");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "density", PROPERTY_HINT_RESOURCE_TYPE, "MetaHumanHairDensity"), "set_density", "get_density");
	ADD_PROPERTY(PropertyInfo(Variant::PACKED_INT32_ARRAY, "skin_bones", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_STORAGE), "set_skin_bones", "get_skin_bones");
	ADD_PROPERTY(PropertyInfo(Variant::PACKED_FLOAT32_ARRAY, "skin_weights", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_STORAGE), "set_skin_weights", "get_skin_weights");
	ADD_PROPERTY(PropertyInfo(Variant::PACKED_VECTOR3_ARRAY, "skin_roots", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_STORAGE), "set_skin_roots", "get_skin_roots");
	ADD_PROPERTY(PropertyInfo(Variant::VECTOR3, "head_center", PROPERTY_HINT_NONE, "suffix:m"), "set_head_center", "get_head_center");

#define BIND_PARAMETER(m_type, m_name, m_hint, m_hint_string) \
	ClassDB::bind_method(D_METHOD("set_" #m_name, "value"), &MetaHumanStrandData::set_##m_name); \
	ClassDB::bind_method(D_METHOD("get_" #m_name), &MetaHumanStrandData::get_##m_name); \
	ADD_PROPERTY(PropertyInfo(m_type, #m_name, m_hint, m_hint_string), "set_" #m_name, "get_" #m_name);
	ADD_GROUP("Color", "");
	BIND_PARAMETER(Variant::COLOR, root_color, PROPERTY_HINT_COLOR_NO_ALPHA, "")
	BIND_PARAMETER(Variant::COLOR, tip_color, PROPERTY_HINT_COLOR_NO_ALPHA, "")
	BIND_PARAMETER(Variant::COLOR, variation_a, PROPERTY_HINT_COLOR_NO_ALPHA, "")
	BIND_PARAMETER(Variant::COLOR, variation_b, PROPERTY_HINT_COLOR_NO_ALPHA, "")
	BIND_PARAMETER(Variant::COLOR, hair_color, PROPERTY_HINT_COLOR_NO_ALPHA, "")
	BIND_PARAMETER(Variant::COLOR, white_color, PROPERTY_HINT_COLOR_NO_ALPHA, "")
	BIND_PARAMETER(Variant::FLOAT, white_amount, PROPERTY_HINT_RANGE, "0,1,0.01")
	ADD_GROUP("Shading", "");
	BIND_PARAMETER(Variant::FLOAT, roughness, PROPERTY_HINT_RANGE, "0,1,0.01")
	BIND_PARAMETER(Variant::FLOAT, specular, PROPERTY_HINT_RANGE, "0,1,0.01")
	BIND_PARAMETER(Variant::FLOAT, scatter, PROPERTY_HINT_RANGE, "0,1,0.01")
	BIND_PARAMETER(Variant::FLOAT, root_darkening, PROPERTY_HINT_RANGE, "0,1,0.01")
	ADD_GROUP("Width", "");
	BIND_PARAMETER(Variant::FLOAT, root_scale, PROPERTY_HINT_RANGE, "0,4,0.01,or_greater")
	BIND_PARAMETER(Variant::FLOAT, tip_scale, PROPERTY_HINT_RANGE, "0,4,0.01,or_greater")
	BIND_PARAMETER(Variant::FLOAT, width_scale, PROPERTY_HINT_RANGE, "0,4,0.01,or_greater")
#undef BIND_PARAMETER
}
