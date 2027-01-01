/**************************************************************************/
/*  test_audio_reverb.cpp                                                 */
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

#include "tests/test_macros.h"

TEST_FORCE_LINK(test_audio_reverb)

#include "core/io/file_access.h"
#include "core/os/os.h"
#include "servers/audio/audio_occlusion.h"
#include "servers/audio/audio_reverb.h"

#include <chrono>
#include <cmath>

namespace TestAudioReverb {

static constexpr int RATE = 48000;
static constexpr int BLOCK = AudioReverb::BLOCK_FRAMES;

static void fill_noise(float *r_samples, int p_count, uint32_t p_seed, float p_scale) {
	uint32_t state = p_seed;
	for (int i = 0; i < p_count; i++) {
		state = state * 1664525u + 1013904223u;
		r_samples[i] = ((int32_t)(state >> 8) - (1 << 23)) / (float)(1 << 23) * p_scale;
	}
}

// A decaying noise impulse response, a different one for each seed.
static Ref<AudioReverbImpulse> make_impulse(int p_frames, uint32_t p_seed, float p_decay_seconds) {
	LocalVector<float> left;
	LocalVector<float> right;
	left.resize(p_frames);
	right.resize(p_frames);
	fill_noise(left.ptr(), p_frames, p_seed, 1.0f);
	fill_noise(right.ptr(), p_frames, p_seed + 1000, 1.0f);
	for (int i = 0; i < p_frames; i++) {
		const float envelope = 0.3f * Math::exp(-6.9f * i / (p_decay_seconds * RATE));
		left[i] *= envelope;
		right[i] *= envelope;
	}
	Ref<AudioReverbImpulse> impulse;
	impulse.instantiate();
	impulse->set_samples(RATE, left.ptr(), right.ptr(), p_frames);
	return impulse;
}

// A closed box with the listener in it, as a scene for the estimate: every wall absorbs `absorption`.
struct BoxScene {
	Vector3 min;
	Vector3 max;
	float absorption[3];

	bool cast(const Vector3 &p_from, const Vector3 &p_direction, float p_max_distance, AudioReverb::Hit &r_hit) const {
		float best = Math::INF;
		Vector3 normal;
		for (int axis = 0; axis < 3; axis++) {
			if (Math::abs(p_direction[axis]) < 1e-9f) {
				continue;
			}
			const float target = p_direction[axis] > 0 ? max[axis] : min[axis];
			const float t = (target - p_from[axis]) / p_direction[axis];
			if (t > 0 && t < best) {
				best = t;
				normal = Vector3();
				normal[axis] = p_direction[axis] > 0 ? -1.0f : 1.0f;
			}
		}
		if (best > p_max_distance) {
			return false;
		}
		r_hit.position = p_from + p_direction * best;
		r_hit.normal = normal;
		for (int b = 0; b < AudioReverb::BANDS; b++) {
			r_hit.absorption[b] = absorption[b];
		}
		return true;
	}
	bool visible(const Vector3 &p_from, const Vector3 &p_to) const { return true; }
};

// The same with an opening: nothing is hit on the +x side beyond |y - 1.5| < 1 and |z| < 1 (a big doorway).
struct OpenBoxScene : BoxScene {
	bool cast(const Vector3 &p_from, const Vector3 &p_direction, float p_max_distance, AudioReverb::Hit &r_hit) const {
		if (!BoxScene::cast(p_from, p_direction, p_max_distance, r_hit)) {
			return false;
		}
		if (r_hit.normal.x < -0.5f && Math::abs(r_hit.position.y - 1.5f) < 1.0f && Math::abs(r_hit.position.z) < 1.0f) {
			return false;
		}
		return true;
	}
};

// Open ground: a floor at y = 0 and nothing else.
struct FloorScene {
	bool cast(const Vector3 &p_from, const Vector3 &p_direction, float p_max_distance, AudioReverb::Hit &r_hit) const {
		if (p_direction.y >= -1e-6f) {
			return false;
		}
		const float t = -p_from.y / p_direction.y;
		if (t <= 0 || t > p_max_distance) {
			return false;
		}
		r_hit.position = p_from + p_direction * t;
		r_hit.normal = Vector3(0, 1, 0);
		r_hit.absorption[0] = 0.2f;
		r_hit.absorption[1] = 0.2f;
		r_hit.absorption[2] = 0.2f;
		r_hit.absorption[2] = 0.2f;
		return true;
	}
	bool visible(const Vector3 &p_from, const Vector3 &p_to) const { return true; }
};

// Two rooms side by side: a small one (x -4..0, 3 m high, z -2.5..2.5, soft) and a hall (x 0..16, 6 m high, z -8..8, hard),
// the wall between them at x = 0 with a door (|z| < 0.6, y < 2.1) that can be shut.
struct TwoRoomScene {
	bool door_open = true;

	struct Rect {
		int axis; // The plane is p[axis] == value.
		float value;
		Vector3 min; // The bounds on the other two axes (the plane's own axis is ignored).
		Vector3 max;
		float absorption[3];
		bool door = false;
	};
	LocalVector<Rect> rects;

	TwoRoomScene() {
		const float soft[AudioReverb::BANDS] = { 0.3f, 0.3f, 0.45f };
		const float hard[AudioReverb::BANDS] = { 0.06f, 0.06f, 0.08f };
		auto add = [&](int p_axis, float p_value, const Vector3 &p_min, const Vector3 &p_max, const float *p_absorption, bool p_door = false) {
			Rect rect;
			rect.axis = p_axis;
			rect.value = p_value;
			rect.min = p_min;
			rect.max = p_max;
			for (int b = 0; b < AudioReverb::BANDS; b++) {
				rect.absorption[b] = p_absorption[b];
			}
			rect.door = p_door;
			rects.push_back(rect);
		};
		// The small room.
		add(0, -4, Vector3(0, 0, -2.5f), Vector3(0, 3, 2.5f), soft);
		add(1, 0, Vector3(-4, 0, -2.5f), Vector3(0, 0, 2.5f), soft);
		add(1, 3, Vector3(-4, 0, -2.5f), Vector3(0, 0, 2.5f), soft);
		add(2, -2.5f, Vector3(-4, 0, 0), Vector3(0, 3, 0), soft);
		add(2, 2.5f, Vector3(-4, 0, 0), Vector3(0, 3, 0), soft);
		// The hall.
		add(0, 16, Vector3(0, 0, -8), Vector3(0, 6, 8), hard);
		add(1, 0, Vector3(0, 0, -8), Vector3(16, 0, 8), hard);
		add(1, 6, Vector3(0, 0, -8), Vector3(16, 0, 8), hard);
		add(2, -8, Vector3(0, 0, 0), Vector3(16, 6, 0), hard);
		add(2, 8, Vector3(0, 0, 0), Vector3(16, 6, 0), hard);
		// The wall between, with its door.
		add(0, 0, Vector3(0, 0, -8), Vector3(0, 6, 8), hard, true);
	}

	bool cast(const Vector3 &p_from, const Vector3 &p_direction, float p_max_distance, AudioReverb::Hit &r_hit) const {
		float best = p_max_distance;
		const Rect *found = nullptr;
		for (const Rect &rect : rects) {
			const float d = p_direction[rect.axis];
			if (Math::abs(d) < 1e-9f) {
				continue;
			}
			const float t = (rect.value - p_from[rect.axis]) / d;
			if (t <= 1e-4f || t >= best) {
				continue;
			}
			const Vector3 at = p_from + p_direction * t;
			bool inside = true;
			for (int a = 0; a < 3; a++) {
				if (a != rect.axis && (at[a] < rect.min[a] - 1e-4f || at[a] > rect.max[a] + 1e-4f)) {
					inside = false;
				}
			}
			if (!inside || (rect.door && door_open && Math::abs(at.z) < 0.6f && at.y < 2.1f)) {
				continue;
			}
			best = t;
			found = &rect;
		}
		if (!found) {
			return false;
		}
		r_hit.position = p_from + p_direction * best;
		r_hit.normal = Vector3();
		r_hit.normal[found->axis] = p_direction[found->axis] > 0 ? -1.0f : 1.0f;
		for (int b = 0; b < AudioReverb::BANDS; b++) {
			r_hit.absorption[b] = found->absorption[b];
		}
		return true;
	}
	bool visible(const Vector3 &p_from, const Vector3 &p_to) const {
		const float distance = p_from.distance_to(p_to);
		AudioReverb::Hit hit;
		return distance < 1e-4f || !cast(p_from, (p_to - p_from) / distance, distance - 1e-3f, hit);
	}
};

template <class Scene>
static AudioReverb::Accumulator estimate(Scene &p_scene, const Vector3 &p_listener, const AudioReverb::QualitySettings &p_quality) {
	AudioReverb::PathSettings settings;
	settings.listener = p_listener;
	settings.bounces = p_quality.bounces;
	settings.max_seconds = p_quality.max_seconds;
	settings.late_from = p_quality.bounces / 2;
	AudioReverb::Accumulator acc;
	acc.init(p_quality.max_seconds);
	for (int i = 0; i < p_quality.paths; i++) {
		AudioReverb::trace_path(p_scene, settings, i, p_quality.paths, acc);
	}
	return acc;
}

// The library game's porch (task 1072): a floor and a tin roof 3 m apart, the hall's south wall behind with its double
// doors (1.7 x 2.6 m), and the other three sides open, which the game makes of colliders that absorb everything.
struct PorchScene : TwoRoomScene {
	enum Back { DOORS_OPEN_INTO_HALL,
		DOORS_SHUT,
		ALL_WALLED };

	void add_rect(int p_axis, float p_value, const Vector3 &p_min, const Vector3 &p_max, float p_low, float p_high) {
		Rect rect;
		rect.axis = p_axis;
		rect.value = p_value;
		rect.min = p_min;
		rect.max = p_max;
		rect.absorption[0] = p_low;
		rect.absorption[1] = p_low;
		rect.absorption[2] = p_high;
		rects.push_back(rect);
	}

	PorchScene(Back p_back) {
		rects.clear();
		add_rect(1, 0, Vector3(2, 0, 0.3f), Vector3(7, 0, 2.7f), 0.12f, 0.08f);
		add_rect(1, 3, Vector3(2, 0, 0.3f), Vector3(7, 0, 2.7f), 0.15f, 0.28f);
		const float side_low = p_back == ALL_WALLED ? 0.22f : 1.0f;
		const float side_high = p_back == ALL_WALLED ? 0.11f : 1.0f;
		add_rect(0, 2, Vector3(0, 0, 0.3f), Vector3(0, 3, 2.7f), side_low, side_high);
		add_rect(0, 7, Vector3(0, 0, 0.3f), Vector3(0, 3, 2.7f), side_low, side_high);
		add_rect(2, 2.7f, Vector3(2, 0, 0), Vector3(7, 3, 0), side_low, side_high);
		if (p_back != DOORS_OPEN_INTO_HALL) {
			add_rect(2, 0.3f, Vector3(2, 0, 0), Vector3(7, 3, 0), 0.22f, 0.11f);
			return;
		}
		add_rect(2, 0.3f, Vector3(0, 0, 0), Vector3(3.64f, 5, 0), 0.22f, 0.11f);
		add_rect(2, 0.3f, Vector3(5.36f, 0, 0), Vector3(9, 5, 0), 0.22f, 0.11f);
		add_rect(2, 0.3f, Vector3(3.64f, 2.6f, 0), Vector3(5.36f, 5, 0), 0.22f, 0.11f);
		add_rect(1, 0, Vector3(0, 0, -15), Vector3(9, 0, 0.3f), 0.1f, 0.07f);
		add_rect(1, 5, Vector3(0, 0, -15), Vector3(9, 0, 0.3f), 0.18f, 0.11f);
		add_rect(0, 0, Vector3(0, 0, -15), Vector3(0, 5, 0.3f), 0.22f, 0.11f);
		add_rect(0, 9, Vector3(0, 0, -15), Vector3(0, 5, 0.3f), 0.22f, 0.11f);
		add_rect(2, -15, Vector3(0, 0, 0), Vector3(9, 5, 0), 0.22f, 0.11f);
	}
};

// The T20 of an estimate's impulse response: the time its energy takes from -5 to -25 dB of what is still to come, times 3.
template <class Scene>
static float get_t20(Scene &p_scene, const Vector3 &p_listener) {
	const AudioReverb::QualitySettings quality = AudioReverb::get_quality_settings(AuSE::REVERB_QUALITY_HIGH);
	AudioReverb::Impulse impulse;
	AudioReverb::synthesize(estimate(p_scene, p_listener, quality), RATE, quality.max_seconds, 1, impulse);
	double total = 0.0;
	for (const float sample : impulse.left) {
		total += (double)sample * sample;
	}
	double left = total;
	uint32_t from = 0;
	for (uint32_t i = 0; i < impulse.left.size(); i++) {
		if (from == 0 && left < total * 0.316) {
			from = i;
		}
		if (left < total * 0.00316) {
			return (i - from) * 3.0f / RATE;
		}
		left -= (double)impulse.left[i] * impulse.left[i];
	}
	return -1.0f;
}

TEST_CASE("[AudioReverb] A porch open on three sides hardly rings, unless its doors open into a hall") {
	const Vector3 listener(4.5f, 1.6f, 1.6f);
	PorchScene shut(PorchScene::DOORS_SHUT);
	PorchScene open(PorchScene::DOORS_OPEN_INTO_HALL);
	PorchScene walled(PorchScene::ALL_WALLED);
	const float shut_t20 = get_t20(shut, listener);
	const float open_t20 = get_t20(open, listener);
	const float walled_t20 = get_t20(walled, listener);
	// Eyring with the open sides absorbing everything: 0.161 * 36 / (-68.4 * ln(1 - 0.525)) = 0.11 s.
	MESSAGE("T20: doors shut ", shut_t20, " s, doors open into the hall ", open_t20, " s, the porch walled in ", walled_t20, " s");
	CHECK(shut_t20 > 0.0f);
	CHECK(shut_t20 < 0.22f);
	CHECK(walled_t20 > 2.0f * shut_t20);
	// What the library game measured (0.62 s): the hall's tail through the doors.
	CHECK(open_t20 > 0.6f);
}

[[maybe_unused]] static double band_energy(const AudioReverb::Accumulator &p_acc, int p_band) {
	// The estimate's own totals: what the synthesis would put in the impulse response.
	AudioReverb::Impulse impulse;
	AudioReverb::synthesize(p_acc, RATE, 3.5f, 0, impulse);
	(void)impulse;
	double sum = 0.0;
	for (int i = 0; i < p_acc.bin_count; i++) {
		sum += p_acc.energy[p_band][i];
	}
	return sum;
}

// Direct convolution of one channel, for reference.
static void direct_convolve(const float *p_input, int p_input_frames, const float *p_ir, int p_ir_frames, float *r_output) {
	for (int n = 0; n < p_input_frames; n++) {
		double sum = 0.0;
		const int limit = MIN(n + 1, p_ir_frames);
		for (int k = 0; k < limit; k++) {
			sum += (double)p_ir[k] * p_input[n - k];
		}
		r_output[n] = (float)sum;
	}
}

TEST_SUITE("[AudioReverb]") {
	TEST_CASE("[AudioReverb] The partitioned convolution is the convolution") {
		constexpr int BLOCKS = 40;
		constexpr int IR_FRAMES = 3000;
		Ref<AudioReverbImpulse> impulse = make_impulse(IR_FRAMES, 5, 0.04f);
		AudioReverbConvolver convolver;
		convolver.set_impulse(impulse, RATE);

		LocalVector<float> input;
		input.resize(BLOCKS * BLOCK);
		fill_noise(input.ptr(), BLOCKS * BLOCK, 9, 0.5f);
		LocalVector<AudioFrame> out;
		out.resize(BLOCKS * BLOCK);
		for (int i = 0; i < BLOCKS * BLOCK; i++) {
			out[i] = AudioFrame(0, 0);
		}
		for (int b = 0; b < BLOCKS; b++) {
			convolver.process(input.ptr() + b * BLOCK, out.ptr() + b * BLOCK, BLOCK, 1.0f);
		}
		LocalVector<float> reference_l;
		LocalVector<float> reference_r;
		reference_l.resize(BLOCKS * BLOCK);
		reference_r.resize(BLOCKS * BLOCK);
		direct_convolve(input.ptr(), BLOCKS * BLOCK, impulse->get_channel(0), IR_FRAMES, reference_l.ptr());
		direct_convolve(input.ptr(), BLOCKS * BLOCK, impulse->get_channel(1), IR_FRAMES, reference_r.ptr());
		// The first engine fades in over half a second, which is 24000 frames: once it has, the output is the convolution.
		const int settled = BLOCK * (BLOCKS - 1);
		(void)settled;
		float worst = 0.0f;
		for (int i = 0; i < BLOCKS * BLOCK; i++) {
			const float g = MIN(1.0f, (float)i / (AudioReverb::CROSSFADE_SECONDS * RATE));
			worst = MAX(worst, MAX(Math::abs(out[i].left - reference_l[i] * g), Math::abs(out[i].right - reference_r[i] * g)));
		}
		CHECK(worst < 2e-4f);
		// A control that fails: the other impulse response.
		Ref<AudioReverbImpulse> other = make_impulse(IR_FRAMES, 6, 0.04f);
		LocalVector<float> wrong;
		wrong.resize(BLOCKS * BLOCK);
		direct_convolve(input.ptr(), BLOCKS * BLOCK, other->get_channel(0), IR_FRAMES, wrong.ptr());
		float control = 0.0f;
		for (int i = 0; i < BLOCKS * BLOCK; i++) {
			const float g = MIN(1.0f, (float)i / (AudioReverb::CROSSFADE_SECONDS * RATE));
			control = MAX(control, Math::abs(out[i].left - wrong[i] * g));
		}
		CHECK(control > 0.1f);
	}

	TEST_CASE("[AudioReverb] A new impulse response fades in as the old fades out, and one that arrives in a fade waits") {
		constexpr int BLOCKS = 150;
		constexpr int IR_FRAMES = 6000;
		Ref<AudioReverbImpulse> a = make_impulse(IR_FRAMES, 21, 0.06f);
		Ref<AudioReverbImpulse> b = make_impulse(IR_FRAMES, 22, 0.06f);
		Ref<AudioReverbImpulse> c = make_impulse(IR_FRAMES, 23, 0.06f);
		const int switch_block = 70;
		LocalVector<float> input;
		input.resize(BLOCKS * BLOCK);
		fill_noise(input.ptr(), BLOCKS * BLOCK, 31, 0.5f);
		AudioReverbConvolver convolver;
		LocalVector<AudioFrame> out;
		out.resize(BLOCKS * BLOCK);
		for (int i = 0; i < BLOCKS * BLOCK; i++) {
			out[i] = AudioFrame(0, 0);
		}
		convolver.set_impulse(a, RATE);
		for (int blk = 0; blk < BLOCKS; blk++) {
			if (blk == switch_block) {
				convolver.set_impulse(b, RATE);
			}
			if (blk == switch_block + 10) {
				convolver.set_impulse(c, RATE); // During the fade: waits, and replaces nothing, as it is the newest.
			}
			convolver.process(input.ptr() + blk * BLOCK, out.ptr() + blk * BLOCK, BLOCK, 1.0f);
		}
		// Reference: a for all of it (fading in from 0), b from the switch with its history empty, fading in over 0.5 s
		// while a fades out; then c from the block after the fade ends.
		const int fade = (int)Math::round(AudioReverb::CROSSFADE_SECONDS * RATE);
		const int fade_blocks = (fade + BLOCK - 1) / BLOCK;
		const int c_block = switch_block + fade_blocks;
		auto conv = [&](const Ref<AudioReverbImpulse> &p_ir, int p_from_frame, int p_ch, LocalVector<float> &r_out) {
			r_out.resize(BLOCKS * BLOCK);
			for (int i = 0; i < BLOCKS * BLOCK; i++) {
				r_out[i] = 0;
			}
			const int frames = BLOCKS * BLOCK - p_from_frame;
			direct_convolve(input.ptr() + p_from_frame, frames, p_ir->get_channel(p_ch), IR_FRAMES, r_out.ptr() + p_from_frame);
		};
		LocalVector<float> ra, rb, rc;
		conv(a, 0, 0, ra);
		conv(b, switch_block * BLOCK, 0, rb);
		conv(c, c_block * BLOCK, 0, rc);
		float worst = 0.0f;
		for (int i = 0; i < BLOCKS * BLOCK; i++) {
			const int blk = i / BLOCK;
			float expected = 0.0f;
			if (blk < switch_block) {
				expected = ra[i] * MIN(1.0f, (float)i / fade);
			} else if (blk < c_block) {
				const float g = MIN(1.0f, (float)(i - switch_block * BLOCK) / fade);
				expected = rb[i] * g + ra[i] * (1.0f - g);
			} else {
				// From c's block: b has settled (b's fade ended at c_block), c fades in while b fades out.
				const float g = MIN(1.0f, (float)(i - c_block * BLOCK) / fade);
				expected = rc[i] * g + rb[i] * (1.0f - g);
			}
			worst = MAX(worst, Math::abs(out[i].left - expected));
		}
		CHECK(worst < 3e-4f);
	}

	TEST_CASE("[AudioReverb] A silent input costs nothing once the impulse response has rung out") {
		Ref<AudioReverbImpulse> impulse = make_impulse(2000, 3, 0.03f);
		AudioReverbConvolver convolver;
		convolver.set_impulse(impulse, RATE);
		LocalVector<float> input;
		input.resize(BLOCK);
		fill_noise(input.ptr(), BLOCK, 4, 0.5f);
		LocalVector<float> silence;
		silence.resize(BLOCK);
		for (int i = 0; i < BLOCK; i++) {
			silence[i] = 0.0f;
		}
		AudioFrame out[BLOCK];
		for (int i = 0; i < BLOCK; i++) {
			out[i] = AudioFrame(0, 0);
		}
		convolver.process(input.ptr(), out, BLOCK, 1.0f);
		// After as many silent blocks as the impulse response is long, the output is exactly zero.
		for (int b = 0; b < 12; b++) {
			for (int i = 0; i < BLOCK; i++) {
				out[i] = AudioFrame(0, 0);
			}
			convolver.process(silence.ptr(), out, BLOCK, 1.0f);
		}
		float peak = 0.0f;
		for (int i = 0; i < BLOCK; i++) {
			peak = MAX(peak, MAX(Math::abs(out[i].left), Math::abs(out[i].right)));
		}
		CHECK(peak == 0.0f);
	}

	TEST_CASE("[AudioReverb] A send settles to its gain over a quarter of a block") {
		AudioReverbSend send;
		AudioFrame buffer[BLOCK];
		float mix[BLOCK];
		for (int i = 0; i < BLOCK; i++) {
			buffer[i] = AudioFrame(1.0f, 0.0f);
			mix[i] = 0.0f;
		}
		send.process(buffer, BLOCK, 0.8f, mix);
		CHECK(mix[0] == doctest::Approx(0.4f)); // The first call starts at its target; 0.5 (L + R).
		CHECK(mix[BLOCK - 1] == doctest::Approx(0.4f));
		for (int i = 0; i < BLOCK; i++) {
			mix[i] = 0.0f;
		}
		send.process(buffer, BLOCK, 0.0f, mix);
		CHECK(mix[0] == doctest::Approx(0.4f));
		// A time constant is 128 frames: after 3 of them 5% is left.
		CHECK(mix[3 * 128] == doctest::Approx(0.4f * Math::exp(-3.0f)).epsilon(0.02f));
		CHECK(send.is_active());
	}

	TEST_CASE("[AudioReverb] A closed room gives the level and the decay Eyring's formula does") {
		BoxScene room;
		room.min = Vector3(-3, 0, -2.5f);
		room.max = Vector3(3, 3, 2.5f);
		room.absorption[0] = 0.2f;
		room.absorption[1] = 0.2f;
		room.absorption[2] = 0.2f;
		AudioReverb::QualitySettings quality = AudioReverb::get_quality_settings(AuSE::REVERB_QUALITY_HIGH);
		quality.paths = 600;
		const Vector3 listener(0.4f, 1.5f, -0.3f);
		AudioReverb::Accumulator acc = estimate(room, listener, quality);

		const double surface = 2.0 * (6.0 * 5.0 + 6.0 * 3.0 + 5.0 * 3.0);
		const double volume = 6.0 * 5.0 * 3.0;
		const double eyring_decay = AudioReverb::SPEED_OF_SOUND * surface * -std::log(1.0 - 0.2) / (4.0 * volume);
		const AudioReverb::Tail tail = AudioReverb::get_tail(acc);
		// The decay of the low band (the air takes a little off it).
		CHECK(tail.decay_rate[0] == doctest::Approx((float)eyring_decay).epsilon(0.15));

		// The energy that comes back, relative to the direct sound of the same source 1 m away: 16 pi / (S -ln(1 - a)).
		const double expected = 16.0 * Math::PI / (surface * -std::log(1.0 - 0.2));
		// The estimate's own sum plus its tail, as the synthesis uses it.
		AudioReverb::Impulse impulse;
		AudioReverb::synthesize(acc, RATE, 3.5f, 0, impulse);
		double energy = 0.0;
		for (uint32_t i = 0; i < impulse.left.size(); i++) {
			energy += (double)impulse.left[i] * impulse.left[i] + (double)impulse.right[i] * impulse.right[i];
		}
		energy *= 0.5; // Per ear.
		print_line(vformat("closed room: decay %f (Eyring %f), energy %f (expected %f), length %f s", tail.decay_rate[0], (float)eyring_decay, (float)energy, (float)expected, impulse.length_seconds));
		CHECK(energy == doctest::Approx((float)expected).epsilon(0.3));
		CHECK(impulse.length_seconds > 0.2f);
		CHECK(impulse.length_seconds < 1.5f);
	}

	TEST_CASE("[AudioReverb] A room with an opening decays faster than the same room closed") {
		BoxScene closed;
		closed.min = Vector3(-3, 0, -2.5f);
		closed.max = Vector3(3, 3, 2.5f);
		closed.absorption[0] = 0.1f;
		closed.absorption[1] = 0.1f;
		closed.absorption[2] = 0.1f;
		OpenBoxScene open;
		open.min = closed.min;
		open.max = closed.max;
		open.absorption[0] = 0.1f;
		open.absorption[1] = 0.1f;
		open.absorption[2] = 0.1f;
		AudioReverb::QualitySettings quality = AudioReverb::get_quality_settings(AuSE::REVERB_QUALITY_MEDIUM);
		quality.paths = 600;
		const Vector3 listener(0.0f, 1.5f, 0.0f);
		const AudioReverb::Tail tail_closed = AudioReverb::get_tail(estimate(closed, listener, quality));
		const AudioReverb::Tail tail_open = AudioReverb::get_tail(estimate(open, listener, quality));
		print_line(vformat("decay closed %f open %f", tail_closed.decay_rate[0], tail_open.decay_rate[0]));
		CHECK(tail_open.decay_rate[0] > tail_closed.decay_rate[0] * 1.15f);
	}

	TEST_CASE("[AudioReverb] The middle band has a decay of its own, and the impulse response carries it") {
		BoxScene room;
		room.min = Vector3(-3, 0, -2.5f);
		room.max = Vector3(3, 3, 2.5f);
		room.absorption[0] = 0.08f;
		room.absorption[1] = 0.5f;
		room.absorption[2] = 0.08f;
		AudioReverb::QualitySettings quality = AudioReverb::get_quality_settings(AuSE::REVERB_QUALITY_HIGH);
		quality.paths = 600;
		const AudioReverb::Accumulator acc = estimate(room, Vector3(0.4f, 1.5f, -0.3f), quality);
		const AudioReverb::Tail tail = AudioReverb::get_tail(acc);
		CHECK(tail.decay_rate[1] > tail.decay_rate[0] * 3.0f);
		CHECK(tail.decay_rate[1] > tail.decay_rate[2] * 2.0f);

		AudioReverb::Impulse impulse;
		AudioReverb::synthesize(acc, 48000, 2.0f, 1u, impulse);
		// The energy around a frequency (a band-pass: two of the occlusion low-passes for each edge), late over early.
		auto late_share = [&](float p_low_hz, float p_high_hz) {
			const AudioOcclusion::BiquadCoefficients low = AudioOcclusion::get_lowpass_coefficients(p_low_hz, 48000.0f);
			const AudioOcclusion::BiquadCoefficients high = AudioOcclusion::get_lowpass_coefficients(p_high_hz, 48000.0f);
			// The high-pass with the low one's poles.
			AudioOcclusion::BiquadCoefficients above = low;
			above.b0 = (1.0 - low.a1 + low.a2) * 0.25;
			above.b1 = -2.0 * above.b0;
			above.b2 = above.b0;
			double state[4][4] = {};
			double early = 0.0, late = 0.0;
			auto filter = [](const AudioOcclusion::BiquadCoefficients &c, double *s, double x) {
				const double y = c.b0 * x + c.b1 * s[0] + c.b2 * s[1] - c.a1 * s[2] - c.a2 * s[3];
				s[1] = s[0];
				s[0] = x;
				s[3] = s[2];
				s[2] = y;
				return y;
			};
			for (uint32_t i = 0; i < impulse.left.size(); i++) {
				double x = impulse.left[i];
				x = filter(high, state[1], filter(high, state[0], x));
				x = filter(above, state[3], filter(above, state[2], x));
				const float t = i / 48000.0f;
				if (t > 0.01f && t < 0.05f) {
					early += x * x;
				} else if (t > 0.2f && t < 0.3f) {
					late += x * x;
				}
			}
			return late / MAX(early, 1e-20);
		};
		const double mid = late_share(800.0f, 1200.0f);
		const double bass = late_share(100.0f, 250.0f);
		print_line(vformat("middle band absorbs most: late/early energy bass %f, middle %f", bass, mid));
		CHECK(mid < bass * 0.5);
	}

	TEST_CASE("[AudioReverb] The high band decays faster when its absorption is higher, and the air takes some too") {
		BoxScene room;
		room.min = Vector3(-4, 0, -4);
		room.max = Vector3(4, 4, 4);
		room.absorption[0] = 0.1f;
		room.absorption[1] = 0.1f;
		room.absorption[2] = 0.4f;
		AudioReverb::QualitySettings quality = AudioReverb::get_quality_settings(AuSE::REVERB_QUALITY_MEDIUM);
		quality.paths = 400;
		const AudioReverb::Tail tail = AudioReverb::get_tail(estimate(room, Vector3(0, 1.5f, 0), quality));
		CHECK(tail.decay_rate[2] > tail.decay_rate[0] * 2.5f);
	}

	TEST_CASE("[AudioReverb] Open ground gives a short faint ground reflection and no tail") {
		FloorScene floor;
		AudioReverb::QualitySettings quality = AudioReverb::get_quality_settings(AuSE::REVERB_QUALITY_MEDIUM);
		quality.paths = 400;
		AudioReverb::Accumulator acc = estimate(floor, Vector3(0, 1.7f, 0), quality);
		AudioReverb::Impulse impulse;
		AudioReverb::synthesize(acc, RATE, 2.0f, 0, impulse);
		double energy = 0.0;
		for (uint32_t i = 0; i < impulse.left.size(); i++) {
			energy += (double)impulse.left[i] * impulse.left[i];
		}
		// 0.5 (1 - a) / h^2 for a plane at height h, a little under a tenth of what a small room gives.
		CHECK(energy == doctest::Approx(0.5 * 0.8 / (1.7 * 1.7)).epsilon(0.25));
		CHECK(impulse.length_seconds < 0.15f);
	}

	TEST_CASE("[AudioReverb] The estimate is the same every time, and a similar one is recognised") {
		BoxScene room;
		room.min = Vector3(-3, 0, -2.5f);
		room.max = Vector3(3, 3, 2.5f);
		room.absorption[0] = 0.2f;
		room.absorption[1] = 0.2f;
		room.absorption[2] = 0.3f;
		AudioReverb::QualitySettings quality = AudioReverb::get_quality_settings(AuSE::REVERB_QUALITY_MEDIUM);
		const AudioReverb::Accumulator a = estimate(room, Vector3(0, 1.5f, 0), quality);
		const AudioReverb::Accumulator b = estimate(room, Vector3(0, 1.5f, 0), quality);
		AudioReverb::Impulse ia, ib;
		AudioReverb::synthesize(a, RATE, quality.max_seconds, 0, ia);
		AudioReverb::synthesize(b, RATE, quality.max_seconds, 0, ib);
		REQUIRE(ia.left.size() == ib.left.size());
		bool same = true;
		for (uint32_t i = 0; i < ia.left.size(); i++) {
			same = same && ia.left[i] == ib.left[i] && ia.right[i] == ib.right[i];
		}
		CHECK(same);
		CHECK(ia.summary.is_similar_to(ib.summary));
		// The ears are not the same noise.
		bool differ = false;
		for (uint32_t i = 0; i < 2000 && i < ia.left.size(); i++) {
			differ = differ || ia.left[i] != ia.right[i];
		}
		CHECK(differ);
		// A room that is twice as big is not similar.
		BoxScene big = room;
		big.min = Vector3(-6, 0, -5);
		big.max = Vector3(6, 6, 5);
		const AudioReverb::Accumulator c = estimate(big, Vector3(0, 1.5f, 0), quality);
		AudioReverb::Impulse ic;
		AudioReverb::synthesize(c, RATE, quality.max_seconds, 0, ic);
		CHECK(!ia.summary.is_similar_to(ic.summary));
		CHECK(ic.length_seconds > ia.length_seconds);
	}

	TEST_CASE("[AudioReverb] The impulse response in steps is the one made at once") {
		BoxScene room;
		room.min = Vector3(-3, 0, -2.5f);
		room.max = Vector3(3, 3, 2.5f);
		room.absorption[0] = 0.2f;
		room.absorption[1] = 0.2f;
		room.absorption[2] = 0.3f;
		AudioReverb::QualitySettings quality = AudioReverb::get_quality_settings(AuSE::REVERB_QUALITY_LOW);
		const AudioReverb::Accumulator acc = estimate(room, Vector3(0, 1.5f, 0), quality);
		AudioReverb::Impulse whole, stepped;
		AudioReverb::synthesize(acc, RATE, quality.max_seconds, 0, whole);
		AudioReverb::Synthesizer synthesizer;
		synthesizer.begin(acc, RATE, quality.max_seconds, 0, stepped);
		int steps = 0;
		while (!synthesizer.step(5000)) {
			steps++;
		}
		CHECK(steps > 2);
		REQUIRE(whole.left.size() == stepped.left.size());
		bool same = true;
		for (uint32_t i = 0; i < whole.left.size(); i++) {
			same = same && whole.left[i] == stepped.left[i] && whole.right[i] == stepped.right[i];
		}
		CHECK(same);
		// And the spectra in steps are the ones taken at once, on a convolution.
		Ref<AudioReverbImpulse> p1, p2;
		p1.instantiate();
		p2.instantiate();
		p1->set_samples(RATE, whole.left.ptr(), whole.right.ptr(), (int)whole.left.size());
		p2->set_samples(RATE, whole.left.ptr(), whole.right.ptr(), (int)whole.left.size());
		p1->prepare();
		while (!p2->prepare_step(7)) {
		}
		CHECK(p1->get_partition_count() == p2->get_partition_count());
		bool spectra_same = true;
		for (int i = 0; i < p1->get_partition_count() * AudioReverb::SPECTRUM_SIZE; i++) {
			spectra_same = spectra_same && p1->get_spectrum_re(1)[i] == p2->get_spectrum_re(1)[i] && p1->get_spectrum_im(0)[i] == p2->get_spectrum_im(0)[i];
		}
		CHECK(spectra_same);
	}

	TEST_CASE("[AudioReverb] Cost" * doctest::skip()) {
		BoxScene room;
		// A hall, so that the impulse responses are as long as they get.
		room.min = Vector3(-11, 0, -20);
		room.max = Vector3(11, 12, 20);
		room.absorption[0] = 0.06f;
		room.absorption[1] = 0.06f;
		room.absorption[2] = 0.1f;
		for (int q = 0; q < AuSE::REVERB_QUALITY_MAX; q++) {
			const AudioReverb::QualitySettings quality = AudioReverb::get_quality_settings((AuSE::ReverbQuality)q);
			const uint64_t t0 = OS::get_singleton()->get_ticks_usec();
			const AudioReverb::Accumulator acc = estimate(room, Vector3(0, 1.5f, 0), quality);
			const uint64_t t1 = OS::get_singleton()->get_ticks_usec();
			AudioReverb::Impulse impulse;
			AudioReverb::synthesize(acc, RATE, quality.max_seconds, 0, impulse);
			const uint64_t t2 = OS::get_singleton()->get_ticks_usec();
			Ref<AudioReverbImpulse> ir;
			ir.instantiate();
			ir->set_samples(RATE, impulse.left.ptr(), impulse.right.ptr(), (int)impulse.left.size());
			ir->prepare();
			const uint64_t t3 = OS::get_singleton()->get_ticks_usec();
			AudioReverbConvolver convolver;
			convolver.set_impulse(ir, RATE);
			LocalVector<float> input;
			input.resize(BLOCK);
			fill_noise(input.ptr(), BLOCK, 1, 0.5f);
			AudioFrame out[BLOCK];
			for (int i = 0; i < BLOCK; i++) {
				out[i] = AudioFrame(0, 0);
			}
			for (int b = 0; b < 8; b++) {
				convolver.process(input.ptr(), out, BLOCK, 1.0f);
			}
			const uint64_t t4 = OS::get_singleton()->get_ticks_usec();
			constexpr int BLOCKS = 200;
			for (int b = 0; b < BLOCKS; b++) {
				convolver.process(input.ptr(), out, BLOCK, 1.0f);
			}
			const uint64_t t5 = OS::get_singleton()->get_ticks_usec();
			print_line(vformat("quality %d: %d rays %d us, synthesis %d us (%f s of impulse response), spectra %d us, convolution %f us a block (%f%% of a core)", q, acc.rays, (int)(t1 - t0), (int)(t2 - t1), impulse.length_seconds, (int)(t3 - t2), (float)(t5 - t4) / BLOCKS, 100.0f * (float)(t5 - t4) / BLOCKS / (1e6f * BLOCK / RATE)));
		}
	}

	TEST_CASE("[AudioReverb] The reference run for the web driver") {
		// What webgpu_tests/web_audio/reverb_tests.js replays through ConvolverNode and GainNode: noise through a send
		// whose gain changes, the convolver with an impulse response, a second one that crossfades in at a block, and the
		// level. Stereo noise in so that the mono mix is exercised.
		constexpr int BLOCKS = 130;
		constexpr int IR_A = 24000;
		constexpr int IR_B = 36000;
		constexpr int SWITCH_BLOCK = 60;
		Ref<AudioReverbImpulse> a = make_impulse(IR_A, 41, 0.4f);
		Ref<AudioReverbImpulse> b = make_impulse(IR_B, 42, 0.7f);
		LocalVector<AudioFrame> input;
		input.resize(BLOCKS * BLOCK);
		for (int i = 0; i < BLOCKS * BLOCK; i++) {
			float pair[2] = {};
			fill_noise(pair, 2, 77u + i, 0.5f);
			// Content that comes and goes, so the tails ring out: sound for 40 blocks, then 20 of silence, and again.
			const int blk = i / BLOCK;
			const bool sounding = (blk % 60) < 40;
			input[i] = sounding ? AudioFrame(pair[0], pair[1]) : AudioFrame(0, 0);
		}
		LocalVector<float> send_gain;
		send_gain.resize(BLOCKS);
		for (int blk = 0; blk < BLOCKS; blk++) {
			send_gain[blk] = blk < 30 ? 1.0f : (blk < 50 ? 0.4f : (blk < 90 ? 0.9f : 0.2f));
		}
		const float level = 0.7f;

		AudioReverbSend send;
		AudioReverbConvolver convolver;
		convolver.set_impulse(a, RATE);
		LocalVector<AudioFrame> out;
		out.resize(BLOCKS * BLOCK);
		for (int i = 0; i < BLOCKS * BLOCK; i++) {
			out[i] = AudioFrame(0, 0);
		}
		float mix[BLOCK];
		for (int blk = 0; blk < BLOCKS; blk++) {
			if (blk == SWITCH_BLOCK) {
				convolver.set_impulse(b, RATE);
			}
			for (int i = 0; i < BLOCK; i++) {
				mix[i] = 0.0f;
			}
			send.process(input.ptr() + blk * BLOCK, BLOCK, send_gain[blk], mix);
			convolver.process(mix, out.ptr() + blk * BLOCK, BLOCK, level);
		}

		const String path = OS::get_singleton()->get_environment("GODOT_REVERB_REFERENCE");
		if (!path.is_empty()) {
			const String write = OS::get_singleton()->get_environment("GODOT_REVERB_REFERENCE_WRITE");
			const uint32_t total = BLOCKS * BLOCK;
			if (write == "1") {
				Ref<FileAccess> f = FileAccess::open(path, FileAccess::WRITE);
				REQUIRE(f.is_valid());
				const int32_t header[6] = { RATE, BLOCKS, BLOCK, IR_A, IR_B, SWITCH_BLOCK };
				f->store_buffer((const uint8_t *)(header), sizeof(int32_t) * (6));
				f->store_buffer((const uint8_t *)(&level), sizeof(float) * (1));
				f->store_buffer((const uint8_t *)(send_gain.ptr()), sizeof(float) * (BLOCKS));
				f->store_buffer((const uint8_t *)(a->get_channel(0)), sizeof(float) * (IR_A));
				f->store_buffer((const uint8_t *)(a->get_channel(1)), sizeof(float) * (IR_A));
				f->store_buffer((const uint8_t *)(b->get_channel(0)), sizeof(float) * (IR_B));
				f->store_buffer((const uint8_t *)(b->get_channel(1)), sizeof(float) * (IR_B));
				f->store_buffer((const uint8_t *)(input.ptr()), sizeof(AudioFrame) * (total));
				f->store_buffer((const uint8_t *)(out.ptr()), sizeof(AudioFrame) * (total));
				f->close();
			} else {
				Ref<FileAccess> f = FileAccess::open(path, FileAccess::READ);
				REQUIRE(f.is_valid());
				int32_t header[6] = {};
				REQUIRE(f->get_buffer((uint8_t *)(header), sizeof(int32_t) * (6)) == sizeof(int32_t) * (uint64_t)(6));
				REQUIRE(header[1] == BLOCKS);
				f->seek(sizeof(int32_t) * 6 + sizeof(float) * (1 + BLOCKS + 2 * IR_A + 2 * IR_B) + sizeof(AudioFrame) * total);
				LocalVector<AudioFrame> stored;
				stored.resize(total);
				REQUIRE(f->get_buffer((uint8_t *)(stored.ptr()), sizeof(AudioFrame) * (total)) == sizeof(AudioFrame) * (uint64_t)(total));
				float worst = 0;
				for (uint32_t i = 0; i < total; i++) {
					worst = MAX(worst, MAX(Math::abs(out[i].left - stored[i].left), Math::abs(out[i].right - stored[i].right)));
				}
				// The stored run came from another build: the same to float rounding.
				CHECK(worst < 1e-4f);
				f->close();
			}
		}
		// And the run does something: the tail rings after the sound stops, and ends with the impulse response.
		float tail_power = 0;
		for (int i = 42 * BLOCK; i < 46 * BLOCK; i++) {
			tail_power += out[i].left * out[i].left;
		}
		CHECK(tail_power > 1e-3f);
	}

	TEST_CASE("[AudioReverb] A room that sounds like the listener's folds into it, and one that does not keeps its own zone") {
		AudioReverb::QualitySettings quality = AudioReverb::get_quality_settings(AuSE::REVERB_QUALITY_MEDIUM);
		BoxScene living;
		living.min = Vector3(-3, 0, -2.5f);
		living.max = Vector3(3, 3, 2.5f);
		living.absorption[0] = 0.2f;
		living.absorption[1] = 0.2f;
		living.absorption[2] = 0.3f;
		AudioReverb::Impulse here, elsewhere_same, bathroom, hall;
		AudioReverb::synthesize(estimate(living, Vector3(0, 1.5f, 0), quality), RATE, quality.max_seconds, 0, here);
		// Another place in the same room.
		AudioReverb::synthesize(estimate(living, Vector3(2.2f, 1.2f, 1.6f), quality), RATE, quality.max_seconds, 1, elsewhere_same);
		// A tiled bathroom (hard walls, small).
		BoxScene tiled;
		tiled.min = Vector3(10, 0, -1.25f);
		tiled.max = Vector3(13, 2.5f, 1.25f);
		tiled.absorption[0] = 0.05f;
		tiled.absorption[1] = 0.05f;
		tiled.absorption[2] = 0.04f;
		AudioReverb::synthesize(estimate(tiled, Vector3(11.5f, 1.2f, 0), quality), RATE, quality.max_seconds, 1, bathroom);
		// A hall.
		BoxScene big;
		big.min = Vector3(-20, 0, 20);
		big.max = Vector3(-2, 8, 36);
		big.absorption[0] = 0.15f;
		big.absorption[1] = 0.15f;
		big.absorption[2] = 0.25f;
		AudioReverb::synthesize(estimate(big, Vector3(-10, 1.5f, 28), quality), RATE, quality.max_seconds, 1, hall);
		auto describe = [](const char *p_name, const AudioReverb::Summary &p_summary) {
			print_line(vformat("  %s: low %f %f %f %f dB decay %f; high %f %f %f %f dB decay %f", p_name, p_summary.level_db[0][0], p_summary.level_db[0][1], p_summary.level_db[0][2], p_summary.level_db[0][3], p_summary.decay_rate[0], p_summary.level_db[2][0], p_summary.level_db[2][1], p_summary.level_db[2][2], p_summary.level_db[2][3], p_summary.decay_rate[2]));
		};
		describe("here", here.summary);
		describe("same room elsewhere", elsewhere_same.summary);
		describe("bathroom", bathroom.summary);
		describe("hall", hall.summary);
		const bool strict_same = here.summary.is_similar_to(elsewhere_same.summary);
		const bool fold_same = here.summary.is_similar_to(elsewhere_same.summary, AudioReverb::ZONE_FOLD_DB, AudioReverb::ZONE_FOLD_RATE, AudioReverb::ZONE_FOLD_FIRST_WINDOW);
		const bool fold_bathroom = here.summary.is_similar_to(bathroom.summary, AudioReverb::ZONE_FOLD_DB, AudioReverb::ZONE_FOLD_RATE, AudioReverb::ZONE_FOLD_FIRST_WINDOW);
		const bool fold_hall = here.summary.is_similar_to(hall.summary, AudioReverb::ZONE_FOLD_DB, AudioReverb::ZONE_FOLD_RATE, AudioReverb::ZONE_FOLD_FIRST_WINDOW);
		print_line(vformat("zones: same room another place: strict %s, folded %s; bathroom folded %s (%f s against %f s); hall folded %s (%f s)", strict_same, fold_same, fold_bathroom, bathroom.length_seconds, here.length_seconds, fold_hall, hall.length_seconds));
		// Another place in the same room is the same zone as far as the ear can tell, and does not need an impulse response.
		CHECK(fold_same);
		CHECK(!fold_bathroom);
		CHECK(!fold_hall);
		// The tails are their own rooms': the bathroom rings longer than the soft room, the hall longer still.
		CHECK(bathroom.length_seconds > here.length_seconds);
		CHECK(hall.length_seconds > here.length_seconds);
	}

	TEST_CASE("[AudioReverb] A sound that moves to another zone fades out of the old one's mix as it fades into the new one's") {
		constexpr int BLOCKS = 12;
		AudioReverbZoneSend send;
		LocalVector<AudioFrame> input;
		input.resize(BLOCK);
		for (int i = 0; i < BLOCK; i++) {
			input[i] = AudioFrame(0.5f, 0.5f);
		}
		float mixes[AudioReverb::MAX_ZONES][BLOCK];
		float level[AudioReverb::MAX_ZONES][BLOCKS] = {};
		for (int blk = 0; blk < BLOCKS; blk++) {
			for (int z = 0; z < AudioReverb::MAX_ZONES; z++) {
				for (int i = 0; i < BLOCK; i++) {
					mixes[z][i] = 0.0f;
				}
			}
			const int zone = blk < 4 ? 0 : 2;
			send.process(input.ptr(), BLOCK, 1.0f, zone, 0.0f, [&](int p_zone) { return mixes[p_zone]; });
			for (int z = 0; z < AudioReverb::MAX_ZONES; z++) {
				level[z][blk] = mixes[z][BLOCK - 1];
			}
		}
		// Zone 0 has it at 0.5 until the move, then settles to 0; zone 2 is silent until the move, then settles to 0.5;
		// the others never hear it.
		CHECK(level[0][3] == doctest::Approx(0.5f));
		CHECK(level[2][3] == 0.0f);
		CHECK(level[0][5] < 0.1f);
		CHECK(level[2][5] > 0.4f);
		CHECK(level[0][BLOCKS - 1] < 1e-4f);
		CHECK(level[2][BLOCKS - 1] == doctest::Approx(0.5f));
		CHECK(level[1][5] == 0.0f);
		CHECK(level[3][5] == 0.0f);
	}

	TEST_CASE("[AudioReverb] A sound in another room also rings in the listener's room, at what reaches it") {
		constexpr int BLOCKS = 12;
		AudioReverbZoneSend send;
		LocalVector<AudioFrame> input;
		input.resize(BLOCK);
		for (int i = 0; i < BLOCK; i++) {
			input[i] = AudioFrame(0.5f, 0.5f);
		}
		float mixes[AudioReverb::MAX_ZONES][BLOCK];
		float level[AudioReverb::MAX_ZONES][BLOCKS] = {};
		for (int blk = 0; blk < BLOCKS; blk++) {
			for (int z = 0; z < AudioReverb::MAX_ZONES; z++) {
				for (int i = 0; i < BLOCK; i++) {
					mixes[z][i] = 0.0f;
				}
			}
			// In zone 2 (behind a wall) with 0.3 reaching the listener's room, then back in the listener's room, where the
			// listener send means nothing.
			const int zone = blk < 6 ? 2 : 0;
			send.process(input.ptr(), BLOCK, 1.0f, zone, 0.3f, [&](int p_zone) { return mixes[p_zone]; });
			for (int z = 0; z < AudioReverb::MAX_ZONES; z++) {
				level[z][blk] = mixes[z][BLOCK - 1];
			}
		}
		print_line(vformat("listener send: zone 0 %f, zone 2 %f while in zone 2; zone 0 %f, zone 2 %f after", level[0][5], level[2][5], level[0][BLOCKS - 1], level[2][BLOCKS - 1]));
		CHECK(level[2][5] == doctest::Approx(0.5f));
		CHECK(level[0][5] == doctest::Approx(0.15f));
		CHECK(level[1][5] == 0.0f);
		CHECK(level[0][BLOCKS - 1] == doctest::Approx(0.5f));
		CHECK(level[2][BLOCKS - 1] < 1e-4f);
		CHECK(AudioReverbZoneSend::get_target(0, 1.0f, 0, 0.3f) == 1.0f);
		CHECK(AudioReverbZoneSend::get_target(0, 1.0f, 1, 0.3f) == 0.3f);
		CHECK(AudioReverbZoneSend::get_target(3, 1.0f, 1, 0.3f) == 0.0f);
	}

	TEST_CASE("[AudioReverb] A sound seen through a door is in the room behind it; one across the listener's own room is not") {
		TwoRoomScene scene;
		const Vector3 listener(-2.0f, 1.6f, 0.0f);
		const Vector3 in_hall(8.0f, 1.5f, 0.0f);
		const Vector3 across_the_room(-3.4f, 1.2f, 1.9f);
		// Both can see the listener (the first through the door).
		REQUIRE(scene.visible(listener, in_hall));
		REQUIRE(scene.visible(listener, across_the_room));
		const int n = AudioReverb::LISTENER_PROBE_DIRECTIONS;
		const AudioReverb::RoomProbe room = AudioReverb::probe_room(scene, listener, n);
		const float hall = AudioReverb::get_shared_view(scene, room, in_hall);
		const float same = AudioReverb::get_shared_view(scene, room, across_the_room);
		// The listener standing in the hall, and a sound far across the hall.
		const Vector3 hall_listener(10.0f, 1.6f, 4.0f);
		const Vector3 across_the_hall(3.0f, 1.5f, -6.0f);
		REQUIRE(scene.visible(hall_listener, across_the_hall));
		const float hall_same = AudioReverb::get_shared_view(scene, AudioReverb::probe_room(scene, hall_listener, n), across_the_hall);
		// From the hall, the small room seen through the door.
		const Vector3 hall_door_listener(4.0f, 1.6f, 0.0f);
		const float small_from_hall = AudioReverb::get_shared_view(scene, AudioReverb::probe_room(scene, hall_door_listener, n), Vector3(-3.0f, 1.4f, 0.3f));
		print_line(vformat("doorway probe: the listener's room seen from the hall %f (aperture %f); across the small room %f; across the hall %f; the hall seen from the small room %f", hall, AudioReverb::get_aperture_gain(hall), same, hall_same, small_from_hall));
		CHECK(AudioReverb::is_other_room(hall));
		CHECK(!AudioReverb::is_other_room(same));
		CHECK(!AudioReverb::is_other_room(hall_same));
		CHECK(AudioReverb::is_other_room(small_from_hall));
		CHECK(AudioReverb::get_aperture_gain(hall) >= Math::sqrt(AudioReverb::ZONE_APERTURE_FLOOR) - 1e-6f);
		CHECK(AudioReverb::get_aperture_gain(hall) < Math::sqrt(AudioReverb::ZONE_DOORWAY_VISIBLE));
		// Open ground (the probe hits nothing) is one room.
		BoxScene nothing;
		nothing.min = Vector3(1000, 1000, 1000);
		nothing.max = Vector3(1001, 1001, 1001);
		CHECK(AudioReverb::get_shared_view(nothing, AudioReverb::probe_room(nothing, Vector3(), n), Vector3(5, 0, 0)) == 1.0f);
	}

	TEST_CASE("[AudioReverb] With more rooms than zones the loudest get zones and the others share the one that sounds most like theirs") {
		BoxScene living;
		living.min = Vector3(-3, 0, -2.5f);
		living.max = Vector3(3, 3, 2.5f);
		living.absorption[0] = 0.2f;
		living.absorption[1] = 0.2f;
		living.absorption[2] = 0.3f;
		BoxScene living_next_door = living;
		living_next_door.min = Vector3(7, 0, -2.4f);
		living_next_door.max = Vector3(13, 3, 2.6f);
		BoxScene tiled;
		tiled.min = Vector3(10, 0, -1.25f);
		tiled.max = Vector3(13, 2.5f, 1.25f);
		tiled.absorption[0] = 0.05f;
		tiled.absorption[1] = 0.05f;
		tiled.absorption[2] = 0.04f;
		BoxScene big;
		big.min = Vector3(-20, 0, 20);
		big.max = Vector3(-2, 8, 36);
		big.absorption[0] = 0.08f;
		big.absorption[1] = 0.08f;
		big.absorption[2] = 0.12f;
		const AudioReverb::RoomProbe here = AudioReverb::probe_room(living, Vector3(0, 1.5f, 0), AudioReverb::LISTENER_PROBE_DIRECTIONS);
		AudioReverb::ZoneGroup groups[3];
		groups[0].probe = AudioReverb::probe_room(living_next_door, Vector3(10.5f, 1.4f, 0.8f), AudioReverb::PROBE_DIRECTIONS);
		groups[1].probe = AudioReverb::probe_room(big, Vector3(-10, 1.5f, 28), AudioReverb::PROBE_DIRECTIONS);
		groups[2].probe = AudioReverb::probe_room(tiled, Vector3(11.5f, 1.2f, 0), AudioReverb::PROBE_DIRECTIONS);
		print_line(vformat("room probes: here %f m, decay %f %f; next door %f m, decay %f %f; hall %f m, decay %f %f; bathroom %f m, decay %f %f", here.mean_distance, here.decay_rate(0), here.decay_rate(2), groups[0].probe.mean_distance, groups[0].probe.decay_rate(0), groups[0].probe.decay_rate(2), groups[1].probe.mean_distance, groups[1].probe.decay_rate(0), groups[1].probe.decay_rate(2), groups[2].probe.mean_distance, groups[2].probe.decay_rate(0), groups[2].probe.decay_rate(2)));
		print_line(vformat("room differences: next door to here %f, hall to here %f, bathroom to here %f, bathroom to hall %f", groups[0].probe.difference(here), groups[1].probe.difference(here), groups[2].probe.difference(here), groups[2].probe.difference(groups[1].probe)));
		// A room like the listener's is nearly the same; the hall and the bathroom are not.
		CHECK(groups[0].probe.difference(here) < 0.3f);
		CHECK(groups[1].probe.difference(here) > 1.0f);
		CHECK(groups[2].probe.difference(here) > 1.0f);

		// One zone. The quiet room next door was found first (the old rule gave it the zone), the hall is the loudest.
		groups[0].loudness = 0.05f;
		groups[1].loudness = 1.0f;
		groups[2].loudness = 0.4f;
		int share[3] = {};
		AudioReverb::share_zones(groups, 3, 1, here, share);
		print_line(vformat("sharing one zone: next door %d, hall %d, bathroom %d", share[0], share[1], share[2]));
		CHECK(share[1] == 1);
		// The room like the listener's shares the listener's; the bathroom whichever is nearer in sound.
		CHECK(share[0] == -1);
		const bool bathroom_nearer_hall = groups[2].probe.difference(groups[1].probe) < groups[2].probe.difference(here);
		CHECK(share[2] == (bathroom_nearer_hall ? 1 : -1));

		// The bathroom held the zone: it keeps it until another room is more than ZONE_KEEP_BIAS times louder.
		groups[2].held = true;
		groups[2].loudness = 0.6f;
		AudioReverb::share_zones(groups, 3, 1, here, share);
		CHECK(share[2] == 2);
		groups[2].loudness = 0.4f;
		AudioReverb::share_zones(groups, 3, 1, here, share);
		CHECK(share[1] == 1);

		// Enough zones: every room its own.
		AudioReverb::share_zones(groups, 3, 3, here, share);
		CHECK(share[0] == 0);
		CHECK(share[1] == 1);
		CHECK(share[2] == 2);
	}

	TEST_CASE("[AudioReverb] A room that holds no sound: the listener's estimate already hears the hall through an open door") {
		// Follow-up c of design 3.9, measured rather than built: the paths from the listener go through the door, bounce in the
		// hall and count when they can see the listener, so the hall's tail is in the listener's room's impulse response.
		AudioReverb::QualitySettings quality = AudioReverb::get_quality_settings(AuSE::REVERB_QUALITY_MEDIUM);
		TwoRoomScene open_scene;
		TwoRoomScene shut_scene;
		shut_scene.door_open = false;
		const Vector3 listener(-1.2f, 1.6f, 0.0f);
		AudioReverb::Impulse open_impulse, shut_impulse;
		AudioReverb::synthesize(estimate(open_scene, listener, quality), RATE, quality.max_seconds, 0, open_impulse);
		AudioReverb::synthesize(estimate(shut_scene, listener, quality), RATE, quality.max_seconds, 0, shut_impulse);
		const AudioReverb::Summary &open = open_impulse.summary;
		const AudioReverb::Summary &shut = shut_impulse.summary;
		print_line(vformat("door open: low %f %f %f %f dB decay %f, %f s; shut: low %f %f %f %f dB decay %f, %f s", open.level_db[0][0], open.level_db[0][1], open.level_db[0][2], open.level_db[0][3], open.decay_rate[0], open_impulse.length_seconds, shut.level_db[0][0], shut.level_db[0][1], shut.level_db[0][2], shut.level_db[0][3], shut.decay_rate[0], shut_impulse.length_seconds));
		// The open door lets the hall's long tail in: a slower decay and a louder last window than the shut room's.
		CHECK(open.decay_rate[0] < shut.decay_rate[0]);
		CHECK(open.level_db[0][3] > shut.level_db[0][3]);
	}

	TEST_CASE("[AudioReverb] The zones reference run for the web driver") {
		// What webgpu_tests/web_audio/reverb_tests.js replays through the web driver's zones: two zones with an impulse
		// response each from the start, a sound that stays in zone 0 and one that starts there and moves to zone 1 at a block,
		// as the tracer puts a sound that goes into the next room, and the sum of the two convolvers' output. From the move on,
		// the moved sound also sends to zone 0 what reaches the listener's room (listen_gain, changing as it goes).
		constexpr int BLOCKS = 130;
		constexpr int IR_A = 24000;
		constexpr int IR_B = 36000;
		constexpr int MOVE_BLOCK = 60;
		Ref<AudioReverbImpulse> a = make_impulse(IR_A, 41, 0.4f);
		Ref<AudioReverbImpulse> b = make_impulse(IR_B, 42, 0.7f);
		LocalVector<AudioFrame> input[2];
		LocalVector<float> send_gain[2];
		LocalVector<float> listen_gain;
		listen_gain.resize(BLOCKS);
		for (int blk = 0; blk < BLOCKS; blk++) {
			listen_gain[blk] = blk < 80 ? 0.25f : (blk < 110 ? 0.1f : 0.4f);
		}
		for (int n = 0; n < 2; n++) {
			input[n].resize(BLOCKS * BLOCK);
			send_gain[n].resize(BLOCKS);
			for (int i = 0; i < BLOCKS * BLOCK; i++) {
				float pair[2] = {};
				fill_noise(pair, 2, 1000u * (n + 1) + i, 0.5f);
				const int blk = i / BLOCK;
				// Sound that comes and goes, at a different time for each, so the tails ring out.
				const bool sounding = ((blk + 25 * n) % 60) < 40;
				input[n][i] = sounding ? AudioFrame(pair[0], pair[1]) : AudioFrame(0, 0);
			}
			for (int blk = 0; blk < BLOCKS; blk++) {
				send_gain[n][blk] = n == 0 ? (blk < 40 ? 1.0f : 0.5f) : (blk < 50 ? 0.8f : (blk < 100 ? 0.3f : 0.9f));
			}
		}
		const float level = 0.7f;

		AudioReverbZoneSend sends[2];
		AudioReverbConvolver convolvers[2];
		convolvers[0].set_impulse(a, RATE);
		convolvers[1].set_impulse(b, RATE);
		LocalVector<AudioFrame> out;
		out.resize(BLOCKS * BLOCK);
		for (int i = 0; i < BLOCKS * BLOCK; i++) {
			out[i] = AudioFrame(0, 0);
		}
		float mix[2][BLOCK];
		for (int blk = 0; blk < BLOCKS; blk++) {
			for (int z = 0; z < 2; z++) {
				for (int i = 0; i < BLOCK; i++) {
					mix[z][i] = 0.0f;
				}
			}
			for (int n = 0; n < 2; n++) {
				const int zone = (n == 1 && blk >= MOVE_BLOCK) ? 1 : 0;
				sends[n].process(input[n].ptr() + blk * BLOCK, BLOCK, send_gain[n][blk], zone, n == 1 ? listen_gain[blk] : 0.0f, [&](int p_zone) { return mix[MIN(p_zone, 1)]; });
			}
			for (int z = 0; z < 2; z++) {
				convolvers[z].process(mix[z], out.ptr() + blk * BLOCK, BLOCK, level);
			}
		}

		const String path = OS::get_singleton()->get_environment("GODOT_REVERB_ZONES_REFERENCE");
		const uint32_t total = BLOCKS * BLOCK;
		if (!path.is_empty()) {
			const String write = OS::get_singleton()->get_environment("GODOT_REVERB_REFERENCE_WRITE");
			const int64_t before = sizeof(int32_t) * 6 + sizeof(float) * (1 + 3 * BLOCKS + 2 * IR_A + 2 * IR_B) + sizeof(AudioFrame) * total * 2;
			if (write == "1") {
				Ref<FileAccess> f = FileAccess::open(path, FileAccess::WRITE);
				REQUIRE(f.is_valid());
				const int32_t header[6] = { RATE, BLOCKS, BLOCK, IR_A, IR_B, MOVE_BLOCK };
				f->store_buffer((const uint8_t *)(header), sizeof(int32_t) * (6));
				f->store_buffer((const uint8_t *)(&level), sizeof(float) * (1));
				f->store_buffer((const uint8_t *)(send_gain[0].ptr()), sizeof(float) * (BLOCKS));
				f->store_buffer((const uint8_t *)(send_gain[1].ptr()), sizeof(float) * (BLOCKS));
				f->store_buffer((const uint8_t *)(listen_gain.ptr()), sizeof(float) * (BLOCKS));
				f->store_buffer((const uint8_t *)(a->get_channel(0)), sizeof(float) * (IR_A));
				f->store_buffer((const uint8_t *)(a->get_channel(1)), sizeof(float) * (IR_A));
				f->store_buffer((const uint8_t *)(b->get_channel(0)), sizeof(float) * (IR_B));
				f->store_buffer((const uint8_t *)(b->get_channel(1)), sizeof(float) * (IR_B));
				f->store_buffer((const uint8_t *)(input[0].ptr()), sizeof(AudioFrame) * (total));
				f->store_buffer((const uint8_t *)(input[1].ptr()), sizeof(AudioFrame) * (total));
				f->store_buffer((const uint8_t *)(out.ptr()), sizeof(AudioFrame) * (total));
				f->close();
			} else {
				Ref<FileAccess> f = FileAccess::open(path, FileAccess::READ);
				REQUIRE(f.is_valid());
				int32_t header[6] = {};
				REQUIRE(f->get_buffer((uint8_t *)(header), sizeof(int32_t) * (6)) == sizeof(int32_t) * (uint64_t)(6));
				REQUIRE(header[1] == BLOCKS);
				f->seek(before);
				LocalVector<AudioFrame> stored;
				stored.resize(total);
				REQUIRE(f->get_buffer((uint8_t *)(stored.ptr()), sizeof(AudioFrame) * (total)) == sizeof(AudioFrame) * (uint64_t)(total));
				float worst = 0;
				for (uint32_t i = 0; i < total; i++) {
					worst = MAX(worst, MAX(Math::abs(out[i].left - stored[i].left), Math::abs(out[i].right - stored[i].right)));
				}
				CHECK(worst < 1e-4f);
				f->close();
			}
		}
		// The run does something: the moved sound's tail rings in zone 1 after it stops sending there.
		float tail_power = 0;
		for (int i = 100 * BLOCK; i < 110 * BLOCK; i++) {
			tail_power += out[i].left * out[i].left;
		}
		CHECK(tail_power > 1e-3f);
	}
}

} // namespace TestAudioReverb
