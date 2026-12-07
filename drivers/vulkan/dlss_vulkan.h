/**************************************************************************/
/*  dlss_vulkan.h                                                         */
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

// NVIDIA DLSS Super Resolution through the NGX SDK, on the Vulkan driver. Compiled only with `dlss=yes`
// (DLSS_ENABLED), which needs NVIDIA's SDK fetched by misc/scripts/install_dlss.py; without it nothing here exists,
// RD::SUPPORTS_DLSS is false and a viewport asking for DLSS renders with FSR 2. The renderer side is
// servers/rendering/renderer_rd/effects/dlss.{h,cpp}. See webgpu_notes/TASKS.md 2.70.

#ifdef DLSS_ENABLED

#include "core/math/vector2.h"
#include "core/os/mutex.h"
#include "core/templates/rid.h"
#include "core/math/vector2i.h"
#include "core/string/ustring.h"
#include "core/templates/vector.h"
#include "servers/rendering/rendering_server_enums.h"

#include "drivers/vulkan/godot_vulkan.h"

namespace DLSSVulkan {

// The device extensions NGX asks for on this GPU (empty when it offers none). Call before the device is created.
Vector<CharString> get_required_device_extensions(VkInstance p_instance, VkPhysicalDevice p_physical_device);

// After the device exists. Never fails the driver: when NGX or the DLSS library is missing, is_available() stays false.
void initialize(VkInstance p_instance, VkPhysicalDevice p_physical_device, VkDevice p_device);
void shutdown(VkDevice p_device);

// NGX started, the DLSS library was found and the driver reports Super Resolution available on this GPU.
bool is_available();
// The same for Ray Reconstruction (libnvidia-ngx-dlssd.so).
bool is_ray_reconstruction_available();

// One DLSS feature: a render size, a display size and a quality level. Made on the render thread by the renderer;
// NGX creates the feature itself inside the first evaluate, which has a command buffer to record into.
struct Context;

struct CreateParams {
	Size2i render_size; // The largest render size this context will see (dynamic 3D resolution renders below it).
	Size2i display_size;
	RSE::ViewportDLSSQuality quality = RSE::VIEWPORT_DLSS_QUALITY_QUALITY;
	bool depth_inverted = true; // Godot's reversed Z.
	bool motion_vectors_jittered = false; // Whether the motion vectors still hold the projection jitter.
	bool auto_exposure = true;
	// Ray Reconstruction (NVSDK_NGX_Feature_RayReconstruction) instead of Super Resolution: the same slot of the frame,
	// but it denoises as well, from the guide buffers in EvalParams. Fixed for the life of the context.
	bool ray_reconstruction = false;
};

struct EvalParams {
	RID color; // Pre-tonemap linear HDR at the render size.
	RID depth;
	RID motion_vectors; // UV units (previous - current), render size.
	RID output; // A storage image at the display size.
	Size2i render_size; // This frame's size, within the context's.
	Vector2 jitter_pixels; // The projection jitter in render pixels, the motion vectors' axes.
	Vector2 motion_vector_scale; // Takes the motion vectors to render pixels.
	bool reset = false; // Drop the history (camera cut, new level).
	float delta_time = 0.0f; // Seconds.
	// The value that multiplies the colour on its way to the tonemapper (the environment's exposure). Used when the
	// context was made without auto exposure: it goes to NGX as a 1x1 texture.
	float exposure = 1.0f;

	// Ray Reconstruction only (CreateParams::ray_reconstruction), all at the render size:
	RID diffuse_albedo; // Non-sRGB, 8 bit or more. Sky: (0.5, 0.5, 0.5).
	RID specular_albedo; // The split-sum environment BRDF term. Sky: 0.
	RID normals_roughness; // World space normals in xyz, linear roughness in w. Sky: 0.
	RID specular_hit_distance; // Optional, metres from the surface to what its reflection hit (65504 for the sky); with the matrices below.
	float world_to_view[16] = {}; // Row-major, left multiplication (NGX's layout). Only with specular_hit_distance.
	float view_to_clip[16] = {}; // Without jitter.
};

Context *context_create(const CreateParams &p_params);
// Frees the context once the commands that name it have run, and releases NGX's feature after the GPU is idle.
void context_free(Context *p_context);
Size2i context_get_max_render_size(const Context *p_context);
Size2i context_get_display_size(const Context *p_context);
bool context_get_auto_exposure(const Context *p_context);
bool context_get_ray_reconstruction(const Context *p_context);
RSE::ViewportDLSSQuality context_get_quality(const Context *p_context);
// NGX refused to create or evaluate the feature: the renderer takes FSR 2 from then on.
bool context_has_failed(const Context *p_context);

// Records the upscale as a driver callback of the current frame's graph.
Error evaluate(Context *p_context, const EvalParams &p_params);

/*************************/
/**** FRAME GENERATION ****/
/*************************/

// NGX started, its model library (libnvidia-ngx-dlssg.so) was found and the driver reports Frame Generation available
// (2x: this GPU has no multi frame generation).
bool is_frame_generation_available();

// One Frame Generation feature: the size of the finished frame it interpolates and the size the depth and motion
// vectors have.
struct FGContext;

struct FGCreateParams {
	Size2i display_size; // The finished frame (after the post stack and the UI).
	Size2i render_size; // The largest depth and motion vector size it will see.
	uint32_t backbuffer_format = 0; // A VkFormat.
	bool dynamic_resolution = false;
	bool ui_recomposition = false; // The evaluates will carry `hudless` and `ui`.
};

struct FGEvalParams {
	RID backbuffer; // The finished frame, with the UI.
	RID depth;
	RID motion_vectors; // UV units (previous - current).
	RID hudless; // Optional: the 3D image before the 2D canvas, same format as the backbuffer.
	RID ui; // Optional, with `hudless`: the canvas as premultiplied colour and alpha.
	RID output; // A storage image like the backbuffer: the interpolated frame.
	Size2i render_size; // This frame's depth and motion vector size.
	Vector2 motion_vector_scale; // Takes the motion vectors to pixels.
	// Row-major, post-multiplication, without jitter (NGX's layout; Godot's column-major `Projection::columns` as they are).
	float camera_view_to_clip[16] = {};
	float clip_to_camera_view[16] = {};
	float clip_to_prev_clip[16] = {};
	float prev_clip_to_clip[16] = {};
	float camera_position[3] = {};
	float camera_up[3] = {};
	float camera_right[3] = {};
	float camera_forward[3] = {};
	float z_near = 0.05f;
	float z_far = 4000.0f;
	float fov_y = 1.0f; // Radians.
	float aspect = 1.0f;
	Vector2 jitter; // Clip space.
	bool depth_inverted = true;
	bool reset = false; // A camera cut: the next generated frame is a copy of this one.
	bool orthogonal = false;
};

FGContext *fg_context_create(const FGCreateParams &p_params);
void fg_context_free(FGContext *p_context);
bool fg_context_has_failed(const FGContext *p_context);
// The last evaluate recorded into a command buffer that has run through the driver's present: its output holds a frame.
bool fg_context_output_valid(const FGContext *p_context);
Size2i fg_context_get_display_size(const FGContext *p_context);
Size2i fg_context_get_render_size(const FGContext *p_context);
Error fg_evaluate(FGContext *p_context, const FGEvalParams &p_params);

// Presenting. A swap chain with frame generation on owns one FramePresenter: after the frame's commands have been
// submitted it presents the generated frame at once, then the real frame half a frame time later from its own thread.
struct FramePresenter;

FramePresenter *presenter_create(VkDevice p_device, uint32_t p_queue_family);
void presenter_destroy(FramePresenter *p_presenter);
// Waits until every real frame it holds back has been presented (before the swap chain is resized or another frame
// is presented some other way).
void presenter_flush(FramePresenter *p_presenter);
// Frees what depends on the swap chain's images (before they are destroyed). Flushes first.
void presenter_reset(FramePresenter *p_presenter);

struct PresentRequest {
	VkQueue queue = VK_NULL_HANDLE;
	BinaryMutex *queue_mutex = nullptr; // The driver's submit mutex for that queue.
	PFN_vkQueuePresentKHR present_function = nullptr;
	PFN_vkAcquireNextImageKHR acquire_function = nullptr;
	VkSwapchainKHR swapchain = VK_NULL_HANDLE;
	const VkImage *swapchain_images = nullptr;
	uint32_t swapchain_image_count = 0;
	VkExtent2D swapchain_extent = {};
	uint32_t real_image_index = 0; // The image the frame was rendered to.
	const VkSemaphore *real_wait_semaphores = nullptr; // What the real frame's present waits on (its commands finishing).
	uint32_t real_wait_semaphore_count = 0;
	VkImage generated_image = VK_NULL_HANDLE; // In GENERAL layout, all its writes done by the frame's commands.
	VkExtent2D generated_extent = {};
	uint64_t frame_start_usec = 0;
	// Low latency (VK_NV_low_latency2): the real frame's present carries this id and is bracketed by present markers.
	// Zero when the mode is off. The generated frame is presented without one.
	uint64_t present_id = 0;
	VkDevice latency_device = VK_NULL_HANDLE;
	PFN_vkSetLatencyMarkerNV latency_marker_function = nullptr;
};

// Returns false when the swap chain is out of date.
bool presenter_present_with_generated_frame(FramePresenter *p_presenter, const PresentRequest &p_request);
// The same bookkeeping for a frame that is presented as usual, so a latency comparison has a baseline
// (GODOT_DLSS_FG_LOG only).
void presenter_note_plain_frame(FramePresenter *p_presenter, VkQueue p_queue, BinaryMutex *p_queue_mutex, uint64_t p_frame_start_usec);
// A present failed on the presenter's thread with out of date: the swap chain needs a resize.
bool presenter_take_out_of_date(FramePresenter *p_presenter);

struct FrameGenerationStats {
	float presented_fps = 0.0f; // All presented frames, generated and real, over the last second.
	float real_fps = 0.0f; // Real frames only.
	float real_frame_latency_ms = 0.0f; // Average, engine frame start to the real frame being presented.
};
FrameGenerationStats get_frame_generation_stats();

} // namespace DLSSVulkan

#endif // DLSS_ENABLED
