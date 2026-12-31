/**************************************************************************/
/*  metahuman_rig.h                                                       */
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

#include "metahuman_dna.h"
#include "metahuman_face_presets.h"

#include "core/math/random_pcg.h"
#include "core/templates/hash_map.h"
#include "core/templates/local_vector.h"
#include "core/templates/pair.h"
#include "scene/3d/skeleton_modifier_3d.h"

namespace rl4 {
class RigInstance;
} // namespace rl4

class Camera3D;

// Evaluates a MetaHuman's body and face rigs with RigLogic and poses the skeleton.
//
// The body rig only adds correctives (RBF, twist and swing joints) driven by the pose animation
// gives the main joints. The face rig turns face controls into the ~800 face joints. Each rig
// writes only the joints that move at its current LOD; no rig moves a joint that animation drives.
class MetaHumanRig : public SkeletonModifier3D {
	GDCLASS(MetaHumanRig, SkeletonModifier3D);

public:
	enum ControlMode {
		// The raw expression controls (`CTRL_expressions.*`): what Unreal's face animation curves,
		// ARKit and Live Link drive.
		CONTROL_MODE_EXPRESSIONS,
		// The face board controls (`CTRL_L_brow_down.ty`, ...), mapped to expressions by the rig.
		CONTROL_MODE_FACE_BOARD,
	};

private:
	struct Driver {
		int bone = -1;
		uint16_t raw_control = 0;
		Quaternion neutral_inverse;
	};

	struct Rig {
		Ref<MetaHumanDNA> dna;
		rl4::RigInstance *instance = nullptr;
		LocalVector<int> joint_bones;
		LocalVector<Driver> drivers;
		// Per LOD: the joints that move at that LOD and exist in the skeleton.
		LocalVector<LocalVector<uint16_t>> lod_joints;
		LocalVector<float> last_inputs;
		int evaluated_lod = -1;
		int lod = -1;
		PackedFloat32Array lod_distances;
		// Where LOD distance is measured from: the bone nearest the center of the rig's meshes, which is
		// where their visibility ranges measure from (the center of their AABB).
		int lod_reference_bone = -1;
		// From that bone to the center of the rig's LOD 0 mesh, in the bone's space.
		Vector3 lod_offset;
		// Per entry of `lod_distances`: whether the camera is past it, with hysteresis.
		LocalVector<bool> lod_passed;
		bool bound = false;
	};

	Rig body;
	Rig face;
	bool lod_by_screen_size = true;
	// The meshes under the skeleton that have a visibility range, which the rig rescales.
	LocalVector<ObjectID> lod_meshes;
	int lod_child_count = -1;
	float lod_screen_factor = 1.0;
	bool lod_ranges_dirty = true;
	ControlMode control_mode = CONTROL_MODE_EXPRESSIONS;

	// The wrinkle and blood flow weights of the face (a region has one weight for both), packed as the skin shader reads them (see
	// `wrinkle_slot()`), and the meshes that show them.
	static constexpr int WRINKLE_SLOTS = 11;
	LocalVector<ObjectID> wrinkle_meshes;
	// Per animated map of the face DNA: slot * 4 + channel, -1 for one that is not read.
	LocalVector<int> wrinkle_targets;
	Vector4 wrinkle_values[WRINKLE_SLOTS];

	// Face control values, by raw control index (expressions) and GUI control index (face board).
	LocalVector<float> expression_values;
	LocalVector<float> face_board_values;

	// Face controls the user can set, by control name. Driver inputs (`head.qx`, ...) are not among
	// them: the rig reads those from the skeleton.
	HashMap<StringName, int> expression_controls;
	HashMap<StringName, int> face_board_controls;
	LocalVector<StringName> expression_names;
	LocalVector<StringName> face_board_names;

	// What the rig adds on top of the controls when it evaluates the face. The controls themselves are never
	// written, so whatever the game or an animation set comes back unchanged when a layer ends.
	enum Eye {
		EYE_L,
		EYE_R,
		EYE_MAX,
	};
	enum EyeLook {
		EYE_LOOK_UP,
		EYE_LOOK_DOWN,
		EYE_LOOK_LEFT, // Toward the character's left (+X).
		EYE_LOOK_RIGHT,
		EYE_LOOK_MAX,
	};
	struct Gaze {
		// Found on first use, from the face DNA.
		bool calibrated = false;
		int control[EYE_MAX][EYE_LOOK_MAX] = {};
		// How far the eye joint turns with the control at 1, in radians.
		float range[EYE_MAX][EYE_LOOK_MAX] = {};
		Vector3 eye_rest[EYE_MAX];
		int eye_bone[EYE_MAX] = { -1, -1 };
	};

	NodePath look_target;
	Vector3 look_position;
	bool look_position_enabled = false;
	float look_weight = 1.0;
	Gaze gaze;

	static constexpr float DEFAULT_BLINK_DURATION = 0.15;
	float blink_duration = DEFAULT_BLINK_DURATION;
	// Seconds into the running blink, negative between blinks.
	float blink_time = -1.0;
	float blink_amount = 0.0;
	bool auto_blink = false;
	float auto_blink_interval_min = 2.0;
	float auto_blink_interval_max = 6.0;
	float auto_blink_wait = -1.0;
	int blink_seed = 0;
	RandomPCG blink_random;

	Ref<MetaHumanFacePresets> face_presets;
	mutable Ref<MetaHumanFacePresets> default_presets;
	// Preset name to weight, only those above 0.
	HashMap<StringName, float> preset_weights;
	// What the weighted presets add, by raw control index.
	LocalVector<Pair<int, float>> preset_sums;
	bool preset_sums_dirty = false;
	// The gaze of the last run, to tell whether the next would differ.
	bool posed_look = false;
	Vector3 posed_look_point;
	Transform3D posed_global;
	uint64_t run_count = 0;
	// The raw controls the layers wrote in the last face evaluation.
	LocalVector<int> layered_controls;

	Ref<MetaHumanFacePresets> _get_presets_in_use() const;
	void _presets_changed();
	void _rebuild_preset_sums();
	void _calibrate_gaze(Skeleton3D *p_skeleton);
	bool _get_look_point(Vector3 &r_point) const;
	void _advance_blink(double p_delta);
	void _apply_face_layers(Skeleton3D *p_skeleton);

	void _set_rig_dna(Rig &r_rig, const Ref<MetaHumanDNA> &p_dna);
	void _release_rig(Rig &r_rig);
	void _bind_rig(Rig &r_rig, Skeleton3D *p_skeleton, bool p_face);
	void _unbind_rigs();
	void _rebuild_control_names();
	int _pick_lod(const Rig &p_rig) const;
	float _get_screen_factor(const Camera3D *p_camera) const;
	void _update_lod_state(Rig &r_rig, const Vector3 &p_camera_position);
	void _find_lod_meshes(Skeleton3D *p_skeleton);
	void _apply_lod_ranges();
	void _update_thinning(Skeleton3D *p_skeleton);
	void _update_lods(Skeleton3D *p_skeleton);
	void _evaluate_rig(Rig &r_rig, Skeleton3D *p_skeleton, bool p_face);
	void _controls_changed();
	void _bind_wrinkles(Skeleton3D *p_skeleton);
	void _update_wrinkles(bool p_force);

protected:
	static void _bind_methods();
	bool _set(const StringName &p_name, const Variant &p_value);
	bool _get(const StringName &p_name, Variant &r_ret) const;
	void _get_property_list(List<PropertyInfo> *p_list) const;
	bool _property_can_revert(const StringName &p_name) const;
	bool _property_get_revert(const StringName &p_name, Variant &r_property) const;
	void _validate_property(PropertyInfo &p_property) const;

	virtual void _skeleton_changed(Skeleton3D *p_old, Skeleton3D *p_new) override;
	virtual void _process_modification(double p_delta) override;

public:
	virtual bool is_modification_unchanged(double p_delta) override;
	virtual void skip_modification(double p_delta) override;
	// How many times the rig has posed (or, unseen, passed over) its skeleton. For tests.
	uint64_t get_run_count() const { return run_count; }

	void set_body_dna(const Ref<MetaHumanDNA> &p_dna);
	Ref<MetaHumanDNA> get_body_dna() const;
	void set_face_dna(const Ref<MetaHumanDNA> &p_dna);
	Ref<MetaHumanDNA> get_face_dna() const;

	void set_control_mode(ControlMode p_mode);
	ControlMode get_control_mode() const;

	void set_lod_by_screen_size(bool p_enabled);
	bool is_lod_by_screen_size() const;
	void set_body_lod(int p_lod);
	int get_body_lod() const;
	void set_face_lod(int p_lod);
	int get_face_lod() const;
	void set_body_lod_distances(const PackedFloat32Array &p_distances);
	PackedFloat32Array get_body_lod_distances() const;
	void set_face_lod_distances(const PackedFloat32Array &p_distances);
	PackedFloat32Array get_face_lod_distances() const;

	PackedStringArray get_control_names() const;
	PackedFloat32Array get_animated_map_weights() const;
	void set_control(const StringName &p_name, float p_value);
	float get_control(const StringName &p_name) const;
	void reset_controls();
	float get_final_control(const StringName &p_name) const;

	void set_look_target(const NodePath &p_path);
	NodePath get_look_target() const;
	void set_look_position(const Vector3 &p_position);
	Vector3 get_look_position() const;
	void set_look_position_enabled(bool p_enabled);
	bool is_look_position_enabled() const;
	void set_look_weight(float p_weight);
	float get_look_weight() const;

	void blink();
	bool is_blinking() const;
	float get_blink_amount() const;
	void set_blink_duration(float p_seconds);
	float get_blink_duration() const;
	void set_auto_blink(bool p_enabled);
	bool is_auto_blink() const;
	void set_auto_blink_interval_min(float p_seconds);
	float get_auto_blink_interval_min() const;
	void set_auto_blink_interval_max(float p_seconds);
	float get_auto_blink_interval_max() const;
	void set_blink_seed(int p_seed);
	int get_blink_seed() const;
	// The closedness (0 to 1) of a blink `p_time` seconds old that lasts `p_duration`.
	static float blink_curve(float p_time, float p_duration);

	void set_face_presets(const Ref<MetaHumanFacePresets> &p_presets);
	Ref<MetaHumanFacePresets> get_face_presets() const;
	PackedStringArray get_preset_names() const;
	void set_preset(const StringName &p_name, float p_weight);
	float get_preset(const StringName &p_name) const;
	void clear_presets();

	int get_current_body_lod() const;
	int get_current_face_lod() const;

	~MetaHumanRig();
};

VARIANT_ENUM_CAST(MetaHumanRig::ControlMode);
