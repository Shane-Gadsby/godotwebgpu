/**************************************************************************/
/*  canvas_lighting_2d.h                                                  */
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

#include "core/templates/local_vector.h"
#include "servers/rendering/renderer_canvas_render.h"
#include "servers/rendering/rendering_server_types.h"

// The fork's 2D lighting additions that both canvas renderers (RendererCanvasRenderRD and RasterizerCanvasGLES3) share
// (webgpu_site/LIGHTING_2D_DESIGN.md, phases 0 and 1; board task 538): which lights an item uses when more reach it than
// it can hold, the project settings that choose between today's behavior and the fixed one, which directional lights an
// item answers to, and the count of lights an item lost. Every setting defaults to what Godot did before, except the
// choice of lights past the per-item cap, which only changes scenes that were already dropping lights.
namespace CanvasLighting2D {

enum {
	// An item draws at most this many positional lights (the instance data holds 15 indices of 8 bits and a 4 bit count).
	MAX_ITEM_LIGHTS = 15,
	MAX_DIRECTIONAL_LIGHTS = 8,
	// The 8 bits above the 15th light's index in InstanceData.lights[3] say which directional lights the item does NOT
	// answer to (inverted, so a zeroed instance keeps every directional light on, as before).
	DIRECTIONAL_EXCLUDE_SHIFT = 24,
	// Bit of the canvas state's flags: lights blend independently of their order (see canvas.glsl).
	STATE_FLAG_ORDER_INDEPENDENT_BLEND = 1 << 1,

	// Tiled lights (phase 11, board task 546): the layout of the tile list buffer canvas.glsl reads (canvas_uniforms_inc.glsl,
	// tiled_lights), in 32 bit words.
	TILED_TILE_SIZE = 16, // pixels
	TILED_MAX_LIGHTS_PER_TILE = 64,
	TILED_TILE_STRIDE = 1 + TILED_MAX_LIGHTS_PER_TILE / 4, // a count, then the lights' render indices, 4 to a word
	TILED_MAX_LIGHTS = 256, // lights in one render (MAX_LIGHTS_PER_RENDER)
	TILED_LIGHT_INFO_BASE = 4,
	TILED_TILES_BASE = TILED_LIGHT_INFO_BASE + 4 * TILED_MAX_LIGHTS,
	TILED_MAX_TILES = 65536, // past this the tiles get larger, so the buffer stays under 4.5 MiB
	// Bit of InstanceData.flags: the item takes its lights from the tile list.
	INSTANCE_FLAG_TILED = 1 << 29,
};

enum LightSelection {
	LIGHT_SELECTION_IMPORTANCE, // the strongest lights that reach the item win
	LIGHT_SELECTION_LIST_ORDER, // the first lights in the canvas's light list win (Godot's behavior up to 4.8)
};

struct Settings {
	LightSelection light_selection = LIGHT_SELECTION_IMPORTANCE;
	bool order_independent_blend = false;
	bool directional_item_mask = false;
	bool tiled_lights = false; // lights come from a per-tile list, with no per-item limit (Forward+ and Mobile only)
};

// Registers rendering/2d/lighting/* (called where the other rendering/2d settings are).
void register_project_settings();
Settings read_settings();

// The positional lights of one canvas, binned over a grid, so that an item tests only the lights near it instead of all of
// them (task 904). The choice of lights is the same either way.
class LightGrid {
public:
	enum {
		COLUMNS = 16,
		ROWS = 9,
		MIN_LIGHTS = 9, // fewer are all tested
		MAX_LIGHTS = 256, // lights in one render
		MASK_WORDS = MAX_LIGHTS / 64,
	};

	uint32_t tests = 0; // lights tested against items since build()

	// Takes the lights that have a render index, in the order of the list, and bins their rectangles.
	void build(const RendererCanvasRender::Light *p_lights);
	bool is_active() const { return count >= MIN_LIGHTS; }
	// The lights whose rectangle can touch p_rect, in the order of the list. r_lights holds MAX_LIGHTS.
	uint32_t gather(const Rect2 &p_rect, const RendererCanvasRender::Light **r_lights) const;

private:
	const RendererCanvasRender::Light *lights[MAX_LIGHTS] = {};
	uint64_t cells[COLUMNS * ROWS][MASK_WORDS] = {};
	uint32_t count = 0;
	uint32_t words = 0;
	Vector2 origin;
	Vector2 scale;

	void _cell_range(const Rect2 &p_rect, int &r_x_from, int &r_x_to, int &r_y_from, int &r_y_to) const;
};

// Which lights, among those that reach the item, it uses. r_render_index holds their indices into the render's light array
// in the order of the canvas's light list, r_shadow_mask has bit n set when the n-th of them casts a shadow on the item.
// r_candidates is how many lights reached the item, so r_candidates - the returned count were dropped.
// With p_grid, built from p_lights, only the lights near the item are tested.
uint32_t select_item_lights(const RendererCanvasRender::Item *p_item, RendererCanvasRender::Light *p_lights, LightSelection p_selection, uint32_t p_max_lights, uint8_t *r_render_index, uint16_t &r_shadow_mask, uint32_t &r_candidates, LightGrid *p_grid = nullptr);

// Whether any light of the render reaches the item, for tiled lights, where the shader picks the lights itself.
bool item_has_light(const RendererCanvasRender::Item *p_item, const RendererCanvasRender::Light *p_lights, LightGrid *p_grid = nullptr);

// Contact-hardening shadows (phase 3, board task 541): a light with SHADOW_FILTER_CONTACT grows its penumbra with the gap between
// the occluder and the lit surface, from its source size (the light's radius, in the light's local units).
// A directional light has no such filter (its shadow is one orthographic strip with no distance to the source), PCF13 stands in.
RSE::CanvasLightShadowFilter effective_shadow_filter(const RendererCanvasRender::Light *p_light, bool p_directional);
// What LightUniform::shadow_pixel_size holds for such a light. The kernel spacing it holds for the other filters is of no use to
// this one (it reads the atlas's texel size from the canvas state), so the field carries the two floats instead, as the bits of
// packHalf2x16(source size, largest penumbra half width); the shaders read it back with unpackHalf2x16(floatBitsToUint(...)).
float pack_contact_shadow_params(const RendererCanvasRender::Light *p_light);

// Tiled lights: the screen is cut into square tiles of TILED_TILE_SIZE pixels (larger when there would be too many), and each
// tile lists the lights that touch it, at most TILED_MAX_LIGHTS_PER_TILE (the most important ones when more do).
struct TileLists {
	LocalVector<uint32_t> words; // the buffer canvas.glsl reads, header first
	uint32_t tiles_x = 0;
	uint32_t tiles_y = 0;
	uint32_t tile_size = TILED_TILE_SIZE;
	uint32_t dropped = 0; // (light, tile) pairs that did not fit
	uint32_t lights = 0;
	bool item_checks = false; // some light can refuse some item of the render: the shader must check each (see TileItemRange)
};
// What the items a set of tile lists is read by have in common: the AND of their light masks (and so of their shadow masks too), and
// their lowest and highest z. When every light accepts every item that has those, TileLists::item_checks is false and the shader
// does not check each light against its item.
struct TileItemRange {
	uint32_t light_mask_and = 0xFFFFFFFFu;
	int z_min = INT32_MAX;
	int z_max = INT32_MIN;
	void add(const RendererCanvasRender::Item *p_item);
};
// Builds the lists for the positional lights of one render (p_lights holds the lights with their render index, and the
// transform from their texture to the render target's pixels), for a render target of p_target_size pixels, read by the items of p_items.
void build_tile_lists(const RendererCanvasRender::Light *p_lights, const Size2i &p_target_size, const TileItemRange &p_items, TileLists &r_lists);

// Per canvas render: settings, the directional lights' item masks, and what was dropped.
struct FrameState {
	Settings settings;

	// Start of a canvas render: reads the settings and clears the counts.
	void begin();
	// Once the directional lights have their render indices: remembers their item masks.
	void set_directional_lights(RendererCanvasRender::Light *p_directional_lights);
	// The bits to OR into InstanceData.lights[3] (already shifted).
	uint32_t directional_exclude_bits(const RendererCanvasRender::Item *p_item) const;
	// An item reached p_candidates lights and drew p_used of them (call when p_used < p_candidates).
	void note_dropped(const RendererCanvasRender::Item *p_item, uint32_t p_candidates, uint32_t p_used);
	// For a renderer without tiled lights (Compatibility): warns once when the project setting is on and does nothing else.
	void warn_tiled_lights_unsupported();
	// Lights a tile could not hold (see TileLists), added to the dropped count.
	void note_tile_overflow(uint32_t p_pairs);
	// A light that is over the per-render limit and does nothing.
	void note_render_limit(uint32_t p_lights);
	// Adds the frame's counts to the viewport's render info.
	void end(RenderingServerTypes::RenderInfo *r_render_info);

private:
	uint32_t directional_count = 0;
	int directional_item_mask[MAX_DIRECTIONAL_LIGHTS] = {};
	uint32_t lights_dropped = 0;
	bool warned_item_limit = false;
	bool warned_render_limit = false;
	bool warned_tile_limit = false;
	bool warned_tiled_unsupported = false;
};

} // namespace CanvasLighting2D
