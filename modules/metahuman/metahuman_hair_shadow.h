/**************************************************************************/
/*  metahuman_hair_shadow.h                                               */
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

#include "core/templates/hash_set.h"
#include "scene/3d/skeleton_modifier_3d.h"

// Gives the MetaHuman shaders what they need to work out how much hair lies between a point and a light
// (or the skin and the hair above it): the groom's density grids, and each frame the head's movement away
// from its rest pose, which carries a posed point back into the grids' space. The grids are rigid with the
// head bone.
//
// While the node is off, out of the tree or freed, the grids are not on the head: the meshes are told
// (hair_head_followed) and are shaded as if there were no grid.
//
// Set as server parameters and not on the resources, so nothing is written into a scene saved from the
// editor.
class MetaHumanHairShadow : public SkeletonModifier3D {
	GDCLASS(MetaHumanHairShadow, SkeletonModifier3D);

	StringName head_bone = "head";
	// The scalp grooms with the head filled in: what the hair's own shaders march towards each light.
	Ref<MetaHumanHairDensity> hair_density;
	// Every groom without the head: what darkens the skin.
	Ref<MetaHumanHairDensity> skin_density;
	TypedArray<NodePath> hair_meshes;
	TypedArray<NodePath> skin_meshes;

	// The last transform sent to the meshes, so a still head costs nothing.
	Transform3D sent;
	// The materials that have their grid. Looked at again every update: MetaHumanHairSimulator, and a game,
	// may give a mesh a material of its own.
	HashSet<RID> mapped;
	bool maps_dirty = true;
	bool transform_dirty = true; // Not sent yet: the meshes start without the grids.

	void _apply_maps();
	void _set_mesh_parameter(const StringName &p_name, const Variant &p_value) const;
	void _unfollow();
	void _apply_transform(const Transform3D &p_rest_from_posed);

protected:
	static void _bind_methods();
	void _notification(int p_what);
	virtual void _set_active(bool p_active) override;
	virtual void _process_modification(double p_delta) override;

public:
	// The head has not moved if nothing posed it: only new maps, or being switched back on, need a run.
	virtual bool is_modification_unchanged(double p_delta) override { return !maps_dirty && !transform_dirty; }
	virtual void skip_modification(double p_delta) override { _apply_maps(); }

	void set_head_bone(const StringName &p_bone) { head_bone = p_bone; }
	StringName get_head_bone() const { return head_bone; }
	void set_hair_density(const Ref<MetaHumanHairDensity> &p_density);
	Ref<MetaHumanHairDensity> get_hair_density() const { return hair_density; }
	void set_skin_density(const Ref<MetaHumanHairDensity> &p_density);
	Ref<MetaHumanHairDensity> get_skin_density() const { return skin_density; }
	void set_hair_meshes(const TypedArray<NodePath> &p_meshes);
	TypedArray<NodePath> get_hair_meshes() const { return hair_meshes; }
	void set_skin_meshes(const TypedArray<NodePath> &p_meshes);
	TypedArray<NodePath> get_skin_meshes() const { return skin_meshes; }

	// Takes a posed point (skeleton space) back to where it was at rest, if it moved with the head.
	static Transform3D rest_from_posed(const Transform3D &p_posed, const Transform3D &p_rest) { return p_rest * p_posed.affine_inverse(); }
};
