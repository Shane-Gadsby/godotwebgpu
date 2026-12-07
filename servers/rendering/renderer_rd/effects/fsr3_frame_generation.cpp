/**************************************************************************/
/*  fsr3_frame_generation.cpp                                             */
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

#include "fsr3_frame_generation.h"

#include "core/config/engine.h"
#include "core/io/image.h"
#include "core/object/callable_mp.h"
#include "core/os/os.h"
#include "core/templates/hash_map.h"
#include "core/templates/hash_set.h"
#include "servers/rendering/renderer_rd/effects/copy_effects.h"
#include "servers/rendering/renderer_rd/effects/fsr3/fsr3.h"
#include "servers/rendering/renderer_rd/storage_rd/texture_storage.h"
#include "servers/rendering/rendering_device.h"

#ifdef VULKAN_ENABLED
#include "drivers/vulkan/frame_presenter_stats.h"
#endif

namespace RendererRD {

namespace FSR3FrameGeneration {

namespace {

struct State {
	Size2i size;
	RD::DataFormat format = RD::DATA_FORMAT_MAX;
	RID hudless; // The 3D image before the 2D: what is interpolated. The 2D comes from the real frame.
	RID interp;
	RID previous; // The real frame before, for GODOT_FSR3_FG_TEST=repeat.
	FSR3FrameInterpolationContext *context = nullptr;
	bool has_inputs = false;
	bool hudless_captured = false;
	SceneInputs inputs;
	uint64_t last_frame = 0;
	bool warned = false;
	DisplayServerEnums::WindowID window = DisplayServerEnums::INVALID_WINDOW_ID;
};

FSR3FrameInterpolationEffect *effect = nullptr;
HashMap<RID, State> states;
HashSet<RID> requested; // Render targets whose viewport asks for frame generation.

// GODOT_FSR3_FG_DUMP=<dir> writes every real frame and every generated frame as a PNG (real_NNNNN, gen_NNNNN: the
// generated frame NNNNN is shown just before the real frame NNNNN), for judging the interpolation frame by frame.
void dump_frame(const Vector<uint8_t> &p_data, Size2i p_size, const String &p_path) {
	Ref<Image> image = Image::create_from_data(p_size.x, p_size.y, false, Image::FORMAT_RGBA8, p_data);
	image->save_png(p_path);
}

void dump_texture(RID p_texture, Size2i p_size, const String &p_path) {
	RD::get_singleton()->texture_get_data_async(p_texture, 0, callable_mp_static(&dump_frame).bind(p_size, p_path));
}

RID make_texture(const State &p_state) {
	RD::TextureFormat tf;
	tf.format = p_state.format;
	tf.width = p_state.size.x;
	tf.height = p_state.size.y;
	tf.usage_bits = RD::TEXTURE_USAGE_SAMPLING_BIT | RD::TEXTURE_USAGE_STORAGE_BIT | RD::TEXTURE_USAGE_CAN_COPY_FROM_BIT | RD::TEXTURE_USAGE_CAN_COPY_TO_BIT;
	return RD::get_singleton()->texture_create(tf, RD::TextureView());
}

void free_state_resources(State &p_state) {
	RD *rd = RD::get_singleton();
	if (rd) {
		for (RID *rid : { &p_state.hudless, &p_state.interp, &p_state.previous }) {
			if (rid->is_valid()) {
				rd->free_rid(*rid);
				*rid = RID();
			}
		}
	}
	if (p_state.context) {
		FSR3FrameInterpolationEffect::destroy_context(p_state.context);
		p_state.context = nullptr;
	}
}

State *ensure_state(RID p_render_target, RID p_rt_texture) {
	RD *rd = RD::get_singleton();
	const RD::TextureFormat rt_format = rd->texture_get_format(p_rt_texture);
	const Size2i size(rt_format.width, rt_format.height);

	State *state = states.getptr(p_render_target);
	if (state && (state->size != size || state->format != rt_format.format)) {
		free_state_resources(*state);
		states.erase(p_render_target);
		state = nullptr;
	}
	if (!state) {
		State fresh;
		fresh.size = size;
		fresh.format = rt_format.format;
		state = &states.insert(p_render_target, fresh)->value;
		state->hudless = make_texture(*state);
		state->interp = make_texture(*state);
	}
	return state;
}

// GODOT_FSR3_FG_TEST=repeat shows the real frame before in place of the interpolated one: what frame generation without
// interpolation would look like, the control that proves a quality measure can tell them apart.
bool repeat_previous_frame() {
	static const bool repeat = OS::get_singleton()->get_environment("GODOT_FSR3_FG_TEST") == "repeat";
	return repeat;
}

} // namespace

bool is_supported() {
#if defined(VULKAN_ENABLED) && !defined(WEB_ENABLED)
	// The presenting is the Vulkan driver's; the passes need what the FSR 3 upscaler's need.
	RD *rd = RD::get_singleton();
	return rd != nullptr && rd->has_feature(RD::SUPPORTS_IMAGE_ATOMIC_32_BIT) && OS::get_singleton()->get_current_rendering_method() == "forward_plus" && OS::get_singleton()->get_current_rendering_driver_name() == "vulkan";
#else
	return false;
#endif
}

bool get_statistics(float &r_presented_fps, float &r_real_fps, float &r_latency_ms) {
#ifdef VULKAN_ENABLED
	const FramePresenterVulkan::FrameGenerationStats stats = FramePresenterVulkan::get_frame_generation_stats();
	r_presented_fps = stats.presented_fps;
	r_real_fps = stats.real_fps;
	r_latency_ms = stats.real_frame_latency_ms;
	return stats.presented_fps > 0.0f;
#else
	r_presented_fps = 0.0f;
	r_real_fps = 0.0f;
	r_latency_ms = 0.0f;
	return false;
#endif
}

void set_requested(RID p_render_target, DisplayServerEnums::WindowID p_window, bool p_requested) {
	if (p_requested) {
		requested.insert(p_render_target);
	} else if (requested.has(p_render_target)) {
		requested.erase(p_render_target);
		release(p_render_target, p_window);
	}
}

bool is_requested(RID p_render_target) {
	return requested.has(p_render_target);
}

void set_scene_inputs(RID p_render_target, const SceneInputs &p_inputs) {
	if (!RD::get_singleton() || !requested.has(p_render_target)) {
		return;
	}
	const RID rt_texture = RendererRD::TextureStorage::get_singleton()->render_target_get_rd_texture(p_render_target);
	if (rt_texture.is_null()) {
		return;
	}
	State *state = ensure_state(p_render_target, rt_texture);
	state->inputs = p_inputs;
	state->has_inputs = true;
	state->hudless_captured = false;
}

void capture_hudless(RID p_render_target) {
	State *state = states.getptr(p_render_target);
	if (!state || !state->has_inputs) {
		return;
	}
	const RID rt_texture = RendererRD::TextureStorage::get_singleton()->render_target_get_rd_texture(p_render_target);
	RD *rd = RD::get_singleton();
	const Vector3 size(state->size.x, state->size.y, 1);
	if (rd->texture_copy(rt_texture, state->hudless, Vector3(), Vector3(), size, 0, 0, 0, 0) == OK) {
		state->hudless_captured = true;
	}
}

bool finish_viewport(RID p_render_target, DisplayServerEnums::WindowID p_window, uint64_t p_frame_start_usec) {
	State *state = states.getptr(p_render_target);
	if (!state || !state->has_inputs || p_window == DisplayServerEnums::INVALID_WINDOW_ID) {
		return false;
	}
	state->has_inputs = false;
	RD *rd = RD::get_singleton();

	// The window shows the render target as it is: a stretched or letterboxed viewport would need the generated frame
	// scaled the same way, which is not done.
	if (rd->screen_get_width(p_window) != state->size.x || rd->screen_get_height(p_window) != state->size.y) {
		if (!state->warned) {
			state->warned = true;
			WARN_PRINT("FSR 3 frame generation needs the viewport to be as large as its window (a stretch mode that scales it, or a window resized this frame, turns it off for now).");
		}
		return false;
	}
	if (state->format != RD::DATA_FORMAT_R8G8B8A8_UNORM) {
		if (!state->warned) {
			state->warned = true;
			WARN_PRINT("FSR 3 frame generation supports 8 bit SDR viewports only (HDR 2D is on?). It is off.");
		}
		return false;
	}

	const SceneInputs &in = state->inputs;
	const uint64_t frame = Engine::get_singleton()->get_frames_drawn();
	const RID rt_texture = RendererRD::TextureStorage::get_singleton()->render_target_get_rd_texture(p_render_target);
	if (!state->hudless_captured) {
		// Nothing drew 3D after the inputs were set: the whole image is interpolated, 2D included.
		rd->texture_copy(rt_texture, state->hudless, Vector3(), Vector3(), Vector3(state->size.x, state->size.y, 1), 0, 0, 0, 0);
	}

	bool reset = in.reset;
	if (state->context) {
		const Size2i max_render_size = FSR3FrameInterpolationEffect::get_max_render_size(state->context);
		if (in.render_size.x > max_render_size.x || in.render_size.y > max_render_size.y) {
			FSR3FrameInterpolationEffect::destroy_context(state->context);
			state->context = nullptr;
		}
	}
	if (repeat_previous_frame()) {
		if (state->previous.is_null()) {
			state->previous = make_texture(*state);
			reset = true;
		}
		// A compute copy, so the image is left as the presenter reads it (as a storage image), like the interpolation's.
		CopyEffects::get_singleton()->copy_to_rect(state->previous, state->interp, Rect2i(Point2i(), state->size), false, false, false, true);
		rd->texture_copy(rt_texture, state->previous, Vector3(), Vector3(), Vector3(state->size.x, state->size.y, 1), 0, 0, 0, 0);
	} else {
		if (!state->context) {
			if (effect == nullptr) {
				effect = memnew(FSR3FrameInterpolationEffect);
			}
			state->context = effect->create_context(in.render_size, state->size, int(state->format));
			if (!state->context) {
				if (!state->warned) {
					state->warned = true;
					WARN_PRINT("FSR 3 frame generation could not be set up and is off.");
				}
				return false;
			}
			reset = true;
		}
		if (state->last_frame + 1 < frame) {
			// The viewport was not drawn for a while: the previous frame has nothing to do with this one.
			reset = true;
		}

		FSR3FrameInterpolationEffect::Parameters p;
		p.context = state->context;
		p.render_size = in.render_size;
		p.depth = in.depth;
		p.velocity = in.motion_vectors;
		p.jitter = in.jitter;
		p.z_near = in.z_near;
		p.z_far = in.z_far;
		p.fovy = in.fovy;
		p.delta_time = in.delta_time;
		p.present = rt_texture;
		p.hudless = state->hudless;
		p.output = state->interp;
		p.reset = reset;
		// GODOT_UPSCALER_TIMING=1 brackets it with timestamps, as the upscalers are (RenderingDevice.get_captured_timestamp_*()).
		static const bool timing = OS::get_singleton()->get_environment("GODOT_UPSCALER_TIMING") == "1";
		rd->draw_command_begin_label("FSR3 Frame Interpolation");
		if (timing) {
			rd->capture_timestamp("Frame generation begin");
		}
		const uint64_t cpu_begin = timing ? OS::get_singleton()->get_ticks_usec() : 0;
		const bool interpolated = effect->interpolate(p);
		if (timing) {
			// And prints the call's CPU time, the median of every 300 frames.
			static LocalVector<uint64_t> cpu_usec;
			cpu_usec.push_back(OS::get_singleton()->get_ticks_usec() - cpu_begin);
			if (cpu_usec.size() == 300) {
				cpu_usec.sort();
				print_line(vformat("FSR3 FG CPU interpolate median %.3f ms p10 %.3f p90 %.3f", cpu_usec[150] / 1000.0, cpu_usec[30] / 1000.0, cpu_usec[270] / 1000.0));
				cpu_usec.clear();
			}
			rd->capture_timestamp("Frame generation end");
		}
		rd->draw_command_end_label();
		if (!interpolated) {
			if (!state->warned) {
				state->warned = true;
				WARN_PRINT("FSR 3 frame generation failed and is off.");
			}
			return false;
		}
	}
	state->last_frame = frame;

	static const String dump_dir = OS::get_singleton()->get_environment("GODOT_FSR3_FG_DUMP");
	if (!dump_dir.is_empty()) {
		static uint32_t dump_index = 0;
		// GODOT_FSR3_FG_DUMP_RANGE=a-b[,c-d] limits it to those frame numbers (PNG encoding is slow in a dev build).
		static const Vector<String> ranges = OS::get_singleton()->get_environment("GODOT_FSR3_FG_DUMP_RANGE").split(",", false);
		bool in_range = ranges.is_empty();
		for (const String &range : ranges) {
			const Vector<String> bounds = range.split("-");
			if (bounds.size() == 2 && int(dump_index) >= bounds[0].to_int() && int(dump_index) < bounds[1].to_int()) {
				in_range = true;
			}
		}
		if (in_range) {
			dump_texture(rt_texture, state->size, vformat("%s/real_%05d.png", dump_dir, dump_index));
			dump_texture(state->interp, state->size, vformat("%s/gen_%05d.png", dump_dir, dump_index));
		}
		dump_index++;
	}
	state->window = p_window;
	rd->screen_set_frame_generation_enabled(p_window, true);
	// No context: the generated frame is written by this frame's own commands.
	rd->screen_set_generated_frame(p_window, state->interp, nullptr, p_frame_start_usec);
	return true;
}

void release(RID p_render_target, DisplayServerEnums::WindowID p_window) {
	State *state = states.getptr(p_render_target);
	if (!state) {
		return;
	}
	if (RD::get_singleton() && state->window != DisplayServerEnums::INVALID_WINDOW_ID) {
		RD::get_singleton()->screen_set_frame_generation_enabled(state->window, false);
	}
	free_state_resources(*state);
	states.erase(p_render_target);
}

void release_all() {
	for (KeyValue<RID, State> &E : states) {
		free_state_resources(E.value);
	}
	states.clear();
	requested.clear();
	if (effect) {
		memdelete(effect);
		effect = nullptr;
	}
}

} // namespace FSR3FrameGeneration

} // namespace RendererRD
