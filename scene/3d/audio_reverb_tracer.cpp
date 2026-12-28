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
#ifdef THREADS_ENABLED
// More threads than this do not help (webgpu_tests/audio_rays).
constexpr int REVERB_MAX_TRACE_THREADS = 8;
#endif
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
	if (SceneTree::get_singleton() && SceneTree::get_singleton()->is_connected(SNAME("physics_frame"), callable_mp(this, &AudioReverbTracer::_update))) {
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
	// Asked of the tree, not remembered: the unit tests make a new SceneTree for every case.
	if (tree && !tree->is_connected(SNAME("physics_frame"), callable_mp(this, &AudioReverbTracer::_update))) {
		tree->connect(SNAME("physics_frame"), callable_mp(this, &AudioReverbTracer::_update));
	}
}

void AudioReverbTracer::unregister_player(AudioStreamPlayer3D *p_player) {
	const int64_t at = players.find(p_player);
	if (at >= 0) {
		// In order: the first sound of a zone is its anchor, and keeps being it while it plays.
		players.remove_at(at);
		probes.erase(p_player);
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
	for (int b = 0; b < AudioReverb::BANDS; b++) {
		r_hit.absorption[b] = material.absorption[b];
	}
	return true;
}

bool AudioReverbTracer::PhysicsScene::visible(const Vector3 &p_from, const Vector3 &p_to) {
	params.from = p_from;
	params.to = p_to;
	PS3DT::RayResult result;
	return !space->intersect_ray(params, result);
}

RID AudioReverbTracer::_find_body(const Node *p_node) {
	for (const Node *node = p_node; node; node = node->get_parent()) {
		const CollisionObject3D *body = Object::cast_to<CollisionObject3D>(node);
		if (body) {
			return body->get_rid();
		}
	}
	return RID();
}

void AudioReverbTracer::_setup_scene(PhysicsScene &r_scene, PhysicsDirectSpaceState3D *p_space, const Target &p_target) {
	r_scene.space = p_space;
	r_scene.materials = AudioOcclusionTracer::get_singleton();
	r_scene.params.collision_mask = (uint32_t)(int64_t)GLOBAL_GET("audio/acoustics/collision_mask");
	r_scene.params.collide_with_bodies = true;
	r_scene.params.collide_with_areas = false;
	r_scene.params.hit_from_inside = false;
	r_scene.params.exclude.clear();
	// What the centre of the trace stands in or is part of (the listener's capsule, the character carrying the sound)
	// does not close the room round it.
	if (p_target.body.is_valid()) {
		r_scene.params.exclude.insert(p_target.body);
	}
}

void AudioReverbTracer::_abandon() {
	phase = PHASE_IDLE;
	pending_impulse.unref();
	assignments.clear();
	targets.clear();
}

void AudioReverbTracer::_reset_summaries() {
	for (Zone &zone : zones) {
		zone.has_summary = false;
	}
}

void AudioReverbTracer::_exclude(PhysicsScene &p_scene, RID p_body) {
	p_scene.params.exclude.clear();
	if (p_body.is_valid()) {
		p_scene.params.exclude.insert(p_body);
	}
	if (listener_body.is_valid()) {
		p_scene.params.exclude.insert(listener_body);
	}
}

bool AudioReverbTracer::_ensure_listener_probe(PhysicsScene &p_scene, const Vector3 &p_listener) {
	if (listener_probe.valid && listener_probe_position.distance_to(p_listener) < AudioReverb::PROBE_MOVE_DISTANCE) {
		return true;
	}
	if (assign_rays + AudioReverb::LISTENER_PROBE_DIRECTIONS > AudioReverb::PROBE_RAYS_PER_UPDATE) {
		return listener_probe.valid;
	}
	_exclude(p_scene, RID());
	listener_probe = AudioReverb::probe_room(p_scene, p_listener, AudioReverb::LISTENER_PROBE_DIRECTIONS);
	listener_probe_position = p_listener;
	assign_rays += AudioReverb::LISTENER_PROBE_DIRECTIONS;
	// The sounds' views were of the listener's room as it was.
	for (KeyValue<AudioStreamPlayer3D *, ProbeEntry> &entry : probes) {
		entry.value.has_view = false;
	}
	return true;
}

bool AudioReverbTracer::_get_shared_view(PhysicsScene &p_scene, AudioStreamPlayer3D *p_player, const Vector3 &p_position, RID p_body, const Vector3 &p_listener, float &r_view) {
	ProbeEntry *entry = probes.getptr(p_player);
	const bool kept = entry && entry->has_view;
	if (kept && entry->view_position.distance_to(p_position) < AudioReverb::PROBE_MOVE_DISTANCE) {
		r_view = entry->view;
		return true;
	}
	if (!_ensure_listener_probe(p_scene, p_listener) || assign_rays + (int)listener_probe.points.size() > AudioReverb::PROBE_RAYS_PER_UPDATE) {
		// Over this update's rays: the verdict it had, or none (the listener's room). The next update gets to it.
		if (kept) {
			r_view = entry->view;
			return true;
		}
		return false;
	}
	_exclude(p_scene, p_body);
	r_view = AudioReverb::get_shared_view(p_scene, listener_probe, p_position);
	assign_rays += (int)listener_probe.points.size();
	if (!entry) {
		entry = &probes.insert(p_player, ProbeEntry())->value;
	}
	entry->has_view = true;
	entry->view = r_view;
	entry->view_position = p_position;
	return true;
}

bool AudioReverbTracer::_get_signature(PhysicsScene &p_scene, AudioStreamPlayer3D *p_player, const Vector3 &p_position, RID p_body, AudioReverb::RoomProbe &r_probe) {
	ProbeEntry *entry = probes.getptr(p_player);
	const bool kept = entry && entry->signature.valid;
	if (kept && entry->signature_position.distance_to(p_position) < AudioReverb::PROBE_MOVE_DISTANCE) {
		r_probe = entry->signature;
		return true;
	}
	if (assign_rays + AudioReverb::PROBE_DIRECTIONS > AudioReverb::PROBE_RAYS_PER_UPDATE) {
		if (kept) {
			r_probe = entry->signature;
			return true;
		}
		return false;
	}
	_exclude(p_scene, p_body);
	r_probe = AudioReverb::probe_room(p_scene, p_position, AudioReverb::PROBE_DIRECTIONS);
	r_probe.points.clear(); // Only the size and the absorption are wanted.
	assign_rays += AudioReverb::PROBE_DIRECTIONS;
	if (!entry) {
		entry = &probes.insert(p_player, ProbeEntry())->value;
	}
	entry->signature = r_probe;
	entry->signature_position = p_position;
	return true;
}

void AudioReverbTracer::_assign_zones(const AudioOcclusionQuery &p_query, PhysicsDirectSpaceState3D *p_space) {
	assignments.clear();
	targets.clear();
	assign_rays = 0;
	Target listener_target;
	listener_target.zone = 0;
	listener_target.position = p_query.listener_position;
	listener_target.body = _find_body(p_query.listener_node);
	listener_body = listener_target.body;
	targets.push_back(listener_target);
	zones[0].used = true;
	zones[0].anchor = p_query.listener_position;
	zones[0].folded = false;

	struct Blocked {
		AudioStreamPlayer3D *player = nullptr;
		Vector3 position;
		RID body;
		int cluster = 0;
		// Seen through a door: the share of its room's tail that reaches the listener; 1 behind a wall.
		float aperture = 1.0f;
	};
	struct Cluster {
		AudioStreamPlayer3D *anchor_player = nullptr;
		Vector3 anchor;
		RID body;
		int slot = -1;
		float loudness = 0.0f;
		// The cluster whose zone this one uses: itself when it has one, another's when there are more rooms than zones, -1
		// for the listener's room.
		int share = 0;
	};
	LocalVector<Blocked> blocked;
	LocalVector<Cluster> clusters;

	PhysicsScene scene;
	_setup_scene(scene, p_space, Target());
	const int extra_zones = AudioServer::get_singleton()->is_reverb_per_room() ? CLAMP(quality.extra_zones, 0, AudioReverb::MAX_ZONES - 1) : 0;
	// A ray between two points that ignores the bodies the two sounds (or the listener) are part of.
	auto clear_between = [&](const Vector3 &p_from, RID p_from_body, const Vector3 &p_to, RID p_to_body) {
		scene.params.exclude.clear();
		if (p_from_body.is_valid()) {
			scene.params.exclude.insert(p_from_body);
		}
		if (p_to_body.is_valid()) {
			scene.params.exclude.insert(p_to_body);
		}
		return scene.visible(p_from, p_to);
	};

	for (AudioStreamPlayer3D *player : players) {
		Vector3 position;
		if (extra_zones == 0 || !player->get_reverb_source_position(position)) {
			// Not sending (or no extra zones): back in the listener's room, which is where a sound starts.
			if (player->get_reverb_zone() != 0) {
				assignments.push_back({ player, 0, 1.0f });
			}
			continue;
		}
		if (position.distance_to(p_query.listener_position) < AudioReverb::ZONE_NEAR_DISTANCE) {
			assignments.push_back({ player, 0, 1.0f });
			continue;
		}
		Blocked entry;
		entry.player = player;
		entry.position = position;
		entry.body = _find_body(player);
		if (clear_between(position, entry.body, p_query.listener_position, listener_body)) {
			// It can see the listener: in the listener's room, unless the listener can barely see the room round it (a
			// sound in the hall seen through the door).
			float view = 1.0f;
			if (!_get_shared_view(scene, player, position, entry.body, p_query.listener_position, view) || !AudioReverb::is_other_room(view)) {
				assignments.push_back({ player, 0, 1.0f });
				continue;
			}
			entry.aperture = AudioReverb::get_aperture_gain(view);
		}
		blocked.push_back(entry);
	}

	// The sounds in other rooms share a group with the ones near them that they can see.
	for (Blocked &entry : blocked) {
		int found = -1;
		for (uint32_t c = 0; c < clusters.size(); c++) {
			if (clusters[c].anchor.distance_to(entry.position) < AudioReverb::ZONE_JOIN_DISTANCE && clear_between(clusters[c].anchor, clusters[c].body, entry.position, entry.body)) {
				found = (int)c;
				break;
			}
		}
		if (found < 0) {
			if ((int)clusters.size() < AudioReverb::MAX_ZONE_GROUPS) {
				Cluster cluster;
				cluster.anchor_player = entry.player;
				cluster.anchor = entry.position;
				cluster.body = entry.body;
				clusters.push_back(cluster);
				found = (int)clusters.size() - 1;
			} else {
				// Past the groups an update weighs: the nearest one's.
				float best = Math::INF;
				for (uint32_t c = 0; c < clusters.size(); c++) {
					const float distance = clusters[c].anchor.distance_to(entry.position);
					if (distance < best) {
						best = distance;
						found = (int)c;
					}
				}
			}
		}
		entry.cluster = found;
		const float loudness = entry.player->get_reverb_loudness();
		clusters[found].loudness += loudness * loudness;
	}

	// More rooms than zones (design 3.9): the loudest get zones, and each of the others shares the zone, or the listener's
	// room, whose probe sounds most like its own room.
	for (uint32_t c = 0; c < clusters.size(); c++) {
		clusters[c].share = (int)c;
	}
	if ((int)clusters.size() > extra_zones) {
		LocalVector<AudioReverb::ZoneGroup> groups;
		groups.resize(clusters.size());
		for (uint32_t c = 0; c < clusters.size(); c++) {
			groups[c].loudness = clusters[c].loudness;
			for (int z = 1; z < AudioReverb::MAX_ZONES; z++) {
				if (zones[z].used && zones[z].anchor.distance_to(clusters[c].anchor) < AudioReverb::ZONE_JOIN_DISTANCE) {
					groups[c].held = true;
				}
			}
			AudioReverb::RoomProbe probe;
			if (_get_signature(scene, clusters[c].anchor_player, clusters[c].anchor, clusters[c].body, probe)) {
				groups[c].probe = probe;
			}
		}
		// The listener's own room, from the listener probe (kept while the listener stays put).
		AudioReverb::RoomProbe listener_room;
		if (_ensure_listener_probe(scene, p_query.listener_position)) {
			listener_room = listener_probe;
		}
		LocalVector<int> share;
		share.resize(clusters.size());
		AudioReverb::share_zones(groups.ptr(), (int)groups.size(), extra_zones, listener_room, share.ptr());
		for (uint32_t c = 0; c < clusters.size(); c++) {
			clusters[c].share = share[c];
		}
	}

	// A room keeps its zone from one update to the next (its impulse response and the sends in it), so a cluster takes the
	// zone whose anchor is nearest to it, within the joining distance, and a new one a free zone.
	bool taken[AudioReverb::MAX_ZONES] = {};
	taken[0] = true;
	for (uint32_t c = 0; c < clusters.size(); c++) {
		Cluster &cluster = clusters[c];
		if (cluster.share != (int)c) {
			continue;
		}
		float best = AudioReverb::ZONE_JOIN_DISTANCE;
		for (int z = 1; z < AudioReverb::MAX_ZONES; z++) {
			if (!taken[z] && zones[z].used) {
				const float distance = zones[z].anchor.distance_to(cluster.anchor);
				if (distance < best) {
					best = distance;
					cluster.slot = z;
				}
			}
		}
		if (cluster.slot > 0) {
			taken[cluster.slot] = true;
		}
	}
	for (uint32_t c = 0; c < clusters.size(); c++) {
		Cluster &cluster = clusters[c];
		if (cluster.share != (int)c || cluster.slot > 0) {
			continue;
		}
		// A free zone, preferring one that is not in use; its old impulse response was another room's.
		for (int pass = 0; pass < 2 && cluster.slot < 0; pass++) {
			for (int z = 1; z < AudioReverb::MAX_ZONES; z++) {
				if (!taken[z] && (pass == 1 || !zones[z].used)) {
					cluster.slot = z;
					break;
				}
			}
		}
		ERR_CONTINUE(cluster.slot < 1);
		taken[cluster.slot] = true;
		zones[cluster.slot].has_summary = false;
	}
	for (int z = 1; z < AudioReverb::MAX_ZONES; z++) {
		zones[z].used = false;
		zones[z].folded = false;
	}
	for (const Cluster &cluster : clusters) {
		if (cluster.slot < 1) {
			continue;
		}
		Zone &zone = zones[cluster.slot];
		zone.used = true;
		zone.anchor = cluster.anchor;
		Target target;
		target.zone = cluster.slot;
		target.position = cluster.anchor;
		target.body = cluster.body;
		targets.push_back(target);
	}
	for (const Blocked &entry : blocked) {
		const int owner = clusters[entry.cluster].share;
		const int slot = owner >= 0 ? clusters[owner].slot : 0;
		// A sound that shares the listener's room goes there whole, as a sound in that room would.
		assignments.push_back({ entry.player, slot > 0 ? slot : 0, slot > 0 ? entry.aperture : 1.0f });
	}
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
	space = query.space;
	const uint64_t assign_start = OS::get_singleton()->get_ticks_usec();
	_assign_zones(query, space_state);
	assign_usec = OS::get_singleton()->get_ticks_usec() - assign_start;
	update_zones = (int)targets.size();
	target_index = 0;
	_begin_target();
}

void AudioReverbTracer::_begin_target() {
	PhysicsDirectSpaceState3D *space_state = PhysicsServer3D::get_singleton()->space_get_direct_state(space);
	if (!space_state) {
		_abandon();
		return;
	}
	const Target &target = targets[target_index];
	path_settings.listener = target.position;
	path_settings.bounces = quality.bounces;
	path_settings.max_seconds = quality.max_seconds;
	path_settings.late_from = quality.bounces / 2;

	int threads = 1;
#ifdef THREADS_ENABLED
	WorkerThreadPool *pool = WorkerThreadPool::get_singleton();
	// GodotPhysics3D loses hits under concurrent queries (webgpu_tests/audio_rays).
	if (pool && !space_state->is_class("GodotPhysicsDirectSpaceState3D")) {
		threads = CLAMP(pool->get_thread_count(), 1, REVERB_MAX_TRACE_THREADS);
	}
#endif
	jobs.resize(threads);
	for (uint32_t i = 0; i < jobs.size(); i++) {
		_setup_scene(jobs[i].scene, space_state, target);
		jobs[i].accumulator.init(quality.max_seconds);
	}
	next_path = 0;
	phase = PHASE_TRACE;
}

void AudioReverbTracer::_next_target() {
	target_index++;
	if (target_index < (int)targets.size()) {
		_begin_target();
	} else {
		_finish_all();
	}
}

void AudioReverbTracer::_finish_all() {
	// Every zone has its impulse response: the sounds move to their zones (a zone that sounds like the listener's room is
	// the listener's room).
	for (const Assignment &assignment : assignments) {
		if (players.find(assignment.player) < 0) {
			continue;
		}
		const int zone = zones[assignment.zone].folded ? 0 : assignment.zone;
		assignment.player->set_reverb_zone_from_tracer(zone, assignment.aperture);
	}
	assignments.clear();
	phase = PHASE_IDLE;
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
		update_rays += merged.rays;
		const int zone_index = targets[target_index].zone;
		Zone &zone = zones[zone_index];
		const AudioReverb::Summary summary = AudioReverb::summarize(merged);
		if (zone_index > 0) {
			zone.folded = zones[0].has_summary && summary.is_similar_to(zones[0].summary, AudioReverb::ZONE_FOLD_DB, AudioReverb::ZONE_FOLD_RATE, AudioReverb::ZONE_FOLD_FIRST_WINDOW);
			if (zone.folded) {
				// The same room as far as the ear can tell: no impulse response of its own, and a new one if it stops being so.
				zone.has_summary = false;
				_next_target();
				return;
			}
		}
		if (zone.has_summary && summary.is_similar_to(zone.summary)) {
			// The room sounds as it did: nothing to hand over.
			_next_target();
			return;
		}
		synthesizer.begin(merged, (int)AudioServer::get_singleton()->get_mix_rate(), quality.max_seconds, (uint32_t)zone_index, impulse);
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
	const int zone_index = targets[target_index].zone;
	zones[zone_index].summary = impulse.summary;
	zones[zone_index].has_summary = true;
	AudioServer *audio = AudioServer::get_singleton();
	audio->set_reverb_impulse(pending_impulse, zone_index);
	pending_impulse.unref();
	update_produced = true;
	_next_target();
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
		_reset_summaries();
		return;
	}
	const uint64_t start_usec = OS::get_singleton()->get_ticks_usec();
	const double tick = 1.0 / MAX(1, Engine::get_singleton()->get_physics_ticks_per_second());
	time += tick;

	if (phase != PHASE_IDLE && last_quality != (int)audio->get_reverb_quality()) {
		// A different quality: what was begun is no longer what is asked for, and the one in use is not either.
		_abandon();
		_reset_summaries();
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
		if (assign_rays > 0) {
			// The probes were this frame's rays: the trace starts in the next.
			update_usec += OS::get_singleton()->get_ticks_usec() - start_usec;
			return;
		}
	}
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
	if (phase == PHASE_IDLE) {
		audio->set_reverb_stats(quality.paths, update_rays, update_usec, impulse.length_seconds, update_produced, update_zones, assign_usec, assign_rays);
	}
}

#endif // PHYSICS_3D_DISABLED
