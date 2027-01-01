/**************************************************************************/
/*  metahuman_rig.cpp                                                     */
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

#include "metahuman_rig.h"

#include "metahuman_riglogic.h"

#include "core/config/engine.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "scene/3d/camera_3d.h"
#include "scene/3d/mesh_instance_3d.h"
#include "scene/3d/skeleton_3d.h"
#include "scene/3d/visual_instance_3d.h"
#include "scene/main/viewport.h"
#include "scene/resources/material.h"
#include "servers/rendering/rendering_server.h"

namespace {

const String EXPRESSIONS_PREFIX = "expressions/";
const String FACE_BOARD_PREFIX = "face_board/";
const String PRESET_PREFIX = "preset_weights/";

const char *EYE_JOINTS[] = { "FACIAL_L_Eye", "FACIAL_R_Eye" };
const char *EYE_LOOKS[] = { "eyeLookUp", "eyeLookDown", "eyeLookLeft", "eyeLookRight" };
const char *EYE_SIDES[] = { "L", "R" };

// Past this share of an eye's range the response bends over, and only approaches the end.
constexpr float GAZE_KNEE = 0.85f;
// Off the front of the face, the eyes let go of a target between these angles.
const float GAZE_FADE_BEGIN = Math::deg_to_rad(100.0f);
const float GAZE_FADE_END = Math::deg_to_rad(140.0f);

float _soft_limit(float p_share) {
	if (p_share <= GAZE_KNEE) {
		return MAX(p_share, 0.0f);
	}
	return GAZE_KNEE + (1.0f - GAZE_KNEE) * Math::tanh((p_share - GAZE_KNEE) / (1.0f - GAZE_KNEE));
}

// A raw control the rig reads from the skeleton: `<joint>.qx` .. `.qw`, the joint's rotation
// relative to its neutral. Returns the component (0-3), or -1 for a user control.
int _driver_component(const String &p_raw_name, String &r_joint) {
	const int dot = p_raw_name.rfind_char('.');
	if (dot < 0 || dot + 3 != p_raw_name.length() || p_raw_name[dot + 1] != 'q') {
		return -1;
	}
	const char32_t c = p_raw_name[dot + 2];
	const int component = c == 'x' ? 0 : c == 'y' ? 1
			: c == 'z'							  ? 2
			: c == 'w'							  ? 3
												  : -1;
	if (component >= 0) {
		r_joint = p_raw_name.substr(0, dot);
	}
	return component;
}

} // namespace

void MetaHumanRig::_release_rig(Rig &r_rig) {
	if (r_rig.instance) {
		rl4::RigInstance::destroy(r_rig.instance);
		r_rig.instance = nullptr;
	}
	r_rig.joint_bones.clear();
	r_rig.drivers.clear();
	r_rig.lod_joints.clear();
	r_rig.last_inputs.clear();
	r_rig.evaluated_lod = -1;
	r_rig.bound = false;
}

void MetaHumanRig::_set_rig_dna(Rig &r_rig, const Ref<MetaHumanDNA> &p_dna) {
	_release_rig(r_rig);
	r_rig.dna = p_dna;
	if (p_dna.is_valid() && p_dna->is_valid()) {
		r_rig.instance = rl4::RigInstance::create(p_dna->get_riglogic());
	}
}

void MetaHumanRig::_bind_rig(Rig &r_rig, Skeleton3D *p_skeleton, bool p_face) {
	r_rig.bound = true;
	r_rig.lod_reference_bone = p_skeleton->find_bone(p_face ? "head" : "pelvis");
	r_rig.lod_passed.clear();
	// The mesh offsets depend on the bones.
	lod_child_count = -1;
	if (p_face) {
		gaze.calibrated = false;
	}
	if (!r_rig.instance) {
		return;
	}
	const Vector<MetaHumanDNA::Joint> &joints = r_rig.dna->get_joints();
	r_rig.joint_bones.resize(joints.size());
	for (int i = 0; i < joints.size(); i++) {
		r_rig.joint_bones[i] = p_skeleton->find_bone(joints[i].name);
	}

	// Drivers: one per joint with `.qx` .. `.qw` raw controls.
	const PackedStringArray raw_names = r_rig.dna->get_raw_control_names();
	HashMap<String, int> driver_by_joint;
	r_rig.drivers.clear();
	for (int i = 0; i < raw_names.size(); i++) {
		String joint_name;
		const int component = _driver_component(raw_names[i], joint_name);
		if (component < 0) {
			continue;
		}
		HashMap<String, int>::Iterator E = driver_by_joint.find(joint_name);
		if (!E) {
			int joint = -1;
			for (int j = 0; j < joints.size(); j++) {
				if (joints[j].name == joint_name) {
					joint = j;
					break;
				}
			}
			Driver driver;
			driver.bone = p_skeleton->find_bone(joint_name);
			if (joint >= 0) {
				driver.neutral_inverse = joints[joint].rotation.inverse();
			}
			E = driver_by_joint.insert(joint_name, r_rig.drivers.size());
			r_rig.drivers.push_back(driver);
		}
		// The four components are consecutive raw controls in every DNA seen so far; keep the index
		// of the first one and check the rest.
		Driver &driver = r_rig.drivers[E->value];
		if (component == 0) {
			driver.raw_control = i;
		} else if (i != driver.raw_control + component) {
			WARN_PRINT(vformat("MetaHuman: driver controls of '%s' are not consecutive; its correctives will be wrong.", joint_name));
		}
	}

	const rl4::RigLogic *rl = r_rig.dna->get_riglogic();
	const int lod_count = MAX(1, r_rig.dna->get_lod_count());
	r_rig.lod_joints.resize(lod_count);
	for (int lod = 0; lod < lod_count; lod++) {
		LocalVector<uint16_t> &list = r_rig.lod_joints[lod];
		list.clear();
		const rl4::ConstArrayView<uint16_t> attributes = rl->getJointVariableAttributeIndices(lod);
		int last = -1;
		for (uint16_t attribute : attributes) {
			const int joint = attribute / MetaHumanRigLogic::JOINT_ATTRIBUTE_COUNT;
			if (joint == last) {
				continue;
			}
			last = joint;
			if (joint < (int)r_rig.joint_bones.size() && r_rig.joint_bones[joint] >= 0) {
				list.push_back(joint);
			}
		}
	}
	r_rig.last_inputs.clear();
	r_rig.evaluated_lod = -1;
}

void MetaHumanRig::_unbind_rigs() {
	body.bound = false;
	face.bound = false;
}

void MetaHumanRig::_rebuild_control_names() {
	expression_controls.clear();
	face_board_controls.clear();
	expression_names.clear();
	face_board_names.clear();
	expression_values.clear();
	face_board_values.clear();
	gaze.calibrated = false;
	preset_sums.clear();
	preset_sums_dirty = true;
	layered_controls.clear();
	if (face.dna.is_null() || !face.dna->is_valid()) {
		notify_property_list_changed();
		return;
	}
	const PackedStringArray raw_names = face.dna->get_raw_control_names();
	expression_values.resize(raw_names.size());
	for (int i = 0; i < raw_names.size(); i++) {
		expression_values[i] = 0.0;
		String joint_name;
		if (_driver_component(raw_names[i], joint_name) >= 0) {
			continue;
		}
		const StringName name = raw_names[i];
		expression_controls.insert(name, i);
		expression_names.push_back(name);
	}
	const PackedStringArray gui_names = face.dna->get_gui_control_names();
	face_board_values.resize(gui_names.size());
	for (int i = 0; i < gui_names.size(); i++) {
		face_board_values[i] = 0.0;
		const StringName name = gui_names[i];
		face_board_controls.insert(name, i);
		face_board_names.push_back(name);
	}
	notify_property_list_changed();
}

int MetaHumanRig::_pick_lod(const Rig &p_rig) const {
	const int lod_count = p_rig.lod_joints.size();
	if (lod_count <= 1) {
		return 0;
	}
	if (p_rig.lod >= 0) {
		return MIN(p_rig.lod, lod_count - 1);
	}
	int lod = 0;
	while (lod < (int)p_rig.lod_passed.size() && p_rig.lod_passed[lod]) {
		lod++;
	}
	return MIN(lod, lod_count - 1);
}

// LOD distances are meant for a 75 degree vertical lens in a view 1080 pixels high. Another lens or
// resolution makes a head cover another number of pixels at the same distance.
float MetaHumanRig::_get_screen_factor(const Camera3D *p_camera) const {
	if (!lod_by_screen_size || p_camera->get_projection() != Camera3D::PROJECTION_PERSPECTIVE) {
		return 1.0;
	}
	const real_t height = get_viewport()->get_camera_rect_size().height;
	const real_t focal = p_camera->get_camera_projection().columns[1][1];
	if (height <= 0 || focal <= 0) {
		return 1.0;
	}
	return (1.0 / focal) / Math::tan(Math::deg_to_rad(37.5)) * (1080.0 / height);
}

void MetaHumanRig::_update_lod_state(Rig &r_rig, const Vector3 &p_camera_position) {
	const Skeleton3D *skeleton = get_skeleton();
	Transform3D origin = skeleton->get_global_transform();
	if (r_rig.lod_reference_bone >= 0) {
		origin *= skeleton->get_bone_global_pose(r_rig.lod_reference_bone);
	}
	const real_t distance = p_camera_position.distance_to(origin.xform(r_rig.lod_offset)) * lod_screen_factor;

	const bool first = r_rig.lod_passed.size() != (uint32_t)r_rig.lod_distances.size();
	r_rig.lod_passed.resize(r_rig.lod_distances.size());
	for (int i = 0; i < r_rig.lod_distances.size(); i++) {
		// 10% of hysteresis either way, so that standing on a threshold does not flicker.
		const float threshold = r_rig.lod_distances[i] * (first ? 1.0f : (r_rig.lod_passed[i] ? 0.9f : 1.1f));
		const bool passed = distance > threshold;
		if (first || passed != r_rig.lod_passed[i]) {
			r_rig.lod_passed[i] = passed;
			lod_ranges_dirty = true;
		}
	}
}

void MetaHumanRig::_find_lod_meshes(Skeleton3D *p_skeleton) {
	lod_meshes.clear();
	lod_child_count = p_skeleton->get_child_count();
	for (int i = 0; i < lod_child_count; i++) {
		GeometryInstance3D *geometry = Object::cast_to<GeometryInstance3D>(p_skeleton->get_child(i));
		if (!geometry) {
			continue;
		}
		const String name = geometry->get_name();
		if (name == "head_lod0" || name == "body_lod0") {
			Rig &rig = name == "head_lod0" ? face : body;
			if (rig.lod_reference_bone >= 0) {
				const Vector3 center = geometry->get_transform().xform(geometry->get_aabb().get_center());
				rig.lod_offset = p_skeleton->get_bone_global_rest(rig.lod_reference_bone).affine_inverse().xform(center);
			}
		}
		if (geometry->get_visibility_range_begin() > 0.0f || geometry->get_visibility_range_end() > 0.0f) {
			// The authored ranges, kept on the node so that a duplicate of a rescaled character starts
			// from them too.
			if (!geometry->has_meta("_metahuman_lod_range")) {
				geometry->set_meta("_metahuman_lod_range", Vector4(geometry->get_visibility_range_begin(), geometry->get_visibility_range_end(), geometry->get_visibility_range_begin_margin(), geometry->get_visibility_range_end_margin()));
			}
			lod_meshes.push_back(geometry->get_instance_id());
		}
	}
	lod_ranges_dirty = true;
}

// Rescales the meshes' visibility ranges by the screen factor, and shifts the boundaries the rig is
// past so that meshes and rig switch at the same distance.
void MetaHumanRig::_apply_lod_ranges() {
	for (const ObjectID &id : lod_meshes) {
		GeometryInstance3D *geometry = ObjectDB::get_instance<GeometryInstance3D>(id);
		if (!geometry) {
			continue;
		}
		const Vector4 base = geometry->get_meta("_metahuman_lod_range", Vector4());
		const Rig &rig = String(geometry->get_name()).begins_with("body") ? body : face;
		// Dithered representations (hair) cross-fade already.
		const bool hysteresis = geometry->get_visibility_range_fade_mode() == GeometryInstance3D::VISIBILITY_RANGE_FADE_DISABLED;
		const auto scaled = [&](float p_distance) {
			for (uint32_t i = 0; hysteresis && i < rig.lod_passed.size(); i++) {
				if (Math::is_equal_approx(rig.lod_distances[i], p_distance)) {
					return p_distance * (rig.lod_passed[i] ? 0.9f : 1.1f) / lod_screen_factor;
				}
			}
			return p_distance / lod_screen_factor;
		};
		geometry->set_visibility_range_begin(scaled(base.x));
		geometry->set_visibility_range_end(scaled(base.y));
		geometry->set_visibility_range_begin_margin(base.z / lod_screen_factor);
		geometry->set_visibility_range_end_margin(base.w / lod_screen_factor);
	}
	lod_ranges_dirty = false;
}

// The thinning strand sets measure their own distance in the vertex shader: give them what the ranges above
// are made with, and how far the head has carried the point they measure to.
void MetaHumanRig::_update_thinning(Skeleton3D *p_skeleton) {
	const int bone = face.lod_reference_bone;
	const Transform3D moved = bone >= 0 ? p_skeleton->get_bone_global_pose(bone) * p_skeleton->get_bone_global_rest(bone).affine_inverse() : Transform3D();
	for (const ObjectID &id : lod_meshes) {
		MeshInstance3D *mesh = ObjectDB::get_instance<MeshInstance3D>(id);
		if (!mesh || mesh->get_mesh().is_null() || mesh->get_mesh()->get_surface_count() == 0) {
			continue;
		}
		const Ref<ShaderMaterial> material = mesh->get_active_material(0);
		if (material.is_null()) {
			continue;
		}
		const Variant center = material->get_shader_parameter("thin_center");
		if (center.get_type() != Variant::VECTOR3) {
			continue;
		}
		const Vector3 shift = moved.xform(Vector3(center)) - Vector3(center);
		const Vector4 view(shift.x, shift.y, shift.z, lod_screen_factor);
		const Variant current = mesh->get_instance_shader_parameter("thin_view");
		const Vector4 last = current.get_type() == Variant::VECTOR4 ? Vector4(current) : Vector4(0, 0, 0, 1);
		// A change of a few millimeters is not worth telling the renderer.
		if (Vector3(view.x - last.x, view.y - last.y, view.z - last.z).length_squared() > 0.000025f || !Math::is_equal_approx(view.w, last.w)) {
			mesh->set_instance_shader_parameter("thin_view", view);
		}
	}
}

void MetaHumanRig::_update_lods(Skeleton3D *p_skeleton) {
	const Camera3D *camera = is_inside_tree() && get_viewport() ? get_viewport()->get_camera_3d() : nullptr;
	if (!camera) {
		return;
	}
	if (p_skeleton->get_child_count() != lod_child_count) {
		_find_lod_meshes(p_skeleton);
	}
	const float factor = _get_screen_factor(camera);
	if (!Math::is_equal_approx(factor, lod_screen_factor, lod_screen_factor * 0.01f)) {
		lod_screen_factor = factor;
		lod_ranges_dirty = true;
	}
	const Vector3 position = camera->get_global_position();
	_update_lod_state(body, position);
	_update_lod_state(face, position);
	// The editor's camera must not end up in the saved ranges.
	if (lod_ranges_dirty && !Engine::get_singleton()->is_editor_hint()) {
		_apply_lod_ranges();
	}
	if (!Engine::get_singleton()->is_editor_hint()) {
		_update_thinning(p_skeleton);
	}
}

// Where the skin shader's `wrinkle_weights` hold one animated map: the slot (a mask slice for one of the
// three maps) times 4 plus the mask's channel. Names are "head_wm1_normal.head_wm1_blink_L"; the regions and
// their mask channels are those of Unreal's MF_HeadMask material functions. Each region also has a blood
// flow channel ("head_cm1_color.head_wm1_blink_L") whose weight is always the same, so it is not read. -1
// for that and for an unknown name.
static int _wrinkle_target(const String &p_name) {
	static const char *REGIONS[] = {
		// Map 1, mask slices 0 to 3, then the lips (slice 9).
		"wm1_blink_L", "wm1_blink_R", "wm1_browsRaiseInner_L", "wm1_browsRaiseInner_R",
		"wm1_browsRaiseOuter_L", "wm1_browsRaiseOuter_R", "wm1_chinRaise_L", "wm1_chinRaise_R",
		"wm1_jawOpen", "wm1_purse_DL", "wm1_purse_DR", "wm1_purse_UL",
		"wm1_purse_UR", "wm1_squintInner_L", "wm1_squintInner_R", "",
		"wm13_lips_DL", "wm13_lips_DR", "wm13_lips_UL", "wm13_lips_UR",
		// Map 2, slices 4 to 6.
		"wm2_browsDown_L", "wm2_browsDown_R", "wm2_browsLateral_L", "wm2_browsLateral_R",
		"wm2_mouthStretch_L", "wm2_mouthStretch_R", "wm2_neckStretch_L", "wm2_neckStretch_R",
		"wm2_noseWrinkler_L", "wm2_noseWrinkler_R", "", "",
		// Map 3, slices 7 and 8, then the lips again.
		"wm3_cheekRaiseInner_L", "wm3_cheekRaiseInner_R", "wm3_cheekRaiseOuter_L", "wm3_cheekRaiseOuter_R",
		"wm3_cheekRaiseUpper_L", "wm3_cheekRaiseUpper_R", "wm3_smile_L", "wm3_smile_R",
		"wm13_lips_DL", "wm13_lips_DR", "wm13_lips_UL", "wm13_lips_UR"
	};
	static constexpr int MAP_1_END = 20;
	static constexpr int MAP_2_END = 32;

	const String map = p_name.get_slice(".", 0);
	const int map_number = map.length() > 7 ? map.substr(7, 1).to_int() : 0; // After "head_wm" or "head_cm".
	const String region = p_name.get_slice(".", 1).trim_prefix("head_");
	const int begin = map_number == 1 ? 0 : (map_number == 2 ? MAP_1_END : MAP_2_END);
	const int end = map_number == 1 ? MAP_1_END : (map_number == 2 ? MAP_2_END : (int)std_size(REGIONS));
	if (!map.ends_with("_normal") || map_number < 1 || map_number > 3 || region.is_empty()) {
		return -1;
	}
	for (int i = begin; i < end; i++) {
		if (region == REGIONS[i]) {
			return i;
		}
	}
	return -1;
}

void MetaHumanRig::_bind_wrinkles(Skeleton3D *p_skeleton) {
	wrinkle_meshes.clear();
	wrinkle_targets.clear();
	for (int i = 0; i < p_skeleton->get_child_count(); i++) {
		const MeshInstance3D *mesh = Object::cast_to<MeshInstance3D>(p_skeleton->get_child(i));
		if (mesh && mesh->has_meta(SNAME("metahuman_wrinkles"))) {
			wrinkle_meshes.push_back(mesh->get_instance_id());
		}
	}
	const PackedStringArray names = face.dna.is_valid() ? face.dna->get_animated_map_names() : PackedStringArray();
	for (int i = 0; i < names.size(); i++) {
		wrinkle_targets.push_back(_wrinkle_target(names[i]));
	}
}

// Writes the weights to the meshes' instance uniforms, through the rendering server so that they are
// never saved in the scene.
void MetaHumanRig::_update_wrinkles(bool p_force) {
	if (!face.instance || wrinkle_meshes.is_empty()) {
		return;
	}
	Vector4 values[WRINKLE_SLOTS];
	const rl4::ConstArrayView<float> outputs = face.instance->getAnimatedMapOutputs();
	const uint32_t count = MIN((uint32_t)outputs.size(), wrinkle_targets.size());
	for (uint32_t i = 0; i < count; i++) {
		const int target = wrinkle_targets[i];
		if (target >= 0) {
			values[target / 4][target % 4] = CLAMP(outputs[i], 0.0f, 1.0f);
		}
	}
	for (int slot = 0; slot < WRINKLE_SLOTS; slot++) {
		if (!p_force && values[slot] == wrinkle_values[slot]) {
			continue;
		}
		wrinkle_values[slot] = values[slot];
		const StringName uniform = vformat("wrinkle_%d", slot);
		for (const ObjectID &id : wrinkle_meshes) {
			const MeshInstance3D *mesh = ObjectDB::get_instance<MeshInstance3D>(id);
			if (mesh) {
				RS::get_singleton()->instance_geometry_set_shader_parameter(mesh->get_instance(), uniform, values[slot]);
			}
		}
	}
}

PackedFloat32Array MetaHumanRig::get_animated_map_weights() const {
	PackedFloat32Array weights;
	if (face.instance) {
		const rl4::ConstArrayView<float> outputs = face.instance->getAnimatedMapOutputs();
		for (float value : outputs) {
			weights.push_back(value);
		}
	}
	return weights;
}

Ref<MetaHumanFacePresets> MetaHumanRig::_get_presets_in_use() const {
	if (face_presets.is_valid()) {
		return face_presets;
	}
	if (default_presets.is_null()) {
		default_presets = MetaHumanFacePresets::create_default();
	}
	return default_presets;
}

void MetaHumanRig::_presets_changed() {
	preset_sums_dirty = true;
	_controls_changed();
}

void MetaHumanRig::_rebuild_preset_sums() {
	preset_sums_dirty = false;
	preset_sums.clear();
	if (preset_weights.is_empty()) {
		return;
	}
	const Dictionary presets = _get_presets_in_use()->get_presets();
	HashMap<int, float> sums;
	for (const KeyValue<StringName, float> &E : preset_weights) {
		const Dictionary controls = presets.get(E.key, Dictionary());
		for (const Variant &control : controls.get_key_list()) {
			// A rig without the control goes without it.
			if (const int *index = expression_controls.getptr(control)) {
				sums[*index] += E.value * float(controls[control]);
			}
		}
	}
	for (const KeyValue<int, float> &E : sums) {
		preset_sums.push_back(Pair<int, float>(E.key, E.value));
	}
}

// Reads from the face DNA which way and how far each eye look control turns its eye joint, on a rig
// instance of its own so that the face's is left alone.
void MetaHumanRig::_calibrate_gaze(Skeleton3D *p_skeleton) {
	gaze = Gaze();
	gaze.calibrated = true;
	for (int eye = 0; eye < EYE_MAX; eye++) {
		for (int look = 0; look < EYE_LOOK_MAX; look++) {
			const int *index = expression_controls.getptr(vformat("CTRL_expressions.%s%s", EYE_LOOKS[look], EYE_SIDES[eye]));
			gaze.control[eye][look] = index ? *index : -1;
		}
		gaze.eye_bone[eye] = p_skeleton->find_bone(EYE_JOINTS[eye]);
		if (gaze.eye_bone[eye] >= 0) {
			gaze.eye_rest[eye] = p_skeleton->get_bone_global_rest(gaze.eye_bone[eye]).origin;
		}
	}
	if (!face.instance) {
		return;
	}
	const Vector<MetaHumanDNA::Joint> &joints = face.dna->get_joints();
	const rl4::RigLogic *rl = face.dna->get_riglogic();
	rl4::RigInstance *instance = rl4::RigInstance::create(face.dna->get_riglogic());
	instance->setLOD(0);
	rl4::ArrayView<float> raw = instance->getRawControlValues();

	for (int eye = 0; eye < EYE_MAX; eye++) {
		int joint = -1;
		for (int i = 0; i < joints.size(); i++) {
			if (joints[i].name == EYE_JOINTS[eye]) {
				joint = i;
				break;
			}
		}
		if (joint < 0 || gaze.eye_bone[eye] < 0) {
			continue;
		}
		Quaternion parent_rest;
		for (int i = joints[joint].parent; i >= 0; i = joints[i].parent) {
			parent_rest = joints[i].rotation * parent_rest;
		}
		for (int look = 0; look < EYE_LOOK_MAX; look++) {
			const int control = gaze.control[eye][look];
			if (control < 0 || control >= (int)raw.size()) {
				continue;
			}
			for (float &value : raw) {
				value = 0.0f;
			}
			raw[control] = 1.0f;
			rl->calculate(instance);
			const float *d = instance->getJointOutputs().data() + joint * MetaHumanRigLogic::JOINT_ATTRIBUTE_COUNT;
			// The turn from neutral, in skeleton space.
			const Quaternion turn = parent_rest * joints[joint].rotation * Quaternion(d[3], d[4], d[5], d[6]).normalized() * joints[joint].rotation.inverse() * parent_rest.inverse();
			const Vector3 forward = turn.xform(Vector3(0, 0, 1));
			const float angle = look < EYE_LOOK_LEFT ? Math::asin(CLAMP(forward.y, -1.0f, 1.0f)) : Math::atan2(forward.x, forward.z);
			const float sign = (look == EYE_LOOK_DOWN || look == EYE_LOOK_RIGHT) ? -1.0f : 1.0f;
			gaze.range[eye][look] = MAX(angle * sign, 0.0f);
		}
	}
	rl4::RigInstance::destroy(instance);
}

bool MetaHumanRig::_get_look_point(Vector3 &r_point) const {
	if (look_weight <= 0.0f) {
		return false;
	}
	if (!look_target.is_empty()) {
		const Node3D *target = Object::cast_to<Node3D>(get_node_or_null(look_target));
		if (target && target->is_inside_tree()) {
			r_point = target->get_global_position();
			return true;
		}
	}
	if (look_position_enabled) {
		r_point = look_position;
		return true;
	}
	return false;
}

float MetaHumanRig::blink_curve(float p_time, float p_duration) {
	if (p_duration <= 0.0f || p_time <= 0.0f || p_time >= p_duration) {
		return 0.0f;
	}
	// Shares of the whole: the lid drops in a third, rests shut for a moment and takes half to come back up.
	const float t = p_time / p_duration;
	const float closed_from = 1.0f / 3.0f;
	const float closed_to = 0.47f;
	if (t < closed_from) {
		const float x = t / closed_from;
		return x * x * (3.0f - 2.0f * x);
	}
	if (t <= closed_to) {
		return 1.0f;
	}
	const float x = (t - closed_to) / (1.0f - closed_to);
	return (1.0f - x) * (1.0f - x);
}

void MetaHumanRig::_advance_blink(double p_delta) {
	if (blink_time < 0.0f) {
		// The editor would blink the saved scene forever.
		if (!auto_blink || Engine::get_singleton()->is_editor_hint()) {
			return;
		}
		if (auto_blink_wait < 0.0f) {
			auto_blink_wait = blink_random.random(auto_blink_interval_min, MAX(auto_blink_interval_min, auto_blink_interval_max));
		}
		auto_blink_wait -= p_delta;
		if (auto_blink_wait > 0.0f) {
			return;
		}
		auto_blink_wait = -1.0f;
		blink_time = 0.0f;
	}
	const float closed = blink_duration * 0.4f;
	const bool before = blink_time < blink_duration / 3.0f;
	blink_time += p_delta;
	// A long frame must not step over the closed eyes.
	if (before && blink_time > closed) {
		blink_time = closed;
	}
	if (blink_time >= blink_duration) {
		blink_time = -1.0f;
		blink_amount = 0.0f;
		return;
	}
	blink_amount = blink_curve(blink_time, blink_duration);
}

// Presets, then gaze, then blink, on the raw controls as the game's and the animation's values left them.
void MetaHumanRig::_apply_face_layers(Skeleton3D *p_skeleton) {
	rl4::ArrayView<float> raw = face.instance->getRawControlValues();
	const auto write = [&](int p_control, float p_value) {
		if (p_control >= 0 && p_control < (int)raw.size() && raw[p_control] != p_value) {
			raw[p_control] = p_value;
			layered_controls.push_back(p_control);
		}
	};
	const auto read = [&](int p_control) {
		return p_control >= 0 && p_control < (int)raw.size() ? raw[p_control] : 0.0f;
	};

	if (preset_sums_dirty) {
		_rebuild_preset_sums();
	}
	for (const Pair<int, float> &sum : preset_sums) {
		const float value = read(sum.first);
		write(sum.first, MAX(value, MIN(value + sum.second, 1.0f)));
	}

	Vector3 point;
	if (_get_look_point(point)) {
		if (!gaze.calibrated) {
			_calibrate_gaze(p_skeleton);
		}
		const int head = face.lod_reference_bone;
		const Transform3D moved = head >= 0 ? p_skeleton->get_bone_global_pose(head) * p_skeleton->get_bone_global_rest(head).affine_inverse() : Transform3D();
		const Vector3 target = (p_skeleton->get_global_transform() * moved).affine_inverse().xform(point);
		for (int eye = 0; eye < EYE_MAX; eye++) {
			if (gaze.eye_bone[eye] < 0) {
				continue;
			}
			// From each eye's own center, so that the two converge on something near.
			const Vector3 to = target - gaze.eye_rest[eye];
			if (to.length_squared() < 1e-6f) {
				continue;
			}
			const float yaw = Math::atan2(to.x, to.z);
			const float pitch = Math::atan2(to.y, Math::sqrt(to.x * to.x + to.z * to.z));
			const float off = Math::acos(CLAMP(float(to.z / to.length()), -1.0f, 1.0f));
			const float weight = look_weight * (1.0f - Math::smoothstep(GAZE_FADE_BEGIN, GAZE_FADE_END, off));
			if (weight <= 0.0f) {
				continue;
			}
			const float angles[EYE_LOOK_MAX] = { pitch, -pitch, yaw, -yaw };
			for (int look = 0; look < EYE_LOOK_MAX; look++) {
				const float range = gaze.range[eye][look];
				if (range <= 0.0f) {
					continue;
				}
				const float wanted = _soft_limit(angles[look] / range);
				const int control = gaze.control[eye][look];
				write(control, Math::lerp(read(control), wanted, weight));
			}
		}
	}

	if (blink_amount > 0.0f) {
		for (const char *side : EYE_SIDES) {
			// The lids close the rest of the way, from wherever they are.
			if (const int *index = expression_controls.getptr(vformat("CTRL_expressions.eyeBlink%s", side))) {
				const float value = read(*index);
				write(*index, value + blink_amount * MAX(1.0f - value, 0.0f));
			}
			if (const int *index = expression_controls.getptr(vformat("CTRL_expressions.eyeWiden%s", side))) {
				write(*index, read(*index) * (1.0f - blink_amount));
			}
		}
	}
}

void MetaHumanRig::_evaluate_rig(Rig &r_rig, Skeleton3D *p_skeleton, bool p_face) {
	if (!r_rig.instance) {
		return;
	}
	const rl4::RigLogic *rl = r_rig.dna->get_riglogic();
	rl4::RigInstance *instance = r_rig.instance;

	const int lod = _pick_lod(r_rig);
	instance->setLOD(lod);

	rl4::ArrayView<float> raw = instance->getRawControlValues();
	if (p_face) {
		if (control_mode == CONTROL_MODE_FACE_BOARD) {
			// The mapping need not write every raw control a layer did.
			for (int index : layered_controls) {
				raw[index] = 0.0f;
			}
			rl4::ArrayView<float> gui = instance->getGUIControlValues();
			const uint32_t count = MIN((uint32_t)gui.size(), face_board_values.size());
			for (uint32_t i = 0; i < count; i++) {
				gui[i] = face_board_values[i];
			}
			rl->mapGUIToRawControls(instance);
		} else {
			const uint32_t count = MIN((uint32_t)raw.size(), expression_values.size());
			for (uint32_t i = 0; i < count; i++) {
				raw[i] = expression_values[i];
			}
		}
		layered_controls.clear();
		_apply_face_layers(p_skeleton);
	}
	for (const Driver &driver : r_rig.drivers) {
		Quaternion q;
		if (driver.bone >= 0) {
			q = driver.neutral_inverse * p_skeleton->get_bone_pose_rotation(driver.bone);
		}
		// The solvers' poses all have w >= 0; q and -q are the same rotation but not the same input.
		if (q.w < 0) {
			q = -q;
		}
		if (driver.raw_control + 3u < raw.size()) {
			raw[driver.raw_control] = q.x;
			raw[driver.raw_control + 1] = q.y;
			raw[driver.raw_control + 2] = q.z;
			raw[driver.raw_control + 3] = q.w;
		}
	}

	// An idle face (or a body holding still) gives the same outputs; skip the evaluation.
	bool changed = lod != r_rig.evaluated_lod || r_rig.last_inputs.size() != raw.size();
	if (!changed) {
		for (uint32_t i = 0; i < raw.size(); i++) {
			if (r_rig.last_inputs[i] != raw[i]) {
				changed = true;
				break;
			}
		}
	}
	if (changed) {
		r_rig.last_inputs.resize(raw.size());
		for (uint32_t i = 0; i < raw.size(); i++) {
			r_rig.last_inputs[i] = raw[i];
		}
		rl->calculate(instance);
		r_rig.evaluated_lod = lod;
	}

	// Poses are restored after every skeleton update, so the joints are written every time.
	const rl4::ConstArrayView<float> deltas = instance->getJointOutputs();
	const Vector<MetaHumanDNA::Joint> &joints = r_rig.dna->get_joints();
	for (uint16_t joint : r_rig.lod_joints[lod]) {
		const float *d = deltas.data() + joint * MetaHumanRigLogic::JOINT_ATTRIBUTE_COUNT;
		const MetaHumanDNA::Joint &neutral = joints[joint];
		const int bone = r_rig.joint_bones[joint];
		p_skeleton->set_bone_pose_position(bone, neutral.translation + Vector3(d[0], d[1], d[2]) * MetaHumanDNA::DNA_TO_GODOT_SCALE);
		p_skeleton->set_bone_pose_rotation(bone, (neutral.rotation * Quaternion(d[3], d[4], d[5], d[6])).normalized());
		p_skeleton->set_bone_pose_scale(bone, neutral.scale + Vector3(d[7], d[8], d[9]));
	}
}

void MetaHumanRig::_skeleton_changed(Skeleton3D *p_old, Skeleton3D *p_new) {
	_unbind_rigs();
}

void MetaHumanRig::_process_modification(double p_delta) {
	Skeleton3D *skeleton = get_skeleton();
	if (!skeleton) {
		return;
	}
	run_count++;
	posed_look = _get_look_point(posed_look_point);
	posed_global = posed_look ? skeleton->get_global_transform() : Transform3D();
	const bool bind_wrinkles = face.instance && !face.bound;
	for (Rig *rig : { &body, &face }) {
		if (!rig->bound) {
			_bind_rig(*rig, skeleton, rig == &face);
		}
	}
	// With every mesh hidden there is nothing to pose. Showing one runs this again before it is drawn.
	if (!skeleton->is_skin_in_use()) {
		_advance_blink(p_delta);
		if (bind_wrinkles) {
			_bind_wrinkles(skeleton);
			_update_wrinkles(true);
		}
		return;
	}
	_update_lods(skeleton);
	_advance_blink(p_delta);
	// Body first: the face reads the neck and head the body's animation posed.
	_evaluate_rig(body, skeleton, false);
	_evaluate_rig(face, skeleton, true);
	if (bind_wrinkles) {
		_bind_wrinkles(skeleton);
	}
	_update_wrinkles(bind_wrinkles);
}

bool MetaHumanRig::is_modification_unchanged(double p_delta) {
	Skeleton3D *skeleton = get_skeleton();
	if (!skeleton) {
		return true;
	}
	if (!body.bound || !face.bound) {
		return false;
	}
	// Nothing to pose until a mesh is shown, which runs the rig again.
	if (!skeleton->is_skin_in_use()) {
		return true;
	}
	if (blink_time >= 0.0f) {
		return false;
	}
	if (auto_blink && !Engine::get_singleton()->is_editor_hint() && (auto_blink_wait < 0.0f || auto_blink_wait - (float)p_delta <= 0.0f)) {
		return false;
	}
	Vector3 point;
	const bool look = _get_look_point(point);
	if (look != posed_look || (look && (point != posed_look_point || skeleton->get_global_transform() != posed_global))) {
		return false;
	}
	// The camera may have crossed a level of detail. This also keeps the meshes' ranges and thinning up to date.
	_update_lods(skeleton);
	for (const Rig *rig : { &body, &face }) {
		if (rig->instance && _pick_lod(*rig) != rig->evaluated_lod) {
			return false;
		}
	}
	return true;
}

void MetaHumanRig::skip_modification(double p_delta) {
	// Between blinks this only counts the wait down.
	_advance_blink(p_delta);
}

void MetaHumanRig::_controls_changed() {
	Skeleton3D *skeleton = get_skeleton();
	if (skeleton) {
		skeleton->force_update_deferred();
	}
}

void MetaHumanRig::set_body_dna(const Ref<MetaHumanDNA> &p_dna) {
	_set_rig_dna(body, p_dna);
	_controls_changed();
	update_configuration_warnings();
}

Ref<MetaHumanDNA> MetaHumanRig::get_body_dna() const {
	return body.dna;
}

void MetaHumanRig::set_face_dna(const Ref<MetaHumanDNA> &p_dna) {
	_set_rig_dna(face, p_dna);
	_rebuild_control_names();
	_controls_changed();
	update_configuration_warnings();
}

Ref<MetaHumanDNA> MetaHumanRig::get_face_dna() const {
	return face.dna;
}

void MetaHumanRig::set_control_mode(ControlMode p_mode) {
	control_mode = p_mode;
	notify_property_list_changed();
	_controls_changed();
}

MetaHumanRig::ControlMode MetaHumanRig::get_control_mode() const {
	return control_mode;
}

void MetaHumanRig::set_lod_by_screen_size(bool p_enabled) {
	lod_by_screen_size = p_enabled;
	_controls_changed();
}

bool MetaHumanRig::is_lod_by_screen_size() const {
	return lod_by_screen_size;
}

void MetaHumanRig::set_body_lod(int p_lod) {
	body.lod = p_lod;
	_controls_changed();
}

int MetaHumanRig::get_body_lod() const {
	return body.lod;
}

void MetaHumanRig::set_face_lod(int p_lod) {
	face.lod = p_lod;
	_controls_changed();
}

int MetaHumanRig::get_face_lod() const {
	return face.lod;
}

void MetaHumanRig::set_body_lod_distances(const PackedFloat32Array &p_distances) {
	body.lod_distances = p_distances;
	body.lod_passed.clear();
	_controls_changed();
}

PackedFloat32Array MetaHumanRig::get_body_lod_distances() const {
	return body.lod_distances;
}

void MetaHumanRig::set_face_lod_distances(const PackedFloat32Array &p_distances) {
	face.lod_distances = p_distances;
	face.lod_passed.clear();
	_controls_changed();
}

PackedFloat32Array MetaHumanRig::get_face_lod_distances() const {
	return face.lod_distances;
}

int MetaHumanRig::get_current_body_lod() const {
	return body.evaluated_lod;
}

int MetaHumanRig::get_current_face_lod() const {
	return face.evaluated_lod;
}

PackedStringArray MetaHumanRig::get_control_names() const {
	PackedStringArray names;
	const LocalVector<StringName> &list = control_mode == CONTROL_MODE_FACE_BOARD ? face_board_names : expression_names;
	for (const StringName &name : list) {
		names.push_back(name);
	}
	return names;
}

void MetaHumanRig::set_control(const StringName &p_name, float p_value) {
	if (const int *index = expression_controls.getptr(p_name)) {
		expression_values[*index] = p_value;
	} else if (const int *gui_index = face_board_controls.getptr(p_name)) {
		face_board_values[*gui_index] = p_value;
	} else {
		ERR_FAIL_MSG(vformat("MetaHuman: no face control named '%s'.", p_name));
	}
	_controls_changed();
}

float MetaHumanRig::get_control(const StringName &p_name) const {
	if (const int *index = expression_controls.getptr(p_name)) {
		return expression_values[*index];
	}
	if (const int *gui_index = face_board_controls.getptr(p_name)) {
		return face_board_values[*gui_index];
	}
	ERR_FAIL_V_MSG(0.0, vformat("MetaHuman: no face control named '%s'.", p_name));
}

void MetaHumanRig::reset_controls() {
	for (float &value : expression_values) {
		value = 0.0;
	}
	for (float &value : face_board_values) {
		value = 0.0;
	}
	_controls_changed();
}

float MetaHumanRig::get_final_control(const StringName &p_name) const {
	const int *index = expression_controls.getptr(p_name);
	ERR_FAIL_NULL_V_MSG(index, 0.0, vformat("MetaHuman: no expression control named '%s'.", p_name));
	if (!face.instance) {
		return expression_values[*index];
	}
	const rl4::ConstArrayView<float> raw = face.instance->getRawControlValues();
	return *index < (int)raw.size() ? raw[*index] : 0.0f;
}

void MetaHumanRig::set_look_target(const NodePath &p_path) {
	look_target = p_path;
	_controls_changed();
}

NodePath MetaHumanRig::get_look_target() const {
	return look_target;
}

void MetaHumanRig::set_look_position(const Vector3 &p_position) {
	look_position = p_position;
	_controls_changed();
}

Vector3 MetaHumanRig::get_look_position() const {
	return look_position;
}

void MetaHumanRig::set_look_position_enabled(bool p_enabled) {
	look_position_enabled = p_enabled;
	_controls_changed();
}

bool MetaHumanRig::is_look_position_enabled() const {
	return look_position_enabled;
}

void MetaHumanRig::set_look_weight(float p_weight) {
	look_weight = CLAMP(p_weight, 0.0f, 1.0f);
	_controls_changed();
}

float MetaHumanRig::get_look_weight() const {
	return look_weight;
}

void MetaHumanRig::blink() {
	if (blink_time < 0.0f) {
		blink_time = 0.0f;
		_controls_changed();
	}
}

bool MetaHumanRig::is_blinking() const {
	return blink_time >= 0.0f;
}

float MetaHumanRig::get_blink_amount() const {
	return blink_amount;
}

void MetaHumanRig::set_blink_duration(float p_seconds) {
	blink_duration = MAX(p_seconds, 0.01f);
	_controls_changed();
}

float MetaHumanRig::get_blink_duration() const {
	return blink_duration;
}

void MetaHumanRig::set_auto_blink(bool p_enabled) {
	if (p_enabled == auto_blink) {
		return;
	}
	auto_blink = p_enabled;
	auto_blink_wait = -1.0f;
	if (auto_blink) {
		set_blink_seed(blink_seed);
	}
	_controls_changed();
}

bool MetaHumanRig::is_auto_blink() const {
	return auto_blink;
}

void MetaHumanRig::set_auto_blink_interval_min(float p_seconds) {
	auto_blink_interval_min = MAX(p_seconds, 0.0f);
	auto_blink_wait = -1.0f;
}

float MetaHumanRig::get_auto_blink_interval_min() const {
	return auto_blink_interval_min;
}

void MetaHumanRig::set_auto_blink_interval_max(float p_seconds) {
	auto_blink_interval_max = MAX(p_seconds, 0.0f);
	auto_blink_wait = -1.0f;
}

float MetaHumanRig::get_auto_blink_interval_max() const {
	return auto_blink_interval_max;
}

void MetaHumanRig::set_blink_seed(int p_seed) {
	blink_seed = p_seed;
	auto_blink_wait = -1.0f;
	if (blink_seed != 0) {
		blink_random.seed(blink_seed);
	} else {
		blink_random.randomize();
	}
}

int MetaHumanRig::get_blink_seed() const {
	return blink_seed;
}

void MetaHumanRig::set_face_presets(const Ref<MetaHumanFacePresets> &p_presets) {
	const Callable changed = callable_mp(this, &MetaHumanRig::_presets_changed);
	if (face_presets.is_valid() && face_presets->is_connected(CoreStringName(changed), changed)) {
		face_presets->disconnect_changed(changed);
	}
	face_presets = p_presets;
	if (face_presets.is_valid()) {
		face_presets->connect_changed(changed);
	}
	notify_property_list_changed();
	_presets_changed();
}

Ref<MetaHumanFacePresets> MetaHumanRig::get_face_presets() const {
	return face_presets;
}

PackedStringArray MetaHumanRig::get_preset_names() const {
	return _get_presets_in_use()->get_preset_names();
}

void MetaHumanRig::set_preset(const StringName &p_name, float p_weight) {
	const float weight = CLAMP(p_weight, 0.0f, 1.0f);
	if (weight > 0.0f) {
		ERR_FAIL_COND_MSG(!_get_presets_in_use()->get_presets().has(p_name), vformat("MetaHuman: no face preset named '%s'.", p_name));
		preset_weights[p_name] = weight;
	} else {
		preset_weights.erase(p_name);
	}
	_presets_changed();
}

float MetaHumanRig::get_preset(const StringName &p_name) const {
	const float *weight = preset_weights.getptr(p_name);
	return weight ? *weight : 0.0f;
}

void MetaHumanRig::clear_presets() {
	preset_weights.clear();
	_presets_changed();
}

bool MetaHumanRig::_set(const StringName &p_name, const Variant &p_value) {
	const String name = p_name;
	if (name.begins_with(PRESET_PREFIX)) {
		const StringName preset = name.substr(PRESET_PREFIX.length());
		// Loading a scene sets the weights before or after the presets they name: keep the name either way.
		const float weight = CLAMP(float(p_value), 0.0f, 1.0f);
		if (weight > 0.0f) {
			preset_weights[preset] = weight;
		} else {
			preset_weights.erase(preset);
		}
		_presets_changed();
		return true;
	}
	if (name.begins_with(EXPRESSIONS_PREFIX)) {
		if (const int *index = expression_controls.getptr(StringName(name.substr(EXPRESSIONS_PREFIX.length())))) {
			expression_values[*index] = p_value;
			_controls_changed();
			return true;
		}
	} else if (name.begins_with(FACE_BOARD_PREFIX)) {
		if (const int *index = face_board_controls.getptr(StringName(name.substr(FACE_BOARD_PREFIX.length())))) {
			face_board_values[*index] = p_value;
			_controls_changed();
			return true;
		}
	}
	return false;
}

bool MetaHumanRig::_get(const StringName &p_name, Variant &r_ret) const {
	const String name = p_name;
	if (name.begins_with(PRESET_PREFIX)) {
		r_ret = get_preset(name.substr(PRESET_PREFIX.length()));
		return true;
	}
	if (name.begins_with(EXPRESSIONS_PREFIX)) {
		if (const int *index = expression_controls.getptr(StringName(name.substr(EXPRESSIONS_PREFIX.length())))) {
			r_ret = expression_values[*index];
			return true;
		}
	} else if (name.begins_with(FACE_BOARD_PREFIX)) {
		if (const int *index = face_board_controls.getptr(StringName(name.substr(FACE_BOARD_PREFIX.length())))) {
			r_ret = face_board_values[*index];
			return true;
		}
	}
	return false;
}

void MetaHumanRig::_get_property_list(List<PropertyInfo> *p_list) const {
	// Both sets are listed so animations keying either keep working when the mode changes; only the
	// active one is shown in the inspector.
	const uint32_t expressions_usage = control_mode == CONTROL_MODE_EXPRESSIONS ? PROPERTY_USAGE_DEFAULT : PROPERTY_USAGE_STORAGE;
	const uint32_t face_board_usage = control_mode == CONTROL_MODE_FACE_BOARD ? PROPERTY_USAGE_DEFAULT : PROPERTY_USAGE_STORAGE;
	for (const StringName &name : expression_names) {
		p_list->push_back(PropertyInfo(Variant::FLOAT, EXPRESSIONS_PREFIX + String(name), PROPERTY_HINT_RANGE, "0,1,0.001", expressions_usage));
	}
	for (const StringName &name : face_board_names) {
		p_list->push_back(PropertyInfo(Variant::FLOAT, FACE_BOARD_PREFIX + String(name), PROPERTY_HINT_RANGE, "-1,1,0.001", face_board_usage));
	}
	if (!expression_names.is_empty()) {
		for (const String &name : get_preset_names()) {
			// Saved only when weighted, so a scene that uses none stays as it was.
			const uint32_t usage = preset_weights.has(name) ? PROPERTY_USAGE_DEFAULT : PROPERTY_USAGE_EDITOR;
			p_list->push_back(PropertyInfo(Variant::FLOAT, PRESET_PREFIX + name, PROPERTY_HINT_RANGE, "0,1,0.001", usage));
		}
	}
}

bool MetaHumanRig::_property_can_revert(const StringName &p_name) const {
	const String name = p_name;
	return name.begins_with(EXPRESSIONS_PREFIX) || name.begins_with(FACE_BOARD_PREFIX) || name.begins_with(PRESET_PREFIX);
}

bool MetaHumanRig::_property_get_revert(const StringName &p_name, Variant &r_property) const {
	if (!_property_can_revert(p_name)) {
		return false;
	}
	r_property = 0.0;
	return true;
}

void MetaHumanRig::_validate_property(PropertyInfo &p_property) const {
	if ((p_property.name == "body_lod_distances" && body.lod >= 0) || (p_property.name == "face_lod_distances" && face.lod >= 0)) {
		p_property.usage = PROPERTY_USAGE_NO_EDITOR;
	}
}

void MetaHumanRig::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_body_dna", "dna"), &MetaHumanRig::set_body_dna);
	ClassDB::bind_method(D_METHOD("get_body_dna"), &MetaHumanRig::get_body_dna);
	ClassDB::bind_method(D_METHOD("set_face_dna", "dna"), &MetaHumanRig::set_face_dna);
	ClassDB::bind_method(D_METHOD("get_face_dna"), &MetaHumanRig::get_face_dna);
	ClassDB::bind_method(D_METHOD("set_control_mode", "mode"), &MetaHumanRig::set_control_mode);
	ClassDB::bind_method(D_METHOD("get_control_mode"), &MetaHumanRig::get_control_mode);
	ClassDB::bind_method(D_METHOD("set_lod_by_screen_size", "enabled"), &MetaHumanRig::set_lod_by_screen_size);
	ClassDB::bind_method(D_METHOD("is_lod_by_screen_size"), &MetaHumanRig::is_lod_by_screen_size);
	ClassDB::bind_method(D_METHOD("set_body_lod", "lod"), &MetaHumanRig::set_body_lod);
	ClassDB::bind_method(D_METHOD("get_body_lod"), &MetaHumanRig::get_body_lod);
	ClassDB::bind_method(D_METHOD("set_face_lod", "lod"), &MetaHumanRig::set_face_lod);
	ClassDB::bind_method(D_METHOD("get_face_lod"), &MetaHumanRig::get_face_lod);
	ClassDB::bind_method(D_METHOD("set_body_lod_distances", "distances"), &MetaHumanRig::set_body_lod_distances);
	ClassDB::bind_method(D_METHOD("get_body_lod_distances"), &MetaHumanRig::get_body_lod_distances);
	ClassDB::bind_method(D_METHOD("set_face_lod_distances", "distances"), &MetaHumanRig::set_face_lod_distances);
	ClassDB::bind_method(D_METHOD("get_face_lod_distances"), &MetaHumanRig::get_face_lod_distances);
	ClassDB::bind_method(D_METHOD("get_control_names"), &MetaHumanRig::get_control_names);
	ClassDB::bind_method(D_METHOD("get_animated_map_weights"), &MetaHumanRig::get_animated_map_weights);
	ClassDB::bind_method(D_METHOD("set_control", "name", "value"), &MetaHumanRig::set_control);
	ClassDB::bind_method(D_METHOD("get_control", "name"), &MetaHumanRig::get_control);
	ClassDB::bind_method(D_METHOD("reset_controls"), &MetaHumanRig::reset_controls);
	ClassDB::bind_method(D_METHOD("get_current_body_lod"), &MetaHumanRig::get_current_body_lod);
	ClassDB::bind_method(D_METHOD("get_current_face_lod"), &MetaHumanRig::get_current_face_lod);

	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "body_dna", PROPERTY_HINT_RESOURCE_TYPE, MetaHumanDNA::get_class_static()), "set_body_dna", "get_body_dna");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "face_dna", PROPERTY_HINT_RESOURCE_TYPE, MetaHumanDNA::get_class_static()), "set_face_dna", "get_face_dna");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "control_mode", PROPERTY_HINT_ENUM, "Expressions,Face Board"), "set_control_mode", "get_control_mode");
	ClassDB::bind_method(D_METHOD("get_final_control", "name"), &MetaHumanRig::get_final_control);
	ClassDB::bind_method(D_METHOD("set_look_target", "path"), &MetaHumanRig::set_look_target);
	ClassDB::bind_method(D_METHOD("get_look_target"), &MetaHumanRig::get_look_target);
	ClassDB::bind_method(D_METHOD("set_look_position", "position"), &MetaHumanRig::set_look_position);
	ClassDB::bind_method(D_METHOD("get_look_position"), &MetaHumanRig::get_look_position);
	ClassDB::bind_method(D_METHOD("set_look_position_enabled", "enabled"), &MetaHumanRig::set_look_position_enabled);
	ClassDB::bind_method(D_METHOD("is_look_position_enabled"), &MetaHumanRig::is_look_position_enabled);
	ClassDB::bind_method(D_METHOD("set_look_weight", "weight"), &MetaHumanRig::set_look_weight);
	ClassDB::bind_method(D_METHOD("get_look_weight"), &MetaHumanRig::get_look_weight);
	ClassDB::bind_method(D_METHOD("blink"), &MetaHumanRig::blink);
	ClassDB::bind_method(D_METHOD("is_blinking"), &MetaHumanRig::is_blinking);
	ClassDB::bind_method(D_METHOD("get_blink_amount"), &MetaHumanRig::get_blink_amount);
	ClassDB::bind_method(D_METHOD("set_blink_duration", "seconds"), &MetaHumanRig::set_blink_duration);
	ClassDB::bind_method(D_METHOD("get_blink_duration"), &MetaHumanRig::get_blink_duration);
	ClassDB::bind_method(D_METHOD("set_auto_blink", "enabled"), &MetaHumanRig::set_auto_blink);
	ClassDB::bind_method(D_METHOD("is_auto_blink"), &MetaHumanRig::is_auto_blink);
	ClassDB::bind_method(D_METHOD("set_auto_blink_interval_min", "seconds"), &MetaHumanRig::set_auto_blink_interval_min);
	ClassDB::bind_method(D_METHOD("get_auto_blink_interval_min"), &MetaHumanRig::get_auto_blink_interval_min);
	ClassDB::bind_method(D_METHOD("set_auto_blink_interval_max", "seconds"), &MetaHumanRig::set_auto_blink_interval_max);
	ClassDB::bind_method(D_METHOD("get_auto_blink_interval_max"), &MetaHumanRig::get_auto_blink_interval_max);
	ClassDB::bind_method(D_METHOD("set_blink_seed", "seed"), &MetaHumanRig::set_blink_seed);
	ClassDB::bind_method(D_METHOD("get_blink_seed"), &MetaHumanRig::get_blink_seed);
	ClassDB::bind_method(D_METHOD("set_face_presets", "presets"), &MetaHumanRig::set_face_presets);
	ClassDB::bind_method(D_METHOD("get_face_presets"), &MetaHumanRig::get_face_presets);
	ClassDB::bind_method(D_METHOD("get_preset_names"), &MetaHumanRig::get_preset_names);
	ClassDB::bind_method(D_METHOD("set_preset", "name", "weight"), &MetaHumanRig::set_preset);
	ClassDB::bind_method(D_METHOD("get_preset", "name"), &MetaHumanRig::get_preset);
	ClassDB::bind_method(D_METHOD("clear_presets"), &MetaHumanRig::clear_presets);

	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "face_presets", PROPERTY_HINT_RESOURCE_TYPE, MetaHumanFacePresets::get_class_static()), "set_face_presets", "get_face_presets");
	ADD_GROUP("Gaze", "look_");
	ADD_PROPERTY(PropertyInfo(Variant::NODE_PATH, "look_target", PROPERTY_HINT_NODE_PATH_VALID_TYPES, "Node3D"), "set_look_target", "get_look_target");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "look_position_enabled"), "set_look_position_enabled", "is_look_position_enabled");
	ADD_PROPERTY(PropertyInfo(Variant::VECTOR3, "look_position", PROPERTY_HINT_NONE, "suffix:m"), "set_look_position", "get_look_position");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "look_weight", PROPERTY_HINT_RANGE, "0,1,0.001"), "set_look_weight", "get_look_weight");
	ADD_GROUP("Blink", "");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "blink_duration", PROPERTY_HINT_RANGE, "0.05,1,0.001,suffix:s"), "set_blink_duration", "get_blink_duration");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "auto_blink"), "set_auto_blink", "is_auto_blink");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "auto_blink_interval_min", PROPERTY_HINT_RANGE, "0,20,0.1,or_greater,suffix:s"), "set_auto_blink_interval_min", "get_auto_blink_interval_min");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "auto_blink_interval_max", PROPERTY_HINT_RANGE, "0,20,0.1,or_greater,suffix:s"), "set_auto_blink_interval_max", "get_auto_blink_interval_max");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "blink_seed"), "set_blink_seed", "get_blink_seed");
	ADD_GROUP("LOD", "");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "lod_by_screen_size"), "set_lod_by_screen_size", "is_lod_by_screen_size");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "body_lod", PROPERTY_HINT_RANGE, "-1,7,1"), "set_body_lod", "get_body_lod");
	ADD_PROPERTY(PropertyInfo(Variant::PACKED_FLOAT32_ARRAY, "body_lod_distances", PROPERTY_HINT_NONE, "suffix:m"), "set_body_lod_distances", "get_body_lod_distances");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "face_lod", PROPERTY_HINT_RANGE, "-1,7,1"), "set_face_lod", "get_face_lod");
	ADD_PROPERTY(PropertyInfo(Variant::PACKED_FLOAT32_ARRAY, "face_lod_distances", PROPERTY_HINT_NONE, "suffix:m"), "set_face_lod_distances", "get_face_lod_distances");

	BIND_ENUM_CONSTANT(CONTROL_MODE_EXPRESSIONS);
	BIND_ENUM_CONSTANT(CONTROL_MODE_FACE_BOARD);
}

MetaHumanRig::~MetaHumanRig() {
	_release_rig(body);
	_release_rig(face);
}
