/**************************************************************************/
/*  dlss_frame_generation.cpp                                             */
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

#ifdef DLSS_ENABLED

#include "dlss_frame_generation.h"

#include "core/config/engine.h"
#include "core/io/image.h"
#include "core/object/callable_mp.h"
#include "core/os/os.h"
#include "core/templates/hash_map.h"
#include "core/templates/hash_set.h"
#include "drivers/vulkan/dlss_vulkan.h"
#include "servers/rendering/renderer_rd/storage_rd/texture_storage.h"
#include "servers/rendering/rendering_device.h"

namespace RendererRD {

namespace DLSSFrameGeneration {

namespace {

struct State {
	Size2i size;
	RD::DataFormat format = RD::DATA_FORMAT_MAX;
	RID color[2]; // The finished frames, alternating: the one before is the interpolation's other end.
	RID hudless;
	RID interp;
	uint32_t ring = 0;
	DLSSVulkan::FGContext *context = nullptr;
	bool has_inputs = false;
	bool hudless_captured = false;
	SceneInputs inputs;
	RID ui_render_target; // This frame's, when the viewport drew its 2D twice.
	bool context_with_ui = false;
	uint64_t last_frame = 0;
	bool warned = false;
	DisplayServerEnums::WindowID window = DisplayServerEnums::INVALID_WINDOW_ID;
};

// GODOT_DLSS_FG_DUMP=<dir> writes every real frame and every generated frame as a PNG (real_NNNNN, gen_NNNNN: the
// generated frame NNNNN is shown just before the real frame NNNNN), for judging the interpolation frame by frame.
void dump_frame(const Vector<uint8_t> &p_data, Size2i p_size, const String &p_path) {
	Ref<Image> image = Image::create_from_data(p_size.x, p_size.y, false, Image::FORMAT_RGBA8, p_data);
	image->save_png(p_path);
}

void dump_texture(RID p_texture, Size2i p_size, const String &p_path) {
	RD::get_singleton()->texture_get_data_async(p_texture, 0, callable_mp_static(&dump_frame).bind(p_size, p_path));
}

HashMap<RID, State> states;
HashSet<RID> requested; // Render targets whose viewport asks for frame generation.

RID make_texture(const State &p_state, bool p_storage_output) {
	RD::TextureFormat tf;
	tf.format = p_state.format;
	tf.width = p_state.size.x;
	tf.height = p_state.size.y;
	tf.usage_bits = RD::TEXTURE_USAGE_SAMPLING_BIT | RD::TEXTURE_USAGE_STORAGE_BIT | RD::TEXTURE_USAGE_CAN_COPY_FROM_BIT | RD::TEXTURE_USAGE_CAN_COPY_TO_BIT;
	(void)p_storage_output;
	return RD::get_singleton()->texture_create(tf, RD::TextureView());
}

void free_state_resources(State &p_state) {
	RD *rd = RD::get_singleton();
	if (rd) {
		for (RID &rid : p_state.color) {
			if (rid.is_valid()) {
				rd->free_rid(rid);
				rid = RID();
			}
		}
		if (p_state.hudless.is_valid()) {
			rd->free_rid(p_state.hudless);
			p_state.hudless = RID();
		}
		if (p_state.interp.is_valid()) {
			rd->free_rid(p_state.interp);
			p_state.interp = RID();
		}
	}
	if (p_state.context) {
		DLSSVulkan::fg_context_free(p_state.context);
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
		state->color[0] = make_texture(*state, false);
		state->color[1] = make_texture(*state, false);
		state->hudless = make_texture(*state, false);
		state->interp = make_texture(*state, true);
	}
	return state;
}

void to_row_major(float *r_out, const Projection &p_projection) {
	for (int i = 0; i < 4; i++) {
		for (int j = 0; j < 4; j++) {
			r_out[i * 4 + j] = float(p_projection.columns[i][j]);
		}
	}
}

} // namespace

bool is_supported() {
	return DLSSVulkan::is_frame_generation_available();
}

bool get_statistics(float &r_presented_fps, float &r_real_fps, float &r_latency_ms) {
	const FramePresenterVulkan::FrameGenerationStats stats = FramePresenterVulkan::get_frame_generation_stats();
	r_presented_fps = stats.presented_fps;
	r_real_fps = stats.real_fps;
	r_latency_ms = stats.real_frame_latency_ms;
	return stats.presented_fps > 0.0f;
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
	if (!is_supported() || !RD::get_singleton() || !requested.has(p_render_target)) {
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

void set_ui_render_target(RID p_render_target, RID p_ui_render_target) {
	State *state = states.getptr(p_render_target);
	if (state) {
		state->ui_render_target = p_ui_render_target;
	}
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
			WARN_PRINT("DLSS Frame Generation needs the viewport to be as large as its window (a stretch mode that scales it, or a window resized this frame, turns it off for now).");
		}
		return false;
	}
	if (state->format != RD::DATA_FORMAT_R8G8B8A8_UNORM) {
		if (!state->warned) {
			state->warned = true;
			WARN_PRINT("DLSS Frame Generation supports 8 bit SDR viewports only (HDR 2D is on?). It is off.");
		}
		return false;
	}

	const SceneInputs &in = state->inputs;
	const uint64_t frame = Engine::get_singleton()->get_frames_drawn();

	RID ui_texture;
	if (state->hudless_captured && state->ui_render_target.is_valid()) {
		ui_texture = RendererRD::TextureStorage::get_singleton()->render_target_get_rd_texture(state->ui_render_target);
	}
	const bool with_ui = ui_texture.is_valid();
	state->ui_render_target = RID();
	if (state->context && state->context_with_ui != with_ui && !DLSSVulkan::fg_context_has_failed(state->context)) {
		// What the feature is created with (user interface recomposition) cannot change over its life.
		DLSSVulkan::fg_context_free(state->context);
		state->context = nullptr;
	}
	if (state->context && (DLSSVulkan::fg_context_get_render_size(state->context) != in.render_size || DLSSVulkan::fg_context_has_failed(state->context))) {
		if (DLSSVulkan::fg_context_has_failed(state->context)) {
			if (!state->warned) {
				state->warned = true;
				WARN_PRINT("DLSS Frame Generation failed and is off.");
			}
			return false;
		}
		DLSSVulkan::fg_context_free(state->context);
		state->context = nullptr;
	}
	bool reset = in.reset;
	if (!state->context) {
		DLSSVulkan::FGCreateParams params;
		params.display_size = state->size;
		params.render_size = in.render_size;
		params.backbuffer_format = uint32_t(rd->get_driver_resource(RD::DRIVER_RESOURCE_TEXTURE_DATA_FORMAT, state->color[0]));
		params.ui_recomposition = with_ui;
		state->context_with_ui = with_ui;
		state->context = DLSSVulkan::fg_context_create(params);
		if (!state->context) {
			return false;
		}
		reset = true;
	}
	if (state->last_frame + 1 < frame) {
		// The viewport was not drawn for a while: the previous frame has nothing to do with this one.
		reset = true;
	}
	state->last_frame = frame;

	// The finished image goes into the ring: the render target is overwritten next frame, the interpolation also needs
	// this one's predecessor.
	const RID color = state->color[state->ring];
	state->ring ^= 1;
	const RID rt_texture = RendererRD::TextureStorage::get_singleton()->render_target_get_rd_texture(p_render_target);
	rd->texture_copy(rt_texture, color, Vector3(), Vector3(), Vector3(state->size.x, state->size.y, 1), 0, 0, 0, 0);

	DLSSVulkan::FGEvalParams p;
	p.backbuffer = color;
	p.depth = in.depth;
	p.motion_vectors = in.motion_vectors;
	p.hudless = state->hudless_captured ? state->hudless : RID();
	p.ui = ui_texture;
	p.output = state->interp;
	p.render_size = in.render_size;
	// The velocity buffer holds previous - current in UV units; NGX wants pixels of the motion vectors' size.
	p.motion_vector_scale = Vector2(in.render_size);
	Projection correction;
	correction.set_depth_correction(true, true, false);
	const Projection view_to_clip = correction * in.projection;
	const Projection clip_to_view = view_to_clip.inverse();
	const Projection clip_to_prev = (correction * in.previous_projection) * in.previous_transform.affine_inverse() * in.transform * clip_to_view;
	to_row_major(p.camera_view_to_clip, view_to_clip);
	to_row_major(p.clip_to_camera_view, clip_to_view);
	to_row_major(p.clip_to_prev_clip, clip_to_prev);
	to_row_major(p.prev_clip_to_clip, clip_to_prev.inverse());
	const Basis &basis = in.transform.basis;
	for (int i = 0; i < 3; i++) {
		p.camera_position[i] = float(in.transform.origin[i]);
		p.camera_right[i] = float(basis.get_column(0)[i]);
		p.camera_up[i] = float(basis.get_column(1)[i]);
		p.camera_forward[i] = float(-basis.get_column(2)[i]);
	}
	p.z_near = in.z_near;
	p.z_far = in.z_far;
	const real_t fov = in.projection.get_fov();
	const real_t aspect = in.projection.get_aspect();
	p.fov_y = float(Projection::get_fovy(fov, 1.0 / aspect));
	p.aspect = float(aspect);
	p.jitter = in.jitter;
	p.depth_inverted = true;
	p.reset = reset;
	p.orthogonal = in.orthogonal;

	if (DLSSVulkan::fg_evaluate(state->context, p) != OK) {
		return false;
	}
	static const String dump_dir = OS::get_singleton()->get_environment("GODOT_DLSS_FG_DUMP");
	if (!dump_dir.is_empty()) {
		static uint32_t dump_index = 0;
		// GODOT_DLSS_FG_DUMP_RANGE=a-b[,c-d] limits it to those frame numbers (PNG encoding is slow in a dev build).
		static const Vector<String> ranges = OS::get_singleton()->get_environment("GODOT_DLSS_FG_DUMP_RANGE").split(",", false);
		bool in_range = ranges.is_empty();
		for (const String &range : ranges) {
			const Vector<String> bounds = range.split("-");
			if (bounds.size() == 2 && int(dump_index) >= bounds[0].to_int() && int(dump_index) < bounds[1].to_int()) {
				in_range = true;
			}
		}
		if (in_range) {
			dump_texture(color, state->size, vformat("%s/real_%05d.png", dump_dir, dump_index));
			dump_texture(state->interp, state->size, vformat("%s/gen_%05d.png", dump_dir, dump_index));
		}
		dump_index++;
	}
	state->window = p_window;
	rd->screen_set_frame_generation_enabled(p_window, true);
	rd->screen_set_generated_frame(p_window, state->interp, state->context, p_frame_start_usec);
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
}

} // namespace DLSSFrameGeneration

} // namespace RendererRD

#endif // DLSS_ENABLED
