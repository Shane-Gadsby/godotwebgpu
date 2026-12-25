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
#include "core/math/transform_interpolator.h"
#include "servers/rendering/canvas_gi_2d.h"
#include "servers/rendering/renderer_canvas_cull.h"
#include "servers/rendering/renderer_rd/renderer_canvas_render_rd.h"
#include "servers/rendering/renderer_rd/storage_rd/texture_storage.h"
#include "servers/rendering/rendering_server_globals.h"

// 2D global illumination in the canvas renderer (webgpu_site/LIGHTING_2D_DESIGN.md section 6.5, board task 545, phase 8): the
// capture of the items marked with a gi_mode into the GI target, and the passes (RendererRD::CanvasGI) that trace it. Items read the
// result in canvas.glsl (phase 9, renderer_canvas_render_rd.cpp). Kept apart from renderer_canvas_render_rd.cpp, which only calls _gi_update().

void RendererCanvasRenderRD::_gi_update(RID p_to_render_target, Item *p_item_list, Light *p_light_list, const Transform2D &p_canvas_transform, RSE::CanvasItemTextureFilter p_default_filter, RSE::CanvasItemTextureRepeat p_default_repeat, bool p_snap_2d_vertices_to_pixel) {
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
	// The lights that bounce without an item under them (Light2D.gi_contribute, board task 592). A subtracting light has nothing
	// to send.
	LocalVector<Light *> gi_lights;
	for (Light *l = p_light_list; l; l = l->next_ptr) {
		if (l->gi_contribute && l->item_mask != 0 && l->blend_mode != RSE::CANVAS_LIGHT_BLEND_MODE_SUB) {
			gi_lights.push_back(l);
		}
	}
	if (gi_items.is_empty() && gi_lights.is_empty()) {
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

	// The capture is drawn lights first, then the LightOccluder2Ds over them, then the items over both.
	bool sdf_used = false;
	gi_capture_pass = true;
	gi_capture_bounce = settings.occluder_bounce;
	gi_capture_scale = capture.scale;

	if (!gi_lights.is_empty()) {
		// Each light has an item of its own: a rectangle over its texture, lit by that light alone (as a volumetric beam's item
		// is), so its color, energy, texture and shadows are the ones the light draws with.
		while (gi_light_items.size() < gi_lights.size()) {
			gi_light_items.push_back(memnew(Item));
		}
		LocalVector<Light *> saved_light_next;
		saved_light_next.resize(gi_lights.size());
		LocalVector<Transform2D> saved_shader_xform;
		saved_shader_xform.resize(gi_lights.size());
		for (uint32_t i = 0; i < gi_lights.size(); i++) {
			Light *light = gi_lights[i];
			Item *ci = gi_light_items[i];
			ci->clear();
			Item::CommandRect *rect = ci->alloc_command<Item::CommandRect>();
			rect->rect = Rect2(0, 0, 1, 1);
			rect->modulate = Color(1, 1, 1, 1);
			rect->flags = 0;
			rect->outline = 0;
			rect->px_range = 1;
			// The light bounces as a source at the middle of its texture, the texture shrunk about that point to a quarter (between 4
			// and 32 pixels of half size): a wide faint pool would be skipped by the jump flood and use up the rays' trace steps, and
			// occluders block a compact source as they should. The shrunk transform stands for the light's own while it is drawn.
			saved_shader_xform[i] = light->light_shader_xform;
			const float half_size = (light->light_shader_xform.columns[0].length() + light->light_shader_xform.columns[1].length()) * 0.25f;
			const float source_half = MAX(MIN(half_size, CLAMP(half_size * 0.25f, 4.0f, 32.0f)), 0.5f);
			const float shrink = source_half / MAX(half_size, 0.5f);
			const Vector2 middle = light->light_shader_xform.xform(Vector2(0.5f, 0.5f));
			light->light_shader_xform.columns[0] *= shrink;
			light->light_shader_xform.columns[1] *= shrink;
			light->light_shader_xform.columns[2] = middle - (light->light_shader_xform.columns[0] + light->light_shader_xform.columns[1]) * 0.5f;
			ci->final_transform = light->light_shader_xform; // unit square to the source, in viewport pixels
			ci->light_mask = -1;
			ci->beam_light = light;
			// Light per pixel of a ray's path, such that a radial light's bounce at its own radius is about a sixteenth of its color
			// times its energy, whatever its size (the mean over a disc of radius r seen from d is emission * r^2 / (12 d) with the
			// default falloff).
			ci->gi_emission_energy = 0.75f * half_size / (source_half * source_half);
			ci->next = nullptr;
			if (i > 0) {
				gi_light_items[i - 1]->next = ci;
			}
			saved_light_next[i] = gi_lights[i]->next_ptr;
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
		saved_next.resize(gi_items.size());
		for (uint32_t i = 0; i < gi_items.size(); i++) {
			saved_next[i] = gi_items[i]->next;
		}
		for (uint32_t i = 0; i < gi_items.size(); i++) {
			gi_items[i]->next = i + 1 < gi_items.size() ? gi_items[i + 1] : nullptr;
		}

		// The items are placed in viewport pixels (their transforms hold the canvas transform: the shader's canvas transform and the
		// renderer's inverse of it cancel), so the capture only changes the screen transform (gi_capture_scale).
		canvas_render_items(capture.render_target, gi_items[0], Color(1, 1, 1, 1), nullptr, nullptr, p_canvas_transform, p_default_filter, p_default_repeat, p_snap_2d_vertices_to_pixel, sdf_used, nullptr);

		for (uint32_t i = 0; i < gi_items.size(); i++) {
			gi_items[i]->next = saved_next[i];
		}
	}

	gi_capture_pass = false;
	gi_capture_bounce = 0.0f;
	gi_capture_scale = 1.0f;

	canvas_gi->trace(p_to_render_target, frame);
}

void RendererCanvasRenderRD::_gi_draw_occluders(RID p_to_render_target, const Transform2D &p_canvas_transform) {
	if (!canvas_gi_occluders || canvas_gi_occluders->is_empty()) {
		return;
	}
	LocalVector<RendererRD::CanvasGI::Occluder> occluders;
	for (const LightOccluderInstance *instance : *canvas_gi_occluders) {
		// An occluder that casts no shadow (no mask bit) or takes no part in GI (no opacity) does not block.
		if (!instance->enabled || instance->light_mask == 0 || instance->gi_color.a <= 0.0f) {
			continue;
		}
		const OccluderPolygon *polygon = occluder_polygon_owner.get_or_null(instance->occluder);
		if (!polygon) {
			continue;
		}
		Transform2D xform = instance->xform_curr;
		if (RSG::canvas->_interpolation_data.interpolation_enabled && instance->interpolated) {
			TransformInterpolator::interpolate_transform_2d(instance->xform_prev, instance->xform_curr, xform, Engine::get_singleton()->get_physics_interpolation_fraction());
		}
		RendererRD::CanvasGI::Occluder occluder;
		occluder.transform = p_canvas_transform * xform;
		// Premultiplied, in the capture's linear color, sending back the same share of its color as an occluding item does.
		const float alpha = MIN(instance->gi_color.a, 1.0f);
		const Color linear = instance->gi_color.srgb_to_linear();
		const float back = gi_capture_bounce * alpha;
		occluder.color = Color(linear.r * back, linear.g * back, linear.b * back, alpha);
		occluder.vertex_array = polygon->sdf_vertex_array;
		occluder.index_array = polygon->sdf_index_array;
		occluder.segments = &polygon->gi_segments;
		occluders.push_back(occluder);
	}
	canvas_gi->draw_occluders(p_to_render_target, occluders, shadow_render.sdf_vertex_format);
}

Dictionary RendererCanvasRenderRD::canvas_gi_get_info(RID p_render_target) {
	if (!canvas_gi) {
		return Dictionary();
	}
	return canvas_gi->get_info(p_render_target);
}
