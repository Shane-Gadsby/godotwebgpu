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
};

enum LightSelection {
	LIGHT_SELECTION_IMPORTANCE, // the strongest lights that reach the item win
	LIGHT_SELECTION_LIST_ORDER, // the first lights in the canvas's light list win (Godot's behavior up to 4.8)
};

struct Settings {
	LightSelection light_selection = LIGHT_SELECTION_IMPORTANCE;
	bool order_independent_blend = false;
	bool directional_item_mask = false;
};

// Registers rendering/2d/lighting/* (called where the other rendering/2d settings are).
void register_project_settings();
Settings read_settings();

// Which lights, among those that reach the item, it uses. r_render_index holds their indices into the render's light array
// in the order of the canvas's light list, r_shadow_mask has bit n set when the n-th of them casts a shadow on the item.
// r_candidates is how many lights reached the item, so r_candidates - the returned count were dropped.
uint32_t select_item_lights(const RendererCanvasRender::Item *p_item, RendererCanvasRender::Light *p_lights, LightSelection p_selection, uint32_t p_max_lights, uint8_t *r_render_index, uint16_t &r_shadow_mask, uint32_t &r_candidates);

// Contact-hardening shadows (phase 3, board task 541): a light with SHADOW_FILTER_CONTACT grows its penumbra with the gap between
// the occluder and the lit surface, from its source size (the light's radius, in the light's local units).
// A directional light has no such filter (its shadow is one orthographic strip with no distance to the source), PCF13 stands in.
RSE::CanvasLightShadowFilter effective_shadow_filter(const RendererCanvasRender::Light *p_light, bool p_directional);
// What LightUniform::shadow_pixel_size holds for such a light. The kernel spacing it holds for the other filters is of no use to
// this one (it reads the atlas's texel size from the canvas state), so the field carries the two floats instead, as the bits of
// packHalf2x16(source size, largest penumbra half width); the shaders read it back with unpackHalf2x16(floatBitsToUint(...)).
float pack_contact_shadow_params(const RendererCanvasRender::Light *p_light);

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
};

} // namespace CanvasLighting2D
