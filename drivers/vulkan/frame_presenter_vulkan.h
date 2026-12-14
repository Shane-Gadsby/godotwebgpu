/**************************************************************************/
/*  frame_presenter_vulkan.h                                              */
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

// Frame generation's presenting, for any interpolator (DLSS Frame Generation, drivers/vulkan/dlss_vulkan.h, and FSR 3
// frame interpolation, servers/rendering/renderer_rd/effects/fsr3_frame_generation.h): the renderer hands the swap chain
// a generated frame (RenderingDevice::screen_set_generated_frame()), and the driver's present gives it to the presenter
// below instead of presenting the real frame itself. See webgpu_notes/TASKS.md 2.70 and 2.87.

#include "core/os/mutex.h"
#include "drivers/vulkan/frame_presenter_stats.h"
#include "drivers/vulkan/godot_vulkan.h"

namespace FramePresenterVulkan {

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

} // namespace FramePresenterVulkan
