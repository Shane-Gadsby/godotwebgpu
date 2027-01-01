/**************************************************************************/
/*  audio_reflection_tracer.h                                             */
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
#include "core/templates/local_vector.h"
#include "core/templates/rid.h"
#include "servers/audio/audio_reflections.h"
#include "servers/physics_3d/physics_server_3d_types.h"

class AudioOcclusionTracer;
class AudioStreamPlayer3D;
class PhysicsDirectSpaceState3D;

// Early reflections: a few times a second, before the physics step, the surfaces round each listener are found with rays
// and each nearby playing 3D sound gets the echoes off them (servers/audio/audio_reflections.h), which its player pans
// and hands to AudioServer. Only the nearest sounds take part (audio/acoustics/early_reflections_max_sounds, 8 on the
// web). Materials are the occlusion tracer's. It runs on the main thread: a few hundred rays.
class AudioReflectionTracer : public Object {
	GDSOFTCLASS(AudioReflectionTracer, Object);

	struct Source {
		AudioStreamPlayer3D *player = nullptr;
		AudioReflections::Slots slots;
		ObjectID listener_id;
		bool has_result = false;
	};

	struct PhysicsScene {
		PhysicsDirectSpaceState3D *space = nullptr;
		const AudioOcclusionTracer *materials = nullptr;
		PS3DT::RayParameters params;
		int rays = 0;
		bool cast(const Vector3 &p_from, const Vector3 &p_direction, float p_max_distance, AudioReverb::Hit &r_hit);
		bool visible(const Vector3 &p_from, const Vector3 &p_to);
	};

	static AudioReflectionTracer *singleton;

	LocalVector<Source> sources;
	double time = 0.0;
	double next_update_time = 0.0;

	void _update();
	void _release(Source &p_source);

public:
	static constexpr float UPDATE_HZ = 15.0f;

	static AudioReflectionTracer *get_singleton() { return singleton; }
	static void create();
	static void destroy();

	void register_player(AudioStreamPlayer3D *p_player);
	void unregister_player(AudioStreamPlayer3D *p_player);

	AudioReflectionTracer();
	~AudioReflectionTracer();
};

#endif // PHYSICS_3D_DISABLED
