/**************************************************************************/
/*  test_audio_occlusion.cpp                                              */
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
#include "tests/test_utils.h"

TEST_FORCE_LINK(test_audio_occlusion)

#include "core/io/file_access.h"
#include "core/io/resource_loader.h"
#include "core/os/os.h"
#include "servers/audio/acoustic_material.h"
#include "servers/audio/audio_occlusion.h"

#include <cmath>
#include <cstdio>

namespace TestAudioOcclusion {

static constexpr int RATE = 48000;
static constexpr int BLOCK = AudioOcclusion::RAMP_BLOCK_FRAMES;

static void fill_noise(AudioFrame *r_frames, int p_count, uint32_t p_seed) {
	uint32_t state = p_seed;
	for (int i = 0; i < p_count; i++) {
		for (int c = 0; c < 2; c++) {
			state = state * 1664525u + 1013904223u;
			r_frames[i][c] = ((int32_t)(state >> 8) - (1 << 23)) / (float)(1 << 23) * 0.5f;
		}
	}
}

// Power of the output over the input for a sine at p_hz, once the filter has settled, in the left channel.
static float sine_gain(float p_gain, float p_cutoff, float p_hz) {
	AudioOcclusionFilter filter;
	LocalVector<AudioFrame> block;
	block.resize(BLOCK);
	double in_power = 0.0;
	double out_power = 0.0;
	int index = 0;
	for (int b = 0; b < 12; b++) {
		for (int i = 0; i < BLOCK; i++, index++) {
			const float s = Math::sin(Math::TAU * p_hz * index / RATE);
			block[i] = AudioFrame(s, s);
		}
		LocalVector<AudioFrame> reference;
		reference.resize(BLOCK);
		for (int i = 0; i < BLOCK; i++) {
			reference[i] = block[i];
		}
		filter.process(block.ptr(), BLOCK, p_gain, p_cutoff, RATE);
		if (b >= 8) {
			for (int i = 0; i < BLOCK; i++) {
				in_power += reference[i].left * reference[i].left;
				out_power += block[i].left * block[i].left;
			}
		}
	}
	return (float)Math::sqrt(out_power / in_power);
}

// A scenario both the engine and the web driver run: what the filter does with noise as the tracer's result changes.
struct Scenario {
	static constexpr int BLOCKS = 20;
	struct Step {
		float gain;
		float cutoff;
		float low_gain;
	};
	Step steps[BLOCKS];
};

static Scenario make_scenario() {
	Scenario s;
	for (int b = 0; b < Scenario::BLOCKS; b++) {
		if (b < 2) {
			s.steps[b] = { 0.5f, 3000.0f, 1.0f };
		} else if (b < 8) {
			s.steps[b] = { 0.2f, 800.0f, 3.0f };
		} else if (b < 14) {
			s.steps[b] = { 0.9f, 6000.0f, 1.0f };
		} else if (b < 18) {
			s.steps[b] = { 1.0f, 0.0f, 1.0f }; // Takes no part: settles back to open.
		} else {
			s.steps[b] = { 0.6f, 1500.0f, 0.5f };
		}
	}
	return s;
}

TEST_SUITE("[AudioOcclusion]") {
	TEST_CASE("[AudioOcclusion] Rounding keeps a settled result equal to itself") {
		CHECK(AudioOcclusion::quantize_gain(0.5f) == 0.5f);
		CHECK(AudioOcclusion::quantize_gain(0.5f + 0.001f) == 0.5f);
		CHECK(AudioOcclusion::quantize_gain(1.7f) == 1.0f);
		CHECK(AudioOcclusion::quantize_gain(-0.3f) == 0.0f);
		const float c = AudioOcclusion::quantize_cutoff(1234.0f);
		CHECK(AudioOcclusion::quantize_cutoff(c) == doctest::Approx(c));
		CHECK(AudioOcclusion::quantize_cutoff(c * 1.001f) == doctest::Approx(c));
		// A sixteenth of an octave is 4.4%.
		CHECK(Math::abs(c / 1234.0f - 1.0f) < 0.03f);
		CHECK(AudioOcclusion::quantize_cutoff(1e6f) == AudioOcclusion::OPEN_CUTOFF_HZ);
		CHECK(AudioOcclusion::quantize_cutoff(1.0f) == AudioOcclusion::MIN_CUTOFF_HZ);
	}

	TEST_CASE("[AudioOcclusion] Rays combine: transmissions multiply, cutoffs cascade, rays average") {
		AudioOcclusion::RayAccumulator open;
		open.add_ray(1.0f, 0.0f);
		CHECK(open.get_gain() == 1.0f);
		CHECK(open.get_cutoff() == AudioOcclusion::OPEN_CUTOFF_HZ);

		// One ray through two walls of 0.5 and 1000 Hz: a quarter of the level, and two cascaded 1000 Hz filters cut
		// at 1000 / sqrt(2).
		AudioOcclusion::RayAccumulator walled;
		walled.add_ray(0.25f, AudioOcclusion::inverse_square_of_cutoff(1000.0f) * 2.0f);
		CHECK(walled.get_gain() == doctest::Approx(0.25f));
		CHECK(walled.get_cutoff() == doctest::Approx(1000.0f / Math::SQRT2).epsilon(1e-4));

		// Half the rays through one wall (0.4, 1000 Hz), half clear: 0.7 of the level.
		AudioOcclusion::RayAccumulator half;
		half.add_ray(0.4f, AudioOcclusion::inverse_square_of_cutoff(1000.0f));
		half.add_ray(1.0f, 0.0f);
		CHECK(half.get_gain() == doctest::Approx(0.7f));
		CHECK(half.get_cutoff() == doctest::Approx(1000.0f * Math::SQRT2).epsilon(1e-4));
	}

	TEST_CASE("[AudioOcclusion] The smoother falls quicker than it rises, and the first result is taken as it is") {
		AudioOcclusion::Smoother smoother;
		smoother.update(0.2f, 800.0f, 0.016f);
		CHECK(smoother.get_gain() == AudioOcclusion::quantize_gain(0.2f));
		CHECK(smoother.get_cutoff() == doctest::Approx(AudioOcclusion::quantize_cutoff(800.0f)));

		AudioOcclusion::Smoother falling;
		falling.update(1.0f, 20000.0f, 0.016f);
		AudioOcclusion::Smoother rising;
		rising.update(0.0f, 100.0f, 0.016f);
		for (int i = 0; i < 6; i++) {
			falling.update(0.0f, 100.0f, 0.016f);
			rising.update(1.0f, 20000.0f, 0.016f);
		}
		// 96 ms in: a fall of 60 ms time constant is most of the way, a rise of 150 ms is about half.
		CHECK(falling.gain < 0.3f);
		CHECK(rising.gain > 0.3f);
		CHECK(rising.gain < 0.6f);
		CHECK(1.0f - falling.gain > rising.gain);
		// Left alone it settles on the target.
		for (int i = 0; i < 300; i++) {
			falling.update(0.0f, 100.0f, 0.016f);
		}
		CHECK(falling.get_gain() == 0.0f);
		CHECK(falling.get_cutoff() == doctest::Approx(AudioOcclusion::quantize_cutoff(100.0f)));
	}

	TEST_CASE("[AudioOcclusion] A sound that takes no part is not touched and costs nothing") {
		AudioOcclusionFilter filter;
		LocalVector<AudioFrame> in;
		in.resize(BLOCK);
		fill_noise(in.ptr(), BLOCK, 3);
		LocalVector<AudioFrame> out;
		out.resize(BLOCK);
		for (int i = 0; i < BLOCK; i++) {
			out[i] = in[i];
		}
		filter.process(out.ptr(), BLOCK, 0.1f, 0.0f, RATE);
		CHECK_FALSE(filter.is_active());
		for (int i = 0; i < BLOCK; i++) {
			CHECK(out[i].left == in[i].left);
			CHECK(out[i].right == in[i].right);
		}
	}

	TEST_CASE("[AudioOcclusion] The filter is a Butterworth low-pass with the gain applied") {
		// -3 dB at the cutoff, and gain times the response of a second-order Butterworth (through the bilinear
		// transform) elsewhere.
		auto butterworth = [](float p_cutoff, float p_hz) {
			const float ratio = Math::tan(Math::PI * p_hz / RATE) / Math::tan(Math::PI * p_cutoff / RATE);
			return 1.0f / Math::sqrt(1.0f + ratio * ratio * ratio * ratio);
		};
		CHECK(sine_gain(1.0f, 2000.0f, 2000.0f) == doctest::Approx(Math::SQRT12).epsilon(0.01));
		CHECK(sine_gain(1.0f, 2000.0f, 200.0f) == doctest::Approx(butterworth(2000.0f, 200.0f)).epsilon(0.01));
		CHECK(sine_gain(1.0f, 1000.0f, 10000.0f) == doctest::Approx(butterworth(1000.0f, 10000.0f)).epsilon(0.02));
		CHECK(sine_gain(0.25f, 20000.0f, 440.0f) == doctest::Approx(0.25f * butterworth(20000.0f, 440.0f)).epsilon(0.01));
	}

	TEST_CASE("[AudioOcclusion] Gain and cutoff approach their targets over about a mix block") {
		AudioOcclusionFilter filter;
		LocalVector<AudioFrame> block;
		block.resize(BLOCK);
		// Starts at 1 and 20 kHz.
		for (AudioFrame &frame : block) {
			frame = AudioFrame(1, 1);
		}
		filter.process(block.ptr(), BLOCK, 1.0f, 20000.0f, RATE);
		for (AudioFrame &frame : block) {
			frame = AudioFrame(1, 1);
		}
		filter.process(block.ptr(), BLOCK, 0.0f, 20000.0f, RATE);
		// 4 time constants into the ramp the gain is within 2% of where it was going.
		CHECK(block[BLOCK - 1].left == doctest::Approx(Math::exp(-(float)(BLOCK - 1) / AudioOcclusion::RAMP_TIME_CONSTANT_FRAMES)).epsilon(0.01));
		CHECK(block[BLOCK - 1].left < 0.03f);
		CHECK(filter.get_current_gain() < 0.02f);
	}

	TEST_CASE("[AudioOcclusion] Acoustic materials clamp what they hold") {
		Ref<AcousticMaterial> material;
		material.instantiate();
		material->set_transmission(3.0f);
		CHECK(material->get_transmission() == 1.0f);
		material->set_cutoff_frequency(1.0f);
		CHECK(material->get_cutoff_frequency() == AudioOcclusion::MIN_CUTOFF_HZ);
	}

	TEST_CASE("[AudioOcclusion] Cost of a voice" * doctest::skip()) {
		// Run it by name to read the cost; a debug build is far slower than a release one.
		LocalVector<AudioFrame> block;
		block.resize(BLOCK);
		fill_noise(block.ptr(), BLOCK, 5);
		const int blocks = 4000;
		for (const bool moving : { false, true }) {
			AudioOcclusionFilter filter;
			const uint64_t start = OS::get_singleton()->get_ticks_usec();
			for (int b = 0; b < blocks; b++) {
				// Moving: a new target every block, as a source walking past a wall gives.
				const float cutoff = moving ? (b % 2 ? 900.0f : 2500.0f) : 1500.0f;
				filter.process(block.ptr(), BLOCK, 0.5f, cutoff, RATE);
			}
			const double per_block = (OS::get_singleton()->get_ticks_usec() - start) / (double)blocks;
			printf("occlusion filter, %s: %.2f us a block of %d frames (%.3f%% of a core)\n", moving ? "cutoff moving every block" : "settled", per_block, BLOCK, per_block / (BLOCK * 1e6 / RATE) * 100.0);
		}
	}

	TEST_CASE("[AudioOcclusion] The low shelf lets the bass through more than the rest") {
		// The level of a tone after the filter at settled parameters.
		auto level = [](float p_hz, float p_low_gain) {
			LocalVector<AudioFrame> tone;
			tone.resize(8 * BLOCK);
			for (int i = 0; i < 8 * BLOCK; i++) {
				const float v = 0.25f * Math::sin((float)Math::TAU * p_hz * i / RATE);
				tone[i] = AudioFrame(v, v);
			}
			AudioOcclusionFilter filter;
			filter.process(tone.ptr(), tone.size(), 0.5f, 8000.0f, RATE, p_low_gain);
			float peak = 0.0f;
			for (int i = 4 * BLOCK; i < 8 * BLOCK; i++) {
				peak = MAX(peak, Math::abs(tone[i].left));
			}
			return peak;
		};
		CHECK(level(60.0f, 3.0f) == doctest::Approx(3.0f * level(60.0f, 1.0f)).epsilon(0.05));
		CHECK(level(6000.0f, 3.0f) == doctest::Approx(level(6000.0f, 1.0f)).epsilon(0.05));
		CHECK(level(60.0f, 0.25f) == doctest::Approx(0.25f * level(60.0f, 1.0f)).epsilon(0.05));
		// The response the diffraction fit assumes is the filter's.
		for (float hz : { 125.0f, 500.0f, 2000.0f }) {
			CHECK(Math::sqrt(AudioOcclusion::get_low_shelf_power(hz, 3.0f)) == doctest::Approx(level(hz, 3.0f) / level(hz, 1.0f)).epsilon(0.05));
		}
		CHECK(AudioOcclusion::get_low_shelf_power(125.0f, 1.0f) == doctest::Approx(1.0f));
		CHECK(AudioOcclusion::quantize_low_gain(1.0f) == 1.0f);

		AudioOcclusion::RayAccumulator rays;
		rays.add_ray(0.3f, 0.0f);
		rays.add_ray(1.0f, 0.0f);
		CHECK(rays.get_low_gain() == 1.0f);
		AudioOcclusion::RayAccumulator bass;
		bass.add_ray(0.2f, 0.0f, 0.6f);
		bass.add_ray(1.0f, 0.0f, 1.0f);
		CHECK(bass.get_gain() == doctest::Approx(0.6f));
		CHECK(bass.get_low_gain() == doctest::Approx(0.8f / 0.6f));
		// Nothing but bass gets through: the middle is held where the shelf can still reach the bass.
		AudioOcclusion::RayAccumulator only_bass;
		only_bass.add_ray(0.0f, 0.0f, 0.5f);
		CHECK(only_bass.get_gain() * only_bass.get_low_gain() == doctest::Approx(0.5f));
	}

	TEST_CASE("[AudioOcclusion] A material saved with two bands has the third follow") {
		// A resource as the engine saved it before the third band.
		const String path = TestUtils::get_temp_path("old_acoustic_material.tres");
		{
			Ref<FileAccess> f = FileAccess::open(path, FileAccess::WRITE);
			REQUIRE(f.is_valid());
			f->store_string("[gd_resource type=\"AcousticMaterial\" format=3]\n\n[resource]\ntransmission = 0.1\ncutoff_frequency = 800.0\nabsorption = 0.03\nhigh_frequency_absorption = 0.05\n");
		}
		const Ref<AcousticMaterial> old = ResourceLoader::load(path, "AcousticMaterial", ResourceFormatLoader::CACHE_MODE_IGNORE);
		REQUIRE(old.is_valid());
		CHECK(old->get_low_frequency_transmission() < 0.0f);
		CHECK(old->get_mid_frequency_absorption() < 0.0f);
		CHECK(old->get_effective_low_transmission() == doctest::Approx(0.1f));
		CHECK(old->get_effective_mid_absorption() == doctest::Approx(0.03f));
		CHECK(old->get_high_frequency_absorption() == doctest::Approx(0.05f));
		old->set_low_frequency_transmission(0.7f);
		old->set_mid_frequency_absorption(0.6f);
		CHECK(old->get_effective_low_transmission() == doctest::Approx(0.7f));
		CHECK(old->get_effective_mid_absorption() == doctest::Approx(0.6f));
	}

	TEST_CASE("[AudioOcclusion] The reference run for the web driver") {
		const Scenario scenario = make_scenario();
		constexpr int TOTAL = Scenario::BLOCKS * BLOCK;
		LocalVector<AudioFrame> in;
		LocalVector<AudioFrame> out;
		in.resize(TOTAL);
		fill_noise(in.ptr(), TOTAL, 11);
		out.resize(TOTAL);
		for (int i = 0; i < TOTAL; i++) {
			out[i] = in[i];
		}
		AudioOcclusionFilter filter;
		for (int b = 0; b < Scenario::BLOCKS; b++) {
			filter.process(out.ptr() + b * BLOCK, BLOCK, scenario.steps[b].gain, scenario.steps[b].cutoff, RATE, scenario.steps[b].low_gain);
		}
		// webgpu_tests/web_audio/occlusion_reference.sh writes (GODOT_OCCLUSION_REFERENCE_WRITE=1) or checks the stored run.
		const String path = OS::get_singleton()->get_environment("GODOT_OCCLUSION_REFERENCE");
		if (!path.is_empty()) {
			const String write = OS::get_singleton()->get_environment("GODOT_OCCLUSION_REFERENCE_WRITE");
			if (write == "1") {
				Ref<FileAccess> f = FileAccess::open(path, FileAccess::WRITE);
				REQUIRE(f.is_valid());
				const int32_t header[3] = { RATE, Scenario::BLOCKS, BLOCK };
				f->store_buffer((const uint8_t *)(header), sizeof(int32_t) * (3));
				for (int b = 0; b < Scenario::BLOCKS; b++) {
					const float step[3] = { scenario.steps[b].gain, scenario.steps[b].cutoff, scenario.steps[b].low_gain };
					f->store_buffer((const uint8_t *)(step), sizeof(float) * (3));
				}
				f->store_buffer((const uint8_t *)(in.ptr()), sizeof(AudioFrame) * (TOTAL));
				f->store_buffer((const uint8_t *)(out.ptr()), sizeof(AudioFrame) * (TOTAL));
				f->close();
			} else {
				Ref<FileAccess> f = FileAccess::open(path, FileAccess::READ);
				REQUIRE(f.is_valid());
				int32_t header[3] = {};
				REQUIRE(f->get_buffer((uint8_t *)(header), sizeof(int32_t) * (3)) == sizeof(int32_t) * (uint64_t)(3));
				REQUIRE(header[1] == Scenario::BLOCKS);
				f->seek(sizeof(int32_t) * 3 + sizeof(float) * 3 * Scenario::BLOCKS + sizeof(AudioFrame) * TOTAL);
				LocalVector<AudioFrame> stored;
				stored.resize(TOTAL);
				REQUIRE(f->get_buffer((uint8_t *)(stored.ptr()), sizeof(AudioFrame) * (TOTAL)) == sizeof(AudioFrame) * (uint64_t)(TOTAL));
				float worst = 0;
				for (int i = 0; i < TOTAL; i++) {
					worst = MAX(worst, MAX(Math::abs(out[i].left - stored[i].left), Math::abs(out[i].right - stored[i].right)));
				}
				// The stored run came from another build: the same to float rounding.
				CHECK(worst < 1e-5f);
				f->close();
			}
		}
		// And the run does something: block 4 is much quieter and duller than its input.
		float in_power = 0, out_power = 0;
		for (int i = 4 * BLOCK; i < 5 * BLOCK; i++) {
			in_power += in[i].left * in[i].left;
			out_power += out[i].left * out[i].left;
		}
		CHECK(out_power < in_power * 0.1f);
	}
}

} // namespace TestAudioOcclusion
