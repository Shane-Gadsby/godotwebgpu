/**************************************************************************/
/*  audio_time_stretch.cpp                                                */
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

#include "audio_time_stretch.h"

#include "core/math/math_funcs.h"

void AudioTimeStretch::setup(int p_mix_rate) {
	ERR_FAIL_COND(p_mix_rate <= 0);
	mix_rate = p_mix_rate;
	// About 10.7 ms a hop (512 frames at 48 kHz), 21 ms a segment: long enough for a low voice's period to fit twice, short
	// enough not to smear a transient. A multiple of the decimation so the coarse search lines up.
	hop = MAX(DECIMATION * 8, ((int)Math::round(mix_rate * 0.0107) / DECIMATION) * DECIMATION);
	window = hop * 2;
	tolerance = ((hop * 3 / 4) / DECIMATION) * DECIMATION;

	hann.resize(window);
	for (int i = 0; i < window; i++) {
		hann[i] = 0.5f - 0.5f * Math::cos(Math::TAU * i / window);
	}
	tail.resize(hop);
	coarse_ref.resize(hop / DECIMATION);
	coarse_cand.resize((2 * tolerance + hop) / DECIMATION + 1);
	fine_ref.resize(hop);
	reset();
}

void AudioTimeStretch::reset() {
	in.clear();
	in_start = 0;
	in_end = 0;
	for (uint32_t i = 0; i < tail.size(); i++) {
		tail[i] = AudioFrame(0, 0);
	}
	out.clear();
	out_count = 0;
	started = false;
	nominal = 0.0;
	last_start = 0;
}

bool AudioTimeStretch::_fill(int64_t p_until, SourceFunc p_source, void *p_userdata) {
	while (in_end < p_until) {
		const int need = (int)(p_until - in_end);
		const uint32_t used = (uint32_t)(in_end - in_start);
		if (in.size() < used + need) {
			in.resize(used + need);
		}
		const int got = p_source(p_userdata, in.ptr() + used, need);
		if (got <= 0) {
			return false;
		}
		in_end += MIN(got, need);
	}
	return true;
}

// The start in [p_low, p_high] whose first `hop` frames best match the `hop` frames that follow the last segment's own
// first half, which is what the last segment's tail will be added to.
int64_t AudioTimeStretch::_find_start(int64_t p_low, int64_t p_high, int64_t p_nominal) {
	const int64_t ref_start = last_start + hop;
	const AudioFrame *base = in.ptr(); // base[i] is input frame in_start + i

	// Coarse: a mono signal at a quarter of the rate. One lag is DECIMATION frames.
	const int coarse_len = hop / DECIMATION;
	for (int k = 0; k < coarse_len; k++) {
		float sum = 0.0f;
		for (int j = 0; j < DECIMATION; j++) {
			const AudioFrame &f = base[ref_start - in_start + k * DECIMATION + j];
			sum += f.left + f.right;
		}
		coarse_ref[k] = sum;
	}
	const int64_t span = p_high - p_low;
	const int lags = (int)(span / DECIMATION) + 1;
	const int cand_len = lags - 1 + coarse_len;
	for (int k = 0; k < cand_len; k++) {
		float sum = 0.0f;
		for (int j = 0; j < DECIMATION; j++) {
			const AudioFrame &f = base[p_low - in_start + k * DECIMATION + j];
			sum += f.left + f.right;
		}
		coarse_cand[k] = sum;
	}

	// Score = correlation over the candidate's own level, so a loud stretch does not win just for being loud. The candidates
	// are visited outwards from the nominal one and only a strictly better score replaces the best, so silence keeps the
	// nominal start.
	const int centre = CLAMP((int)((p_nominal - p_low) / DECIMATION), 0, lags - 1);
	float energy = 0.0f;
	for (int k = 0; k < coarse_len; k++) {
		energy += coarse_cand[k] * coarse_cand[k];
	}
	// energy of every window, by sliding
	LocalVector<float> &energies = coarse_energy;
	energies.resize(lags);
	energies[0] = energy;
	for (int l = 1; l < lags; l++) {
		const float out_v = coarse_cand[l - 1];
		const float in_v = coarse_cand[l - 1 + coarse_len];
		energy += in_v * in_v - out_v * out_v;
		energies[l] = MAX(energy, 0.0f);
	}
	int best_lag = centre;
	float best_score = -1e30f;
	for (int d = 0; d < lags; d++) {
		for (int side = 0; side < 2; side++) {
			const int l = side == 0 ? centre + d : centre - d;
			if ((side == 1 && d == 0) || l < 0 || l >= lags) {
				continue;
			}
			float corr = 0.0f;
			const float *c = coarse_cand.ptr() + l;
			for (int k = 0; k < coarse_len; k++) {
				corr += coarse_ref[k] * c[k];
			}
			const float score = corr / Math::sqrt(energies[l] + 1e-6f);
			if (score > best_score) {
				best_score = score;
				best_lag = l;
			}
		}
	}

	// Fine: the full rate, a few frames either way of the coarse best.
	const int64_t coarse_best = p_low + (int64_t)best_lag * DECIMATION;
	for (int i = 0; i < hop; i++) {
		const AudioFrame &f = base[ref_start - in_start + i];
		fine_ref[i] = f.left + f.right;
	}
	int64_t best = coarse_best;
	float fine_best_score = -1e30f;
	for (int64_t cand = MAX(p_low, coarse_best - DECIMATION + 1); cand <= MIN(p_high, coarse_best + DECIMATION - 1); cand++) {
		const AudioFrame *c = base + (cand - in_start);
		float corr = 0.0f, e = 0.0f;
		for (int i = 0; i < hop; i++) {
			const float v = c[i].left + c[i].right;
			corr += fine_ref[i] * v;
			e += v * v;
		}
		const float score = corr / Math::sqrt(e + 1e-6f);
		if (score > fine_best_score) {
			fine_best_score = score;
			best = cand;
		}
	}
	return best;
}

// One segment. False when the source could not supply the input it needs yet; nothing has changed then.
bool AudioTimeStretch::_make_hop(SourceFunc p_source, void *p_userdata) {
	const bool first = !started;
	const int64_t next_nominal = first ? 0 : (int64_t)Math::round(nominal + rate * hop);
	int64_t start = next_nominal;
	int64_t low = next_nominal;
	int64_t high = next_nominal;
	if (!first) {
		low = MAX(next_nominal - tolerance, in_start);
		high = MAX(next_nominal + tolerance, low);
		// The coarse search reads whole decimation steps.
		high = low + ((high - low) / DECIMATION) * DECIMATION;
	}
	const int64_t need_until = (first ? window : MAX(high + window, last_start + window)) + DECIMATION;
	if (!_fill(need_until, p_source, p_userdata)) {
		return false;
	}
	if (!first) {
		start = _find_start(low, high, CLAMP(next_nominal, low, high));
		nominal += rate * hop;
	} else {
		started = true;
		nominal = 0.0;
		start = in_start;
	}

	if (out.size() < (uint32_t)(out_count + hop)) {
		out.resize(out_count + hop);
	}
	const AudioFrame *seg = in.ptr() + (start - in_start);
	AudioFrame *o = out.ptr() + out_count;
	if (first) {
		// The very first segment has nothing to fade from: its first half goes out as it is.
		for (int i = 0; i < hop; i++) {
			o[i] = seg[i];
		}
	} else {
		for (int i = 0; i < hop; i++) {
			o[i] = tail[i] + seg[i] * hann[i];
		}
	}
	for (int i = 0; i < hop; i++) {
		tail[i] = seg[hop + i] * hann[hop + i];
	}
	out_count += hop;
	last_start = start;

	// What no later segment can reach any more goes: the next reference starts at start + hop, the next search at nominal - tolerance.
	const int64_t keep_from = MIN(start + hop, (int64_t)Math::round(nominal) - tolerance);
	const int64_t drop = keep_from - in_start;
	if (drop > 4096) {
		const uint32_t remaining = (uint32_t)(in_end - in_start - drop);
		for (uint32_t i = 0; i < remaining; i++) {
			in[i] = in[i + drop];
		}
		in.resize(remaining);
		in_start += drop;
	}
	return true;
}

void AudioTimeStretch::process(AudioFrame *r_dest, int p_frames, SourceFunc p_source, void *p_userdata) {
	if (!is_setup()) {
		for (int i = 0; i < p_frames; i++) {
			r_dest[i] = AudioFrame(0, 0);
		}
		return;
	}
	while (out_count < p_frames && _make_hop(p_source, p_userdata)) {
	}
	const int n = MIN(out_count, p_frames);
	for (int i = 0; i < n; i++) {
		r_dest[i] = out[i];
	}
	for (int i = n; i < p_frames; i++) {
		r_dest[i] = AudioFrame(0, 0);
	}
	const int remaining = out_count - n;
	for (int i = 0; i < remaining; i++) {
		out[i] = out[i + n];
	}
	out_count = remaining;
}
