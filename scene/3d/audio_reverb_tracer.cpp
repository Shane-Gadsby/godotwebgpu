/**************************************************************************/
/*  audio_reverb_tracer.cpp                                               */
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

#include "audio_reverb_tracer.h"

#ifndef PHYSICS_3D_DISABLED

#include "core/config/engine.h"
#include "core/config/project_settings.h"
#include "core/object/callable_mp.h"
#include "core/object/worker_thread_pool.h"
#include "core/os/os.h"
#include "scene/3d/audio_occlusion_tracer.h"
#include "scene/3d/audio_stream_player_3d.h"
#include "scene/3d/physics/collision_object_3d.h"
#include "scene/main/scene_tree.h"
#include "servers/audio/audio_server.h"
#include "servers/physics_3d/physics_server_3d.h"

AudioReverbTracer *AudioReverbTracer::singleton = nullptr;

namespace {
// Rays a frame, for one thread. A path is up to two rays a bounce (the bounce, and the look at the listener).
constexpr int RAYS_PER_FRAME = 320;
// More threads than this do not help (webgpu_tests/audio_rays).
constexpr int MAX_TRACE_THREADS = 8;
// What the synthesis and the spectra may take in a frame: samples of impulse response, and partitions of it.
constexpr int SYNTH_FRAMES_PER_UPDATE = 16384;
constexpr int PREPARE_PARTITIONS_PER_UPDATE = 24;
} // namespace

void AudioReverbTracer::create() {
	if (!singleton) {
		memnew(AudioReverbTracer);
	}
}

void AudioReverbTracer::destroy() {
	if (singleton) {
		memdelete(singleton);
	}
}

AudioReverbTracer::AudioReverbTracer() {
	singleton = this;
}

AudioReverbTracer::~AudioReverbTracer() {
	if (connected && SceneTree::get_singleton()) {
		SceneTree::get_singleton()->disconnect(SNAME("physics_frame"), callable_mp(this, &AudioReverbTracer::_update));
	}
	singleton = nullptr;
}

void AudioReverbTracer::register_player(AudioStreamPlayer3D *p_player) {
	if (players.find(p_player) >= 0) {
		return;
	}
	players.push_back(p_player);
	SceneTree *tree = SceneTree::get_singleton();
	if (!connected && tree) {
		tree->connect(SNAME("physics_frame"), callable_mp(this, &AudioReverbTracer::_update));
		connected = true;
	}
}

void AudioReverbTracer::unregister_player(AudioStreamPlayer3D *p_player) {
	const int64_t at = players.find(p_player);
	if (at >= 0) {
		players.remove_at_unordered(at);
	}
}

bool AudioReverbTracer::PhysicsScene::cast(const Vector3 &p_from, const Vector3 &p_direction, float p_max_distance, AudioReverb::Hit &r_hit) {
	params.from = p_from;
	params.to = p_from + p_direction * p_max_distance;
	PS3DT::RayResult result;
	if (!space->intersect_ray(params, result)) {
		return false;
	}
	r_hit.position = result.position;
	r_hit.normal = result.normal;
	const AudioOcclusionTracer::Material material = materials->get_material_for(result.collider_id);
	r_hit.absorption[0] = material.absorption[0];
	r_hit.absorption[1] = material.absorption[1];
	return true;
}

bool AudioReverbTracer::PhysicsScene::visible(const Vector3 &p_from, const Vector3 &p_to) {
	params.from = p_from;
	params.to = p_to;
	PS3DT::RayResult result;
	return !space->intersect_ray(params, result);
}

void AudioReverbTracer::_setup_scene(PhysicsScene &r_scene, const AudioOcclusionQuery &p_query, PhysicsDirectSpaceState3D *p_space) {
	r_scene.space = p_space;
	r_scene.materials = AudioOcclusionTracer::get_singleton();
	r_scene.params.collision_mask = (uint32_t)(int64_t)GLOBAL_GET("audio/acoustics/collision_mask");
	r_scene.params.collide_with_bodies = true;
	r_scene.params.collide_with_areas = false;
	r_scene.params.hit_from_inside = false;
	r_scene.params.exclude.clear();
	// What the listener stands in does not close the room round it.
	for (const Node *node = p_query.listener_node; node; node = node->get_parent()) {
		const CollisionObject3D *body = Object::cast_to<CollisionObject3D>(node);
		if (body) {
			r_scene.params.exclude.insert(body->get_rid());
			break;
		}
	}
}

void AudioReverbTracer::_abandon() {
	phase = PHASE_IDLE;
	pending_impulse.unref();
}

void AudioReverbTracer::_start_update() {
	AudioServer *audio = AudioServer::get_singleton();
	AudioOcclusionQuery query;
	bool found = false;
	for (AudioStreamPlayer3D *player : players) {
		if (player->get_reverb_query(query)) {
			found = true;
			break;
		}
	}
	AudioOcclusionTracer *materials = AudioOcclusionTracer::get_singleton();
	if (!found || !materials) {
		return;
	}
	PhysicsDirectSpaceState3D *space_state = PhysicsServer3D::get_singleton()->space_get_direct_state(query.space);
	if (!space_state) {
		return;
	}
	materials->ensure_material_table();

	update_usec = 0;
	update_rays = 0;
	update_produced = false;
	quality = AudioReverb::get_quality_settings(audio->get_reverb_quality());
	last_quality = (int)audio->get_reverb_quality();
	path_settings.listener = query.listener_position;
	path_settings.bounces = quality.bounces;
	path_settings.max_seconds = quality.max_seconds;
	path_settings.late_from = quality.bounces / 2;
	space = query.space;

	int threads = 1;
#ifdef THREADS_ENABLED
	WorkerThreadPool *pool = WorkerThreadPool::get_singleton();
	// GodotPhysics3D loses hits under concurrent queries (webgpu_tests/audio_rays).
	if (pool && !space_state->is_class("GodotPhysicsDirectSpaceState3D")) {
		threads = CLAMP(pool->get_thread_count(), 1, MAX_TRACE_THREADS);
	}
#endif
	jobs.resize(threads);
	for (uint32_t i = 0; i < jobs.size(); i++) {
		_setup_scene(jobs[i].scene, query, space_state);
		jobs[i].accumulator.init(quality.max_seconds);
	}
	next_path = 0;
	phase = PHASE_TRACE;
}

void AudioReverbTracer::_trace_job_native(void *p_self, uint32_t p_index) {
	static_cast<AudioReverbTracer *>(p_self)->_trace_job(p_index);
}

void AudioReverbTracer::_trace_job(uint32_t p_index) {
	Job &job = jobs[p_index];
	for (int i = 0; i < job.path_count; i++) {
		AudioReverb::trace_path(job.scene, path_settings, job.first_path + i, quality.paths, job.accumulator);
	}
}

void AudioReverbTracer::_trace_step() {
	// The physics space can go (the scene is freed): look again rather than use a stale pointer.
	PhysicsDirectSpaceState3D *space_state = PhysicsServer3D::get_singleton()->space_get_direct_state(space);
	if (!space_state) {
		_abandon();
		return;
	}
	const int rays_per_path = 2 * quality.bounces;
	const int paths_per_job = MAX(1, RAYS_PER_FRAME / rays_per_path);
	int assigned = 0;
	for (uint32_t i = 0; i < jobs.size(); i++) {
		Job &job = jobs[i];
		job.scene.space = space_state;
		job.first_path = next_path + assigned;
		job.path_count = CLAMP(quality.paths - job.first_path, 0, paths_per_job);
		assigned += job.path_count;
	}
	if (assigned > 0) {
		bool threaded = false;
#ifdef THREADS_ENABLED
		WorkerThreadPool *pool = WorkerThreadPool::get_singleton();
		if (jobs.size() > 1 && pool && assigned >= 4) {
			// High priority: a low-priority group task runs on a third of the pool, one thread on the web's default.
			const WorkerThreadPool::GroupID group = pool->add_native_group_task(&AudioReverbTracer::_trace_job_native, this, (int)jobs.size(), (int)jobs.size(), true, "Audio reverb");
			pool->wait_for_group_task_completion(group);
			threaded = true;
		}
#endif
		if (!threaded) {
			for (uint32_t i = 0; i < jobs.size(); i++) {
				_trace_job(i);
			}
		}
	}
	next_path += assigned;
	if (next_path >= quality.paths) {
		merged.init(quality.max_seconds);
		for (Job &job : jobs) {
			merged.add(job.accumulator);
		}
		update_rays = merged.rays;
		AudioReverb::Summary summary = AudioReverb::summarize(merged);
		if (has_last_summary && summary.is_similar_to(last_summary)) {
			// The room sounds as it did: nothing to hand over.
			update_produced = false;
			phase = PHASE_IDLE;
			return;
		}
		synthesizer.begin(merged, (int)AudioServer::get_singleton()->get_mix_rate(), quality.max_seconds, 0, impulse);
		phase = PHASE_SYNTHESIZE;
	}
}

void AudioReverbTracer::_synthesize_step() {
	if (!synthesizer.step(SYNTH_FRAMES_PER_UPDATE)) {
		return;
	}
	if (impulse.left.is_empty()) {
		// Nothing comes back (open ground): a silent impulse response, so that what was ringing fades out.
		impulse.left.resize(AudioReverb::BLOCK_FRAMES);
		impulse.right.resize(AudioReverb::BLOCK_FRAMES);
		for (int i = 0; i < AudioReverb::BLOCK_FRAMES; i++) {
			impulse.left[i] = 0.0f;
			impulse.right[i] = 0.0f;
		}
	}
	pending_impulse.instantiate();
	pending_impulse->set_samples((int)AudioServer::get_singleton()->get_mix_rate(), impulse.left.ptr(), impulse.right.ptr(), (int)impulse.left.size());
	prepare_partition = 0;
	phase = PHASE_PREPARE;
}

void AudioReverbTracer::_prepare_step() {
	// The spectra are only taken here when the mixer will convolve (Stream playback); the web's driver does not need them.
	if (AudioServer::get_singleton()->is_reverb_native_needed() && !pending_impulse->prepare_step(PREPARE_PARTITIONS_PER_UPDATE)) {
		return;
	}
	_finish_update();
}

void AudioReverbTracer::_finish_update() {
	last_summary = impulse.summary;
	has_last_summary = true;
	AudioServer *audio = AudioServer::get_singleton();
	audio->set_reverb_impulse(pending_impulse);
	pending_impulse.unref();
	update_produced = true;
	phase = PHASE_IDLE;
}

void AudioReverbTracer::_update() {
	AudioServer *audio = AudioServer::get_singleton();
	if (!audio) {
		return;
	}
	if (!audio->is_reverb_active()) {
		if (phase != PHASE_IDLE) {
			_abandon();
		}
		has_last_summary = false;
		return;
	}
	const uint64_t start_usec = OS::get_singleton()->get_ticks_usec();
	const double tick = 1.0 / MAX(1, Engine::get_singleton()->get_physics_ticks_per_second());
	time += tick;

	if (phase != PHASE_IDLE && last_quality != (int)audio->get_reverb_quality()) {
		// A different quality: what was begun is no longer what is asked for, and the one in use is not either.
		_abandon();
		has_last_summary = false;
	}
	if (phase == PHASE_IDLE) {
		if (time + 1e-9 < next_update_time) {
			return;
		}
		const AudioReverb::QualitySettings settings = AudioReverb::get_quality_settings(audio->get_reverb_quality());
		next_update_time = time + 1.0 / settings.update_hz;
		_start_update();
		if (phase == PHASE_IDLE) {
			return;
		}
	}
	const bool was_busy = true;
	switch (phase) {
		case PHASE_TRACE: {
			_trace_step();
		} break;
		case PHASE_SYNTHESIZE: {
			_synthesize_step();
		} break;
		case PHASE_PREPARE: {
			_prepare_step();
		} break;
		case PHASE_IDLE: {
		} break;
	}
	update_usec += OS::get_singleton()->get_ticks_usec() - start_usec;
	if (was_busy && phase == PHASE_IDLE) {
		audio->set_reverb_stats(quality.paths, update_rays, update_usec, impulse.length_seconds, update_produced);
	}
}

#endif // PHYSICS_3D_DISABLED
