/**************************************************************************/
/*  audio_hrtf.cpp                                                        */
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

#include "audio_hrtf.h"

#include "core/math/math_funcs.h"

#include <thirdparty/sadie_ii/sadie_d1_hrtf.h>

// ---------------------------------------------------------------------------------------------------------------------
// AudioHRTFSet

AudioHRTFSet::QualitySettings AudioHRTFSet::get_quality_settings(AuSE::HRTFQuality p_quality) {
	switch (p_quality) {
		case AuSE::HRTF_QUALITY_LOW:
			return { 48, false };
		case AuSE::HRTF_QUALITY_HIGH:
			return { 128, true };
		case AuSE::HRTF_QUALITY_MEDIUM:
		default:
			return { 96, true };
	}
}

int AudioHRTFSet::get_resample_lead(int p_rate) {
	if (p_rate == BUILTIN_SOURCE_RATE) {
		return 0;
	}
	return (int)Math::ceil(8.0 * MAX(1.0, (double)p_rate / BUILTIN_SOURCE_RATE));
}

int AudioHRTFSet::get_quality_taps(AuSE::HRTFQuality p_quality, int p_rate) {
	const int at_48k = get_quality_settings(p_quality).taps_at_48k;
	return CLAMP((int)Math::ceil((double)at_48k * p_rate / BUILTIN_SOURCE_RATE) + get_resample_lead(p_rate), 1, MAX_TAPS);
}

float AudioHRTFSet::get_tail_window(int p_tap, int p_taps) {
	const int fade = MAX(4, p_taps / 8);
	const int start = p_taps - fade;
	if (p_tap < start) {
		return 1.0f;
	}
	if (p_tap >= p_taps) {
		return 0.0f;
	}
	return 0.5f * (1.0f + Math::cos((float)Math::PI * (float)(p_tap - start + 1) / (float)(fade + 1)));
}

void AudioHRTFSet::_set_grid(const Grid &p_grid) {
	grid = p_grid;
	ring_first.resize(grid.ring_azimuths.size());
	int count = 0;
	for (uint32_t i = 0; i < grid.ring_azimuths.size(); i++) {
		ring_first[i] = count;
		count += grid.ring_azimuths[i];
	}
	direction_count = count;
}

// Samples the band-limited reconstruction of p_src at p_dst_n points spaced 1 / p_ratio source samples apart, scaled
// so the filter keeps its response (a filter's DC gain does not depend on the rate it is sampled at).
static void _resample_filter(const float *p_src, int p_src_n, float *p_dst, int p_dst_n, double p_ratio, int p_lead) {
	constexpr double HALF_WIDTH = 16.0; // Source samples, divided by the cutoff when it is below 1.
	const double cutoff = MIN(1.0, p_ratio);
	const double reach = HALF_WIDTH / cutoff;
	for (int i = 0; i < p_dst_n; i++) {
		// The output starts p_lead samples early: the band-limited reconstruction rings before a filter's first tap, and
		// that part (a quarter of a leading peak when upsampling by two) is real signal that cutting it at t = 0 would lose.
		const double t = (i - p_lead) / p_ratio;
		const int first = MAX(0, (int)Math::ceil(t - reach));
		const int last = MIN(p_src_n - 1, (int)Math::floor(t + reach));
		double sum = 0.0;
		for (int j = first; j <= last; j++) {
			const double x = t - j;
			const double arg = Math::PI * cutoff * x;
			const double sinc = Math::abs(arg) < 1e-12 ? 1.0 : Math::sin(arg) / arg;
			const double window = 0.5 * (1.0 + Math::cos(Math::PI * x / reach));
			sum += p_src[j] * cutoff * sinc * window;
		}
		p_dst[i] = (float)(sum / p_ratio);
	}
}

Ref<AudioHRTFSet> AudioHRTFSet::create_builtin(int p_rate) {
	ERR_FAIL_COND_V(p_rate <= 0, Ref<AudioHRTFSet>());
	using namespace SadieD1Hrtf;

	Grid g;
	g.rate = p_rate;
	g.ring_step_deg = RING_STEP_DEG;
	g.ring_azimuths.resize(RING_COUNT);
	for (int i = 0; i < RING_COUNT; i++) {
		g.ring_azimuths[i] = RING_AZIMUTHS[i];
	}
	const double ratio = (double)p_rate / RATE;
	const int lead = get_resample_lead(p_rate);
	g.taps = p_rate == RATE ? TAPS : CLAMP((int)Math::ceil(TAPS * ratio) + lead, 1, MAX_TAPS);
	g.filters.resize((uint32_t)DIRECTION_COUNT * 2 * g.taps);
	g.delays.resize((uint32_t)DIRECTION_COUNT * 2);

	LocalVector<float> source;
	source.resize(TAPS);
	for (int d = 0; d < DIRECTION_COUNT * 2; d++) {
		const float scale = SCALES[d];
		for (int k = 0; k < TAPS; k++) {
			source[k] = FILTERS[d * TAPS + k] * scale;
		}
		float *dst = g.filters.ptr() + (uint32_t)d * g.taps;
		if (p_rate == RATE) {
			for (int k = 0; k < TAPS; k++) {
				dst[k] = source[k];
			}
		} else {
			_resample_filter(source.ptr(), TAPS, dst, g.taps, ratio, lead);
		}
		g.delays[d] = (float)(DELAYS[d] * DELAY_UNIT * ratio);
	}

	Ref<AudioHRTFSet> set;
	set.instantiate();
	set->_set_grid(g);
	return set;
}

Ref<AudioHRTFSet> AudioHRTFSet::create_from_grid(const Grid &p_grid) {
	ERR_FAIL_COND_V(p_grid.rate <= 0 || p_grid.taps <= 0 || p_grid.taps > MAX_TAPS, Ref<AudioHRTFSet>());
	ERR_FAIL_COND_V(p_grid.ring_azimuths.size() < 2, Ref<AudioHRTFSet>());
	uint32_t count = 0;
	for (uint32_t i = 0; i < p_grid.ring_azimuths.size(); i++) {
		ERR_FAIL_COND_V(p_grid.ring_azimuths[i] == 0, Ref<AudioHRTFSet>());
		count += p_grid.ring_azimuths[i];
	}
	ERR_FAIL_COND_V(p_grid.filters.size() != count * 2 * (uint32_t)p_grid.taps, Ref<AudioHRTFSet>());
	ERR_FAIL_COND_V(p_grid.delays.size() != count * 2, Ref<AudioHRTFSet>());
	Ref<AudioHRTFSet> set;
	set.instantiate();
	set->_set_grid(p_grid);
	return set;
}

void AudioHRTFSet::get_filter(const Vector3 &p_direction, int p_taps, bool p_interpolate, Filter &r_filter) const {
	const int taps = CLAMP(p_taps, 1, MIN(grid.taps, MAX_TAPS));
	Vector3 d = p_direction;
	const float length = d.length();
	if (length < 1e-6f) {
		d = Vector3(0, 0, -1);
	} else {
		d /= length;
	}
	// The grid's azimuth is counter-clockwise from the front seen from above (left positive), as in SOFA.
	float azimuth = Math::rad_to_deg(Math::atan2(-d.x, -d.z));
	if (azimuth < 0.0f) {
		azimuth += 360.0f;
	}
	const float elevation = Math::rad_to_deg(Math::asin(CLAMP(d.y, -1.0f, 1.0f)));

	const int rings = (int)grid.ring_azimuths.size();
	const float ring_pos = CLAMP((elevation + 90.0f) / grid.ring_step_deg, 0.0f, (float)(rings - 1));
	int ring0 = MIN((int)ring_pos, rings - 1);
	int ring1 = MIN(ring0 + 1, rings - 1);
	float ring_frac = ring_pos - ring0;

	struct Tap {
		int index;
		float weight;
	};
	Tap picks[4];
	int pick_count = 0;
	auto add_ring = [&](int p_ring, float p_ring_weight) {
		const int n = grid.ring_azimuths[p_ring];
		const float u = azimuth / 360.0f * n;
		int k0 = (int)u;
		const float frac = u - k0;
		k0 %= n;
		const int k1 = (k0 + 1) % n;
		if (p_interpolate) {
			picks[pick_count++] = { ring_first[p_ring] + k0, p_ring_weight * (1.0f - frac) };
			picks[pick_count++] = { ring_first[p_ring] + k1, p_ring_weight * frac };
		} else {
			picks[pick_count++] = { ring_first[p_ring] + (frac >= 0.5f ? k1 : k0), p_ring_weight };
		}
	};
	if (p_interpolate) {
		add_ring(ring0, 1.0f - ring_frac);
		add_ring(ring1, ring_frac);
	} else {
		add_ring(ring_frac >= 0.5f ? ring1 : ring0, 1.0f);
	}

	r_filter.tap_count = taps;
	for (int e = 0; e < 2; e++) {
		float *out = r_filter.taps[e];
		for (int k = 0; k < taps; k++) {
			out[k] = 0.0f;
		}
		float delay = 0.0f;
		for (int p = 0; p < pick_count; p++) {
			const float w = picks[p].weight;
			if (w == 0.0f) {
				continue;
			}
			const float *src = grid.filters.ptr() + ((uint32_t)picks[p].index * 2 + e) * grid.taps;
			for (int k = 0; k < taps; k++) {
				out[k] += w * src[k];
			}
			delay += w * grid.delays[picks[p].index * 2 + e];
		}
		for (int k = 0; k < taps; k++) {
			out[k] *= get_tail_window(k, taps);
		}
		r_filter.delay[e] = delay;
	}
}

void AudioHRTFSet::get_filter_for_quality(const Vector3 &p_direction, AuSE::HRTFQuality p_quality, Filter &r_filter) const {
	get_filter(p_direction, get_quality_taps(p_quality, grid.rate), get_quality_settings(p_quality).interpolate, r_filter);
}

// ---------------------------------------------------------------------------------------------------------------------
// AudioHRTFVoice

static float _dot(const float *p_a, const float *p_b, int p_n) {
	float s0 = 0.0f, s1 = 0.0f, s2 = 0.0f, s3 = 0.0f;
	int k = 0;
	for (; k + 4 <= p_n; k += 4) {
		s0 += p_a[k] * p_b[k];
		s1 += p_a[k + 1] * p_b[k + 1];
		s2 += p_a[k + 2] * p_b[k + 2];
		s3 += p_a[k + 3] * p_b[k + 3];
	}
	for (; k < p_n; k++) {
		s0 += p_a[k] * p_b[k];
	}
	return (s0 + s1) + (s2 + s3);
}

void AudioHRTFVoice::_load_state(State &r_state, const AudioHRTFSet::Filter &p_filter, float p_weight) const {
	r_state.tap_count = p_filter.tap_count;
	for (int e = 0; e < 2; e++) {
		for (int k = 0; k < p_filter.tap_count; k++) {
			r_state.taps[e][k] = p_filter.taps[e][p_filter.tap_count - 1 - k];
		}
		r_state.delay[e] = CLAMP(p_filter.delay[e], 0.0f, (float)(DELAY_HISTORY - 2));
	}
	r_state.weight = p_weight;
}

void AudioHRTFVoice::_clear_history() {
	for (int i = 0; i < DELAY_HISTORY; i++) {
		delay_ring[i] = 0.0f;
	}
	for (int e = 0; e < 2; e++) {
		for (int k = 0; k < AudioHRTFSet::MAX_TAPS; k++) {
			delayed_history[e][k] = 0.0f;
		}
	}
}

void AudioHRTFVoice::reset() {
	*this = AudioHRTFVoice();
}

void AudioHRTFVoice::_begin_ramp(const State &p_incoming) {
	// A ramp that is still running is cut short: it only gets interrupted when the voice was not mixed for a while.
	current = 1 - current;
	states[current] = p_incoming;
	ramp_pos = 0;
}

void AudioHRTFVoice::set_target(const AudioHRTFSet &p_set, const Vector3 &p_direction, AuSE::HRTFQuality p_quality, bool p_enabled) {
	if (!p_enabled) {
		if (target_enabled) {
			// Fade out with the filters it has.
			State incoming = states[current];
			incoming.weight = 0.0f;
			target_enabled = false;
			_begin_ramp(incoming);
		}
		return;
	}
	if (target_enabled && p_quality == target_quality) {
		const Vector3 diff = p_direction - target_direction;
		if (Math::abs(diff.x) <= DIRECTION_EPSILON && Math::abs(diff.y) <= DIRECTION_EPSILON && Math::abs(diff.z) <= DIRECTION_EPSILON) {
			return;
		}
	}

	AudioHRTFSet::Filter filter;
	p_set.get_filter_for_quality(p_direction, p_quality, filter);
	State incoming;
	_load_state(incoming, filter, 1.0f);
	const bool turning_on = !target_enabled;
	target_enabled = true;
	target_direction = p_direction;
	target_quality = p_quality;

	if (turning_on) {
		if (frames_done == 0) {
			// A voice that has not played yet starts in its direction.
			states[current] = incoming;
			ramp_pos = RAMP_FRAMES;
			return;
		}
		// Fade from the unfiltered signal to the filters.
		states[current] = incoming;
		states[current].weight = 0.0f;
	}
	_begin_ramp(incoming);
}

void AudioHRTFVoice::process(const AudioFrame *p_in, AudioFrame *p_out, int p_frames) {
	if (!is_active()) {
		if (p_in != p_out) {
			for (int i = 0; i < p_frames; i++) {
				p_out[i] = p_in[i];
			}
		}
		stale = true; // The history is not kept while inactive: cleared when the voice starts again.
		frames_done += p_frames;
		return;
	}
	if (stale) {
		_clear_history();
		stale = false;
	}

	const int history = AudioHRTFSet::MAX_TAPS - 1;
	int done = 0;
	while (done < p_frames) {
		const int n = MIN(CHUNK_FRAMES, p_frames - done);
		const AudioFrame *in = p_in + done;
		AudioFrame *out = p_out + done;

		float dry[2][CHUNK_FRAMES];
		for (int i = 0; i < n; i++) {
			dry[0][i] = in[i].left;
			dry[1][i] = in[i].right;
			delay_ring[(ring_pos + i) & (DELAY_HISTORY - 1)] = undenormalize(0.5f * (in[i].left + in[i].right));
		}

		const bool ramping = ramp_pos < RAMP_FRAMES;
		const State &cur = states[current];
		const State &prev = states[1 - current];

		// The input delayed per ear, after the history of that signal.
		float delayed[2][AudioHRTFSet::MAX_TAPS - 1 + CHUNK_FRAMES];
		for (int e = 0; e < 2; e++) {
			float *x = delayed[e];
			for (int k = 0; k < history; k++) {
				x[k] = delayed_history[e][k];
			}
			for (int i = 0; i < n; i++) {
				float d = cur.delay[e];
				if (ramping) {
					const float t = (float)(ramp_pos + i) / (float)RAMP_FRAMES;
					d = prev.delay[e] + (cur.delay[e] - prev.delay[e]) * t;
				}
				const int whole = (int)d;
				const float frac = d - whole;
				const uint32_t p = ring_pos + i;
				const float a = delay_ring[(p - whole) & (DELAY_HISTORY - 1)];
				const float b = delay_ring[(p - whole - 1) & (DELAY_HISTORY - 1)];
				x[history + i] = a + (b - a) * frac;
			}
		}

		for (int i = 0; i < n; i++) {
			float wet[2] = {};
			for (int e = 0; e < 2; e++) {
				const float *x = delayed[e] + history + i;
				const float y_cur = _dot(cur.taps[e], x - (cur.tap_count - 1), cur.tap_count);
				if (ramping) {
					const float t = (float)(ramp_pos + i) / (float)RAMP_FRAMES;
					const float y_prev = _dot(prev.taps[e], x - (prev.tap_count - 1), prev.tap_count);
					wet[e] = y_prev + (y_cur - y_prev) * t;
				} else {
					wet[e] = y_cur;
				}
			}
			float w = cur.weight;
			if (ramping) {
				const float t = (float)(ramp_pos + i) / (float)RAMP_FRAMES;
				w = prev.weight + (cur.weight - prev.weight) * t;
			}
			out[i].left = dry[0][i] + (wet[0] - dry[0][i]) * w;
			out[i].right = dry[1][i] + (wet[1] - dry[1][i]) * w;
		}

		for (int e = 0; e < 2; e++) {
			for (int k = 0; k < history; k++) {
				delayed_history[e][k] = delayed[e][n + k];
			}
		}
		ring_pos += n;
		if (ramping) {
			ramp_pos += n;
			if (ramp_pos >= RAMP_FRAMES) {
				ramp_pos = RAMP_FRAMES;
			}
		}
		done += n;
	}
	frames_done += p_frames;
}
