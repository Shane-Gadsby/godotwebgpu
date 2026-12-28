/**************************************************************************/
/*  shadow_clipmap.h                                                      */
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

#include "core/math/aabb.h"
#include "core/math/basis.h"
#include "core/math/rect2i.h"
#include "core/math/vector2.h"
#include "core/math/vector3.h"
#include "core/templates/local_vector.h"
#include "core/variant/dictionary.h"
#include "servers/rendering/rendering_server_enums.h"

// Cached directional shadow clipmaps (board task 121, TASKS.md 2.88).
//
// A clipmap is a stack of orthographic shadow maps seen from the light, every level twice as wide as the one before
// and all of them centred on the camera: level 0 is the sharp one under the cockpit, the last one reaches the
// horizon (nested levels scrolled as a torus: Losasso and Hoppe, "Geometry Clipmaps", SIGGRAPH 2004; Asirvatham and
// Hoppe, GPU Gems 2, chapter 2). High and Ultra put near levels in front of that first one, centered ahead of the
// camera where the picture is (the aim of Lauritzen et al., "Sample Distribution Shadow Maps", I3D 2011, without
// reading the depth buffer back), and count distances by the lens: a pixel at distance d covers
// 2 d tan(fov / 2) / height, so the level a point needs goes by d tan(fov / 2). Each level is a square of texels that is addressed like a torus: a point's texel is its light space
// position divided by the texel size, modulo the resolution, so when the camera moves only the strips that scroll
// into view are drawn and the rest of the map stays exactly where it was. The map is cut into 32 x 32 pages; a page
// is rendered again when the window scrolls over it, when something that casts shadows moves through it, or when the
// light turns. Everything else is read back from the cache, which is what makes a horizon-wide, texel-sized-to-the-
// pixel shadow cost a few small passes per frame instead of a full scene render per cascade.
//
// Casters that move or animate would make every page they cross dirty every frame, and a page of a far level covers
// a lot of world. So the near levels (see get_dynamic_levels()) have a second layer, the dynamic one: the static layer
// is drawn from everything that stands still and is redrawn only when that changes, the dynamic layer from the casters
// that move, redrawn (cleared first) in the pages they cross, and the scene shader takes the nearer of the two. Levels
// beyond leave out moving casters.
//
// This class is the CPU half and knows nothing about Vulkan: it decides which pages to draw (as rectangles of texels
// with the light space box they cover), keeps the validity bitmap the scene shader reads, and packs the per frame
// data. The scene cull collects the casters of each rectangle; the renderer draws them.
class ShadowClipmap {
public:
	// Switches to break things on purpose, from the environment variable GODOT_SHADOW_CLIPMAP_DEBUG (a list of words),
	// so a test can show that what it checks can fail: "no_invalidate" stops casters from dirtying the pages they
	// cross, "no_blend" takes away the blend between levels, "no_receiver_plane" the receiver plane depth bias,
	// "no_near_skip" keeps drawing near levels no pixel wants.
	enum DebugFlags {
		DEBUG_NO_INVALIDATE = 1,
		DEBUG_NO_BLEND = 2,
		DEBUG_NO_RECEIVER_PLANE = 4,
		DEBUG_NO_NEAR_SKIP = 8,
	};
	static uint32_t get_debug_flags();

	// Finer levels High and Ultra add in front of their first far one, quadrants of one shared layer at Ultra. They
	// double from level 0 (1 m, 2 m) and the first far level still reaches 2 ^ NEAR_SPAN times as far as level 0 (16 m).
	// Four of them (1 to 8 m) cost 8 to 15 % of the frame on a GTX 1080 (board task 1130).
	static constexpr uint32_t NEAR_LEVELS = 2;
	static constexpr uint32_t NEAR_SPAN = 4;
	// Frames a near level that no pixel wants is still kept up to date before it is let go.
	static constexpr uint32_t NEAR_HOLD_FRAMES = 30;
	static constexpr uint32_t NEAR_RESOLUTION = 2048; // Texels per axis of a near level at most.
	static constexpr uint32_t PAGES = 32; // Per axis, in every level.
	static constexpr uint32_t MAX_LEVELS = 16;
	static constexpr uint32_t VALID_WORDS = PAGES * PAGES / 32; // 32 bit words of the validity bitmap, per level.
	// A level covers PAGES pages; the camera may sit up to one page off its centre, PCF reaches half a page, so a
	// point is safe from the level's edge when it is within WINDOW_VALID_PAGES of the centre, and the level answers
	// for everything within NOMINAL_PAGES (one more page less, for the camera's offset).
	static constexpr double WINDOW_VALID_PAGES = PAGES * 0.5 - 0.5;
	static constexpr double NOMINAL_PAGES = PAGES * 0.5 - 1.5;

	struct Settings {
		uint32_t resolution = 2048; // Texels per axis of every level.
		float inner_radius = 32.0; // The distance (metres) level 0 answers for.
		uint32_t near_levels = 0; // Levels finer than the quality's first far one, counted in front of it.
		float ahead = 0.0; // How far a near level's centre lies ahead of the camera, in radii.
		bool zoom = false; // A narrow lens takes finer levels.
		uint32_t pages_per_frame = 32; // Pages that may be redrawn per frame beyond the ones that cannot wait.
	};
	static Settings get_settings(RSE::ViewportShadowClipmapQuality p_quality);

	// One rectangle of one level to draw.
	struct Pass {
		uint32_t level = 0;
		bool dynamic = false; // The dynamic layer of the level, which holds the moving casters only.
		uint32_t layer = 0; // Layer of the depth array it is drawn into.
		Rect2i texels; // Where it lands in the level's map (before the projection: x right, y up in light space).
		double x_min = 0, x_max = 0, y_min = 0, y_max = 0; // Light space bounds of the rectangle.
		double z_top = 0; // Light space z of the near plane (towards the light).
		float z_range = 0; // Near to far plane.
	};

	// Matches `ShadowClipmapData` in scene_forward_clustered_inc.glsl (std140).
	struct GPULevel {
		float window[4]; // Window centre minus camera (light x, y), 1 / window size, validity half extent.
		float camera[4]; // Camera in the level's torus uv (x, y), near plane minus camera z, 1 / depth range.
		float params[4]; // Texel size, physical page of the window's first page (x, y), nominal radius.
		float bias[4]; // Depth bias, normal bias (both metres), transmittance bias, texel size again for the PCF.
		float place[4]; // Layer, the dynamic layer (or -1), texels per axis, quadrant of a shared near layer.
		float focus[4]; // Where the window wants its center, minus the camera (light x, y): unlike it, not snapped to pages. Highest caster (y).
	};
	struct GPUData {
		float view_to_light[3][4]; // Rows: the light's x, y, z axes in view space.
		float header[4]; // Level count, 1 / resolution, nominal radius of level 0, dynamic level count.
		float header2[4]; // Debug: 1 in x takes the blend between levels away.
		GPULevel levels[MAX_LEVELS];
		uint32_t valid[MAX_LEVELS * VALID_WORDS];
	};

	struct FrameParams {
		Vector3 camera_position;
		Basis camera_basis; // View to world rotation.
		Basis light_basis; // The light's own, any scale.
		double max_distance = 0; // Where the shadow ends (the light's maximum distance, or the camera's far plane).
		float bias = 0.1; // The light's shadow_bias.
		float normal_bias = 2.0; // The light's shadow_normal_bias.
		float transmittance_bias = 0.05;
		float pancake_size = 20.0; // The light's shadow_pancake_size.
		uint32_t near_wanted = 0xFFFFFFFF; // Bit per near level: pixels of a recent frame fell within its reach.
		float tan_half_fov = 0.0; // Of the vertical field of view; 0 for an orthogonal camera.
	};

private:
	struct Level {
		bool initialised = false;
		bool asleep = false; // A near level nothing wants: not drawn, and the shader passes it by.
		uint32_t unwanted_frames = 0;
		int64_t page_x = 0, page_y = 0; // Absolute page index of the window's lower left page.
		double z_center = 0;
		uint32_t valid[VALID_WORDS] = {};
		uint32_t dyn_dirty[VALID_WORDS] = {}; // Pages whose dynamic layer has to be cleared and drawn again.
		uint32_t must[VALID_WORDS] = {}; // Invalid pages that have to be drawn this frame, not when there is budget.
		// Of everything drawn into the level since it started over: its highest point (world y), and whether the dynamic layer ever got a caster. Both only grow, so they hold for every page that is valid.
		double caster_top = -1e20;
		bool has_dynamic = false;
	};

	Settings settings;
	RSE::ViewportShadowClipmapQuality quality = RSE::VIEWPORT_SHADOW_CLIPMAP_QUALITY_OFF;
	uint64_t generation = 0;
	uint32_t level_count = 0;
	bool have_basis = false;
	Basis basis; // The light's axes the cache was drawn with (orthonormal).
	Level levels[MAX_LEVELS];
	Vector3 camera_position;
	Basis camera_basis;
	FrameParams params;

	// What the last update did, for get_info().
	uint32_t stat_pages_rendered = 0;
	uint32_t stat_pages_invalid = 0;
	uint32_t stat_pages_dynamic = 0; // Dynamic layer pages dirtied by moving casters.
	uint32_t stat_pages_static = 0; // Static layer pages dirtied by changed casters.
	uint32_t stat_pages_dynamic_drawn = 0;
	uint32_t stat_passes = 0;
	uint32_t stat_full_resets = 0;
	uint32_t stat_strip_pages = 0;
	uint32_t stat_budget_pages = 0;

	// The near levels are NEAR_RESOLUTION texels. Where the others are finer, four of them share one layer, a quadrant
	// each, so that they cost one layer and not four.
	_FORCE_INLINE_ uint32_t _level_resolution(uint32_t p_level) const { return p_level < settings.near_levels ? MIN(settings.resolution, NEAR_RESOLUTION) : settings.resolution; }
	// The level's reach is inner_radius * 2 ^ this.
	static _FORCE_INLINE_ uint32_t _exponent(const Settings &p_settings, uint32_t p_level) { return p_level < p_settings.near_levels || p_settings.near_levels == 0 ? p_level : p_level + NEAR_SPAN - p_settings.near_levels; }
	_FORCE_INLINE_ uint32_t _page_texels(uint32_t p_level) const { return _level_resolution(p_level) / PAGES; }
	static bool _near_shares_a_layer(const Settings &p_settings) { return p_settings.near_levels > 0 && p_settings.resolution > NEAR_RESOLUTION; }
	static uint32_t _layer_of(const Settings &p_settings, uint32_t p_level);
	double _texel_size(uint32_t p_level) const;
	_FORCE_INLINE_ double _page_size(uint32_t p_level) const { return _texel_size(p_level) * _page_texels(p_level); }
	double _z_half_range(uint32_t p_level) const;
	Vector2 _focus(uint32_t p_level) const; // Light space offset from the camera of where a level's center belongs.

	void _reset_all();
	void _invalidate_level(uint32_t p_level, bool p_must);
	void _shift_level(uint32_t p_level, int64_t p_new_x, int64_t p_new_y);
	void _mark_aabb(const AABB &p_aabb, uint32_t p_last_level, bool p_dynamic_layer);
	void _add_passes(uint32_t p_level, uint32_t *p_render, bool p_dynamic, LocalVector<Pass> &r_passes) const;
	void _bound_dirty_pages(uint32_t p_level, uint32_t *p_bits) const;

	static _FORCE_INLINE_ bool _test(const uint32_t *p_bits, uint32_t p_x, uint32_t p_y) { return (p_bits[p_y] >> p_x) & 1u; }
	static _FORCE_INLINE_ void _set(uint32_t *p_bits, uint32_t p_x, uint32_t p_y) { p_bits[p_y] |= 1u << p_x; }
	static _FORCE_INLINE_ void _clear(uint32_t *p_bits, uint32_t p_x, uint32_t p_y) { p_bits[p_y] &= ~(1u << p_x); }

public:
	// Decides this frame's passes. p_changed are the world bounds of casters that appeared, vanished or changed (the
	// static layer of every level draws them again), p_dynamic those where moving casters were or are (the dynamic
	// layers redraw there), p_swaying those of casters whose material only sways in the wind (dynamic layer of the
	// nearest SWAYING_LEVELS levels; farther out they stay as they were drawn). p_generation changes when the renderer
	// lost the textures, which empties the cache.
	void update(const FrameParams &p_params, RSE::ViewportShadowClipmapQuality p_quality, uint64_t p_generation, const LocalVector<AABB> &p_changed, const LocalVector<AABB> &p_dynamic, const LocalVector<AABB> &p_swaying, LocalVector<Pass> &r_passes);

	// Moving and animated casters are drawn in this many of the nearest levels (the ones within DYNAMIC_RANGE metres),
	// and left out of the others: a ship that is a few texels across does not shadow anything a kilometre out.
	static constexpr double DYNAMIC_RANGE = 600.0;
	static constexpr uint32_t SWAYING_LEVELS = 2; // Beyond the near ones.
	static uint32_t get_swaying_levels(const Settings &p_settings) { return SWAYING_LEVELS + p_settings.near_levels; }
	static uint32_t get_dynamic_levels(const Settings &p_settings);
	// Layers of the depth array: those of the levels, then those of the dynamic levels, in the same order.
	static uint32_t get_layer_count(const Settings &p_settings, uint32_t p_levels);
	double get_texel_size(uint32_t p_level) const { return _texel_size(p_level); }
	// A caster with these world bounds is drawn by a pass of this level.
	void add_caster(const Pass &p_pass, const AABB &p_aabb);

	// Forgets everything drawn (the next update starts the cache over).
	void reset() {
		_reset_all();
		have_basis = false;
	}
	uint32_t get_level_count() const { return level_count; }
	const Settings &get_settings() const { return settings; }
	// The light's axes in use, as columns x, y, z.
	const Basis &get_basis() const { return basis; }
	double get_max_range() const;
	// Light space z of the near plane of the pass, and the projection's pieces, for the renderer.
	void fill_gpu_data(GPUData &r_data) const;
	Dictionary get_info() const;

	// Resolution and level count a quality asks for, so the renderer can size the textures before update().
	static uint32_t get_level_count_for(const Settings &p_settings, double p_max_distance);
};
