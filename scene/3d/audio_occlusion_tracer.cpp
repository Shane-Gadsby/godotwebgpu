/**************************************************************************/
/*  audio_occlusion_tracer.cpp                                            */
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

#include "audio_occlusion_tracer.h"

#ifndef PHYSICS_3D_DISABLED

#include "core/config/engine.h"
#include "core/config/project_settings.h"
#include "core/object/callable_mp.h"
#include "core/object/worker_thread_pool.h"
#include "core/os/os.h"
#include "scene/3d/audio_stream_player_3d.h"
#include "scene/3d/physics/collision_object_3d.h"
#include "scene/main/scene_tree.h"
#include "servers/audio/acoustic_material.h"
#include "servers/audio/audio_server.h"
#include "servers/physics_3d/physics_server_3d.h"

AudioOcclusionTracer *AudioOcclusionTracer::singleton = nullptr;

namespace {
// How far a ray moves past a hit before it looks for the next, in metres.
constexpr float RAY_ADVANCE = 0.01f;
// Diffraction: how often the ways round a sound are looked for while the listener or the sound moves, how often while
// both stand still (a door may move), how far one must move to count, and how many sounds are searched in one frame.
constexpr double SEARCH_INTERVAL = 0.1;
constexpr double SEARCH_STILL_INTERVAL = 0.5;
constexpr float SEARCH_MOVE_DISTANCE = 0.1f;
constexpr uint32_t MAX_SEARCHES_PER_FRAME = 4;
// The time constant the direction a sound comes round from moves with, in seconds, and the step it is rounded to.
constexpr float BEND_TIME = 0.12f;
constexpr float BEND_STEP = 1.0f / 128.0f;

// AudioDiffraction's scene: any collider that blocks sound at all stops a segment.
struct DiffractionScene {
	PhysicsDirectSpaceState3D *space = nullptr;
	PS3DT::RayParameters &params;

	bool cast(const Vector3 &p_from, const Vector3 &p_to, Vector3 &r_position, Vector3 &r_normal) {
		params.from = p_from;
		params.to = p_to;
		PS3DT::RayResult result;
		if (!space->intersect_ray(params, result)) {
			return false;
		}
		r_position = result.position;
		r_normal = result.normal;
		return true;
	}
};
#ifdef THREADS_ENABLED
// Fewer rays than this in a frame are not worth waking the pool for.
constexpr int MIN_RAYS_FOR_THREADS = 48;
// About what one search casts, for deciding whether a frame is worth the worker pool.
constexpr int MIN_SEARCH_RAYS = 32;
// The flat part of the native scaling curve (webgpu_tests/audio_rays), and above the web's default pool of 4.
constexpr int OCCLUSION_MAX_TRACE_THREADS = 8;
#endif
} // namespace

void AudioOcclusionTracer::create() {
	// The physics layers a ray can be blocked by. A collider on a layer outside it is transparent to sound.
	GLOBAL_DEF(PropertyInfo(Variant::INT, "audio/acoustics/collision_mask", PROPERTY_HINT_LAYERS_3D_PHYSICS), (int64_t)UINT32_MAX);
	GLOBAL_DEF(PropertyInfo(Variant::FLOAT, "audio/acoustics/diffraction_max_distance", PROPERTY_HINT_RANGE, "0,30,0.5,or_greater,suffix:m"), 8.0);
	if (!singleton) {
		memnew(AudioOcclusionTracer);
	}
}

void AudioOcclusionTracer::destroy() {
	if (singleton) {
		memdelete(singleton);
	}
}

AudioOcclusionTracer::AudioOcclusionTracer() {
	singleton = this;
}

AudioOcclusionTracer::~AudioOcclusionTracer() {
	if (SceneTree::get_singleton() && SceneTree::get_singleton()->is_connected(SNAME("physics_frame"), callable_mp(this, &AudioOcclusionTracer::_update))) {
		SceneTree::get_singleton()->disconnect(SNAME("physics_frame"), callable_mp(this, &AudioOcclusionTracer::_update));
	}
	singleton = nullptr;
}

void AudioOcclusionTracer::register_player(AudioStreamPlayer3D *p_player) {
	for (const Source &source : sources) {
		if (source.player == p_player) {
			return;
		}
	}
	Source source;
	source.player = p_player;
	sources.push_back(source);
	SceneTree *tree = SceneTree::get_singleton();
	// Asked of the tree, not remembered: the unit tests make a new SceneTree for every case.
	if (tree && !tree->is_connected(SNAME("physics_frame"), callable_mp(this, &AudioOcclusionTracer::_update))) {
		tree->connect(SNAME("physics_frame"), callable_mp(this, &AudioOcclusionTracer::_update));
	}
}

void AudioOcclusionTracer::unregister_player(AudioStreamPlayer3D *p_player) {
	for (uint32_t i = 0; i < sources.size(); i++) {
		if (sources[i].player == p_player) {
			sources.remove_at_unordered(i);
			return;
		}
	}
}

AudioOcclusionTracer::Material AudioOcclusionTracer::_make_material(const Ref<AcousticMaterial> &p_material) {
	Material material;
	if (p_material.is_valid()) {
		material.transmission = p_material->get_transmission();
		material.low_transmission = p_material->get_effective_low_transmission();
		material.inverse_square = AudioOcclusion::inverse_square_of_cutoff(p_material->get_cutoff_frequency());
		material.absorption[0] = p_material->get_absorption();
		material.absorption[1] = p_material->get_effective_mid_absorption();
		material.absorption[2] = p_material->get_high_frequency_absorption();
		material.set = true;
	}
	return material;
}

void AudioOcclusionTracer::set_surface_material(ObjectID p_collider_id, const Ref<AcousticMaterial> &p_material) {
	if (p_material.is_null()) {
		surfaces.erase(p_collider_id);
		return;
	}
	surfaces[p_collider_id] = _make_material(p_material);
}

void AudioOcclusionTracer::_update_material_table() {
	AudioServer *audio = AudioServer::get_singleton();
	table_version = audio->get_occlusion_materials_version();

	Material fallback;
	fallback.transmission = AcousticMaterial::DEFAULT_TRANSMISSION;
	fallback.low_transmission = AcousticMaterial::DEFAULT_TRANSMISSION;
	fallback.inverse_square = AudioOcclusion::inverse_square_of_cutoff(AcousticMaterial::DEFAULT_CUTOFF_FREQUENCY);
	fallback.set = true;
	default_material = _make_material(audio->get_occlusion_default_material());
	if (!default_material.set) {
		default_material = fallback;
	}
	for (int layer = 0; layer < 32; layer++) {
		layer_materials[layer] = _make_material(audio->get_occlusion_layer_material(layer + 1));
	}
}

AudioOcclusionTracer::Material AudioOcclusionTracer::get_material_for(ObjectID p_collider_id) const {
	const Material *override_material = surfaces.getptr(p_collider_id);
	if (override_material) {
		return *override_material;
	}
	const CollisionObject3D *collider = Object::cast_to<CollisionObject3D>(ObjectDB::get_instance(p_collider_id));
	if (collider) {
		// On several layers: the most blocking of the ones that have a material.
		const uint32_t layers = collider->get_collision_layer();
		const Material *best = nullptr;
		for (int layer = 0; layer < 32; layer++) {
			if ((layers & (1u << layer)) && layer_materials[layer].set) {
				if (!best || layer_materials[layer].transmission < best->transmission) {
					best = &layer_materials[layer];
				}
			}
		}
		if (best) {
			return *best;
		}
	}
	return default_material;
}

void AudioOcclusionTracer::trace_ray(PhysicsDirectSpaceState3D *p_space, PS3DT::RayParameters &p_params, int p_max_hits, float &r_gain, float &r_low_gain, float &r_inverse_square, int &r_hits) const {
	r_gain = 1.0f;
	r_low_gain = 1.0f;
	r_inverse_square = 0.0f;
	r_hits = 0;
	const Vector3 direction = (p_params.to - p_params.from).normalized();
	PS3DT::RayResult result;
	RID last_counted;
	int counted = 0;
	// The loop is bounded by what a ray can cross: each pass moves past a hit, and the exits of the volumes it entered
	// are not counted but do take a pass.
	for (int pass = 0; pass < p_max_hits * 2 && counted < p_max_hits; pass++) {
		if (!p_space->intersect_ray(p_params, result)) {
			break;
		}
		r_hits++;
		const bool leaving = result.normal.dot(direction) > 0.0f;
		if (!(leaving && result.rid == last_counted)) {
			const Material material = get_material_for(result.collider_id);
			r_gain *= material.transmission;
			r_low_gain *= material.low_transmission;
			r_inverse_square += material.inverse_square;
			last_counted = result.rid;
			counted++;
		}
		p_params.from = result.position + direction * RAY_ADVANCE;
		if ((p_params.to - p_params.from).dot(direction) <= 0.0f) {
			break;
		}
	}
}

void AudioOcclusionTracer::_trace_job_native(void *p_self, uint32_t p_index) {
	static_cast<AudioOcclusionTracer *>(p_self)->_trace_job(p_index);
}

void AudioOcclusionTracer::_trace_job(uint32_t p_index) {
	Job &job = jobs[p_index];
	job.accumulator = AudioOcclusion::RayAccumulator();
	job.hit_count = 0;
	job.blocked_rays = 0;

	Vector3 axis = job.to - job.from;
	const float distance = axis.length();
	if (distance < 0.05f) {
		job.accumulator.add_ray(1.0f, 0.0f);
		return;
	}
	axis /= distance;
	Vector3 u = axis.cross(Vector3(0, 1, 0));
	if (u.length_squared() < 1e-4f) {
		u = axis.cross(Vector3(1, 0, 0));
	}
	u.normalize();
	const Vector3 v = axis.cross(u);

	for (int ray = 0; ray < job.rays; ray++) {
		Vector3 target = job.to;
		if (ray > 0) {
			// The rays after the first circle the source, from straight across (and, with 4, straight up and down).
			const float angle = Math::TAU * (ray - 1) / (float)(job.rays - 1);
			target += (u * Math::cos(angle) + v * Math::sin(angle)) * AudioOcclusion::SOURCE_RADIUS;
		}
		job.params.from = job.from;
		job.params.to = target;
		float gain, low_gain, inverse_square;
		int hits = 0;
		trace_ray(job.space, job.params, job.max_hits, gain, low_gain, inverse_square, hits);
		job.accumulator.add_ray(gain, inverse_square, low_gain);
		job.hit_count += hits;
		job.blocked_rays += hits > 0 ? 1 : 0;
	}

	// Nothing is spent on a sound in plain sight.
	if (job.search && job.blocked_rays > 0) {
		DiffractionScene scene{ job.space, job.params };
		AudioDiffraction::find_paths(scene, job.from, job.to, job.search_distance, job.paths);
	}
}

void AudioOcclusionTracer::_add_ancestor_colliders(const Node *p_node, HashSet<RID> &r_exclude) {
	// The nearest body above the node: a camera in a character's capsule, a sound on a crate. Not every ancestor, or
	// a player placed under a level's static body would exclude the level.
	for (const Node *node = p_node; node; node = node->get_parent()) {
		const CollisionObject3D *body = Object::cast_to<CollisionObject3D>(node);
		if (body) {
			r_exclude.insert(body->get_rid());
			return;
		}
	}
}

void AudioOcclusionTracer::_update() {
	AudioServer *audio = AudioServer::get_singleton();
	if (!audio || !audio->is_occlusion_active() || sources.is_empty()) {
		return;
	}
	const uint64_t start_usec = OS::get_singleton()->get_ticks_usec();
	const double tick = 1.0 / MAX(1, Engine::get_singleton()->get_physics_ticks_per_second());
	time += tick;
	if (table_version != audio->get_occlusion_materials_version()) {
		_update_material_table();
	}
	const AudioOcclusion::QualitySettings quality = AudioOcclusion::get_quality_settings(audio->get_occlusion_quality());
	const double interval = 1.0 / quality.update_hz;
	const uint32_t mask = (uint32_t)(int64_t)GLOBAL_GET("audio/acoustics/collision_mask");
	const float search_distance = audio->is_diffraction_enabled() ? (float)GLOBAL_GET("audio/acoustics/diffraction_max_distance") : 0.0f;

	// The jobs are kept between frames, with their exclude sets' storage.
	uint32_t job_count = 0;
	for (uint32_t i = 0; i < sources.size(); i++) {
		Source &source = sources[i];
		AudioOcclusionQuery query;
		if (!source.player->get_occlusion_query(query)) {
			if (source.has_result) {
				// Not playing, out of range or opted out: the next time it is measured starts afresh.
				source.has_result = false;
				source.next_update_time = 0.0;
				source.smoother = AudioOcclusion::Smoother();
				source.paths = AudioDiffraction::Paths();
				source.blocked = false;
				source.last_search_time = -1.0;
				source.bend = Vector3();
				source.player->set_occlusion_result(1.0f, 0.0f);
			}
			continue;
		}
		if (time + 1e-9 < source.next_update_time) {
			continue;
		}
		PhysicsDirectSpaceState3D *space = PhysicsServer3D::get_singleton()->space_get_direct_state(query.space);
		if (!space) {
			continue;
		}
		// Sources are spread over the interval, so that their rays do not all land in the same frame.
		const double phase = (source.has_result ? 0.0 : (double)(next_phase++ % MAX((uint32_t)1, (uint32_t)Math::round(interval / tick))) * tick);
		source.next_update_time = time + interval + phase;

		if (job_count == jobs.size()) {
			jobs.push_back(Job());
		}
		Job &job = jobs[job_count++];
		job.source_index = i;
		job.space = space;
		job.from = query.listener_position;
		job.to = query.source_position;
		job.rays = quality.rays;
		job.max_hits = quality.max_hits;
		job.listener_id = query.listener_node->get_instance_id();
		job.search = false;
		job.search_distance = search_distance;
		job.params.collision_mask = mask;
		job.params.collide_with_bodies = true;
		job.params.collide_with_areas = false;
		job.params.hit_from_inside = false;
		job.params.exclude.clear();
		_add_ancestor_colliders(query.listener_node, job.params.exclude);
		_add_ancestor_colliders(query.source_node, job.params.exclude);
	}

	// Which of the sounds that were behind something get a search for the ways round this frame: the ones that have
	// waited longest.
	search_candidates.clear();
	if (search_distance > 0.0f) {
		for (uint32_t i = 0; i < job_count; i++) {
			const Source &source = sources[jobs[i].source_index];
			if (source.has_result && !source.blocked) {
				continue;
			}
			if (source.last_search_time >= 0.0) {
				const double since = time - source.last_search_time;
				const bool moved = jobs[i].from.distance_to(source.searched_listener) > SEARCH_MOVE_DISTANCE || jobs[i].to.distance_to(source.searched_source) > SEARCH_MOVE_DISTANCE;
				if (since + 1e-9 < (moved ? SEARCH_INTERVAL : SEARCH_STILL_INTERVAL)) {
					continue;
				}
			}
			search_candidates.push_back(i);
		}
		for (uint32_t n = 0; n < MIN(search_candidates.size(), MAX_SEARCHES_PER_FRAME); n++) {
			uint32_t oldest = n;
			for (uint32_t i = n + 1; i < search_candidates.size(); i++) {
				if (sources[jobs[search_candidates[i]].source_index].last_search_time < sources[jobs[search_candidates[oldest]].source_index].last_search_time) {
					oldest = i;
				}
			}
			SWAP(search_candidates[n], search_candidates[oldest]);
			jobs[search_candidates[n]].search = true;
		}
	}

	int searches = 0;
	int search_rays = 0;
	if (job_count > 0) {
		bool threaded = false;
#ifdef THREADS_ENABLED
		WorkerThreadPool *pool = WorkerThreadPool::get_singleton();
		const int threads = MIN(pool ? pool->get_thread_count() : 0, OCCLUSION_MAX_TRACE_THREADS);
		int total_rays = 0;
		for (uint32_t i = 0; i < job_count; i++) {
			// A search casts many times a sound's own rays.
			total_rays += jobs[i].rays + (jobs[i].search ? MIN_SEARCH_RAYS : 0);
		}
		// GodotPhysics3D loses hits under concurrent queries (webgpu_tests/audio_rays).
		if (threads > 1 && total_rays >= MIN_RAYS_FOR_THREADS && !jobs[0].space->is_class("GodotPhysicsDirectSpaceState3D")) {
			// High priority: a low-priority group task runs on a third of the pool, one thread on the web's default.
			const WorkerThreadPool::GroupID group = pool->add_native_group_task(&AudioOcclusionTracer::_trace_job_native, this, (int)job_count, MIN(threads, (int)job_count), true, "Audio occlusion");
			pool->wait_for_group_task_completion(group);
			threaded = true;
		}
#endif
		if (!threaded) {
			for (uint32_t i = 0; i < job_count; i++) {
				_trace_job(i);
			}
		}
	}

	for (uint32_t i = 0; i < job_count; i++) {
		Job &job = jobs[i];
		Source &source = sources[job.source_index];
		const double elapsed = source.has_result ? MAX(time - source.last_update_time, tick) : 0.0;
		source.last_update_time = time;
		source.has_result = true;
		float gain = job.accumulator.get_gain();
		float cutoff = job.accumulator.get_cutoff();
		float low_gain = job.accumulator.get_low_gain();
		const float share = job.accumulator.rays > 0 ? job.blocked_rays / (float)job.accumulator.rays : 0.0f;
		source.blocked = share > 0.0f;
		if (!source.blocked || search_distance <= 0.0f) {
			source.paths = AudioDiffraction::Paths();
			source.last_search_time = -1.0;
		} else if (job.search) {
			source.paths = job.paths;
			source.last_search_time = time;
			source.searched_listener = job.from;
			source.searched_source = job.to;
			search_rays += job.paths.rays;
			searches++;
		}
		const Vector3 bend = AudioDiffraction::get_bend(source.paths, share, gain, cutoff, job.to - job.from, low_gain);
		AudioDiffraction::combine(source.paths, share, gain, cutoff, gain, cutoff, low_gain);
		source.smoother.update(gain, cutoff, (float)elapsed, low_gain);
		// The direction moves over time too, so that a way round that appears or vanishes does not jump the sound.
		source.bend = elapsed > 0.0 ? source.bend.lerp(bend, 1.0f - Math::exp(-(float)elapsed / BEND_TIME)) : bend;
		source.player->set_occlusion_result(source.smoother.get_gain(), source.smoother.get_cutoff(), source.smoother.get_low_gain(), source.bend.snappedf(BEND_STEP), job.listener_id);
	}

	int rays = search_rays;
	for (uint32_t i = 0; i < job_count; i++) {
		rays += jobs[i].rays;
	}
	audio->set_occlusion_stats((int)job_count, rays, OS::get_singleton()->get_ticks_usec() - start_usec, searches);
}

#endif // PHYSICS_3D_DISABLED
