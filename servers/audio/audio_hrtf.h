/**************************************************************************/
/*  audio_hrtf.h                                                          */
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

#include "core/math/vector3.h"
#include "core/object/ref_counted.h"
#include "core/templates/local_vector.h"
#include "servers/audio/audio_frame.h"
#include "servers/audio/audio_server_enums.h"

// HRTF panning: a mono voice becomes a left and a right signal that carry the cues of its direction.
//
// The filters come from a set (AudioHRTFSet): a grid of directions, each with one minimum-phase FIR filter and one
// pure delay per ear (the delay is the interaural time difference, so one ear always has 0). A voice
// (AudioHRTFVoice) delays and filters its input with the set's answer for the direction, crossfading from the
// previous direction's filters over one ramp, so a moving source makes no zipper noise.
//
// The same algorithm runs on the web in an AudioWorklet (`GodotSampleDriver`, platform/web/js/libs/library_godot_audio.js)
// for Sample playback: change one, change the other, and run webgpu_tests/web_audio.

class AudioHRTFSet : public RefCounted {
	GDSOFTCLASS(AudioHRTFSet, RefCounted);

public:
	// The longest filter any set or quality gives, in taps at the set's rate.
	static constexpr int MAX_TAPS = 256;
	// Rate of the data the built-in set is made from.
	static constexpr int BUILTIN_SOURCE_RATE = 48000;

	// What a lookup returns. `taps` holds the filter in natural order, `tap_count` of them, already faded at its end.
	struct Filter {
		float taps[2][MAX_TAPS];
		float delay[2]; // Samples, 0 for the nearer ear.
		int tap_count = 0;
	};

	struct QualitySettings {
		int taps_at_48k; // The filter length at 48 kHz, scaled with the rate.
		bool interpolate; // Blend the four surrounding grid points instead of taking the nearest.
	};

	static QualitySettings get_quality_settings(AuSE::HRTFQuality p_quality);
	// Samples a resampled filter is shifted by (see _resample_filter()): 0 at the source rate.
	static int get_resample_lead(int p_rate);
	// How many taps a quality uses at a rate, clamped to MAX_TAPS.
	static int get_quality_taps(AuSE::HRTFQuality p_quality, int p_rate);
	// The fade over the last taps of a filter: one for each tap before it, then a half-Hann down to (almost) zero.
	static float get_tail_window(int p_tap, int p_taps);

	// The grid is rings of equal elevation spacing from -90 to 90 degrees, each ring with its own number of azimuths.
	struct Grid {
		int rate = 0;
		int taps = 0;
		float ring_step_deg = 10.0f;
		LocalVector<uint16_t> ring_azimuths; // Azimuths in each ring; 0, 360 / n, ... counter-clockwise from the front.
		LocalVector<float> filters; // Direction, ear, tap.
		LocalVector<float> delays; // Direction, ear, in samples at `rate`.
	};

private:
	Grid grid;
	LocalVector<int> ring_first; // Index of the first direction of each ring.
	int direction_count = 0;

	void _set_grid(const Grid &p_grid);

public:
	// The data compiled into the engine (SADIE II subject D1, see thirdparty/sadie_ii), resampled to p_rate.
	static Ref<AudioHRTFSet> create_builtin(int p_rate);
	// A set made from another source (a later SOFA importer): p_grid must follow the layout above.
	static Ref<AudioHRTFSet> create_from_grid(const Grid &p_grid);

	int get_rate() const { return grid.rate; }
	int get_taps() const { return grid.taps; }
	int get_direction_count() const { return direction_count; }
	const Grid &get_grid() const { return grid; }

	// p_direction is the direction to the source in the listener's frame (+X right, +Y up, -Z forward, any length).
	void get_filter(const Vector3 &p_direction, int p_taps, bool p_interpolate, Filter &r_filter) const;
	void get_filter_for_quality(const Vector3 &p_direction, AuSE::HRTFQuality p_quality, Filter &r_filter) const;
};

class AudioHRTFVoice {
public:
	// A change of filters or of how much of the voice is HRTF-processed fades over this many frames, the length of
	// AudioServer's mix block.
	static constexpr int RAMP_FRAMES = 512;
	// The longest delay (in samples) the voice can apply: the history is a power of two.
	static constexpr int DELAY_HISTORY = 512;
	static constexpr int CHUNK_FRAMES = 128;
	// A new direction counts as a change when a component differs by more than this.
	static constexpr float DIRECTION_EPSILON = 1e-4f;

private:
	struct State {
		float taps[2][AudioHRTFSet::MAX_TAPS]; // Reversed: the oldest sample's tap first.
		float delay[2] = {};
		float weight = 0.0f; // How much of the output is the filtered signal, 0 to 1.
		int tap_count = 0;
	};

	State states[2];
	int current = 0; // The state a ramp ends in, and the one used when there is no ramp.
	int ramp_pos = RAMP_FRAMES; // Frames of the ramp done; RAMP_FRAMES means no ramp is running.
	bool stale = true; // The history was not kept up to date and must be cleared before it is used.
	uint64_t frames_done = 0;
	Vector3 target_direction;
	AuSE::HRTFQuality target_quality = AuSE::HRTF_QUALITY_MEDIUM;
	bool target_enabled = false;

	float delay_ring[DELAY_HISTORY] = {};
	uint32_t ring_pos = 0;
	float delayed_history[2][AudioHRTFSet::MAX_TAPS] = {};

	void _load_state(State &r_state, const AudioHRTFSet::Filter &p_filter, float p_weight) const;
	void _clear_history();
	void _begin_ramp(const State &p_incoming);

public:
	// Whether anything of this voice needs processing: it is enabled, or still fading out.
	bool is_active() const { return target_enabled || ramp_pos < RAMP_FRAMES || states[current].weight > 0.0f; }
	bool is_enabled() const { return target_enabled; }

	// Sets what the next frames should sound like. A change that needs a ramp starts one at the next process() call.
	// A voice that has not produced a frame yet takes it at once instead.
	void set_target(const AudioHRTFSet &p_set, const Vector3 &p_direction, AuSE::HRTFQuality p_quality, bool p_enabled);
	// Turns p_frames of p_in (a stereo source, mixed down to mono for the filters) into p_out. The two may be the
	// same buffer. A voice that is not active copies its input.
	void process(const AudioFrame *p_in, AudioFrame *p_out, int p_frames);
	void reset();
};
