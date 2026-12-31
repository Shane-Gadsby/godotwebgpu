/**************************************************************************/
/*  metahuman_strand_hair.h                                               */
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

#include "metahuman_strand_data.h"

#include "scene/3d/node_3d.h"

class Viewport;

class Skeleton3D;

// Puts a MetaHumanStrandData groom on a character's head. While it is visible, the renderer is Forward+ and
// rendering/hair/strand_pass is on, it hands the groom to its viewport's MetaHumanStrandEffect each frame and
// turns the ribbon meshes it replaces into shadow casters only; otherwise the ribbons draw as before.
class MetaHumanStrandHair : public Node3D {
	GDCLASS(MetaHumanStrandHair, Node3D);

	Ref<MetaHumanStrandData> strand_data;
	NodePath skeleton_path = NodePath("..");
	StringName head_bone = "head";
	NodePath simulator_path;
	TypedArray<NodePath> fallback_meshes;
	// A groom of the face (brows, lashes, beard, fuzz): under rendering/hair/strand_face_hair.
	bool face_hair = false;
	// Strands are gone past this distance, fading over the margin either side; 0 is no limit.
	float visible_distance = 0.0;
	float visible_margin = 0.0;
	// A skinned groom: its bones, and its clusters' offsets as of the last skeleton update.
	LocalVector<int> skin_bone_ids;
	PackedVector3Array skin_offsets;

	// The head bone's pose against its rest, as skinning applies it: the groom is in the skeleton's space.
	ObjectID skeleton_id;
	Transform3D head_offset;
	bool active = false;
	// The switch by size: whether the head is small on screen, and how far the strands are faded in (0: ribbons).
	bool small = false;
	// Whether update_switch() has chosen since the pass last stopped: the first choice has nothing to keep to or fade from.
	bool switching = false;
	float fade = 0.0;
	// The share of the ribbons' pixels drawn while they fade; 0 when they only cast shadows.
	float ribbons = 1.0;
	// Whether the casters in fallback_meshes are kept out of the directional lights' cascades.
	bool casters_skip_sun = false;
	struct Hidden {
		ObjectID node;
		bool visible = true;
		int cast_shadow = 0;
	};
	LocalVector<Hidden> hidden;
	// Where the groom was, and the frame that may use it, for its motion vectors.
	Transform3D previous_transform;
	uint64_t previous_frame = 0;
	PackedVector3Array previous_guides;
	uint64_t previous_guides_frame = 0;

	void _update_head();
	void _connect_skeleton();
	void _disconnect_skeleton();
	void _set_ribbons(float p_share);

protected:
	void _notification(int p_what);
	static void _bind_methods();

public:
	void set_strand_data(const Ref<MetaHumanStrandData> &p_data) {
		strand_data = p_data;
		skin_bone_ids.clear();
		skin_offsets.clear();
	}
	Ref<MetaHumanStrandData> get_strand_data() const { return strand_data; }
	void set_skeleton_path(const NodePath &p_path);
	NodePath get_skeleton_path() const { return skeleton_path; }
	void set_head_bone(const StringName &p_bone) { head_bone = p_bone; }
	StringName get_head_bone() const { return head_bone; }
	void set_simulator_path(const NodePath &p_path) { simulator_path = p_path; }
	NodePath get_simulator_path() const { return simulator_path; }
	void set_face_hair(bool p_face) { face_hair = p_face; }
	bool is_face_hair() const { return face_hair; }
	void set_visible_distance(float p_distance) { visible_distance = p_distance; }
	float get_visible_distance() const { return visible_distance; }
	void set_visible_margin(float p_margin) { visible_margin = p_margin; }
	float get_visible_margin() const { return visible_margin; }
	// The coverage visible_distance and visible_margin leave at p_distance from the camera.
	float get_range_coverage(float p_distance) const;
	void set_fallback_meshes(const TypedArray<NodePath> &p_meshes);
	TypedArray<NodePath> get_fallback_meshes() const { return fallback_meshes; }

	// World from the groom's space.
	Transform3D get_strand_transform() const;
	Transform3D get_previous_strand_transform(const Transform3D &p_current) const;
	void remember_strand_transform();
	// How far the simulator's guides have moved their hair, in the groom's space, r_points a guide; empty
	// without a simulator. r_previous is what get_guide_offsets() gave the frame before.
	PackedVector3Array get_guide_offsets(int &r_points, PackedVector3Array &r_previous);
	// Whether the strand pass draws this groom now. The ribbons are then shadow casters only, except while one
	// fades into the other.
	bool is_strand_pass_active() const { return active; }
	// Picks strands or ribbons for a head p_screen_size of the viewport's height, and fades towards the choice.
	// p_delta is the time since the last call, for the fade.
	void update_switch(float p_screen_size, float p_delta);
	// Changes to the pass (true) or the ribbons at once, without a fade.
	void set_strand_pass_active(bool p_active);
	// The strands cast the sun's shadow themselves: the casters that stood in for them leave it to them.
	void set_casters_skip_sun(bool p_skip);
	float get_strand_fade() const { return fade; }
	// The strands' coverage at the current fade.
	float get_strand_coverage() const { return MIN(1.0f, 2.0f * fade); }
	// The layers the ribbons are on.
	uint32_t get_layer_mask() const;

	// Whether this renderer can run the strand pass at all.
	static bool is_supported();
	// rendering/hair/strand_quality for one viewport; -1 goes back to the project setting.
	static void set_viewport_strand_quality(Viewport *p_viewport, int p_quality);
	static int get_viewport_strand_quality(Viewport *p_viewport);
	// Frees the shared state; module shutdown.
	static void cleanup();
};
