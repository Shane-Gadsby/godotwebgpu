/**************************************************************************/
/*  metahuman_strand_effect.h                                             */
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

#include "metahuman_strand_data.h"
#include "metahuman_strand_ranges.h"

#include "core/math/projection.h"
#include "core/math/vector2i.h"
#include "core/object/ref_counted.h"
#include "core/os/mutex.h"

#ifdef RD_ENABLED
#include "servers/rendering/renderer_rd/effects/strand_hair.h"
#endif

struct MetaHumanStrandGPU;
struct MetaHumanStrandShared;

// What the pass keeps on the card for every viewport: its shaders and the grooms' buffers. It lasts while a
// reference does (the strand hair nodes' manager while any is in the tree, and each viewport's effect).
class MetaHumanStrandCache : public RefCounted {
	GDSOFTCLASS(MetaHumanStrandCache, RefCounted);

#ifdef RD_ENABLED
	// Render thread only.
	MetaHumanStrandShared *shared = nullptr;
#endif

public:
#ifdef RD_ENABLED
	MetaHumanStrandShared &get_shared();
#endif
	~MetaHumanStrandCache();
};

// Draws MetaHumanStrandData grooms: every strand at its true width, rasterised in compute with coverage
// below a pixel and shaded, for Forward+ to lay over the opaque scene (RendererRD::StrandHairSource). One a
// viewport: its MetaHumanStrandHair nodes hand it their heads each frame; lights come with the draw.
class MetaHumanStrandEffect : public RefCounted {
	GDCLASS(MetaHumanStrandEffect, RefCounted);

public:
	static constexpr int MAX_INSTANCES = 128;

	struct Instance {
		Ref<MetaHumanStrandData> data;
		Transform3D transform; // World from the groom's space.
		Transform3D previous_transform; // The same, last frame.
		// What the simulator's guides have moved, in the groom's space: guide_points a guide, this frame
		// and last. Empty for hair that is not simulated.
		PackedVector3Array guide_offsets;
		PackedVector3Array previous_guide_offsets;
		int guide_points = 0;
		// The hair's coverage, under 1 while the ribbons are fading in or out.
		float fade = 1.0;
		// Casts into the directional lights' cascades itself (rendering/hair/strand_shadows, scalp hair).
		bool casts_shadow = false;
		// Brows, lashes, beard or fuzz, which lie on the skin: their depth is written set back (see the resolve shader).
		bool face_hair = false;
	};

	// rendering/hair/strand_quality.
	enum Quality {
		QUALITY_RIBBONS, // The pass does not run.
		QUALITY_REDUCED, // Half resolution, two depth slices, no far run.
		QUALITY_FULL,
		// Under QUALITY_REDUCED; added later, so it does not take its place in the numbers that projects hold.
		QUALITY_LOW, // A third of the resolution, a fifth of the scalp's strands, one depth slice, no run before it.
	};

	struct Frame {
		LocalVector<Instance> instances;
		int quality = QUALITY_FULL;
		uint64_t serial = 0; // Set by set_frame(): the instances are those of this number.
	};

private:
	Mutex mutex;
	Frame frame;
	Ref<MetaHumanStrandCache> cache;
	// Render thread only.
	MetaHumanStrandGPU *gpu = nullptr;

	float decimation_pixel_size = 0.0006;
	float decimation_minimum = 0.04;

	Dictionary statistics;

protected:
	static void _bind_methods();

public:
	void set_frame(const Frame &p_frame);
	bool has_instances();
#ifdef RD_ENABLED
	// Draws the frame's hair into p_output's textures; on the render thread.
	bool draw(const RendererRD::StrandHairSource::Input &p_input, RendererRD::StrandHairSource::Output &r_output);
	RID draw_shadow(const Projection &p_clip_from_world, const Size2i &p_size);
#endif
#ifdef TOOLS_ENABLED
	// Creates, or frees, the pass's shaders, so that an export's shader bake finds them.
	static void set_shaders_for_bake(bool p_create);
#endif
	// Makes p_effect what the renderer draws for the render target, or, when null, stops drawing there.
	static void attach(RID p_render_target, const Ref<MetaHumanStrandEffect> &p_effect);

	void set_decimation_pixel_size(float p_size) { decimation_pixel_size = p_size; }
	float get_decimation_pixel_size() const { return decimation_pixel_size; }
	void set_decimation_minimum(float p_share) { decimation_minimum = p_share; }
	float get_decimation_minimum() const { return decimation_minimum; }
	// What the last frame drew: instances, segments, directional lights.
	Dictionary get_statistics();

	// The share of strands to draw where a pixel covers p_pixel_size meters.
	static float decimation_share(float p_pixel_size, float p_full_detail_pixel_size, float p_minimum);
	// Screen pixels to a hair pixel, along each axis: 2 for the reduced tier, and more while the slice buffer
	// for a screen of p_size would be over p_max_buffer_bytes (0: no limit).
	static int pixel_scale(const Size2i &p_size, int p_quality, uint64_t p_max_buffer_bytes);
	// The size the hair is drawn at.
	static Size2i hair_size(const Size2i &p_size, int p_pixel_scale) {
		return Size2i((p_size.x + p_pixel_scale - 1) / p_pixel_scale, (p_size.y + p_pixel_scale - 1) / p_pixel_scale);
	}

	// An effect made without a cache has its own.
	explicit MetaHumanStrandEffect(const Ref<MetaHumanStrandCache> &p_cache);
	MetaHumanStrandEffect();
	~MetaHumanStrandEffect();
};
