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
#include "core/object/class_db.h"
#include "scene/3d/camera_3d.h"
#include "scene/3d/mesh_instance_3d.h"
#include "scene/3d/skeleton_3d.h"
#include "scene/3d/visual_instance_3d.h"
#include "scene/main/viewport.h"
#include "servers/rendering/rendering_server.h"

namespace {

const String EXPRESSIONS_PREFIX = "expressions/";
const String FACE_BOARD_PREFIX = "face_board/";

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

void MetaHumanRig::_bind_corrective_shapes(Skeleton3D *p_skeleton) {
	corrective_shapes.clear();
	if (face.dna.is_null()) {
		return;
	}
	const PackedStringArray raw_names = face.dna->get_raw_control_names();
	for (int i = 0; i < p_skeleton->get_child_count(); i++) {
		const MeshInstance3D *mesh = Object::cast_to<MeshInstance3D>(p_skeleton->get_child(i));
		if (!mesh || mesh->get_mesh().is_null()) {
			continue;
		}
		for (int shape = 0; shape < mesh->get_blend_shape_count(); shape++) {
			const String name = mesh->get_mesh()->get_blend_shape_name(shape);
			if (!name.begins_with("normals_")) {
				continue;
			}
			const String control = "CTRL_expressions." + name.trim_prefix("normals_");
			CorrectiveShape corrective;
			corrective.mesh = mesh->get_instance_id();
			corrective.shape = shape;
			corrective.control = raw_names.find(control);
			if (control.contains("eyeLookDown")) {
				corrective.suppressed_by = raw_names.find(control.replace("eyeLookDown", "eyeBlink"));
			}
			if (corrective.control >= 0) {
				corrective_shapes.push_back(corrective);
			}
		}
	}
}

// Through the rendering server, like the wrinkle weights, so that they are never saved in the scene.
void MetaHumanRig::_update_corrective_shapes(bool p_force) {
	if (!face.instance || corrective_shapes.is_empty()) {
		return;
	}
	// Raw controls hold the face board's mapping too.
	const rl4::ArrayView<float> raw = face.instance->getRawControlValues();
	for (CorrectiveShape &corrective : corrective_shapes) {
		float weight = corrective.control < (int)raw.size() ? CLAMP(raw[corrective.control], 0.0f, 1.0f) : 0.0f;
		if (corrective.suppressed_by >= 0 && corrective.suppressed_by < (int)raw.size()) {
			weight *= 1.0f - CLAMP(raw[corrective.suppressed_by], 0.0f, 1.0f);
		}
		if (!p_force && weight == corrective.weight) {
			continue;
		}
		corrective.weight = weight;
		const MeshInstance3D *mesh = ObjectDB::get_instance<MeshInstance3D>(corrective.mesh);
		if (mesh) {
			RS::get_singleton()->instance_set_blend_shape_weight(mesh->get_instance(), corrective.shape, weight);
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
	const bool bind_wrinkles = face.instance && !face.bound;
	for (Rig *rig : { &body, &face }) {
		if (!rig->bound) {
			_bind_rig(*rig, skeleton, rig == &face);
		}
	}
	_update_lods(skeleton);
	// Body first: the face reads the neck and head the body's animation posed.
	_evaluate_rig(body, skeleton, false);
	_evaluate_rig(face, skeleton, true);
	if (bind_wrinkles) {
		_bind_wrinkles(skeleton);
		_bind_corrective_shapes(skeleton);
	}
	_update_wrinkles(bind_wrinkles);
	_update_corrective_shapes(bind_wrinkles);
}

void MetaHumanRig::_controls_changed() {
	Skeleton3D *skeleton = get_skeleton();
	if (skeleton) {
		skeleton->force_update_deferred();
	}
}

void MetaHumanRig::set_body_dna(const Ref<MetaHumanDNA> &p_dna) {
	_set_rig_dna(body, p_dna);
	update_configuration_warnings();
}

Ref<MetaHumanDNA> MetaHumanRig::get_body_dna() const {
	return body.dna;
}

void MetaHumanRig::set_face_dna(const Ref<MetaHumanDNA> &p_dna) {
	_set_rig_dna(face, p_dna);
	_rebuild_control_names();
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
}

bool MetaHumanRig::is_lod_by_screen_size() const {
	return lod_by_screen_size;
}

void MetaHumanRig::set_body_lod(int p_lod) {
	body.lod = p_lod;
}

int MetaHumanRig::get_body_lod() const {
	return body.lod;
}

void MetaHumanRig::set_face_lod(int p_lod) {
	face.lod = p_lod;
}

int MetaHumanRig::get_face_lod() const {
	return face.lod;
}

void MetaHumanRig::set_body_lod_distances(const PackedFloat32Array &p_distances) {
	body.lod_distances = p_distances;
	body.lod_passed.clear();
}

PackedFloat32Array MetaHumanRig::get_body_lod_distances() const {
	return body.lod_distances;
}

void MetaHumanRig::set_face_lod_distances(const PackedFloat32Array &p_distances) {
	face.lod_distances = p_distances;
	face.lod_passed.clear();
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

bool MetaHumanRig::_set(const StringName &p_name, const Variant &p_value) {
	const String name = p_name;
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
}

bool MetaHumanRig::_property_can_revert(const StringName &p_name) const {
	const String name = p_name;
	return name.begins_with(EXPRESSIONS_PREFIX) || name.begins_with(FACE_BOARD_PREFIX);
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
