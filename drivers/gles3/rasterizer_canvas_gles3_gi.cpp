/**************************************************************************/
/*  rasterizer_canvas_gles3_gi.cpp                                        */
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

#include "drivers/gles3/rasterizer_canvas_gles3.h"

#ifdef GLES3_ENABLED

#include "core/config/engine.h"
#include "core/config/project_settings.h"
#include "drivers/gles3/storage/texture_storage.h"
#include "servers/rendering/canvas_gi_2d.h"
#include "servers/rendering/canvas_gi_2d_capture.h"

// 2D global illumination in the Compatibility canvas renderer (board task 919): the capture of the items marked with a gi_mode
// into the GI target, and the passes (GLES3::CanvasGI) that trace it. renderer_canvas_render_rd_gi.cpp is the reference; what
// takes part is in servers/rendering/canvas_gi_2d_capture.h, shared with it. canvas_render_items() calls _gi_update() before
// it sets anything up, and the capture draws through canvas_render_items() itself.

void RasterizerCanvasGLES3::_gi_update(RID p_to_render_target, Item *p_item_list, Light *p_light_list, const Transform2D &p_canvas_transform, RSE::CanvasItemTextureFilter p_default_filter, RSE::CanvasItemTextureRepeat p_default_repeat, bool p_snap_2d_vertices_to_pixel) {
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
	if (unlikely(!GLES3::CanvasGI::is_supported())) {
		if (!state.gi_warned) {
			state.gi_warned = true;
			WARN_PRINT("2D global illumination (rendering/2d/gi/enabled, LightingEnvironment2D.gi_enabled) needs floating point color buffers, which this device's Compatibility renderer does not have: it does nothing.");
		}
		return;
	}
	if (!canvas_gi) {
		canvas_gi = memnew(GLES3::CanvasGI);
	}
	const uint64_t frame = Engine::get_singleton()->get_frames_drawn();

	LocalVector<Item *> gi_items;
	for (Item *ci = p_item_list; ci; ci = ci->next) {
		if (CanvasGI2D::is_capture_item(ci)) {
			gi_items.push_back(ci);
		}
	}
	LocalVector<Light *> gi_lights;
	for (Light *l = p_light_list; l; l = l->next_ptr) {
		if (CanvasGI2D::is_capture_light(l)) {
			gi_lights.push_back(l);
		}
	}
	if (gi_items.is_empty() && gi_lights.is_empty()) {
		// Another canvas of the viewport may have been traced this frame already (the last canvas with GI items wins): keep that.
		canvas_gi->mark_empty(p_to_render_target, frame);
		return;
	}

	const CanvasGI2D::Settings settings = CanvasGI2D::read_settings();
	const Size2i viewport_size = GLES3::TextureStorage::get_singleton()->render_target_get_size(p_to_render_target);
	GLES3::CanvasGI::Capture capture;
	if (!canvas_gi->prepare(p_to_render_target, viewport_size, settings, capture)) {
		return;
	}

	// The capture is drawn lights first, then the LightOccluder2Ds over them, then the items over both.
	bool sdf_used = false;
	state.gi_capture_pass = true;
	state.gi_capture_bounce = settings.occluder_bounce;
	state.gi_capture_scale = capture.scale;

	if (!gi_lights.is_empty()) {
		// Each light has an item of its own, lit by that light alone, so its color, energy, texture and shadows are the ones the
		// light draws with.
		while (gi_light_items.size() < gi_lights.size()) {
			gi_light_items.push_back(memnew(Item));
		}
		LocalVector<Light *> saved_light_next;
		LocalVector<Transform2D> saved_shader_xform;
		for (uint32_t i = 0; i < gi_lights.size(); i++) {
			saved_light_next.push_back(gi_lights[i]->next_ptr);
			saved_shader_xform.push_back(gi_lights[i]->light_shader_xform);
			CanvasGI2D::setup_light_item(gi_lights[i], gi_light_items[i]);
			if (i > 0) {
				gi_light_items[i - 1]->next = gi_light_items[i];
			}
		}
		for (uint32_t i = 0; i < gi_lights.size(); i++) {
			gi_lights[i]->next_ptr = i + 1 < gi_lights.size() ? gi_lights[i + 1] : nullptr;
		}
		canvas_render_items(capture.render_target, gi_light_items[0], Color(1, 1, 1, 1), gi_lights[0], nullptr, p_canvas_transform, p_default_filter, p_default_repeat, p_snap_2d_vertices_to_pixel, sdf_used, nullptr);
		for (uint32_t i = 0; i < gi_lights.size(); i++) {
			gi_lights[i]->next_ptr = saved_light_next[i];
			gi_lights[i]->light_shader_xform = saved_shader_xform[i];
		}
	}

	_gi_draw_occluders(p_to_render_target, p_canvas_transform);

	if (!gi_items.is_empty()) {
		// Relink the items into a list of their own for the capture, and put the engine's list back after.
		LocalVector<Item *> saved_next;
		for (uint32_t i = 0; i < gi_items.size(); i++) {
			saved_next.push_back(gi_items[i]->next);
		}
		for (uint32_t i = 0; i < gi_items.size(); i++) {
			gi_items[i]->next = i + 1 < gi_items.size() ? gi_items[i + 1] : nullptr;
		}
		// The items are placed in viewport pixels, so the capture only changes the screen transform (gi_capture_scale).
		canvas_render_items(capture.render_target, gi_items[0], Color(1, 1, 1, 1), nullptr, nullptr, p_canvas_transform, p_default_filter, p_default_repeat, p_snap_2d_vertices_to_pixel, sdf_used, nullptr);
		for (uint32_t i = 0; i < gi_items.size(); i++) {
			gi_items[i]->next = saved_next[i];
		}
	}

	state.gi_capture_pass = false;
	state.gi_capture_bounce = 0.0f;
	state.gi_capture_scale = 1.0f;

	canvas_gi->trace(p_to_render_target, frame);
}

void RasterizerCanvasGLES3::_gi_draw_occluders(RID p_to_render_target, const Transform2D &p_canvas_transform) {
	if (!canvas_gi_occluders || canvas_gi_occluders->is_empty()) {
		return;
	}
	LocalVector<GLES3::CanvasGI::Occluder> occluders;
	for (const LightOccluderInstance *instance : *canvas_gi_occluders) {
		GLES3::CanvasGI::Occluder occluder;
		if (!CanvasGI2D::occluder_from_instance(instance, occluder)) {
			continue;
		}
		const OccluderPolygon *polygon = occluder_polygon_owner.get_or_null(instance->occluder);
		if (!polygon) {
			continue;
		}
		occluder.shape_version = polygon->shape_version;
		occluder.points = &polygon->gi_points;
		occluder.triangles = &polygon->gi_triangles;
		occluder.segments = &polygon->gi_segments;
		occluders.push_back(occluder);
	}
	canvas_gi->draw_occluders(p_to_render_target, occluders, p_canvas_transform, state.gi_capture_bounce);
}

Dictionary RasterizerCanvasGLES3::canvas_gi_get_info(RID p_render_target) {
	return canvas_gi ? canvas_gi->get_info(p_render_target) : Dictionary();
}

#endif // GLES3_ENABLED
