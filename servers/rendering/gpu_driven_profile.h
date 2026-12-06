/**************************************************************************/
/*  gpu_driven_profile.h                                                  */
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
#include "core/string/print_string.h"

// A tiny CPU stage profiler for the scene renderer (TASKS.md 2.76). Off unless GODOT_GPU_DRIVEN_PROFILE is set in the
// environment; then every stage wrapped in a GPU_DRIVEN_STAGE() scope adds its microseconds, and every 120 frames
// the averages per frame are printed. Costs one cached bool test per scope otherwise.
class GpuDrivenProfile {
public:
	enum Stage {
		STAGE_SCENE_CULL, // RendererSceneCull: the instance, light and shadow caster cull (threaded, waited for).
		STAGE_RENDER_SCENE, // The whole of the scene renderer's render_scene().
		STAGE_FILL_LISTS, // Opaque, motion and alpha lists: fill, sort and instance data.
		STAGE_SHADOW_LISTS, // The same for every shadow pass (fill, sort, instance data).
		STAGE_SHADOW_RECORD, // Recording the shadow passes' draw lists.
		STAGE_DEPTH_RECORD, // Recording the depth pre-pass.
		STAGE_COLOR_RECORD, // Recording the opaque colour pass.
		STAGE_GPU_DRIVEN_CULL, // Preparing and recording the GPU-driven cull dispatches (camera and shadows).
		STAGE_MAX,
	};

private:
	static inline uint64_t totals[STAGE_MAX] = {};
	static inline uint32_t frames = 0;
	static inline int enabled_state = -1;

public:
	static bool is_enabled() {
		if (enabled_state < 0) {
			enabled_state = OS::get_singleton()->has_environment("GODOT_GPU_DRIVEN_PROFILE") ? 1 : 0;
		}
		return enabled_state == 1;
	}

	static void add(Stage p_stage, uint64_t p_usec) { totals[p_stage] += p_usec; }
	static uint64_t now() { return is_enabled() ? OS::get_singleton()->get_ticks_usec() : 0; }
	static void add_since(Stage p_stage, uint64_t p_begin) {
		if (p_begin) {
			add(p_stage, OS::get_singleton()->get_ticks_usec() - p_begin);
		}
	}

	static void frame_end() {
		if (!is_enabled()) {
			return;
		}
		frames++;
		if (frames % 120 == 0) {
			static const char *names[STAGE_MAX] = { "scene_cull", "render_scene", "fill_lists", "shadow_lists", "shadow_record", "depth_record", "color_record", "gpu_driven_cull" };
			String line = "GPU_DRIVEN_PROFILE (ms/frame, last 120 frames):";
			for (int i = 0; i < STAGE_MAX; i++) {
				line += vformat(" %s=%.3f", names[i], double(totals[i]) / 1000.0 / 120.0);
				totals[i] = 0;
			}
			print_line(line);
		}
	}

	struct Scope {
		Stage stage;
		uint64_t begin = 0;
		Scope(Stage p_stage) :
				stage(p_stage) {
			if (is_enabled()) {
				begin = OS::get_singleton()->get_ticks_usec();
			}
		}
		~Scope() {
			if (begin) {
				add(stage, OS::get_singleton()->get_ticks_usec() - begin);
			}
		}
	};
};

#define GPU_DRIVEN_STAGE(m_stage) GpuDrivenProfile::Scope gpu_driven_stage_scope_##m_stage(GpuDrivenProfile::m_stage)
