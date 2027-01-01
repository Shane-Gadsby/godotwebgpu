/**************************************************************************/
/*  audio_diffraction.cpp                                                 */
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

#include "audio_diffraction.h"

namespace AudioDiffraction {

float get_barrier_attenuation_db(float p_fresnel_number) {
	if (p_fresnel_number <= 1e-6f) {
		return 5.0f;
	}
	const float x = Math::sqrt((float)Math::TAU * p_fresnel_number);
	return 5.0f + 20.0f * Math::log(x / Math::tanh(x)) / (float)Math::log(10.0);
}

float get_path_attenuation_db(const Path &p_path, float p_direct_length, float p_hz) {
	const float wavelength = SPEED_OF_SOUND / p_hz;
	float n = 2.0f * MAX(0.0f, p_path.length - p_direct_length) / wavelength;
	float limit = SINGLE_EDGE_LIMIT_DB;
	if (p_path.edge_spacing > 0.0f) {
		const float ratio = 5.0f * wavelength / p_path.edge_spacing;
		n *= (1.0f + ratio * ratio) / (1.0f / 3.0f + ratio * ratio);
		limit = DOUBLE_EDGE_LIMIT_DB;
	}
	return MIN(get_barrier_attenuation_db(n), limit);
}

void get_band_energies(const Paths &p_paths, float r_energy[BANDS]) {
	for (int band = 0; band < BANDS; band++) {
		float energy = 0.0f;
		for (int i = 0; i < p_paths.count; i++) {
			const Path &path = p_paths.paths[i];
			const float spreading = MIN(1.0f, p_paths.direct_length / MAX(path.length, 0.05f));
			energy += spreading * spreading * Math::pow(10.0f, -0.1f * get_path_attenuation_db(path, p_paths.direct_length, BAND_HZ[band]));
		}
		r_energy[band] = MIN(energy, 1.0f);
	}
}

// The power response of the occlusion low-pass (a Butterworth) at a frequency.
static float lowpass_power(float p_hz, float p_cutoff_hz) {
	const float ratio = p_hz / p_cutoff_hz;
	return 1.0f / (1.0f + ratio * ratio * ratio * ratio);
}

// What the occlusion chain (low shelf, low-pass and gain, squared) lets through of one band.
static float wall_power(float p_hz, float p_gain, float p_cutoff_hz, float p_low_gain) {
	const float shelf = p_low_gain == 1.0f ? 1.0f : AudioOcclusion::get_low_shelf_power(p_hz, p_low_gain);
	return p_gain * p_gain * shelf * lowpass_power(p_hz, p_cutoff_hz);
}

static void get_total_energies(const Paths &p_paths, float p_share, float p_gain, float p_cutoff_hz, float p_low_gain, float r_energy[BANDS]) {
	float diffracted[BANDS];
	get_band_energies(p_paths, diffracted);
	for (int band = 0; band < BANDS; band++) {
		r_energy[band] = MIN(1.0f, wall_power(BAND_HZ[band], p_gain, p_cutoff_hz, p_low_gain) + p_share * diffracted[band]);
	}
}

void combine(const Paths &p_paths, float p_share, float p_gain, float p_cutoff_hz, float &r_gain, float &r_cutoff_hz, float &r_low_gain) {
	const float wall_low_gain = r_low_gain;
	r_gain = p_gain;
	r_cutoff_hz = p_cutoff_hz;
	if (p_paths.count == 0 || p_share <= 0.0f) {
		return;
	}
	float energy[BANDS];
	get_total_energies(p_paths, p_share, p_gain, p_cutoff_hz, wall_low_gain, energy);

	// The cutoff and shelf whose response has the nearest shape (least squares in dB over the bands, the level left
	// free), from a quarter octave grid of cutoffs, a few shelves and the wall's own, so that a way round that adds
	// nothing changes nothing. A way round bends the bass more than the treble, which the shelf is there for. Then the
	// gain that keeps the summed energy: pink noise comes out as loud as the two together.
	const float low_gains[] = { wall_low_gain, 1.0f, 1.4142135f, 2.0f, 2.828427f, 4.0f };
	float best_error = Math::INF;
	for (const float low_gain : low_gains) {
		float shelf[BANDS];
		for (int band = 0; band < BANDS; band++) {
			shelf[band] = low_gain == 1.0f ? 1.0f : AudioOcclusion::get_low_shelf_power(BAND_HZ[band], low_gain);
		}
		for (int step = -1; step <= 36; step++) {
			const float cutoff = step < 0 ? p_cutoff_hz : MIN(AudioOcclusion::OPEN_CUTOFF_HZ, AudioOcclusion::MIN_CUTOFF_HZ * Math::pow(2.0f, step * 0.25f));
			float difference[BANDS];
			float mean = 0.0f;
			float wanted = 0.0f;
			float given = 0.0f;
			for (int band = 0; band < BANDS; band++) {
				const float response = shelf[band] * lowpass_power(BAND_HZ[band], cutoff);
				difference[band] = Math::log(MAX(energy[band], 1e-12f) / MAX(response, 1e-12f));
				mean += difference[band] / BANDS;
				wanted += energy[band];
				given += response;
			}
			float error = 0.0f;
			for (int band = 0; band < BANDS; band++) {
				error += (difference[band] - mean) * (difference[band] - mean);
			}
			if (error < best_error - 1e-6f) {
				best_error = error;
				r_cutoff_hz = cutoff;
				r_low_gain = low_gain;
				r_gain = MIN(1.0f, Math::sqrt(wanted / given));
			}
		}
	}
}

Vector3 get_bend(const Paths &p_paths, float p_share, float p_gain, float p_cutoff_hz, const Vector3 &p_to_source, float p_low_gain) {
	if (p_paths.count == 0 || p_share <= 0.0f) {
		return Vector3();
	}
	float through = 0.0f;
	for (int band = 0; band < BANDS; band++) {
		through += wall_power(BAND_HZ[band], p_gain, p_cutoff_hz, p_low_gain);
	}
	const Vector3 direct = p_to_source.normalized();
	Vector3 sum = direct * through;
	for (int i = 0; i < p_paths.count; i++) {
		Paths one;
		one.direct_length = p_paths.direct_length;
		one.paths[0] = p_paths.paths[i];
		one.count = 1;
		float energy[BANDS];
		get_band_energies(one, energy);
		float total = 0.0f;
		for (int band = 0; band < BANDS; band++) {
			total += p_share * energy[band];
		}
		sum += p_paths.paths[i].toward * total;
	}
	// Ways round on opposite sides that cancel leave no direction: the sound stays where it is.
	if (sum.length_squared() < 1e-8f) {
		return Vector3();
	}
	return sum.normalized() - direct;
}

} // namespace AudioDiffraction
