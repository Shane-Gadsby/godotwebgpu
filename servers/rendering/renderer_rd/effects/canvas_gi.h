/**************************************************************************/
/*  canvas_gi.h                                                           */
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

#include "core/templates/hash_map.h"
#include "core/variant/dictionary.h"
#include "servers/rendering/canvas_gi_2d.h"
#include "servers/rendering/renderer_rd/pipeline_cache_rd.h"
#include "servers/rendering/renderer_rd/shaders/effects/canvas_gi_cascade.glsl.gen.h"
#include "servers/rendering/renderer_rd/shaders/effects/canvas_gi_jfa.glsl.gen.h"
#include "servers/rendering/renderer_rd/shaders/effects/canvas_gi_occluder.glsl.gen.h"
#include "servers/rendering/rendering_device.h"

namespace RendererRD {

// 2D global illumination: screen-space radiance cascades (webgpu_site/LIGHTING_2D_DESIGN.md section 6.5, board task 545). One set of
// targets per viewport that has it, all sized from the viewport and the rendering/2d/gi/* settings (canvas_gi_2d.h):
//
//   capture   an RGBA16F render target the canvas renderer draws the items with a gi_mode into, with its GI variant of the canvas
//             shader (RendererCanvasRenderRD::_gi_render): rgb is the premultiplied radiance an item sends back, a its opacity.
//   jump flood  two RGBA16F targets: the nearest non-empty texel of every texel, as the sphere tracing's step (canvas_gi_jfa.glsl).
//   cascades  two RGBA16F targets, ping-pong, top cascade first (canvas_gi_cascade.glsl). The last one written is cascade 0, in
//             the direction-first layout: the texture is two by two tiles, tile (i, j) holds the radiance coming from the quarter
//             turn i + 2 j of directions for the probe at each texel of the tile (the texture's size is that of the capture, so a
//             tile has size / 2 probes, spaced 2 GI pixels apart). A lit item reads its four bins and weighs them by its normal
//             (phase 9).
//
// This class makes the targets and runs the compute passes; the capture is drawn by the canvas renderer, which owns the items.
class CanvasGI {
public:
	struct Capture {
		RID render_target; // The render target to draw the GI items into.
		float scale = 1.0f; // GI pixels per viewport pixel.
	};

	// A LightOccluder2D to draw into the capture (board task 592): a closed polygon's triangles, or an open one's lines.
	struct Occluder {
		uint64_t shape_version = 0; // changes whenever the polygon's points do.
		Transform2D transform; // occluder to canvas
		Color gi_color; // LightOccluder2D.gi_color
		const Vector<Vector2> *points = nullptr; // the triangles' points
		const Vector<int> *triangles = nullptr;
		const Vector<Vector2> *segments = nullptr; // both ends of each line
	};

	CanvasGI();
	~CanvasGI();

	// Draws the occluders into the capture of p_render_target (after prepare(), before the items). p_vertex_format is the format of
	// the triangles' vertex arrays.
	void draw_occluders(RID p_render_target, const LocalVector<Occluder> &p_occluders, const Transform2D &p_canvas_transform, float p_bounce);

	// Makes (or resizes, or keeps) the targets of a viewport's render target and returns the one to draw the capture into, cleared
	// by the first draw that reaches it. False when the passes cannot run.
	bool prepare(RID p_render_target, const Size2i &p_viewport_size, const CanvasGI2D::Settings &p_settings, Capture &r_capture);
	// The jump flood and the cascades, once the capture is drawn.
	void trace(RID p_render_target, uint64_t p_frame);
	// GI is on for the viewport but nothing is marked this frame: its picture is "no light".
	void mark_empty(RID p_render_target, uint64_t p_frame);
	// GI is off for the viewport: frees its targets.
	void release(RID p_render_target);
	bool has_targets() const { return !targets.is_empty(); }

	// Cascade 0 of the last trace, or an invalid RID when there is none this frame.
	RID get_texture(RID p_render_target) const;
	// Viewport pixels per GI pixel of the last trace (1 when there is none).
	int get_divisor(RID p_render_target) const;
	// Frees the targets of render targets that no longer exist (a viewport freed while it had GI). Cheap: a walk over the viewports
	// that have GI, which are few.
	void free_stale();
	Dictionary get_info(RID p_render_target) const;

private:
	struct PushConstant {
		int32_t size[2];
		int32_t content[2];
		int32_t cascade;
		int32_t num_cascades;
		float l0;
		int32_t steps;
		int32_t bilinear_fix;
		int32_t mode;
		int32_t pad[2];
	};
	static_assert(sizeof(PushConstant) <= 128, "WebGPU emulates at most 128 bytes of push constants.");

	// What an occluder's vertices are made from: compared every frame to the occluders in the buffer.
	struct OccluderState {
		uint64_t shape_version = 0;
		Transform2D transform;
		Color gi_color;
	};

	struct OccluderVertex {
		float position[2]; // canvas space; a line's first end
		float other[2]; // a line's second end
		float color[4]; // premultiplied radiance it sends back and its opacity, in the capture's color space
		float corner; // a line quad's corner, 0 to 3; -1 for a triangle's vertex
	};

	struct Targets {
		RID capture_render_target;
		RID jfa[2];
		RID cascades[2];
		CanvasGI2D::Layout layout;
		CanvasGI2D::Settings settings;
		bool ran = false; // trace() ran for the last frame that asked for GI.
		uint32_t passes = 0; // compute passes of the last trace.
		uint32_t occluder_draws = 0; // draw calls the occluders took in the last capture.
		uint32_t occluder_uploads = 0; // times the occluders' vertices were built and uploaded since the targets were made.
		// The occluders in the capture, merged in canvas space into one buffer drawn with one call (board task 928). Kept until
		// an occluder, its shape or the bounce changes; the camera moves through the push constant alone.
		LocalVector<OccluderState> occluder_state;
		float occluder_bounce = 0.0f;
		LocalVector<uint32_t> occluder_indices;
		uint32_t occluder_vertex_count = 0;
		RID occluder_vertex_buffer;
		RID occluder_vertex_array;
		RID occluder_index_buffer;
		RID occluder_index_array;
		uint64_t frame = UINT64_MAX; // the frame of the last trace.
	};

	void _free_targets(Targets &r_targets);
	void _free_occluder_buffers(Targets &r_targets);
	void _update_occluders(Targets &r_targets, const LocalVector<Occluder> &p_occluders, float p_bounce);
	RID _create_texture(const Size2i &p_size) const;
	void _ensure_pipelines();

	CanvasGiJfaShaderRD jfa_shader;
	RID jfa_shader_version;
	RID jfa_pipeline;
	CanvasGiCascadeShaderRD cascade_shader;
	RID cascade_shader_version;
	RID cascade_pipeline;
	CanvasGiOccluderShaderRD occluder_shader;
	RID occluder_shader_version;
	PipelineCacheRD occluder_pipeline;
	RD::VertexFormatID occluder_vertex_format = RD::INVALID_ID;

	struct OccluderPushConstant {
		float modelview[8]; // canvas to clip space
		float width[2];
		float pad[2];
	};
	static_assert(sizeof(OccluderPushConstant) <= 128, "WebGPU emulates at most 128 bytes of push constants.");

	HashMap<RID, Targets> targets;
};

} // namespace RendererRD
