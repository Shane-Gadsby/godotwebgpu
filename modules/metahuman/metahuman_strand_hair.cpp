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

#include "metahuman_strand_effect.h"

#include "core/config/engine.h"
#include "core/config/project_settings.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "core/os/os.h"
#include "core/templates/hash_map.h"
#include "core/templates/hash_set.h"
#include "scene/3d/camera_3d.h"
#include "scene/3d/light_3d.h"
#include "scene/3d/skeleton_3d.h"
#include "scene/3d/visual_instance_3d.h"
#include "scene/main/scene_tree.h"
#include "scene/main/viewport.h"
#include "scene/main/window.h"
#include "scene/resources/3d/sky_material.h"
#include "scene/resources/3d/world_3d.h"
#include "scene/resources/environment.h"
#include "scene/resources/sky.h"
#include "servers/rendering/rendering_server.h"

#ifdef RD_ENABLED
#include "servers/rendering/rendering_device.h"
#endif

namespace {

// Gathers, once a frame, what each viewport's effect needs: its heads, the lights and the ambient light; and
// puts the effect on the viewport's camera beside whatever compositor effects the project has there.
class StrandHairManager : public Object {
	struct ViewportState {
		Ref<MetaHumanStrandEffect> effect;
		RID compositor;
		ObjectID camera;
		Vector<RID> effects;
	};

	HashSet<MetaHumanStrandHair *> hairs;
	HashMap<ObjectID, ViewportState> viewports;
	HashSet<ObjectID> lights;
	ObjectID tree;

	void _node_added(Node *p_node) {
		if (Object::cast_to<Light3D>(p_node)) {
			lights.insert(p_node->get_instance_id());
		}
	}

	void _node_removed(Node *p_node) {
		lights.erase(p_node->get_instance_id());
	}

	void _find_lights(Node *p_node) {
		_node_added(p_node);
		for (int i = 0; i < p_node->get_child_count(true); i++) {
			_find_lights(p_node->get_child(i, true));
		}
	}

	// Puts the camera's own compositor back.
	void _release(ViewportState &p_state) {
		Camera3D *camera = ObjectDB::get_instance<Camera3D>(p_state.camera);
		RenderingServer *rs = RenderingServer::get_singleton();
		if (camera) {
			const Ref<Compositor> own = camera->get_compositor();
			rs->camera_set_compositor(camera->get_camera(), own.is_valid() ? own->get_rid() : RID());
		}
		p_state.camera = ObjectID();
	}

	void _free_state(ViewportState &p_state) {
		_release(p_state);
		if (p_state.compositor.is_valid()) {
			RenderingServer::get_singleton()->free_rid(p_state.compositor);
		}
	}

	static Color _ambient(const Ref<Environment> &p_environment) {
		const Color clear = RenderingServer::get_singleton()->get_default_clear_color().srgb_to_linear();
		if (p_environment.is_null()) {
			return clear;
		}
		const float energy = p_environment->get_ambient_light_energy();
		Color color = p_environment->get_ambient_light_color().srgb_to_linear();
		const Environment::AmbientSource source = p_environment->get_ambient_source();
		if (source == Environment::AMBIENT_SOURCE_DISABLED) {
			return Color(0, 0, 0);
		}
		if (source == Environment::AMBIENT_SOURCE_COLOR) {
			return color * energy;
		}
		const Environment::BGMode background = p_environment->get_background();
		Color from_background = clear;
		if (background == Environment::BG_COLOR) {
			from_background = p_environment->get_bg_color().srgb_to_linear();
		} else if (background == Environment::BG_SKY || source == Environment::AMBIENT_SOURCE_SKY) {
			// The sky's radiance is not readable here: average a procedural sky's colors, else mid grey.
			from_background = Color(0.2, 0.2, 0.2);
			const Ref<Sky> sky = p_environment->get_sky();
			if (sky.is_valid()) {
				const Ref<ProceduralSkyMaterial> material = sky->get_material();
				if (material.is_valid()) {
					from_background = (material->get_sky_top_color().srgb_to_linear() + material->get_sky_horizon_color().srgb_to_linear() * 2.0 + material->get_ground_bottom_color().srgb_to_linear()) * 0.25;
				}
			}
		}
		from_background *= p_environment->get_bg_energy_multiplier();
		return from_background * energy;
	}

	// The strongest directional lights and, by what reaches the nearest head, the strongest omni and spot
	// lights.
	void _gather_lights(const Ref<World3D> &p_world, const LocalVector<Vector3> &p_heads, LocalVector<MetaHumanStrandEffect::Light> &r_lights) {
		struct Ranked {
			float strength = 0.0;
			MetaHumanStrandEffect::Light light;
			bool operator<(const Ranked &p_other) const { return strength > p_other.strength; }
		};
		LocalVector<Ranked> directional;
		LocalVector<Ranked> local;
		const bool physical = GLOBAL_GET_CACHED(bool, "rendering/lights_and_shadows/use_physical_light_units");
		for (const ObjectID &id : lights) {
			const Light3D *node = ObjectDB::get_instance<Light3D>(id);
			if (!node || !node->is_visible_in_tree() || node->get_world_3d() != p_world) {
				continue;
			}
			const bool is_directional = Object::cast_to<DirectionalLight3D>(node) != nullptr;
			const bool is_spot = Object::cast_to<SpotLight3D>(node) != nullptr;
			const bool is_omni = Object::cast_to<OmniLight3D>(node) != nullptr;
			if (!is_directional && !is_spot && !is_omni) {
				continue; // Area lights: not in this pass yet.
			}
			Ranked ranked;
			MetaHumanStrandEffect::Light &out = ranked.light;
			float energy = node->get_param(Light3D::PARAM_ENERGY) * (node->is_negative() ? -1.0f : 1.0f);
			if (physical) {
				energy *= node->get_param(Light3D::PARAM_INTENSITY);
				if (!is_directional) {
					energy /= is_omni ? Math::PI * 4.0f : Math::PI;
				}
			} else {
				energy *= Math::PI;
			}
			out.color = node->get_color().srgb_to_linear() * energy;
			const Transform3D xform = node->get_global_transform();
			const Vector3 axis = xform.basis.get_column(Vector3::AXIS_Z).normalized();
			if (is_directional) {
				out.type = MetaHumanStrandEffect::LIGHT_DIRECTIONAL;
				out.direction = axis;
				ranked.strength = Math::abs(out.color.get_luminance());
				directional.push_back(ranked);
				continue;
			}
			out.type = is_spot ? MetaHumanStrandEffect::LIGHT_SPOT : MetaHumanStrandEffect::LIGHT_OMNI;
			out.position = xform.origin;
			out.direction = -axis;
			out.range = node->get_param(Light3D::PARAM_RANGE);
			out.decay = node->get_param(Light3D::PARAM_ATTENUATION);
			if (is_spot) {
				out.spot_angle = node->get_param(Light3D::PARAM_SPOT_ANGLE);
				out.spot_attenuation = node->get_param(Light3D::PARAM_SPOT_ATTENUATION);
			}
			for (const Vector3 &head : p_heads) {
				const float distance = MAX(0.05f, float(head.distance_to(out.position)));
				float falloff = distance / MAX(out.range, 0.001f);
				falloff = MAX(1.0f - falloff * falloff * falloff * falloff, 0.0f);
				falloff = falloff * falloff * Math::pow(distance, -out.decay);
				ranked.strength = MAX(ranked.strength, Math::abs(out.color.get_luminance()) * falloff);
			}
			if (ranked.strength > 0.0f) {
				local.push_back(ranked);
			}
		}
		directional.sort();
		local.sort();
		for (uint32_t i = 0; i < MIN(directional.size(), uint32_t(MetaHumanStrandEffect::MAX_DIRECTIONAL_LIGHTS)); i++) {
			r_lights.push_back(directional[i].light);
		}
		for (uint32_t i = 0; i < MIN(local.size(), uint32_t(MetaHumanStrandEffect::MAX_LOCAL_LIGHTS)); i++) {
			r_lights.push_back(local[i].light);
		}
	}

	void _update() {
		RenderingServer *rs = RenderingServer::get_singleton();
		HashMap<ObjectID, LocalVector<MetaHumanStrandHair *>> by_viewport;
		for (MetaHumanStrandHair *hair : hairs) {
			Viewport *viewport = hair->get_viewport();
			Camera3D *camera = viewport ? viewport->get_camera_3d() : nullptr;
			const bool active = camera && camera->get_projection() == Camera3D::PROJECTION_PERSPECTIVE && !viewport->is_using_xr() &&
					hair->is_visible_in_tree() && hair->get_strand_data().is_valid() && hair->get_strand_data()->is_valid();
			hair->set_strand_pass_active(active);
			if (active) {
				by_viewport[viewport->get_instance_id()].push_back(hair);
			}
		}

		// Viewports with nothing left to draw give their cameras back.
		LocalVector<ObjectID> gone;
		for (const KeyValue<ObjectID, ViewportState> &E : viewports) {
			if (!by_viewport.has(E.key)) {
				gone.push_back(E.key);
			}
		}
		for (const ObjectID &id : gone) {
			_free_state(viewports[id]);
			viewports.erase(id);
		}

		for (const KeyValue<ObjectID, LocalVector<MetaHumanStrandHair *>> &E : by_viewport) {
			Viewport *viewport = ObjectDB::get_instance<Viewport>(E.key);
			Camera3D *camera = viewport->get_camera_3d();
			const Ref<World3D> world = viewport->find_world_3d();
			ViewportState &state = viewports[E.key];
			if (state.effect.is_null()) {
				state.effect.instantiate();
				state.compositor = rs->compositor_create();
			}

			MetaHumanStrandEffect::Frame frame;
			LocalVector<Vector3> heads;
			for (MetaHumanStrandHair *hair : E.value) {
				MetaHumanStrandEffect::Instance instance;
				instance.data = hair->get_strand_data();
				instance.transform = hair->get_strand_transform();
				heads.push_back(instance.transform.xform(instance.data->get_aabb().get_center()));
				frame.instances.push_back(instance);
			}
			_gather_lights(world, heads, frame.lights);
			Ref<Environment> environment = camera->get_environment();
			if (environment.is_null() && world.is_valid()) {
				environment = world->get_environment().is_valid() ? world->get_environment() : world->get_fallback_environment();
			}
			frame.ambient = _ambient(environment);
			state.effect->set_frame(frame);

			// The camera's compositor, or else the world's, and this effect after its effects.
			Ref<Compositor> base = camera->get_compositor();
			if (base.is_null() && world.is_valid()) {
				base = world->get_compositor();
			}
			Vector<RID> effects;
			if (base.is_valid()) {
				const TypedArray<CompositorEffect> own = base->get_compositor_effects();
				for (int i = 0; i < own.size(); i++) {
					const Ref<CompositorEffect> effect = own[i];
					if (effect.is_valid()) {
						effects.push_back(effect->get_rid());
					}
				}
			}
			effects.push_back(state.effect->get_rid());
			if (effects != state.effects) {
				state.effects = effects;
				TypedArray<RID> list;
				for (const RID &rid : effects) {
					list.push_back(rid);
				}
				rs->compositor_set_compositor_effects(state.compositor, list);
			}
			if (state.camera != camera->get_instance_id()) {
				_release(state);
				state.camera = camera->get_instance_id();
			}
			// Every frame: the camera sets its own again whenever its compositor property changes.
			rs->camera_set_compositor(camera->get_camera(), state.compositor);
		}
	}

public:
	void add(MetaHumanStrandHair *p_hair) {
		if (hairs.is_empty()) {
			RenderingServer::get_singleton()->connect("frame_pre_draw", callable_mp(this, &StrandHairManager::_update));
			SceneTree *scene_tree = p_hair->get_tree();
			tree = scene_tree->get_instance_id();
			scene_tree->connect("node_added", callable_mp(this, &StrandHairManager::_node_added));
			scene_tree->connect("node_removed", callable_mp(this, &StrandHairManager::_node_removed));
			lights.clear();
			_find_lights((Node *)scene_tree->get_root());
		}
		hairs.insert(p_hair);
	}

	void remove(MetaHumanStrandHair *p_hair) {
		if (!hairs.erase(p_hair) || !hairs.is_empty()) {
			return;
		}
		RenderingServer::get_singleton()->disconnect("frame_pre_draw", callable_mp(this, &StrandHairManager::_update));
		SceneTree *scene_tree = ObjectDB::get_instance<SceneTree>(tree);
		if (scene_tree) {
			scene_tree->disconnect("node_added", callable_mp(this, &StrandHairManager::_node_added));
			scene_tree->disconnect("node_removed", callable_mp(this, &StrandHairManager::_node_removed));
		}
		for (KeyValue<ObjectID, ViewportState> &E : viewports) {
			_free_state(E.value);
		}
		viewports.clear();
		lights.clear();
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

	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "strand_data", PROPERTY_HINT_RESOURCE_TYPE, "MetaHumanStrandData"), "set_strand_data", "get_strand_data");
	ADD_PROPERTY(PropertyInfo(Variant::NODE_PATH, "skeleton_path", PROPERTY_HINT_NODE_PATH_VALID_TYPES, "Skeleton3D"), "set_skeleton_path", "get_skeleton_path");
	ADD_PROPERTY(PropertyInfo(Variant::STRING_NAME, "head_bone"), "set_head_bone", "get_head_bone");
	ADD_PROPERTY(PropertyInfo(Variant::ARRAY, "fallback_meshes", PROPERTY_HINT_ARRAY_TYPE, "NodePath"), "set_fallback_meshes", "get_fallback_meshes");
}
