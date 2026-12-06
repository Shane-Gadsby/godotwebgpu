/**************************************************************************/
/*  dlss_frame_generation.h                                               */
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

// NVIDIA DLSS Frame Generation (2x) on the Vulkan driver, for a viewport that is shown on a window and renders with
// DLSS. Built only with `dlss=yes` (DLSS_ENABLED). The frame goes through three steps a frame:
//   1. The 3D renderer hands over its depth, motion vectors and cameras (set_scene_inputs) and, once the post stack is
//      done, a copy of the image before any 2D is drawn (capture_hudless).
//   2. When the viewport has drawn its 2D too (finish_viewport) the finished image is the real frame: it is copied,
//      interpolated against the frame before it (NGX), and the interpolated image is handed to the window's swap
//      chain (RenderingDevice::screen_set_generated_frame).
//   3. The Vulkan driver presents the interpolated frame at once and the real frame half a frame time later.
// See webgpu_notes/TASKS.md 2.70 and drivers/vulkan/dlss_vulkan.h.

#ifdef DLSS_ENABLED

#include "core/math/projection.h"
#include "core/math/transform_3d.h"
#include "core/math/vector2.h"
#include "core/math/vector2i.h"
#include "core/templates/rid.h"
#include "servers/display/display_server_enums.h"

namespace RendererRD {

namespace DLSSFrameGeneration {

struct SceneInputs {
	RID depth;
	RID motion_vectors; // UV units (previous - current), render size.
	Size2i render_size;
	Projection projection; // The camera's, without jitter.
	Projection previous_projection;
	Transform3D transform;
	Transform3D previous_transform;
	float z_near = 0.05f;
	float z_far = 4000.0f;
	Vector2 jitter; // Godot's clip space jitter.
	bool reset = false;
	bool orthogonal = false;
};

// Whether the build, the GPU and the driver can do it.
bool is_supported();

// The viewport (shown on `p_window`) asks for frame generation, or stops asking.
void set_requested(RID p_render_target, DisplayServerEnums::WindowID p_window, bool p_requested);
bool is_requested(RID p_render_target);

// The last second of presenting: all presented frames a second, the real ones, and the average time from the engine
// starting a frame to its real image being presented, in milliseconds. False when nothing was presented yet.
bool get_statistics(float &r_presented_fps, float &r_real_fps, float &r_latency_ms);

// The 3D renderer's part. `p_render_target` is the viewport's render target.
void set_scene_inputs(RID p_render_target, const SceneInputs &p_inputs);
// The viewport drew its 2D a second time into `p_ui_render_target`, over a transparent black clear: premultiplied colour
// and opacity, which is the user interface the generated frame must not smear.
void set_ui_render_target(RID p_render_target, RID p_ui_render_target);
// Call once the 3D image is final and before the 2D canvas draws over it.
void capture_hudless(RID p_render_target);

// The viewport has drawn 3D and 2D. Returns whether a generated frame was handed to the window.
bool finish_viewport(RID p_render_target, DisplayServerEnums::WindowID p_window, uint64_t p_frame_start_usec);

// The viewport stopped asking for frame generation, was resized or freed.
void release(RID p_render_target, DisplayServerEnums::WindowID p_window);
void release_all();

} // namespace DLSSFrameGeneration

} // namespace RendererRD

#endif // DLSS_ENABLED
