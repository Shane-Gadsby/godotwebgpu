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

#ifdef GLES3_ENABLED

#include "platform_gl.h"

#include "core/templates/hash_map.h"
#include "core/variant/dictionary.h"
#include "drivers/gles3/shaders/effects/canvas_gi.glsl.gen.h"
#include "servers/rendering/canvas_gi_2d.h"
#include "servers/rendering/canvas_gi_2d_capture.h"

namespace GLES3 {

// 2D global illumination in the Compatibility renderer (board task 919). RendererRD::CanvasGI is the reference: the same
// capture, jump flood and radiance cascades in the same layout, run as full-screen fragment passes instead of compute ones.
// Per viewport with GI: the capture (an RGBA16F render target the canvas renderer draws into), two RGBA16F textures for the
// jump flood and two for the cascades. It needs float color buffers: without them GI does nothing.
class CanvasGI {
public:
	struct Capture {
		RID render_target; // The render target to draw the GI items into.
		float scale = 1.0f; // GI pixels per viewport pixel.
	};

	using Occluder = CanvasGI2D::Occluder;

	CanvasGI();
	~CanvasGI();

	static bool is_supported();

	// Makes (or resizes, or keeps) the targets of a viewport's render target and returns the one to draw the capture into,
	// to be cleared by the first draw that reaches it.
	bool prepare(RID p_render_target, const Size2i &p_viewport_size, const CanvasGI2D::Settings &p_settings, Capture &r_capture);
	// Draws the occluders into the capture (after prepare(), before the items).
	void draw_occluders(RID p_render_target, const LocalVector<Occluder> &p_occluders, const Transform2D &p_canvas_transform, float p_bounce);
	// The jump flood and the cascades, once the capture is drawn.
	void trace(RID p_render_target, uint64_t p_frame);
	// GI is on for the viewport but nothing is marked this frame: its picture is "no light".
	void mark_empty(RID p_render_target, uint64_t p_frame);
	// GI is off for the viewport: frees its targets.
	void release(RID p_render_target);
	bool has_targets() const { return !targets.is_empty(); }
	// Frees the targets of render targets that no longer exist.
	void free_stale();

	// Cascade 0 of the last trace, or 0 when there is none this frame.
	GLuint get_texture(RID p_render_target) const;
	// Viewport pixels per GI pixel of the last trace (1 when there is none).
	int get_divisor(RID p_render_target) const;
	Dictionary get_info(RID p_render_target);

private:
	struct Targets {
		RID capture_render_target;
		GLuint jfa[2] = {};
		GLuint jfa_fbo[2] = {};
		GLuint cascades[2] = {};
		GLuint cascades_fbo[2] = {};
		CanvasGI2D::Layout layout;
		CanvasGI2D::Settings settings;
		bool ran = false; // trace() ran for the last frame that asked for GI.
		uint32_t passes = 0;
		uint32_t occluder_draws = 0;
		uint32_t occluder_uploads = 0;
		LocalVector<CanvasGI2D::OccluderState> occluder_state;
		float occluder_bounce = 0.0f;
		GLuint occluder_vertex_array = 0;
		GLuint occluder_buffers[2] = {}; // Vertices, indices.
		uint32_t occluder_vertex_count = 0;
		uint32_t occluder_index_count = 0;
		uint64_t frame = UINT64_MAX; // The frame of the last trace.
		// Texture RIDs over cascade 0, the jump flood field and the capture, for get_info(): made when it is first asked.
		RID info_textures[3];
	};

	void _free_targets(Targets &r_targets);
	void _free_occluder_buffers(Targets &r_targets);
	void _update_occluders(Targets &r_targets, const LocalVector<Occluder> &p_occluders, float p_bounce);
	void _draw_screen_triangle();
	RID _info_texture(Targets &r_targets, int p_index, GLuint p_texture);

	CanvasGiShaderGLES3 shader;
	RID shader_version;
	GLuint screen_triangle = 0;
	GLuint screen_triangle_array = 0;

	HashMap<RID, Targets> targets;
};

} // namespace GLES3

#endif // GLES3_ENABLED
