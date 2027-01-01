/**************************************************************************/
/*  metahuman_hair_simulator.h                                            */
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

#include "core/io/resource.h"
#include "core/object/worker_thread_pool.h"
#include "core/templates/local_vector.h"
#include "scene/3d/skeleton_modifier_3d.h"
#include "scene/resources/image_texture.h"
#include "scene/resources/material.h"

class Image;
class MeshInstance3D;

// What the solver is run with.
struct MetaHumanHairSolverSettings {
	Vector3 gravity = Vector3(0, -9.8, 0);
	float damping = 0.1;
	float root_stiffness = 0.6;
	float tip_stiffness = 0.02;
	// Solver steps per 1/60 s (a fixed step of 1 / (60 * substeps) seconds).
	int substeps = 2;
	int iterations = 3;

	float get_step() const { return 1.0f / (60.0f * MAX(substeps, 1)); }
};

// A collider as the solver sees it: a capsule (a sphere when a and b are the same point), placed in
// the world, and where it was in the rest pose (skeleton space).
struct MetaHumanHairCapsule {
	Vector3 a;
	Vector3 b;
	Vector3 rest_a;
	Vector3 rest_b;
	float radius = 0.0;
};

// The guide curves of a groom, as the simulator needs them: their rest shape in skeleton space
// (point_count points each), the skin binding of their roots, and the colliders they keep out of.
class MetaHumanHairSimulation : public Resource {
	GDCLASS(MetaHumanHairSimulation, Resource);

	uint32_t revision = 0;

	int point_count = 16;
	PackedVector3Array rest_points;
	PackedInt32Array root_bones; // 4 per guide.
	PackedFloat32Array root_weights; // 4 per guide.
	PackedInt32Array collider_bones;
	PackedVector3Array collider_offsets; // In the bone's space.
	PackedVector3Array collider_tails; // The capsule's other end, same space; empty for spheres.
	PackedFloat32Array collider_radii;
	float collision_margin = 0.0;

protected:
	static void _bind_methods();

public:
	// Counts changes to the colliders, which a resting simulator has to notice.
	uint32_t get_revision() const { return revision; }

	void set_point_count(int p_count);
	int get_point_count() const;
	int get_guide_count() const;
	void set_rest_points(const PackedVector3Array &p_points);
	PackedVector3Array get_rest_points() const;
	void set_root_bones(const PackedInt32Array &p_bones);
	PackedInt32Array get_root_bones() const;
	void set_root_weights(const PackedFloat32Array &p_weights);
	PackedFloat32Array get_root_weights() const;
	void set_collider_bones(const PackedInt32Array &p_bones);
	PackedInt32Array get_collider_bones() const;
	void set_collider_offsets(const PackedVector3Array &p_offsets);
	PackedVector3Array get_collider_offsets() const;
	void set_collider_tails(const PackedVector3Array &p_tails);
	PackedVector3Array get_collider_tails() const;
	void set_collider_radii(const PackedFloat32Array &p_radii);
	PackedFloat32Array get_collider_radii() const;
	void set_collision_margin(float p_margin);
	float get_collision_margin() const;
};

// Simulates a groom's guides every frame and hands the hair meshes how far each guide point moved
// from where skinning alone puts it, as a texture their vertex shaders read (guide_offsets: one row
// per guide, one texel per point). Every rendered strand and shell vertex follows its two guides,
// so the simulation costs ~20 k particles however dense the hair is drawn.
//
// The solver is position-based: Verlet integration with damping, segment lengths kept, a shape
// constraint that pulls toward the groomed rest pose (stiff at the root, loose at the tip, so the
// style holds while the ends swing), and capsule colliders on bones.
//
// It runs on the WorkerThreadPool: a frame hands over the bone transforms and takes the result of
// the frame before, so the main thread never waits for it. Hair nobody can see is not stepped, and
// neither is hair that has come to rest on a character that is not moving.
class MetaHumanHairSimulator : public SkeletonModifier3D {
	GDCLASS(MetaHumanHairSimulator, SkeletonModifier3D);

public:
	virtual bool is_modification_unchanged(double p_delta) override;
	virtual void skip_modification(double p_delta) override;

	static constexpr int LOD_GUIDE_STRIDE = 4; // One guide in this many is simulated far off.
	static constexpr float LOD_BLEND_TIME = 0.5; // Seconds a change of level takes.

	// Everything the worker reads and writes. The main thread touches it only with no task running.
	struct Job {
		// Fixed for a simulation.
		int point_count = 0;
		int guide_count = 0;
		PackedVector3Array rest;
		LocalVector<int> root_bones; // 4 per guide, indices into `skin`.
		LocalVector<float> root_weights;
		LocalVector<float> segment_lengths;
		// This run's inputs.
		MetaHumanHairSolverSettings settings;
		Vector3 wind;
		Transform3D skeleton_global;
		LocalVector<Transform3D> skin; // Skinning transforms (pose * inverse rest) of the bones used.
		LocalVector<MetaHumanHairCapsule> colliders;
		float margin = 0.0;
		int steps = 0;
		float follow = 0.0; // 0 all guides are simulated, 1 only the leaders, between them a blend.
		float step_ratio = 1.0; // How much longer than the node's own the steps are.
		bool restore = false; // Put the points back in their groomed shape.
		bool carry = false; // The character jumped: move the points with it.
		Transform3D carry_transform;
		// Worked out from the above, and kept.
		LocalVector<int> order; // The guides, those lying together next to each other.
		LocalVector<float> rest_distances; // Of each point from each collider, as groomed.
		LocalVector<Vector3> rest_colliders; // The ends those were measured against.
		LocalVector<real_t> scratch;
		LocalVector<int> near_colliders;
		LocalVector<int> leaders; // The guides still simulated far off, chosen when first needed.
		LocalVector<int> followers;
		LocalVector<int> leader_of; // One per guide.
		bool followers_stale = false; // The followers' points were left behind.
		float state_ratio = 1.0; // The step_ratio the points were last moved with.
		// State.
		LocalVector<Vector3> positions; // World space.
		LocalVector<Vector3> previous;
		LocalVector<Vector3> targets;
		LocalVector<Transform3D> guide_transforms; // World space.
		LocalVector<Vector3> accelerations; // One per guide.
		// Results.
		PackedByteArray offsets; // The texture's texels.
		float max_offset = 0.0;
		float mean_offset = 0.0;
		bool offsets_changed = false;
		bool still = false; // No point moved noticeably in the last step.
	};

private:
	// A material slot of a hair mesh that carries our copy.
	struct Binding {
		ObjectID mesh;
		int surface = 0; // -1 is the material override.
		Ref<Material> copy;
		Ref<Material> replaced; // What the slot held before.
	};

	Ref<MetaHumanHairSimulation> simulation;
	TypedArray<NodePath> hair_meshes;
	bool simulating = true;
	MetaHumanHairSolverSettings settings;
	Vector3 wind;
	float simulation_distance = 3.5;
	float lod_distance = 2.5;
	bool reduced = false;
	float blend = 0.0; // Toward the reduced level.
	bool cull_off_screen = true;
	float teleport_distance = 0.3;
	float teleport_angle = Math::deg_to_rad(60.0f);

	Job job;
	WorkerThreadPool::TaskID task = WorkerThreadPool::INVALID_TASK_ID;
	bool initialized = false;
	bool restore_pending = false;
	bool teleport_pending = false;
	bool dirty = true; // Something changed that a resting simulation has to see.
	bool unseen = false;
	bool holding_groom = false; // Not simulating: the offsets are zero already.
	uint64_t runs_submitted = 0;
	int still_runs = 0;
	bool rested = false; // The last run found nothing to work out.
	uint32_t simulation_revision = 0;
	float accumulated = 0.0;
	uint64_t steps_run = 0;
	uint64_t uploads = 0;
	// The bones `Job::skin` holds, and their inverse rests.
	LocalVector<int> used_bones;
	LocalVector<Transform3D> used_rest_inverse;
	// The bone that carries most of the hair, for where the hair is.
	int center_bone = -1; // Index into used_bones.
	Vector3 rest_center;
	float rest_radius = 0.0;
	Transform3D submitted_center; // World transform of the hair's centre at the last run.
	LocalVector<Transform3D> submitted_skin;
	Transform3D submitted_skeleton;
	LocalVector<MetaHumanHairCapsule> submitted_colliders;

	Ref<Image> offset_image;
	Ref<ImageTexture> offset_texture;
	bool materials_bound = false;
	LocalVector<Binding> bindings;
	PackedByteArray uploaded;

	void _initialize(Skeleton3D *p_skeleton);
	void _finish_task();
	void _collect();
	void _upload(const PackedByteArray &p_texels);
	void _hold_groom();
	float _screen_distance(const Vector3 &p_center) const;
	bool _is_seen(const Vector3 &p_center, float p_radius) const;
	void _update_materials();
	void _bind_slot(MeshInstance3D *p_mesh, int p_surface);
	void _unbind_materials();
	void _reset_state();

protected:
	static void _bind_methods();
	void _notification(int p_what);
	virtual void _process_modification(double p_delta) override;

public:
	// The worker's work on a Job, and what a Job needs before its first run (its rest shape, point
	// and guide count set). Public so that the tests can hold the solver against a plain one.
	static void run_job(void *p_job);
	static void prepare_job(Job &r_job);
	// Runs handed to the worker so far.
	uint64_t get_runs_submitted() const { return runs_submitted; }

	virtual bool has_process() const override { return true; }

	void set_simulation(const Ref<MetaHumanHairSimulation> &p_simulation);
	Ref<MetaHumanHairSimulation> get_simulation() const;
	void set_hair_meshes(const TypedArray<NodePath> &p_meshes);
	TypedArray<NodePath> get_hair_meshes() const;
	void set_simulating(bool p_simulating);
	bool is_simulating() const;
	void set_gravity(const Vector3 &p_gravity);
	Vector3 get_gravity() const;
	void set_wind(const Vector3 &p_wind);
	Vector3 get_wind() const;
	void set_damping(float p_damping);
	float get_damping() const;
	void set_root_stiffness(float p_stiffness);
	float get_root_stiffness() const;
	void set_tip_stiffness(float p_stiffness);
	float get_tip_stiffness() const;
	void set_substeps(int p_substeps);
	int get_substeps() const;
	void set_iterations(int p_iterations);
	int get_iterations() const;
	void set_simulation_distance(float p_distance);
	float get_simulation_distance() const;
	void set_lod_distance(float p_distance);
	float get_lod_distance() const;
	void set_cull_off_screen(bool p_cull);
	bool is_culling_off_screen() const;
	void set_teleport_distance(float p_distance);
	float get_teleport_distance() const;
	void set_teleport_angle(float p_angle);
	float get_teleport_angle() const;

	// Carries the hair with the character on the next update instead of letting it trail behind.
	void teleport();
	// Puts the materials the game now has on the hair meshes back under simulation, copying them anew.
	void rebind_materials();
	// Solver steps run and texture uploads made so far.
	uint64_t get_steps_run() const { return steps_run; }
	uint64_t get_uploads() const { return uploads; }

	// Snaps the hair back to its rest pose (after a teleport, say).
	void reset();
	// The largest distance a guide point is from where skinning alone puts it, this frame (meters).
	float get_max_offset() const;
	// The mean of the same over all guide points.
	float get_mean_offset() const;
	// The offsets the hair meshes are drawn with, point_count per guide, in skeleton space.
	PackedVector3Array get_guide_offsets() const;

	~MetaHumanHairSimulator();
};
