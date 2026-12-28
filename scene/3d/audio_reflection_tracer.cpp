/**************************************************************************/
/*  audio_reflection_tracer.cpp                                           */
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

#include "audio_reflection_tracer.h"

#ifndef PHYSICS_3D_DISABLED

#include "core/config/engine.h"
#include "core/config/project_settings.h"
#include "core/object/callable_mp.h"
#include "core/os/os.h"
#include "scene/3d/audio_occlusion_tracer.h"
#include "scene/3d/audio_stream_player_3d.h"
#include "scene/3d/physics/collision_object_3d.h"
#include "scene/main/scene_tree.h"
#include "servers/audio/audio_server.h"
#include "servers/physics_3d/physics_server_3d.h"

AudioReflectionTracer *AudioReflectionTracer::singleton = nullptr;

void AudioReflectionTracer::create() {
	if (singleton) {
		return;
	}
	GLOBAL_DEF(PropertyInfo(Variant::INT, "audio/acoustics/early_reflections_max_sounds", PROPERTY_HINT_RANGE, "1,64,1,or_greater"), 16);
	GLOBAL_DEF("audio/acoustics/early_reflections_max_sounds.web", 8);
	memnew(AudioReflectionTracer);
}

void AudioReflectionTracer::destroy() {
	if (singleton) {
		memdelete(singleton);
	}
}

AudioReflectionTracer::AudioReflectionTracer() {
	singleton = this;
}

AudioReflectionTracer::~AudioReflectionTracer() {
	if (SceneTree::get_singleton() && SceneTree::get_singleton()->is_connected(SNAME("physics_frame"), callable_mp(this, &AudioReflectionTracer::_update))) {
		SceneTree::get_singleton()->disconnect(SNAME("physics_frame"), callable_mp(this, &AudioReflectionTracer::_update));
	}
	singleton = nullptr;
}

void AudioReflectionTracer::register_player(AudioStreamPlayer3D *p_player) {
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
	if (tree && !tree->is_connected(SNAME("physics_frame"), callable_mp(this, &AudioReflectionTracer::_update))) {
		tree->connect(SNAME("physics_frame"), callable_mp(this, &AudioReflectionTracer::_update));
	}
}

void AudioReflectionTracer::unregister_player(AudioStreamPlayer3D *p_player) {
	for (uint32_t i = 0; i < sources.size(); i++) {
		if (sources[i].player == p_player) {
			sources.remove_at_unordered(i);
			return;
		}
	}
}

bool AudioReflectionTracer::PhysicsScene::cast(const Vector3 &p_from, const Vector3 &p_direction, float p_max_distance, AudioReverb::Hit &r_hit) {
	params.from = p_from;
	params.to = p_from + p_direction * p_max_distance;
	rays++;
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

bool AudioReflectionTracer::PhysicsScene::visible(const Vector3 &p_from, const Vector3 &p_to) {
	params.from = p_from;
	params.to = p_to;
	rays++;
	PS3DT::RayResult result;
	return !space->intersect_ray(params, result);
}

void AudioReflectionTracer::_release(Source &p_source) {
	if (p_source.has_result) {
		p_source.has_result = false;
		p_source.slots = AudioReflections::Slots();
		p_source.player->set_reflection_result(p_source.slots, ObjectID());
	}
}

// The nearest body above the node: a camera in a character's capsule, a sound on a crate.
static RID find_body(const Node *p_node) {
	for (const Node *node = p_node; node; node = node->get_parent()) {
		const CollisionObject3D *body = Object::cast_to<CollisionObject3D>(node);
		if (body) {
			return body->get_rid();
		}
	}
	return RID();
}

void AudioReflectionTracer::_update() {
	AudioServer *audio = AudioServer::get_singleton();
	AudioOcclusionTracer *materials = AudioOcclusionTracer::get_singleton();
	if (!audio || !materials || sources.is_empty()) {
		return;
	}
	if (!audio->is_early_reflections_active()) {
		for (Source &source : sources) {
			_release(source);
		}
		return;
	}
	time += 1.0 / MAX(1, Engine::get_singleton()->get_physics_ticks_per_second());
	if (time + 1e-9 < next_update_time) {
		return;
	}
	next_update_time = time + 1.0 / UPDATE_HZ;
	const uint64_t start_usec = OS::get_singleton()->get_ticks_usec();
	materials->ensure_material_table();

	// The sounds that want echoes, the nearest first.
	struct Wanted {
		uint32_t source;
		float distance;
		AudioOcclusionQuery query;
	};
	LocalVector<Wanted> wanted;
	for (uint32_t i = 0; i < sources.size(); i++) {
		Wanted entry;
		entry.source = i;
		if (!sources[i].player->get_reflection_query(entry.query)) {
			_release(sources[i]);
			continue;
		}
		entry.distance = entry.query.listener_position.distance_to(entry.query.source_position);
		wanted.push_back(entry);
	}
	const int limit = MAX(1, (int)GLOBAL_GET("audio/acoustics/early_reflections_max_sounds"));
	while ((int)wanted.size() > limit) {
		uint32_t farthest = 0;
		for (uint32_t i = 1; i < wanted.size(); i++) {
			if (wanted[i].distance > wanted[farthest].distance) {
				farthest = i;
			}
		}
		_release(sources[wanted[farthest].source]);
		wanted.remove_at_unordered(farthest);
	}

	PhysicsScene scene;
	scene.materials = materials;
	scene.params.collision_mask = (uint32_t)(int64_t)GLOBAL_GET("audio/acoustics/collision_mask");
	scene.params.collide_with_bodies = true;
	scene.params.collide_with_areas = false;
	scene.params.hit_from_inside = false;

	// The surfaces are found once for each listener and shared by its sounds.
	LocalVector<AudioReflections::Surface> surfaces;
	ObjectID surfaces_listener;
	RID surfaces_space;
	int taps = 0;
	for (const Wanted &entry : wanted) {
		PhysicsDirectSpaceState3D *space = PhysicsServer3D::get_singleton()->space_get_direct_state(entry.query.space);
		if (!space) {
			continue;
		}
		scene.space = space;
		const ObjectID listener_id = entry.query.listener_node->get_instance_id();
		const RID listener_body = find_body(entry.query.listener_node);
		if (listener_id != surfaces_listener || entry.query.space != surfaces_space) {
			scene.params.exclude.clear();
			if (listener_body.is_valid()) {
				scene.params.exclude.insert(listener_body);
			}
			AudioReflections::find_surfaces(scene, entry.query.listener_position, surfaces);
			surfaces_listener = listener_id;
			surfaces_space = entry.query.space;
		}
		scene.params.exclude.clear();
		if (listener_body.is_valid()) {
			scene.params.exclude.insert(listener_body);
		}
		const RID source_body = find_body(entry.query.source_node);
		if (source_body.is_valid()) {
			scene.params.exclude.insert(source_body);
		}
		Source &source = sources[entry.source];
		if (source.listener_id != listener_id) {
			source.slots = AudioReflections::Slots();
			source.listener_id = listener_id;
		}
		AudioReflections::update_slots(scene, surfaces, entry.query.listener_position, entry.query.source_position, source.slots);
		source.has_result = true;
		for (int i = 0; i < AudioReflections::MAX_TAPS; i++) {
			taps += source.slots.active[i] ? 1 : 0;
		}
		source.player->set_reflection_result(source.slots, listener_id);
	}
	audio->set_early_reflection_stats((int)wanted.size(), taps, scene.rays, OS::get_singleton()->get_ticks_usec() - start_usec);
}

#endif // PHYSICS_3D_DISABLED
