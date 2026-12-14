/**************************************************************************/
/*  fsr3_frame_generation.h                                               */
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

// FSR 3 frame generation (2x): AMD FidelityFX SDK 1.1.4's frame interpolation and optical flow, for a viewport that is
// shown on a window on the Vulkan driver, Forward+. Vendor neutral, and independent of the scaling mode: the 3D
// renderer stores a motion vector for every pixel whenever it is requested. Each frame:
//   1. The 3D renderer hands over its depth, motion vectors and camera (set_scene_inputs) and, once the post stack is
//      done, a copy of the image before any 2D is drawn (capture_hudless).
//   2. When the viewport has drawn its 2D too (finish_viewport) the finished image is the real frame: the frame
//      half way between it and the one before is interpolated (fsr3/fsr3.cpp) at the viewport's size, in its format
//      (8 bit sRGB, or linear half float with HDR 2D).
//   3. When the window's blits are drawn (RendererCompositorRD::blit_render_targets_to_screen), they are drawn a second
//      time with the interpolated image in place of the render target, into an image of the window's size
//      (begin_window_frame, end_window_frame): scaled, letterboxed and converted to the window's colour space (SDR or
//      HDR) exactly as the real frame is. That image goes to the swap chain (RenderingDevice::screen_set_generated_frame).
//   4. The Vulkan driver presents it at once and the real frame half a frame time later, through the presenter DLSS
//      Frame Generation uses too (drivers/vulkan/frame_presenter_vulkan.h).
// See webgpu_notes/TASKS.md 2.87.

#include "core/math/vector2.h"
#include "core/math/vector2i.h"
#include "core/templates/rid.h"
#include "servers/display/display_server_enums.h"

namespace RendererRD {

namespace FSR3FrameGeneration {

struct SceneInputs {
	RID depth;
	RID motion_vectors; // UV units (previous - current), render size.
	Size2i render_size;
	float z_near = 0.05f;
	float z_far = 4000.0f;
	float fovy = 1.0f; // Radians.
	float delta_time = 0.0f; // Seconds.
	Vector2 jitter; // Render pixels.
	bool reset = false;
};

// Whether the renderer, the GPU and the driver can do it.
bool is_supported();

// The viewport (shown on `p_window`) asks for frame generation, or stops asking.
void set_requested(RID p_render_target, DisplayServerEnums::WindowID p_window, bool p_requested);
bool is_requested(RID p_render_target);

// The last second of presenting: all presented frames a second, the real ones, and the average time from the engine
// starting a frame to its real image being presented, in milliseconds. False when nothing was presented yet.
bool get_statistics(float &r_presented_fps, float &r_real_fps, float &r_latency_ms);

// The 3D renderer's part. `p_render_target` is the viewport's render target.
void set_scene_inputs(RID p_render_target, const SceneInputs &p_inputs);
// Call once the 3D image is final and before the 2D canvas draws over it.
void capture_hudless(RID p_render_target);

// The viewport has drawn 3D and 2D. Returns whether a frame was generated for the window. `p_output_max_value` is the
// largest value an HDR 2D render target holds (the window's peak, 1.0 when it is SDR).
bool finish_viewport(RID p_render_target, DisplayServerEnums::WindowID p_window, uint64_t p_frame_start_usec, float p_output_max_value);

// The compositor's part, when it has drawn the window's blits.
struct WindowFrame {
	RID render_target; // The viewport whose frame was generated.
	RID generated; // Its generated frame: the render target's size and format.
	RID framebuffer; // The window's size: draw the window's blits here, `generated` in place of the render target.
	RID real_framebuffer; // Only with GODOT_FSR3_FG_DUMP: the same blits with the real frame, to compare with.
};
// False when no frame was generated for the window this frame. `p_linear`: the window's colour space is linear (HDR).
bool begin_window_frame(DisplayServerEnums::WindowID p_window, Size2i p_window_size, bool p_linear, WindowFrame &r_frame);
// The blits are drawn: hands the result to the window's swap chain.
void end_window_frame(DisplayServerEnums::WindowID p_window);

// The viewport stopped asking for frame generation, was resized or freed.
void release(RID p_render_target, DisplayServerEnums::WindowID p_window);
// Frees everything, the effect's shaders included (the renderer is going away).
void release_all();

} // namespace FSR3FrameGeneration

} // namespace RendererRD
