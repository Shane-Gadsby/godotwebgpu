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
	GLOBAL_DEF("rendering/2d/lighting/tiled_lights", false);
}

Settings read_settings() {
	Settings settings;
	// Cached until the settings change: this runs for every canvas of every frame.
	settings.light_selection = LightSelection(CLAMP(GLOBAL_GET_CACHED(int, "rendering/2d/lighting/light_selection"), 0, 1));
	settings.order_independent_blend = GLOBAL_GET_CACHED(bool, "rendering/2d/lighting/order_independent_blend");
	settings.directional_item_mask = GLOBAL_GET_CACHED(bool, "rendering/2d/lighting/directional_lights_use_item_mask");
	settings.tiled_lights = GLOBAL_GET_CACHED(bool, "rendering/2d/lighting/tiled_lights");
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

void LightGrid::_cell_range(const Rect2 &p_rect, int &r_x_from, int &r_x_to, int &r_y_from, int &r_y_to) const {
	// Clamped before the cast, which also sends NaN to the first cell.
	const auto cell = [](real_t p_at, int p_cells) {
		return p_at > 0 ? (p_at < p_cells - 1 ? int(p_at) : p_cells - 1) : 0;
	};
	const Vector2 from = (p_rect.position - origin) * scale;
	const Vector2 to = (p_rect.position + p_rect.size - origin) * scale;
	r_x_from = cell(from.x, COLUMNS);
	r_x_to = cell(to.x, COLUMNS);
	r_y_from = cell(from.y, ROWS);
	r_y_to = cell(to.y, ROWS);
}

void LightGrid::build(const RendererCanvasRender::Light *p_lights) {
	count = 0;
	tests = 0;
	Rect2 bounds;
	for (const RendererCanvasRender::Light *light = p_lights; light && count < MAX_LIGHTS; light = light->next_ptr) {
		if (light->render_index_cache < 0) {
			continue;
		}
		bounds = count == 0 ? light->rect_cache : bounds.merge(light->rect_cache);
		lights[count++] = light;
	}
	if (!is_active()) {
		return;
	}

	words = (count + 63) / 64;
	origin = bounds.position;
	scale = Vector2(bounds.size.x > 0 ? real_t(COLUMNS) / bounds.size.x : 0, bounds.size.y > 0 ? real_t(ROWS) / bounds.size.y : 0);
	memset(cells, 0, sizeof(cells));
	for (uint32_t i = 0; i < count; i++) {
		int x_from, x_to, y_from, y_to;
		_cell_range(lights[i]->rect_cache, x_from, x_to, y_from, y_to);
		for (int y = y_from; y <= y_to; y++) {
			for (int x = x_from; x <= x_to; x++) {
				cells[y * COLUMNS + x][i / 64] |= uint64_t(1) << (i % 64);
			}
		}
	}
}

uint32_t LightGrid::gather(const Rect2 &p_rect, const RendererCanvasRender::Light **r_lights) const {
	int x_from, x_to, y_from, y_to;
	_cell_range(p_rect, x_from, x_to, y_from, y_to);
	// An item over so many cells that reading them costs more than testing every light.
	if (uint32_t((x_to - x_from + 1) * (y_to - y_from + 1)) * words >= count) {
		memcpy(r_lights, lights, count * sizeof(lights[0]));
		return count;
	}

	uint64_t near[MASK_WORDS] = {};
	for (int y = y_from; y <= y_to; y++) {
		for (int x = x_from; x <= x_to; x++) {
			for (uint32_t w = 0; w < words; w++) {
				near[w] |= cells[y * COLUMNS + x][w];
			}
		}
	}

	uint32_t found = 0;
	for (uint32_t w = 0; w < words; w++) {
		uint32_t i = w * 64;
		for (uint64_t bits = near[w]; bits; bits >>= 1, i++) {
			if (bits & 1) {
				r_lights[found++] = lights[i];
			}
		}
	}
	return found;
}

static _FORCE_INLINE_ bool _light_reaches(const RendererCanvasRender::Item *p_item, const RendererCanvasRender::Light *p_light) {
	return p_light->render_index_cache >= 0 && p_item->light_mask & p_light->item_mask && p_item->z_final >= p_light->z_min && p_item->z_final <= p_light->z_max && p_item->global_rect_cache.intersects(p_light->rect_cache);
}

bool item_has_light(const RendererCanvasRender::Item *p_item, const RendererCanvasRender::Light *p_lights, LightGrid *p_grid) {
	if (p_grid && p_grid->is_active()) {
		const RendererCanvasRender::Light *near[LightGrid::MAX_LIGHTS];
		const uint32_t near_count = p_grid->gather(p_item->global_rect_cache, near);
		for (uint32_t i = 0; i < near_count; i++) {
			p_grid->tests++;
			if (_light_reaches(p_item, near[i])) {
				return true;
			}
		}
		return false;
	}
	for (const RendererCanvasRender::Light *light = p_lights; light; light = light->next_ptr) {
		if (p_grid) {
			p_grid->tests++;
		}
		if (_light_reaches(p_item, light)) {
			return true;
		}
	}
	return false;
}

uint32_t select_item_lights(const RendererCanvasRender::Item *p_item, RendererCanvasRender::Light *p_lights, LightSelection p_selection, uint32_t p_max_lights, uint8_t *r_render_index, uint16_t &r_shadow_mask, uint32_t &r_candidates, LightGrid *p_grid) {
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

	const auto test = [&](const Light *p_light) {
		if (_light_reaches(p_item, p_light)) {
			candidates_total++;
			if (candidate_count < MAX_CANDIDATES) {
				candidates[candidate_count++] = p_light;
			}
		}
	};
	if (p_grid && p_grid->is_active()) {
		const Light *near[LightGrid::MAX_LIGHTS];
		const uint32_t near_count = p_grid->gather(p_item->global_rect_cache, near);
		p_grid->tests += near_count;
		for (uint32_t i = 0; i < near_count; i++) {
			test(near[i]);
		}
	} else {
		for (const Light *light = p_lights; light; light = light->next_ptr) {
			if (p_grid) {
				p_grid->tests++;
			}
			test(light);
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

// Puts a light (by its render index) in a tile's list, or, when the list is full, in place of its least important light if this one matters more.
static void _tile_add(uint32_t *r_tile, uint32_t p_light, const float *p_importance, uint32_t &r_dropped) {
	uint32_t count = r_tile[0];
	if (count < TILED_MAX_LIGHTS_PER_TILE) {
		uint32_t &word = r_tile[1 + (count >> 2)];
		word |= p_light << ((count & 3) * 8);
		r_tile[0] = count + 1;
		return;
	}
	r_dropped++;
	uint32_t weakest = 0;
	float weakest_importance = 3.4e38f;
	for (uint32_t i = 0; i < TILED_MAX_LIGHTS_PER_TILE; i++) {
		uint32_t light = (r_tile[1 + (i >> 2)] >> ((i & 3) * 8)) & 0xFF;
		if (p_importance[light] < weakest_importance) {
			weakest_importance = p_importance[light];
			weakest = i;
		}
	}
	if (p_importance[p_light] > weakest_importance) {
		uint32_t &word = r_tile[1 + (weakest >> 2)];
		word = (word & ~(0xFFu << ((weakest & 3) * 8))) | (p_light << ((weakest & 3) * 8));
	}
}

void TileItemRange::add(const RendererCanvasRender::Item *p_item) {
	light_mask_and &= uint32_t(p_item->light_mask);
	z_min = MIN(z_min, p_item->z_final);
	z_max = MAX(z_max, p_item->z_final);
}

void build_tile_lists(const RendererCanvasRender::Light *p_lights, const Size2i &p_target_size, const TileItemRange &p_items, TileLists &r_lists) {
	typedef RendererCanvasRender::Light Light;
	TileLists &lists = r_lists;
	lists.dropped = 0;
	lists.lights = 0;
	lists.tile_size = TILED_TILE_SIZE;
	const int width = MAX(p_target_size.x, 1);
	const int height = MAX(p_target_size.y, 1);
	while (uint64_t((width + lists.tile_size - 1) / lists.tile_size) * uint64_t((height + lists.tile_size - 1) / lists.tile_size) > uint64_t(TILED_MAX_TILES)) {
		lists.tile_size *= 2;
	}
	lists.tiles_x = (width + lists.tile_size - 1) / lists.tile_size;
	lists.tiles_y = (height + lists.tile_size - 1) / lists.tile_size;
	const uint32_t tile_count = lists.tiles_x * lists.tiles_y;
	lists.words.resize(TILED_TILES_BASE + size_t(tile_count) * TILED_TILE_STRIDE);
	memset(lists.words.ptr(), 0, lists.words.size() * sizeof(uint32_t));
	uint32_t *words = lists.words.ptr();
	words[0] = lists.tiles_x;
	words[1] = lists.tiles_y;
	const float inv_tile = 1.0f / float(lists.tile_size);
	memcpy(&words[2], &inv_tile, sizeof(float));

	float importance[TILED_MAX_LIGHTS] = {};
	bool items_all_pass = true;
	for (const Light *light = p_lights; light; light = light->next_ptr) {
		const int index = light->render_index_cache;
		if (index < 0 || index >= TILED_MAX_LIGHTS) {
			continue;
		}
		lists.lights++;
		// Every item has all the bits of the AND of the masks and a z within the range, so a light that takes those takes every item.
		items_all_pass = items_all_pass && (uint32_t(light->item_mask) & p_items.light_mask_and) != 0 && (uint32_t(light->item_shadow_mask) & p_items.light_mask_and) != 0 && light->z_min <= p_items.z_min && light->z_max >= p_items.z_max;
		uint32_t *info = &words[TILED_LIGHT_INFO_BASE + 4 * index];
		info[0] = uint32_t(light->item_mask);
		info[1] = uint32_t(light->item_shadow_mask);
		info[2] = uint32_t(light->z_min);
		info[3] = uint32_t(light->z_max);

		// The corners of the light's texture, in tiles.
		const Vector2 corner[4] = {
			light->light_shader_xform.xform(Vector2(0, 0)) * inv_tile,
			light->light_shader_xform.xform(Vector2(1, 0)) * inv_tile,
			light->light_shader_xform.xform(Vector2(1, 1)) * inv_tile,
			light->light_shader_xform.xform(Vector2(0, 1)) * inv_tile,
		};
		bool finite = true;
		for (int i = 0; i < 4; i++) {
			finite = finite && Math::is_finite(corner[i].x) && Math::is_finite(corner[i].y);
		}
		if (!finite) {
			continue;
		}
		float min_y = corner[0].y, max_y = corner[0].y;
		for (int i = 1; i < 4; i++) {
			min_y = MIN(min_y, corner[i].y);
			max_y = MAX(max_y, corner[i].y);
		}
		const float area = Math::abs((corner[1] - corner[0]).cross(corner[3] - corner[0])) * float(lists.tile_size) * float(lists.tile_size);
		importance[index] = Math::abs(light->energy) * MAX(MAX(light->color.r, light->color.g), light->color.b) * area;
		if (max_y < 0.0f || min_y >= float(lists.tiles_y)) {
			continue;
		}
		const int row_begin = CLAMP(int(Math::floor(MAX(min_y, 0.0f))), 0, int(lists.tiles_y) - 1);
		const int row_end = CLAMP(int(Math::floor(MIN(max_y, float(lists.tiles_y)))), 0, int(lists.tiles_y) - 1);
		for (int row = row_begin; row <= row_end; row++) {
			// The part of the (convex) quad in this row of tiles, as the extremes of its edges clipped to the row.
			const float lo = float(row), hi = float(row + 1);
			float min_x = 3.4e38f, max_x = -3.4e38f;
			for (int e = 0; e < 4; e++) {
				const Vector2 &a = corner[e];
				const Vector2 &b = corner[(e + 1) & 3];
				if (MAX(a.y, b.y) < lo || MIN(a.y, b.y) > hi) {
					continue;
				}
				float t0 = 0.0f, t1 = 1.0f;
				if (Math::abs(b.y - a.y) > 1e-6f) {
					float ta = (lo - a.y) / (b.y - a.y);
					float tb = (hi - a.y) / (b.y - a.y);
					if (ta > tb) {
						SWAP(ta, tb);
					}
					t0 = MAX(ta, 0.0f);
					t1 = MIN(tb, 1.0f);
					if (t0 > t1) {
						continue;
					}
				}
				const float x0 = a.x + (b.x - a.x) * t0;
				const float x1 = a.x + (b.x - a.x) * t1;
				min_x = MIN(min_x, MIN(x0, x1));
				max_x = MAX(max_x, MAX(x0, x1));
			}
			if (max_x < min_x || max_x < 0.0f || min_x >= float(lists.tiles_x)) {
				continue;
			}
			const int col_begin = CLAMP(int(Math::floor(MAX(min_x, 0.0f))), 0, int(lists.tiles_x) - 1);
			const int col_end = CLAMP(int(Math::floor(MIN(max_x, float(lists.tiles_x)))), 0, int(lists.tiles_x) - 1);
			for (int col = col_begin; col <= col_end; col++) {
				_tile_add(&words[TILED_TILES_BASE + size_t(row * lists.tiles_x + col) * TILED_TILE_STRIDE], uint32_t(index), importance, lists.dropped);
			}
		}
	}
	lists.item_checks = !items_all_pass;
}

void FrameState::warn_tiled_lights_unsupported() {
	if (settings.tiled_lights && !warned_tiled_unsupported) {
		warned_tiled_unsupported = true;
		WARN_PRINT("2D lighting: rendering/2d/lighting/tiled_lights is on, but the Compatibility renderer does not support tiled lights. It keeps drawing at most 15 lights per canvas item. Use Forward+ or Mobile (or the web export) for tiled lights.");
	}
}

void FrameState::note_tile_overflow(uint32_t p_pairs) {
	lights_dropped += p_pairs;
	if (!warned_tile_limit) {
		warned_tile_limit = true;
		WARN_PRINT(vformat("2D lighting: a screen tile is reached by more than %d lights, so the least important ones are not drawn there (tiled lights hold at most %d per %d pixel tile). Shown once; the count of dropped lights per frame, summed over the tiles, is RenderingServer.RENDERING_INFO_CANVAS_LIGHTS_DROPPED_IN_FRAME.", int(TILED_MAX_LIGHTS_PER_TILE), int(TILED_MAX_LIGHTS_PER_TILE), int(TILED_TILE_SIZE)));
	}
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
