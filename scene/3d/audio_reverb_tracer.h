/**************************************************************************/
/*  audio_reverb_tracer.h                                                 */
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
#include "servers/audio/audio_reverb.h"
#include "servers/physics_3d/physics_server_3d_types.h"

class AudioStreamPlayer3D;
class Node3D;
class PhysicsDirectSpaceState3D;
class AudioOcclusionTracer;

// Path-traced reverb: paths from the listener through the physics colliders (with the acoustic materials the occlusion
// tracer looks up) become an impulse response that AudioServer convolves, and the web's Sample driver convolves too.
// The estimate and the synthesis are in servers/audio/audio_reverb.h; this is what feeds them rays.
//
// An update is a small state machine that does a bounded amount of work each physics frame, between the step and the
// nodes' physics processing, where Box3D and Jolt accept queries: trace the paths (spread over the worker pool when
// there is one), make the impulse response, take its spectra if the mixer wants them, hand it over. A new update
// starts every 1 / update_hz seconds once the last one has finished, from the listener's position at that time. An
// estimate that comes out like the one in use is dropped, so a listener who stands still costs a trace and nothing else.
class AudioReverbTracer : public Object {
	GDSOFTCLASS(AudioReverbTracer, Object);

	// What the paths see: the physics space, minus what the listener stands in.
	struct PhysicsScene {
		PhysicsDirectSpaceState3D *space = nullptr;
		AudioOcclusionTracer *materials = nullptr;
		PS3DT::RayParameters params;

		bool cast(const Vector3 &p_from, const Vector3 &p_direction, float p_max_distance, AudioReverb::Hit &r_hit);
		bool visible(const Vector3 &p_from, const Vector3 &p_to);
	};

	struct Job {
		PhysicsScene scene;
		AudioReverb::Accumulator accumulator;
		int first_path = 0;
		int path_count = 0;
	};

	enum Phase {
		PHASE_IDLE,
		PHASE_TRACE,
		PHASE_SYNTHESIZE,
		PHASE_PREPARE,
	};

	static AudioReverbTracer *singleton;

	LocalVector<AudioStreamPlayer3D *> players;
	bool connected = false;
	double time = 0.0;
	double next_update_time = 0.0;
	Phase phase = PHASE_IDLE;

	// The update in progress.
	AudioReverb::QualitySettings quality;
	AudioReverb::PathSettings path_settings;
	RID space;
	LocalVector<Job> jobs;
	int next_path = 0;
	uint64_t update_usec = 0;
	int update_rays = 0;
	AudioReverb::Accumulator merged;
	AudioReverb::Impulse impulse;
	AudioReverb::Synthesizer synthesizer;
	bool update_produced = false;
	int synth_channel = 0;
	int synth_frame = 0;
	Ref<AudioReverbImpulse> pending_impulse;
	int prepare_partition = 0;

	AudioReverb::Summary last_summary;
	bool has_last_summary = false;
	// What the settings were for the impulse response in use, to start afresh when one changes.
	int last_quality = -1;

	void _update();
	void _start_update();
	void _trace_step();
	void _synthesize_step();
	void _prepare_step();
	void _finish_update();
	void _abandon();
	void _setup_scene(PhysicsScene &r_scene, const struct AudioOcclusionQuery &p_query, PhysicsDirectSpaceState3D *p_space);
	static void _trace_job_native(void *p_self, uint32_t p_index);
	void _trace_job(uint32_t p_index);

public:
	static AudioReverbTracer *get_singleton() { return singleton; }
	static void create();
	static void destroy();

	void register_player(AudioStreamPlayer3D *p_player);
	void unregister_player(AudioStreamPlayer3D *p_player);

	AudioReverbTracer();
	~AudioReverbTracer();
};

#endif // PHYSICS_3D_DISABLED
