/**************************************************************************/
/*  ocean_spectrum.h                                                      */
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

#include "core/math/vector2.h"
#include "core/math/vector3.h"
#include "core/math/vector4.h"
#include "core/templates/local_vector.h"
#include "core/templates/vector.h"

// The statistics of the sea: a JONSWAP wind sea and a swell, split into cascades of an FFT grid, and the small set of
// strongest modes the CPU evaluates for height queries. The GPU simulation (OceanGPU) and the CPU queries read the
// same h0 values, so a buoyancy query lands on the same wave the player sees. See webgpu_notes/TASKS.md section 2.79.
struct OceanSettings {
	int resolution = 256; // Texels per cascade side: 128, 256 or 512.
	int cascade_count = 4; // 2 to 4.
	float tile_length = 400.0f; // Meters of cascade 0's tile; each further cascade is tile_ratio times smaller.
	float tile_ratio = 4.0f;
	float wind_speed = 10.0f; // m/s, at 10 m.
	float wind_direction = 0.0f; // Radians, the direction the waves travel in the world's XZ plane (x = cos, z = sin).
	float fetch = 100000.0f; // Meters of open water the wind blew over.
	float swell = 0.3f; // Energy of the long swell, relative to the wind sea.
	float swell_direction = 0.7f; // Radians.
	float height_scale = 1.0f;
	float choppiness = 1.0f; // Lambda: how far the crests are pushed together.
	uint32_t seed = 0;

	bool spectrum_equals(const OceanSettings &p_other) const;
};

class OceanSpectrum {
public:
	// The spectrum repeats after this many seconds: wave speeds are rounded to a multiple of 2 pi / LOOP_PERIOD so
	// that the phase of every wave is a precise number however long the game has run.
	static constexpr float LOOP_PERIOD = 512.0f;
	static constexpr int MAX_CASCADES = 4;
	// How many cascades the CPU evaluates: the long waves; the rest are ripples that do not move a boat.
	static constexpr int QUERY_CASCADES = 2;
	// Each cascade is sampled this many tiles shifted (the same offsets the water shader uses), so the repetitions of
	// the different cascades do not line up.
	static constexpr double CASCADE_OFFSET_X = 0.37;
	static constexpr double CASCADE_OFFSET_Z = 0.61;

private:
	struct QueryMode {
		int cascade = 0;
		int m = 0;
		int n = 0;
		float kx = 0.0f;
		float kz = 0.0f;
		float k = 0.0f;
		float h0_re = 0.0f;
		float h0_im = 0.0f;
		float hm_re = 0.0f; // h0(-k), conjugate not applied.
		float hm_im = 0.0f;
		float omega = 0.0f;
	};

	// The mode's five complex amplitudes at the current time.
	struct QueryCoef {
		float h_re, h_im; // Height.
		float dx_re, dx_im; // Horizontal displacement x, before choppiness.
		float dz_re, dz_im;
		float sx_re, sx_im; // Slope.
		float sz_re, sz_im;
	};

	OceanSettings settings;
	bool has_settings = false;
	LocalVector<float> h0[MAX_CASCADES]; // RGBA32F, row major.
	float tile_len[MAX_CASCADES] = {};

	LocalVector<QueryMode> modes;
	LocalVector<QueryCoef> coefs;
	double coefs_time = -1.0e30;
	int max_index[QUERY_CASCADES] = {};
	float query_energy_fraction = 1.0f;

	struct GenerateContext {
		int cascade_count;
	};
	static void _gaussian_pair(uint32_t p_seed, int p_cascade, int p_m, int p_n, double &r_a, double &r_b);
	void _generate_row(uint32_t p_element, GenerateContext *p_context);
	void _select_query_modes();

public:
	// Rebuilds the spectrum. Every mode keeps its phase while the seed is the same, whatever else changes.
	void set_settings(const OceanSettings &p_settings);
	const OceanSettings &get_settings() const { return settings; }
	float get_tile_length(int p_cascade) const { return tile_len[p_cascade]; }

	// The cascade's initial spectrum as the bytes of an RGBA32F image (resolution^2 texels).
	Vector<uint8_t> get_h0_bytes(int p_cascade) const;

	// The statistics of one cascade's waves, time averaged: the mean square slope (xx, zz, xz in the world's axes) in
	// x, y and z, and the mean square height in w. The slope part is what a pixel that cannot resolve the cascade sees as
	// roughness (Parseval: the sum of k_i k_j |h|^2 over its modes).
	Vector4 get_wave_statistics(int p_cascade) const;

	// Fraction of the first cascades' wave energy the query modes carry, and how many modes that took.
	float get_query_energy_fraction() const { return query_energy_fraction; }
	int get_query_mode_count() const { return modes.size(); }

	// Time in seconds since the start. Cheap when it is the time of the last call.
	void update_time(double p_time);
	// The displaced surface above p_xz (the point whose displaced position is p_xz, found by fixed point iteration):
	// height, and optionally the surface normal.
	float get_height(const Vector2 &p_xz, Vector3 *r_normal = nullptr) const;
	// Where the surface point that rests at p_xz in calm water has been moved to by the waves.
	Vector3 get_displaced_position(const Vector2 &p_xz) const;

private:
	// Sums over the modes at p_xz: out is (dx, dy, dz) and, when asked, slopes.
	// p_need_height false skips the height sum, for the fixed point iterations that only need the sideways push.
	void _evaluate(const Vector2 &p_xz, Vector3 &r_disp, Vector2 *r_slope, bool p_need_height = true) const;
};
