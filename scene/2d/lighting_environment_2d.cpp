/**************************************************************************/
/*  lighting_environment_2d.cpp                                           */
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

#include "lighting_environment_2d.h"

#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "scene/main/scene_tree.h"
#include "scene/main/viewport.h"
#include "servers/rendering/rendering_server.h"

StringName LightingEnvironment2D::_get_group_name() const {
	return "_lighting_environment_2d_" + itos(get_viewport()->get_viewport_rid().get_id());
}

StringName LightingEnvironment2D::get_beam_group_name(const Node *p_node) {
	return "_lighting_environment_2d_beams_" + itos(p_node->get_viewport()->get_viewport_rid().get_id());
}

LightingEnvironment2D *LightingEnvironment2D::get_active(const Node *p_node) {
	if (!p_node->is_inside_tree()) {
		return nullptr;
	}
	return Object::cast_to<LightingEnvironment2D>(p_node->get_tree()->get_first_node_in_group("_lighting_environment_2d_" + itos(p_node->get_viewport()->get_viewport_rid().get_id())));
}

Dictionary LightingEnvironment2D::_get_settings() const {
	Dictionary settings;
	settings["ambient_occlusion_enabled"] = ambient_occlusion_enabled;
	settings["ambient_occlusion_radius"] = ambient_occlusion_radius;
	settings["ambient_occlusion_intensity"] = ambient_occlusion_intensity;
	settings["ambient_occlusion_power"] = ambient_occlusion_power;
	settings["volumetric_enabled"] = volumetric_enabled;
	settings["gi_enabled"] = gi_enabled;
	settings["gi_bounce_strength"] = gi_bounce_strength;
	settings["gi_item_mask"] = gi_item_mask;
	return settings;
}

LightingEnvironment2D::Dust LightingEnvironment2D::get_dust() const {
	Dust dust;
	if (volumetric_dust_texture.is_valid()) {
		dust.texture = volumetric_dust_texture->get_rid();
		dust.strength = volumetric_dust_strength;
	}
	dust.scale = volumetric_dust_scale;
	dust.speed = volumetric_dust_speed;
	return dust;
}

// The first environment in tree order is the one the viewport draws with, as WorldEnvironment does.
void LightingEnvironment2D::_update_current() {
	if (!is_inside_tree()) {
		update_configuration_warnings();
		return;
	}
	LightingEnvironment2D *first = get_active(this);
	RS::get_singleton()->viewport_set_canvas_lighting(get_viewport()->get_viewport_rid(), first ? first->_get_settings() : Dictionary());
	get_tree()->notify_group(get_beam_group_name(this), NOTIFICATION_ACTIVE_ENVIRONMENT_CHANGED);
	get_tree()->call_group_flags(SceneTree::GROUP_CALL_DEFERRED, _get_group_name(), "update_configuration_warnings");
}

void LightingEnvironment2D::_changed() {
	if (is_inside_tree()) {
		_update_current();
	} else {
		update_configuration_warnings();
	}
}

void LightingEnvironment2D::_dust_texture_changed() {
	_changed();
}

void LightingEnvironment2D::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_ENTER_TREE: {
			add_to_group(_get_group_name());
			_update_current();
		} break;

		case NOTIFICATION_EXIT_TREE: {
			remove_from_group(_get_group_name());
			_update_current();
		} break;
	}
}

void LightingEnvironment2D::set_ambient_occlusion_enabled(bool p_enabled) {
	ambient_occlusion_enabled = p_enabled;
	_changed();
}

bool LightingEnvironment2D::is_ambient_occlusion_enabled() const {
	return ambient_occlusion_enabled;
}

void LightingEnvironment2D::set_ambient_occlusion_radius(float p_radius) {
	ambient_occlusion_radius = MAX(0.0f, p_radius);
	_changed();
}

float LightingEnvironment2D::get_ambient_occlusion_radius() const {
	return ambient_occlusion_radius;
}

void LightingEnvironment2D::set_ambient_occlusion_intensity(float p_intensity) {
	ambient_occlusion_intensity = CLAMP(p_intensity, 0.0f, 1.0f);
	_changed();
}

float LightingEnvironment2D::get_ambient_occlusion_intensity() const {
	return ambient_occlusion_intensity;
}

void LightingEnvironment2D::set_ambient_occlusion_power(float p_power) {
	ambient_occlusion_power = MAX(0.01f, p_power);
	_changed();
}

float LightingEnvironment2D::get_ambient_occlusion_power() const {
	return ambient_occlusion_power;
}

void LightingEnvironment2D::set_gi_enabled(bool p_enabled) {
	gi_enabled = p_enabled;
	_changed();
}

bool LightingEnvironment2D::is_gi_enabled() const {
	return gi_enabled;
}

void LightingEnvironment2D::set_gi_bounce_strength(float p_strength) {
	gi_bounce_strength = MAX(0.0f, p_strength);
	_changed();
}

float LightingEnvironment2D::get_gi_bounce_strength() const {
	return gi_bounce_strength;
}

void LightingEnvironment2D::set_gi_item_mask(int p_mask) {
	gi_item_mask = p_mask;
	_changed();
}

int LightingEnvironment2D::get_gi_item_mask() const {
	return gi_item_mask;
}

void LightingEnvironment2D::set_volumetric_enabled(bool p_enabled) {
	volumetric_enabled = p_enabled;
	_changed();
}

bool LightingEnvironment2D::is_volumetric_enabled() const {
	return volumetric_enabled;
}

void LightingEnvironment2D::set_volumetric_dust_texture(const Ref<Texture2D> &p_texture) {
	if (volumetric_dust_texture == p_texture) {
		return;
	}
	if (volumetric_dust_texture.is_valid()) {
		volumetric_dust_texture->disconnect_changed(callable_mp(this, &LightingEnvironment2D::_dust_texture_changed));
	}
	volumetric_dust_texture = p_texture;
	if (volumetric_dust_texture.is_valid()) {
		volumetric_dust_texture->connect_changed(callable_mp(this, &LightingEnvironment2D::_dust_texture_changed));
	}
	_changed();
}

Ref<Texture2D> LightingEnvironment2D::get_volumetric_dust_texture() const {
	return volumetric_dust_texture;
}

void LightingEnvironment2D::set_volumetric_dust_strength(float p_strength) {
	volumetric_dust_strength = CLAMP(p_strength, 0.0f, 1.0f);
	_changed();
}

float LightingEnvironment2D::get_volumetric_dust_strength() const {
	return volumetric_dust_strength;
}

void LightingEnvironment2D::set_volumetric_dust_scale(float p_scale) {
	volumetric_dust_scale = MAX(1.0f, p_scale);
	_changed();
}

float LightingEnvironment2D::get_volumetric_dust_scale() const {
	return volumetric_dust_scale;
}

void LightingEnvironment2D::set_volumetric_dust_speed(const Vector2 &p_speed) {
	volumetric_dust_speed = p_speed;
	_changed();
}

Vector2 LightingEnvironment2D::get_volumetric_dust_speed() const {
	return volumetric_dust_speed;
}

PackedStringArray LightingEnvironment2D::get_configuration_warnings() const {
	PackedStringArray warnings = Node::get_configuration_warnings();

	if (!ambient_occlusion_enabled && !volumetric_enabled && !gi_enabled) {
		warnings.push_back(RTR("To have any visible effect, LightingEnvironment2D requires \"Ambient Occlusion > Enabled\", \"Volumetric > Enabled\", \"Global Illumination > Enabled\", or a combination."));
	}

	if (is_inside_tree() && get_active(this) != this) {
		warnings.push_back(RTR("Only the first LightingEnvironment2D in a viewport has an effect (the first in tree order). Remove this one, or move it to another viewport."));
	}

	return warnings;
}

void LightingEnvironment2D::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_ambient_occlusion_enabled", "enabled"), &LightingEnvironment2D::set_ambient_occlusion_enabled);
	ClassDB::bind_method(D_METHOD("is_ambient_occlusion_enabled"), &LightingEnvironment2D::is_ambient_occlusion_enabled);
	ClassDB::bind_method(D_METHOD("set_ambient_occlusion_radius", "radius"), &LightingEnvironment2D::set_ambient_occlusion_radius);
	ClassDB::bind_method(D_METHOD("get_ambient_occlusion_radius"), &LightingEnvironment2D::get_ambient_occlusion_radius);
	ClassDB::bind_method(D_METHOD("set_ambient_occlusion_intensity", "intensity"), &LightingEnvironment2D::set_ambient_occlusion_intensity);
	ClassDB::bind_method(D_METHOD("get_ambient_occlusion_intensity"), &LightingEnvironment2D::get_ambient_occlusion_intensity);
	ClassDB::bind_method(D_METHOD("set_ambient_occlusion_power", "power"), &LightingEnvironment2D::set_ambient_occlusion_power);
	ClassDB::bind_method(D_METHOD("get_ambient_occlusion_power"), &LightingEnvironment2D::get_ambient_occlusion_power);

	ClassDB::bind_method(D_METHOD("set_gi_enabled", "enabled"), &LightingEnvironment2D::set_gi_enabled);
	ClassDB::bind_method(D_METHOD("is_gi_enabled"), &LightingEnvironment2D::is_gi_enabled);
	ClassDB::bind_method(D_METHOD("set_gi_bounce_strength", "strength"), &LightingEnvironment2D::set_gi_bounce_strength);
	ClassDB::bind_method(D_METHOD("get_gi_bounce_strength"), &LightingEnvironment2D::get_gi_bounce_strength);
	ClassDB::bind_method(D_METHOD("set_gi_item_mask", "mask"), &LightingEnvironment2D::set_gi_item_mask);
	ClassDB::bind_method(D_METHOD("get_gi_item_mask"), &LightingEnvironment2D::get_gi_item_mask);

	ClassDB::bind_method(D_METHOD("set_volumetric_enabled", "enabled"), &LightingEnvironment2D::set_volumetric_enabled);
	ClassDB::bind_method(D_METHOD("is_volumetric_enabled"), &LightingEnvironment2D::is_volumetric_enabled);
	ClassDB::bind_method(D_METHOD("set_volumetric_dust_texture", "texture"), &LightingEnvironment2D::set_volumetric_dust_texture);
	ClassDB::bind_method(D_METHOD("get_volumetric_dust_texture"), &LightingEnvironment2D::get_volumetric_dust_texture);
	ClassDB::bind_method(D_METHOD("set_volumetric_dust_strength", "strength"), &LightingEnvironment2D::set_volumetric_dust_strength);
	ClassDB::bind_method(D_METHOD("get_volumetric_dust_strength"), &LightingEnvironment2D::get_volumetric_dust_strength);
	ClassDB::bind_method(D_METHOD("set_volumetric_dust_scale", "scale"), &LightingEnvironment2D::set_volumetric_dust_scale);
	ClassDB::bind_method(D_METHOD("get_volumetric_dust_scale"), &LightingEnvironment2D::get_volumetric_dust_scale);
	ClassDB::bind_method(D_METHOD("set_volumetric_dust_speed", "speed"), &LightingEnvironment2D::set_volumetric_dust_speed);
	ClassDB::bind_method(D_METHOD("get_volumetric_dust_speed"), &LightingEnvironment2D::get_volumetric_dust_speed);

	ADD_GROUP("Ambient Occlusion", "ambient_occlusion_");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "ambient_occlusion_enabled"), "set_ambient_occlusion_enabled", "is_ambient_occlusion_enabled");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "ambient_occlusion_radius", PROPERTY_HINT_RANGE, "0,512,0.1,or_greater,suffix:px"), "set_ambient_occlusion_radius", "get_ambient_occlusion_radius");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "ambient_occlusion_intensity", PROPERTY_HINT_RANGE, "0,1,0.01"), "set_ambient_occlusion_intensity", "get_ambient_occlusion_intensity");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "ambient_occlusion_power", PROPERTY_HINT_RANGE, "0.1,8,0.01,or_greater"), "set_ambient_occlusion_power", "get_ambient_occlusion_power");

	ADD_GROUP("Global Illumination", "gi_");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "gi_enabled"), "set_gi_enabled", "is_gi_enabled");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "gi_bounce_strength", PROPERTY_HINT_RANGE, "0,4,0.01,or_greater"), "set_gi_bounce_strength", "get_gi_bounce_strength");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "gi_item_mask", PROPERTY_HINT_LAYERS_2D_RENDER), "set_gi_item_mask", "get_gi_item_mask");

	ADD_GROUP("Volumetric", "volumetric_");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "volumetric_enabled"), "set_volumetric_enabled", "is_volumetric_enabled");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "volumetric_dust_texture", PROPERTY_HINT_RESOURCE_TYPE, "Texture2D"), "set_volumetric_dust_texture", "get_volumetric_dust_texture");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "volumetric_dust_strength", PROPERTY_HINT_RANGE, "0,1,0.01"), "set_volumetric_dust_strength", "get_volumetric_dust_strength");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "volumetric_dust_scale", PROPERTY_HINT_RANGE, "1,4096,1,or_greater,suffix:px"), "set_volumetric_dust_scale", "get_volumetric_dust_scale");
	ADD_PROPERTY(PropertyInfo(Variant::VECTOR2, "volumetric_dust_speed", PROPERTY_HINT_NONE, "suffix:px/s"), "set_volumetric_dust_speed", "get_volumetric_dust_speed");
}

LightingEnvironment2D::LightingEnvironment2D() {
}
