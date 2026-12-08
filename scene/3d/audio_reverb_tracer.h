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
#include "core/templates/hash_map.h"
#include "core/templates/local_vector.h"
#include "core/templates/rid.h"
#include "servers/audio/audio_reverb.h"
#include "servers/physics_3d/physics_server_3d_types.h"

class AudioStreamPlayer3D;
class Node3D;
class PhysicsDirectSpaceState3D;
class AudioOcclusionTracer;
class Node;
struct AudioOcclusionQuery;

// Path-traced reverb: paths from the listener through the physics colliders (with the acoustic materials the occlusion
// tracer looks up) become an impulse response that AudioServer convolves, and the web's Sample driver convolves too.
// The estimate and the synthesis are in servers/audio/audio_reverb.h; this is what feeds them rays.
//
// Zones (design 3.9): zone 0 is the room the listener is in, and every sound that can see the listener sends to it. A
// sound that cannot (it is in another room, behind a wall) is put in a zone of its own with the sounds near it that can
// see it, up to the quality's extra_zones of them, and gets an impulse response traced from where that sound is, so it
// rings with its own room's tail. What reaches the listener is that tail through the occlusion the sound already has.
// A sound the listener can see through a door is found by a probe (32 rays from the listener make its room; can the sound
// see half of it?) and goes to its own room's zone too, at the share of the listener's view the door takes. A sound in a
// zone of its own also sends to zone 0 what reaches the listener's room. With more rooms than zones, the loudest get
// them and the others share the one whose probe sounds most like their room (AudioReverb::share_zones()).
// A zone whose estimate sounds like the listener's room is folded into zone 0 and costs nothing more.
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

	// What one trace of an update is centred on: the listener (zone 0), or a sound that cannot see the listener.
	struct Target {
		int zone = 0;
		Vector3 position;
		// The body the sound is part of (a character carrying it), which does not close the room round the sound.
		RID body;
	};
	struct Zone {
		bool used = false;
		Vector3 anchor;
		// The estimate in use, to leave an impulse response alone when a new one sounds the same.
		AudioReverb::Summary summary;
		bool has_summary = false;
		bool folded = false;
	};
	struct Assignment {
		AudioStreamPlayer3D *player = nullptr;
		int zone = 0;
		float aperture = 1.0f;
	};
	// What the probes found for a sound, kept while it does not move (AudioReverb::PROBE_MOVE_DISTANCE): its view of the
	// listener's room (until the listener probe is cast again), and its own room's size and absorption.
	struct ProbeEntry {
		bool has_view = false;
		float view = 1.0f;
		Vector3 view_position;
		AudioReverb::RoomProbe signature;
		Vector3 signature_position;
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
	int update_zones = 1;
	uint64_t assign_usec = 0;
	AudioReverb::Accumulator merged;
	AudioReverb::Impulse impulse;
	AudioReverb::Synthesizer synthesizer;
	bool update_produced = false;
	int synth_channel = 0;
	int synth_frame = 0;
	Ref<AudioReverbImpulse> pending_impulse;
	int prepare_partition = 0;

	Zone zones[AudioReverb::MAX_ZONES];
	LocalVector<Target> targets;
	int target_index = 0;
	// Which zone each sound goes to, applied when the whole update is done (a zone's impulse response is there by then).
	LocalVector<Assignment> assignments;
	RID listener_body;
	HashMap<AudioStreamPlayer3D *, ProbeEntry> probes;
	// The listener's room, kept while the listener stands still.
	AudioReverb::RoomProbe listener_probe;
	Vector3 listener_probe_position;
	// The probe rays the zone assignment of this update cast (at most AudioReverb::PROBE_RAYS_PER_UPDATE).
	int assign_rays = 0;
	// What the settings were for the impulse response in use, to start afresh when one changes.
	int last_quality = -1;

	void _update();
	void _start_update();
	void _trace_step();
	void _synthesize_step();
	void _prepare_step();
	void _finish_update();
	void _abandon();
	void _setup_scene(PhysicsScene &r_scene, PhysicsDirectSpaceState3D *p_space, const Target &p_target);
	void _assign_zones(const AudioOcclusionQuery &p_query, PhysicsDirectSpaceState3D *p_space);
	// The probes (design 3.9), from the cache or cast now; false when this update has no rays left and nothing is kept.
	void _exclude(PhysicsScene &p_scene, RID p_body);
	bool _ensure_listener_probe(PhysicsScene &p_scene, const Vector3 &p_listener);
	bool _get_shared_view(PhysicsScene &p_scene, AudioStreamPlayer3D *p_player, const Vector3 &p_position, RID p_body, const Vector3 &p_listener, float &r_view);
	bool _get_signature(PhysicsScene &p_scene, AudioStreamPlayer3D *p_player, const Vector3 &p_position, RID p_body, AudioReverb::RoomProbe &r_probe);
	void _begin_target();
	void _next_target();
	void _finish_all();
	void _reset_summaries();
	static RID _find_body(const Node *p_node);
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
