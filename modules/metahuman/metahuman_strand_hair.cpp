/**************************************************************************/
/*  metahuman_strand_hair.cpp                                             */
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

#include "metahuman_strand_hair.h"

#include "metahuman_hair_simulator.h"
#include "metahuman_strand_effect.h"

#include "core/config/engine.h"
#include "core/config/project_settings.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "core/os/os.h"
#include "core/templates/hash_map.h"
#include "core/templates/hash_set.h"
#include "scene/3d/camera_3d.h"
#include "scene/3d/skeleton_3d.h"
#include "scene/3d/visual_instance_3d.h"
#include "scene/main/viewport.h"
#include "scene/main/window.h"
#include "servers/rendering/rendering_server.h"

#ifdef RD_ENABLED
#include "servers/rendering/rendering_device.h"
#endif

namespace {

// Gathers, once a frame, what each viewport's effect needs: its heads; and
// hands the effect to the renderer for the viewport's render target.
class StrandHairManager : public Object {
	struct ViewportState {
		Ref<MetaHumanStrandEffect> effect;
		RID render_target;
	};

	HashSet<MetaHumanStrandHair *> hairs;
	HashMap<ObjectID, ViewportState> viewports;

	void _update() {
		RenderingServer *rs = RenderingServer::get_singleton();
		const bool enabled = GLOBAL_GET_CACHED(bool, "rendering/hair/strand_pass");
		HashMap<ObjectID, LocalVector<MetaHumanStrandHair *>> by_viewport;
		for (MetaHumanStrandHair *hair : hairs) {
			Viewport *viewport = hair->get_viewport();
			Camera3D *camera = viewport ? viewport->get_camera_3d() : nullptr;
			const bool active = enabled && camera && camera->get_projection() == Camera3D::PROJECTION_PERSPECTIVE && !viewport->is_using_xr() &&
					hair->is_visible_in_tree() && hair->get_strand_data().is_valid() && hair->get_strand_data()->is_valid();
			hair->set_strand_pass_active(active);
			if (active) {
				by_viewport[viewport->get_instance_id()].push_back(hair);
			}
		}

		// Viewports with nothing left to draw.
		LocalVector<ObjectID> gone;
		for (const KeyValue<ObjectID, ViewportState> &E : viewports) {
			if (!by_viewport.has(E.key)) {
				gone.push_back(E.key);
			}
		}
		for (const ObjectID &id : gone) {
			MetaHumanStrandEffect::attach(viewports[id].render_target, Ref<MetaHumanStrandEffect>());
			viewports.erase(id);
		}

		for (const KeyValue<ObjectID, LocalVector<MetaHumanStrandHair *>> &E : by_viewport) {
			Viewport *viewport = ObjectDB::get_instance<Viewport>(E.key);
			ViewportState &state = viewports[E.key];
			if (state.effect.is_null()) {
				state.effect.instantiate();
				state.render_target = rs->viewport_get_render_target(viewport->get_viewport_rid());
				MetaHumanStrandEffect::attach(state.render_target, state.effect);
			}

			MetaHumanStrandEffect::Frame frame;
			for (MetaHumanStrandHair *hair : E.value) {
				MetaHumanStrandEffect::Instance instance;
				instance.data = hair->get_strand_data();
				instance.transform = hair->get_strand_transform();
				instance.previous_transform = hair->get_previous_strand_transform(instance.transform);
				instance.guide_offsets = hair->get_guide_offsets(instance.guide_points, instance.previous_guide_offsets);
				frame.instances.push_back(instance);
			}
			state.effect->set_frame(frame);
		}
		// After every viewport has read them: what this frame drew is next frame's past.
		for (MetaHumanStrandHair *hair : hairs) {
			hair->remember_strand_transform();
		}
	}

public:
	void add(MetaHumanStrandHair *p_hair) {
		if (hairs.is_empty()) {
			RenderingServer::get_singleton()->connect("frame_pre_draw", callable_mp(this, &StrandHairManager::_update));
		}
		hairs.insert(p_hair);
	}

	void remove(MetaHumanStrandHair *p_hair) {
		if (!hairs.erase(p_hair) || !hairs.is_empty()) {
			return;
		}
		RenderingServer::get_singleton()->disconnect("frame_pre_draw", callable_mp(this, &StrandHairManager::_update));
		for (const KeyValue<ObjectID, ViewportState> &E : viewports) {
			MetaHumanStrandEffect::attach(E.value.render_target, Ref<MetaHumanStrandEffect>());
		}
		viewports.clear();
	}
};

StrandHairManager *manager = nullptr;

} // namespace

bool MetaHumanStrandHair::is_supported() {
#ifdef RD_ENABLED
	return RenderingDevice::get_singleton() && OS::get_singleton()->get_current_rendering_method() == "forward_plus";
#else
	return false;
#endif
}

void MetaHumanStrandHair::cleanup() {
	if (manager) {
		memdelete(manager);
		manager = nullptr;
	}
}

void MetaHumanStrandHair::set_skeleton_path(const NodePath &p_path) {
	_disconnect_skeleton();
	skeleton_path = p_path;
	if (is_inside_tree()) {
		_connect_skeleton();
	}
}

void MetaHumanStrandHair::set_fallback_meshes(const TypedArray<NodePath> &p_meshes) {
	const bool was_active = active;
	set_strand_pass_active(false);
	fallback_meshes = p_meshes;
	set_strand_pass_active(was_active);
}

void MetaHumanStrandHair::_update_head() {
	const Skeleton3D *skeleton = ObjectDB::get_instance<Skeleton3D>(skeleton_id);
	if (!skeleton) {
		return;
	}
	const int bone = skeleton->find_bone(head_bone);
	head_offset = bone < 0 ? Transform3D() : skeleton->get_bone_global_pose(bone) * skeleton->get_bone_global_rest(bone).affine_inverse();
}

void MetaHumanStrandHair::_connect_skeleton() {
	Skeleton3D *skeleton = Object::cast_to<Skeleton3D>(get_node_or_null(skeleton_path));
	if (!skeleton) {
		return;
	}
	skeleton_id = skeleton->get_instance_id();
	// Emitted while the modifiers' poses (the face rig's) are in place.
	skeleton->connect(SceneStringName(skeleton_updated), callable_mp(this, &MetaHumanStrandHair::_update_head));
	_update_head();
}

void MetaHumanStrandHair::_disconnect_skeleton() {
	Skeleton3D *skeleton = ObjectDB::get_instance<Skeleton3D>(skeleton_id);
	if (skeleton && skeleton->is_connected(SceneStringName(skeleton_updated), callable_mp(this, &MetaHumanStrandHair::_update_head))) {
		skeleton->disconnect(SceneStringName(skeleton_updated), callable_mp(this, &MetaHumanStrandHair::_update_head));
	}
	skeleton_id = ObjectID();
}

Transform3D MetaHumanStrandHair::get_strand_transform() const {
	const Skeleton3D *skeleton = ObjectDB::get_instance<Skeleton3D>(skeleton_id);
	return skeleton ? skeleton->get_global_transform() * head_offset : get_global_transform();
}

Transform3D MetaHumanStrandHair::get_previous_strand_transform(const Transform3D &p_current) const {
	// A frame after a gap has no past: what it shows has not moved from anywhere.
	return previous_frame == Engine::get_singleton()->get_frames_drawn() ? previous_transform : p_current;
}

PackedVector3Array MetaHumanStrandHair::get_guide_offsets(int &r_points, PackedVector3Array &r_previous) {
	PackedVector3Array offsets;
	r_points = 0;
	const MetaHumanHairSimulator *simulator = simulator_path.is_empty() ? nullptr : Object::cast_to<MetaHumanHairSimulator>(get_node_or_null(simulator_path));
	if (simulator && simulator->get_simulation().is_valid()) {
		offsets = simulator->get_guide_offsets();
		if (!offsets.is_empty()) {
			r_points = simulator->get_simulation()->get_point_count();
			// From the skeleton's space, which the meshes are skinned in, to the groom's.
			const Basis to_groom = head_offset.basis.inverse();
			Vector3 *write = offsets.ptrw();
			for (int i = 0; i < offsets.size(); i++) {
				write[i] = to_groom.xform(write[i]);
			}
		}
	}
	r_previous = previous_frame == Engine::get_singleton()->get_frames_drawn() && previous_guides.size() == offsets.size() ? previous_guides : offsets;
	previous_guides = offsets;
	return offsets;
}

void MetaHumanStrandHair::remember_strand_transform() {
	previous_transform = get_strand_transform();
	previous_frame = Engine::get_singleton()->get_frames_drawn() + 1;
}

void MetaHumanStrandHair::set_strand_pass_active(bool p_active) {
	if (p_active == active) {
		return;
	}
	active = p_active;
	if (!active) {
		for (const Hidden &h : hidden) {
			GeometryInstance3D *mesh = ObjectDB::get_instance<GeometryInstance3D>(h.node);
			if (mesh) {
				mesh->set_visible(h.visible);
				mesh->set_cast_shadows_setting(GeometryInstance3D::ShadowCastingSetting(h.cast_shadow));
			}
		}
		hidden.clear();
		return;
	}
	for (int i = 0; i < fallback_meshes.size(); i++) {
		GeometryInstance3D *mesh = Object::cast_to<GeometryInstance3D>(get_node_or_null(fallback_meshes[i]));
		if (!mesh) {
			continue;
		}
		const GeometryInstance3D::ShadowCastingSetting cast = mesh->get_cast_shadows_setting();
		hidden.push_back({ mesh->get_instance_id(), mesh->is_visible(), int(cast) });
		if (cast == GeometryInstance3D::SHADOW_CASTING_SETTING_OFF) {
			mesh->set_visible(false);
		} else {
			mesh->set_cast_shadows_setting(GeometryInstance3D::SHADOW_CASTING_SETTING_SHADOWS_ONLY);
		}
	}
}

void MetaHumanStrandHair::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_ENTER_TREE: {
			// Not in the editor: the editor's viewport has no Camera3D to put the pass on, and the ribbons'
			// settings must not be saved changed.
			if (Engine::get_singleton()->is_editor_hint() || !is_supported()) {
				break;
			}
			_connect_skeleton();
			if (!manager) {
				manager = memnew(StrandHairManager);
			}
			manager->add(this);
		} break;
		case NOTIFICATION_EXIT_TREE: {
			set_strand_pass_active(false);
			_disconnect_skeleton();
			if (manager) {
				manager->remove(this);
			}
		} break;
	}
}

void MetaHumanStrandHair::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_strand_data", "data"), &MetaHumanStrandHair::set_strand_data);
	ClassDB::bind_method(D_METHOD("get_strand_data"), &MetaHumanStrandHair::get_strand_data);
	ClassDB::bind_method(D_METHOD("set_skeleton_path", "path"), &MetaHumanStrandHair::set_skeleton_path);
	ClassDB::bind_method(D_METHOD("get_skeleton_path"), &MetaHumanStrandHair::get_skeleton_path);
	ClassDB::bind_method(D_METHOD("set_head_bone", "bone"), &MetaHumanStrandHair::set_head_bone);
	ClassDB::bind_method(D_METHOD("get_head_bone"), &MetaHumanStrandHair::get_head_bone);
	ClassDB::bind_method(D_METHOD("set_fallback_meshes", "meshes"), &MetaHumanStrandHair::set_fallback_meshes);
	ClassDB::bind_method(D_METHOD("get_fallback_meshes"), &MetaHumanStrandHair::get_fallback_meshes);
	ClassDB::bind_method(D_METHOD("get_strand_transform"), &MetaHumanStrandHair::get_strand_transform);
	ClassDB::bind_method(D_METHOD("is_strand_pass_active"), &MetaHumanStrandHair::is_strand_pass_active);
	ClassDB::bind_method(D_METHOD("set_simulator_path", "path"), &MetaHumanStrandHair::set_simulator_path);
	ClassDB::bind_method(D_METHOD("get_simulator_path"), &MetaHumanStrandHair::get_simulator_path);

	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "strand_data", PROPERTY_HINT_RESOURCE_TYPE, "MetaHumanStrandData"), "set_strand_data", "get_strand_data");
	ADD_PROPERTY(PropertyInfo(Variant::NODE_PATH, "skeleton_path", PROPERTY_HINT_NODE_PATH_VALID_TYPES, "Skeleton3D"), "set_skeleton_path", "get_skeleton_path");
	ADD_PROPERTY(PropertyInfo(Variant::STRING_NAME, "head_bone"), "set_head_bone", "get_head_bone");
	ADD_PROPERTY(PropertyInfo(Variant::NODE_PATH, "simulator_path", PROPERTY_HINT_NODE_PATH_VALID_TYPES, "MetaHumanHairSimulator"), "set_simulator_path", "get_simulator_path");
	ADD_PROPERTY(PropertyInfo(Variant::ARRAY, "fallback_meshes", PROPERTY_HINT_ARRAY_TYPE, "NodePath"), "set_fallback_meshes", "get_fallback_meshes");
}
