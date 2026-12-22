/**************************************************************************/
/*  lighting_environment_2d.h                                             */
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

#include "scene/main/node.h"
#include "scene/resources/texture.h"

// Scene-wide 2D lighting settings (webgpu_site/LIGHTING_2D_DESIGN.md §6.4, board task 543), like WorldEnvironment is for 3D:
// one per viewport, the first in tree order wins. CanvasModulate stays the plain ambient colour; this node adds what needs the
// whole picture: ambient occlusion from the canvas SDF and volumetric beams, and later global illumination and tiled lights.
class LightingEnvironment2D : public Node {
	GDCLASS(LightingEnvironment2D, Node);

public:
	// Sent to the lights that draw a volumetric beam in the viewport (see PointLight2D) when its active environment changes.
	enum {
		NOTIFICATION_ACTIVE_ENVIRONMENT_CHANGED = 2120,
	};

	// What a beam needs of the active environment: the dust that makes it read as haze.
	struct Dust {
		RID texture;
		float strength = 0.0f;
		float scale = 256.0f;
		Vector2 speed;
	};

private:
	bool ambient_occlusion_enabled = false;
	float ambient_occlusion_radius = 48.0f;
	float ambient_occlusion_intensity = 0.6f;
	float ambient_occlusion_power = 1.0f;

	bool gi_enabled = false;
	float gi_bounce_strength = 1.0f;
	int gi_item_mask = 1;

	bool volumetric_enabled = false;
	Ref<Texture2D> volumetric_dust_texture;
	float volumetric_dust_strength = 0.5f;
	float volumetric_dust_scale = 256.0f;
	Vector2 volumetric_dust_speed = Vector2(12, 4);

	StringName _get_group_name() const;
	Dictionary _get_settings() const;
	void _update_current();
	void _changed();
	void _dust_texture_changed();

protected:
	void _notification(int p_what);
	static void _bind_methods();

public:
	// The environment a node's viewport uses (the first of the viewport's, in tree order), or null.
	static LightingEnvironment2D *get_active(const Node *p_node);
	// Group of the nodes that draw beams in the viewport of p_node: they get NOTIFICATION_ACTIVE_ENVIRONMENT_CHANGED.
	static StringName get_beam_group_name(const Node *p_node);
	Dust get_dust() const;

	void set_ambient_occlusion_enabled(bool p_enabled);
	bool is_ambient_occlusion_enabled() const;
	void set_ambient_occlusion_radius(float p_radius);
	float get_ambient_occlusion_radius() const;
	void set_ambient_occlusion_intensity(float p_intensity);
	float get_ambient_occlusion_intensity() const;
	void set_ambient_occlusion_power(float p_power);
	float get_ambient_occlusion_power() const;

	void set_gi_enabled(bool p_enabled);
	bool is_gi_enabled() const;
	void set_gi_bounce_strength(float p_strength);
	float get_gi_bounce_strength() const;
	void set_gi_item_mask(int p_mask);
	int get_gi_item_mask() const;

	void set_volumetric_enabled(bool p_enabled);
	bool is_volumetric_enabled() const;
	void set_volumetric_dust_texture(const Ref<Texture2D> &p_texture);
	Ref<Texture2D> get_volumetric_dust_texture() const;
	void set_volumetric_dust_strength(float p_strength);
	float get_volumetric_dust_strength() const;
	void set_volumetric_dust_scale(float p_scale);
	float get_volumetric_dust_scale() const;
	void set_volumetric_dust_speed(const Vector2 &p_speed);
	Vector2 get_volumetric_dust_speed() const;

	PackedStringArray get_configuration_warnings() const override;

	LightingEnvironment2D();
};
