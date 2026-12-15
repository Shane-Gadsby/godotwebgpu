/**************************************************************************/
/*  test_audio_hrtf.cpp                                                   */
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

TEST_FORCE_LINK(test_audio_hrtf)

#include "core/io/file_access.h"
#include "core/os/os.h"
#include "servers/audio/audio_hrtf.h"

#include <cmath>

namespace TestAudioHRTF {

// What a voice does with noise, for a list of directions at each quality: the scenario webgpu_tests/web_audio replays
// in the web driver's AudioWorklet, which has to give the same samples.
struct Scenario {
	static constexpr int BLOCKS = 12;
	static constexpr int FRAMES = AudioHRTFVoice::RAMP_FRAMES;
	static constexpr int RUNS = AuSE::HRTF_QUALITY_MAX;
	struct Step {
		Vector3 direction;
		bool enabled;
	};
	Step steps[BLOCKS];
};

static Scenario make_scenario() {
	Scenario s;
	// Starts dry, turns on at block 2, sweeps round the head, turns off at block 8, on again at 10.
	for (int b = 0; b < Scenario::BLOCKS; b++) {
		const float angle = b * 0.5f;
		s.steps[b].direction = Vector3(Math::sin(angle), 0.3f * Math::sin(angle * 0.7f), -Math::cos(angle));
		s.steps[b].enabled = (b >= 2 && b < 8) || b >= 10;
	}
	return s;
}

static void fill_noise(AudioFrame *r_frames, int p_count, uint32_t p_seed) {
	uint32_t state = p_seed;
	for (int i = 0; i < p_count; i++) {
		for (int c = 0; c < 2; c++) {
			state = state * 1664525u + 1013904223u;
			r_frames[i][c] = ((int32_t)(state >> 8) - (1 << 23)) / (float)(1 << 23) * 0.5f;
		}
	}
}

TEST_SUITE("[AudioHRTF]") {
	TEST_CASE("[AudioHRTF] The built-in set") {
		Ref<AudioHRTFSet> set = AudioHRTFSet::create_builtin(48000);
		REQUIRE(set.is_valid());
		CHECK(set->get_rate() == 48000);
		CHECK(set->get_taps() == 128);
		CHECK(set->get_direction_count() > 300);

		AudioHRTFSet::Filter left, right, front, back;
		set->get_filter_for_quality(Vector3(-1, 0, 0), AuSE::HRTF_QUALITY_HIGH, left);
		set->get_filter_for_quality(Vector3(1, 0, 0), AuSE::HRTF_QUALITY_HIGH, right);
		set->get_filter_for_quality(Vector3(0, 0, -1), AuSE::HRTF_QUALITY_HIGH, front);
		set->get_filter_for_quality(Vector3(0, 0, 1), AuSE::HRTF_QUALITY_HIGH, back);

		auto energy = [](const AudioHRTFSet::Filter &p_f, int p_ear) {
			double e = 0;
			for (int k = 0; k < p_f.tap_count; k++) {
				e += (double)p_f.taps[p_ear][k] * p_f.taps[p_ear][k];
			}
			return e;
		};
		// A source on the left is louder in the left ear and reaches the right ear later, and the other way round.
		CHECK(energy(left, 0) > 2.0 * energy(left, 1));
		CHECK(energy(right, 1) > 2.0 * energy(right, 0));
		CHECK(left.delay[0] == doctest::Approx(0.0f).epsilon(0.01));
		CHECK(left.delay[1] > 20.0f);
		CHECK(left.delay[1] < 40.0f); // 0.4 to 0.8 ms
		CHECK(right.delay[1] == doctest::Approx(0.0f).epsilon(0.01));
		CHECK(right.delay[0] > 20.0f);
		// Straight ahead and behind, the ears match to within a sample of delay and a few dB.
		CHECK(Math::abs(front.delay[0] - front.delay[1]) < 1.5f);
		CHECK(Math::abs(back.delay[0] - back.delay[1]) < 1.5f);
		CHECK(energy(front, 0) == doctest::Approx(energy(front, 1)).epsilon(0.3));
		// The level is about that of a constant-power pan: 0.5 an ear on average over the sphere.
		double total = 0;
		int count = 0;
		for (int i = 0; i < 200; i++) {
			const float az = i * 2.399963f;
			const float el = Math::asin(1.0f - 2.0f * (i + 0.5f) / 200.0f);
			AudioHRTFSet::Filter f;
			set->get_filter_for_quality(Vector3(Math::sin(az) * Math::cos(el), Math::sin(el), -Math::cos(az) * Math::cos(el)), AuSE::HRTF_QUALITY_HIGH, f);
			total += energy(f, 0) + energy(f, 1);
			count += 2;
		}
		CHECK(total / count == doctest::Approx(0.5).epsilon(0.15));
	}

	TEST_CASE("[AudioHRTF] Other rates keep the filters' gain and delay in time") {
		Ref<AudioHRTFSet> a = AudioHRTFSet::create_builtin(48000);
		Ref<AudioHRTFSet> b = AudioHRTFSet::create_builtin(44100);
		Ref<AudioHRTFSet> c = AudioHRTFSet::create_builtin(96000);
		REQUIRE(a.is_valid());
		REQUIRE(b.is_valid());
		REQUIRE(c.is_valid());
		CHECK(b->get_taps() == 126); // 118 and the 8 samples of lead
		CHECK(c->get_taps() == 256);
		const Vector3 direction = Vector3(-0.6f, 0.2f, -0.5f).normalized();
		AudioHRTFSet::Filter fa, fb, fc;
		a->get_filter(direction, a->get_taps(), true, fa);
		b->get_filter(direction, b->get_taps(), true, fb);
		c->get_filter(direction, c->get_taps(), true, fc);
		for (int e = 0; e < 2; e++) {
			double sa = 0, sb = 0, sc = 0;
			for (int k = 0; k < fa.tap_count; k++) {
				sa += fa.taps[e][k];
			}
			for (int k = 0; k < fb.tap_count; k++) {
				sb += fb.taps[e][k];
			}
			for (int k = 0; k < fc.tap_count; k++) {
				sc += fc.taps[e][k];
			}
			// DC gain is the same at every rate.
			CHECK(sb == doctest::Approx(sa).epsilon(0.03));
			CHECK(sc == doctest::Approx(sa).epsilon(0.03));
			CHECK(fb.delay[e] == doctest::Approx(fa.delay[e] * 44100.0 / 48000.0).epsilon(0.01).scale(1.0));
			// And the energy: the lead keeps the part of the reconstruction before the first tap.
			double ea = 0, eb = 0, ec = 0;
			for (int k = 0; k < fa.tap_count; k++) {
				ea += (double)fa.taps[e][k] * fa.taps[e][k];
			}
			for (int k = 0; k < fb.tap_count; k++) {
				eb += (double)fb.taps[e][k] * fb.taps[e][k];
			}
			for (int k = 0; k < fc.tap_count; k++) {
				ec += (double)fc.taps[e][k] * fc.taps[e][k];
			}
			// A filter's energy in samples falls with the rate it is sampled at, its response does not.
			CHECK(eb * 44100.0 / 48000.0 == doctest::Approx(ea).epsilon(0.05));
			CHECK(ec * 2.0 == doctest::Approx(ea).epsilon(0.05));
			CHECK(fc.delay[e] == doctest::Approx(fa.delay[e] * 2.0).epsilon(0.01).scale(1.0));
		}
	}

	TEST_CASE("[AudioHRTF] A voice's impulse response is the filter, delayed by the interaural time") {
		Ref<AudioHRTFSet> set = AudioHRTFSet::create_builtin(48000);
		AudioHRTFVoice voice;
		const Vector3 direction = Vector3(-1, 0, 0);
		voice.set_target(**set, direction, AuSE::HRTF_QUALITY_HIGH, true);
		constexpr int FRAMES = 512;
		AudioFrame in[FRAMES] = {};
		AudioFrame out[FRAMES];
		in[0] = AudioFrame(1, 1);
		voice.process(in, out, FRAMES);

		AudioHRTFSet::Filter filter;
		set->get_filter_for_quality(direction, AuSE::HRTF_QUALITY_HIGH, filter);
		// The right ear's delay is fractional: the response is the filter delayed by linear interpolation.
		const int whole = (int)filter.delay[1];
		const float frac = filter.delay[1] - whole;
		for (int k = 0; k < filter.tap_count; k++) {
			CHECK(out[k].left == doctest::Approx(filter.taps[0][k]).epsilon(1e-4).scale(0.05));
			// out = sum over taps h[j] * delayed_impulse[k - j]: delayed impulse is (1 - frac) at `whole` and frac at `whole + 1`.
			double ref = 0.0;
			for (int j = 0; j < filter.tap_count; j++) {
				const int n = k - j;
				const float x = n == whole ? 1.0f - frac : (n == whole + 1 ? frac : 0.0f);
				ref += (double)filter.taps[1][j] * x;
			}
			CHECK(out[k].right == doctest::Approx((float)ref).epsilon(1e-4).scale(0.05));
		}
	}

	TEST_CASE("[AudioHRTF] A disabled voice is transparent, and turning on and off fades over a block") {
		Ref<AudioHRTFSet> set = AudioHRTFSet::create_builtin(48000);
		AudioHRTFVoice voice;
		constexpr int FRAMES = AudioHRTFVoice::RAMP_FRAMES;
		AudioFrame in[FRAMES * 4];
		AudioFrame out[FRAMES * 4];
		fill_noise(in, FRAMES * 4, 1);
		voice.set_target(**set, Vector3(0, 0, -1), AuSE::HRTF_QUALITY_MEDIUM, false);
		voice.process(in, out, FRAMES);
		for (int i = 0; i < FRAMES; i++) {
			CHECK(out[i].left == in[i].left);
			CHECK(out[i].right == in[i].right);
		}
		// On: the first block fades from the dry signal to the filtered one, the second is all filtered.
		voice.set_target(**set, Vector3(-1, 0, 0), AuSE::HRTF_QUALITY_MEDIUM, true);
		voice.process(in + FRAMES, out + FRAMES, FRAMES);
		CHECK(out[FRAMES].left == doctest::Approx(in[FRAMES].left).epsilon(1e-6).scale(1.0));
		CHECK(out[FRAMES].right == doctest::Approx(in[FRAMES].right).epsilon(1e-6).scale(1.0));
		CHECK(voice.is_enabled());
		voice.set_target(**set, Vector3(-1, 0, 0), AuSE::HRTF_QUALITY_MEDIUM, false);
		voice.process(in + 2 * FRAMES, out + 2 * FRAMES, FRAMES);
		// Faded out: the next block is the dry signal again, exactly, and the voice is idle.
		voice.process(in + 3 * FRAMES, out + 3 * FRAMES, FRAMES);
		for (int i = 0; i < FRAMES; i++) {
			CHECK(out[3 * FRAMES + i].left == in[3 * FRAMES + i].left);
		}
		CHECK_FALSE(voice.is_active());
	}

	TEST_CASE("[AudioHRTF] A moving source makes no jumps") {
		Ref<AudioHRTFSet> set = AudioHRTFSet::create_builtin(48000);
		AudioHRTFVoice voice;
		constexpr int BLOCKS = 40;
		constexpr int FRAMES = AudioHRTFVoice::RAMP_FRAMES;
		AudioFrame in[FRAMES];
		AudioFrame out[FRAMES];
		// A 300 Hz tone, circling the head once in the run.
		float previous_left = 0, previous_right = 0;
		float worst = 0;
		int n = 0;
		for (int b = 0; b < BLOCKS; b++) {
			for (int i = 0; i < FRAMES; i++, n++) {
				const float v = 0.5f * Math::sin(Math::TAU * 300.0f * n / 48000.0f);
				in[i] = AudioFrame(v, v);
			}
			const float angle = Math::TAU * b / BLOCKS;
			voice.set_target(**set, Vector3(Math::sin(angle), 0, -Math::cos(angle)), AuSE::HRTF_QUALITY_HIGH, true);
			voice.process(in, out, FRAMES);
			for (int i = 0; i < FRAMES; i++) {
				if (b > 0 || i > 0) {
					worst = MAX(worst, MAX(Math::abs(out[i].left - previous_left), Math::abs(out[i].right - previous_right)));
				}
				previous_left = out[i].left;
				previous_right = out[i].right;
			}
		}
		// A 300 Hz tone of amplitude 0.5 moves at most 0.5 * 2 pi * 300 / 48000 = 0.02 a sample, times the filter gain.
		CHECK(worst < 0.08f);
	}

	// Not run by default (doctest --no-skip, or --test-case="*Cost of a voice*"): what one voice costs a block of the mixer.
	TEST_CASE("[AudioHRTF] Cost of a voice" * doctest::skip()) {
		Ref<AudioHRTFSet> set = AudioHRTFSet::create_builtin(48000);
		constexpr int FRAMES = AudioHRTFVoice::RAMP_FRAMES;
		constexpr int BLOCKS = 4000;
		AudioFrame in[FRAMES];
		AudioFrame out[FRAMES];
		fill_noise(in, FRAMES, 3);
		const char *names[] = { "low (48 taps, nearest)", "medium (96 taps, blended)", "high (128 taps, blended)" };
		for (int q = 0; q < AuSE::HRTF_QUALITY_MAX; q++) {
			for (int moving = 0; moving < 2; moving++) {
				AudioHRTFVoice voice;
				voice.set_target(**set, Vector3(-1, 0, 0), (AuSE::HRTFQuality)q, true);
				voice.process(in, out, FRAMES);
				const uint64_t start = OS::get_singleton()->get_ticks_usec();
				for (int b = 0; b < BLOCKS; b++) {
					if (moving) {
						const float angle = b * 0.05f;
						voice.set_target(**set, Vector3(Math::sin(angle), 0, -Math::cos(angle)), (AuSE::HRTFQuality)q, true);
					}
					voice.process(in, out, FRAMES);
				}
				const double per_block = (OS::get_singleton()->get_ticks_usec() - start) / (double)BLOCKS;
				const double block_time = FRAMES / 48000.0 * 1e6;
				print_line(vformat("HRTF %s, %s: %.1f us a block, %.2f%% of one core a voice, %d voices fill 10%%", names[q], moving ? "moving" : "static", per_block, per_block / block_time * 100.0, (int)(0.1 * block_time / per_block)));
			}
		}
	}

	TEST_CASE("[AudioHRTF] The reference run for the web driver") {
		Ref<AudioHRTFSet> set = AudioHRTFSet::create_builtin(48000);
		const Scenario scenario = make_scenario();
		constexpr int TOTAL = Scenario::BLOCKS * Scenario::FRAMES;
		LocalVector<AudioFrame> in;
		LocalVector<AudioFrame> out[Scenario::RUNS];
		in.resize(TOTAL);
		fill_noise(in.ptr(), TOTAL, 7);
		for (int run = 0; run < Scenario::RUNS; run++) {
			out[run].resize(TOTAL);
			AudioHRTFVoice voice;
			for (int b = 0; b < Scenario::BLOCKS; b++) {
				const Scenario::Step &step = scenario.steps[b];
				voice.set_target(**set, step.direction, (AuSE::HRTFQuality)run, step.enabled);
				voice.process(in.ptr() + b * Scenario::FRAMES, out[run].ptr() + b * Scenario::FRAMES, Scenario::FRAMES);
			}
		}
		// webgpu_tests/web_audio/hrtf_reference.sh writes (GODOT_HRTF_REFERENCE_WRITE=1) or checks the stored run.
		const String path = OS::get_singleton()->get_environment("GODOT_HRTF_REFERENCE");
		if (!path.is_empty()) {
			const String write = OS::get_singleton()->get_environment("GODOT_HRTF_REFERENCE_WRITE");
			if (write == "1") {
				Ref<FileAccess> f = FileAccess::open(path, FileAccess::WRITE);
				REQUIRE(f.is_valid());
				const int32_t header[4] = { 48000, Scenario::BLOCKS, Scenario::FRAMES, Scenario::RUNS };
				f->store_buffer((const uint8_t *)header, sizeof(header));
				for (int b = 0; b < Scenario::BLOCKS; b++) {
					const Vector3 &direction = scenario.steps[b].direction;
					const float step[4] = { (float)direction.x, (float)direction.y, (float)direction.z, scenario.steps[b].enabled ? 1.0f : 0.0f };
					f->store_buffer((const uint8_t *)step, sizeof(step));
				}
				f->store_buffer((const uint8_t *)in.ptr(), sizeof(AudioFrame) * TOTAL);
				for (int run = 0; run < Scenario::RUNS; run++) {
					f->store_buffer((const uint8_t *)out[run].ptr(), sizeof(AudioFrame) * TOTAL);
				}
			} else {
				Ref<FileAccess> f = FileAccess::open(path, FileAccess::READ);
				REQUIRE(f.is_valid());
				int32_t header[4] = {};
				REQUIRE(f->get_buffer((uint8_t *)header, sizeof(header)) == sizeof(header));
				REQUIRE(header[1] == Scenario::BLOCKS);
				REQUIRE(header[3] == Scenario::RUNS);
				f->seek(sizeof(int32_t) * 4 + sizeof(float) * 4 * Scenario::BLOCKS + sizeof(AudioFrame) * TOTAL);
				for (int run = 0; run < Scenario::RUNS; run++) {
					LocalVector<AudioFrame> stored;
					stored.resize(TOTAL);
					REQUIRE(f->get_buffer((uint8_t *)stored.ptr(), sizeof(AudioFrame) * TOTAL) == sizeof(AudioFrame) * TOTAL);
					float worst = 0;
					for (int i = 0; i < TOTAL; i++) {
						worst = MAX(worst, MAX(Math::abs(out[run][i].left - stored[i].left), Math::abs(out[run][i].right - stored[i].right)));
					}
					// The stored run came from another build: the same to float rounding.
					CHECK(worst < 1e-4f);
				}
			}
		}
		// And the run does something: the filtered blocks are not the dry ones.
		float difference = 0;
		for (int i = 4 * Scenario::FRAMES; i < 5 * Scenario::FRAMES; i++) {
			difference = MAX(difference, Math::abs(out[AuSE::HRTF_QUALITY_HIGH][i].left - in[i].left));
		}
		CHECK(difference > 0.05f);
	}
}

} // namespace TestAudioHRTF
