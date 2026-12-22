/**************************************************************************/
/*  renderer_canvas_render_rd_gi.cpp                                      */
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

#include "core/config/engine.h"
#include "core/config/project_settings.h"
#include "servers/rendering/canvas_gi_2d.h"
#include "servers/rendering/renderer_rd/renderer_canvas_render_rd.h"

// 2D global illumination in the canvas renderer (webgpu_site/LIGHTING_2D_DESIGN.md section 6.5, board task 545, phase 8): the
// capture of the items marked with a gi_mode into the GI target, and the passes (RendererRD::CanvasGI) that trace it. Items read the
// result in canvas.glsl (phase 9, renderer_canvas_render_rd.cpp). Kept apart from renderer_canvas_render_rd.cpp, which only calls _gi_update().

void RendererCanvasRenderRD::_gi_update(RID p_to_render_target, Item *p_item_list, const Transform2D &p_canvas_transform, RSE::CanvasItemTextureFilter p_default_filter, RSE::CanvasItemTextureRepeat p_default_repeat, bool p_snap_2d_vertices_to_pixel) {
	if (canvas_gi && canvas_gi->has_targets()) {
		// A viewport that was freed while it had GI leaves its targets behind: free them now (a walk over the few viewports with GI).
		canvas_gi->free_stale();
	}
	const bool wanted = (GLOBAL_GET_CACHED(bool, "rendering/2d/gi/enabled") || get_lighting_environment().gi_enabled) && CanvasGI2D::is_allowed_on_this_device();
	if (!wanted) {
		if (canvas_gi && canvas_gi->has_targets()) {
			canvas_gi->release(p_to_render_target);
		}
		return;
	}
	if (!canvas_gi) {
		canvas_gi = memnew(RendererRD::CanvasGI);
	}
	const uint64_t frame = Engine::get_singleton()->get_frames_drawn();

	// The items that do something in GI, in the order of the list. Items that need more than a plain draw into the target (a
	// clip rectangle in viewport pixels, a canvas group's back buffer, a screen texture, a viewport) are left out for now.
	LocalVector<Item *> gi_items;
	for (Item *ci = p_item_list; ci; ci = ci->next) {
		if (ci->gi_mode == RSE::CANVAS_ITEM_GI_MODE_NONE || ci->use_canvas_group || ci->canvas_group_owner || ci->final_clip_owner || ci->copy_back_buffer || ci->vp_render || ci->beam_light) {
			continue;
		}
		gi_items.push_back(ci);
	}
	if (gi_items.is_empty()) {
		// Another canvas of the viewport may have been traced this frame already (the last canvas with GI items wins): keep that.
		canvas_gi->mark_empty(p_to_render_target, frame);
		return;
	}

	const CanvasGI2D::Settings settings = CanvasGI2D::read_settings();
	const Size2i viewport_size = RendererRD::TextureStorage::get_singleton()->render_target_get_size(p_to_render_target);
	RendererRD::CanvasGI::Capture capture;
	if (!canvas_gi->prepare(p_to_render_target, viewport_size, settings, capture)) {
		return;
	}

	// Relink the items into a list of their own for the capture, and put the engine's list back after.
	LocalVector<Item *> saved_next;
	saved_next.resize(gi_items.size());
	for (uint32_t i = 0; i < gi_items.size(); i++) {
		saved_next[i] = gi_items[i]->next;
	}
	for (uint32_t i = 0; i < gi_items.size(); i++) {
		gi_items[i]->next = i + 1 < gi_items.size() ? gi_items[i + 1] : nullptr;
	}

	// The items are placed in viewport pixels (their transforms hold the canvas transform: the shader's canvas transform and the
	// renderer's inverse of it cancel), so the capture only changes the screen transform (gi_capture_scale).
	bool sdf_used = false;
	gi_capture_pass = true;
	gi_capture_bounce = settings.occluder_bounce;
	gi_capture_scale = capture.scale;
	canvas_render_items(capture.render_target, gi_items[0], Color(1, 1, 1, 1), nullptr, nullptr, p_canvas_transform, p_default_filter, p_default_repeat, p_snap_2d_vertices_to_pixel, sdf_used, nullptr);
	gi_capture_pass = false;
	gi_capture_bounce = 0.0f;
	gi_capture_scale = 1.0f;

	for (uint32_t i = 0; i < gi_items.size(); i++) {
		gi_items[i]->next = saved_next[i];
	}

	canvas_gi->trace(p_to_render_target, frame);
}

Dictionary RendererCanvasRenderRD::canvas_gi_get_info(RID p_render_target) {
	if (!canvas_gi) {
		return Dictionary();
	}
	return canvas_gi->get_info(p_render_target);
}
