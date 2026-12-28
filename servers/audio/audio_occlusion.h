/**************************************************************************/
/*  audio_occlusion.h                                                     */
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
#include "servers/audio/audio_frame.h"
#include "servers/audio/audio_server_enums.h"

// Dynamic occlusion: a wall between a 3D sound and the listener makes it quieter and duller.
//
// What the engine measures (scene/3d/audio_occlusion_tracer.cpp: rays from the listener to the source, through the
// acoustic materials of the colliders they cross) is one number pair for each sound: a gain and the cutoff of a
// low-pass filter. This file is what both ends of that share: the numbers' rounding (so the web driver only hears
// about a change when there is one), the way rays combine into a pair, the smoothing between updates, and the filter
// AudioServer applies to a playing sound.
//
// The same filter runs on the web in a BiquadFilterNode and a GainNode (`GodotSampleDriver`,
// platform/web/js/libs/library_godot_audio.js) for Sample playback: change one, change the other, and run
// webgpu_tests/web_audio (occlusion_tests.js replays occlusion_reference.bin, a run of AudioOcclusionFilter).

namespace AudioOcclusion {

// What one quality level asks of the tracer.
struct QualitySettings {
	int rays; // Per source and update: one through the middle, the rest around the source's radius.
	float update_hz; // How often each source is traced.
	int max_hits; // Colliders a ray passes through before it counts as fully blocked.
};

// The cutoff of a sound that nothing muffles; the filter is only ever bypassed when occlusion is off for the sound.
constexpr float OPEN_CUTOFF_HZ = 20000.0f;
// Where rays end around a source: the radius of the disc around its origin, in metres.
constexpr float SOURCE_RADIUS = 0.3f;
// The mix block the filter's parameters settle over, as in AudioServer's volume ramps and the web driver's RAMP_TIME:
// each parameter approaches its target exponentially with a time constant of a quarter of a block.
constexpr int RAMP_BLOCK_FRAMES = 512;
constexpr float RAMP_TIME_CONSTANT_FRAMES = RAMP_BLOCK_FRAMES / 4.0f;
// How often the filter's coefficients are recomputed while its cutoff is moving, in frames: every one, as the web's
// BiquadFilterNode does (a coarser step differs from it by up to a few percent of a transition).
constexpr int COEFFICIENT_STEP = 1;
// Gain is kept in steps of 1/GAIN_STEPS, the cutoff in steps of 1/CUTOFF_STEPS_PER_OCTAVE octave.
constexpr float GAIN_STEPS = 128.0f;
constexpr float CUTOFF_STEPS_PER_OCTAVE = 16.0f;
// The third band: a low shelf at this frequency, for materials (and ways round) that let the bass through more, or
// less, than the middle. So the bands are: below LOW_SHELF_HZ, from there to the cutoff, and above the cutoff.
constexpr float LOW_SHELF_HZ = 500.0f;
// The most the band below LOW_SHELF_HZ may be louder (or quieter) than the rest, as an amplitude ratio, and the steps
// the ratio is kept in.
constexpr float MAX_LOW_GAIN = 16.0f;
constexpr float LOW_GAIN_STEPS_PER_OCTAVE = 8.0f;
// The lowest cutoff a material or the tracer produces.
constexpr float MIN_CUTOFF_HZ = 40.0f;

QualitySettings get_quality_settings(AuSE::OcclusionQuality p_quality);

// The cutoff that means "nothing is muffled" at a mix rate (OPEN_CUTOFF_HZ, kept below the Nyquist frequency).
float get_open_cutoff(float p_mix_rate);

// Rounding of a result, so that a value that has settled stops changing.
float quantize_gain(float p_gain);
float quantize_cutoff(float p_cutoff_hz);
float quantize_low_gain(float p_low_gain);

// Rays and what they crossed, combined into one gain and cutoff.
//
// A ray through colliders multiplies their transmissions (the middle's and the bass's apart) and adds up their 1/cutoff^2 (cascaded low-pass filters of
// the same order cut at 1 / sqrt(sum of 1/cutoff^2)). The rays of a source average both numbers, so a source that is
// half behind a corner is half as quiet and its highs half as cut.
struct RayAccumulator {
	float gain_sum = 0.0f;
	float inverse_square_sum = 0.0f;
	float low_gain_sum = 0.0f;
	int rays = 0;

	// p_low_gain is what the ray keeps of the bass; below 0, the same as of everything else.
	_FORCE_INLINE_ void add_ray(float p_gain, float p_inverse_square, float p_low_gain = -1.0f) {
		gain_sum += p_gain;
		low_gain_sum += p_low_gain < 0.0f ? p_gain : p_low_gain;
		inverse_square_sum += p_inverse_square;
		rays++;
	}
	// The gain of the middle band, not so far below the bass that the shelf cannot make up the difference.
	float get_gain() const { return rays > 0 ? MAX(gain_sum, low_gain_sum / MAX_LOW_GAIN) / rays : 1.0f; }
	// The bass relative to get_gain(), as an amplitude ratio: 1 when every ray keeps both alike.
	float get_low_gain() const;
	// OPEN_CUTOFF_HZ (not the mix rate's) for rays that crossed nothing.
	float get_cutoff() const;
};

// The 1/cutoff^2 a collider adds to a ray.
_FORCE_INLINE_ float inverse_square_of_cutoff(float p_cutoff_hz) {
	const float c = MAX(p_cutoff_hz, MIN_CUTOFF_HZ);
	return 1.0f / (c * c);
}

// The pair a source's rays settle on, smoothed over time. The cutoff is smoothed in octaves, the gain linearly; a
// result gets quicker to fall (a wall appears) than to recover.
struct Smoother {
	static constexpr float FALL_TIME = 0.06f;
	static constexpr float RISE_TIME = 0.15f;

	float gain = 1.0f;
	float cutoff_octaves = 0.0f;
	float low_gain_octaves = 0.0f;
	bool started = false;

	// p_elapsed is the time since the last update, in seconds. The first update takes the target as it is.
	void update(float p_target_gain, float p_target_cutoff_hz, float p_elapsed, float p_target_low_gain = 1.0f);
	float get_gain() const { return quantize_gain(gain); }
	float get_cutoff() const { return quantize_cutoff(Math::pow(2.0f, cutoff_octaves)); }
	float get_low_gain() const { return quantize_low_gain(Math::pow(2.0f, low_gain_octaves)); }
};

// A biquad low-pass with a Butterworth response (Q = 1/sqrt(2)), the same one BiquadFilterNode makes.
struct BiquadCoefficients {
	double b0 = 1.0, b1 = 0.0, b2 = 0.0, a1 = 0.0, a2 = 0.0; // Normalised by a0.
};
BiquadCoefficients get_lowpass_coefficients(float p_cutoff_hz, float p_mix_rate);
// A low shelf of slope 1 at p_frequency_hz, p_gain_db below it: the "lowshelf" BiquadFilterNode.
BiquadCoefficients get_low_shelf_coefficients(float p_frequency_hz, float p_gain_db, float p_mix_rate);
// The power that shelf (its analogue prototype) lets through at p_hz, for p_low_gain below it as an amplitude ratio.
float get_low_shelf_power(float p_hz, float p_low_gain);

} // namespace AudioOcclusion

// The filter, the low shelf and the gain AudioServer applies to a playing 3D sound, one per playback. A target of (gain 1, cutoff 0)
// means "not occluded": a sound that never took part costs nothing. Any other cutoff means the sound takes part, so a
// sound that is merely unoccluded sends the open cutoff, and one that stops taking part (the feature is switched off)
// settles back to the open cutoff and gain 1 and keeps filtering until it ends: a Butterworth at 20 kHz does not
// change what you hear, and the web's filter node stays too, so both sides keep matching.
//
// The gain and the cutoff do not step to a new target: each approaches it over about a mix block, per sample, the way
// the web driver's AudioParam.setTargetAtTime() calls do. The filter's coefficients follow the cutoff every
// COEFFICIENT_STEP frames while it moves.
class AudioOcclusionFilter {
	// Direct form I history, left and right. Doubles, as the parameters' smoothing: the web's filter reaches its target
	// to float precision and the two must settle to the same numbers.
	double x1[2] = {};
	double x2[2] = {};
	double y1[2] = {};
	double y2[2] = {};
	double gain = 1.0;
	double cutoff_hz = 0.0;
	bool active = false;
	// The low shelf, ahead of the low-pass. It is only run once a sound has asked for a bass that differs from the rest,
	// and then stays (at 0 dB it changes nothing), as the web's node does.
	double shelf_x1[2] = {};
	double shelf_x2[2] = {};
	double shelf_y1[2] = {};
	double shelf_y2[2] = {};
	double shelf_db = 0.0;
	bool shelf_active = false;

public:
	// Filters and scales p_frames of p_buffer in place. A bypassed filter costs nothing.
	void process(AudioFrame *p_buffer, int p_frames, float p_target_gain, float p_target_cutoff_hz, float p_mix_rate, float p_target_low_gain = 1.0f);

	bool is_active() const { return active; }
	float get_current_gain() const { return (float)gain; }
	float get_current_cutoff() const { return (float)cutoff_hz; }
	void reset();
};
