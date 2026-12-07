/**************************************************************************/
/*  ocean_spectrum.cpp                                                    */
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

#include "ocean_spectrum.h"

#include "core/math/random_pcg.h"
#include "core/object/worker_thread_pool.h"

#include <cmath>

template <typename T>
struct OceanDescending {
	_FORCE_INLINE_ bool operator()(const T &p_a, const T &p_b) const { return p_a.energy > p_b.energy; }
};

static constexpr double GRAVITY = 9.81;
static constexpr double TAU_D = 6.283185307179586;

// Splitmix64: the random numbers of a mode come from its identity (seed, cascade, lattice index) and not from a stream,
// so a mode has the same phase whatever the grid size is. The long waves a boat rides are then the same on every quality.
static uint64_t mix64(uint64_t p_x) {
	p_x += 0x9E3779B97F4A7C15ull;
	p_x = (p_x ^ (p_x >> 30)) * 0xBF58476D1CE4E5B9ull;
	p_x = (p_x ^ (p_x >> 27)) * 0x94D049BB133111EBull;
	return p_x ^ (p_x >> 31);
}

void OceanSpectrum::_gaussian_pair(uint32_t p_seed, int p_cascade, int p_m, int p_n, double &r_a, double &r_b) {
	uint64_t h = mix64(((uint64_t)p_seed << 32) ^ ((uint64_t)p_cascade << 28) ^ ((uint64_t)(p_m + 4096) << 14) ^ (uint64_t)(p_n + 4096));
	const double u1 = ((double)(h >> 11) + 0.5) / 9007199254740992.0;
	h = mix64(h);
	const double u2 = (double)(h >> 11) / 9007199254740992.0;
	const double r = std::sqrt(-2.0 * std::log(u1));
	r_a = r * std::cos(TAU_D * u2);
	r_b = r * std::sin(TAU_D * u2);
}

bool OceanSettings::spectrum_equals(const OceanSettings &p_other) const {
	return resolution == p_other.resolution && cascade_count == p_other.cascade_count && tile_length == p_other.tile_length &&
			tile_ratio == p_other.tile_ratio && wind_speed == p_other.wind_speed && wind_direction == p_other.wind_direction &&
			fetch == p_other.fetch && swell == p_other.swell && swell_direction == p_other.swell_direction &&
			height_scale == p_other.height_scale && seed == p_other.seed;
}

// JONSWAP: S(w) = alpha g^2 w^-5 exp(-1.25 (wp / w)^4) gamma^r, the one sided frequency spectrum of a fetch limited sea.
static double jonswap(double p_w, double p_wp, double p_alpha, double p_gamma) {
	if (p_w <= 1e-6) {
		return 0.0;
	}
	const double sigma = p_w <= p_wp ? 0.07 : 0.09;
	const double d = (p_w - p_wp) / (sigma * p_wp);
	const double r = std::exp(-0.5 * d * d);
	const double ratio = p_wp / p_w;
	return p_alpha * GRAVITY * GRAVITY * std::pow(p_w, -5.0) * std::exp(-1.25 * ratio * ratio * ratio * ratio) * std::pow(p_gamma, r);
}

// Longuet-Higgins spreading cos^(2s)(theta / 2), normalised to integrate to one over the circle.
static double spreading(double p_theta, double p_s) {
	const double c = std::cos(0.5 * p_theta);
	if (c <= 0.0) {
		return 0.0;
	}
	const double norm = std::exp(std::lgamma(p_s + 1.0) - std::lgamma(p_s + 0.5)) / (2.0 * std::sqrt(3.141592653589793));
	return norm * std::pow(c, 2.0 * p_s);
}

void OceanSpectrum::set_settings(const OceanSettings &p_settings) {
	OceanSettings s = p_settings;
	s.resolution = s.resolution <= 128 ? 128 : (s.resolution <= 256 ? 256 : 512);
	s.cascade_count = CLAMP(s.cascade_count, 2, MAX_CASCADES);
	s.tile_length = MAX(s.tile_length, 10.0f);
	s.tile_ratio = CLAMP(s.tile_ratio, 2.0f, 8.0f);
	s.wind_speed = CLAMP(s.wind_speed, 0.0f, 80.0f);
	s.fetch = MAX(s.fetch, 1000.0f);

	const bool same = has_settings && s.spectrum_equals(settings);
	settings = s;
	has_settings = true;
	if (same) {
		return;
	}

	for (int c = 0; c < MAX_CASCADES; c++) {
		tile_len[c] = settings.tile_length / Math::pow(settings.tile_ratio, (float)c);
	}

	const uint32_t n = settings.resolution;
	for (int c = 0; c < MAX_CASCADES; c++) {
		h0[c].resize(c < settings.cascade_count ? (size_t)n * n * 4 : 0);
	}

	GenerateContext context;
	context.cascade_count = settings.cascade_count;
	WorkerThreadPool *pool = WorkerThreadPool::get_singleton();
	const int elements = n * settings.cascade_count;
	if (pool) {
		WorkerThreadPool::GroupID group = pool->add_template_group_task(this, &OceanSpectrum::_generate_row, &context, elements, -1, true, SNAME("OceanSpectrum"));
		pool->wait_for_group_task_completion(group);
	} else {
		for (int i = 0; i < elements; i++) {
			_generate_row(i, &context);
		}
	}

	_select_query_modes();
	coefs_time = -1.0e30;
}

// One row of one cascade: element = cascade * resolution + row.
void OceanSpectrum::_generate_row(uint32_t p_element, GenerateContext *p_context) {
	const int n = settings.resolution;
	const int cascade = p_element / n;
	const int row = p_element % n;
	const bool last = cascade == settings.cascade_count - 1;
	const double tile = tile_len[cascade];
	const double dk = TAU_D / tile;
	const double k_max = TAU_D / tile * (n / 4.0);
	const double k_min = cascade == 0 ? 0.0 : TAU_D / tile_len[cascade - 1] * (n / 4.0);
	const double omega0 = TAU_D / LOOP_PERIOD;

	const double wind = MAX((double)settings.wind_speed, 0.5);
	const double fetch = settings.fetch;
	const double alpha = 0.076 * std::pow(wind * wind / (fetch * GRAVITY), 0.22);
	const double wp = 22.0 * std::pow(GRAVITY * GRAVITY / (wind * fetch), 1.0 / 3.0);
	const double wp_swell = wp * 0.65;
	const double alpha_swell = alpha * 1.6;
	const double wind_dir = settings.wind_direction;
	const double swell_dir = settings.swell_direction;
	const double swell_amount = settings.swell;
	const bool has_wind = settings.wind_speed > 0.05f;

	const int zi = row < n / 2 ? row : row - n;
	float *out = h0[cascade].ptr() + (size_t)row * n * 4;
	for (int col = 0; col < n; col++) {
		const int xi = col < n / 2 ? col : col - n;
		float *o = out + col * 4;
		o[0] = o[1] = o[2] = o[3] = 0.0f;
		if (xi == 0 && zi == 0) {
			continue;
		}
		const double kx = dk * xi;
		const double kz = dk * zi;
		const double k = std::sqrt(kx * kx + kz * kz);
		if (k < k_min || (!last && k >= k_max)) {
			continue;
		}
		if (last && (std::abs(xi) >= n / 2 || std::abs(zi) >= n / 2)) {
			continue;
		}
		const double w = std::sqrt(GRAVITY * k);
		const double dw_dk = GRAVITY / (2.0 * w);
		const double theta = std::atan2(kz, kx);

		double phi = 0.0; // The wave spectrum per unit area of wave number space.
		if (has_wind) {
			double ratio = w / wp;
			double s = 10.0 * (ratio <= 1.0 ? std::pow(ratio, 5.0) : std::pow(ratio, -2.5));
			s = CLAMP(s, 1.0, 60.0);
			phi += jonswap(w, wp, alpha, 3.3) * spreading(theta - wind_dir, s);
		}
		if (swell_amount > 0.0) {
			phi += swell_amount * jonswap(w, wp_swell, alpha_swell, 6.0) * spreading(theta - swell_dir, 30.0);
		}
		phi *= dw_dk / k;
		if (phi <= 0.0) {
			continue;
		}
		const double amp = 0.5 * dk * std::sqrt(phi) * settings.height_scale;
		double g0, g1;
		_gaussian_pair(settings.seed, cascade, xi, zi, g0, g1);
		o[0] = (float)(g0 * amp);
		o[1] = (float)(g1 * amp);
		const int j = MAX(1, (int)std::lround(w / omega0));
		o[2] = (float)(j * omega0);
	}
}

Vector<uint8_t> OceanSpectrum::get_h0_bytes(int p_cascade) const {
	Vector<uint8_t> bytes;
	ERR_FAIL_INDEX_V(p_cascade, settings.cascade_count, bytes);
	bytes.resize(h0[p_cascade].size() * sizeof(float));
	memcpy(bytes.ptrw(), h0[p_cascade].ptr(), bytes.size());
	return bytes;
}

Vector4 OceanSpectrum::get_wave_statistics(int p_cascade) const {
	ERR_FAIL_INDEX_V(p_cascade, settings.cascade_count, Vector4());
	const int n = settings.resolution;
	const double dk = TAU_D / tile_len[p_cascade];
	double xx = 0.0;
	double zz = 0.0;
	double xz = 0.0;
	double hh = 0.0;
	for (int y = 0; y < n; y++) {
		const int zi = y < n / 2 ? y : y - n;
		for (int x = 0; x < n; x++) {
			const int xi = x < n / 2 ? x : x - n;
			const float *a = h0[p_cascade].ptr() + ((size_t)y * n + x) * 4;
			const float *b = h0[p_cascade].ptr() + ((size_t)((n - y) & (n - 1)) * n + ((n - x) & (n - 1))) * 4;
			// Both travelling directions of the mode, averaged over time: the cross term turns with the wave and cancels.
			const double e = (double)a[0] * a[0] + (double)a[1] * a[1] + (double)b[0] * b[0] + (double)b[1] * b[1];
			const double kx = dk * xi;
			const double kz = dk * zi;
			xx += kx * kx * e;
			zz += kz * kz * e;
			xz += kx * kz * e;
			hh += e;
		}
	}
	return Vector4((real_t)xx, (real_t)zz, (real_t)xz, (real_t)hh);
}

// The strongest modes of the long cascades, as many as carry 99.9% of their wave energy (and at most MAX_QUERY_MODES).
void OceanSpectrum::_select_query_modes() {
	static constexpr int MAX_QUERY_MODES = 4000;
	struct Candidate {
		float energy;
		int cascade;
		int x;
		int y;
	};
	LocalVector<Candidate> candidates;
	const int n = settings.resolution;
	double total = 0.0;
	for (int c = 0; c < MIN(QUERY_CASCADES, settings.cascade_count); c++) {
		for (int y = 0; y < n; y++) {
			for (int x = 0; x < n; x++) {
				const int xi = x < n / 2 ? x : x - n;
				const int zi = y < n / 2 ? y : y - n;
				// One of each pair of opposite wave vectors stands for both.
				if (zi < 0 || (zi == 0 && xi <= 0)) {
					continue;
				}
				const float *a = h0[c].ptr() + ((size_t)y * n + x) * 4;
				const float *b = h0[c].ptr() + ((size_t)((n - y) & (n - 1)) * n + ((n - x) & (n - 1))) * 4;
				const float e = a[0] * a[0] + a[1] * a[1] + b[0] * b[0] + b[1] * b[1];
				if (e > 0.0f) {
					candidates.push_back({ e, c, x, y });
					total += e;
				}
			}
		}
	}
	candidates.sort_custom<OceanDescending<Candidate>>();
	modes.clear();
	coefs.clear();
	for (int c = 0; c < QUERY_CASCADES; c++) {
		max_index[c] = 0;
	}
	double taken = 0.0;
	for (uint32_t i = 0; i < candidates.size() && (int)modes.size() < MAX_QUERY_MODES && taken < 0.999 * total; i++) {
		const Candidate &cd = candidates[i];
		const int xi = cd.x < n / 2 ? cd.x : cd.x - n;
		const int zi = cd.y < n / 2 ? cd.y : cd.y - n;
		const float *a = h0[cd.cascade].ptr() + ((size_t)cd.y * n + cd.x) * 4;
		const float *b = h0[cd.cascade].ptr() + ((size_t)((n - cd.y) & (n - 1)) * n + ((n - cd.x) & (n - 1))) * 4;
		QueryMode mode;
		mode.cascade = cd.cascade;
		mode.m = xi;
		mode.n = zi;
		const double dk = TAU_D / tile_len[cd.cascade];
		mode.kx = (float)(dk * xi);
		mode.kz = (float)(dk * zi);
		mode.k = (float)(dk * std::sqrt((double)xi * xi + (double)zi * zi));
		mode.h0_re = a[0];
		mode.h0_im = a[1];
		mode.hm_re = b[0];
		mode.hm_im = b[1];
		mode.omega = a[2] != 0.0f ? a[2] : b[2];
		modes.push_back(mode);
		taken += cd.energy;
		max_index[cd.cascade] = MAX(max_index[cd.cascade], MAX(Math::abs(xi), Math::abs(zi)));
	}
	query_energy_fraction = total > 0.0 ? (float)(taken / total) : 1.0f;
	coefs.resize(modes.size());
}

void OceanSpectrum::update_time(double p_time) {
	if (p_time == coefs_time || modes.is_empty()) {
		return;
	}
	coefs_time = p_time;
	const double t = std::fmod(p_time, (double)LOOP_PERIOD);
	for (uint32_t i = 0; i < modes.size(); i++) {
		const QueryMode &m = modes[i];
		// h(k, t) = h0(k) e^{-i w t} + conj(h0(-k)) e^{+i w t}: the wave of h0(k) travels along +k.
		const double phase = (double)m.omega * t;
		const double c = std::cos(phase);
		const double s = std::sin(phase);
		const double h_re = m.h0_re * c + m.h0_im * s + m.hm_re * c + m.hm_im * s;
		const double h_im = m.h0_im * c - m.h0_re * s - m.hm_im * c + m.hm_re * s;
		QueryCoef &q = coefs[i];
		q.h_re = (float)h_re;
		q.h_im = (float)h_im;
		const double ux = m.kx / m.k;
		const double uz = m.kz / m.k;
		// -i * h = (h_im, -h_re).
		q.dx_re = (float)(h_im * ux);
		q.dx_im = (float)(-h_re * ux);
		q.dz_re = (float)(h_im * uz);
		q.dz_im = (float)(-h_re * uz);
		// i * h = (-h_im, h_re).
		q.sx_re = (float)(-h_im * m.kx);
		q.sx_im = (float)(h_re * m.kx);
		q.sz_re = (float)(-h_im * m.kz);
		q.sz_im = (float)(h_re * m.kz);
	}
}

void OceanSpectrum::_evaluate(const Vector2 &p_xz, Vector3 &r_disp, Vector2 *r_slope, bool p_need_height) const {
	// e^{i (kx x + kz z)} of a lattice mode is E_x^m E_z^n: the powers of the two base phasors, built by recurrence.
	static constexpr int MAX_POWERS = 130;
	double ex_re[QUERY_CASCADES][MAX_POWERS];
	double ex_im[QUERY_CASCADES][MAX_POWERS];
	double ez_re[QUERY_CASCADES][MAX_POWERS];
	double ez_im[QUERY_CASCADES][MAX_POWERS];
	for (int c = 0; c < QUERY_CASCADES; c++) {
		const int top = MIN(max_index[c], MAX_POWERS - 1);
		const double a = TAU_D * (p_xz.x / tile_len[c] + CASCADE_OFFSET_X * c);
		const double b = TAU_D * (p_xz.y / tile_len[c] + CASCADE_OFFSET_Z * c);
		const double cx = std::cos(a), sx = std::sin(a);
		const double cz = std::cos(b), sz = std::sin(b);
		ex_re[c][0] = 1.0;
		ex_im[c][0] = 0.0;
		ez_re[c][0] = 1.0;
		ez_im[c][0] = 0.0;
		for (int i = 1; i <= top; i++) {
			ex_re[c][i] = ex_re[c][i - 1] * cx - ex_im[c][i - 1] * sx;
			ex_im[c][i] = ex_re[c][i - 1] * sx + ex_im[c][i - 1] * cx;
			ez_re[c][i] = ez_re[c][i - 1] * cz - ez_im[c][i - 1] * sz;
			ez_im[c][i] = ez_re[c][i - 1] * sz + ez_im[c][i - 1] * cz;
		}
	}

	double y = 0.0, dx = 0.0, dz = 0.0, slx = 0.0, slz = 0.0;
	const bool slopes = r_slope != nullptr;
	for (uint32_t i = 0; i < modes.size(); i++) {
		const QueryMode &m = modes[i];
		const int c = m.cascade;
		const int am = Math::abs(m.m);
		const int an = Math::abs(m.n);
		if (am >= MAX_POWERS || an >= MAX_POWERS) {
			continue;
		}
		const double xr = ex_re[c][am];
		const double xi = m.m < 0 ? -ex_im[c][am] : ex_im[c][am];
		const double zr = ez_re[c][an];
		const double zi = m.n < 0 ? -ez_im[c][an] : ez_im[c][an];
		const double er = xr * zr - xi * zi;
		const double ei = xr * zi + xi * zr;
		const QueryCoef &q = coefs[i];
		// The real part of a mode's contribution; the opposite wave vector doubles it.
		if (p_need_height) {
			y += q.h_re * er - q.h_im * ei;
		}
		dx += q.dx_re * er - q.dx_im * ei;
		dz += q.dz_re * er - q.dz_im * ei;
		if (slopes) {
			slx += q.sx_re * er - q.sx_im * ei;
			slz += q.sz_re * er - q.sz_im * ei;
		}
	}
	r_disp = Vector3((float)(2.0 * dx), (float)(2.0 * y), (float)(2.0 * dz));
	if (slopes) {
		*r_slope = Vector2((float)(2.0 * slx), (float)(2.0 * slz));
	}
}

Vector3 OceanSpectrum::get_displaced_position(const Vector2 &p_xz) const {
	if (modes.is_empty()) {
		return Vector3(p_xz.x, 0.0f, p_xz.y);
	}
	const float lambda = settings.choppiness;
	Vector2 p = p_xz;
	Vector3 d;
	for (int i = 0; i < 3; i++) {
		_evaluate(p, d, nullptr, false);
		p = Vector2(p_xz.x - lambda * d.x, p_xz.y - lambda * d.z);
	}
	_evaluate(p, d, nullptr);
	return Vector3(p.x + lambda * d.x, d.y, p.y + lambda * d.z);
}

float OceanSpectrum::get_height(const Vector2 &p_xz, Vector3 *r_normal) const {
	if (modes.is_empty()) {
		if (r_normal) {
			*r_normal = Vector3(0, 1, 0);
		}
		return 0.0f;
	}
	const float lambda = settings.choppiness;
	Vector2 p = p_xz;
	Vector3 d;
	for (int i = 0; i < 3; i++) {
		_evaluate(p, d, nullptr, false);
		p = Vector2(p_xz.x - lambda * d.x, p_xz.y - lambda * d.z);
	}
	Vector2 slope;
	_evaluate(p, d, r_normal ? &slope : nullptr);
	if (r_normal) {
		*r_normal = Vector3(-slope.x, 1.0f, -slope.y).normalized();
	}
	return d.y;
}
