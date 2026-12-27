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
	};

	struct Output {
		RID color; // RGBA16F: the hair's light times its coverage, and the coverage.
		RID surface; // RGBA32F: motion vector (uv, to the previous frame), depth of the nearest hair.
	};

	static StrandHairSource *get_singleton() { return singleton; }
	static void set_singleton(StrandHairSource *p_source) { singleton = p_source; }

	// Whether draw() has anything to do for this render target: asked before anything is set up.
	virtual bool has_hair(RID p_render_target) = 0;
	virtual bool draw(const Input &p_input, Output &r_output) = 0;
	virtual ~StrandHairSource() {}
};

// Lays the strand hair over the frame: its light into the color buffer, its motion vectors, and its depth
// where it covers more than half a pixel. Raster, so that it also writes multisampled buffers and depth.
class StrandHairComposite {
	enum Mode {
		MODE_COLOR,
		MODE_VELOCITY,
		MODE_DEPTH,
		MODE_MAX
	};

	StrandHairCompositeShaderRD shader;
	RID shader_version;
	PipelineCacheRD pipelines[MODE_MAX];

public:
	// p_velocity may be invalid: nothing then needs motion vectors.
	void composite(const StrandHairSource::Output &p_hair, RID p_color, RID p_depth, RID p_velocity);

	StrandHairComposite();
	~StrandHairComposite();
};

} // namespace RendererRD
