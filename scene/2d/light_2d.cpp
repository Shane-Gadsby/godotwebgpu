/**************************************************************************/
/*  light_2d.cpp                                                          */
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

#include "light_2d.h"

#include "core/config/engine.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "scene/2d/light_beam_2d.h"
#include "scene/2d/lighting_environment_2d.h"
#include "scene/main/scene_tree.h"
#include "servers/rendering/rendering_server.h"

void Light2D::owner_changed_notify() {
	// For cases where owner changes _after_ entering tree (as example, editor editing).
	_update_light_visibility();
}

void Light2D::_update_light_visibility() {
	if (!is_inside_tree()) {
		return;
	}

	bool editor_ok = true;

#ifdef TOOLS_ENABLED
	if (editor_only) {
		if (!Engine::get_singleton()->is_editor_hint()) {
			editor_ok = false;
		} else {
			editor_ok = (get_tree()->get_edited_scene_root() && (this == get_tree()->get_edited_scene_root() || get_owner() == get_tree()->get_edited_scene_root()));
		}
	}
#else
	if (editor_only) {
		editor_ok = false;
	}
#endif // TOOLS_ENABLED

	RS::get_singleton()->canvas_light_set_enabled(canvas_light, enabled && is_visible_in_tree() && editor_ok);
}

void Light2D::set_enabled(bool p_enabled) {
	enabled = p_enabled;
	_update_light_visibility();
}

bool Light2D::is_enabled() const {
	return enabled;
}

void Light2D::set_editor_only(bool p_editor_only) {
	editor_only = p_editor_only;
	_update_light_visibility();
}

bool Light2D::is_editor_only() const {
	return editor_only;
}

void Light2D::set_color(const Color &p_color) {
	color = p_color;
	RS::get_singleton()->canvas_light_set_color(canvas_light, color);
}

Color Light2D::get_color() const {
	return color;
}

void Light2D::set_height(real_t p_height) {
	height = p_height;
	RS::get_singleton()->canvas_light_set_height(canvas_light, height);
}

real_t Light2D::get_height() const {
	return height;
}

void Light2D::set_energy(real_t p_energy) {
	energy = p_energy;
	RS::get_singleton()->canvas_light_set_energy(canvas_light, energy);
}

real_t Light2D::get_energy() const {
	return energy;
}

void Light2D::set_z_range_min(int p_min_z) {
	z_min = p_min_z;
	RS::get_singleton()->canvas_light_set_z_range(canvas_light, z_min, z_max);
}

int Light2D::get_z_range_min() const {
	return z_min;
}

void Light2D::set_z_range_max(int p_max_z) {
	z_max = p_max_z;
	RS::get_singleton()->canvas_light_set_z_range(canvas_light, z_min, z_max);
}

int Light2D::get_z_range_max() const {
	return z_max;
}

void Light2D::set_layer_range_min(int p_min_layer) {
	layer_min = p_min_layer;
	RS::get_singleton()->canvas_light_set_layer_range(canvas_light, layer_min, layer_max);
}

int Light2D::get_layer_range_min() const {
	return layer_min;
}

void Light2D::set_layer_range_max(int p_max_layer) {
	layer_max = p_max_layer;
	RS::get_singleton()->canvas_light_set_layer_range(canvas_light, layer_min, layer_max);
}

int Light2D::get_layer_range_max() const {
	return layer_max;
}

void Light2D::set_item_cull_mask(int p_mask) {
	item_mask = p_mask;
	RS::get_singleton()->canvas_light_set_item_cull_mask(canvas_light, item_mask);
}

int Light2D::get_item_cull_mask() const {
	return item_mask;
}

void Light2D::set_item_shadow_cull_mask(int p_mask) {
	item_shadow_mask = p_mask;
	RS::get_singleton()->canvas_light_set_item_shadow_cull_mask(canvas_light, item_shadow_mask);
}

int Light2D::get_item_shadow_cull_mask() const {
	return item_shadow_mask;
}

void Light2D::set_shadow_enabled(bool p_enabled) {
	shadow = p_enabled;
	RS::get_singleton()->canvas_light_set_shadow_enabled(canvas_light, shadow);
}

bool Light2D::is_shadow_enabled() const {
	return shadow;
}

void Light2D::set_shadow_filter(ShadowFilter p_filter) {
	ERR_FAIL_INDEX(p_filter, SHADOW_FILTER_MAX);
	shadow_filter = p_filter;
	RS::get_singleton()->canvas_light_set_shadow_filter(canvas_light, RSE::CanvasLightShadowFilter(p_filter));
	notify_property_list_changed();
}

Light2D::ShadowFilter Light2D::get_shadow_filter() const {
	return shadow_filter;
}

void Light2D::set_shadow_color(const Color &p_shadow_color) {
	shadow_color = p_shadow_color;
	RS::get_singleton()->canvas_light_set_shadow_color(canvas_light, shadow_color);
}

Color Light2D::get_shadow_color() const {
	return shadow_color;
}

void Light2D::set_blend_mode(BlendMode p_mode) {
	blend_mode = p_mode;
	RS::get_singleton()->canvas_light_set_blend_mode(_get_light(), RSE::CanvasLightBlendMode(p_mode));
}

Light2D::BlendMode Light2D::get_blend_mode() const {
	return blend_mode;
}

void Light2D::_physics_interpolated_changed() {
	RenderingServer::get_singleton()->canvas_light_set_interpolated(canvas_light, is_physics_interpolated());
}

void Light2D::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_ENTER_CANVAS: {
			RS::get_singleton()->canvas_light_attach_to_canvas(canvas_light, get_canvas());
			_update_light_visibility();
		} break;

		case NOTIFICATION_TRANSFORM_CHANGED: {
			RS::get_singleton()->canvas_light_set_transform(canvas_light, get_global_transform());
		} break;

		case NOTIFICATION_VISIBILITY_CHANGED: {
			_update_light_visibility();
		} break;

		case NOTIFICATION_RESET_PHYSICS_INTERPOLATION: {
			if (is_visible_in_tree() && is_physics_interpolated_and_enabled()) {
				// Explicitly make sure the transform is up to date in RenderingServer before
				// resetting. This is necessary because NOTIFICATION_TRANSFORM_CHANGED
				// is normally deferred, and a client change to transform will not always be sent
				// before the reset, so we need to guarantee this.
				RS::get_singleton()->canvas_light_set_transform(canvas_light, get_global_transform());
				RS::get_singleton()->canvas_light_reset_physics_interpolation(canvas_light);
			}
		} break;

		case NOTIFICATION_EXIT_CANVAS: {
			RS::get_singleton()->canvas_light_attach_to_canvas(canvas_light, RID());
			_update_light_visibility();
		} break;
	}
}

void Light2D::set_shadow_smooth(real_t p_amount) {
	shadow_smooth = p_amount;
	RS::get_singleton()->canvas_light_set_shadow_smooth(canvas_light, shadow_smooth);
}

real_t Light2D::get_shadow_smooth() const {
	return shadow_smooth;
}

void Light2D::set_gi_contribute(bool p_enable) {
	gi_contribute = p_enable;
	RS::get_singleton()->canvas_light_set_gi_contribute(canvas_light, gi_contribute);
}

bool Light2D::is_gi_contribute() const {
	return gi_contribute;
}

void Light2D::set_shadow_source_size(real_t p_size) {
	ERR_FAIL_COND(p_size < 0);
	shadow_source_size = p_size;
	RS::get_singleton()->canvas_light_set_shadow_source(canvas_light, shadow_source_size, shadow_softness_max);
}

real_t Light2D::get_shadow_source_size() const {
	return shadow_source_size;
}

void Light2D::set_shadow_softness_max(real_t p_max) {
	ERR_FAIL_COND(p_max < 0);
	shadow_softness_max = p_max;
	RS::get_singleton()->canvas_light_set_shadow_source(canvas_light, shadow_source_size, shadow_softness_max);
}

real_t Light2D::get_shadow_softness_max() const {
	return shadow_softness_max;
}

void Light2D::_validate_property(PropertyInfo &p_property) const {
	if (!Engine::get_singleton()->is_editor_hint()) {
		return;
	}
	if (shadow && p_property.name == "shadow_filter_smooth" && (shadow_filter == SHADOW_FILTER_NONE || shadow_filter == SHADOW_FILTER_CONTACT)) {
		p_property.usage = PROPERTY_USAGE_NO_EDITOR;
	}
	if (p_property.name == "gi_contribute" && Object::cast_to<DirectionalLight2D>(this)) {
		// A directional light has no shape in the 2D global illumination capture.
		p_property.usage = PROPERTY_USAGE_NO_EDITOR;
	}
	if ((p_property.name == "shadow_source_size" || p_property.name == "shadow_softness_max") && shadow_filter != SHADOW_FILTER_CONTACT) {
		p_property.usage = PROPERTY_USAGE_NO_EDITOR;
	}
}

void Light2D::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_enabled", "enabled"), &Light2D::set_enabled);
	ClassDB::bind_method(D_METHOD("is_enabled"), &Light2D::is_enabled);

	ClassDB::bind_method(D_METHOD("set_editor_only", "editor_only"), &Light2D::set_editor_only);
	ClassDB::bind_method(D_METHOD("is_editor_only"), &Light2D::is_editor_only);

	ClassDB::bind_method(D_METHOD("set_color", "color"), &Light2D::set_color);
	ClassDB::bind_method(D_METHOD("get_color"), &Light2D::get_color);

	ClassDB::bind_method(D_METHOD("set_energy", "energy"), &Light2D::set_energy);
	ClassDB::bind_method(D_METHOD("get_energy"), &Light2D::get_energy);

	ClassDB::bind_method(D_METHOD("set_z_range_min", "z"), &Light2D::set_z_range_min);
	ClassDB::bind_method(D_METHOD("get_z_range_min"), &Light2D::get_z_range_min);

	ClassDB::bind_method(D_METHOD("set_z_range_max", "z"), &Light2D::set_z_range_max);
	ClassDB::bind_method(D_METHOD("get_z_range_max"), &Light2D::get_z_range_max);

	ClassDB::bind_method(D_METHOD("set_layer_range_min", "layer"), &Light2D::set_layer_range_min);
	ClassDB::bind_method(D_METHOD("get_layer_range_min"), &Light2D::get_layer_range_min);

	ClassDB::bind_method(D_METHOD("set_layer_range_max", "layer"), &Light2D::set_layer_range_max);
	ClassDB::bind_method(D_METHOD("get_layer_range_max"), &Light2D::get_layer_range_max);

	ClassDB::bind_method(D_METHOD("set_item_cull_mask", "item_cull_mask"), &Light2D::set_item_cull_mask);
	ClassDB::bind_method(D_METHOD("get_item_cull_mask"), &Light2D::get_item_cull_mask);

	ClassDB::bind_method(D_METHOD("set_item_shadow_cull_mask", "item_shadow_cull_mask"), &Light2D::set_item_shadow_cull_mask);
	ClassDB::bind_method(D_METHOD("get_item_shadow_cull_mask"), &Light2D::get_item_shadow_cull_mask);

	ClassDB::bind_method(D_METHOD("set_shadow_enabled", "enabled"), &Light2D::set_shadow_enabled);
	ClassDB::bind_method(D_METHOD("is_shadow_enabled"), &Light2D::is_shadow_enabled);

	ClassDB::bind_method(D_METHOD("set_shadow_smooth", "smooth"), &Light2D::set_shadow_smooth);
	ClassDB::bind_method(D_METHOD("get_shadow_smooth"), &Light2D::get_shadow_smooth);

	ClassDB::bind_method(D_METHOD("set_gi_contribute", "enable"), &Light2D::set_gi_contribute);
	ClassDB::bind_method(D_METHOD("is_gi_contribute"), &Light2D::is_gi_contribute);

	ClassDB::bind_method(D_METHOD("set_shadow_source_size", "size"), &Light2D::set_shadow_source_size);
	ClassDB::bind_method(D_METHOD("get_shadow_source_size"), &Light2D::get_shadow_source_size);

	ClassDB::bind_method(D_METHOD("set_shadow_softness_max", "softness_max"), &Light2D::set_shadow_softness_max);
	ClassDB::bind_method(D_METHOD("get_shadow_softness_max"), &Light2D::get_shadow_softness_max);

	ClassDB::bind_method(D_METHOD("set_shadow_filter", "filter"), &Light2D::set_shadow_filter);
	ClassDB::bind_method(D_METHOD("get_shadow_filter"), &Light2D::get_shadow_filter);

	ClassDB::bind_method(D_METHOD("set_shadow_color", "shadow_color"), &Light2D::set_shadow_color);
	ClassDB::bind_method(D_METHOD("get_shadow_color"), &Light2D::get_shadow_color);

	ClassDB::bind_method(D_METHOD("set_blend_mode", "mode"), &Light2D::set_blend_mode);
	ClassDB::bind_method(D_METHOD("get_blend_mode"), &Light2D::get_blend_mode);

	ClassDB::bind_method(D_METHOD("set_height", "height"), &Light2D::set_height);
	ClassDB::bind_method(D_METHOD("get_height"), &Light2D::get_height);

	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "enabled"), "set_enabled", "is_enabled");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "editor_only"), "set_editor_only", "is_editor_only");
	ADD_PROPERTY(PropertyInfo(Variant::COLOR, "color"), "set_color", "get_color");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "energy", PROPERTY_HINT_RANGE, "0,16,0.01,or_greater"), "set_energy", "get_energy");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "blend_mode", PROPERTY_HINT_ENUM, "Add,Subtract,Mix,Lighten"), "set_blend_mode", "get_blend_mode");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "gi_contribute"), "set_gi_contribute", "is_gi_contribute");

	ADD_GROUP("Range", "range_");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "range_z_min", PROPERTY_HINT_RANGE, itos(RSE::CANVAS_ITEM_Z_MIN) + "," + itos(RSE::CANVAS_ITEM_Z_MAX) + ",1"), "set_z_range_min", "get_z_range_min");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "range_z_max", PROPERTY_HINT_RANGE, itos(RSE::CANVAS_ITEM_Z_MIN) + "," + itos(RSE::CANVAS_ITEM_Z_MAX) + ",1"), "set_z_range_max", "get_z_range_max");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "range_layer_min", PROPERTY_HINT_RANGE, itos(RSE::CANVAS_LAYER_MIN) + "," + itos(RSE::CANVAS_LAYER_MAX) + ",1"), "set_layer_range_min", "get_layer_range_min");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "range_layer_max", PROPERTY_HINT_RANGE, itos(RSE::CANVAS_LAYER_MIN) + "," + itos(RSE::CANVAS_LAYER_MAX) + ",1"), "set_layer_range_max", "get_layer_range_max");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "range_item_cull_mask", PROPERTY_HINT_LAYERS_2D_RENDER), "set_item_cull_mask", "get_item_cull_mask");

	ADD_GROUP("Shadow", "shadow_");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "shadow_enabled", PROPERTY_HINT_GROUP_ENABLE), "set_shadow_enabled", "is_shadow_enabled");
	ADD_PROPERTY(PropertyInfo(Variant::COLOR, "shadow_color"), "set_shadow_color", "get_shadow_color");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "shadow_filter", PROPERTY_HINT_ENUM, "None (Fast),PCF5 (Average),PCF13 (Slow),Contact Hardening (Soft)"), "set_shadow_filter", "get_shadow_filter");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "shadow_filter_smooth", PROPERTY_HINT_RANGE, "0,64,0.1"), "set_shadow_smooth", "get_shadow_smooth");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "shadow_source_size", PROPERTY_HINT_RANGE, "0,256,0.1,or_greater,suffix:px"), "set_shadow_source_size", "get_shadow_source_size");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "shadow_softness_max", PROPERTY_HINT_RANGE, "0,256,0.1,or_greater,suffix:px"), "set_shadow_softness_max", "get_shadow_softness_max");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "shadow_item_cull_mask", PROPERTY_HINT_LAYERS_2D_RENDER), "set_item_shadow_cull_mask", "get_item_shadow_cull_mask");

	BIND_ENUM_CONSTANT(SHADOW_FILTER_NONE);
	BIND_ENUM_CONSTANT(SHADOW_FILTER_PCF5);
	BIND_ENUM_CONSTANT(SHADOW_FILTER_PCF13);
	BIND_ENUM_CONSTANT(SHADOW_FILTER_CONTACT);

	BIND_ENUM_CONSTANT(BLEND_MODE_ADD);
	BIND_ENUM_CONSTANT(BLEND_MODE_SUB);
	BIND_ENUM_CONSTANT(BLEND_MODE_MIX);
	BIND_ENUM_CONSTANT(BLEND_MODE_LIGHTEN);
}

Light2D::Light2D() {
	canvas_light = RenderingServer::get_singleton()->canvas_light_create();
	set_notify_transform(true);
}

Light2D::~Light2D() {
	ERR_FAIL_NULL(RenderingServer::get_singleton());
	RenderingServer::get_singleton()->free_rid(canvas_light);
}

//////////////////////////////

#ifdef DEBUG_ENABLED
Dictionary PointLight2D::_edit_get_state() const {
	Dictionary state = Node2D::_edit_get_state();
	state["offset"] = get_texture_offset();
	return state;
}

void PointLight2D::_edit_set_state(const Dictionary &p_state) {
	Node2D::_edit_set_state(p_state);
	set_texture_offset(p_state["offset"]);
}

void PointLight2D::_edit_set_pivot(const Point2 &p_pivot) {
	set_position(get_transform().xform(p_pivot));
	set_texture_offset(get_texture_offset() - p_pivot);
}

Point2 PointLight2D::_edit_get_pivot() const {
	return Vector2();
}

bool PointLight2D::_edit_use_pivot() const {
	return true;
}

Rect2 PointLight2D::_edit_get_rect() const {
	return _get_texture_rect();
}

bool PointLight2D::_edit_use_rect() const {
	return texture.is_valid() || shape != SHAPE_TEXTURE;
}
#endif // DEBUG_ENABLED

Node2D::LayoutContent PointLight2D::_get_layout_content(Rect2 &r_rect) const {
	r_rect = get_anchorable_rect();
	return LAYOUT_CONTENT_SCALED;
}

Rect2 PointLight2D::get_anchorable_rect() const {
	return _get_texture_rect();
}

Rect2 PointLight2D::_get_texture_rect() const {
	if (shape != SHAPE_TEXTURE) {
		_ensure_layout();
		const Size2 s = Size2(layout.spec.width, layout.spec.height) * layout.scale;
		return Rect2(texture_offset + layout.shift - s / 2.0, s);
	}

	if (texture.is_null()) {
		return Rect2();
	}

	Size2 s = texture->get_size() * _scale;
	return Rect2(texture_offset - s / 2.0, s);
}

Rect2 PointLight2D::get_light_rect() const {
	return _get_texture_rect();
}

void PointLight2D::set_texture(const Ref<Texture2D> &p_texture) {
	texture = p_texture;
	if (texture.is_valid()) {
#ifdef DEBUG_ENABLED
		if (
				p_texture->is_class("AnimatedTexture") ||
				p_texture->is_class("AtlasTexture") ||
				p_texture->is_class("CameraTexture") ||
				p_texture->is_class("CanvasTexture") ||
				p_texture->is_class("MeshTexture") ||
				p_texture->is_class("Texture2DRD") ||
				p_texture->is_class("ViewportTexture")) {
			WARN_PRINT(vformat("%s cannot be used as a PointLight2D texture (%s). As a workaround, assign the value returned by %s's `get_image()` instead.", p_texture->get_class(), get_path(), p_texture->get_class()));
		}
#endif

		if (shape == SHAPE_TEXTURE) {
			RS::get_singleton()->canvas_light_set_texture(_get_light(), texture->get_rid());
		}
	} else if (shape == SHAPE_TEXTURE) {
		RS::get_singleton()->canvas_light_set_texture(_get_light(), RID());
	}

	_update_beam();
	update_configuration_warnings();
}

Ref<Texture2D> PointLight2D::get_texture() const {
	return texture;
}

void PointLight2D::_apply_offset() {
	if (shape == SHAPE_TEXTURE) {
		RS::get_singleton()->canvas_light_set_texture_offset(_get_light(), texture_offset);
	} else {
		_shape_changed();
	}
}

void PointLight2D::set_texture_offset(const Vector2 &p_offset) {
	texture_offset = p_offset;
	_apply_offset();
	_update_beam();
	_layout_content_changed();
}

Vector2 PointLight2D::get_texture_offset() const {
	return texture_offset;
}

// The beam of this light (board task 543): an item as big as the light's texture, drawn by the renderer with this light alone.
void PointLight2D::_update_beam() {
	// A shaped light makes its own texture (task 540), so only a texture-shaped light can lack one.
	if (volumetric_intensity <= 0.0 || (shape == SHAPE_TEXTURE && texture.is_null())) {
		if (beam) {
			memdelete(beam);
			beam = nullptr;
		}
		return;
	}
	if (!beam) {
		beam = memnew(LightBeam2D(get_canvas_item(), _get_light()));
	}
	beam->set_rect(_get_texture_rect());
	beam->set_intensity(volumetric_intensity);
	beam->set_use_energy(volumetric_use_energy);
	LightingEnvironment2D *environment = LightingEnvironment2D::get_active(this);
	beam->set_dust(environment ? environment->get_dust() : LightingEnvironment2D::Dust());
}

// Lights with a beam hear about the viewport's environment changing (its dust).
void PointLight2D::_update_beam_group(bool p_member) {
	if (!is_inside_tree()) {
		return;
	}
	StringName group = LightingEnvironment2D::get_beam_group_name(this);
	if (p_member && !is_in_group(group)) {
		add_to_group(group);
	} else if (!p_member && is_in_group(group)) {
		remove_from_group(group);
	}
}

void PointLight2D::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_ENTER_TREE: {
			if (shape != SHAPE_TEXTURE) {
				_update_shape(); // Also places the beam over the shape.
			}
			_update_beam_group(volumetric_intensity > 0.0);
			_update_beam();
		} break;

		case NOTIFICATION_EXIT_TREE: {
			_update_beam_group(false);
		} break;

		case LightingEnvironment2D::NOTIFICATION_ACTIVE_ENVIRONMENT_CHANGED: {
			_update_beam();
		} break;
	}
}

void PointLight2D::set_volumetric_intensity(real_t p_intensity) {
	volumetric_intensity = MAX(0.0, p_intensity);
	_update_beam_group(volumetric_intensity > 0.0);
	_update_beam();
}

real_t PointLight2D::get_volumetric_intensity() const {
	return volumetric_intensity;
}

void PointLight2D::set_volumetric_use_energy(bool p_use_energy) {
	volumetric_use_energy = p_use_energy;
	_update_beam();
}

bool PointLight2D::get_volumetric_use_energy() const {
	return volumetric_use_energy;
}

PackedStringArray PointLight2D::get_configuration_warnings() const {
	PackedStringArray warnings = Light2D::get_configuration_warnings();

	if (shape == SHAPE_TEXTURE && texture.is_null()) {
		warnings.push_back(RTR("A texture with the shape of the light must be supplied to the \"Texture\" property."));
	}
	if (shape == SHAPE_POLYGON && polygon.size() < 3) {
		warnings.push_back(RTR("A polygon light needs at least three points in its \"Polygon\" property, or it lights nothing."));
	}

	return warnings;
}

void PointLight2D::set_texture_scale(real_t p_scale) {
	_scale = p_scale;
	// Avoid having 0 scale values, can lead to errors in physics and rendering.
	if (_scale == 0) {
		_scale = CMP_EPSILON;
	}
	if (shape == SHAPE_TEXTURE) {
		RS::get_singleton()->canvas_light_set_texture_scale(_get_light(), _scale);
	}
	_update_beam();
	_layout_content_changed();
}

real_t PointLight2D::get_texture_scale() const {
	return _scale;
}

// Shapes.

Light2DShapeTexture::Params PointLight2D::get_shape_params() const {
	Light2DShapeTexture::Params params;
	switch (shape) {
		case SHAPE_SPOT: {
			params.kind = Light2DShapeTexture::KIND_SPOT;
		} break;
		case SHAPE_RECT: {
			params.kind = Light2DShapeTexture::KIND_RECT;
		} break;
		case SHAPE_LINE: {
			params.kind = Light2DShapeTexture::KIND_LINE;
		} break;
		case SHAPE_POLYGON: {
			params.kind = Light2DShapeTexture::KIND_POLYGON;
		} break;
		default: {
			params.kind = Light2DShapeTexture::KIND_RADIAL;
		} break;
	}
	params.radius = radius;
	params.inner_radius = inner_radius;
	params.cone_angle = cone_angle;
	params.cone_inner_angle = cone_inner_angle;
	params.size = shape_size;
	params.corner_radius = corner_radius;
	params.falloff_distance = falloff_distance;
	params.length = length;
	params.width = width;
	params.polygon = polygon;
	params.falloff = falloff;
	// Just under 256 and 512: the renderer packs light textures into an atlas whose width is a power of two after a 32 pixel
	// border per texture, so 256 texels cost the memory of a 512 wide atlas (about four times) and 224 fit in a 256 one.
	static const int caps[] = { 128, 224, 480 };
	params.max_texels = caps[CLAMP((int)texture_size, 0, 2)];
	return params;
}

void PointLight2D::_ensure_layout() const {
	if (!layout_valid) {
		layout = Light2DShapeTexture::compute_layout(get_shape_params());
		layout_valid = true;
	}
}

void PointLight2D::_release_shape_texture() {
	if (shape_texture.is_valid()) {
		shape_texture.unref();
		Light2DShapeTexture::release(shape_texture_spec);
	}
}

void PointLight2D::_update_shape() {
	shape_update_queued = false;
	RS *rs = RS::get_singleton();
	if (shape == SHAPE_TEXTURE) {
		rs->canvas_light_set_texture(_get_light(), texture.is_valid() ? texture->get_rid() : RID());
		rs->canvas_light_set_texture_scale(_get_light(), _scale);
		rs->canvas_light_set_texture_offset(_get_light(), texture_offset);
		_release_shape_texture(); // After the light has let go of it.
		_update_beam();
		return;
	}

	_ensure_layout();
	Ref<ImageTexture> previous = shape_texture;
	const Light2DShapeTexture::Spec previous_spec = shape_texture_spec;
	if (shape_texture.is_null() || !(shape_texture_spec == layout.spec)) {
		shape_texture = Light2DShapeTexture::acquire(layout.spec);
		shape_texture_spec = layout.spec;
	} else {
		previous = Ref<ImageTexture>();
	}
	rs->canvas_light_set_texture(_get_light(), shape_texture->get_rid());
	rs->canvas_light_set_texture_scale(_get_light(), layout.scale);
	rs->canvas_light_set_texture_offset(_get_light(), texture_offset + layout.shift);
	if (previous.is_valid()) {
		previous.unref();
		Light2DShapeTexture::release(previous_spec); // After the light has let go of it.
	}
	_update_beam(); // The beam covers the shape's rect.
}

// Called by every setter of what the texture depends on. The texture is made once, at the end of the frame or when the node enters
// the tree, so a scene that sets six properties in a row makes one texture, and so does a handle drag.
void PointLight2D::_shape_changed() {
	layout_valid = false;
	if (shape == SHAPE_TEXTURE) {
		return;
	}
	if (!shape_update_queued) {
		shape_update_queued = true;
		callable_mp(this, &PointLight2D::_update_shape).call_deferred();
	}
	_layout_content_changed();
}

void PointLight2D::_falloff_changed() {
	_shape_changed();
}

Ref<Texture2D> PointLight2D::get_shape_texture() {
	if (shape == SHAPE_TEXTURE) {
		return Ref<Texture2D>();
	}
	_update_shape();
	return shape_texture;
}

void PointLight2D::set_shape(Shape p_shape) {
	if (shape == p_shape) {
		return;
	}
	shape = p_shape;
	layout_valid = false;
	if (shape == SHAPE_TEXTURE) {
		_update_shape(); // Back to the texture property, as it was.
	} else {
		_shape_changed();
		if (is_inside_tree()) {
			_update_shape();
		}
	}
	notify_property_list_changed();
	update_configuration_warnings();
	_layout_content_changed();
}

PointLight2D::Shape PointLight2D::get_shape() const {
	return shape;
}

#define LIGHT_SHAPE_SETTER(m_name, m_type, m_member, m_clamp) \
	void PointLight2D::set_##m_name(m_type p_value) { \
		p_value = m_clamp; \
		if (m_member == p_value) { \
			return; \
		} \
		m_member = p_value; \
		_shape_changed(); \
	} \
	m_type PointLight2D::get_##m_name() const { \
		return m_member; \
	}

LIGHT_SHAPE_SETTER(radius, real_t, radius, MAX(p_value, (real_t)0))
LIGHT_SHAPE_SETTER(inner_radius, real_t, inner_radius, MAX(p_value, (real_t)0))
LIGHT_SHAPE_SETTER(cone_angle, real_t, cone_angle, CLAMP(p_value, (real_t)0, (real_t)360))
LIGHT_SHAPE_SETTER(cone_inner_angle, real_t, cone_inner_angle, CLAMP(p_value, (real_t)0, (real_t)360))
LIGHT_SHAPE_SETTER(corner_radius, real_t, corner_radius, MAX(p_value, (real_t)0))
LIGHT_SHAPE_SETTER(falloff_distance, real_t, falloff_distance, MAX(p_value, (real_t)0))
LIGHT_SHAPE_SETTER(length, real_t, length, MAX(p_value, (real_t)0))
LIGHT_SHAPE_SETTER(width, real_t, width, MAX(p_value, (real_t)0))
LIGHT_SHAPE_SETTER(texture_size, PointLight2D::TextureSize, texture_size, p_value)

#undef LIGHT_SHAPE_SETTER

void PointLight2D::set_size(const Size2 &p_size) {
	const Size2 size = p_size.max(Size2());
	if (shape_size == size) {
		return;
	}
	shape_size = size;
	_shape_changed();
}

Size2 PointLight2D::get_size() const {
	return shape_size;
}

void PointLight2D::set_polygon(const Vector<Vector2> &p_polygon) {
	if (polygon == p_polygon) {
		return;
	}
	polygon = p_polygon;
	_shape_changed();
	if (shape == SHAPE_POLYGON) {
		update_configuration_warnings();
	}
}

Vector<Vector2> PointLight2D::get_polygon() const {
	return polygon;
}

void PointLight2D::set_falloff(const Ref<Curve> &p_curve) {
	if (falloff == p_curve) {
		return;
	}
	if (falloff.is_valid()) {
		falloff->disconnect_changed(callable_mp(this, &PointLight2D::_falloff_changed));
	}
	falloff = p_curve;
	if (falloff.is_valid()) {
		falloff->connect_changed(callable_mp(this, &PointLight2D::_falloff_changed));
	}
	_shape_changed();
}

Ref<Curve> PointLight2D::get_falloff() const {
	return falloff;
}

void PointLight2D::_validate_property(PropertyInfo &p_property) const {
	const String &name = p_property.name;
	bool shown = true;
	if (name == "texture" || name == "texture_scale") {
		shown = shape == SHAPE_TEXTURE;
	} else if (name == "radius" || name == "inner_radius") {
		shown = shape == SHAPE_RADIAL || shape == SHAPE_SPOT;
	} else if (name == "cone_angle" || name == "cone_inner_angle") {
		shown = shape == SHAPE_SPOT;
	} else if (name == "size" || name == "corner_radius") {
		shown = shape == SHAPE_RECT;
	} else if (name == "falloff_distance") {
		shown = shape == SHAPE_RECT || shape == SHAPE_POLYGON;
	} else if (name == "polygon") {
		shown = shape == SHAPE_POLYGON;
	} else if (name == "length" || name == "width") {
		shown = shape == SHAPE_LINE;
	} else if (name == "falloff" || name == "texture_size") {
		shown = shape != SHAPE_TEXTURE;
	}
	if (!shown) {
		p_property.usage = PROPERTY_USAGE_NO_EDITOR;
	}
}

#ifndef DISABLE_DEPRECATED
bool PointLight2D::_set(const StringName &p_name, const Variant &p_value) {
	if (p_name == "mode" && p_value.is_num()) { // Compatibility with Godot 3.x.
		set_blend_mode((BlendMode)(int)p_value);
		return true;
	}

	return false;
}
#endif // DISABLE_DEPRECATED

void PointLight2D::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_texture", "texture"), &PointLight2D::set_texture);
	ClassDB::bind_method(D_METHOD("get_texture"), &PointLight2D::get_texture);

	ClassDB::bind_method(D_METHOD("set_texture_offset", "texture_offset"), &PointLight2D::set_texture_offset);
	ClassDB::bind_method(D_METHOD("get_texture_offset"), &PointLight2D::get_texture_offset);

	ClassDB::bind_method(D_METHOD("set_texture_scale", "texture_scale"), &PointLight2D::set_texture_scale);
	ClassDB::bind_method(D_METHOD("get_texture_scale"), &PointLight2D::get_texture_scale);

	ClassDB::bind_method(D_METHOD("set_shape", "shape"), &PointLight2D::set_shape);
	ClassDB::bind_method(D_METHOD("get_shape"), &PointLight2D::get_shape);

	ClassDB::bind_method(D_METHOD("set_radius", "radius"), &PointLight2D::set_radius);
	ClassDB::bind_method(D_METHOD("get_radius"), &PointLight2D::get_radius);

	ClassDB::bind_method(D_METHOD("set_inner_radius", "inner_radius"), &PointLight2D::set_inner_radius);
	ClassDB::bind_method(D_METHOD("get_inner_radius"), &PointLight2D::get_inner_radius);

	ClassDB::bind_method(D_METHOD("set_cone_angle", "cone_angle"), &PointLight2D::set_cone_angle);
	ClassDB::bind_method(D_METHOD("get_cone_angle"), &PointLight2D::get_cone_angle);

	ClassDB::bind_method(D_METHOD("set_cone_inner_angle", "cone_inner_angle"), &PointLight2D::set_cone_inner_angle);
	ClassDB::bind_method(D_METHOD("get_cone_inner_angle"), &PointLight2D::get_cone_inner_angle);

	ClassDB::bind_method(D_METHOD("set_size", "size"), &PointLight2D::set_size);
	ClassDB::bind_method(D_METHOD("get_size"), &PointLight2D::get_size);

	ClassDB::bind_method(D_METHOD("set_corner_radius", "corner_radius"), &PointLight2D::set_corner_radius);
	ClassDB::bind_method(D_METHOD("get_corner_radius"), &PointLight2D::get_corner_radius);

	ClassDB::bind_method(D_METHOD("set_falloff_distance", "falloff_distance"), &PointLight2D::set_falloff_distance);
	ClassDB::bind_method(D_METHOD("get_falloff_distance"), &PointLight2D::get_falloff_distance);

	ClassDB::bind_method(D_METHOD("set_polygon", "polygon"), &PointLight2D::set_polygon);
	ClassDB::bind_method(D_METHOD("get_polygon"), &PointLight2D::get_polygon);

	ClassDB::bind_method(D_METHOD("set_length", "length"), &PointLight2D::set_length);
	ClassDB::bind_method(D_METHOD("get_length"), &PointLight2D::get_length);

	ClassDB::bind_method(D_METHOD("set_width", "width"), &PointLight2D::set_width);
	ClassDB::bind_method(D_METHOD("get_width"), &PointLight2D::get_width);

	ClassDB::bind_method(D_METHOD("set_falloff", "falloff"), &PointLight2D::set_falloff);
	ClassDB::bind_method(D_METHOD("get_falloff"), &PointLight2D::get_falloff);

	ClassDB::bind_method(D_METHOD("set_texture_size", "texture_size"), &PointLight2D::set_texture_size);
	ClassDB::bind_method(D_METHOD("get_texture_size"), &PointLight2D::get_texture_size);

	ClassDB::bind_method(D_METHOD("get_shape_texture"), &PointLight2D::get_shape_texture);

	ADD_PROPERTY(PropertyInfo(Variant::INT, "shape", PROPERTY_HINT_ENUM, "Texture,Radial,Spot,Rect,Line,Polygon"), "set_shape", "get_shape");
	// Only allow texture types that display correctly.
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "texture", PROPERTY_HINT_RESOURCE_TYPE, "Texture2D,-AnimatedTexture,-AtlasTexture,-CameraTexture,-CanvasTexture,-MeshTexture,-Texture2DRD,-ViewportTexture"), "set_texture", "get_texture");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "radius", PROPERTY_HINT_RANGE, "0,4096,0.1,or_greater,suffix:px"), "set_radius", "get_radius");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "inner_radius", PROPERTY_HINT_RANGE, "0,4096,0.1,or_greater,suffix:px"), "set_inner_radius", "get_inner_radius");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "cone_angle", PROPERTY_HINT_RANGE, "0,360,0.1,degrees"), "set_cone_angle", "get_cone_angle");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "cone_inner_angle", PROPERTY_HINT_RANGE, "0,360,0.1,degrees"), "set_cone_inner_angle", "get_cone_inner_angle");
	ADD_PROPERTY(PropertyInfo(Variant::VECTOR2, "size", PROPERTY_HINT_NONE, "suffix:px"), "set_size", "get_size");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "corner_radius", PROPERTY_HINT_RANGE, "0,4096,0.1,or_greater,suffix:px"), "set_corner_radius", "get_corner_radius");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "falloff_distance", PROPERTY_HINT_RANGE, "0,4096,0.1,or_greater,suffix:px"), "set_falloff_distance", "get_falloff_distance");
	ADD_PROPERTY(PropertyInfo(Variant::PACKED_VECTOR2_ARRAY, "polygon"), "set_polygon", "get_polygon");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "length", PROPERTY_HINT_RANGE, "0,8192,0.1,or_greater,suffix:px"), "set_length", "get_length");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "width", PROPERTY_HINT_RANGE, "0,4096,0.1,or_greater,suffix:px"), "set_width", "get_width");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "falloff", PROPERTY_HINT_RESOURCE_TYPE, "Curve"), "set_falloff", "get_falloff");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "texture_size", PROPERTY_HINT_ENUM, "Low (128),Medium (224),High (480)"), "set_texture_size", "get_texture_size");
	ADD_PROPERTY(PropertyInfo(Variant::VECTOR2, "offset", PROPERTY_HINT_NONE, "suffix:px"), "set_texture_offset", "get_texture_offset");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "texture_scale", PROPERTY_HINT_RANGE, "0.01,50,0.01"), "set_texture_scale", "get_texture_scale");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "height", PROPERTY_HINT_RANGE, "0,1024,1,or_greater,suffix:px"), "set_height", "get_height");

	ClassDB::bind_method(D_METHOD("set_volumetric_intensity", "intensity"), &PointLight2D::set_volumetric_intensity);
	ClassDB::bind_method(D_METHOD("get_volumetric_intensity"), &PointLight2D::get_volumetric_intensity);

	ClassDB::bind_method(D_METHOD("set_volumetric_use_energy", "use_energy"), &PointLight2D::set_volumetric_use_energy);
	ClassDB::bind_method(D_METHOD("get_volumetric_use_energy"), &PointLight2D::get_volumetric_use_energy);

	ADD_GROUP("Volumetric", "volumetric_");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "volumetric_intensity", PROPERTY_HINT_RANGE, "0,8,0.01,or_greater"), "set_volumetric_intensity", "get_volumetric_intensity");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "volumetric_use_energy"), "set_volumetric_use_energy", "get_volumetric_use_energy");

	BIND_ENUM_CONSTANT(SHAPE_TEXTURE);
	BIND_ENUM_CONSTANT(SHAPE_RADIAL);
	BIND_ENUM_CONSTANT(SHAPE_SPOT);
	BIND_ENUM_CONSTANT(SHAPE_RECT);
	BIND_ENUM_CONSTANT(SHAPE_LINE);
	BIND_ENUM_CONSTANT(SHAPE_POLYGON);

	BIND_ENUM_CONSTANT(TEXTURE_SIZE_LOW);
	BIND_ENUM_CONSTANT(TEXTURE_SIZE_MEDIUM);
	BIND_ENUM_CONSTANT(TEXTURE_SIZE_HIGH);
}

PointLight2D::PointLight2D() {
	RS::get_singleton()->canvas_light_set_mode(_get_light(), RSE::CANVAS_LIGHT_MODE_POINT);
	set_hide_clip_children(true);
}

PointLight2D::~PointLight2D() {
	if (beam) {
		memdelete(beam);
	}
	if (shape_texture.is_valid() && RS::get_singleton()) {
		RS::get_singleton()->canvas_light_set_texture(_get_light(), RID());
	}
	_release_shape_texture();
}

//////////

void DirectionalLight2D::set_max_distance(real_t p_distance) {
	max_distance = p_distance;
	RS::get_singleton()->canvas_light_set_directional_distance(_get_light(), max_distance);
}

real_t DirectionalLight2D::get_max_distance() const {
	return max_distance;
}

void DirectionalLight2D::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_max_distance", "pixels"), &DirectionalLight2D::set_max_distance);
	ClassDB::bind_method(D_METHOD("get_max_distance"), &DirectionalLight2D::get_max_distance);

	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "height", PROPERTY_HINT_RANGE, "0,1,0.01"), "set_height", "get_height");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "max_distance", PROPERTY_HINT_RANGE, "0,16384.0,1.0,or_greater,suffix:px"), "set_max_distance", "get_max_distance");
}

DirectionalLight2D::DirectionalLight2D() {
	RS::get_singleton()->canvas_light_set_mode(_get_light(), RSE::CANVAS_LIGHT_MODE_DIRECTIONAL);
	set_max_distance(max_distance); // Update RenderingServer.
	set_hide_clip_children(true);
}
