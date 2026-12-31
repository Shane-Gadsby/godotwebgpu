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
#include "scene/resources/3d/world_3d.h"
#include "servers/rendering/rendering_server.h"

#ifdef RD_ENABLED
#include "servers/rendering/rendering_device.h"
#endif

namespace {

// A head's height, meters: what the switch by size measures, whatever the groom's length.
constexpr float HEAD_HEIGHT = 0.25f;
// The band round the switch size where the choice stays as it is, a share of the size.
constexpr float SWITCH_HYSTERESIS = 0.1f;
// How long strands and ribbons take to change over, seconds.
constexpr float SWITCH_FADE_SECONDS = 0.5f;

enum StrandSwitch {
	STRAND_SWITCH_NEVER,
	STRAND_SWITCH_RIBBONS_WHEN_FAR,
	STRAND_SWITCH_STRANDS_WHEN_FAR,
};

// The cameras that draw p_hair's world, and the largest share of one's viewport height its head takes. False
// when there is none, or one of them cannot have the pass (the ribbons are shared, so all must).
bool _find_views(const MetaHumanStrandHair *p_hair, LocalVector<Viewport *> &r_viewports, float &r_screen_size, float &r_distance) {
	const Ref<World3D> world = p_hair->get_world_3d();
	if (world.is_null()) {
		return false;
	}
	const Transform3D transform = p_hair->get_strand_transform();
	const Vector3 center = p_hair->get_strand_data()->get_aabb().get_center();
	const Vector3 head = transform.xform(center);
	const float height = HEAD_HEIGHT * transform.basis.get_scale().abs().y;
	const uint32_t layers = p_hair->get_layer_mask();
	r_screen_size = 0.0f;
	r_distance = 1e20f;
	for (const Camera3D *camera : world->get_cameras()) {
		if (!camera->is_current() || !(camera->get_cull_mask() & layers)) {
			continue;
		}
		Viewport *viewport = camera->get_viewport();
		const SubViewport *sub = Object::cast_to<SubViewport>(viewport);
		if (sub && sub->get_update_mode() == SubViewport::UPDATE_DISABLED) {
			continue;
		}
		if (camera->get_projection() != Camera3D::PROJECTION_PERSPECTIVE || viewport->is_using_xr()) {
			return false;
		}
		r_viewports.push_back(viewport);
		const float distance = MAX(camera->get_global_transform().origin.distance_to(head), 0.05f);
		r_distance = MIN(r_distance, distance);
		r_screen_size = MAX(r_screen_size, 0.5f * height * Math::abs(float(camera->get_camera_projection().columns[1][1])) / distance);
	}
	return !r_viewports.is_empty();
}

// A viewport's own tier, kept with it, where it has one; else the project's.
int _viewport_quality(const Viewport *p_viewport, int p_project_quality) {
	const int own = p_viewport->get_meta(SNAME("_strand_quality"), -1);
	return own < 0 ? p_project_quality : own;
}

// Gathers, once a frame, what each viewport's effect needs: its heads; and
// hands the effect to the renderer for the viewport's render target.
class StrandHairManager : public Object {
	struct ViewportState {
		Ref<MetaHumanStrandEffect> effect;
		RID render_target;
	};

	HashSet<MetaHumanStrandHair *> hairs;
	HashMap<ObjectID, ViewportState> viewports;
	// The grooms on the card, shared by the viewports and kept while a strand hair is in the tree, so that a
	// head that was hidden, or drawn as ribbons, comes back without its strands being copied again.
	Ref<MetaHumanStrandCache> cache;

	void _update() {
		RenderingServer *rs = RenderingServer::get_singleton();
		const int quality = GLOBAL_GET_CACHED(int, "rendering/hair/strand_quality");
		const bool enabled = GLOBAL_GET_CACHED(bool, "rendering/hair/strand_pass");
		bool strands_wanted = quality != MetaHumanStrandEffect::QUALITY_RIBBONS;
		const bool face_enabled = GLOBAL_GET_CACHED(bool, "rendering/hair/strand_face_hair");
		const bool shadows = GLOBAL_GET_CACHED(bool, "rendering/hair/strand_shadows");
		// The heads of every viewport that may draw strands, and those it draws now.
		HashMap<ObjectID, LocalVector<MetaHumanStrandEffect::Instance>> by_viewport;
		for (MetaHumanStrandHair *hair : hairs) {
			LocalVector<Viewport *> views;
			float screen_size = 0.0f;
			float distance = 0.0f;
			if (!enabled || (hair->is_face_hair() && !face_enabled) || !hair->is_visible_in_tree() || hair->get_strand_data().is_null() || !hair->get_strand_data()->is_valid() ||
					!_find_views(hair, views, screen_size, distance)) {
				hair->set_strand_pass_active(false);
				continue;
			}
			// The ribbons are shared, so the head goes to them only when every viewport that sees it asks for them.
			bool any_strands = false;
			bool above_low = false;
			for (const Viewport *view : views) {
				const int tier = _viewport_quality(view, quality);
				any_strands = any_strands || tier != MetaHumanStrandEffect::QUALITY_RIBBONS;
				above_low = above_low || tier == MetaHumanStrandEffect::QUALITY_REDUCED || tier == MetaHumanStrandEffect::QUALITY_FULL;
			}
			if (!any_strands) {
				hair->set_strand_pass_active(false);
				continue;
			}
			strands_wanted = true;
			// The low tier leaves the sun's shadow to the ribbons' casters. They are shared too: one viewport above
			// it has every one of them draw the strands' shadow.
			const bool strand_shadows = shadows && above_low && !hair->is_face_hair();
			hair->update_switch(screen_size, hair->get_process_delta_time());

			MetaHumanStrandEffect::Instance instance;
			const float range = hair->get_range_coverage(distance);
			const bool drawn = hair->is_strand_pass_active() && range > 0.0f;
			// The casters that stood in for the strands leave the sun to them while they are whole.
			hair->set_casters_skip_sun(strand_shadows && drawn && hair->get_strand_coverage() >= 1.0f);
			if (drawn) {
				instance.data = hair->get_strand_data();
				instance.transform = hair->get_strand_transform();
				instance.previous_transform = hair->get_previous_strand_transform(instance.transform);
				instance.guide_offsets = hair->get_guide_offsets(instance.guide_points, instance.previous_guide_offsets);
				instance.fade = hair->get_strand_coverage() * range;
				// Face grooms' ribbons cast no shadow, so there is nothing to take over.
				instance.casts_shadow = strand_shadows;
				instance.face_hair = hair->is_face_hair();
			}
			for (const Viewport *view : views) {
				// Kept while the head is drawn with ribbons too, so that switching back costs no set-up.
				LocalVector<MetaHumanStrandEffect::Instance> &instances = by_viewport[view->get_instance_id()];
				if (drawn) {
					instances.push_back(instance);
				}
			}
		}

		if (!enabled || !strands_wanted) {
			cache.unref(); // Turned off: nothing is kept.
		} else if (cache.is_null()) {
			cache.instantiate();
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

		for (const KeyValue<ObjectID, LocalVector<MetaHumanStrandEffect::Instance>> &E : by_viewport) {
			Viewport *viewport = ObjectDB::get_instance<Viewport>(E.key);
			ViewportState &state = viewports[E.key];
			if (state.effect.is_null()) {
				state.effect = Ref<MetaHumanStrandEffect>(memnew(MetaHumanStrandEffect(cache)));
				state.render_target = rs->viewport_get_render_target(viewport->get_viewport_rid());
				MetaHumanStrandEffect::attach(state.render_target, state.effect);
			}

			MetaHumanStrandEffect::Frame frame;
			frame.instances = E.value;
			const int tier = _viewport_quality(viewport, quality);
			// One that asks for ribbons, of a head that others keep in strands: the cheapest of them.
			frame.quality = tier == MetaHumanStrandEffect::QUALITY_RIBBONS ? int(MetaHumanStrandEffect::QUALITY_LOW) : tier;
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
		cache.unref();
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
	const float share = ribbons;
	_set_ribbons(1.0f);
	fallback_meshes = p_meshes;
	_set_ribbons(share);
}

float MetaHumanStrandHair::get_range_coverage(float p_distance) const {
	if (visible_distance <= 0.0f) {
		return 1.0f;
	}
	if (visible_margin <= 0.0f) {
		return p_distance < visible_distance ? 1.0f : 0.0f;
	}
	return CLAMP((visible_distance + visible_margin - p_distance) / (2.0f * visible_margin), 0.0f, 1.0f);
}

void MetaHumanStrandHair::_update_head() {
	const Skeleton3D *skeleton = ObjectDB::get_instance<Skeleton3D>(skeleton_id);
	if (!skeleton) {
		return;
	}
	const int bone = skeleton->find_bone(head_bone);
	head_offset = bone < 0 ? Transform3D() : skeleton->get_bone_global_pose(bone) * skeleton->get_bone_global_rest(bone).affine_inverse();
	if (strand_data.is_null() || !strand_data->is_skinned()) {
		skin_offsets.clear();
		return;
	}
	// The groom follows the head bone as a whole, so a cluster's bones count only for how they differ from it.
	const Transform3D from_head = head_offset.affine_inverse();
	if (skin_bone_ids.is_empty()) {
		HashSet<int> used;
		for (int id : strand_data->get_skin_bones()) {
			if (id >= 0 && id < skeleton->get_bone_count() && !used.has(id)) {
				used.insert(id);
				skin_bone_ids.push_back(id);
			}
		}
	}
	LocalVector<Transform3D> poses;
	poses.resize(skeleton->get_bone_count());
	for (int id : skin_bone_ids) {
		if (id < skeleton->get_bone_count()) {
			poses[id] = from_head * skeleton->get_bone_global_pose(id) * skeleton->get_bone_global_rest(id).affine_inverse();
		}
	}
	skin_offsets = strand_data->get_skin_offsets(poses);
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
	if (!skin_offsets.is_empty()) {
		offsets = skin_offsets;
		r_points = 1;
	}
	const MetaHumanHairSimulator *simulator = simulator_path.is_empty() ? nullptr : Object::cast_to<MetaHumanHairSimulator>(get_node_or_null(simulator_path));
	if (r_points == 0 && simulator && simulator->get_simulation().is_valid()) {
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
	r_previous = previous_guides_frame == Engine::get_singleton()->get_frames_drawn() && previous_guides.size() == offsets.size() ? previous_guides : offsets;
	previous_guides = offsets;
	previous_guides_frame = Engine::get_singleton()->get_frames_drawn() + 1;
	return offsets;
}

void MetaHumanStrandHair::remember_strand_transform() {
	previous_transform = get_strand_transform();
	previous_frame = Engine::get_singleton()->get_frames_drawn() + 1;
}

void MetaHumanStrandHair::update_switch(float p_screen_size, float p_delta) {
	const int mode = GLOBAL_GET_CACHED(int, "rendering/hair/strand_switch");
	const float limit = GLOBAL_GET_CACHED(float, "rendering/hair/strand_switch_screen_size");
	const bool first = !switching;
	switching = true;
	const float band = first ? 0.0f : (small ? SWITCH_HYSTERESIS : -SWITCH_HYSTERESIS);
	small = p_screen_size < limit * (1.0f + band);
	const float target = mode == STRAND_SWITCH_NEVER || (mode == STRAND_SWITCH_STRANDS_WHEN_FAR) == small ? 1.0f : 0.0f;
	fade = first ? target : Math::move_toward(fade, target, p_delta / SWITCH_FADE_SECONDS);
	active = fade > 0.0f;
	// The ribbons come in over the first half of the way out, under strands still solid, and the strands go over
	// the second half: the head is never seen through.
	_set_ribbons(MIN(1.0f, 2.0f * (1.0f - fade)));
}

void MetaHumanStrandHair::set_strand_pass_active(bool p_active) {
	if (!p_active) {
		set_casters_skip_sun(false);
	}
	active = p_active;
	switching = false;
	fade = p_active ? 1.0f : 0.0f;
	_set_ribbons(p_active ? 0.0f : 1.0f);
}

uint32_t MetaHumanStrandHair::get_layer_mask() const {
	uint32_t layers = 0;
	for (int i = 0; i < fallback_meshes.size(); i++) {
		const VisualInstance3D *mesh = Object::cast_to<VisualInstance3D>(get_node_or_null(fallback_meshes[i]));
		if (mesh) {
			layers |= mesh->get_layer_mask();
		}
	}
	return layers ? layers : 1;
}

void MetaHumanStrandHair::set_casters_skip_sun(bool p_skip) {
	if (p_skip == casters_skip_sun) {
		return;
	}
	casters_skip_sun = p_skip;
	RenderingServer *rs = RenderingServer::get_singleton();
	for (int i = 0; i < fallback_meshes.size(); i++) {
		const GeometryInstance3D *mesh = Object::cast_to<GeometryInstance3D>(get_node_or_null(fallback_meshes[i]));
		if (mesh) {
			rs->instance_geometry_set_skip_directional_shadow(mesh->get_instance(), p_skip);
		}
	}
}

void MetaHumanStrandHair::_set_ribbons(float p_share) {
	if (p_share == ribbons) {
		return;
	}
	RenderingServer *rs = RenderingServer::get_singleton();
	if (ribbons == 0.0f) {
		for (const Hidden &h : hidden) {
			GeometryInstance3D *mesh = ObjectDB::get_instance<GeometryInstance3D>(h.node);
			if (mesh) {
				mesh->set_visible(h.visible);
				mesh->set_cast_shadows_setting(GeometryInstance3D::ShadowCastingSetting(h.cast_shadow));
			}
		}
		hidden.clear();
	}
	ribbons = p_share;
	for (int i = 0; i < fallback_meshes.size(); i++) {
		GeometryInstance3D *mesh = Object::cast_to<GeometryInstance3D>(get_node_or_null(fallback_meshes[i]));
		if (!mesh) {
			continue;
		}
		rs->instance_geometry_set_dither_fade(mesh->get_instance(), ribbons > 0.0f ? ribbons : 1.0f);
		if (ribbons > 0.0f) {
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

void MetaHumanStrandHair::set_viewport_strand_quality(Viewport *p_viewport, int p_quality) {
	ERR_FAIL_NULL(p_viewport);
	ERR_FAIL_COND(p_quality < -1 || p_quality > MetaHumanStrandEffect::QUALITY_LOW);
	if (p_quality < 0) {
		p_viewport->remove_meta(SNAME("_strand_quality"));
	} else {
		p_viewport->set_meta(SNAME("_strand_quality"), p_quality);
	}
}

int MetaHumanStrandHair::get_viewport_strand_quality(Viewport *p_viewport) {
	ERR_FAIL_NULL_V(p_viewport, -1);
	return p_viewport->get_meta(SNAME("_strand_quality"), -1);
}

void MetaHumanStrandHair::_bind_methods() {
	ClassDB::bind_static_method("MetaHumanStrandHair", D_METHOD("set_viewport_strand_quality", "viewport", "quality"), &MetaHumanStrandHair::set_viewport_strand_quality);
	ClassDB::bind_static_method("MetaHumanStrandHair", D_METHOD("get_viewport_strand_quality", "viewport"), &MetaHumanStrandHair::get_viewport_strand_quality);
	ClassDB::bind_method(D_METHOD("set_strand_data", "data"), &MetaHumanStrandHair::set_strand_data);
	ClassDB::bind_method(D_METHOD("get_strand_data"), &MetaHumanStrandHair::get_strand_data);
	ClassDB::bind_method(D_METHOD("set_skeleton_path", "path"), &MetaHumanStrandHair::set_skeleton_path);
	ClassDB::bind_method(D_METHOD("get_skeleton_path"), &MetaHumanStrandHair::get_skeleton_path);
	ClassDB::bind_method(D_METHOD("set_head_bone", "bone"), &MetaHumanStrandHair::set_head_bone);
	ClassDB::bind_method(D_METHOD("get_head_bone"), &MetaHumanStrandHair::get_head_bone);
	ClassDB::bind_method(D_METHOD("set_face_hair", "face_hair"), &MetaHumanStrandHair::set_face_hair);
	ClassDB::bind_method(D_METHOD("is_face_hair"), &MetaHumanStrandHair::is_face_hair);
	ClassDB::bind_method(D_METHOD("set_visible_distance", "distance"), &MetaHumanStrandHair::set_visible_distance);
	ClassDB::bind_method(D_METHOD("get_visible_distance"), &MetaHumanStrandHair::get_visible_distance);
	ClassDB::bind_method(D_METHOD("set_visible_margin", "margin"), &MetaHumanStrandHair::set_visible_margin);
	ClassDB::bind_method(D_METHOD("get_visible_margin"), &MetaHumanStrandHair::get_visible_margin);
	ClassDB::bind_method(D_METHOD("set_fallback_meshes", "meshes"), &MetaHumanStrandHair::set_fallback_meshes);
	ClassDB::bind_method(D_METHOD("get_fallback_meshes"), &MetaHumanStrandHair::get_fallback_meshes);
	ClassDB::bind_method(D_METHOD("get_strand_transform"), &MetaHumanStrandHair::get_strand_transform);
	ClassDB::bind_method(D_METHOD("is_strand_pass_active"), &MetaHumanStrandHair::is_strand_pass_active);
	ClassDB::bind_method(D_METHOD("get_strand_fade"), &MetaHumanStrandHair::get_strand_fade);
	ClassDB::bind_method(D_METHOD("set_simulator_path", "path"), &MetaHumanStrandHair::set_simulator_path);
	ClassDB::bind_method(D_METHOD("get_simulator_path"), &MetaHumanStrandHair::get_simulator_path);

	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "strand_data", PROPERTY_HINT_RESOURCE_TYPE, "MetaHumanStrandData"), "set_strand_data", "get_strand_data");
	ADD_PROPERTY(PropertyInfo(Variant::NODE_PATH, "skeleton_path", PROPERTY_HINT_NODE_PATH_VALID_TYPES, "Skeleton3D"), "set_skeleton_path", "get_skeleton_path");
	ADD_PROPERTY(PropertyInfo(Variant::STRING_NAME, "head_bone"), "set_head_bone", "get_head_bone");
	ADD_PROPERTY(PropertyInfo(Variant::NODE_PATH, "simulator_path", PROPERTY_HINT_NODE_PATH_VALID_TYPES, "MetaHumanHairSimulator"), "set_simulator_path", "get_simulator_path");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "face_hair"), "set_face_hair", "is_face_hair");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "visible_distance", PROPERTY_HINT_RANGE, "0,100,0.01,or_greater,suffix:m"), "set_visible_distance", "get_visible_distance");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "visible_margin", PROPERTY_HINT_RANGE, "0,10,0.01,or_greater,suffix:m"), "set_visible_margin", "get_visible_margin");
	ADD_PROPERTY(PropertyInfo(Variant::ARRAY, "fallback_meshes", PROPERTY_HINT_ARRAY_TYPE, "NodePath"), "set_fallback_meshes", "get_fallback_meshes");
}
