/**************************************************************************/
/*  terrain_layer.cpp                                                     */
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

#include "terrain_layer.h"

#include "core/object/class_db.h"

void TerrainLayer::set_albedo(const Ref<Texture2D> &p_texture) {
	albedo = p_texture;
	emit_changed();
}

void TerrainLayer::set_normal(const Ref<Texture2D> &p_texture) {
	normal = p_texture;
	emit_changed();
}

void TerrainLayer::set_roughness_texture(const Ref<Texture2D> &p_texture) {
	roughness_texture = p_texture;
	emit_changed();
}

void TerrainLayer::set_height_texture(const Ref<Texture2D> &p_texture) {
	height_texture = p_texture;
	emit_changed();
}

void TerrainLayer::set_tint(const Color &p_tint) {
	tint = p_tint;
	emit_changed();
}

void TerrainLayer::set_tile_size(float p_metres) {
	tile_size = MAX(p_metres, 0.01f);
	emit_changed();
}

void TerrainLayer::set_roughness(float p_roughness) {
	roughness = CLAMP(p_roughness, 0.0f, 2.0f);
	emit_changed();
}

void TerrainLayer::set_normal_strength(float p_strength) {
	normal_strength = CLAMP(p_strength, 0.0f, 4.0f);
	emit_changed();
}

void TerrainLayer::set_height_influence(float p_influence) {
	height_influence = CLAMP(p_influence, 0.0f, 2.0f);
	emit_changed();
}

void TerrainLayer::set_rule_enabled(bool p_enabled) {
	rule_enabled = p_enabled;
	emit_changed();
}

void TerrainLayer::set_rule_strength(float p_strength) {
	rule_strength = CLAMP(p_strength, 0.0f, 1.0f);
	emit_changed();
}

void TerrainLayer::set_min_height(float p_metres) {
	min_height = p_metres;
	emit_changed();
}

void TerrainLayer::set_max_height(float p_metres) {
	max_height = p_metres;
	emit_changed();
}

void TerrainLayer::set_height_falloff(float p_metres) {
	height_falloff = MAX(p_metres, 0.0f);
	emit_changed();
}

void TerrainLayer::set_min_slope(float p_degrees) {
	min_slope = CLAMP(p_degrees, 0.0f, 90.0f);
	emit_changed();
}

void TerrainLayer::set_max_slope(float p_degrees) {
	max_slope = CLAMP(p_degrees, 0.0f, 90.0f);
	emit_changed();
}

void TerrainLayer::set_slope_falloff(float p_degrees) {
	slope_falloff = MAX(p_degrees, 0.0f);
	emit_changed();
}

void TerrainLayer::set_rule_noise(float p_amount) {
	rule_noise = CLAMP(p_amount, 0.0f, 1.0f);
	emit_changed();
}

void TerrainLayer::set_rule_noise_scale(float p_metres) {
	rule_noise_scale = MAX(p_metres, 0.1f);
	emit_changed();
}

// 1 inside [p_min, p_max], falling to 0 over p_falloff outside it.
static float _band(float p_value, float p_min, float p_max, float p_falloff) {
	if (p_falloff <= 0.0f) {
		return (p_value >= p_min && p_value <= p_max) ? 1.0f : 0.0f;
	}
	const float below = CLAMP((p_value - (p_min - p_falloff)) / p_falloff, 0.0f, 1.0f);
	const float above = CLAMP(((p_max + p_falloff) - p_value) / p_falloff, 0.0f, 1.0f);
	const float t = MIN(below, above);
	return t * t * (3.0f - 2.0f * t);
}

float TerrainLayer::evaluate_rule(float p_height, float p_slope_degrees, float p_noise) const {
	if (!rule_enabled) {
		return 0.0f;
	}
	// The noise moves both bands, so a rule's edge is ragged instead of a contour line.
	const float jitter = (p_noise - 0.5f) * 2.0f * rule_noise;
	const float h = _band(p_height + jitter * MAX(height_falloff, 1.0f) * 2.0f, min_height, max_height, height_falloff);
	const float s = _band(p_slope_degrees + jitter * MAX(slope_falloff, 1.0f) * 2.0f, min_slope, max_slope, slope_falloff);
	return h * s * rule_strength;
}

void TerrainLayer::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_albedo", "texture"), &TerrainLayer::set_albedo);
	ClassDB::bind_method(D_METHOD("get_albedo"), &TerrainLayer::get_albedo);
	ClassDB::bind_method(D_METHOD("set_normal", "texture"), &TerrainLayer::set_normal);
	ClassDB::bind_method(D_METHOD("get_normal"), &TerrainLayer::get_normal);
	ClassDB::bind_method(D_METHOD("set_roughness_texture", "texture"), &TerrainLayer::set_roughness_texture);
	ClassDB::bind_method(D_METHOD("get_roughness_texture"), &TerrainLayer::get_roughness_texture);
	ClassDB::bind_method(D_METHOD("set_height_texture", "texture"), &TerrainLayer::set_height_texture);
	ClassDB::bind_method(D_METHOD("get_height_texture"), &TerrainLayer::get_height_texture);
	ClassDB::bind_method(D_METHOD("set_tint", "tint"), &TerrainLayer::set_tint);
	ClassDB::bind_method(D_METHOD("get_tint"), &TerrainLayer::get_tint);
	ClassDB::bind_method(D_METHOD("set_tile_size", "metres"), &TerrainLayer::set_tile_size);
	ClassDB::bind_method(D_METHOD("get_tile_size"), &TerrainLayer::get_tile_size);
	ClassDB::bind_method(D_METHOD("set_roughness", "roughness"), &TerrainLayer::set_roughness);
	ClassDB::bind_method(D_METHOD("get_roughness"), &TerrainLayer::get_roughness);
	ClassDB::bind_method(D_METHOD("set_normal_strength", "strength"), &TerrainLayer::set_normal_strength);
	ClassDB::bind_method(D_METHOD("get_normal_strength"), &TerrainLayer::get_normal_strength);
	ClassDB::bind_method(D_METHOD("set_height_influence", "influence"), &TerrainLayer::set_height_influence);
	ClassDB::bind_method(D_METHOD("get_height_influence"), &TerrainLayer::get_height_influence);

	ClassDB::bind_method(D_METHOD("set_rule_enabled", "enabled"), &TerrainLayer::set_rule_enabled);
	ClassDB::bind_method(D_METHOD("is_rule_enabled"), &TerrainLayer::is_rule_enabled);
	ClassDB::bind_method(D_METHOD("set_rule_strength", "strength"), &TerrainLayer::set_rule_strength);
	ClassDB::bind_method(D_METHOD("get_rule_strength"), &TerrainLayer::get_rule_strength);
	ClassDB::bind_method(D_METHOD("set_min_height", "metres"), &TerrainLayer::set_min_height);
	ClassDB::bind_method(D_METHOD("get_min_height"), &TerrainLayer::get_min_height);
	ClassDB::bind_method(D_METHOD("set_max_height", "metres"), &TerrainLayer::set_max_height);
	ClassDB::bind_method(D_METHOD("get_max_height"), &TerrainLayer::get_max_height);
	ClassDB::bind_method(D_METHOD("set_height_falloff", "metres"), &TerrainLayer::set_height_falloff);
	ClassDB::bind_method(D_METHOD("get_height_falloff"), &TerrainLayer::get_height_falloff);
	ClassDB::bind_method(D_METHOD("set_min_slope", "degrees"), &TerrainLayer::set_min_slope);
	ClassDB::bind_method(D_METHOD("get_min_slope"), &TerrainLayer::get_min_slope);
	ClassDB::bind_method(D_METHOD("set_max_slope", "degrees"), &TerrainLayer::set_max_slope);
	ClassDB::bind_method(D_METHOD("get_max_slope"), &TerrainLayer::get_max_slope);
	ClassDB::bind_method(D_METHOD("set_slope_falloff", "degrees"), &TerrainLayer::set_slope_falloff);
	ClassDB::bind_method(D_METHOD("get_slope_falloff"), &TerrainLayer::get_slope_falloff);
	ClassDB::bind_method(D_METHOD("set_rule_noise", "amount"), &TerrainLayer::set_rule_noise);
	ClassDB::bind_method(D_METHOD("get_rule_noise"), &TerrainLayer::get_rule_noise);
	ClassDB::bind_method(D_METHOD("set_rule_noise_scale", "metres"), &TerrainLayer::set_rule_noise_scale);
	ClassDB::bind_method(D_METHOD("get_rule_noise_scale"), &TerrainLayer::get_rule_noise_scale);
	ClassDB::bind_method(D_METHOD("evaluate_rule", "height", "slope_degrees", "noise"), &TerrainLayer::evaluate_rule);

	ADD_GROUP("Textures", "");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "albedo", PROPERTY_HINT_RESOURCE_TYPE, "Texture2D"), "set_albedo", "get_albedo");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "normal", PROPERTY_HINT_RESOURCE_TYPE, "Texture2D"), "set_normal", "get_normal");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "roughness_texture", PROPERTY_HINT_RESOURCE_TYPE, "Texture2D"), "set_roughness_texture", "get_roughness_texture");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "height_texture", PROPERTY_HINT_RESOURCE_TYPE, "Texture2D"), "set_height_texture", "get_height_texture");
	ADD_GROUP("Surface", "");
	ADD_PROPERTY(PropertyInfo(Variant::COLOR, "tint"), "set_tint", "get_tint");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "tile_size", PROPERTY_HINT_RANGE, "0.1,256,0.1,or_greater,suffix:m"), "set_tile_size", "get_tile_size");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "roughness", PROPERTY_HINT_RANGE, "0,2,0.01"), "set_roughness", "get_roughness");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "normal_strength", PROPERTY_HINT_RANGE, "0,4,0.01"), "set_normal_strength", "get_normal_strength");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "height_influence", PROPERTY_HINT_RANGE, "0,2,0.01"), "set_height_influence", "get_height_influence");
	ADD_GROUP("Rules", "rule_");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "rule_enabled"), "set_rule_enabled", "is_rule_enabled");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "rule_strength", PROPERTY_HINT_RANGE, "0,1,0.01"), "set_rule_strength", "get_rule_strength");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "rule_min_height", PROPERTY_HINT_RANGE, "-100000,100000,0.1,suffix:m"), "set_min_height", "get_min_height");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "rule_max_height", PROPERTY_HINT_RANGE, "-100000,100000,0.1,suffix:m"), "set_max_height", "get_max_height");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "rule_height_falloff", PROPERTY_HINT_RANGE, "0,1000,0.1,or_greater,suffix:m"), "set_height_falloff", "get_height_falloff");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "rule_min_slope", PROPERTY_HINT_RANGE, "0,90,0.1,degrees"), "set_min_slope", "get_min_slope");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "rule_max_slope", PROPERTY_HINT_RANGE, "0,90,0.1,degrees"), "set_max_slope", "get_max_slope");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "rule_slope_falloff", PROPERTY_HINT_RANGE, "0,90,0.1,degrees"), "set_slope_falloff", "get_slope_falloff");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "rule_noise", PROPERTY_HINT_RANGE, "0,1,0.01"), "set_rule_noise", "get_rule_noise");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "rule_noise_scale", PROPERTY_HINT_RANGE, "0.1,1000,0.1,or_greater,suffix:m"), "set_rule_noise_scale", "get_rule_noise_scale");
}
