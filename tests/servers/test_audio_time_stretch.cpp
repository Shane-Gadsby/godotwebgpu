/**************************************************************************/
/*  test_audio_time_stretch.cpp                                           */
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

TEST_FORCE_LINK(test_audio_time_stretch)

#include "core/os/os.h"
#include "scene/gui/video_stream_player.h"
#include "servers/audio/audio_time_stretch.h"

#include <cmath>

namespace TestAudioTimeStretch {

static constexpr int RATE = 48000;

// A signal the stretch pulls from, and how much of it has been pulled.
struct Source {
	enum Kind {
		SINE,
		VOICE, // a 130 Hz tone with its first harmonics, and a slow tremolo
	};
	Kind kind = SINE;
	double hz = 440.0;
	int64_t position = 0;

	static float voice_at(int64_t p_index, double p_hz) {
		double s = 0.0;
		for (int h = 1; h <= 6; h++) {
			s += Math::sin(Math::TAU * p_hz * h * p_index / RATE) / h;
		}
		return (float)(s * (0.7 + 0.3 * Math::sin(Math::TAU * 4.0 * p_index / RATE)) * 0.4);
	}

	static int pull(void *p_udata, AudioFrame *r_dest, int p_frames) {
		Source *self = static_cast<Source *>(p_udata);
		for (int i = 0; i < p_frames; i++) {
			const int64_t index = self->position + i;
			const float s = self->kind == SINE ? (float)Math::sin(Math::TAU * self->hz * index / RATE) * 0.5f : voice_at(index, self->hz);
			r_dest[i] = AudioFrame(s, s);
		}
		self->position += p_frames;
		return p_frames;
	}
};

// Runs the stretch for `p_seconds` of output in blocks of 512 and returns the output (left channel), as a flat array.
static LocalVector<float> run(AudioTimeStretch &p_stretch, Source &p_source, double p_rate, double p_seconds) {
	p_stretch.setup(RATE);
	p_stretch.set_rate(p_rate);
	LocalVector<float> out;
	LocalVector<AudioFrame> block;
	block.resize(512);
	const int blocks = (int)(p_seconds * RATE / 512);
	for (int b = 0; b < blocks; b++) {
		p_stretch.process(block.ptr(), 512, Source::pull, &p_source);
		for (int i = 0; i < 512; i++) {
			out.push_back(block[i].left);
		}
	}
	return out;
}

// The frequency of a sine, from the spacing of its upward zero crossings, over the settled part.
static double crossing_hz(const LocalVector<float> &p_samples, int p_from, int p_to) {
	double first = -1.0, last = -1.0;
	int count = 0;
	for (int i = MAX(p_from, 1); i < p_to; i++) {
		if (p_samples[i - 1] < 0.0f && p_samples[i] >= 0.0f) {
			const double t = i - 1 + (0.0 - p_samples[i - 1]) / (double)(p_samples[i] - p_samples[i - 1]);
			if (first < 0.0) {
				first = t;
			}
			last = t;
			count++;
		}
	}
	return count > 1 ? (count - 1) * (double)RATE / (last - first) : 0.0;
}

// Power of the signal at one frequency (Goertzel), over the settled part.
static double power_at(const LocalVector<float> &p_samples, int p_from, int p_to, double p_hz) {
	const double w = Math::TAU * p_hz / RATE;
	const double coeff = 2.0 * Math::cos(w);
	double s1 = 0.0, s2 = 0.0;
	for (int i = p_from; i < p_to; i++) {
		const double s0 = p_samples[i] + coeff * s1 - s2;
		s2 = s1;
		s1 = s0;
	}
	return (s1 * s1 + s2 * s2 - coeff * s1 * s2) / (double)(p_to - p_from);
}

// What a player without the stretch does: reads the source at `p_rate` frames per output frame, so the pitch follows.
static LocalVector<float> plain_resample(Source &p_source, double p_rate, double p_seconds) {
	LocalVector<float> out;
	const int frames = (int)(p_seconds * RATE);
	for (int i = 0; i < frames; i++) {
		const double pos = i * p_rate;
		out.push_back((float)Math::sin(Math::TAU * p_source.hz * pos / RATE) * 0.5f);
	}
	return out;
}

TEST_SUITE("[AudioTimeStretch]") {
	TEST_CASE("[AudioTimeStretch] A sine keeps its pitch at other speeds") {
		for (const double rate : { 0.5, 0.75, 1.5, 2.0, 3.0 }) {
			AudioTimeStretch stretch;
			Source source;
			const LocalVector<float> out = run(stretch, source, rate, 2.0);
			const double hz = crossing_hz(out, 12000, (int)out.size() - 2000);
			CAPTURE(rate);
			CHECK(hz == doctest::Approx(440.0).epsilon(0.02));
		}
	}

	TEST_CASE("[AudioTimeStretch] The check can tell a pitch that follows the speed") {
		Source source;
		for (const double rate : { 0.5, 1.5, 2.0 }) {
			const LocalVector<float> out = plain_resample(source, rate, 2.0);
			const double hz = crossing_hz(out, 12000, (int)out.size() - 2000);
			CAPTURE(rate);
			CHECK(hz == doctest::Approx(440.0 * rate).epsilon(0.01));
			CHECK(Math::abs(hz - 440.0) > 40.0);
		}
	}

	TEST_CASE("[AudioTimeStretch] A tone with harmonics and a tremolo keeps its fundamental") {
		for (const double rate : { 0.5, 1.5, 2.0 }) {
			AudioTimeStretch stretch;
			Source source;
			source.kind = Source::VOICE;
			source.hz = 130.0;
			const LocalVector<float> out = run(stretch, source, rate, 3.0);
			const int from = 12000, to = (int)out.size() - 2000;
			double best_hz = 0.0, best = 0.0;
			for (double hz = 100.0; hz <= 300.0; hz += 0.5) {
				const double p = power_at(out, from, to, hz);
				if (p > best) {
					best = p;
					best_hz = hz;
				}
			}
			CAPTURE(rate);
			CHECK(best_hz == doctest::Approx(130.0).epsilon(0.02));
		}
	}

	TEST_CASE("[AudioTimeStretch] It consumes the input at the rate and keeps the level") {
		for (const double rate : { 0.5, 1.5, 2.0 }) {
			AudioTimeStretch stretch;
			Source source;
			const LocalVector<float> out = run(stretch, source, rate, 2.0);
			CAPTURE(rate);
			// Input frames pulled per output frame, less the segment it holds back.
			CHECK((double)source.position / (double)out.size() == doctest::Approx(rate).epsilon(0.03));
			double sum = 0.0;
			for (uint32_t i = 12000; i < out.size() - 2000; i++) {
				sum += out[i] * out[i];
			}
			const double rms = Math::sqrt(sum / (out.size() - 14000));
			CHECK(rms == doctest::Approx(0.5 / Math::SQRT2).epsilon(0.05));
		}
	}

	TEST_CASE("[AudioTimeStretch] A source that runs dry gives silence and carries on when it has more") {
		struct Trickle {
			int64_t position = 0;
			bool dry = false;
			static int pull(void *p_udata, AudioFrame *r_dest, int p_frames) {
				Trickle *self = static_cast<Trickle *>(p_udata);
				if (self->dry) {
					return 0;
				}
				for (int i = 0; i < p_frames; i++) {
					const float s = (float)Math::sin(Math::TAU * 440.0 * (self->position + i) / RATE) * 0.5f;
					r_dest[i] = AudioFrame(s, s);
				}
				self->position += p_frames;
				return p_frames;
			}
		};
		AudioTimeStretch stretch;
		stretch.setup(RATE);
		stretch.set_rate(1.5);
		Trickle source;
		LocalVector<AudioFrame> block;
		block.resize(512);
		for (int b = 0; b < 20; b++) {
			stretch.process(block.ptr(), 512, Trickle::pull, &source);
		}
		source.dry = true;
		for (int b = 0; b < 6; b++) {
			stretch.process(block.ptr(), 512, Trickle::pull, &source);
		}
		// Everything that was buffered has gone out; the last block is silence.
		float peak = 0.0f;
		for (int i = 0; i < 512; i++) {
			peak = MAX(peak, Math::abs(block[i].left));
		}
		CHECK(peak == 0.0f);
		source.dry = false;
		for (int b = 0; b < 8; b++) {
			stretch.process(block.ptr(), 512, Trickle::pull, &source);
		}
		peak = 0.0f;
		for (int i = 0; i < 512; i++) {
			peak = MAX(peak, Math::abs(block[i].left));
		}
		CHECK(peak > 0.3f);
	}

	// Run with --no-skip to measure: how much of one core the stretch takes for audio that plays in real time.
	TEST_CASE("[AudioTimeStretch][Bench] CPU cost" * doctest::skip(true)) {
		for (const double rate : { 0.5, 1.0, 1.5, 2.0, 4.0 }) {
			AudioTimeStretch stretch;
			Source source;
			source.kind = Source::VOICE;
			source.hz = 130.0;
			stretch.setup(RATE);
			stretch.set_rate(rate);
			LocalVector<AudioFrame> block;
			block.resize(512);
			const int blocks = RATE * 20 / 512;
			const uint64_t begin = OS::get_singleton()->get_ticks_usec();
			for (int b = 0; b < blocks; b++) {
				stretch.process(block.ptr(), 512, Source::pull, &source);
			}
			const uint64_t took = OS::get_singleton()->get_ticks_usec() - begin;
			// The source's own sine synthesis is in that time: measure it alone and take it away.
			Source alone;
			alone.kind = Source::VOICE;
			alone.hz = 130.0;
			LocalVector<AudioFrame> sink;
			sink.resize(512);
			const uint64_t begin_alone = OS::get_singleton()->get_ticks_usec();
			for (int64_t pulled = 0; pulled < source.position; pulled += 512) {
				Source::pull(&alone, sink.ptr(), 512);
			}
			const uint64_t synth = OS::get_singleton()->get_ticks_usec() - begin_alone;
			const double net = (double)(took > synth ? took - synth : 0);
			print_line(vformat("BENCH rate %.2f: %.1f us per second of output (%.3f%% of one core), %.0f us per 512 frame block", rate, net / 20.0, net / 20.0 / 10000.0, net / blocks));
		}
	}

	TEST_CASE("[AudioTimeStretch] Rate changes while it runs keep the pitch") {
		AudioTimeStretch stretch;
		stretch.setup(RATE);
		Source source;
		LocalVector<float> out;
		LocalVector<AudioFrame> block;
		block.resize(512);
		for (int b = 0; b < 400; b++) {
			stretch.set_rate(b < 150 ? 0.6 : (b < 300 ? 1.8 : 1.2));
			stretch.process(block.ptr(), 512, Source::pull, &source);
			for (int i = 0; i < 512; i++) {
				out.push_back(block[i].left);
			}
		}
		CHECK(crossing_hz(out, 15000, 60000) == doctest::Approx(440.0).epsilon(0.02));
		CHECK(crossing_hz(out, 90000, 140000) == doctest::Approx(440.0).epsilon(0.02));
		CHECK(crossing_hz(out, 160000, 200000) == doctest::Approx(440.0).epsilon(0.02));
	}
}

TEST_SUITE("[VideoStreamPlayer]") {
	TEST_CASE("[VideoStreamPlayer][Audio] preserve_pitch is off by default and a property") {
		VideoStreamPlayer *player = memnew(VideoStreamPlayer);
		CHECK_FALSE(player->is_preserving_pitch());
		CHECK_FALSE((bool)player->get("preserve_pitch"));
		player->set("preserve_pitch", true);
		CHECK(player->is_preserving_pitch());
		player->set_preserve_pitch(false);
		CHECK_FALSE((bool)player->get("preserve_pitch"));
		memdelete(player);
	}
}

} // namespace TestAudioTimeStretch
