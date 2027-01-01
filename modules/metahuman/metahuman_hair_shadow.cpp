/**************************************************************************/
/*  metahuman_hair_shadow.cpp                                             */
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

#include "metahuman_hair_shadow.h"

#include "core/object/class_db.h"
#include "scene/3d/mesh_instance_3d.h"
#include "scene/3d/skeleton_3d.h"
#include "scene/resources/image_texture.h"
#include "servers/rendering/rendering_server.h"

void MetaHumanHairShadow::set_hair_density(const Ref<MetaHumanHairDensity> &p_density) {
	hair_density = p_density;
	maps_dirty = true;
}

void MetaHumanHairShadow::set_skin_density(const Ref<MetaHumanHairDensity> &p_density) {
	skin_density = p_density;
	maps_dirty = true;
}

void MetaHumanHairShadow::set_hair_meshes(const TypedArray<NodePath> &p_meshes) {
	hair_meshes = p_meshes;
	maps_dirty = true;
}

void MetaHumanHairShadow::set_skin_meshes(const TypedArray<NodePath> &p_meshes) {
	skin_meshes = p_meshes;
	maps_dirty = true;
}

void MetaHumanHairShadow::_apply_maps() {
	if (maps_dirty) {
		maps_dirty = false;
		mapped.clear();
		// Meshes listed since the head last moved need its transform too.
		transform_dirty = true;
	}
	const auto apply = [&](const TypedArray<NodePath> &p_meshes, const Ref<MetaHumanHairDensity> &p_density) {
		if (p_density.is_null() || !p_density->is_valid()) {
			return;
		}
		for (int i = 0; i < p_meshes.size(); i++) {
			const MeshInstance3D *mesh = Object::cast_to<MeshInstance3D>(get_node_or_null(p_meshes[i]));
			if (!mesh || mesh->get_mesh().is_null()) {
				continue;
			}
			for (int s = 0; s < mesh->get_mesh()->get_surface_count(); s++) {
				const Ref<Material> material = mesh->get_active_material(s);
				if (material.is_null() || mapped.has(material->get_rid())) {
					continue;
				}
				const Ref<ImageTexture3D> texture = p_density->get_texture();
				ERR_FAIL_COND(texture.is_null());
				mapped.insert(material->get_rid());
				RenderingServer::get_singleton()->material_set_param(material->get_rid(), SNAME("hair_density"), texture->get_rid());
				RenderingServer::get_singleton()->material_set_param(material->get_rid(), SNAME("hair_grid_origin"), p_density->get_origin());
				RenderingServer::get_singleton()->material_set_param(material->get_rid(), SNAME("hair_grid_extent"), p_density->get_extent());
			}
		}
	};
	apply(hair_meshes, hair_density);
	apply(skin_meshes, skin_density);
}

void MetaHumanHairShadow::_set_mesh_parameter(const StringName &p_name, const Variant &p_value) const {
	for (const TypedArray<NodePath> *meshes : { &hair_meshes, &skin_meshes }) {
		for (int i = 0; i < meshes->size(); i++) {
			const MeshInstance3D *mesh = Object::cast_to<MeshInstance3D>(get_node_or_null((*meshes)[i]));
			if (mesh) {
				RenderingServer::get_singleton()->instance_geometry_set_shader_parameter(mesh->get_instance(), p_name, p_value);
			}
		}
	}
}

// Tells the meshes' shaders to do without the grids: they would stay where the head was.
void MetaHumanHairShadow::_unfollow() {
	transform_dirty = true;
	_set_mesh_parameter(SNAME("hair_head_followed"), 0.0);
}

void MetaHumanHairShadow::_apply_transform(const Transform3D &p_rest_from_posed) {
	sent = p_rest_from_posed;
	transform_dirty = false;
	// The three rows of the 3 x 4 matrix.
	static const char *const NAMES[3] = { "hair_head_x", "hair_head_y", "hair_head_z" };
	for (int row = 0; row < 3; row++) {
		const Vector3 basis_row = p_rest_from_posed.basis.rows[row];
		_set_mesh_parameter(StringName(NAMES[row]), Vector4(basis_row.x, basis_row.y, basis_row.z, p_rest_from_posed.origin[row]));
	}
	_set_mesh_parameter(SNAME("hair_head_followed"), 1.0);
}

void MetaHumanHairShadow::_set_active(bool p_active) {
	// _unfollow() leaves transform_dirty set, so switched on again the head is sent, moved or not.
	if (!p_active) {
		_unfollow();
	}
}

void MetaHumanHairShadow::_notification(int p_what) {
	if (p_what == NOTIFICATION_READY) {
		// Before the skeleton's first update, for a head that is never posed.
		_apply_maps();
	} else if (p_what == NOTIFICATION_EXIT_TREE) {
		// Freed, or taken out of the tree while the meshes stay.
		_unfollow();
	}
}

void MetaHumanHairShadow::_process_modification(double p_delta) {
	const Skeleton3D *skeleton = get_skeleton();
	if (!skeleton) {
		return;
	}
	_apply_maps();
	const int bone = skeleton->find_bone(head_bone);
	if (bone < 0) {
		return;
	}
	const Transform3D transform = rest_from_posed(skeleton->get_bone_global_pose(bone), skeleton->get_bone_global_rest(bone));
	if (transform_dirty || !transform.is_equal_approx(sent)) {
		_apply_transform(transform);
	}
}

void MetaHumanHairShadow::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_head_bone", "bone"), &MetaHumanHairShadow::set_head_bone);
	ClassDB::bind_method(D_METHOD("get_head_bone"), &MetaHumanHairShadow::get_head_bone);
	ClassDB::bind_method(D_METHOD("set_hair_density", "density"), &MetaHumanHairShadow::set_hair_density);
	ClassDB::bind_method(D_METHOD("get_hair_density"), &MetaHumanHairShadow::get_hair_density);
	ClassDB::bind_method(D_METHOD("set_skin_density", "density"), &MetaHumanHairShadow::set_skin_density);
	ClassDB::bind_method(D_METHOD("get_skin_density"), &MetaHumanHairShadow::get_skin_density);
	ClassDB::bind_method(D_METHOD("set_hair_meshes", "meshes"), &MetaHumanHairShadow::set_hair_meshes);
	ClassDB::bind_method(D_METHOD("get_hair_meshes"), &MetaHumanHairShadow::get_hair_meshes);
	ClassDB::bind_method(D_METHOD("set_skin_meshes", "meshes"), &MetaHumanHairShadow::set_skin_meshes);
	ClassDB::bind_method(D_METHOD("get_skin_meshes"), &MetaHumanHairShadow::get_skin_meshes);

	ADD_PROPERTY(PropertyInfo(Variant::STRING_NAME, "head_bone"), "set_head_bone", "get_head_bone");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "hair_density", PROPERTY_HINT_RESOURCE_TYPE, "MetaHumanHairDensity"), "set_hair_density", "get_hair_density");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "skin_density", PROPERTY_HINT_RESOURCE_TYPE, "MetaHumanHairDensity"), "set_skin_density", "get_skin_density");
	ADD_PROPERTY(PropertyInfo(Variant::ARRAY, "hair_meshes", PROPERTY_HINT_ARRAY_TYPE, "NodePath"), "set_hair_meshes", "get_hair_meshes");
	ADD_PROPERTY(PropertyInfo(Variant::ARRAY, "skin_meshes", PROPERTY_HINT_ARRAY_TYPE, "NodePath"), "set_skin_meshes", "get_skin_meshes");
}
