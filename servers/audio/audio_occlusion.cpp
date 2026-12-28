/**************************************************************************/
/*  audio_occlusion.cpp                                                   */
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

#include "audio_occlusion.h"

#include <cmath>

namespace AudioOcclusion {

QualitySettings get_quality_settings(AuSE::OcclusionQuality p_quality) {
	switch (p_quality) {
		case AuSE::OCCLUSION_QUALITY_LOW:
			return { 1, 15.0f, 3 };
		case AuSE::OCCLUSION_QUALITY_HIGH:
			return { 9, 60.0f, 6 };
		case AuSE::OCCLUSION_QUALITY_MEDIUM:
		default:
			return { 5, 30.0f, 4 };
	}
}

float get_open_cutoff(float p_mix_rate) {
	return MIN(OPEN_CUTOFF_HZ, 0.45f * p_mix_rate);
}

float quantize_gain(float p_gain) {
	return CLAMP(Math::round(p_gain * GAIN_STEPS) / GAIN_STEPS, 0.0f, 1.0f);
}

float quantize_cutoff(float p_cutoff_hz) {
	const float octaves = Math::log(MAX(p_cutoff_hz, MIN_CUTOFF_HZ)) / (float)Math::LN2;
	const float rounded = Math::round(octaves * CUTOFF_STEPS_PER_OCTAVE) / CUTOFF_STEPS_PER_OCTAVE;
	return CLAMP(Math::pow(2.0f, rounded), MIN_CUTOFF_HZ, OPEN_CUTOFF_HZ);
}

float quantize_low_gain(float p_low_gain) {
	const float octaves = Math::log(CLAMP(p_low_gain, 1.0f / MAX_LOW_GAIN, MAX_LOW_GAIN)) / (float)Math::LN2;
	return Math::pow(2.0f, Math::round(octaves * LOW_GAIN_STEPS_PER_OCTAVE) / LOW_GAIN_STEPS_PER_OCTAVE);
}

float RayAccumulator::get_low_gain() const {
	if (rays <= 0 || low_gain_sum == gain_sum) {
		return 1.0f;
	}
	const float middle = get_gain() * rays;
	if (middle <= 0.0f) {
		return 1.0f;
	}
	return CLAMP(low_gain_sum / middle, 1.0f / MAX_LOW_GAIN, MAX_LOW_GAIN);
}

float RayAccumulator::get_cutoff() const {
	if (rays <= 0 || inverse_square_sum <= 0.0f) {
		return OPEN_CUTOFF_HZ;
	}
	return CLAMP(1.0f / Math::sqrt(inverse_square_sum / rays), MIN_CUTOFF_HZ, OPEN_CUTOFF_HZ);
}

void Smoother::update(float p_target_gain, float p_target_cutoff_hz, float p_elapsed, float p_target_low_gain) {
	const float target_low_octaves = Math::log(CLAMP(p_target_low_gain, 1.0f / MAX_LOW_GAIN, MAX_LOW_GAIN)) / (float)Math::LN2;
	const float target_octaves = Math::log(CLAMP(p_target_cutoff_hz, MIN_CUTOFF_HZ, OPEN_CUTOFF_HZ)) / (float)Math::LN2;
	if (!started) {
		started = true;
		gain = p_target_gain;
		cutoff_octaves = target_octaves;
		low_gain_octaves = target_low_octaves;
		return;
	}
	const float gain_alpha = 1.0f - Math::exp(-p_elapsed / (p_target_gain < gain ? FALL_TIME : RISE_TIME));
	const float cutoff_alpha = 1.0f - Math::exp(-p_elapsed / (target_octaves < cutoff_octaves ? FALL_TIME : RISE_TIME));
	gain += (p_target_gain - gain) * gain_alpha;
	cutoff_octaves += (target_octaves - cutoff_octaves) * cutoff_alpha;
	const float low_alpha = 1.0f - Math::exp(-p_elapsed / (target_low_octaves < low_gain_octaves ? FALL_TIME : RISE_TIME));
	low_gain_octaves += (target_low_octaves - low_gain_octaves) * low_alpha;
}

BiquadCoefficients get_lowpass_coefficients(float p_cutoff_hz, float p_mix_rate) {
	// The RBJ cookbook low-pass at Q = 1/sqrt(2): alpha = sin(w0) / (2 Q) = sin(w0) / sqrt(2).
	const double w0 = 2.0 * Math::PI * (double)p_cutoff_hz / (double)p_mix_rate;
	const double cs = std::cos(w0);
	const double alpha = std::sin(w0) / Math::SQRT2;
	const double a0 = 1.0 + alpha;
	BiquadCoefficients c;
	c.b0 = (1.0 - cs) * 0.5 / a0;
	c.b1 = (1.0 - cs) / a0;
	c.b2 = c.b0;
	c.a1 = -2.0 * cs / a0;
	c.a2 = (1.0 - alpha) / a0;
	return c;
}

BiquadCoefficients get_low_shelf_coefficients(float p_frequency_hz, float p_gain_db, float p_mix_rate) {
	// The RBJ cookbook low shelf at slope S = 1, so 2 sqrt(A) alpha = sqrt(2 A) sin(w0): the formula the Web Audio
	// specification gives its "lowshelf".
	const double a = std::pow(10.0, (double)p_gain_db / 40.0);
	const double w0 = 2.0 * Math::PI * (double)p_frequency_hz / (double)p_mix_rate;
	const double cs = std::cos(w0);
	const double k = std::sqrt(2.0 * a) * std::sin(w0);
	const double a0 = (a + 1.0) + (a - 1.0) * cs + k;
	BiquadCoefficients c;
	c.b0 = a * ((a + 1.0) - (a - 1.0) * cs + k) / a0;
	c.b1 = 2.0 * a * ((a - 1.0) - (a + 1.0) * cs) / a0;
	c.b2 = a * ((a + 1.0) - (a - 1.0) * cs - k) / a0;
	c.a1 = -2.0 * ((a - 1.0) + (a + 1.0) * cs) / a0;
	c.a2 = ((a + 1.0) + (a - 1.0) * cs - k) / a0;
	return c;
}

float get_low_shelf_power(float p_hz, float p_low_gain) {
	// H(s) = A (s^2 + sqrt(2 A) s + A) / (A s^2 + sqrt(2 A) s + 1) with A = sqrt(low gain), s = j f / f0.
	const float a = Math::sqrt(MAX(p_low_gain, 1e-6f));
	const float x2 = (p_hz / LOW_SHELF_HZ) * (p_hz / LOW_SHELF_HZ);
	const float numerator = (a - x2) * (a - x2) + 2.0f * a * x2;
	const float denominator = (1.0f - a * x2) * (1.0f - a * x2) + 2.0f * a * x2;
	return a * a * numerator / denominator;
}

} // namespace AudioOcclusion

void AudioOcclusionFilter::reset() {
	for (int ch = 0; ch < 2; ch++) {
		shelf_x1[ch] = shelf_x2[ch] = shelf_y1[ch] = shelf_y2[ch] = 0.0;
	}
	shelf_db = 0.0;
	shelf_active = false;
	for (int ch = 0; ch < 2; ch++) {
		x1[ch] = x2[ch] = y1[ch] = y2[ch] = 0.0;
	}
	gain = 1.0;
	cutoff_hz = 0.0;
	active = false;
}

void AudioOcclusionFilter::process(AudioFrame *p_buffer, int p_frames, float p_target_gain, float p_target_cutoff_hz, float p_mix_rate, float p_target_low_gain) {
	const bool wants = p_target_cutoff_hz > 0.0f;
	if (!wants && !active) {
		return;
	}
	const double open = AudioOcclusion::get_open_cutoff(p_mix_rate);
	const double target_cutoff = wants ? CLAMP((double)p_target_cutoff_hz, (double)AudioOcclusion::MIN_CUTOFF_HZ, open) : open;
	const double target_gain = wants ? (double)p_target_gain : 1.0;
	const double target_shelf_db = wants && p_target_low_gain != 1.0f ? 20.0 * std::log10(MAX((double)p_target_low_gain, 1.0 / AudioOcclusion::MAX_LOW_GAIN)) : 0.0;
	if (!shelf_active && target_shelf_db != 0.0) {
		// A sound that starts being occluded starts at its target; one that already was moves to it from 0 dB.
		shelf_active = true;
		shelf_db = active ? 0.0 : target_shelf_db;
	}
	if (!active) {
		// A sound that starts being occluded starts at its target, and with an empty history, as a filter node that
		// is made at that moment does.
		active = true;
		gain = target_gain;
		cutoff_hz = target_cutoff;
	}

	const double alpha = 1.0 - std::exp(-1.0 / (double)AudioOcclusion::RAMP_TIME_CONSTANT_FRAMES);
	AudioOcclusion::BiquadCoefficients c = AudioOcclusion::get_lowpass_coefficients((float)cutoff_hz, p_mix_rate);
	double last_coefficient_cutoff = cutoff_hz;
	AudioOcclusion::BiquadCoefficients s;
	if (shelf_active) {
		s = AudioOcclusion::get_low_shelf_coefficients(AudioOcclusion::LOW_SHELF_HZ, (float)shelf_db, p_mix_rate);
	}
	double last_coefficient_db = shelf_db;

	for (int i = 0; i < p_frames; i++) {
		// A cutoff that has settled to float precision of its target stops moving, as the web's does.
		if (cutoff_hz != target_cutoff && Math::abs(cutoff_hz - target_cutoff) < 1e-9 * target_cutoff) {
			cutoff_hz = target_cutoff;
		}
		if (i % AudioOcclusion::COEFFICIENT_STEP == 0 && cutoff_hz != last_coefficient_cutoff) {
			c = AudioOcclusion::get_lowpass_coefficients((float)cutoff_hz, p_mix_rate);
			last_coefficient_cutoff = cutoff_hz;
		}

		double in[2] = { p_buffer[i].left, p_buffer[i].right };
		if (shelf_active) {
			if (shelf_db != target_shelf_db && Math::abs(shelf_db - target_shelf_db) < 1e-6) {
				shelf_db = target_shelf_db;
			}
			if (shelf_db != last_coefficient_db) {
				s = AudioOcclusion::get_low_shelf_coefficients(AudioOcclusion::LOW_SHELF_HZ, (float)shelf_db, p_mix_rate);
				last_coefficient_db = shelf_db;
			}
			for (int ch = 0; ch < 2; ch++) {
				const double y = s.b0 * in[ch] + s.b1 * shelf_x1[ch] + s.b2 * shelf_x2[ch] - s.a1 * shelf_y1[ch] - s.a2 * shelf_y2[ch];
				shelf_x2[ch] = shelf_x1[ch];
				shelf_x1[ch] = in[ch];
				shelf_y2[ch] = shelf_y1[ch];
				shelf_y1[ch] = y;
				in[ch] = y;
			}
			shelf_db += (target_shelf_db - shelf_db) * alpha;
		}
		double out[2] = {};
		for (int ch = 0; ch < 2; ch++) {
			const double y = c.b0 * in[ch] + c.b1 * x1[ch] + c.b2 * x2[ch] - c.a1 * y1[ch] - c.a2 * y2[ch];
			x2[ch] = x1[ch];
			x1[ch] = in[ch];
			y2[ch] = y1[ch];
			y1[ch] = y;
			out[ch] = y * gain;
		}
		p_buffer[i].left = (float)out[0];
		p_buffer[i].right = (float)out[1];

		gain += (target_gain - gain) * alpha;
		cutoff_hz += (target_cutoff - cutoff_hz) * alpha;
	}
	if (Math::abs(gain - target_gain) < 1e-9) {
		gain = target_gain;
	}
}
