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
};

Context *context_create(const CreateParams &p_params);
// Frees the context once the commands that name it have run, and releases NGX's feature after the GPU is idle.
void context_free(Context *p_context);
Size2i context_get_max_render_size(const Context *p_context);
Size2i context_get_display_size(const Context *p_context);
RSE::ViewportDLSSQuality context_get_quality(const Context *p_context);
// NGX refused to create or evaluate the feature: the renderer takes FSR 2 from then on.
bool context_has_failed(const Context *p_context);

// Records the upscale as a driver callback of the current frame's graph.
Error evaluate(Context *p_context, const EvalParams &p_params);

} // namespace DLSSVulkan

#endif // DLSS_ENABLED
