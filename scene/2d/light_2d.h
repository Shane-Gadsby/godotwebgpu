/**************************************************************************/
/*  light_2d.h                                                            */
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

#include "scene/2d/light_2d_shape_texture.h"
#include "scene/2d/node_2d.h"
#include "scene/resources/curve.h"

class LightBeam2D;

class Light2D : public Node2D {
	GDCLASS(Light2D, Node2D);

public:
	enum ShadowFilter {
		SHADOW_FILTER_NONE,
		SHADOW_FILTER_PCF5,
		SHADOW_FILTER_PCF13,
		SHADOW_FILTER_CONTACT,
		SHADOW_FILTER_MAX
	};

	enum BlendMode {
		BLEND_MODE_ADD,
		BLEND_MODE_SUB,
		BLEND_MODE_MIX,
		BLEND_MODE_LIGHTEN,
	};

private:
	RID canvas_light;
	bool enabled = true;
	bool editor_only = false;
	bool shadow = false;
	Color color = Color(1, 1, 1);
	Color shadow_color = Color(0, 0, 0, 0);
	real_t height = 0.0;
	real_t energy = 1.0;
	int z_min = -1024;
	int z_max = 1024;
	int layer_min = 0;
	int layer_max = 0;
	int item_mask = 1;
	int item_shadow_mask = 1;
	real_t shadow_smooth = 0.0;
	real_t shadow_source_size = 0.0;
	bool gi_contribute = false;
	real_t shadow_softness_max = 64.0;
	Ref<Texture2D> texture;
	Vector2 texture_offset;
	ShadowFilter shadow_filter = SHADOW_FILTER_NONE;
	BlendMode blend_mode = BLEND_MODE_ADD;

	void _update_light_visibility();

	virtual void owner_changed_notify() override;
	virtual void _physics_interpolated_changed() override;

protected:
	_FORCE_INLINE_ RID _get_light() const { return canvas_light; }
	void _notification(int p_what);
	static void _bind_methods();
	void _validate_property(PropertyInfo &p_property) const;

public:
	void set_enabled(bool p_enabled);
	bool is_enabled() const;

	void set_editor_only(bool p_editor_only);
	bool is_editor_only() const;

	void set_color(const Color &p_color);
	Color get_color() const;

	void set_height(real_t p_height);
	real_t get_height() const;

	void set_energy(real_t p_energy);
	real_t get_energy() const;

	void set_z_range_min(int p_min_z);
	int get_z_range_min() const;

	void set_z_range_max(int p_max_z);
	int get_z_range_max() const;

	void set_layer_range_min(int p_min_layer);
	int get_layer_range_min() const;

	void set_layer_range_max(int p_max_layer);
	int get_layer_range_max() const;

	void set_item_cull_mask(int p_mask);
	int get_item_cull_mask() const;

	void set_item_shadow_cull_mask(int p_mask);
	int get_item_shadow_cull_mask() const;

	void set_shadow_enabled(bool p_enabled);
	bool is_shadow_enabled() const;

	void set_shadow_filter(ShadowFilter p_filter);
	ShadowFilter get_shadow_filter() const;

	void set_shadow_color(const Color &p_shadow_color);
	Color get_shadow_color() const;

	void set_shadow_smooth(real_t p_amount);
	real_t get_shadow_smooth() const;

	void set_gi_contribute(bool p_enable);
	bool is_gi_contribute() const;

	void set_shadow_source_size(real_t p_size);
	real_t get_shadow_source_size() const;

	void set_shadow_softness_max(real_t p_max);
	real_t get_shadow_softness_max() const;

	void set_blend_mode(BlendMode p_mode);
	BlendMode get_blend_mode() const;

	Light2D();
	~Light2D();
};

VARIANT_ENUM_CAST(Light2D::ShadowFilter);
VARIANT_ENUM_CAST(Light2D::BlendMode);

class PointLight2D : public Light2D {
	GDCLASS(PointLight2D, Light2D);

public:
	enum Shape {
		SHAPE_TEXTURE,
		SHAPE_RADIAL,
		SHAPE_SPOT,
		SHAPE_RECT,
		SHAPE_LINE,
		SHAPE_POLYGON,
	};

	enum TextureSize {
		TEXTURE_SIZE_LOW, // 128 texels along the long side, at most.
		TEXTURE_SIZE_MEDIUM, // 224.
		TEXTURE_SIZE_HIGH, // 480.
	};

private:
	real_t _scale = 1.0;
	Ref<Texture2D> texture;
	Vector2 texture_offset;

	Shape shape = SHAPE_TEXTURE;
	real_t radius = 128;
	real_t inner_radius = 0;
	real_t cone_angle = 60;
	real_t cone_inner_angle = 30;
	Size2 shape_size = Size2(160, 96);
	real_t corner_radius = 0;
	real_t falloff_distance = 32;
	real_t length = 256;
	real_t width = 32;
	Vector<Vector2> polygon = { Vector2(64, 0), Vector2(32, 56), Vector2(-32, 56), Vector2(-64, 0), Vector2(-32, -56), Vector2(32, -56) };
	Ref<Curve> falloff;
	TextureSize texture_size = TEXTURE_SIZE_MEDIUM;

	// The texture a shape makes, shared through Light2DShapeTexture's cache with every light of equal parameters.
	mutable Light2DShapeTexture::Layout layout;
	mutable bool layout_valid = false;
	Ref<ImageTexture> shape_texture;
	Light2DShapeTexture::Spec shape_texture_spec;
	bool shape_update_queued = false;

	void _shape_changed();
	void _falloff_changed();
	void _ensure_layout() const;
	void _update_shape();
	void _release_shape_texture();
	void _apply_offset();
	Rect2 _get_texture_rect() const;
	// The volumetric beam (LightingEnvironment2D, board task 543): made while the intensity is above 0 and there is a texture.
	real_t volumetric_intensity = 0.0;
	bool volumetric_use_energy = false;
	LightBeam2D *beam = nullptr;
	void _update_beam();
	void _update_beam_group(bool p_member);

protected:
	void _notification(int p_what);
#ifndef DISABLE_DEPRECATED
	bool _set(const StringName &p_name, const Variant &p_value);
#endif // DISABLE_DEPRECATED
	static void _bind_methods();
	void _validate_property(PropertyInfo &p_property) const;
	virtual LayoutContent _get_layout_content(Rect2 &r_rect) const override;

public:
#ifdef DEBUG_ENABLED
	virtual Dictionary _edit_get_state() const override;
	virtual void _edit_set_state(const Dictionary &p_state) override;

	virtual void _edit_set_pivot(const Point2 &p_pivot) override;
	virtual Point2 _edit_get_pivot() const override;
	virtual bool _edit_use_pivot() const override;

	virtual Rect2 _edit_get_rect() const override;
	virtual bool _edit_use_rect() const override;
#endif // DEBUG_ENABLED

	virtual Rect2 get_anchorable_rect() const override;

	void set_texture(const Ref<Texture2D> &p_texture);
	Ref<Texture2D> get_texture() const;

	void set_texture_offset(const Vector2 &p_offset);
	Vector2 get_texture_offset() const;

	void set_texture_scale(real_t p_scale);
	real_t get_texture_scale() const;

	void set_shape(Shape p_shape);
	Shape get_shape() const;

	void set_radius(real_t p_radius);
	real_t get_radius() const;

	void set_inner_radius(real_t p_radius);
	real_t get_inner_radius() const;

	void set_cone_angle(real_t p_degrees);
	real_t get_cone_angle() const;

	void set_cone_inner_angle(real_t p_degrees);
	real_t get_cone_inner_angle() const;

	void set_size(const Size2 &p_size);
	Size2 get_size() const;

	void set_corner_radius(real_t p_radius);
	real_t get_corner_radius() const;

	void set_falloff_distance(real_t p_distance);
	real_t get_falloff_distance() const;

	void set_length(real_t p_length);
	real_t get_length() const;

	void set_width(real_t p_width);
	real_t get_width() const;

	void set_polygon(const Vector<Vector2> &p_polygon);
	Vector<Vector2> get_polygon() const;

	void set_falloff(const Ref<Curve> &p_curve);
	Ref<Curve> get_falloff() const;

	void set_texture_size(TextureSize p_size);
	TextureSize get_texture_size() const;

	Ref<Texture2D> get_shape_texture();
	Light2DShapeTexture::Params get_shape_params() const;
	// The rectangle the light covers, in the node's local space, with the offset applied.
	Rect2 get_light_rect() const;
	void set_volumetric_intensity(real_t p_intensity);
	real_t get_volumetric_intensity() const;
	void set_volumetric_use_energy(bool p_use_energy);
	bool get_volumetric_use_energy() const;
	// The beam, if the light has one (made while the intensity is above 0): for tests.
	const LightBeam2D *get_beam() const { return beam; }

	PackedStringArray get_configuration_warnings() const override;

	PointLight2D();
	~PointLight2D();
};

VARIANT_ENUM_CAST(PointLight2D::Shape);
VARIANT_ENUM_CAST(PointLight2D::TextureSize);

class DirectionalLight2D : public Light2D {
	GDCLASS(DirectionalLight2D, Light2D);

	real_t max_distance = 10000.0;

protected:
	static void _bind_methods();

public:
	void set_max_distance(real_t p_distance);
	real_t get_max_distance() const;

	DirectionalLight2D();
};
