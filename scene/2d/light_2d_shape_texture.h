/**************************************************************************/
/*  light_2d_shape_texture.h                                              */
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

#include "core/io/image.h"
#include "core/math/vector2.h"
#include "core/os/mutex.h"
#include "core/templates/hash_map.h"
#include "core/templates/vector.h"
#include "scene/resources/curve.h"
#include "scene/resources/image_texture.h"

// The light textures behind `PointLight2D.shape` (board task 540, webgpu_site/LIGHTING_2D_DESIGN.md 6.2).
//
// A shaped light is an ordinary light texture that the node draws itself: the renderers see a texture and nothing else, so
// every renderer lights it the same way and it costs the same per pixel as a textured light.
//
// The texture is white with the shape in its alpha channel (LA8). That is what the light shader wants from every blend mode:
// Add and Sub multiply the colour by alpha, Mix blends by it, and the shadow colour is faded by it.
//
// `Params` is what the node holds (pixels and degrees). `compute_layout()` turns it into a `Spec`, which is the shape in texel
// units and everything the texels depend on, and so also the cache key: two lights whose specs are equal share one texture.
// A radial light's spec does not hold its radius, so radial and spot lights of any radius with the same softness share.
class Light2DShapeTexture {
public:
	enum Kind {
		KIND_RADIAL,
		KIND_SPOT,
		KIND_RECT,
		KIND_LINE,
		KIND_POLYGON,
	};

	enum {
		LUT_SIZE = 257, // Falloff curve samples, at t = i / 256.
		MIN_TEXELS = 16,
		MIN_CROSS_TEXELS = 8, // A thin shape gets at least this many texels across.
	};

	struct Params {
		Kind kind = KIND_RADIAL;
		real_t radius = 128; // Radial and spot.
		real_t inner_radius = 0;
		real_t cone_angle = 60; // Spot: the full opening, in degrees.
		real_t cone_inner_angle = 30; // Spot: the full angle that is not softened, in degrees.
		Size2 size = Size2(160, 96); // Rect: the bright core.
		real_t corner_radius = 0;
		real_t falloff_distance = 32; // Rect: how far the light fades out past the core.
		real_t length = 256; // Line: tip to tip.
		real_t width = 32; // Line: across.
		Vector<Vector2> polygon; // Polygon: the outline, in pixels around the light's position. Rect's falloff_distance fades it out.
		Ref<Curve> falloff; // Null is the built in (1 - t)^2.
		int max_texels = 224; // Texels along the long side, at most.
	};

	struct Spec {
		Kind kind = KIND_RADIAL;
		int width = 0; // Texels.
		int height = 0;
		Vector2 origin; // Where the light's position falls in the texture, in texels from its top left corner.
		// Radial: a radius, b inner radius. Spot: a radius, b inner radius, c half angle, d half inner angle (radians).
		// Rect: a half width, b half height, c corner radius, d falloff distance. Line: a half length of the core segment, b radius.
		// Polygon: d falloff distance, and `points` is the outline in texels from the texture's top left corner (the light's position
		// is not part of it: a polygon's origin is its centre, so a moved copy of a polygon shares the texture).
		// Everything but angles in texels.
		real_t a = 0, b = 0, c = 0, d = 0;
		Vector<Vector2> points;
		Vector<uint16_t> lut; // Empty is the built in falloff.

		bool operator==(const Spec &p_other) const;
		uint32_t hash() const;
		uint64_t get_byte_size() const { return uint64_t(width) * height * 2; }
	};

	struct Layout {
		Spec spec;
		real_t scale = 1; // Pixels per texel: the node sets it as the light's texture scale.
		Vector2 shift; // Pixels from the light's position to the texture's centre: added to the light's texture offset.
	};

	static Layout compute_layout(const Params &p_params);
	static Ref<Image> generate_image(const Spec &p_spec);

	// The falloff the spec holds, at t in [0, 1] (1 is the edge).
	static real_t sample_falloff(const Spec &p_spec, real_t p_t);
	// The brightness the texel at (p_x, p_y) gets, before it is rounded to 8 bits.
	static real_t sample_shape(const Spec &p_spec, int p_x, int p_y);

	// Shared textures. `acquire()` makes the texture of a spec on first use and counts the user, `release()` frees it with the last.
	static Ref<ImageTexture> acquire(const Spec &p_spec);
	static void release(const Spec &p_spec);

	// Counters for the tests and the profiler.
	static uint64_t get_generation_count();
	static uint64_t get_last_generation_usec();
	static int get_cached_texture_count();
	static uint64_t get_cached_byte_size(); // The textures' pixel data, as stored (LA8: two bytes a texel).
};
