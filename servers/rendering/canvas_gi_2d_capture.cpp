/**************************************************************************/
/*  canvas_gi_2d_capture.cpp                                              */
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

#include "canvas_gi_2d_capture.h"

#include "core/config/engine.h"
#include "core/math/transform_interpolator.h"
#include "servers/rendering/renderer_canvas_cull.h"
#include "servers/rendering/rendering_server_globals.h"

namespace CanvasGI2D {

bool is_capture_item(const RendererCanvasRender::Item *p_item) {
	return p_item->gi_mode != RSE::CANVAS_ITEM_GI_MODE_NONE && !p_item->use_canvas_group && !p_item->canvas_group_owner && !p_item->final_clip_owner && !p_item->copy_back_buffer && !p_item->vp_render && !p_item->beam_light;
}

bool is_capture_light(const RendererCanvasRender::Light *p_light) {
	return p_light->gi_contribute && p_light->item_mask != 0 && p_light->blend_mode != RSE::CANVAS_LIGHT_BLEND_MODE_SUB;
}

void setup_light_item(RendererCanvasRender::Light *p_light, RendererCanvasRender::Item *p_item) {
	p_item->clear();
	RendererCanvasRender::Item::CommandRect *rect = p_item->alloc_command<RendererCanvasRender::Item::CommandRect>();
	rect->rect = Rect2(0, 0, 1, 1);
	rect->modulate = Color(1, 1, 1, 1);
	rect->flags = 0;
	rect->outline = 0;
	rect->px_range = 1;
	// The light bounces as a source at the middle of its texture, the texture shrunk about that point to a quarter (between 4
	// and 32 pixels of half size): a wide faint pool would be skipped by the jump flood and use up the rays' trace steps, and
	// occluders block a compact source as they should. The shrunk transform stands for the light's own while it is drawn.
	const float half_size = (p_light->light_shader_xform.columns[0].length() + p_light->light_shader_xform.columns[1].length()) * 0.25f;
	const float source_half = MAX(MIN(half_size, CLAMP(half_size * 0.25f, 4.0f, 32.0f)), 0.5f);
	const float shrink = source_half / MAX(half_size, 0.5f);
	const Vector2 middle = p_light->light_shader_xform.xform(Vector2(0.5f, 0.5f));
	p_light->light_shader_xform.columns[0] *= shrink;
	p_light->light_shader_xform.columns[1] *= shrink;
	p_light->light_shader_xform.columns[2] = middle - (p_light->light_shader_xform.columns[0] + p_light->light_shader_xform.columns[1]) * 0.5f;
	p_item->final_transform = p_light->light_shader_xform; // unit square to the source, in viewport pixels
	p_item->light_mask = -1;
	p_item->beam_light = p_light;
	// Light per pixel of a ray's path, such that a radial light's bounce at its own radius is about a sixteenth of its color
	// times its energy, whatever its size (the mean over a disc of radius r seen from d is emission * r^2 / (12 d) with the
	// default falloff).
	p_item->gi_emission_energy = 0.75f * half_size / (source_half * source_half);
	p_item->next = nullptr;
}

bool occluder_from_instance(const RendererCanvasRender::LightOccluderInstance *p_instance, Occluder &r_occluder) {
	// An occluder that casts no shadow (no mask bit) or takes no part in GI (no opacity) does not block.
	if (!p_instance->enabled || p_instance->light_mask == 0 || p_instance->gi_color.a <= 0.0f) {
		return false;
	}
	r_occluder.transform = p_instance->xform_curr;
	// An occluder at rest keeps its exact transform, so that the capture's cache sees no change.
	if (RSG::canvas->_interpolation_data.interpolation_enabled && p_instance->interpolated && p_instance->xform_prev != p_instance->xform_curr) {
		TransformInterpolator::interpolate_transform_2d(p_instance->xform_prev, p_instance->xform_curr, r_occluder.transform, Engine::get_singleton()->get_physics_interpolation_fraction());
	}
	r_occluder.gi_color = p_instance->gi_color;
	return true;
}

bool update_occluder_state(const LocalVector<Occluder> &p_occluders, float p_bounce, LocalVector<OccluderState> &r_state, float &r_bounce) {
	bool same = r_bounce == p_bounce && r_state.size() == p_occluders.size();
	for (uint32_t i = 0; same && i < p_occluders.size(); i++) {
		const OccluderState &state = r_state[i];
		const Occluder &occluder = p_occluders[i];
		same = state.shape_version == occluder.shape_version && state.transform == occluder.transform && state.gi_color == occluder.gi_color;
	}
	if (same) {
		return false;
	}
	r_bounce = p_bounce;
	r_state.resize(p_occluders.size());
	for (uint32_t i = 0; i < p_occluders.size(); i++) {
		r_state[i] = { p_occluders[i].shape_version, p_occluders[i].transform, p_occluders[i].gi_color };
	}
	return true;
}

void build_occluder_geometry(const LocalVector<Occluder> &p_occluders, float p_bounce, LocalVector<OccluderVertex> &r_vertices, LocalVector<uint32_t> &r_indices) {
	for (const Occluder &occluder : p_occluders) {
		// Premultiplied, in the capture's linear color, sending back the same share of its color as an occluding item does.
		const float alpha = MIN(occluder.gi_color.a, 1.0f);
		const Color linear = occluder.gi_color.srgb_to_linear();
		const float back = p_bounce * alpha;
		OccluderVertex vertex = { {}, {}, { linear.r * back, linear.g * back, linear.b * back, alpha }, -1.0f };

		if (!occluder.segments->is_empty()) {
			const Vector2 *ends = occluder.segments->ptr();
			for (int j = 0; j + 1 < occluder.segments->size(); j += 2) {
				const Vector2 a = occluder.transform.xform(ends[j]);
				const Vector2 b = occluder.transform.xform(ends[j + 1]);
				const uint32_t base = r_vertices.size();
				vertex.position[0] = a.x;
				vertex.position[1] = a.y;
				vertex.other[0] = b.x;
				vertex.other[1] = b.y;
				for (int corner = 0; corner < 4; corner++) {
					vertex.corner = corner;
					r_vertices.push_back(vertex);
				}
				for (uint32_t corner : { 0, 1, 2, 2, 1, 3 }) {
					r_indices.push_back(base + corner);
				}
			}
		} else {
			const uint32_t base = r_vertices.size();
			for (const Vector2 &point : *occluder.points) {
				const Vector2 position = occluder.transform.xform(point);
				vertex.position[0] = position.x;
				vertex.position[1] = position.y;
				r_vertices.push_back(vertex);
			}
			for (int index : *occluder.triangles) {
				r_indices.push_back(base + index);
			}
		}
	}
}

} // namespace CanvasGI2D
