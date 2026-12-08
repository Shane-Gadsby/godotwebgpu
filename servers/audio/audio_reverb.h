/**************************************************************************/
/*  audio_reverb.h                                                        */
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

#include "core/math/math_funcs.h"
#include "core/math/vector3.h"
#include "core/object/ref_counted.h"
#include "core/os/mutex.h"
#include "core/templates/local_vector.h"
#include "servers/audio/audio_frame.h"
#include "servers/audio/audio_server_enums.h"

// Path-traced reverb for 3D sounds (design: webgpu_site/SPATIAL_AUDIO_DESIGN.md, 3.8).
//
// Three parts, and where each runs:
//   - The estimate (this file's Accumulator and trace_path(), driven by scene/3d/audio_reverb_tracer.cpp): paths from
//     the listener bounce round the colliders, and each bounce asks whether the listener can be seen from there. What
//     it can see becomes a histogram of energy over time in two frequency bands, plus a decaying tail for the paths
//     that were still going when they stopped.
//   - The impulse response (synthesize()): the histogram's envelope on decorrelated noise, one noise per ear.
//   - The convolution: AudioReverbConvolver here, and on the web (Sample playback) a ConvolverNode, in
//     platform/web/js/libs/library_godot_audio.js. Change one, change the other, and run webgpu_tests/web_audio
//     (reverb_tests.js replays reverb_reference.bin, a run of AudioReverbConvolver).
//
// The scene is a template parameter so the estimate runs on an analytic room in the unit tests.

namespace AudioReverb {

constexpr float SPEED_OF_SOUND = 343.0f;
// Low band: below BAND_SPLIT_HZ. High band: the rest.
constexpr int BANDS = 2;
constexpr float BAND_SPLIT_HZ = 2000.0f;
// Energy lost to the air, per metre of path (energy, not amplitude), for each band. The high band stands for about
// 5 kHz, where the air takes roughly 0.04 dB a metre.
constexpr float AIR_ABSORPTION[BANDS] = { 0.0004f, 0.009f };
// The histogram's resolution.
constexpr float BIN_SECONDS = 0.004f;
// The block the convolver works in, as AudioServer mixes (and the web driver's RAMP_TIME).
constexpr int BLOCK_FRAMES = 512;
constexpr int FFT_SIZE = BLOCK_FRAMES * 2;
constexpr int SPECTRUM_SIZE = BLOCK_FRAMES + 1;
// A new impulse response fades in and the old one out over this long.
constexpr float CROSSFADE_SECONDS = 0.5f;
// How a send's gain settles, as the occlusion gain and the web's setTargetAtTime() (a quarter of a block).
constexpr float SEND_TIME_CONSTANT_FRAMES = BLOCK_FRAMES / 4.0f;
// A send is kept in steps of 1/SEND_STEPS, so a send that has settled stops changing (and the web driver stops hearing
// about it).
constexpr float SEND_STEPS = 128.0f;
_FORCE_INLINE_ float quantize_send(float p_send) {
	return MAX(Math::round(p_send * SEND_STEPS) / SEND_STEPS, 0.0f);
}
// A hit nearer the listener than this counts as being this far, so a wall at arm's length does not make a spike.
constexpr float MIN_LISTENER_DISTANCE = 0.5f;
// How much of a reflection's direction is diffuse; the rest is a mirror.
constexpr float SCATTERING = 0.7f;
// How far a ray starts off the surface it just hit, in metres.
constexpr float SURFACE_OFFSET = 0.02f;
// The slowest decay the tail may have, as an energy decay rate in 1/s (about 10 s to fall 60 dB), and the fastest.
constexpr float MIN_DECAY_RATE = 1.4f;
constexpr float MAX_DECAY_RATE = 400.0f;
// What the output of a reverb (and so the send's level) is held to, to keep one bad estimate from clipping the bus.
constexpr float MAX_IMPULSE_PEAK = 4.0f;

// Reverb zones: zone 0 is the room the listener is in. A sound that cannot see the listener (it is in another room)
// sends to a zone of its own, whose impulse response was traced from where the sound is, so it rings with its own
// room's tail. Each zone has its own send mix, convolver and impulse response (design: 3.9).
constexpr int MAX_ZONES = 4;
// A zone whose estimate is this close to the listener's (the level in each window, the decay rate) is the same room as far
// as the ear can tell: its sounds use zone 0 and no impulse response is made for it.
constexpr float ZONE_FOLD_DB = 3.0f;
constexpr float ZONE_FOLD_RATE = 0.35f;
// The first window (the first 20 ms, the early reflections) is not compared: it says where in the room, not which room.
constexpr int ZONE_FOLD_FIRST_WINDOW = 1;
// A sound that can see the listener and is nearer than this is in the listener's room without a ray to say so.
constexpr float ZONE_NEAR_DISTANCE = 1.5f;
// Blocked sounds this close together, and able to see each other, share a zone.
constexpr float ZONE_JOIN_DISTANCE = 6.0f;

// What one quality level asks of the tracer and the synthesis.
struct QualitySettings {
	int paths; // Directions from the listener.
	int bounces; // Hits followed on each, the last ones extended into a tail.
	float max_seconds; // The longest impulse response.
	float update_hz; // How often a new estimate starts.
	int extra_zones; // Rooms besides the listener's that get an impulse response of their own (at most MAX_ZONES - 1).
};
QualitySettings get_quality_settings(AuSE::ReverbQuality p_quality);

// What a ray found: where, which way the surface faces, and how much of each band it keeps.
struct Hit {
	Vector3 position;
	Vector3 normal;
	float absorption[BANDS] = { 0.2f, 0.3f };
};

// A summary of an estimate, to tell whether a new one differs enough from the one in use to be worth a new impulse
// response (and a new convolver in the browser).
struct Summary {
	float level_db[BANDS][4] = {};
	float decay_rate[BANDS] = {};
	bool empty = true;

	// p_first_window skips the earliest windows, which depend on where in a room the listener stands (the early reflections);
	// a later one is the room's own diffuse tail.
	bool is_similar_to(const Summary &p_other, float p_db = 0.75f, float p_rate = 0.1f, int p_first_window = 0) const;
};

// The estimate's sums. One per worker, added together when they are done.
struct Accumulator {
	int bin_count = 0;
	// Energy per bin and band: the rain of every bounce that saw the listener.
	LocalVector<double> energy[BANDS];
	// Where paths that ran out of bounces stopped (their energy, per bin), which the tail continues from.
	LocalVector<double> seeds[BANDS];
	// What the late bounces (from `late_from` on) lost and returned, which give the tail's decay and strength.
	double late_rain[BANDS] = {};
	double late_energy_length[BANDS] = {}; // Sum of energy x metres.
	double late_loss[BANDS] = {};
	double late_escape_energy[BANDS] = {};
	double late_segment_sum = 0.0; // Metres, of hits.
	int late_segment_count = 0;
	int late_escapes = 0;
	int paths = 0;
	int rays = 0;

	void init(float p_max_seconds);
	void add(const Accumulator &p_other);
};

struct PathSettings {
	Vector3 listener;
	int bounces = 6;
	float max_seconds = 2.0f;
	int late_from = 3;
	// Hits nearer than this are ignored for the listener's own geometry (a character's capsule is excluded by the scene).
};

// The direction of path p_index of p_count (a Fibonacci sphere, so it does not depend on the frame).
Vector3 get_path_direction(int p_index, int p_count);

// A deterministic generator for the diffuse part of reflections.
struct PathRandom {
	uint32_t state;
	explicit PathRandom(uint32_t p_seed) :
			state(p_seed * 2654435761u + 0x9e3779b9u) {
		next();
		next();
	}
	_FORCE_INLINE_ uint32_t next() {
		state ^= state << 13;
		state ^= state >> 17;
		state ^= state << 5;
		return state;
	}
	_FORCE_INLINE_ float next_float() { return (next() >> 8) * (1.0f / 16777216.0f); }
};

// A direction in the hemisphere round p_normal, with density proportional to the cosine.
Vector3 get_cosine_direction(const Vector3 &p_normal, PathRandom &r_random);

// Follows one path. The scene provides
//   bool cast(const Vector3 &p_from, const Vector3 &p_direction, float p_max_distance, Hit &r_hit): the nearest hit,
//   bool visible(const Vector3 &p_from, const Vector3 &p_to): nothing between the two points.
template <class Scene>
void trace_path(Scene &p_scene, const PathSettings &p_settings, int p_index, int p_count, Accumulator &r_acc) {
	const float energy0 = 1.0f / (float)p_count;
	float energy[BANDS] = { energy0, energy0 };
	Vector3 position = p_settings.listener;
	Vector3 direction = get_path_direction(p_index, p_count);
	PathRandom random((uint32_t)p_index + 1u);
	const float max_distance = p_settings.max_seconds * SPEED_OF_SOUND;
	float travelled = 0.0f;
	bool alive = false;
	r_acc.paths++;

	for (int bounce = 0; bounce < p_settings.bounces; bounce++) {
		const float remaining = max_distance - travelled;
		if (remaining <= 0.0f) {
			break;
		}
		const bool late = bounce >= p_settings.late_from;
		Hit hit;
		r_acc.rays++;
		if (!p_scene.cast(position, direction, remaining, hit)) {
			// Out of the world: all that is left is lost, which is what an opening costs the room.
			if (late) {
				for (int b = 0; b < BANDS; b++) {
					r_acc.late_escape_energy[b] += energy[b];
				}
				r_acc.late_escapes++;
			}
			break;
		}
		const float d = (hit.position - position).length();
		Vector3 normal = hit.normal;
		if (normal.dot(direction) > 0.0f) {
			normal = -normal;
		}
		travelled += d;

		float after_air[BANDS];
		float after_surface[BANDS];
		for (int b = 0; b < BANDS; b++) {
			after_air[b] = energy[b] * Math::exp(-AIR_ABSORPTION[b] * d);
			after_surface[b] = after_air[b] * (1.0f - CLAMP(hit.absorption[b], 0.0f, 1.0f));
		}

		// What the listener gets from this bounce: the surface sends its energy out as a diffuse reflector, and the part
		// that goes towards the listener is added to the histogram at the time it would arrive.
		float rain[BANDS] = {};
		const Vector3 start = hit.position + normal * SURFACE_OFFSET;
		const Vector3 to_listener = p_settings.listener - start;
		const float r = to_listener.length();
		if (r > 1e-3f) {
			const float cosine = normal.dot(to_listener) / r;
			if (cosine > 0.02f && (after_surface[0] + after_surface[1]) > 1e-9f) {
				r_acc.rays++;
				if (p_scene.visible(start, p_settings.listener)) {
					const float effective = MAX(r, MIN_LISTENER_DISTANCE);
					const float geometry = 4.0f * cosine / (effective * effective);
					const int bin = (int)((travelled + r) / (SPEED_OF_SOUND * BIN_SECONDS));
					for (int b = 0; b < BANDS; b++) {
						rain[b] = after_surface[b] * geometry * Math::exp(-AIR_ABSORPTION[b] * r);
						if (bin < r_acc.bin_count) {
							r_acc.energy[b][bin] += rain[b];
						}
					}
				}
			}
		}

		if (late) {
			for (int b = 0; b < BANDS; b++) {
				r_acc.late_rain[b] += rain[b];
				r_acc.late_energy_length[b] += 0.5f * (energy[b] + after_air[b]) * d;
				r_acc.late_loss[b] += (energy[b] - after_air[b]) + (after_air[b] - after_surface[b]);
			}
			r_acc.late_segment_sum += d;
			r_acc.late_segment_count++;
		}

		for (int b = 0; b < BANDS; b++) {
			energy[b] = after_surface[b];
		}
		if (travelled >= max_distance || (energy[0] + energy[1]) < energy0 * 1e-5f) {
			break;
		}
		alive = bounce == p_settings.bounces - 1;

		// The next direction: a mirror reflection and a diffuse one, mixed.
		const Vector3 mirror = direction - normal * (2.0f * direction.dot(normal));
		const Vector3 diffuse = get_cosine_direction(normal, random);
		direction = (mirror * (1.0f - SCATTERING) + diffuse * SCATTERING).normalized();
		if (direction.dot(normal) < 0.05f) {
			direction = (direction + normal * 0.3f).normalized();
		}
		position = start;
	}

	if (alive) {
		const int bin = MIN((int)(travelled / (SPEED_OF_SOUND * BIN_SECONDS)), r_acc.bin_count - 1);
		for (int b = 0; b < BANDS; b++) {
			r_acc.seeds[b][bin] += energy[b];
		}
	}
}

// The tail's parameters from an accumulator: for each band the decay rate (1/s) and what it adds per second for each
// unit of energy still travelling.
struct Tail {
	float decay_rate[BANDS] = {};
	float strength[BANDS] = {};
};
Tail get_tail(const Accumulator &p_acc);

// What synthesize() made. The two channels are the left and right ears' impulse responses, at the mix rate.
struct Impulse {
	LocalVector<float> left;
	LocalVector<float> right;
	Summary summary;
	float peak = 0.0f;
	float length_seconds = 0.0f;
};

// Makes the impulse response of an estimate in steps, so that a frame is not spent on all of it. An estimate with nothing
// in it (open ground) gives an empty one (no frames).
class Synthesizer {
	LocalVector<double> total[BANDS];
	Impulse *impulse = nullptr;
	int rate = 48000;
	int bins = 0;
	int frames = 0;
	uint32_t seed = 0;
	int channel = 0;
	int position = 0;
	double x1 = 0, x2 = 0, y1 = 0, y2 = 0;
	PathRandom random{ 0 };
	bool done = true;

	void _begin_channel();
	void _finish();

public:
	void begin(const Accumulator &p_acc, int p_mix_rate, float p_max_seconds, uint32_t p_seed, Impulse &r_impulse);
	// Makes up to p_frames samples; true when the impulse response is complete.
	bool step(int p_frames);
	bool is_done() const { return done; }
};

// All of it at once.
void synthesize(const Accumulator &p_acc, int p_mix_rate, float p_max_seconds, uint32_t p_seed, Impulse &r_impulse);

// What the first bins say about the room, for Summary.
Summary summarize(const Accumulator &p_acc);

} // namespace AudioReverb

// An impulse response ready to convolve: the time-domain samples (which the web driver takes as they are) and, once
// prepared, their spectra by block.
class AudioReverbImpulse : public RefCounted {
	GDSOFTCLASS(AudioReverbImpulse, RefCounted);

	int rate = 48000;
	LocalVector<float> channels[2];

	Mutex prepare_mutex;
	bool prepared = false;
	int prepare_next = 0;
	int partition_count = 0;
	// Per channel, partition_count x AudioReverb::SPECTRUM_SIZE values.
	LocalVector<float> spectrum_re[2];
	LocalVector<float> spectrum_im[2];

public:
	void set_samples(int p_rate, const float *p_left, const float *p_right, int p_frames);
	int get_rate() const { return rate; }
	int get_frames() const { return (int)channels[0].size(); }
	const float *get_channel(int p_channel) const { return channels[p_channel].ptr(); }

	// Takes the spectra of the partitions. Idempotent; cheap when done.
	void prepare();
	// The same, p_partitions at a time; true when done.
	bool prepare_step(int p_partitions);
	bool is_prepared() const { return prepared; }
	int get_partition_count() const { return partition_count; }
	const float *get_spectrum_re(int p_channel) const { return spectrum_re[p_channel].ptr(); }
	const float *get_spectrum_im(int p_channel) const { return spectrum_im[p_channel].ptr(); }
};

// Uniform partitioned convolution of a mono input with a stereo impulse response, in blocks of AudioReverb::BLOCK_FRAMES, with a
// crossfade between impulse responses: a new one starts a second convolver (its history empty, as a new ConvolverNode's
// is) that fades in linearly over AudioReverb::CROSSFADE_SECONDS while the old fades out; one that arrives during a fade waits.
//
// Not thread safe: AudioServer calls it from the mixer thread (under its lock).
class AudioReverbConvolver {
	struct Engine {
		Ref<AudioReverbImpulse> impulse;
		LocalVector<float> history_re; // Spectra of the last partition_count input blocks, a ring.
		LocalVector<float> history_im;
		int position = 0;
		LocalVector<float> previous_block;
		int silent_blocks = 0;
	};

	Engine engines[2];
	// engines[current] is the one fading in (or settled), engines[1 - current] the one fading out.
	int current = 0;
	bool has_current = false;
	bool has_outgoing = false;
	int fade_frames_done = 0;
	int fade_frames = 0;
	Ref<AudioReverbImpulse> pending;

	void _start_engine(Engine &r_engine, const Ref<AudioReverbImpulse> &p_impulse);
	// Convolves one block of input and writes the stereo result.
	void _run_engine(Engine &r_engine, const float *p_input, float *r_left, float *r_right);

public:
	// The impulse response to use from the next block on. It is prepared here if it is not yet.
	void set_impulse(const Ref<AudioReverbImpulse> &p_impulse, int p_mix_rate);
	// Adds p_frames (a block) of p_input convolved, times p_level, to p_output. p_frames must be AudioReverb::BLOCK_FRAMES.
	void process(const float *p_input, AudioFrame *p_output, int p_frames, float p_level);
	bool is_idle() const { return !has_current && !has_outgoing; }
	void reset();
};

// One 3D sound's send: the signal's mono mix times a gain that settles towards the target a quarter of a block at a
// time, per sample, as the web's GainNode does with setTargetAtTime().
class AudioReverbSend {
	double gain = 0.0;
	bool started = false;

public:
	// Adds the mono mix of p_buffer, times the settling gain, to r_mix.
	void process(const AudioFrame *p_buffer, int p_frames, float p_target_gain, float *r_mix);
	bool is_active() const { return started && gain > 1e-9; }
	void reset() {
		gain = 0.0;
		started = false;
	}
};

// One 3D sound's sends to every zone: its gain target is the send in the zone it is in and 0 in the others, so a sound
// that moves to another zone fades out of the old one's mix as it fades into the new one's (each over a block).
class AudioReverbZoneSend {
	AudioReverbSend states[AudioReverb::MAX_ZONES];

public:
	// p_get_mix(zone) returns the zone's mono mix (made ready to add to); it is only asked for zones this sound sends to.
	template <class GetMix>
	void process(const AudioFrame *p_buffer, int p_frames, float p_send, int p_zone, GetMix p_get_mix) {
		for (int z = 0; z < AudioReverb::MAX_ZONES; z++) {
			const float target = z == p_zone ? p_send : 0.0f;
			if (target > 0.0f || states[z].is_active()) {
				states[z].process(p_buffer, p_frames, target, p_get_mix(z));
			}
		}
	}
	bool is_active() const {
		for (int z = 0; z < AudioReverb::MAX_ZONES; z++) {
			if (states[z].is_active()) {
				return true;
			}
		}
		return false;
	}
	void reset() {
		for (int z = 0; z < AudioReverb::MAX_ZONES; z++) {
			states[z].reset();
		}
	}
};
