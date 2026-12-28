/**************************************************************************/
/*  audio_reverb.cpp                                                      */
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

#include "audio_reverb.h"

#include "servers/audio/audio_occlusion.h"

#include <cmath>

namespace AudioReverb {

QualitySettings get_quality_settings(AuSE::ReverbQuality p_quality) {
	switch (p_quality) {
		case AuSE::REVERB_QUALITY_LOW:
			return { 64, 3, 1.0f, 1.0f, 1 };
		case AuSE::REVERB_QUALITY_HIGH:
			return { 384, 10, 3.5f, 4.0f, 3 };
		case AuSE::REVERB_QUALITY_MEDIUM:
		default:
			return { 160, 6, 2.0f, 2.0f, 2 };
	}
}

// ---- The estimate ----

void Accumulator::init(float p_max_seconds) {
	bin_count = (int)Math::ceil(p_max_seconds / BIN_SECONDS) + 1;
	for (int b = 0; b < BANDS; b++) {
		energy[b].resize(bin_count);
		seeds[b].resize(bin_count);
		for (int i = 0; i < bin_count; i++) {
			energy[b][i] = 0.0;
			seeds[b][i] = 0.0;
		}
		late_rain[b] = 0.0;
		late_energy_length[b] = 0.0;
		late_loss[b] = 0.0;
		late_escape_energy[b] = 0.0;
	}
	late_segment_sum = 0.0;
	late_segment_count = 0;
	late_escapes = 0;
	paths = 0;
	rays = 0;
}

void Accumulator::add(const Accumulator &p_other) {
	ERR_FAIL_COND(p_other.bin_count != bin_count);
	for (int b = 0; b < BANDS; b++) {
		for (int i = 0; i < bin_count; i++) {
			energy[b][i] += p_other.energy[b][i];
			seeds[b][i] += p_other.seeds[b][i];
		}
		late_rain[b] += p_other.late_rain[b];
		late_energy_length[b] += p_other.late_energy_length[b];
		late_loss[b] += p_other.late_loss[b];
		late_escape_energy[b] += p_other.late_escape_energy[b];
	}
	late_segment_sum += p_other.late_segment_sum;
	late_segment_count += p_other.late_segment_count;
	late_escapes += p_other.late_escapes;
	paths += p_other.paths;
	rays += p_other.rays;
}

Vector3 get_path_direction(int p_index, int p_count) {
	// A Fibonacci sphere: even over the sphere, and the same for a given count whenever it is asked.
	const float z = 1.0f - 2.0f * ((float)p_index + 0.5f) / (float)p_count;
	const float r = Math::sqrt(MAX(0.0f, 1.0f - z * z));
	const float phi = (float)p_index * 2.39996323f;
	return Vector3(r * Math::cos(phi), z, r * Math::sin(phi));
}

Vector3 get_cosine_direction(const Vector3 &p_normal, PathRandom &r_random) {
	const float u1 = r_random.next_float();
	const float u2 = r_random.next_float();
	const float r = Math::sqrt(u1);
	const float phi = Math::TAU * u2;
	const Vector3 helper = Math::abs(p_normal.x) > 0.9f ? Vector3(0, 1, 0) : Vector3(1, 0, 0);
	const Vector3 tangent = p_normal.cross(helper).normalized();
	const Vector3 bitangent = p_normal.cross(tangent);
	return tangent * (r * Math::cos(phi)) + bitangent * (r * Math::sin(phi)) + p_normal * Math::sqrt(MAX(0.0f, 1.0f - u1));
}

Tail get_tail(const Accumulator &p_acc) {
	Tail tail;
	const double mean_segment = p_acc.late_segment_count > 0 ? p_acc.late_segment_sum / p_acc.late_segment_count : 0.0;
	for (int b = 0; b < BANDS; b++) {
		// Escapes count as a segment of average length that carried the energy they lost: an opening is a surface that
		// absorbs everything.
		const double energy_length = p_acc.late_energy_length[b] + p_acc.late_escape_energy[b] * mean_segment;
		const double loss = p_acc.late_loss[b] + p_acc.late_escape_energy[b];
		if (energy_length < 1e-15 || p_acc.late_energy_length[b] < 1e-15) {
			continue;
		}
		tail.decay_rate[b] = (float)CLAMP(SPEED_OF_SOUND * loss / energy_length, (double)MIN_DECAY_RATE, (double)MAX_DECAY_RATE);
		// Rain per second of energy that is still travelling.
		tail.strength[b] = (float)(p_acc.late_rain[b] / (p_acc.late_energy_length[b] / SPEED_OF_SOUND));
	}
	return tail;
}

// The energy per bin of each band with the tail added.
static void compute_totals(const Accumulator &p_acc, LocalVector<double> r_total[BANDS], Tail &r_tail) {
	r_tail = get_tail(p_acc);
	for (int b = 0; b < BANDS; b++) {
		r_total[b].resize(p_acc.bin_count);
		const double q = Math::exp(-(double)r_tail.decay_rate[b] * BIN_SECONDS);
		const double gain = (double)r_tail.strength[b] * BIN_SECONDS;
		double population = 0.0;
		for (int i = 0; i < p_acc.bin_count; i++) {
			r_total[b][i] = p_acc.energy[b][i] + gain * population;
			population = (population + p_acc.seeds[b][i]) * q;
		}
	}
}

Summary summarize(const Accumulator &p_acc) {
	LocalVector<double> total[BANDS];
	Tail tail;
	compute_totals(p_acc, total, tail);
	static const float window_ends[4] = { 0.02f, 0.08f, 0.25f, 1.0f };
	Summary summary;
	double sum_all = 0.0;
	for (int b = 0; b < BANDS; b++) {
		int bin = 0;
		for (int w = 0; w < 4; w++) {
			const int end = MIN((int)(window_ends[w] / BIN_SECONDS), p_acc.bin_count);
			double sum = 0.0;
			for (; bin < end; bin++) {
				sum += total[b][bin];
			}
			sum_all += sum;
			summary.level_db[b][w] = (float)(10.0 * std::log10(sum + 1e-12));
		}
		summary.decay_rate[b] = tail.decay_rate[b];
	}
	summary.empty = sum_all < 1e-9;
	return summary;
}

// ---- The room probe and the sharing of zones ----

float RoomProbe::decay_rate(int p_band) const {
	// E(t) = exp(-c t (-ln(1 - a)) / mfp): Eyring's, with the mean free path 4V/S read off the probe.
	const float a = CLAMP(absorption[p_band], 0.001f, 0.95f);
	return SPEED_OF_SOUND * -Math::log(1.0f - a) / MAX(mean_distance, 0.05f);
}

float RoomProbe::difference(const RoomProbe &p_other) const {
	float sum = 0.0f;
	for (int b = 0; b < BANDS; b++) {
		// Weighed as two bands' worth, so that the size's share below does not depend on how many bands there are.
		sum += (2.0f / BANDS) * Math::abs(Math::log(decay_rate(b) / p_other.decay_rate(b)));
	}
	return sum + 0.5f * Math::abs(Math::log(MAX(mean_distance, 0.05f) / MAX(p_other.mean_distance, 0.05f)));
}

void share_zones(const ZoneGroup *p_groups, int p_count, int p_zones, const RoomProbe &p_listener, int *r_share) {
	// The order of the groups by weight, heaviest first, the first of equals first.
	LocalVector<int> order;
	order.resize(p_count);
	for (int g = 0; g < p_count; g++) {
		order[g] = g;
	}
	auto weight = [&](int p_group) {
		return p_groups[p_group].loudness * (p_groups[p_group].held ? ZONE_KEEP_BIAS : 1.0f);
	};
	for (int i = 1; i < p_count; i++) {
		const int moving = order[i];
		int j = i - 1;
		while (j >= 0 && weight(order[j]) < weight(moving)) {
			order[j + 1] = order[j];
			j--;
		}
		order[j + 1] = moving;
	}
	const int owners = CLAMP(p_zones, 0, p_count);
	for (int i = 0; i < p_count; i++) {
		r_share[order[i]] = i < owners ? order[i] : -1;
	}
	for (int i = owners; i < p_count; i++) {
		const int g = order[i];
		const RoomProbe &probe = p_groups[g].probe;
		if (!probe.valid) {
			continue; // Nothing to judge by: the listener's room.
		}
		float best = p_listener.valid ? probe.difference(p_listener) : Math::INF;
		for (int k = 0; k < owners; k++) {
			const int owner = order[k];
			if (!p_groups[owner].probe.valid) {
				continue;
			}
			const float difference = probe.difference(p_groups[owner].probe);
			if (difference < best) {
				best = difference;
				r_share[g] = owner;
			}
		}
	}
}

bool Summary::is_similar_to(const Summary &p_other, float p_db, float p_rate, int p_first_window) const {
	if (empty || p_other.empty) {
		return empty == p_other.empty;
	}
	for (int b = 0; b < BANDS; b++) {
		for (int w = p_first_window; w < 4; w++) {
			const float a = level_db[b][w];
			const float c = p_other.level_db[b][w];
			if (a < -80.0f && c < -80.0f) {
				continue;
			}
			if (Math::abs(a - c) > p_db) {
				return false;
			}
		}
		const float ra = decay_rate[b];
		const float rc = p_other.decay_rate[b];
		if (Math::abs(ra - rc) > p_rate * MAX(MAX(ra, rc), 1.0f)) {
			return false;
		}
	}
	return true;
}

void Synthesizer::begin(const Accumulator &p_acc, int p_mix_rate, float p_max_seconds, uint32_t p_seed, Impulse &r_impulse) {
	impulse = &r_impulse;
	r_impulse.left.clear();
	r_impulse.right.clear();
	r_impulse.peak = 0.0f;
	r_impulse.length_seconds = 0.0f;
	done = true;
	Tail tail;
	compute_totals(p_acc, total, tail);
	r_impulse.summary = summarize(p_acc);
	rate = p_mix_rate;
	seed = p_seed;
	bins = p_acc.bin_count;

	// Where the energy is, and where it has fallen 50 dB below its peak (what is left under any sound is not heard).
	LocalVector<double> smooth;
	smooth.resize(bins);
	double peak = 0.0;
	for (int i = 0; i < bins; i++) {
		double sum = 0.0;
		for (int k = MAX(0, i - 1); k <= MIN(bins - 1, i + 1); k++) {
			sum += total[0][k] + total[1][k] + total[2][k];
		}
		smooth[i] = sum / 3.0;
		peak = MAX(peak, smooth[i]);
	}
	if (peak < 1e-9) {
		return; // Open ground: nothing comes back.
	}
	int last = 0;
	for (int i = 0; i < bins; i++) {
		if (smooth[i] >= peak * 1e-5) {
			last = i;
		}
	}
	const float seconds = CLAMP((float)(last + 1) * BIN_SECONDS, 0.1f, p_max_seconds);
	frames = (int)Math::ceil(seconds * p_mix_rate);
	r_impulse.left.resize(frames);
	r_impulse.right.resize(frames);
	channel = 0;
	done = false;
	_begin_channel();
}

void Synthesizer::_begin_channel() {
	position = 0;
	for (int f = 0; f < BANDS - 1; f++) {
		crossovers[f] = Crossover();
	}
	random = PathRandom(seed * 2u + (uint32_t)channel + 7u);
}

bool Synthesizer::step(int p_frames) {
	if (done) {
		return true;
	}
	// The bands are cut from one noise by Linkwitz-Riley crossovers of the fourth order (S. Linkwitz, "Active crossover
	// networks for noncoincident drivers", JAES 24, 1976): 24 dB an octave, so a band that dies quickly is not filled in by
	// its neighbours, and the two sides of a crossover add up to the noise's level, so equal energy in every band is white.
	double low_b[BANDS - 1][3], high_b[BANDS - 1][3], a[BANDS - 1][2];
	for (int f = 0; f < BANDS - 1; f++) {
		const AudioOcclusion::BiquadCoefficients c = AudioOcclusion::get_lowpass_coefficients(BAND_SPLIT_HZ[f], (float)rate);
		low_b[f][0] = c.b0;
		low_b[f][1] = c.b1;
		low_b[f][2] = c.b2;
		// The Butterworth high-pass with the same poles: unity at the Nyquist frequency, a double zero at 0 Hz.
		high_b[f][0] = (1.0 - c.a1 + c.a2) * 0.25;
		high_b[f][1] = -2.0 * high_b[f][0];
		high_b[f][2] = high_b[f][0];
		a[f][0] = c.a1;
		a[f][1] = c.a2;
	}
	const double samples_per_bin = (double)rate * BIN_SECONDS;
	const int fade_frames = MAX(1, frames / 10);
	LocalVector<float> &out = channel == 0 ? impulse->left : impulse->right;
	const int end = MIN(frames, position + p_frames);
	for (int n = position; n < end; n++) {
		const double bin_position = (double)n / samples_per_bin - 0.5;
		const int j = (int)Math::floor(bin_position);
		const double t = bin_position - j;
		double amplitude[BANDS];
		for (int b = 0; b < BANDS; b++) {
			const double e0 = total[b][CLAMP(j, 0, bins - 1)];
			const double e1 = total[b][CLAMP(j + 1, 0, bins - 1)];
			const double density = (e0 + (e1 - e0) * t) / samples_per_bin;
			amplitude[b] = std::sqrt(MAX(density, 0.0));
		}
		const double x = ((double)random.next_float() * 2.0 - 1.0) * 1.7320508075688772;
		// Each crossover splits what the one below it left.
		double rest = x;
		double sample = 0.0;
		for (int f = 0; f < BANDS - 1; f++) {
			Crossover &split = crossovers[f];
			const double low = split.low[1].process(low_b[f], a[f], split.low[0].process(low_b[f], a[f], rest));
			rest = split.high[1].process(high_b[f], a[f], split.high[0].process(high_b[f], a[f], rest));
			sample += amplitude[f] * low;
		}
		sample += amplitude[BANDS - 1] * rest;
		if (n >= frames - fade_frames) {
			const double u = (double)(frames - n) / fade_frames;
			sample *= 0.5 - 0.5 * std::cos(Math::PI * u);
		}
		out[n] = (float)sample;
		impulse->peak = MAX(impulse->peak, Math::abs((float)sample));
	}
	position = end;
	if (position >= frames) {
		if (channel == 0) {
			channel = 1;
			_begin_channel();
		} else {
			_finish();
		}
	}
	return done;
}

void Synthesizer::_finish() {
	if (impulse->peak > MAX_IMPULSE_PEAK) {
		const float scale = MAX_IMPULSE_PEAK / impulse->peak;
		for (float &sample : impulse->left) {
			sample *= scale;
		}
		for (float &sample : impulse->right) {
			sample *= scale;
		}
		impulse->peak = MAX_IMPULSE_PEAK;
	}
	impulse->length_seconds = (float)frames / (float)rate;
	done = true;
}

void synthesize(const Accumulator &p_acc, int p_mix_rate, float p_max_seconds, uint32_t p_seed, Impulse &r_impulse) {
	Synthesizer synthesizer;
	synthesizer.begin(p_acc, p_mix_rate, p_max_seconds, p_seed, r_impulse);
	while (!synthesizer.step(1 << 20)) {
	}
}

} // namespace AudioReverb

using namespace AudioReverb;

// ---- The convolution ----

namespace {

// A radix-2 FFT of FFT_SIZE points.
struct FFTTables {
	float cos_table[FFT_SIZE / 2];
	float sin_table[FFT_SIZE / 2];
	uint16_t reversed[FFT_SIZE];

	FFTTables() {
		for (int i = 0; i < FFT_SIZE / 2; i++) {
			const double angle = -2.0 * Math::PI * i / FFT_SIZE;
			cos_table[i] = (float)std::cos(angle);
			sin_table[i] = (float)std::sin(angle);
		}
		int bits = 0;
		while ((1 << bits) < FFT_SIZE) {
			bits++;
		}
		for (int i = 0; i < FFT_SIZE; i++) {
			int r = 0;
			for (int b = 0; b < bits; b++) {
				if (i & (1 << b)) {
					r |= 1 << (bits - 1 - b);
				}
			}
			reversed[i] = (uint16_t)r;
		}
	}

	// In place. The inverse is not scaled.
	void transform(float *p_re, float *p_im, bool p_inverse) const {
		for (int i = 0; i < FFT_SIZE; i++) {
			const int j = reversed[i];
			if (j > i) {
				SWAP(p_re[i], p_re[j]);
				SWAP(p_im[i], p_im[j]);
			}
		}
		const float sign = p_inverse ? -1.0f : 1.0f;
		for (int size = 2; size <= FFT_SIZE; size <<= 1) {
			const int half = size / 2;
			const int step = FFT_SIZE / size;
			for (int start = 0; start < FFT_SIZE; start += size) {
				for (int k = 0; k < half; k++) {
					const float wr = cos_table[k * step];
					const float wi = sign * sin_table[k * step];
					const int a = start + k;
					const int b = a + half;
					const float tr = p_re[b] * wr - p_im[b] * wi;
					const float ti = p_re[b] * wi + p_im[b] * wr;
					p_re[b] = p_re[a] - tr;
					p_im[b] = p_im[a] - ti;
					p_re[a] += tr;
					p_im[a] += ti;
				}
			}
		}
	}
};

const FFTTables &get_fft_tables() {
	static const FFTTables tables;
	return tables;
}

} // namespace

void AudioReverbImpulse::set_samples(int p_rate, const float *p_left, const float *p_right, int p_frames) {
	rate = p_rate;
	for (int ch = 0; ch < 2; ch++) {
		const float *source = ch == 0 ? p_left : p_right;
		channels[ch].resize(p_frames);
		for (int i = 0; i < p_frames; i++) {
			channels[ch][i] = source[i];
		}
	}
	prepared = false;
	prepare_next = 0;
}

void AudioReverbImpulse::prepare() {
	while (!prepare_step(1 << 20)) {
	}
}

bool AudioReverbImpulse::prepare_step(int p_partitions) {
	MutexLock lock(prepare_mutex);
	if (prepared) {
		return true;
	}
	const FFTTables &fft = get_fft_tables();
	const int frames = get_frames();
	if (prepare_next == 0) {
		partition_count = MAX(1, (frames + BLOCK_FRAMES - 1) / BLOCK_FRAMES);
		for (int ch = 0; ch < 2; ch++) {
			spectrum_re[ch].resize((uint32_t)partition_count * SPECTRUM_SIZE);
			spectrum_im[ch].resize((uint32_t)partition_count * SPECTRUM_SIZE);
		}
	}
	float re[FFT_SIZE];
	float im[FFT_SIZE];
	const int end = MIN(partition_count, prepare_next + p_partitions);
	for (int p = prepare_next; p < end; p++) {
		// Both ears in one transform: the left in the real part and the right in the imaginary part.
		for (int i = 0; i < FFT_SIZE; i++) {
			const int n = p * BLOCK_FRAMES + i;
			re[i] = (i < BLOCK_FRAMES && n < frames) ? channels[0][n] : 0.0f;
			im[i] = (i < BLOCK_FRAMES && n < frames) ? channels[1][n] : 0.0f;
		}
		fft.transform(re, im, false);
		for (int k = 0; k < SPECTRUM_SIZE; k++) {
			const int m = (FFT_SIZE - k) % FFT_SIZE;
			const float zr = re[k], zi = im[k], wr = re[m], wi = im[m];
			const uint32_t index = (uint32_t)p * SPECTRUM_SIZE + k;
			spectrum_re[0][index] = 0.5f * (zr + wr);
			spectrum_im[0][index] = 0.5f * (zi - wi);
			spectrum_re[1][index] = 0.5f * (zi + wi);
			spectrum_im[1][index] = -0.5f * (zr - wr);
		}
	}
	prepare_next = end;
	if (prepare_next >= partition_count) {
		prepared = true;
	}
	return prepared;
}

void AudioReverbConvolver::_start_engine(Engine &r_engine, const Ref<AudioReverbImpulse> &p_impulse) {
	r_engine.impulse = p_impulse;
	const uint32_t size = (uint32_t)p_impulse->get_partition_count() * SPECTRUM_SIZE;
	r_engine.history_re.resize(size);
	r_engine.history_im.resize(size);
	for (uint32_t i = 0; i < size; i++) {
		r_engine.history_re[i] = 0.0f;
		r_engine.history_im[i] = 0.0f;
	}
	r_engine.position = 0;
	r_engine.previous_block.resize(BLOCK_FRAMES);
	for (int i = 0; i < BLOCK_FRAMES; i++) {
		r_engine.previous_block[i] = 0.0f;
	}
	r_engine.silent_blocks = 0;
}

void AudioReverbConvolver::_run_engine(Engine &r_engine, const float *p_input, float *r_left, float *r_right) {
	const int partitions = r_engine.impulse->get_partition_count();
	bool silent = true;
	for (int i = 0; i < BLOCK_FRAMES; i++) {
		if (p_input[i] != 0.0f) {
			silent = false;
			break;
		}
	}
	if (silent) {
		// Once as many silent blocks as the impulse response has partitions have gone through, the history is all zeros
		// and the output is too.
		if (r_engine.silent_blocks >= partitions) {
			for (int i = 0; i < BLOCK_FRAMES; i++) {
				r_left[i] = 0.0f;
				r_right[i] = 0.0f;
			}
			return;
		}
		r_engine.silent_blocks++;
	} else {
		r_engine.silent_blocks = 0;
	}

	const FFTTables &fft = get_fft_tables();
	float re[FFT_SIZE];
	float im[FFT_SIZE];
	for (int i = 0; i < BLOCK_FRAMES; i++) {
		re[i] = r_engine.previous_block[i];
		re[BLOCK_FRAMES + i] = p_input[i];
		r_engine.previous_block[i] = p_input[i];
	}
	for (int i = 0; i < FFT_SIZE; i++) {
		im[i] = 0.0f;
	}
	fft.transform(re, im, false);
	{
		float *history_re = r_engine.history_re.ptr() + (uint32_t)r_engine.position * SPECTRUM_SIZE;
		float *history_im = r_engine.history_im.ptr() + (uint32_t)r_engine.position * SPECTRUM_SIZE;
		for (int k = 0; k < SPECTRUM_SIZE; k++) {
			history_re[k] = re[k];
			history_im[k] = im[k];
		}
	}

	float acc_re[2][SPECTRUM_SIZE];
	float acc_im[2][SPECTRUM_SIZE];
	for (int ch = 0; ch < 2; ch++) {
		for (int k = 0; k < SPECTRUM_SIZE; k++) {
			acc_re[ch][k] = 0.0f;
			acc_im[ch][k] = 0.0f;
		}
	}
	for (int p = 0; p < partitions; p++) {
		const int slot = (r_engine.position - p + partitions) % partitions;
		const float *x_re = r_engine.history_re.ptr() + (uint32_t)slot * SPECTRUM_SIZE;
		const float *x_im = r_engine.history_im.ptr() + (uint32_t)slot * SPECTRUM_SIZE;
		for (int ch = 0; ch < 2; ch++) {
			const float *h_re = r_engine.impulse->get_spectrum_re(ch) + (uint32_t)p * SPECTRUM_SIZE;
			const float *h_im = r_engine.impulse->get_spectrum_im(ch) + (uint32_t)p * SPECTRUM_SIZE;
			float *a_re = acc_re[ch];
			float *a_im = acc_im[ch];
			for (int k = 0; k < SPECTRUM_SIZE; k++) {
				a_re[k] += x_re[k] * h_re[k] - x_im[k] * h_im[k];
				a_im[k] += x_re[k] * h_im[k] + x_im[k] * h_re[k];
			}
		}
	}
	r_engine.position = (r_engine.position + 1) % partitions;

	// Both ears in one inverse transform: the left in the real part and the right in the imaginary part.
	for (int k = 0; k < SPECTRUM_SIZE; k++) {
		re[k] = acc_re[0][k] - acc_im[1][k];
		im[k] = acc_im[0][k] + acc_re[1][k];
	}
	for (int k = SPECTRUM_SIZE; k < FFT_SIZE; k++) {
		const int m = FFT_SIZE - k;
		re[k] = acc_re[0][m] + acc_im[1][m];
		im[k] = -acc_im[0][m] + acc_re[1][m];
	}
	fft.transform(re, im, true);
	const float scale = 1.0f / FFT_SIZE;
	for (int i = 0; i < BLOCK_FRAMES; i++) {
		r_left[i] = re[BLOCK_FRAMES + i] * scale;
		r_right[i] = im[BLOCK_FRAMES + i] * scale;
	}
}

void AudioReverbConvolver::set_impulse(const Ref<AudioReverbImpulse> &p_impulse, int p_mix_rate) {
	ERR_FAIL_COND(p_impulse.is_null());
	p_impulse->prepare();
	pending = p_impulse;
	fade_frames = MAX(1, (int)Math::round(CROSSFADE_SECONDS * p_mix_rate));
}

void AudioReverbConvolver::reset() {
	has_current = false;
	has_outgoing = false;
	pending.unref();
	engines[0].impulse.unref();
	engines[1].impulse.unref();
	fade_frames_done = 0;
}

void AudioReverbConvolver::process(const float *p_input, AudioFrame *p_output, int p_frames, float p_level) {
	ERR_FAIL_COND(p_frames != BLOCK_FRAMES);
	// A result that arrives during a fade waits for it to end.
	if (pending.is_valid() && !has_outgoing && (!has_current || fade_frames_done >= fade_frames)) {
		if (has_current) {
			has_outgoing = true;
			current = 1 - current;
		} else {
			current = 0;
		}
		_start_engine(engines[current], pending);
		has_current = true;
		pending.unref();
		fade_frames_done = 0;
	}
	if (!has_current) {
		return;
	}
	float new_l[BLOCK_FRAMES];
	float new_r[BLOCK_FRAMES];
	_run_engine(engines[current], p_input, new_l, new_r);
	if (has_outgoing) {
		float old_l[BLOCK_FRAMES];
		float old_r[BLOCK_FRAMES];
		_run_engine(engines[1 - current], p_input, old_l, old_r);
		for (int i = 0; i < BLOCK_FRAMES; i++) {
			const float g = MIN(1.0f, (float)(fade_frames_done + i) / (float)fade_frames);
			p_output[i].left += (new_l[i] * g + old_l[i] * (1.0f - g)) * p_level;
			p_output[i].right += (new_r[i] * g + old_r[i] * (1.0f - g)) * p_level;
		}
		fade_frames_done += BLOCK_FRAMES;
		if (fade_frames_done >= fade_frames) {
			has_outgoing = false;
			engines[1 - current].impulse.unref();
		}
	} else if (fade_frames_done < fade_frames) {
		for (int i = 0; i < BLOCK_FRAMES; i++) {
			const float g = MIN(1.0f, (float)(fade_frames_done + i) / (float)fade_frames);
			p_output[i].left += new_l[i] * g * p_level;
			p_output[i].right += new_r[i] * g * p_level;
		}
		fade_frames_done += BLOCK_FRAMES;
	} else {
		for (int i = 0; i < BLOCK_FRAMES; i++) {
			p_output[i].left += new_l[i] * p_level;
			p_output[i].right += new_r[i] * p_level;
		}
	}
}

void AudioReverbSend::process(const AudioFrame *p_buffer, int p_frames, float p_target_gain, float *r_mix) {
	if (!started) {
		started = true;
		gain = p_target_gain;
	}
	const double alpha = 1.0 - std::exp(-1.0 / (double)SEND_TIME_CONSTANT_FRAMES);
	const double target = p_target_gain;
	for (int i = 0; i < p_frames; i++) {
		r_mix[i] += (float)((0.5 * ((double)p_buffer[i].left + (double)p_buffer[i].right)) * gain);
		gain += (target - gain) * alpha;
	}
	if (Math::abs(gain - target) < 1e-9) {
		gain = target;
	}
}
