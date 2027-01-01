/**************************************************************************/
/*  shadow_clipmap.cpp                                                    */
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

#include "shadow_clipmap.h"

#include "core/math/math_funcs.h"
#include "core/os/os.h"
#include "core/templates/sort_array.h"
#include "core/variant/variant.h"

namespace {
// A pass count that keeps a frame's worth of draw lists sane when a whole level has to scroll at once.
constexpr uint32_t MAX_PASSES_PER_FRAME = 160;
// The light may turn this much (degrees) before the cache is thrown away: the shadow then points a hair off the
// light, which is invisible, and a sun on a slow time of day does not empty the clipmap every frame.
constexpr double LIGHT_TURN_THRESHOLD_DEGREES = 0.1;
// How many mostly empty levels are drawn whole in a frame.
constexpr uint32_t WHOLE_LEVELS_PER_FRAME = 2;

_FORCE_INLINE_ uint32_t phys_page(int64_t p_absolute) {
	const int64_t n = int64_t(ShadowClipmap::PAGES);
	return uint32_t(((p_absolute % n) + n) % n);
}

_FORCE_INLINE_ uint32_t popcount32(uint32_t p_value) {
	p_value = p_value - ((p_value >> 1) & 0x55555555u);
	p_value = (p_value & 0x33333333u) + ((p_value >> 2) & 0x33333333u);
	return (((p_value + (p_value >> 4)) & 0x0F0F0F0Fu) * 0x01010101u) >> 24;
}

_FORCE_INLINE_ double fract_d(double p_value) {
	return p_value - Math::floor(p_value);
}

struct BackgroundPage {
	double distance;
	uint32_t x, y;
	bool operator<(const BackgroundPage &p_other) const { return distance < p_other.distance; }
};
} // namespace

uint32_t ShadowClipmap::get_debug_flags() {
	static const uint32_t flags = []() {
		uint32_t result = 0;
		if (OS::get_singleton() != nullptr && OS::get_singleton()->has_environment("GODOT_SHADOW_CLIPMAP_DEBUG")) {
			const String words = OS::get_singleton()->get_environment("GODOT_SHADOW_CLIPMAP_DEBUG");
			result |= words.contains("no_invalidate") ? DEBUG_NO_INVALIDATE : 0;
			result |= words.contains("no_blend") ? DEBUG_NO_BLEND : 0;
			result |= words.contains("no_receiver_plane") ? DEBUG_NO_RECEIVER_PLANE : 0;
			result |= words.contains("no_near_skip") ? DEBUG_NO_NEAR_SKIP : 0;
		}
		return result;
	}();
	return flags;
}

ShadowClipmap::Settings ShadowClipmap::get_settings(RSE::ViewportShadowClipmapQuality p_quality) {
	Settings s;
#ifdef WEB_ENABLED
	// Ultra's 4096 texel levels are 64 MB a layer, about 1.1 GB to reach 16 km, which a browser tab cannot count on
	// (Medium and High: 220 to 285 MB, Low: about 50 MB). On the web
	// Ultra is made as High, whose texel is 1.7 cm at 16 m and 2048 texels across.
	if (p_quality == RSE::VIEWPORT_SHADOW_CLIPMAP_QUALITY_ULTRA) {
		p_quality = RSE::VIEWPORT_SHADOW_CLIPMAP_QUALITY_HIGH;
	}
	// A phone or tablet browser shares its memory with everything else on the device, so there every quality is made
	// as Low (about 55 MB at 3.5 km). Decided by the user for board task 157.
	if (p_quality > RSE::VIEWPORT_SHADOW_CLIPMAP_QUALITY_LOW && (OS::get_singleton()->has_feature("web_android") || OS::get_singleton()->has_feature("web_ios"))) {
		p_quality = RSE::VIEWPORT_SHADOW_CLIPMAP_QUALITY_LOW;
	}
#endif
	switch (p_quality) {
		case RSE::VIEWPORT_SHADOW_CLIPMAP_QUALITY_LOW: {
			s.resolution = 1024;
			s.inner_radius = 32.0;
			s.pages_per_frame = 16;
		} break;
		case RSE::VIEWPORT_SHADOW_CLIPMAP_QUALITY_HIGH: {
			s.resolution = 2048;
			s.inner_radius = 16.0;
			s.pages_per_frame = 48;
		} break;
		case RSE::VIEWPORT_SHADOW_CLIPMAP_QUALITY_ULTRA: {
			s.resolution = 4096;
			s.inner_radius = 16.0;
			s.pages_per_frame = 96;
		} break;
		case RSE::VIEWPORT_SHADOW_CLIPMAP_QUALITY_MEDIUM:
		default: {
			s.resolution = 2048;
			s.inner_radius = 32.0;
			s.pages_per_frame = 32;
		} break;
	}
	if (p_quality >= RSE::VIEWPORT_SHADOW_CLIPMAP_QUALITY_HIGH) {
		// Levels of 2 and 1 metres under the first one, centred 0.6 of their reach ahead of the camera, and
		// distances counted by the lens (against a 70 degree one, see shadow_clipmap.h). Measured on a face against a reference shadow (webgpu_notes/pending/1130.md):
		// without all three a close up is no sharper than the cascades.
		s.near_levels = NEAR_LEVELS;
		s.ahead = 0.6;
		s.zoom = true;
	}
	if (s.near_levels > 0) {
		s.inner_radius /= float(1u << NEAR_SPAN);
	}
	return s;
}

uint32_t ShadowClipmap::_layer_of(const Settings &p_settings, uint32_t p_level) {
	if (!_near_shares_a_layer(p_settings)) {
		return p_level;
	}
	return p_level < p_settings.near_levels ? p_level / 4 : (p_settings.near_levels + 3) / 4 + p_level - p_settings.near_levels;
}

uint32_t ShadowClipmap::get_layer_count(const Settings &p_settings, uint32_t p_levels) {
	if (p_levels == 0) {
		return 0;
	}
	return _layer_of(p_settings, p_levels - 1) + 1 + _layer_of(p_settings, MIN(get_dynamic_levels(p_settings), p_levels) - 1) + 1;
}

uint32_t ShadowClipmap::get_dynamic_levels(const Settings &p_settings) {
	uint32_t count = 1;
	while (count < MAX_LEVELS && double(p_settings.inner_radius) * double(uint64_t(1) << _exponent(p_settings, count)) <= DYNAMIC_RANGE) {
		count++;
	}
	return count;
}

uint32_t ShadowClipmap::get_level_count_for(const Settings &p_settings, double p_max_distance) {
	uint32_t count = 1;
	while (count < MAX_LEVELS && double(p_settings.inner_radius) * double(uint64_t(1) << _exponent(p_settings, count - 1)) < p_max_distance) {
		count++;
	}
	return count;
}

double ShadowClipmap::_texel_size(uint32_t p_level) const {
	return double(settings.inner_radius) / (NOMINAL_PAGES * double(_page_texels(p_level))) * double(uint64_t(1) << _exponent(settings, p_level));
}

Vector2 ShadowClipmap::_focus(uint32_t p_level) const {
	if (p_level >= settings.near_levels) {
		return Vector2();
	}
	const Vector3 ahead = -camera_basis.get_column(2) * real_t(settings.ahead * NOMINAL_PAGES * _page_size(p_level));
	return Vector2(basis.get_column(0).dot(ahead), basis.get_column(1).dot(ahead));
}

double ShadowClipmap::_z_half_range(uint32_t p_level) const {
	// Receivers can sit as far below the camera as they are far away, so the range grows with the level; the floor is
	// for the tall structure around a near level (a canyon wall, a tower) the camera flies past, and so that climbing or
	// diving a few hundred metres does not move it (a move draws the whole level again).
	if (p_level < settings.near_levels) {
		return 128.0;
	}
	return MAX(6000.0, 4.0 * NOMINAL_PAGES * _page_size(p_level));
}

double ShadowClipmap::get_max_range() const {
	if (level_count == 0) {
		return 0.0;
	}
	return NOMINAL_PAGES * _page_size(level_count - 1);
}

void ShadowClipmap::_reset_all() {
	for (uint32_t l = 0; l < MAX_LEVELS; l++) {
		levels[l] = Level();
	}
}

void ShadowClipmap::_invalidate_level(uint32_t p_level, bool p_must) {
	Level &lv = levels[p_level];
	for (uint32_t i = 0; i < VALID_WORDS; i++) {
		lv.valid[i] = 0;
		lv.must[i] = p_must ? 0xFFFFFFFFu : 0u;
		lv.dyn_dirty[i] = 0xFFFFFFFFu;
	}
}

void ShadowClipmap::_shift_level(uint32_t p_level, int64_t p_new_x, int64_t p_new_y) {
	Level &lv = levels[p_level];
	const int64_t n = int64_t(PAGES);
	const int64_t dx = p_new_x - lv.page_x;
	const int64_t dy = p_new_y - lv.page_y;
	if (dx >= n || dx <= -n || dy >= n || dy <= -n) {
		lv.page_x = p_new_x;
		lv.page_y = p_new_y;
		_invalidate_level(p_level, false);
		return;
	}
	// The absolute pages that were not in the old window sit on the physical pages of the ones that left.
	auto drop_column = [&](int64_t p_absolute) {
		const uint32_t x = phys_page(p_absolute);
		for (uint32_t y = 0; y < PAGES; y++) {
			_set(lv.dyn_dirty, x, y);
			if (_test(lv.valid, x, y)) {
				stat_strip_pages++;
			}
			_clear(lv.valid, x, y);
			_set(lv.must, x, y);
		}
	};
	auto drop_row = [&](int64_t p_absolute) {
		const uint32_t y = phys_page(p_absolute);
		for (uint32_t x = 0; x < PAGES; x++) {
			_set(lv.dyn_dirty, x, y);
			if (_test(lv.valid, x, y)) {
				stat_strip_pages++;
			}
			_clear(lv.valid, x, y);
			_set(lv.must, x, y);
		}
	};
	if (dx > 0) {
		for (int64_t a = lv.page_x + n; a < p_new_x + n; a++) {
			drop_column(a);
		}
	} else if (dx < 0) {
		for (int64_t a = p_new_x; a < lv.page_x; a++) {
			drop_column(a);
		}
	}
	if (dy > 0) {
		for (int64_t a = lv.page_y + n; a < p_new_y + n; a++) {
			drop_row(a);
		}
	} else if (dy < 0) {
		for (int64_t a = p_new_y; a < lv.page_y; a++) {
			drop_row(a);
		}
	}
	lv.page_x = p_new_x;
	lv.page_y = p_new_y;
}

void ShadowClipmap::_mark_aabb(const AABB &p_aabb, uint32_t p_last_level, bool p_dynamic_layer) {
	if (!have_basis) {
		return;
	}
	const Vector3 axis_x = basis.get_column(0);
	const Vector3 axis_y = basis.get_column(1);
	const Vector3 center = p_aabb.position + p_aabb.size * 0.5;
	const Vector3 half = p_aabb.size * 0.5;
	const double cx = double(axis_x.dot(center));
	const double cy = double(axis_y.dot(center));
	const double hx = double(Math::abs(axis_x.x) * half.x + Math::abs(axis_x.y) * half.y + Math::abs(axis_x.z) * half.z);
	const double hy = double(Math::abs(axis_y.x) * half.x + Math::abs(axis_y.y) * half.y + Math::abs(axis_y.z) * half.z);

	for (uint32_t l = 0; l <= p_last_level && l < level_count; l++) {
		Level &lv = levels[l];
		if (!lv.initialised) {
			continue;
		}
		const double t = _texel_size(l);
		const double page = _page_size(l);
		// A texel of margin each side: the rasteriser takes a triangle's texel if its centre is covered.
		const int64_t first_x = int64_t(Math::floor((cx - hx - t) / page));
		const int64_t last_x = int64_t(Math::floor((cx + hx + t) / page));
		const int64_t first_y = int64_t(Math::floor((cy - hy - t) / page));
		const int64_t last_y = int64_t(Math::floor((cy + hy + t) / page));
		const int64_t from_x = MAX(first_x, lv.page_x);
		const int64_t to_x = MIN(last_x, lv.page_x + int64_t(PAGES) - 1);
		const int64_t from_y = MAX(first_y, lv.page_y);
		const int64_t to_y = MIN(last_y, lv.page_y + int64_t(PAGES) - 1);
		for (int64_t y = from_y; y <= to_y; y++) {
			for (int64_t x = from_x; x <= to_x; x++) {
				const uint32_t px = phys_page(x);
				const uint32_t py = phys_page(y);
				if (p_dynamic_layer) {
					_set(lv.dyn_dirty, px, py);
					stat_pages_dynamic++;
				} else if (_test(lv.valid, px, py)) {
					// Only a page that holds a picture of the old state needs drawing now; one still waiting for its
					// first (or a background) draw will pick the change up whenever it gets there.
					_clear(lv.valid, px, py);
					_set(lv.must, px, py);
					stat_pages_static++;
				}
			}
		}
	}
}

void ShadowClipmap::_bound_dirty_pages(uint32_t p_level, uint32_t *p_bits) const {
	// Pages that moving casters dirty are scattered, and every rectangle is a pass with its own cull and draws. When
	// they are not too far apart, draw the box around them instead: the casters that move are cheap, the passes are not.
	const Level &lv = levels[p_level];
	uint32_t min_i = PAGES, max_i = 0, min_j = PAGES, max_j = 0, count = 0;
	for (uint32_t j = 0; j < PAGES; j++) {
		for (uint32_t i = 0; i < PAGES; i++) {
			if (_test(p_bits, phys_page(lv.page_x + i), phys_page(lv.page_y + j))) {
				min_i = MIN(min_i, i);
				max_i = MAX(max_i, i);
				min_j = MIN(min_j, j);
				max_j = MAX(max_j, j);
				count++;
			}
		}
	}
	if (count < 2) {
		return;
	}
	const uint32_t area = (max_i - min_i + 1) * (max_j - min_j + 1);
	if (area > count * 6) {
		return;
	}
	for (uint32_t j = min_j; j <= max_j; j++) {
		for (uint32_t i = min_i; i <= max_i; i++) {
			_set(p_bits, phys_page(lv.page_x + i), phys_page(lv.page_y + j));
		}
	}
}

void ShadowClipmap::_add_passes(uint32_t p_level, uint32_t *p_render, bool p_dynamic, LocalVector<Pass> &r_passes) const {
	const Level &lv = levels[p_level];
	const uint32_t page_texels = _page_texels(p_level);
	Point2i origin;
	if (p_level < settings.near_levels && _near_shares_a_layer(settings)) {
		origin = Point2i(p_level % 2, (p_level / 2) % 2) * int(NEAR_RESOLUTION);
	}
	const double page = _page_size(p_level);
	const double zr = _z_half_range(p_level);
	bool covered[PAGES][PAGES] = {};

	for (uint32_t j = 0; j < PAGES; j++) {
		for (uint32_t i = 0; i < PAGES; i++) {
			const uint32_t px = phys_page(lv.page_x + i);
			const uint32_t py = phys_page(lv.page_y + j);
			if (covered[j][i] || !_test(p_render, px, py)) {
				continue;
			}
			// Grow along x, then down, never across the torus seam: a rectangle has to be contiguous in light space.
			uint32_t w = 1;
			while (i + w < PAGES && !covered[j][i + w] && phys_page(lv.page_x + i + w) != 0 && _test(p_render, phys_page(lv.page_x + i + w), py)) {
				w++;
			}
			uint32_t h = 1;
			while (j + h < PAGES && phys_page(lv.page_y + j + h) != 0) {
				bool row_ok = true;
				for (uint32_t k = 0; k < w; k++) {
					if (covered[j + h][i + k] || !_test(p_render, phys_page(lv.page_x + i + k), phys_page(lv.page_y + j + h))) {
						row_ok = false;
						break;
					}
				}
				if (!row_ok) {
					break;
				}
				h++;
			}
			for (uint32_t jj = 0; jj < h; jj++) {
				for (uint32_t ii = 0; ii < w; ii++) {
					covered[j + jj][i + ii] = true;
				}
			}
			if (r_passes.size() >= MAX_PASSES_PER_FRAME) {
				// Over the frame's cap: leave these pages invalid, they are drawn next frame.
				for (uint32_t jj = 0; jj < h; jj++) {
					for (uint32_t ii = 0; ii < w; ii++) {
						_clear(p_render, phys_page(lv.page_x + i + ii), phys_page(lv.page_y + j + jj));
					}
				}
				continue;
			}
			Pass pass;
			pass.level = p_level;
			pass.dynamic = p_dynamic;
			pass.layer = _layer_of(settings, p_level) + (p_dynamic ? _layer_of(settings, level_count - 1) + 1 : 0);
			pass.texels = Rect2i(origin + Point2i(int(px * page_texels), int(py * page_texels)), Size2i(int(w * page_texels), int(h * page_texels)));
			pass.x_min = double(lv.page_x + int64_t(i)) * page;
			pass.x_max = double(lv.page_x + int64_t(i + w)) * page;
			pass.y_min = double(lv.page_y + int64_t(j)) * page;
			pass.y_max = double(lv.page_y + int64_t(j + h)) * page;
			pass.z_top = lv.z_center + zr;
			pass.z_range = float(zr * 2.0);
			r_passes.push_back(pass);
		}
	}
}

void ShadowClipmap::update(const FrameParams &p_params, RSE::ViewportShadowClipmapQuality p_quality, uint64_t p_generation, const LocalVector<AABB> &p_changed, const LocalVector<AABB> &p_dynamic, const LocalVector<AABB> &p_swaying, LocalVector<Pass> &r_passes) {
	r_passes.clear();
	stat_pages_rendered = 0;
	stat_pages_invalid = 0;
	stat_pages_dynamic = 0;
	stat_pages_static = 0;
	stat_pages_dynamic_drawn = 0;
	stat_passes = 0;
	stat_strip_pages = 0;
	stat_budget_pages = 0;

	if (p_quality != quality || p_generation != generation) {
		quality = p_quality;
		generation = p_generation;
		settings = get_settings(p_quality);
		_reset_all();
		have_basis = false;
	}
	params = p_params;
	camera_position = p_params.camera_position;
	camera_basis = p_params.camera_basis;

	const uint32_t wanted_levels = get_level_count_for(settings, p_params.max_distance);
	if (wanted_levels != level_count) {
		// More or fewer levels: the renderer made a different texture array (and a new generation) if it had to.
		level_count = wanted_levels;
	}

	// The light's axes. A turn bigger than the threshold throws the cache away.
	const Basis light = p_params.light_basis.orthonormalized();
	if (!have_basis) {
		basis = light;
		have_basis = true;
		_reset_all();
	} else {
		const double cos_limit = Math::cos(Math::deg_to_rad(LIGHT_TURN_THRESHOLD_DEGREES));
		if (double(light.get_column(2).dot(basis.get_column(2))) < cos_limit || double(light.get_column(0).dot(basis.get_column(0))) < cos_limit) {
			basis = light;
			_reset_all();
			stat_full_resets++;
		}
	}

	const Vector3 axis_x = basis.get_column(0);
	const Vector3 axis_y = basis.get_column(1);
	const Vector3 axis_z = basis.get_column(2);
	const double cam_x = double(axis_x.dot(camera_position));
	const double cam_y = double(axis_y.dot(camera_position));
	const double cam_z = double(axis_z.dot(camera_position));

	for (uint32_t l = 0; l < level_count; l++) {
		Level &lv = levels[l];
		const double page = _page_size(l);
		const Vector2 focus = _focus(l);
		const double target_x = cam_x + double(focus.x);
		const double target_y = cam_y + double(focus.y);
		const double pc_x = target_x / page;
		const double pc_y = target_y / page;
		if (!lv.initialised) {
			lv.initialised = true;
			lv.page_x = int64_t(Math::round(pc_x - double(PAGES) * 0.5));
			lv.page_y = int64_t(Math::round(pc_y - double(PAGES) * 0.5));
			_invalidate_level(l, false);
			const double zr = _z_half_range(l);
			lv.z_center = Math::round(cam_z / (zr * 0.25)) * (zr * 0.25);
			continue;
		}
		// Move the window when the camera has strayed a page from its centre.
		const double off_x = double(lv.page_x) + double(PAGES) * 0.5 - pc_x;
		const double off_y = double(lv.page_y) + double(PAGES) * 0.5 - pc_y;
		int64_t nx = lv.page_x;
		int64_t ny = lv.page_y;
		if (Math::abs(off_x) >= 1.0) {
			nx = int64_t(Math::round(pc_x - double(PAGES) * 0.5));
		}
		if (Math::abs(off_y) >= 1.0) {
			ny = int64_t(Math::round(pc_y - double(PAGES) * 0.5));
		}
		if (nx != lv.page_x || ny != lv.page_y) {
			_shift_level(l, nx, ny);
		}
		// The depth range follows the camera in big steps, so the whole level is redrawn rarely.
		const double zr = _z_half_range(l);
		if (Math::abs(cam_z - lv.z_center) > zr * 0.4) {
			lv.z_center = Math::round(cam_z / (zr * 0.25)) * (zr * 0.25);
			_invalidate_level(l, false);
		}
	}

	// A near level nothing on screen is near enough to use is not drawn: a racing camera has nothing within 4 m, and
	// would otherwise redraw both of them whole every frame.
	for (uint32_t l = 0; l < MIN(settings.near_levels, level_count); l++) {
		Level &lv = levels[l];
		if (((p_params.near_wanted >> l) & 1u) || (get_debug_flags() & DEBUG_NO_NEAR_SKIP)) {
			lv.unwanted_frames = 0;
			if (lv.asleep) {
				lv.asleep = false;
				_invalidate_level(l, true);
			}
		} else if (!lv.asleep && ++lv.unwanted_frames > NEAR_HOLD_FRAMES) {
			lv.asleep = true;
		}
	}

	// Casters that moved or changed.
	if (level_count > 0) {
		for (const AABB &aabb : p_changed) {
			_mark_aabb(aabb, level_count - 1, false);
		}
		const uint32_t dynamic_levels = MIN(get_dynamic_levels(settings), level_count);
		for (const AABB &aabb : p_dynamic) {
			_mark_aabb(aabb, dynamic_levels - 1, true);
		}
		for (const AABB &aabb : p_swaying) {
			_mark_aabb(aabb, MIN(get_swaying_levels(settings), dynamic_levels) - 1, true);
		}
	}

	// Pages to draw: the ones that cannot wait first, then the invalid rest nearest the camera first, within the budget.
	uint32_t render[MAX_LEVELS][VALID_WORDS] = {};
	uint32_t budget = settings.pages_per_frame;
	// A level that is mostly empty (just started, the light turned, the depth range moved) is drawn whole, a couple per
	// frame: that is a handful of big passes, where picking its pages nearest first would be dozens of small ones.
	uint32_t whole_levels = WHOLE_LEVELS_PER_FRAME;
	for (uint32_t l = 0; l < level_count; l++) {
		Level &lv = levels[l];
		for (uint32_t y = 0; y < PAGES; y++) {
			const uint32_t pending = lv.must[y] & ~lv.valid[y];
			render[l][y] |= pending;
		}
	}
	// What scrolled or was marked in a level that sleeps is forgotten: it starts over when it wakes.
	for (uint32_t l = 0; l < MIN(settings.near_levels, level_count); l++) {
		if (levels[l].asleep) {
			for (uint32_t i = 0; i < VALID_WORDS; i++) {
				levels[l].valid[i] = 0;
				levels[l].must[i] = 0;
				levels[l].dyn_dirty[i] = 0;
				render[l][i] = 0;
			}
		}
	}
	LocalVector<BackgroundPage> background;
	for (uint32_t l = 0; l < level_count; l++) {
		Level &lv = levels[l];
		background.clear();
		if (lv.asleep) {
			continue;
		}
		const double page = _page_size(l);
		const double ctr_x = (double(lv.page_x) + double(PAGES) * 0.5) * page;
		const double ctr_y = (double(lv.page_y) + double(PAGES) * 0.5) * page;
		for (uint32_t j = 0; j < PAGES; j++) {
			for (uint32_t i = 0; i < PAGES; i++) {
				const uint32_t px = phys_page(lv.page_x + i);
				const uint32_t py = phys_page(lv.page_y + j);
				if (_test(lv.valid, px, py) || _test(render[l], px, py)) {
					continue;
				}
				const double dx = (double(lv.page_x + int64_t(i)) + 0.5) * page - ctr_x;
				const double dy = (double(lv.page_y + int64_t(j)) + 0.5) * page - ctr_y;
				background.push_back({ dx * dx + dy * dy, px, py });
			}
		}
		if (background.is_empty()) {
			continue;
		}
		if (background.size() > PAGES * PAGES / 4 && whole_levels > 0) {
			whole_levels--;
			for (const BackgroundPage &bp : background) {
				_set(render[l], bp.x, bp.y);
			}
			stat_budget_pages += background.size();
			continue;
		}
		if (budget == 0) {
			continue;
		}
		SortArray<BackgroundPage> sorter;
		sorter.sort(background.ptr(), background.size());
		for (uint32_t k = 0; k < background.size() && budget > 0; k++) {
			_set(render[l], background[k].x, background[k].y);
			budget--;
			stat_budget_pages++;
		}
	}

	for (uint32_t l = 0; l < level_count; l++) {
		_add_passes(l, render[l], false, r_passes);
	}
	// The dynamic layers: every dirty page is cleared and drawn again, now.
	const uint32_t dynamic_level_count = MIN(get_dynamic_levels(settings), level_count);
	uint32_t dynamic_render[MAX_LEVELS][VALID_WORDS] = {};
	for (uint32_t l = 0; l < dynamic_level_count; l++) {
		for (uint32_t y = 0; y < PAGES; y++) {
			dynamic_render[l][y] = levels[l].dyn_dirty[y];
		}
		_bound_dirty_pages(l, dynamic_render[l]);
		_add_passes(l, dynamic_render[l], true, r_passes);
	}
	for (uint32_t l = 0; l < level_count; l++) {
		Level &lv = levels[l];
		for (uint32_t y = 0; y < PAGES; y++) {
			stat_pages_rendered += uint32_t(popcount32(render[l][y]));
			lv.valid[y] |= render[l][y];
			lv.must[y] &= ~render[l][y];
			if (l < dynamic_level_count) {
				stat_pages_dynamic_drawn += uint32_t(popcount32(dynamic_render[l][y]));
				lv.dyn_dirty[y] &= ~dynamic_render[l][y];
			}
		}
		for (uint32_t i = 0; i < VALID_WORDS; i++) {
			stat_pages_invalid += uint32_t(popcount32(~lv.valid[i]));
		}
	}
	stat_passes = r_passes.size();
}

void ShadowClipmap::add_caster(const Pass &p_pass, const AABB &p_aabb) {
	Level &lv = levels[p_pass.level];
	// World up and not towards the light: a wide flat floor reaches a long way along a low sun, but no height.
	lv.caster_top = MAX(lv.caster_top, double(p_aabb.position.y) + double(p_aabb.size.y));
	lv.has_dynamic = lv.has_dynamic || p_pass.dynamic;
}

void ShadowClipmap::fill_gpu_data(GPUData &r_data) const {
	memset(&r_data, 0, sizeof(GPUData));
	if (!have_basis || level_count == 0) {
		return;
	}
	const Vector3 axes[3] = { basis.get_column(0), basis.get_column(1), basis.get_column(2) };
	for (int k = 0; k < 3; k++) {
		const Vector3 row = camera_basis.xform_inv(axes[k]);
		r_data.view_to_light[k][0] = row.x;
		r_data.view_to_light[k][1] = row.y;
		r_data.view_to_light[k][2] = row.z;
	}
	const double cam_x = double(axes[0].dot(camera_position));
	const double cam_y = double(axes[1].dot(camera_position));
	const double cam_z = double(axes[2].dot(camera_position));

	r_data.header[0] = float(level_count);
	r_data.header[1] = 1.0f / float(settings.resolution);
	r_data.header[2] = float(settings.inner_radius);
	r_data.header[3] = float(MIN(get_dynamic_levels(settings), level_count));
	r_data.header2[0] = (get_debug_flags() & DEBUG_NO_BLEND) ? 1.0f : 0.0f;
	// A narrow lens puts more pixels on what it looks at: distances count as if seen through a 70 degree one.
	r_data.header2[1] = (settings.zoom && params.tan_half_fov > 0.0) ? float(MIN(1.0, double(params.tan_half_fov) / Math::tan(Math::deg_to_rad(35.0)))) : 1.0f;
	r_data.header2[3] = float(settings.near_levels);
	r_data.header2[2] = (get_debug_flags() & DEBUG_NO_RECEIVER_PLANE) ? 0.0f : 1.0f;

	for (uint32_t l = 0; l < level_count; l++) {
		const Level &lv = levels[l];
		const double t = _texel_size(l);
		const double page = _page_size(l);
		const double size = t * double(_level_resolution(l));
		const double zr = _z_half_range(l);
		const double ctr_x = (double(lv.page_x) + double(PAGES) * 0.5) * page;
		const double ctr_y = (double(lv.page_y) + double(PAGES) * 0.5) * page;
		GPULevel &g = r_data.levels[l];
		g.window[0] = float(ctr_x - cam_x);
		g.window[1] = float(ctr_y - cam_y);
		g.window[2] = float(1.0 / size);
		g.window[3] = lv.asleep ? 0.0f : float(WINDOW_VALID_PAGES * page); // Nothing is inside a sleeping level.
		g.camera[0] = float(fract_d(cam_x / size));
		g.camera[1] = float(fract_d(cam_y / size));
		g.camera[2] = float((lv.z_center + zr) - cam_z);
		g.camera[3] = float(1.0 / (zr * 2.0));
		g.params[0] = float(t);
		g.params[1] = float(phys_page(lv.page_x));
		g.params[2] = float(phys_page(lv.page_y));
		g.params[3] = float(NOMINAL_PAGES * page);
		// A near level's map is so small that a share of its width is no bias at all. It takes a cascade's over the same
		// ground: a share of the depth range, the pancake plus twice the reach (the shader multiplies by the blur radius,
		// as RendererRD::LightStorage does for cascades), so a light's bias means the same with either.
		g.bias[0] = l < settings.near_levels ? float(double(params.bias) / 100.0 * (params.pancake_size + 2.0 * NOMINAL_PAGES * page)) : float(double(params.bias) / 100.0 * size);
		g.bias[1] = float(double(params.normal_bias) * t);
		g.bias[2] = float(double(params.transmittance_bias) / 100.0 * size);
		g.bias[3] = float(t);
		const Vector2 focus = _focus(l);
		g.focus[0] = focus.x;
		g.focus[1] = focus.y;
		// The highest point of the level's casters, relative to the camera: a soft shadow's trace goes no higher.
		g.focus[2] = float(lv.caster_top - double(camera_position.y));
		g.place[0] = float(_layer_of(settings, l));
		// A dynamic layer nothing was ever drawn into is not worth reading.
		g.place[1] = lv.has_dynamic && l < MIN(get_dynamic_levels(settings), level_count) ? float(_layer_of(settings, level_count - 1) + 1 + _layer_of(settings, l)) : -1.0f;
		g.place[2] = float(_level_resolution(l));
		g.place[3] = l < settings.near_levels && _near_shares_a_layer(settings) ? float(l % 4) : 0.0f;
		for (uint32_t i = 0; i < VALID_WORDS; i++) {
			r_data.valid[l * VALID_WORDS + i] = lv.valid[i];
		}
	}
}

Dictionary ShadowClipmap::get_info() const {
	Dictionary info;
	if (level_count == 0 || !have_basis) {
		return info;
	}
	info["levels"] = int(level_count);
	info["resolution"] = int(settings.resolution);
	info["page_texels"] = int(settings.resolution / PAGES); // Of the far levels; the near ones are NEAR_RESOLUTION at most.
	info["near_levels"] = int(MIN(settings.near_levels, level_count));
	int near_active = 0;
	for (uint32_t l = 0; l < MIN(settings.near_levels, level_count); l++) {
		near_active += levels[l].asleep ? 0 : 1;
	}
	info["near_levels_active"] = near_active;
	info["max_range"] = get_max_range();
	info["pages_rendered"] = int(stat_pages_rendered);
	info["pages_dynamic"] = int(stat_pages_dynamic);
	info["pages_dynamic_drawn"] = int(stat_pages_dynamic_drawn);
	info["pages_static_dirtied"] = int(stat_pages_static);
	info["dynamic_levels"] = int(MIN(get_dynamic_levels(settings), level_count));
	info["layers"] = int(get_layer_count(settings, level_count));
	info["pages_strip"] = int(stat_strip_pages);
	info["pages_budget"] = int(stat_budget_pages);
	info["pages_invalid"] = int(stat_pages_invalid);
	info["passes"] = int(stat_passes);
	info["light_resets"] = int(stat_full_resets);
	info["memory_bytes"] = int64_t(get_layer_count(settings, level_count)) * int64_t(settings.resolution) * int64_t(settings.resolution) * 4;
	Array texel_sizes;
	Array radii;
	for (uint32_t l = 0; l < level_count; l++) {
		texel_sizes.push_back(_texel_size(l));
		radii.push_back(NOMINAL_PAGES * _page_size(l));
	}
	info["texel_sizes"] = texel_sizes;
	info["radii"] = radii;
	return info;
}
