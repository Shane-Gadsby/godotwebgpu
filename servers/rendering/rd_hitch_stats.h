/**************************************************************************/
/*  rd_hitch_stats.h                                                      */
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

#include "core/os/os.h"
#include "core/os/thread.h"

// Main thread time spent in the rendering device calls that can stall a frame, summed per frame and printed by
// Main::iteration() when GODOT_HITCH_LOG is set (see webgpu_notes/TASKS.md section 2.74). Counts only the calling
// thread when it is the main thread, so work done by loader threads is not charged to the frame.
class RDHitchStats {
public:
	enum Slot {
		SLOT_RENDER_PIPELINE,
		SLOT_COMPUTE_PIPELINE,
		SLOT_FLUSH_AND_STALL,
		SLOT_TRANSFER_WAIT,
		SLOT_END_FRAME,
		SLOT_EXECUTE_FRAME,
		SLOT_BEGIN_FRAME,
		SLOT_UNIFORM_SET,
		SLOT_TEXTURE_CREATE,
		SLOT_TEXTURE_UPDATE,
		SLOT_BUFFER_UPDATE,
		SLOT_SHADER,
		SLOT_FREE_PENDING,
		SLOT_SUBMIT_TRANSFER,
		SLOT_DRAW_GRAPH_END,
		SLOT_CHAINED_EXEC,
		SLOT_VK_SUBMIT,
		SLOT_VK_PRESENT,
		SLOT_RS_SCENE_UPDATE,
		SLOT_RS_VIEWPORTS,
		SLOT_RS_BEGIN_FRAME,
		SLOT_RS_END_FRAME,
		SLOT_MAX
	};

	static inline uint64_t usec[SLOT_MAX] = {};
	static inline uint32_t count[SLOT_MAX] = {};

	static const char *name(int p_slot) {
		static const char *names[SLOT_MAX] = { "render_pipeline", "compute_pipeline", "flush_and_stall", "transfer_wait", "end_frame", "execute_frame", "begin_frame", "uniform_set", "texture_create", "texture_update", "buffer_update", "shader", "free_pending", "submit_transfer", "draw_graph_end", "chained_exec", "vk_submit", "vk_present", "rs_scene_update", "rs_viewports", "rs_begin_frame", "rs_end_frame" };
		return names[p_slot];
	}

	static void reset() {
		for (int i = 0; i < SLOT_MAX; i++) {
			usec[i] = 0;
			count[i] = 0;
		}
	}

	struct Scope {
		Slot slot;
		uint64_t begin;
		bool active;
		explicit Scope(Slot p_slot) :
				slot(p_slot), active(Thread::is_main_thread()) {
			begin = active ? OS::get_singleton()->get_ticks_usec() : 0;
		}
		~Scope() {
			if (active) {
				usec[slot] += OS::get_singleton()->get_ticks_usec() - begin;
				count[slot]++;
			}
		}
	};
};

#define RD_HITCH_CONCAT_INNER(m_a, m_b) m_a##m_b
#define RD_HITCH_CONCAT(m_a, m_b) RD_HITCH_CONCAT_INNER(m_a, m_b)
#define RD_HITCH_SCOPE(m_slot) RDHitchStats::Scope RD_HITCH_CONCAT(_rd_hitch_scope_, __LINE__)(RDHitchStats::m_slot)
