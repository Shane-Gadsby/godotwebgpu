/**************************************************************************/
/*  metahuman_strand_import.cpp                                           */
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

#include "metahuman_strand_import.h"

#include "../metahuman_strand_data.h"
#include "../metahuman_strand_hair.h"
#include "metahuman_groom.h"
#include "metahuman_hair.h"

#include "core/math/geometry_3d.h"
#include "core/templates/hash_map.h"
#include "scene/3d/importer_mesh_instance_3d.h"
#include "scene/3d/skeleton_3d.h"
#include "scene/resources/3d/importer_mesh.h"
#include "scene/resources/material.h"

namespace {

// The density grid's voxel, meters.
constexpr float DENSITY_VOXEL = 0.003f;
// A strand's width where the groom file gives none, meters.
constexpr float DEFAULT_WIDTH = 0.0001f;
// How far the reduced strand may stray from the groom's curve, and its longest segment, meters.
constexpr float REDUCE_TOLERANCE = 0.00025f;
constexpr float REDUCE_MAX_SEGMENT = 0.02f;
// The same for face grooms, whose curls are smaller: fuzz is 1.3 mm long.
constexpr float FACE_REDUCE_TOLERANCE = 0.00008f;
// Steps of skin weight in which face strands are told apart.
constexpr int SKIN_WEIGHT_STEPS = 64;

// Finds the point of the head nearest a strand root.
class HeadBinding {
	const Ref<TriangleMesh> head;
	const float scale;
	static constexpr float CELL = 0.01f; // Meters.
	HashMap<Vector3i, LocalVector<int>> cells; // Vertices.
	LocalVector<LocalVector<int>> vertex_triangles;

	Vector3i _cell(const Vector3 &p_meters) const { return Vector3i((p_meters / CELL).floor()); }

public:
	HeadBinding(const Ref<TriangleMesh> &p_head, float p_scale) :
			head(p_head), scale(p_scale) {
		const Vector<Vector3> &vertices = head->get_vertices();
		for (int i = 0; i < vertices.size(); i++) {
			cells[_cell(vertices[i] / scale)].push_back(i);
		}
		vertex_triangles.resize(vertices.size());
		const Vector<TriangleMesh::Triangle> &triangles = head->get_triangles();
		for (int t = 0; t < triangles.size(); t++) {
			for (int k = 0; k < 3; k++) {
				vertex_triangles[triangles[t].indices[k]].push_back(t);
			}
		}
	}

	// The triangle and the barycentrics of its second and third corners, packed.
	void bind(const Vector3 &p_root, int &r_triangle, uint32_t &r_barycentrics) const {
		r_triangle = -1;
		r_barycentrics = 0;
		const Vector<Vector3> &vertices = head->get_vertices();
		const Vector3i center = _cell(p_root);
		int nearest = -1;
		float best = Math::INF;
		for (int radius = 1; radius <= 8 && nearest < 0; radius *= 2) {
			for (int z = -radius; z <= radius; z++) {
				for (int y = -radius; y <= radius; y++) {
					for (int x = -radius; x <= radius; x++) {
						const LocalVector<int> *cell = cells.getptr(center + Vector3i(x, y, z));
						if (!cell) {
							continue;
						}
						for (int v : *cell) {
							const float d = (vertices[v] / scale).distance_squared_to(p_root);
							if (d < best) {
								best = d;
								nearest = v;
							}
						}
					}
				}
			}
		}
		if (nearest < 0) {
			return;
		}
		const Vector3 root = p_root * scale;
		best = Math::INF;
		Vector3 closest;
		for (int t : vertex_triangles[nearest]) {
			const int *indices = head->get_triangles()[t].indices;
			const Face3 face(vertices[indices[0]], vertices[indices[1]], vertices[indices[2]]);
			const Vector3 point = face.get_closest_point_to(root);
			const float d = point.distance_squared_to(root);
			if (d < best) {
				best = d;
				closest = point;
				r_triangle = t;
			}
		}
		if (r_triangle < 0) {
			return;
		}
		const int *indices = head->get_triangles()[r_triangle].indices;
		const Vector3 weights = Geometry3D::triangle_get_barycentric_coords(vertices[indices[0]], vertices[indices[1]], vertices[indices[2]], closest);
		r_barycentrics = uint32_t(CLAMP(weights.y, 0.0f, 1.0f) * 65535.0f) | (uint32_t(CLAMP(weights.z, 0.0f, 1.0f) * 65535.0f) << 16);
	}
};

// Gives each strand the four strongest weights of the head vertex nearest its root, as its ribbon has them,
// in clusters of strands with the same ones (MetaHumanStrandData::get_skin_offsets()).
void _bind_skin(const MetaHumanSkinSurface &p_surface, const LocalVector<Vector3> &p_roots, const Ref<MetaHumanStrandData> &p_data) {
	HashMap<String, int> clusters;
	HashMap<int, int> by_vertex;
	PackedInt32Array bones;
	PackedFloat32Array weights;
	PackedVector3Array roots;
	PackedInt32Array bindings;
	for (const Vector3 &root : p_roots) {
		const int vertex = p_surface.nearest(root);
		const int *known = by_vertex.getptr(vertex);
		if (known) {
			bindings.push_back(*known);
			continue;
		}
		int bones8[8];
		float weights8[8];
		p_surface.get_weights(vertex, bones8, weights8);
		int order[8] = { 0, 1, 2, 3, 4, 5, 6, 7 };
		for (int i = 1; i < 8; i++) {
			for (int j = i; j > 0 && weights8[order[j]] > weights8[order[j - 1]]; j--) {
				SWAP(order[j], order[j - 1]);
			}
		}
		float total = 0.0f;
		for (int k = 0; k < 4; k++) {
			total += weights8[order[k]];
		}
		int cluster_bones[4];
		float cluster_weights[4];
		String key;
		for (int k = 0; k < 4; k++) {
			const int step = total > 0.0f ? int(Math::round(weights8[order[k]] / total * SKIN_WEIGHT_STEPS)) : (k == 0 ? SKIN_WEIGHT_STEPS : 0);
			cluster_bones[k] = step > 0 ? bones8[order[k]] : 0;
			cluster_weights[k] = float(step) / SKIN_WEIGHT_STEPS;
			key += itos(cluster_bones[k]) + ":" + itos(step) + " ";
		}
		const int *found = clusters.getptr(key);
		const int cluster = found ? *found : roots.size();
		if (!found) {
			clusters[key] = cluster;
			// The first strand's root stands for the cluster; any point would do.
			roots.push_back(root);
			for (int k = 0; k < 4; k++) {
				bones.push_back(cluster_bones[k]);
				weights.push_back(cluster_weights[k]);
			}
		}
		by_vertex[vertex] = cluster;
		bindings.push_back(cluster);
	}
	p_data->set_skin_bones(bones);
	p_data->set_skin_weights(weights);
	p_data->set_skin_roots(roots);
	p_data->set_guide_bindings(bindings);
}

Ref<MetaHumanStrandData> _build(const MetaHumanGroom &p_groom, const Ref<TriangleMesh> &p_head, float p_head_scale, const MetaHumanStrandImport::FaceGroom *p_face) {
	LocalVector<uint32_t> curves;
	LocalVector<Vector3> roots;
	for (uint32_t c = 0; c < p_groom.get_curve_count(); c++) {
		if (p_groom.is_guide[c] || p_groom.get_curve_size(c) < 2) {
			continue;
		}
		curves.push_back(c);
		roots.push_back(p_groom.points[p_groom.curve_offsets[c]]);
	}
	if (curves.is_empty()) {
		return Ref<MetaHumanStrandData>();
	}
	LocalVector<uint32_t> order;
	MetaHumanStrandData::sort_strands(roots, order);

	const HeadBinding binding(p_head, p_head_scale);
	LocalVector<float> point_values;
	LocalVector<int32_t> attribute_values;
	PackedInt32Array bindings;
	bindings.resize(curves.size() * 2);
	// The simulation guides each strand follows, as the ribbons have them.
	const bool guided = !p_face && p_groom.sim_curve_a.size() == p_groom.get_curve_count() && p_groom.sim_weight_a.size() == p_groom.get_curve_count();
	// The roots in the strands' order.
	LocalVector<Vector3> ordered_roots;
	PackedInt32Array guides;
	int32_t *bound = bindings.ptrw();
	LocalVector<int> kept;
	LocalVector<float> along;
	for (uint32_t s = 0; s < order.size(); s++) {
		const uint32_t curve = curves[order[s]];
		const uint32_t first = p_groom.curve_offsets[curve];
		const int size = p_groom.get_curve_size(curve);
		// Arc length at each of the groom's points, so that dropping some moves no color or width.
		along.resize(size);
		along[0] = 0.0f;
		for (int i = 1; i < size; i++) {
			along[i] = along[i - 1] + p_groom.points[first + i].distance_to(p_groom.points[first + i - 1]);
		}
		const float total = along[size - 1];
		// A second hash of the strand, for its color: the order already used one.
		uint32_t hash = curve * 0x2545f491u;
		hash ^= hash >> 13;
		hash *= 0x846ca68bu;
		hash ^= hash >> 16;
		const float seed = float(hash & 1023u) / 1023.0f;
		ordered_roots.push_back(p_groom.points[first]);
		MetaHumanStrandData::reduce_strand(&p_groom.points[first], size, p_face ? FACE_REDUCE_TOLERANCE : REDUCE_TOLERANCE, REDUCE_MAX_SEGMENT, kept);
		for (uint32_t k = 0; k < kept.size(); k++) {
			const int i = kept[k];
			const Vector3 p = p_groom.points[first + i];
			point_values.push_back(p.x);
			point_values.push_back(p.y);
			point_values.push_back(p.z);
			point_values.push_back(p_groom.widths.is_empty() ? DEFAULT_WIDTH : p_groom.widths[first + i]);
			attribute_values.push_back(int32_t(MetaHumanStrandData::pack_attribute(total > 0.0f ? along[i] / total : 0.0f, seed, k + 1 == kept.size())));
		}
		int triangle = -1;
		uint32_t barycentrics = 0;
		binding.bind(p_groom.points[first], triangle, barycentrics);
		*bound++ = triangle;
		*bound++ = int32_t(barycentrics);
		if (guided) {
			const int a = MAX(p_groom.sim_curve_a[curve], 0);
			const bool second = curve < p_groom.sim_curve_b.size() && p_groom.sim_curve_b[curve] >= 0;
			guides.push_back(int32_t(MetaHumanStrandData::pack_guides(a, second ? p_groom.sim_curve_b[curve] : a, p_groom.sim_curve_b.is_empty() ? 1.0f : p_groom.sim_weight_a[curve])));
		}
	}
	PackedFloat32Array points;
	points.resize(point_values.size());
	memcpy(points.ptrw(), point_values.ptr(), point_values.size() * sizeof(float));
	PackedInt32Array attributes;
	attributes.resize(attribute_values.size());
	memcpy(attributes.ptrw(), attribute_values.ptr(), attribute_values.size() * sizeof(int32_t));

	Ref<MetaHumanStrandData> data;
	data.instantiate();
	data->set_points(points);
	data->set_attributes(attributes);
	data->set_root_bindings(bindings);
	data->set_guide_bindings(guides);
	if (p_face) {
		_bind_skin(*p_face->surface, ordered_roots, data);
		data->set_head_center(p_face->head_center);
	}
	// A face groom lies within a voxel of the skin, which a solid head in the grid would blacken: the head's
	// shadow there is the shadow maps' alone.
	data->set_density(MetaHumanHairDensity::build(points, attributes, p_face ? Ref<TriangleMesh>() : p_head, p_head_scale, DENSITY_VOXEL));
	return data;
}

// The colors and widths the importer gave the groom's ribbons.
void _copy_material(const Ref<ShaderMaterial> &p_material, const Ref<MetaHumanStrandData> &p_data) {
	const auto color = [&](const char *p_name, void (MetaHumanStrandData::*p_setter)(Color)) {
		const Variant value = p_material->get_shader_parameter(p_name);
		if (value.get_type() == Variant::COLOR) {
			(p_data.ptr()->*p_setter)(value);
		}
	};
	const auto number = [&](const char *p_name, void (MetaHumanStrandData::*p_setter)(float)) {
		const Variant value = p_material->get_shader_parameter(p_name);
		if (value.get_type() == Variant::FLOAT || value.get_type() == Variant::INT) {
			(p_data.ptr()->*p_setter)(value);
		}
	};
	color("root_color", &MetaHumanStrandData::set_root_color);
	color("tip_color", &MetaHumanStrandData::set_tip_color);
	// The pass adds (variation - hair_color) to the color along the strand. A ribbon material gives
	// either those colors, or per channel factors on the color.
	const Variant factor_a = p_material->get_shader_parameter("variation_a");
	const Variant factor_b = p_material->get_shader_parameter("variation_b");
	if (factor_a.get_type() == Variant::VECTOR3 && factor_b.get_type() == Variant::VECTOR3) {
		const Color base = p_data->get_root_color().srgb_to_linear();
		const auto scaled = [&base](const Vector3 &p_factor) {
			return Color(base.r * p_factor.x, base.g * p_factor.y, base.b * p_factor.z).linear_to_srgb();
		};
		p_data->set_hair_color(p_data->get_root_color());
		p_data->set_variation_a(scaled(factor_a));
		p_data->set_variation_b(scaled(factor_b));
	} else {
		color("hair_color", &MetaHumanStrandData::set_hair_color);
		color("variation_a", &MetaHumanStrandData::set_variation_a);
		color("variation_b", &MetaHumanStrandData::set_variation_b);
	}
	color("white_color", &MetaHumanStrandData::set_white_color);
	number("white_amount", &MetaHumanStrandData::set_white_amount);
	number("roughness", &MetaHumanStrandData::set_roughness);
	number("specular", &MetaHumanStrandData::set_specular);
	number("scatter", &MetaHumanStrandData::set_scatter);
	number("root_darkening", &MetaHumanStrandData::set_root_darkening);
	number("root_scale", &MetaHumanStrandData::set_root_scale);
	number("tip_scale", &MetaHumanStrandData::set_tip_scale);
	number("width_scale", &MetaHumanStrandData::set_width_scale);
}

} // namespace

void MetaHumanStrandImport::add(Skeleton3D *p_skeleton, const String &p_groom_path, float p_hair_width, const Ref<TriangleMesh> &p_head, float p_head_scale, const NodePath &p_simulator, const FaceGroom *p_face, const Ref<ShaderMaterial> &p_material) {
	ERR_FAIL_COND(p_face && (!p_face->surface || p_face->surface->is_empty()));
	ERR_FAIL_NULL(p_skeleton);
	ERR_FAIL_COND_MSG(p_head.is_null(), "MetaHuman: no head LOD 0 to bind the strand hair to.");
	const String basename = p_groom_path.get_file().get_basename();

	TypedArray<NodePath> meshes;
	Ref<ShaderMaterial> material = p_material;
	for (int i = 0; i < p_skeleton->get_child_count(); i++) {
		ImporterMeshInstance3D *instance = Object::cast_to<ImporterMeshInstance3D>(p_skeleton->get_child(i));
		if (!instance) {
			continue;
		}
		const String name = instance->get_name();
		// The groom's representations: <groom>_strands..., <groom>_shell..., <groom>_shadow.
		if (!name.begins_with(basename + "_strands") && !name.begins_with(basename + "_shell") && !name.begins_with(basename + "_shadow")) {
			continue;
		}
		meshes.push_back(NodePath("../" + name));
		const Ref<ImporterMesh> mesh = instance->get_mesh();
		if (material.is_null() && name.begins_with(basename + "_strands") && mesh.is_valid() && mesh->get_surface_count() > 0) {
			material = mesh->get_surface_material(0);
		}
	}

	// A face groom the import options leave out has no ribbons to replace.
	if (p_face && meshes.is_empty()) {
		return;
	}
	MetaHumanGroom groom;
	if (MetaHumanGroom::load(p_groom_path, groom) != OK) {
		return;
	}
	groom.widen_to(p_hair_width);
	const Ref<MetaHumanStrandData> data = _build(groom, p_head, p_head_scale, p_face);
	ERR_FAIL_COND_MSG(data.is_null(), vformat("MetaHuman: groom '%s' has no strands for the strand pass.", p_groom_path));
	data->set_name(basename);
	if (p_face) {
		// What the blended ribbons' shader defaults to; a dense beard's material says otherwise below.
		data->set_root_darkening(1.0);
	}
	if (material.is_valid()) {
		_copy_material(material, data);
	}

	MetaHumanStrandHair *hair = memnew(MetaHumanStrandHair);
	hair->set_name(basename + "_strand_pass");
	hair->set_strand_data(data);
	hair->set_fallback_meshes(meshes);
	hair->set_simulator_path(p_simulator);
	if (p_face) {
		hair->set_face_hair(true);
		hair->set_visible_distance(p_face->visible_distance);
		hair->set_visible_margin(p_face->visible_margin);
	}
	p_skeleton->add_child(hair, true);
	hair->set_owner(p_skeleton->get_owner());
	print_verbose(vformat("MetaHuman: groom '%s': %d strands, %d points for the strand pass.", p_groom_path, data->get_strand_count(), data->get_point_count()));
}
