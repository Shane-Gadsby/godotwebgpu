/**************************************************************************/
/*  canvas_lighting_2d.cpp                                                */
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

#include "canvas_lighting_2d.h"

#include "core/config/project_settings.h"
#include "core/string/print_string.h"

namespace CanvasLighting2D {

RSE::CanvasLightShadowFilter effective_shadow_filter(const RendererCanvasRender::Light *p_light, bool p_directional) {
	if (p_directional && p_light->shadow_filter == RSE::CANVAS_LIGHT_FILTER_CONTACT) {
		return RSE::CANVAS_LIGHT_FILTER_PCF13;
	}
	return p_light->shadow_filter;
}

float pack_contact_shadow_params(const RendererCanvasRender::Light *p_light) {
	uint32_t bits = uint32_t(Math::make_half_float(p_light->shadow_source_size)) | (uint32_t(Math::make_half_float(p_light->shadow_softness_max)) << 16);
	float packed;
	memcpy(&packed, &bits, sizeof(float));
	return packed;
}

void register_project_settings() {
	GLOBAL_DEF(PropertyInfo(Variant::INT, "rendering/2d/lighting/light_selection", PROPERTY_HINT_ENUM, "Importance,List Order"), LIGHT_SELECTION_IMPORTANCE);
	GLOBAL_DEF("rendering/2d/lighting/order_independent_blend", false);
	GLOBAL_DEF("rendering/2d/lighting/directional_lights_use_item_mask", false);
}

Settings read_settings() {
	Settings settings;
	settings.light_selection = LightSelection(CLAMP(int(GLOBAL_GET("rendering/2d/lighting/light_selection")), 0, 1));
	settings.order_independent_blend = GLOBAL_GET("rendering/2d/lighting/order_independent_blend");
	settings.directional_item_mask = GLOBAL_GET("rendering/2d/lighting/directional_lights_use_item_mask");
	return settings;
}

// How much a light matters to an item: its brightness times how much of the item its texture covers, over how far the
// light is from the item. Only computed for items that more lights reach than they can use.
static float _light_importance(const RendererCanvasRender::Item *p_item, const RendererCanvasRender::Light *p_light) {
	const Rect2 &item_rect = p_item->global_rect_cache;
	float brightness = Math::abs(p_light->energy) * MAX(MAX(p_light->color.r, p_light->color.g), p_light->color.b);
	Rect2 overlap = item_rect.intersection(p_light->rect_cache);
	float area = MAX(overlap.size.x * overlap.size.y, 1.0f);
	Vector2 position = p_light->xform_cache.get_origin();
	Vector2 nearest = position.clamp(item_rect.position, item_rect.position + item_rect.size);
	float distance = position.distance_to(nearest);
	return brightness * area / (distance + 1.0f);
}

uint32_t select_item_lights(const RendererCanvasRender::Item *p_item, RendererCanvasRender::Light *p_lights, LightSelection p_selection, uint32_t p_max_lights, uint8_t *r_render_index, uint16_t &r_shadow_mask, uint32_t &r_candidates) {
	typedef RendererCanvasRender::Light Light;
	const uint32_t max_lights = MIN(p_max_lights, uint32_t(MAX_ITEM_LIGHTS));
	// Every light of the render can reach the item (256 at most), so this holds them all.
	constexpr uint32_t MAX_CANDIDATES = 256;
	const Light *candidates[MAX_CANDIDATES];
	uint32_t candidate_count = 0;
	uint32_t candidates_total = 0;

	if (p_item->beam_light) {
		// A volumetric beam (board task 543) is lit by its light alone, whatever the masks and z ranges say, and the light's
		// shadow always applies to it.
		r_candidates = 0;
		r_shadow_mask = 0;
		for (const Light *light = p_lights; light; light = light->next_ptr) {
			if (light == p_item->beam_light && light->render_index_cache >= 0) {
				r_render_index[0] = uint8_t(light->render_index_cache);
				r_shadow_mask = 1;
				r_candidates = 1;
				return 1;
			}
		}
		return 0;
	}

	for (const Light *light = p_lights; light; light = light->next_ptr) {
		if (light->render_index_cache >= 0 && p_item->light_mask & light->item_mask && p_item->z_final >= light->z_min && p_item->z_final <= light->z_max && p_item->global_rect_cache.intersects(light->rect_cache)) {
			candidates_total++;
			if (candidate_count < MAX_CANDIDATES) {
				candidates[candidate_count++] = light;
			}
		}
	}
	r_candidates = candidates_total;

	// Which of the candidates are used: all of them, unless there are too many.
	bool picked[MAX_CANDIDATES];
	for (uint32_t i = 0; i < candidate_count; i++) {
		picked[i] = i < max_lights;
	}
	if (candidate_count > max_lights && p_selection == LIGHT_SELECTION_IMPORTANCE) {
		float importance[MAX_CANDIDATES];
		for (uint32_t i = 0; i < candidate_count; i++) {
			importance[i] = _light_importance(p_item, candidates[i]);
			picked[i] = false;
		}
		// Repeatedly take the strongest not yet taken (ties go to the earlier light, so the choice is stable).
		for (uint32_t n = 0; n < max_lights; n++) {
			int best = -1;
			for (uint32_t i = 0; i < candidate_count; i++) {
				if (!picked[i] && (best < 0 || importance[i] > importance[best])) {
					best = i;
				}
			}
			picked[best] = true;
		}
	}

	uint32_t count = 0;
	r_shadow_mask = 0;
	for (uint32_t i = 0; i < candidate_count; i++) {
		if (!picked[i]) {
			continue;
		}
		r_render_index[count] = uint8_t(candidates[i]->render_index_cache);
		if (p_item->light_mask & candidates[i]->item_shadow_mask) {
			r_shadow_mask |= 1 << count;
		}
		count++;
	}
	return count;
}

void FrameState::begin() {
	settings = read_settings();
	lights_dropped = 0;
	directional_count = 0;
}

void FrameState::set_directional_lights(RendererCanvasRender::Light *p_directional_lights) {
	if (!settings.directional_item_mask) {
		return;
	}
	for (const RendererCanvasRender::Light *light = p_directional_lights; light; light = light->next_ptr) {
		if (light->render_index_cache >= 0 && light->render_index_cache < MAX_DIRECTIONAL_LIGHTS) {
			directional_item_mask[light->render_index_cache] = light->item_mask;
			directional_count = MAX(directional_count, uint32_t(light->render_index_cache) + 1);
		}
	}
}

uint32_t FrameState::directional_exclude_bits(const RendererCanvasRender::Item *p_item) const {
	if (p_item->beam_light) {
		return ((1u << MAX_DIRECTIONAL_LIGHTS) - 1u) << DIRECTIONAL_EXCLUDE_SHIFT; // A beam answers to its own light only.
	}
	if (!settings.directional_item_mask) {
		return 0;
	}
	uint32_t excluded = 0;
	for (uint32_t i = 0; i < directional_count; i++) {
		if (!(p_item->light_mask & directional_item_mask[i])) {
			excluded |= 1u << i;
		}
	}
	return excluded << DIRECTIONAL_EXCLUDE_SHIFT;
}

void FrameState::note_dropped(const RendererCanvasRender::Item *p_item, uint32_t p_candidates, uint32_t p_used) {
	lights_dropped += p_candidates - p_used;
	if (!warned_item_limit) {
		warned_item_limit = true;
		const Rect2 &rect = p_item->global_rect_cache;
		WARN_PRINT(vformat("2D lighting: a canvas item at %s (size %s) is reached by %d lights, but one item draws at most %d. The %d lights that matter most to it are used and the rest are not drawn. Shown once; the count of dropped lights per frame is RenderingServer.RENDERING_INFO_CANVAS_LIGHTS_DROPPED_IN_FRAME (Performance.RENDER_CANVAS_LIGHTS_DROPPED_IN_FRAME). Split large sprites or tile map layers so fewer lights reach each piece.", rect.position, rect.size, p_candidates, int(MAX_ITEM_LIGHTS), p_used));
	}
}

void FrameState::note_render_limit(uint32_t p_lights) {
	lights_dropped += p_lights;
	if (!warned_render_limit) {
		warned_render_limit = true;
		WARN_PRINT("2D lighting: more lights are enabled in one canvas than a render can hold, so the extra lights do nothing. Shown once; the count of dropped lights per frame is RenderingServer.RENDERING_INFO_CANVAS_LIGHTS_DROPPED_IN_FRAME.");
	}
}

void FrameState::end(RenderingServerTypes::RenderInfo *r_render_info) {
	if (r_render_info) {
		r_render_info->info[RSE::VIEWPORT_RENDER_INFO_TYPE_CANVAS][RSE::VIEWPORT_RENDER_INFO_LIGHTS_DROPPED_IN_FRAME] += lights_dropped;
	}
}

} // namespace CanvasLighting2D
