/**************************************************************************/
/*  light_beam_2d.cpp                                                     */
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

#include "light_beam_2d.h"

#include "servers/rendering/rendering_server.h"

RID LightBeam2D::shader;

// The light function returns the light the beam's light would add to a black surface, so the item adds exactly that to the
// picture (blend_add), alpha included: a shaped light (PointLight2D.shape) carries its falloff in the texture's alpha. The dust
// is a scrolling texture that dims it. COLOR is black and opaque: the surface has no colour of its own.
static const char *beam_shader_code = R"(
shader_type canvas_item;
render_mode blend_add;

uniform float intensity = 1.0;
uniform bool use_energy = false;
uniform vec2 rect_size = vec2(256.0);
uniform sampler2D dust_texture : hint_default_white, repeat_enable, filter_linear;
uniform float dust_strength = 0.0;
uniform float dust_scale = 256.0;
uniform vec2 dust_speed = vec2(0.0);

void fragment() {
	COLOR = vec4(0.0, 0.0, 0.0, 1.0);
}

void light() {
	float dust = 1.0;
	if (dust_strength > 0.0) {
		vec2 p = (UV * rect_size + TIME * dust_speed) / dust_scale;
		dust = mix(1.0, clamp(texture(dust_texture, p).r * 2.0, 0.0, 2.0), dust_strength);
	}
	// LIGHT_ENERGY is the light's own energy, read each frame, so a beam that uses it follows the light as it changes.
	float energy = use_energy ? LIGHT_ENERGY : 1.0;
	LIGHT = vec4(LIGHT_COLOR.rgb * (intensity * energy * dust), LIGHT_COLOR.a);
	SHADOW_MODULATE = vec4(0.0);
}
)";

void LightBeam2D::set_rect(const Rect2 &p_rect) {
	if (rect == p_rect) {
		return;
	}
	rect = p_rect;
	RenderingServer *rs = RenderingServer::get_singleton();
	rs->canvas_item_clear(item);
	rs->canvas_item_add_rect(item, rect, Color(1, 1, 1, 1));
	rs->material_set_param(material, "rect_size", rect.size);
}

void LightBeam2D::set_intensity(float p_intensity) {
	RenderingServer::get_singleton()->material_set_param(material, "intensity", p_intensity);
}

void LightBeam2D::set_use_energy(bool p_use_energy) {
	use_energy = p_use_energy;
	RenderingServer::get_singleton()->material_set_param(material, "use_energy", p_use_energy);
}

void LightBeam2D::set_dust(const LightingEnvironment2D::Dust &p_dust) {
	RenderingServer *rs = RenderingServer::get_singleton();
	rs->material_set_param(material, "dust_texture", p_dust.texture.is_valid() ? Variant(p_dust.texture) : Variant());
	rs->material_set_param(material, "dust_strength", p_dust.strength);
	rs->material_set_param(material, "dust_scale", p_dust.scale);
	rs->material_set_param(material, "dust_speed", p_dust.speed);
}

const char *LightBeam2D::get_shader_code() {
	return beam_shader_code;
}

LightBeam2D::LightBeam2D(RID p_parent_item, RID p_light) {
	RenderingServer *rs = RenderingServer::get_singleton();
	if (shader.is_null()) {
		shader = rs->shader_create();
		rs->shader_set_code(shader, beam_shader_code);
	}
	material = rs->material_create();
	rs->material_set_shader(material, shader);

	item = rs->canvas_item_create();
	rs->canvas_item_set_parent(item, p_parent_item);
	rs->canvas_item_set_material(item, material);
	rs->canvas_item_set_light_beam(item, p_light);
}

LightBeam2D::~LightBeam2D() {
	RenderingServer *rs = RenderingServer::get_singleton();
	rs->free_rid(item);
	rs->free_rid(material);
}

void LightBeam2D::cleanup() {
	if (shader.is_valid()) {
		RenderingServer::get_singleton()->free_rid(shader);
		shader = RID();
	}
}
