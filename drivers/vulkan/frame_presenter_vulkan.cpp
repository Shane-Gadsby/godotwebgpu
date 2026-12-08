/**************************************************************************/
/*  frame_presenter_vulkan.cpp                                            */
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

#include "frame_presenter_vulkan.h"

#include "core/io/file_access.h"
#include "core/os/condition_variable.h"
#include "core/os/os.h"
#include "core/os/thread.h"
#include "core/string/print_string.h"
#include "core/templates/local_vector.h"

#include <atomic>

namespace FramePresenterVulkan {

/*******************/
/**** PRESENTER ****/
/*******************/

namespace {

struct PresenterJob {
	PFN_vkQueuePresentKHR present_function = nullptr;
	VkQueue queue = VK_NULL_HANDLE;
	BinaryMutex *queue_mutex = nullptr;
	VkSwapchainKHR swapchain = VK_NULL_HANDLE;
	uint32_t image_index = 0;
	VkSemaphore wait_semaphores[4] = {};
	uint32_t wait_count = 0;
	VkFence fence = VK_NULL_HANDLE; // Signalled when the generated frame's copy is done: that frame is on its way to the display.
	uint64_t frame_start_usec = 0;
	uint64_t seq = 0; // Which fence the observer thread reports (GODOT_DLSS_FG_LOG, or a pacing mode that needs it).
	// The generated frame's present, when the presenter thread makes it (GODOT_FSR3_FG_PACING=hold).
	bool gen_deferred = false;
	uint32_t gen_image_index = 0;
	VkSemaphore gen_semaphore = VK_NULL_HANDLE;
	uint64_t gen_present_usec = 0; // When the generated present was called (render thread), for the log.
	uint64_t present_id = 0;
	VkDevice latency_device = VK_NULL_HANDLE;
	PFN_vkSetLatencyMarkerNV latency_marker_function = nullptr;
	bool present = true; // false: only note when the GPU finished (the baseline log).
};

} // namespace

struct FramePresenter {
	static constexpr uint32_t SLOT_COUNT = 6;

	VkDevice device = VK_NULL_HANDLE;
	VkCommandPool pool = VK_NULL_HANDLE;
	struct Slot {
		VkCommandBuffer command_buffer = VK_NULL_HANDLE;
		VkSemaphore acquire_semaphore = VK_NULL_HANDLE;
		VkFence fence = VK_NULL_HANDLE;
		bool used = false;
	};
	Slot slots[SLOT_COUNT];
	uint32_t next_slot = 0;

	// Per swap chain image: the semaphore the generated frame's present waits on.
	VkSwapchainKHR semaphores_swapchain = VK_NULL_HANDLE;
	LocalVector<VkSemaphore> image_semaphores;

	Thread thread;
	BinaryMutex mutex;
	ConditionVariable job_available;
	ConditionVariable became_idle;
	LocalVector<PresenterJob> jobs;
	uint32_t busy = 0; // Jobs queued or being presented.
	bool quit = false;
	bool thread_started = false;

	std::atomic<bool> out_of_date{ false };

	// GODOT_DLSS_FG_LOG only: the thread above is asleep half a frame at a time, so when it sees a fence signalled is not
	// when the GPU finished. This one only waits on fences, in order, and notes the time it did.
	struct Watch {
		VkFence fence = VK_NULL_HANDLE;
		uint64_t seq = 0;
		uint64_t time = 0;
	};
	Thread watch_thread;
	BinaryMutex watch_mutex;
	ConditionVariable watch_available;
	ConditionVariable watch_result;
	LocalVector<Watch> watch_queue;
	LocalVector<Watch> watch_finished;
	uint64_t next_seq = 1;
	bool watch_started = false;

	// Pacing: the interval between two real frames, as measured at the GPU completing the generated copies.
	double interval_usec = 0.0;
	uint64_t last_done_usec = 0;
	uint64_t last_generated_target_usec = 0; // GODOT_FSR3_FG_PACING=hold

	// Statistics.
	BinaryMutex stats_mutex;
	LocalVector<uint64_t> present_times;
	LocalVector<uint64_t> real_present_times;
	double latency_sum_usec = 0.0;
	uint32_t latency_count = 0;
	Ref<FileAccess> log_file;
};

namespace {

FramePresenter *stats_presenter = nullptr; // The most recent presenter, for get_frame_generation_stats().

void presenter_note_present(FramePresenter *p_presenter, bool p_real, uint64_t p_now) {
	MutexLock lock(p_presenter->stats_mutex);
	p_presenter->present_times.push_back(p_now);
	if (p_real) {
		p_presenter->real_present_times.push_back(p_now);
	}
	while (!p_presenter->present_times.is_empty() && p_now - p_presenter->present_times[0] > 1000000) {
		p_presenter->present_times.remove_at(0);
	}
	while (!p_presenter->real_present_times.is_empty() && p_now - p_presenter->real_present_times[0] > 1000000) {
		p_presenter->real_present_times.remove_at(0);
	}
}

void sleep_until_usec(uint64_t p_target) {
	for (;;) {
		const uint64_t now = OS::get_singleton()->get_ticks_usec();
		if (now >= p_target) {
			return;
		}
		const uint64_t remaining = p_target - now;
		if (remaining > 1500) {
			OS::get_singleton()->delay_usec(remaining - 1000);
		}
		// The last stretch is spun: a sleep that is a millisecond late is a stutter.
	}
}

uint64_t watch_get_time(FramePresenter *p_presenter, uint64_t p_seq, uint64_t p_fallback);

// GODOT_FSR3_FG_PACING: how the frames are timed (webgpu_notes/TASKS.md 2.87). Unset is the pacing described there.
//   anchor  the real frame is presented half a frame after the GPU finished the generated copy, as seen by a thread that
//           only waits for it, not after the presenter thread got round to the job (it can be late after a present that
//           blocked, and then every real frame after it was late too)
//   hold    anchor, and the generated frame is presented by this thread too, never closer than 95% of the frame interval
//           after the one before: frames that arrive early after a late one are held for a moment instead of bunching
enum PacingMode {
	PACING_BASE,
	PACING_ANCHOR,
	PACING_HOLD,
};

PacingMode pacing_mode() {
	static const PacingMode mode = []() {
		const String value = OS::get_singleton()->get_environment("GODOT_FSR3_FG_PACING");
		return value == "anchor" ? PACING_ANCHOR : (value == "hold" ? PACING_HOLD : PACING_BASE);
	}();
	return mode;
}

VkResult present_generated(FramePresenter *p_presenter, const PresenterJob &p_job) {
	VkPresentInfoKHR present_info = {};
	present_info.sType = VK_STRUCTURE_TYPE_PRESENT_INFO_KHR;
	present_info.waitSemaphoreCount = 1;
	present_info.pWaitSemaphores = &p_job.gen_semaphore;
	present_info.swapchainCount = 1;
	present_info.pSwapchains = &p_job.swapchain;
	present_info.pImageIndices = &p_job.gen_image_index;
	MutexLock queue_lock(*p_job.queue_mutex);
	return p_job.present_function(p_job.queue, &present_info);
}

void presenter_thread_main(void *p_userdata) {
	FramePresenter *presenter = static_cast<FramePresenter *>(p_userdata);
	for (;;) {
		PresenterJob job;
		{
			MutexLock lock(presenter->mutex);
			while (presenter->jobs.is_empty() && !presenter->quit) {
				presenter->job_available.wait(lock);
			}
			if (presenter->jobs.is_empty()) {
				return;
			}
			job = presenter->jobs[0];
			presenter->jobs.remove_at(0);
		}

		const PacingMode mode = pacing_mode();
		uint64_t watched_done = 0;
		uint64_t done;
		if (job.present && job.seq != 0 && mode != PACING_BASE) {
			// The time the GPU finished, from the thread that only waits for it.
			done = watched_done = watch_get_time(presenter, job.seq, 0);
		} else {
			vkWaitForFences(presenter->device, 1, &job.fence, VK_TRUE, UINT64_MAX);
			done = OS::get_singleton()->get_ticks_usec();
		}

		if (job.present) {
			// The generated frame is on its way to the display. Show the real frame half a real frame time later.
			if (presenter->last_done_usec != 0 && done > presenter->last_done_usec && done - presenter->last_done_usec < 500000) {
				const double dt = double(done - presenter->last_done_usec);
				presenter->interval_usec = presenter->interval_usec == 0.0 ? dt : presenter->interval_usec * 0.9 + dt * 0.1;
			}
			presenter->last_done_usec = done;
			uint64_t generated_present_begin = job.gen_present_usec;
			if (job.gen_deferred) {
				uint64_t target = done;
				if (presenter->interval_usec > 0.0 && presenter->last_generated_target_usec != 0) {
					target = MAX(done, presenter->last_generated_target_usec + uint64_t(presenter->interval_usec * 0.95));
				}
				presenter->last_generated_target_usec = target;
				sleep_until_usec(target);
				generated_present_begin = OS::get_singleton()->get_ticks_usec();
				const VkResult generated_result = present_generated(presenter, job);
				if (generated_result == VK_ERROR_OUT_OF_DATE_KHR) {
					presenter->out_of_date = true;
				} else if (generated_result != VK_SUCCESS && generated_result != VK_SUBOPTIMAL_KHR) {
					ERR_PRINT_ONCE(vformat("Frame generation: presenting the generated frame failed (VkResult %d).", (int)generated_result));
				}
				presenter_note_present(presenter, false, OS::get_singleton()->get_ticks_usec());
				if (presenter->interval_usec > 0.0) {
					sleep_until_usec(target + uint64_t(presenter->interval_usec * 0.5));
				}
			} else if (presenter->interval_usec > 0.0) {
				sleep_until_usec(done + uint64_t(presenter->interval_usec * 0.5));
			}

			VkPresentInfoKHR present_info = {};
			present_info.sType = VK_STRUCTURE_TYPE_PRESENT_INFO_KHR;
			present_info.waitSemaphoreCount = job.wait_count;
			present_info.pWaitSemaphores = job.wait_semaphores;
			present_info.swapchainCount = 1;
			present_info.pSwapchains = &job.swapchain;
			present_info.pImageIndices = &job.image_index;
			VkPresentIdKHR present_id_info = {};
			if (job.present_id != 0) {
				present_id_info.sType = VK_STRUCTURE_TYPE_PRESENT_ID_KHR;
				present_id_info.swapchainCount = 1;
				present_id_info.pPresentIds = &job.present_id;
				present_info.pNext = &present_id_info;
			}
			VkSetLatencyMarkerInfoNV marker_info = {};
			marker_info.sType = VK_STRUCTURE_TYPE_SET_LATENCY_MARKER_INFO_NV;
			marker_info.presentID = job.present_id;
			if (job.present_id != 0 && job.latency_marker_function != nullptr) {
				marker_info.marker = VK_LATENCY_MARKER_PRESENT_START_NV;
				job.latency_marker_function(job.latency_device, job.swapchain, &marker_info);
			}
			VkResult result;
			const uint64_t present_begin = OS::get_singleton()->get_ticks_usec();
			{
				MutexLock queue_lock(*job.queue_mutex);
				result = job.present_function(job.queue, &present_info);
			}
			if (job.present_id != 0 && job.latency_marker_function != nullptr) {
				marker_info.marker = VK_LATENCY_MARKER_PRESENT_END_NV;
				job.latency_marker_function(job.latency_device, job.swapchain, &marker_info);
			}
			const uint64_t now = OS::get_singleton()->get_ticks_usec();
			if (result == VK_ERROR_OUT_OF_DATE_KHR) {
				presenter->out_of_date = true;
			} else if (result != VK_SUCCESS && result != VK_SUBOPTIMAL_KHR) {
				ERR_PRINT_ONCE(vformat("Frame generation: presenting the real frame failed (VkResult %d).", (int)result));
			}
			presenter_note_present(presenter, true, now);
			{
				MutexLock lock(presenter->stats_mutex);
				presenter->latency_sum_usec += double(now - job.frame_start_usec);
				presenter->latency_count++;
			}
			if (presenter->log_file.is_valid()) {
				presenter->log_file->store_line(vformat("fg %d %d %d %d %d %d", (int64_t)job.frame_start_usec, (int64_t)done, (int64_t)now, (int64_t)present_begin, (int64_t)(watched_done != 0 ? watched_done : watch_get_time(presenter, job.seq, done)), (int64_t)generated_present_begin));
			}
		} else {
			// Baseline: no frame generation, the frame is presented as soon as the GPU has it.
			{
				MutexLock lock(presenter->stats_mutex);
				presenter->latency_sum_usec += double(done - job.frame_start_usec);
				presenter->latency_count++;
			}
			if (presenter->log_file.is_valid()) {
				presenter->log_file->store_line(vformat("plain %d %d %d", (int64_t)job.frame_start_usec, (int64_t)done, (int64_t)done));
			}
		}

		{
			MutexLock lock(presenter->mutex);
			presenter->busy--;
			if (presenter->busy == 0) {
				presenter->became_idle.notify_all();
			}
		}
	}
}

void watch_thread_main(void *p_userdata) {
	FramePresenter *presenter = static_cast<FramePresenter *>(p_userdata);
	for (;;) {
		FramePresenter::Watch watch;
		{
			MutexLock lock(presenter->watch_mutex);
			while (presenter->watch_queue.is_empty() && !presenter->quit) {
				presenter->watch_available.wait(lock);
			}
			if (presenter->watch_queue.is_empty()) {
				return;
			}
			watch = presenter->watch_queue[0];
			presenter->watch_queue.remove_at(0);
		}
		vkWaitForFences(presenter->device, 1, &watch.fence, VK_TRUE, 200000000);
		watch.time = OS::get_singleton()->get_ticks_usec();
		MutexLock lock(presenter->watch_mutex);
		presenter->watch_finished.push_back(watch);
		presenter->watch_result.notify_all();
	}
}

// When the observer saw the job's fence signalled; the presenter thread's own `done` when there is no observer.
uint64_t watch_get_time(FramePresenter *p_presenter, uint64_t p_seq, uint64_t p_fallback) {
	if (p_seq == 0) {
		return p_fallback;
	}
	MutexLock lock(p_presenter->watch_mutex);
	for (;;) {
		for (uint32_t i = 0; i < p_presenter->watch_finished.size(); i++) {
			if (p_presenter->watch_finished[i].seq == p_seq) {
				const uint64_t t = p_presenter->watch_finished[i].time;
				p_presenter->watch_finished.remove_at(i);
				return t;
			}
		}
		p_presenter->watch_result.wait(lock);
	}
}

void presenter_push_job(FramePresenter *p_presenter, PresenterJob p_job) {
	if ((p_presenter->log_file.is_valid() || pacing_mode() != PACING_BASE) && p_job.present) {
		if (!p_presenter->watch_started) {
			p_presenter->watch_started = true;
			p_presenter->watch_thread.start(watch_thread_main, p_presenter);
		}
		p_job.seq = p_presenter->next_seq++;
		MutexLock watch_lock(p_presenter->watch_mutex);
		p_presenter->watch_queue.push_back({ p_job.fence, p_job.seq, 0 });
		p_presenter->watch_available.notify_one();
	}
	MutexLock lock(p_presenter->mutex);
	p_presenter->jobs.push_back(p_job);
	p_presenter->busy++;
	p_presenter->job_available.notify_one();
}

void presenter_free_image_semaphores(FramePresenter *p_presenter) {
	for (VkSemaphore semaphore : p_presenter->image_semaphores) {
		vkDestroySemaphore(p_presenter->device, semaphore, nullptr);
	}
	p_presenter->image_semaphores.clear();
	p_presenter->semaphores_swapchain = VK_NULL_HANDLE;
}

} // namespace

FramePresenter *presenter_create(VkDevice p_device, uint32_t p_queue_family) {
	FramePresenter *presenter = memnew(FramePresenter);
	presenter->device = p_device;

	VkCommandPoolCreateInfo pool_info = {};
	pool_info.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO;
	pool_info.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
	pool_info.queueFamilyIndex = p_queue_family;
	if (vkCreateCommandPool(p_device, &pool_info, nullptr, &presenter->pool) != VK_SUCCESS) {
		memdelete(presenter);
		ERR_FAIL_V_MSG(nullptr, "Frame generation: could not create a command pool.");
	}

	for (uint32_t i = 0; i < FramePresenter::SLOT_COUNT; i++) {
		FramePresenter::Slot &slot = presenter->slots[i];
		VkCommandBufferAllocateInfo allocate_info = {};
		allocate_info.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
		allocate_info.commandPool = presenter->pool;
		allocate_info.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
		allocate_info.commandBufferCount = 1;
		vkAllocateCommandBuffers(p_device, &allocate_info, &slot.command_buffer);
		VkSemaphoreCreateInfo semaphore_info = {};
		semaphore_info.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO;
		vkCreateSemaphore(p_device, &semaphore_info, nullptr, &slot.acquire_semaphore);
		VkFenceCreateInfo fence_info = {};
		fence_info.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO;
		vkCreateFence(p_device, &fence_info, nullptr, &slot.fence);
	}

	const String log_path = OS::get_singleton()->get_environment("GODOT_DLSS_FG_LOG");
	if (!log_path.is_empty()) {
		presenter->log_file = FileAccess::open(log_path, FileAccess::WRITE);
	}

	presenter->thread.start(presenter_thread_main, presenter);
	presenter->thread_started = true;
	stats_presenter = presenter;
	return presenter;
}

void presenter_flush(FramePresenter *p_presenter) {
	if (!p_presenter) {
		return;
	}
	MutexLock lock(p_presenter->mutex);
	while (p_presenter->busy > 0) {
		p_presenter->became_idle.wait(lock);
	}
}

void presenter_reset(FramePresenter *p_presenter) {
	if (!p_presenter) {
		return;
	}
	presenter_flush(p_presenter);
	vkDeviceWaitIdle(p_presenter->device);
	presenter_free_image_semaphores(p_presenter);
	p_presenter->interval_usec = 0.0;
	p_presenter->last_done_usec = 0;
	p_presenter->last_generated_target_usec = 0;
}

void presenter_destroy(FramePresenter *p_presenter) {
	if (!p_presenter) {
		return;
	}
	presenter_flush(p_presenter);
	{
		MutexLock lock(p_presenter->mutex);
		p_presenter->quit = true;
		p_presenter->job_available.notify_all();
	}
	if (p_presenter->thread_started) {
		p_presenter->thread.wait_to_finish();
	}
	if (p_presenter->watch_started) {
		{
			MutexLock lock(p_presenter->watch_mutex);
			p_presenter->watch_available.notify_all();
		}
		p_presenter->watch_thread.wait_to_finish();
	}
	vkDeviceWaitIdle(p_presenter->device);
	presenter_free_image_semaphores(p_presenter);
	for (uint32_t i = 0; i < FramePresenter::SLOT_COUNT; i++) {
		vkDestroySemaphore(p_presenter->device, p_presenter->slots[i].acquire_semaphore, nullptr);
		vkDestroyFence(p_presenter->device, p_presenter->slots[i].fence, nullptr);
	}
	vkDestroyCommandPool(p_presenter->device, p_presenter->pool, nullptr);
	if (stats_presenter == p_presenter) {
		stats_presenter = nullptr;
	}
	memdelete(p_presenter);
}

bool presenter_take_out_of_date(FramePresenter *p_presenter) {
	return p_presenter && p_presenter->out_of_date.exchange(false);
}

bool presenter_present_with_generated_frame(FramePresenter *p_presenter, const PresentRequest &p_request) {
	ERR_FAIL_NULL_V(p_presenter, false);
	FramePresenter &pr = *p_presenter;

	if (pr.semaphores_swapchain != p_request.swapchain || pr.image_semaphores.size() != p_request.swapchain_image_count) {
		presenter_reset(p_presenter);
		for (uint32_t i = 0; i < p_request.swapchain_image_count; i++) {
			VkSemaphoreCreateInfo semaphore_info = {};
			semaphore_info.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO;
			VkSemaphore semaphore = VK_NULL_HANDLE;
			vkCreateSemaphore(pr.device, &semaphore_info, nullptr, &semaphore);
			pr.image_semaphores.push_back(semaphore);
		}
		pr.semaphores_swapchain = p_request.swapchain;
	}

	FramePresenter::Slot &slot = pr.slots[pr.next_slot];
	pr.next_slot = (pr.next_slot + 1) % FramePresenter::SLOT_COUNT;
	if (slot.used) {
		vkWaitForFences(pr.device, 1, &slot.fence, VK_TRUE, UINT64_MAX);
		vkResetFences(pr.device, 1, &slot.fence);
		slot.used = false;
	}

	uint32_t generated_index = 0;
	VkResult acquired = p_request.acquire_function(pr.device, p_request.swapchain, UINT64_MAX, slot.acquire_semaphore, VK_NULL_HANDLE, &generated_index);
	if (acquired == VK_ERROR_OUT_OF_DATE_KHR) {
		return false;
	}
	if (acquired == VK_NOT_READY || acquired == VK_TIMEOUT) {
		// No image to spare this frame (a compositor that holds them): the real frame goes out alone.
		return false;
	}
	if (acquired != VK_SUCCESS && acquired != VK_SUBOPTIMAL_KHR) {
		ERR_PRINT_ONCE(vformat("Frame generation: could not acquire an image for the generated frame (VkResult %d).", (int)acquired));
		return false;
	}
	ERR_FAIL_COND_V(generated_index >= p_request.swapchain_image_count, false);
	VkImage target = p_request.swapchain_images[generated_index];

	vkResetCommandBuffer(slot.command_buffer, 0);
	VkCommandBufferBeginInfo begin_info = {};
	begin_info.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
	begin_info.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
	vkBeginCommandBuffer(slot.command_buffer, &begin_info);

	VkImageSubresourceRange range = {};
	range.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
	range.levelCount = 1;
	range.layerCount = 1;

	// The generated frame was written by the frame's compute work; the target comes from the presentation engine.
	VkImageMemoryBarrier to_target = {};
	to_target.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
	to_target.srcAccessMask = 0;
	to_target.dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
	to_target.oldLayout = VK_IMAGE_LAYOUT_UNDEFINED;
	to_target.newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
	to_target.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
	to_target.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
	to_target.image = target;
	to_target.subresourceRange = range;
	VkMemoryBarrier source_ready = {};
	source_ready.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER;
	source_ready.srcAccessMask = VK_ACCESS_MEMORY_WRITE_BIT;
	source_ready.dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
	vkCmdPipelineBarrier(slot.command_buffer, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 1, &source_ready, 0, nullptr, 1, &to_target);

	VkImageBlit blit = {};
	blit.srcSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 };
	blit.srcOffsets[1] = { int32_t(p_request.generated_extent.width), int32_t(p_request.generated_extent.height), 1 };
	blit.dstSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 };
	blit.dstOffsets[1] = { int32_t(p_request.swapchain_extent.width), int32_t(p_request.swapchain_extent.height), 1 };
	const bool same_size = p_request.generated_extent.width == p_request.swapchain_extent.width && p_request.generated_extent.height == p_request.swapchain_extent.height;
	vkCmdBlitImage(slot.command_buffer, p_request.generated_image, VK_IMAGE_LAYOUT_GENERAL, target, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &blit, same_size ? VK_FILTER_NEAREST : VK_FILTER_LINEAR);

	VkImageMemoryBarrier to_present = to_target;
	to_present.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
	to_present.dstAccessMask = 0;
	to_present.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
	to_present.newLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
	// The generated texture is written again by the next frame: its reads here finish first.
	VkMemoryBarrier source_free = {};
	source_free.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER;
	source_free.srcAccessMask = 0;
	source_free.dstAccessMask = VK_ACCESS_MEMORY_WRITE_BIT | VK_ACCESS_MEMORY_READ_BIT;
	vkCmdPipelineBarrier(slot.command_buffer, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, 0, 1, &source_free, 0, nullptr, 1, &to_present);
	vkEndCommandBuffer(slot.command_buffer);

	VkSemaphore present_semaphore = pr.image_semaphores[generated_index];
	VkPipelineStageFlags wait_stage = VK_PIPELINE_STAGE_TRANSFER_BIT;
	VkSubmitInfo submit_info = {};
	submit_info.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
	submit_info.waitSemaphoreCount = 1;
	submit_info.pWaitSemaphores = &slot.acquire_semaphore;
	submit_info.pWaitDstStageMask = &wait_stage;
	submit_info.commandBufferCount = 1;
	submit_info.pCommandBuffers = &slot.command_buffer;
	submit_info.signalSemaphoreCount = 1;
	submit_info.pSignalSemaphores = &present_semaphore;

	VkPresentInfoKHR present_info = {};
	present_info.sType = VK_STRUCTURE_TYPE_PRESENT_INFO_KHR;
	present_info.waitSemaphoreCount = 1;
	present_info.pWaitSemaphores = &present_semaphore;
	present_info.swapchainCount = 1;
	present_info.pSwapchains = &p_request.swapchain;
	present_info.pImageIndices = &generated_index;

	// GODOT_FSR3_FG_PACING=hold: the presenter thread presents the generated frame too, at its time.
	const bool deferred = pacing_mode() == PACING_HOLD;
	VkResult result;
	uint64_t generated_present_usec = 0;
	{
		MutexLock queue_lock(*p_request.queue_mutex);
		result = vkQueueSubmit(p_request.queue, 1, &submit_info, slot.fence);
		if (result == VK_SUCCESS && !deferred) {
			generated_present_usec = OS::get_singleton()->get_ticks_usec();
			result = p_request.present_function(p_request.queue, &present_info);
		}
	}
	slot.used = true;
	if (result != VK_SUCCESS && result != VK_SUBOPTIMAL_KHR) {
		// The real frame is still presented, by the caller, as usual.
		if (result != VK_ERROR_OUT_OF_DATE_KHR) {
			ERR_PRINT_ONCE(vformat("Frame generation: presenting the generated frame failed (VkResult %d).", (int)result));
		}
		return false;
	}
	if (!deferred) {
		presenter_note_present(p_presenter, false, OS::get_singleton()->get_ticks_usec());
	}

	PresenterJob job;
	job.gen_deferred = deferred;
	job.gen_image_index = generated_index;
	job.gen_semaphore = present_semaphore;
	job.gen_present_usec = generated_present_usec;
	job.present_function = p_request.present_function;
	job.queue = p_request.queue;
	job.queue_mutex = p_request.queue_mutex;
	job.swapchain = p_request.swapchain;
	job.image_index = p_request.real_image_index;
	job.wait_count = MIN(p_request.real_wait_semaphore_count, 4u);
	for (uint32_t i = 0; i < job.wait_count; i++) {
		job.wait_semaphores[i] = p_request.real_wait_semaphores[i];
	}
	job.fence = slot.fence;
	job.frame_start_usec = p_request.frame_start_usec;
	job.present_id = p_request.present_id;
	job.latency_device = p_request.latency_device;
	job.latency_marker_function = p_request.latency_marker_function;
	job.present = true;
	presenter_push_job(p_presenter, job);
	return true;
}

void presenter_note_plain_frame(FramePresenter *p_presenter, VkQueue p_queue, BinaryMutex *p_queue_mutex, uint64_t p_frame_start_usec) {
	if (!p_presenter || p_presenter->log_file.is_null()) {
		return;
	}
	FramePresenter::Slot &slot = p_presenter->slots[p_presenter->next_slot];
	p_presenter->next_slot = (p_presenter->next_slot + 1) % FramePresenter::SLOT_COUNT;
	if (slot.used) {
		vkWaitForFences(p_presenter->device, 1, &slot.fence, VK_TRUE, UINT64_MAX);
		vkResetFences(p_presenter->device, 1, &slot.fence);
		slot.used = false;
	}
	VkSubmitInfo submit_info = {};
	submit_info.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
	{
		MutexLock queue_lock(*p_queue_mutex);
		vkQueueSubmit(p_queue, 1, &submit_info, slot.fence);
	}
	slot.used = true;
	PresenterJob job;
	job.fence = slot.fence;
	job.frame_start_usec = p_frame_start_usec;
	job.present = false;
	presenter_push_job(p_presenter, job);
}

FrameGenerationStats get_frame_generation_stats() {
	FrameGenerationStats stats;
	FramePresenter *presenter = stats_presenter;
	if (!presenter) {
		return stats;
	}
	const uint64_t now = OS::get_singleton()->get_ticks_usec();
	MutexLock lock(presenter->stats_mutex);
	uint32_t presented = 0;
	for (uint64_t t : presenter->present_times) {
		if (now - t <= 1000000) {
			presented++;
		}
	}
	uint32_t real = 0;
	for (uint64_t t : presenter->real_present_times) {
		if (now - t <= 1000000) {
			real++;
		}
	}
	// present_times holds every presented frame: the generated ones and the real ones.
	stats.presented_fps = float(presented);
	stats.real_fps = float(real);
	if (presenter->latency_count > 0) {
		stats.real_frame_latency_ms = float(presenter->latency_sum_usec / presenter->latency_count / 1000.0);
		presenter->latency_sum_usec = 0.0;
		presenter->latency_count = 0;
	}
	return stats;
}

} // namespace FramePresenterVulkan
