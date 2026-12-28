/**************************************************************************/
/*  audio_occlusion_tracer.h                                              */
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

#ifndef PHYSICS_3D_DISABLED

#include "core/object/object.h"
#include "core/templates/hash_map.h"
#include "core/templates/hash_set.h"
#include "core/templates/local_vector.h"
#include "core/templates/rid.h"
#include "scene/main/node.h"
#include "servers/audio/acoustic_material.h"
#include "servers/audio/audio_diffraction.h"
#include "servers/audio/audio_occlusion.h"
#include "servers/audio/audio_server.h"
#include "servers/physics_3d/physics_server_3d_types.h"

class AudioStreamPlayer3D;
class Node3D;
class PhysicsDirectSpaceState3D;

// What a 3D sound asks the tracer to measure: the listener it is heard by, and where it is.
struct AudioOcclusionQuery {
	Vector3 listener_position;
	Vector3 source_position;
	RID space;
	// The nodes the two are on, whose own colliders must not occlude them (a camera inside a character's capsule).
	const Node3D *listener_node = nullptr;
	const Node3D *source_node = nullptr;
};

// Dynamic occlusion: rays from the listener to each 3D sound, through the acoustic materials of the colliders they
// cross, become the gain and low-pass cutoff that AudioServer (and the web's Sample driver) apply to the sound.
//
// It runs once per physics frame, before the step: Box3D and Jolt refuse queries while their space steps, and a
// query made between steps sees the world as the nodes' physics processing is about to leave it. Each source is traced
// at the rate of the quality level (AudioOcclusion::get_quality_settings()), the sources due in a frame are spread over
// the worker pool as one high-priority group task (a low-priority one gets a third of the pool, which on the web is one
// thread), and the frame waits for them. GodotPhysics3D loses hits under concurrent queries, so it traces on the main
// thread.
//
// What a ray crosses, and what that costs the sound (design: webgpu_site/SPATIAL_AUDIO_DESIGN.md, 3.4):
//   - A collider with an AcousticSurface3D child uses that node's material.
//   - Any other uses the material of its physics layer from the table in AudioServer (the most blocking one when it
//     is on several layers with entries), and a collider on no layer with one uses the default material.
//   - A closed volume counts once: the hit that leaves a collider the ray just entered costs nothing.
class AudioOcclusionTracer : public Object {
	GDSOFTCLASS(AudioOcclusionTracer, Object);

public:
	struct Material {
		float transmission = 1.0f;
		float low_transmission = 1.0f;
		float inverse_square = 0.0f; // 1 / cutoff^2.
		// What a reflection keeps out: the low, middle and high band (AudioReverb).
		float absorption[3] = { AcousticMaterial::DEFAULT_ABSORPTION, AcousticMaterial::DEFAULT_ABSORPTION, AcousticMaterial::DEFAULT_HIGH_FREQUENCY_ABSORPTION };
		bool set = false;
	};

private:
	struct Source {
		AudioStreamPlayer3D *player = nullptr;
		AudioOcclusion::Smoother smoother;
		double next_update_time = 0.0;
		double last_update_time = 0.0;
		bool has_result = false;
		// Diffraction: the ways round last found, while the sound is behind something, and when they were looked for.
		AudioDiffraction::Paths paths;
		bool blocked = false;
		double last_search_time = -1.0; // Below 0: not since the sound went behind something.
		Vector3 searched_listener;
		Vector3 searched_source;
		Vector3 bend; // See AudioDiffraction::get_bend(), smoothed.
	};

	struct Job {
		uint32_t source_index = 0;
		PhysicsDirectSpaceState3D *space = nullptr;
		Vector3 from;
		Vector3 to;
		int rays = 1;
		int max_hits = 4;
		// Its exclude set is the colliders of the two ends; a ray never adds to it.
		PS3DT::RayParameters params;
		ObjectID listener_id;
		bool search = false; // Look for ways round, if the rays find something in the way.
		float search_distance = 0.0f;
		// Results.
		AudioOcclusion::RayAccumulator accumulator;
		int hit_count = 0;
		int blocked_rays = 0;
		AudioDiffraction::Paths paths;
	};

	static AudioOcclusionTracer *singleton;

	LocalVector<Source> sources;
	LocalVector<Job> jobs;
	LocalVector<uint32_t> search_candidates; // Job indices, scratch.
	HashMap<ObjectID, Material> surfaces;
	Material layer_materials[32];
	Material default_material;
	uint32_t table_version = 0;
	double time = 0.0;
	uint32_t next_phase = 0;
	bool connected = false;

	static Material _make_material(const Ref<AcousticMaterial> &p_material);
	void _update_material_table();
	void _trace_job(uint32_t p_index);
	static void _trace_job_native(void *p_self, uint32_t p_index);
	static void _add_ancestor_colliders(const Node *p_node, HashSet<RID> &r_exclude);
	void _update();

public:
	static AudioOcclusionTracer *get_singleton() { return singleton; }
	static void create();
	static void destroy();

	void register_player(AudioStreamPlayer3D *p_player);
	void unregister_player(AudioStreamPlayer3D *p_player);

	// A collider's material, from an AcousticSurface3D child; a null material takes the override away.
	void set_surface_material(ObjectID p_collider_id, const Ref<AcousticMaterial> &p_material);

	// One ray (the one place a ray is walked, also for tests): the gains (middle and bass) and 1/cutoff^2 the colliders from
	// p_params.from to p_params.to cost, up to p_max_hits of them. p_params.from moves along the ray as it goes.
	void trace_ray(PhysicsDirectSpaceState3D *p_space, PS3DT::RayParameters &p_params, int p_max_hits, float &r_gain, float &r_low_gain, float &r_inverse_square, int &r_hits) const;
	// The material table as the tracer took it, for tests.
	void refresh_material_table() { _update_material_table(); }
	// For the reverb tracer, which uses the same materials: retakes the table when it has changed, and looks up the
	// material of a collider (an AcousticSurface3D child, else the table of its layers, else the default).
	void ensure_material_table() {
		if (table_version != AudioServer::get_singleton()->get_occlusion_materials_version()) {
			_update_material_table();
		}
	}
	Material get_material_for(ObjectID p_collider_id) const;

	AudioOcclusionTracer();
	~AudioOcclusionTracer();
};

#endif // PHYSICS_3D_DISABLED
