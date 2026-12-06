/**************************************************************************/
/*  terrain_layer.h                                                       */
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

#include "core/io/resource.h"
#include "scene/resources/texture.h"

// One surface type of a HeightmapTerrain3D (grass, rock, sand...): its textures and the rules that place it when the
// terrain paints itself from height and slope.
class TerrainLayer : public Resource {
	GDCLASS(TerrainLayer, Resource);

	Ref<Texture2D> albedo;
	Ref<Texture2D> normal;
	Ref<Texture2D> roughness_texture;
	Ref<Texture2D> height_texture;
	Color tint = Color(1, 1, 1);
	float tile_size = 4.0;
	float roughness = 1.0;
	float normal_strength = 1.0;
	float height_influence = 0.5;

	bool rule_enabled = false;
	float rule_strength = 1.0;
	float min_height = -100000.0;
	float max_height = 100000.0;
	float height_falloff = 10.0;
	float min_slope = 0.0;
	float max_slope = 90.0;
	float slope_falloff = 5.0;
	float rule_noise = 0.15;
	float rule_noise_scale = 24.0;

protected:
	static void _bind_methods();

public:
	void set_albedo(const Ref<Texture2D> &p_texture);
	Ref<Texture2D> get_albedo() const { return albedo; }
	void set_normal(const Ref<Texture2D> &p_texture);
	Ref<Texture2D> get_normal() const { return normal; }
	void set_roughness_texture(const Ref<Texture2D> &p_texture);
	Ref<Texture2D> get_roughness_texture() const { return roughness_texture; }
	void set_height_texture(const Ref<Texture2D> &p_texture);
	Ref<Texture2D> get_height_texture() const { return height_texture; }
	void set_tint(const Color &p_tint);
	Color get_tint() const { return tint; }
	void set_tile_size(float p_metres);
	float get_tile_size() const { return tile_size; }
	void set_roughness(float p_roughness);
	float get_roughness() const { return roughness; }
	void set_normal_strength(float p_strength);
	float get_normal_strength() const { return normal_strength; }
	void set_height_influence(float p_influence);
	float get_height_influence() const { return height_influence; }

	void set_rule_enabled(bool p_enabled);
	bool is_rule_enabled() const { return rule_enabled; }
	void set_rule_strength(float p_strength);
	float get_rule_strength() const { return rule_strength; }
	void set_min_height(float p_metres);
	float get_min_height() const { return min_height; }
	void set_max_height(float p_metres);
	float get_max_height() const { return max_height; }
	void set_height_falloff(float p_metres);
	float get_height_falloff() const { return height_falloff; }
	void set_min_slope(float p_degrees);
	float get_min_slope() const { return min_slope; }
	void set_max_slope(float p_degrees);
	float get_max_slope() const { return max_slope; }
	void set_slope_falloff(float p_degrees);
	float get_slope_falloff() const { return slope_falloff; }
	void set_rule_noise(float p_amount);
	float get_rule_noise() const { return rule_noise; }
	void set_rule_noise_scale(float p_metres);
	float get_rule_noise_scale() const { return rule_noise_scale; }

	// How much of this layer a point gets from its rules, 0 to 1. `p_noise` is a value in [0, 1].
	float evaluate_rule(float p_height, float p_slope_degrees, float p_noise) const;
};
