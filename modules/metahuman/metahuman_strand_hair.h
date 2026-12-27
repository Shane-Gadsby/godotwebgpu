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

	// The head bone's pose against its rest, as skinning applies it: the groom is in the skeleton's space.
	ObjectID skeleton_id;
	Transform3D head_offset;
	bool active = false;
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

	void _update_head();
	void _connect_skeleton();
	void _disconnect_skeleton();

protected:
	void _notification(int p_what);
	static void _bind_methods();

public:
	void set_strand_data(const Ref<MetaHumanStrandData> &p_data) { strand_data = p_data; }
	Ref<MetaHumanStrandData> get_strand_data() const { return strand_data; }
	void set_skeleton_path(const NodePath &p_path);
	NodePath get_skeleton_path() const { return skeleton_path; }
	void set_head_bone(const StringName &p_bone) { head_bone = p_bone; }
	StringName get_head_bone() const { return head_bone; }
	void set_simulator_path(const NodePath &p_path) { simulator_path = p_path; }
	NodePath get_simulator_path() const { return simulator_path; }
	void set_fallback_meshes(const TypedArray<NodePath> &p_meshes);
	TypedArray<NodePath> get_fallback_meshes() const { return fallback_meshes; }

	// World from the groom's space.
	Transform3D get_strand_transform() const;
	Transform3D get_previous_strand_transform(const Transform3D &p_current) const;
	void remember_strand_transform();
	// How far the simulator's guides have moved their hair, in the groom's space, r_points a guide; empty
	// without a simulator. r_previous is what get_guide_offsets() gave the frame before.
	PackedVector3Array get_guide_offsets(int &r_points, PackedVector3Array &r_previous);
	// Whether the strand pass draws this groom now (the ribbons are then shadow casters only).
	bool is_strand_pass_active() const { return active; }
	void set_strand_pass_active(bool p_active);

	// Whether this renderer can run the strand pass at all.
	static bool is_supported();
	// Frees the shared state; module shutdown.
	static void cleanup();
};
