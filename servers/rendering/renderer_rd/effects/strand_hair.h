/**************************************************************************/
/*  strand_hair.h                                                         */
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

#include "core/math/basis.h"
#include "core/math/color.h"
#include "core/math/projection.h"
#include "core/math/transform_3d.h"
#include "core/math/vector2i.h"
#include "core/templates/rid.h"
#include "servers/rendering/renderer_rd/pipeline_cache_rd.h"
#include "servers/rendering/renderer_rd/shaders/effects/strand_hair_composite.glsl.gen.h"

namespace RendererRD {

// Hair drawn strand by strand in compute, inside Forward+. A module provides the drawing (the source); the
// renderer asks it for each frame's hair after the opaque pass and the sky, before anything transparent or any
// pass that reads the screen, and composites what comes back (StrandHairComposite). So depth of field, TAA and
// the upscalers see the hair.
class StrandHairSource {
	static inline StrandHairSource *singleton = nullptr;

public:
	struct Input {
		RID render_target; // Which viewport is drawing.
		RID depth; // The opaque scene's, one sample, readable.
		Size2i size;
		Projection projection; // As drawn: reverse Z, with the TAA jitter, Y down.
		Projection view_projection_unjittered; // World to clip, Y up.
		Projection previous_view_projection_unjittered;
		Transform3D camera;

		// The frame's lights and their shadow maps, as the scene shaders read them.
		RID cluster_buffer;
		uint32_t cluster_size = 0;
		uint32_t cluster_max_elements = 0;
		float z_far = 0.0;
		RID omni_lights;
		RID spot_lights;
		RID directional_lights; // A uniform buffer.
		uint32_t directional_light_count = 0;
		RID shadow_atlas_depth; // Invalid without one.
		RID directional_shadow_depth;
		// The frame's area lights and reflection probes, clustered like the lights above; the counts are those in
		// view. A light's texture is in the area light atlas.
		RID area_lights;
		uint32_t area_light_count = 0;
		RID area_light_atlas;
		RID reflections;
		uint32_t reflection_probe_count = 0;
		RID reflection_atlas; // Invalid without one. It grows: never kept between frames.
		float reflection_max_lod = 0.0;
		Vector2 reflection_atlas_border; // Octahedral border: offset and scale.

		// Fog, as the scene shaders apply it.
		bool fog_enabled = false;
		bool depth_fog = false;
		Color fog_color; // Linear, energy included.
		float fog_density = 0.0;
		float fog_height = 0.0;
		float fog_height_density = 0.0;
		float fog_depth_begin = 0.0;
		float fog_depth_end = 0.0;
		float fog_depth_curve = 1.0;
		float fog_sun_scatter = 0.0;
		RID volumetric_fog; // Invalid without it.
		float volumetric_fog_inv_length = 0.0;
		float volumetric_fog_detail_spread = 1.0;

		// Ambient light, as the scene shaders have it: ambient_color mixed with the sky's roughest radiance.
		Color ambient_color; // Linear, energy included.
		float ambient_sky_mix = 0.0;
		float ambient_sky_energy = 1.0;
		RID sky_radiance; // Octahedral, roughness in its mipmaps or layers. Invalid without a sky.
		bool sky_radiance_array = false;
		uint32_t sky_radiance_roughest = 0; // The mipmap or layer to read.
		float sky_radiance_border = 0.0;
		Basis sky_from_view;
	};

	struct Output {
		RID color; // RGBA16F: the hair's light times its coverage, and the coverage.
		RID surface; // RGBA32F: motion vector (uv, to the previous frame), depth of the nearest hair, depth to write.
	};

	static StrandHairSource *get_singleton() { return singleton; }
	static void set_singleton(StrandHairSource *p_source) { singleton = p_source; }

	// Whether draw() has anything to do for this render target: asked before anything is set up.
	virtual bool has_hair(RID p_render_target) = 0;
	virtual bool draw(const Input &p_input, Output &r_output) = 0;
	// The hair's nearest depth in one cascade of a directional light's shadow map, seen with p_clip_from_world
	// (as the map is drawn: reverse Z, Y down) over p_size texels: a storage buffer of one float a texel, row by
	// row, 0 where there is none. Invalid when there is nothing to draw.
	virtual RID draw_shadow(RID p_render_target, const Projection &p_clip_from_world, const Size2i &p_size) { return RID(); }
	virtual ~StrandHairSource() {}
};

// Lays the strand hair over the frame: its light into the color buffer, its motion vectors, and its depth
// where it covers more than half a pixel. Raster, so that it also writes multisampled buffers and depth.
class StrandHairComposite {
	enum Mode {
		MODE_COLOR,
		MODE_VELOCITY,
		MODE_DEPTH,
		MODE_SHADOW,
		MODE_MAX
	};

	StrandHairCompositeShaderRD shader;
	RID shader_version;
	PipelineCacheRD pipelines[MODE_MAX];

public:
	// p_velocity may be invalid: nothing then needs motion vectors.
	void composite(const StrandHairSource::Output &p_hair, RID p_color, RID p_depth, RID p_velocity);
	// Writes a StrandHairSource::draw_shadow() buffer into p_rect of a shadow map's framebuffer, where nearer.
	void composite_shadow(RID p_depths, RID p_framebuffer, const Rect2i &p_rect);

	StrandHairComposite();
	~StrandHairComposite();
};

} // namespace RendererRD
