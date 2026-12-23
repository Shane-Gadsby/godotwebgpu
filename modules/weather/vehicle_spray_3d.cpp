/**************************************************************************/
/*  vehicle_spray_3d.cpp                                                  */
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

#ifndef _3D_DISABLED // the spray is a 3D particle node: a build without 3D has none

#include "vehicle_spray_3d.h"

#include "weather_shaders.h"

#include "core/config/engine.h"
#include "core/object/class_db.h"
#include "scene/resources/3d/primitive_meshes.h"
#include "scene/resources/curve.h"
#include "scene/resources/curve_texture.h"
#include "scene/resources/gradient.h"
#include "scene/resources/gradient_texture.h"
#include "scene/resources/material.h"
#include "scene/resources/particle_process_material.h"
#include "scene/resources/shader.h"
#include "servers/rendering/rendering_server.h"

void VehicleSpray3D::_apply_width() {
	if (process.is_valid()) {
		process->set_emission_box_extents(Vector3(emission_width * 0.5f, 0.02f, 0.12f));
		process->set_param_min(ParticleProcessMaterial::PARAM_INITIAL_LINEAR_VELOCITY, spray_lift * 0.5f);
		process->set_param_max(ParticleProcessMaterial::PARAM_INITIAL_LINEAR_VELOCITY, spray_lift * 1.6f);
	}
}

void VehicleSpray3D::_configure() {
	if (configured) {
		return;
	}
	configured = true;

	// Whatever the scene already set up stays: this only fills in what is missing.
	if (get_process_material().is_null()) {
		process.instantiate();
		process->set_emission_shape(ParticleProcessMaterial::EMISSION_SHAPE_BOX);
		// A vehicle faces -Z, so the mist goes up and back (+Z).
		process->set_direction(Vector3(0.0f, 1.0f, 0.7f));
		process->set_spread(32.0f);
		process->set_gravity(Vector3(0.0f, -1.2f, 0.0f));
		process->set_param_min(ParticleProcessMaterial::PARAM_DAMPING, 1.2f);
		process->set_param_max(ParticleProcessMaterial::PARAM_DAMPING, 3.0f);
		process->set_param_min(ParticleProcessMaterial::PARAM_SCALE, 0.9f);
		process->set_param_max(ParticleProcessMaterial::PARAM_SCALE, 1.6f);

		// The puff grows as it spreads, and fades in and out.
		Ref<Curve> grow;
		grow.instantiate();
		grow->add_point(Vector2(0.0f, 0.25f));
		grow->add_point(Vector2(0.35f, 0.9f));
		grow->add_point(Vector2(1.0f, 1.6f));
		grow->set_max_value(2.0f);
		Ref<CurveTexture> grow_texture;
		grow_texture.instantiate();
		grow_texture->set_curve(grow);
		process->set_param_texture(ParticleProcessMaterial::PARAM_SCALE, grow_texture);

		Ref<Gradient> fade;
		fade.instantiate();
		fade->set_color(0, Color(1, 1, 1, 0));
		fade->set_color(1, Color(1, 1, 1, 0));
		fade->add_point(0.12f, Color(1, 1, 1, 0.85f));
		fade->add_point(0.5f, Color(1, 1, 1, 0.4f));
		Ref<GradientTexture1D> fade_texture;
		fade_texture.instantiate();
		fade_texture->set_gradient(fade);
		process->set_color_ramp(fade_texture);

		set_process_material(process);
		_apply_width();
	} else {
		process = get_process_material();
	}

	if (get_draw_passes() == 0 || get_draw_pass_mesh(0).is_null()) {
		Ref<Shader> shader;
		shader.instantiate();
		shader->set_code(weather_get_spray_shader_code());
		draw_material.instantiate();
		draw_material->set_shader(shader);
		draw_material->set_shader_parameter("spray_color", Vector3(spray_color.r, spray_color.g, spray_color.b));
		draw_material->set_shader_parameter("opacity", spray_opacity);
		Ref<QuadMesh> quad;
		quad.instantiate();
		quad->set_size(Vector2(1.0f, 1.0f));
		quad->set_material(draw_material);
		set_draw_passes(1);
		set_draw_pass_mesh(0, quad);
	}
}

void VehicleSpray3D::_update_strength(double p_delta) {
	Vector3 v = velocity;
	if (!external_velocity) {
		const Vector3 position = get_global_position();
		if (have_last_position && p_delta > 0.0) {
			v = (position - last_position) / float(p_delta);
			// A teleport is not a speed.
			if (v.length() > 1500.0f) {
				v = Vector3();
			}
		} else {
			v = Vector3();
		}
		last_position = position;
		have_last_position = true;
		velocity = v;
	}

	float water = 0.0f;
	RenderingServer *rs = RS::get_singleton();
	if (rs != nullptr && rs->weather_is_enabled()) {
		// Standing water throws far more than damp tarmac.
		water = CLAMP(rs->weather_get_parameter(RSE::WEATHER_PARAM_PUDDLES) + rs->weather_get_parameter(RSE::WEATHER_PARAM_WETNESS) * 0.4f, 0.0f, 1.0f);
	}
	const float speed = v.length();
	const float speed_factor = CLAMP((speed - speed_threshold) / MAX(full_speed - speed_threshold, 0.01f), 0.0f, 1.0f);
	const float eased = speed_factor * speed_factor * (3.0f - 2.0f * speed_factor);
	strength = CLAMP(eased * Math::pow(water, 0.7f) * spray_amount, 0.0f, 1.0f);
	set_amount_ratio(strength);
	set_emitting(strength > 0.005f);
}

void VehicleSpray3D::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_READY: {
			if (Engine::get_singleton()->is_editor_hint()) {
				return;
			}
			_configure();
			set_process_internal(true);
		} break;
		case NOTIFICATION_INTERNAL_PROCESS: {
			if (Engine::get_singleton()->is_editor_hint()) {
				return;
			}
			_update_strength(get_process_delta_time());
		} break;
		default:
			break;
	}
}

void VehicleSpray3D::set_speed_threshold(float p_speed) {
	speed_threshold = MAX(p_speed, 0.0f);
}

float VehicleSpray3D::get_speed_threshold() const {
	return speed_threshold;
}

void VehicleSpray3D::set_full_speed(float p_speed) {
	full_speed = MAX(p_speed, 0.1f);
}

float VehicleSpray3D::get_full_speed() const {
	return full_speed;
}

void VehicleSpray3D::set_spray_amount(float p_amount) {
	spray_amount = MAX(p_amount, 0.0f);
}

float VehicleSpray3D::get_spray_amount() const {
	return spray_amount;
}

void VehicleSpray3D::set_emission_width(float p_width) {
	emission_width = MAX(p_width, 0.0f);
	_apply_width();
}

float VehicleSpray3D::get_emission_width() const {
	return emission_width;
}

void VehicleSpray3D::set_spray_lift(float p_speed) {
	spray_lift = MAX(p_speed, 0.0f);
	_apply_width();
}

float VehicleSpray3D::get_spray_lift() const {
	return spray_lift;
}

void VehicleSpray3D::set_spray_color(const Color &p_color) {
	spray_color = p_color;
	if (draw_material.is_valid()) {
		draw_material->set_shader_parameter("spray_color", Vector3(spray_color.r, spray_color.g, spray_color.b));
	}
}

Color VehicleSpray3D::get_spray_color() const {
	return spray_color;
}

void VehicleSpray3D::set_spray_opacity(float p_opacity) {
	spray_opacity = MAX(p_opacity, 0.0f);
	if (draw_material.is_valid()) {
		draw_material->set_shader_parameter("opacity", spray_opacity);
	}
}

float VehicleSpray3D::get_spray_opacity() const {
	return spray_opacity;
}

void VehicleSpray3D::set_vehicle_velocity(const Vector3 &p_velocity) {
	external_velocity = true;
	velocity = p_velocity;
}

void VehicleSpray3D::clear_vehicle_velocity() {
	external_velocity = false;
	have_last_position = false;
}

float VehicleSpray3D::get_spray_strength() const {
	return strength;
}

void VehicleSpray3D::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_speed_threshold", "speed"), &VehicleSpray3D::set_speed_threshold);
	ClassDB::bind_method(D_METHOD("get_speed_threshold"), &VehicleSpray3D::get_speed_threshold);
	ClassDB::bind_method(D_METHOD("set_full_speed", "speed"), &VehicleSpray3D::set_full_speed);
	ClassDB::bind_method(D_METHOD("get_full_speed"), &VehicleSpray3D::get_full_speed);
	ClassDB::bind_method(D_METHOD("set_spray_amount", "amount"), &VehicleSpray3D::set_spray_amount);
	ClassDB::bind_method(D_METHOD("get_spray_amount"), &VehicleSpray3D::get_spray_amount);
	ClassDB::bind_method(D_METHOD("set_emission_width", "width"), &VehicleSpray3D::set_emission_width);
	ClassDB::bind_method(D_METHOD("get_emission_width"), &VehicleSpray3D::get_emission_width);
	ClassDB::bind_method(D_METHOD("set_spray_lift", "speed"), &VehicleSpray3D::set_spray_lift);
	ClassDB::bind_method(D_METHOD("get_spray_lift"), &VehicleSpray3D::get_spray_lift);
	ClassDB::bind_method(D_METHOD("set_spray_color", "color"), &VehicleSpray3D::set_spray_color);
	ClassDB::bind_method(D_METHOD("get_spray_color"), &VehicleSpray3D::get_spray_color);
	ClassDB::bind_method(D_METHOD("set_spray_opacity", "opacity"), &VehicleSpray3D::set_spray_opacity);
	ClassDB::bind_method(D_METHOD("get_spray_opacity"), &VehicleSpray3D::get_spray_opacity);
	ClassDB::bind_method(D_METHOD("set_vehicle_velocity", "velocity"), &VehicleSpray3D::set_vehicle_velocity);
	ClassDB::bind_method(D_METHOD("clear_vehicle_velocity"), &VehicleSpray3D::clear_vehicle_velocity);
	ClassDB::bind_method(D_METHOD("get_spray_strength"), &VehicleSpray3D::get_spray_strength);

	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "speed_threshold", PROPERTY_HINT_RANGE, "0,100,0.1,or_greater,suffix:m/s"), "set_speed_threshold", "get_speed_threshold");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "full_speed", PROPERTY_HINT_RANGE, "0.1,300,0.1,or_greater,suffix:m/s"), "set_full_speed", "get_full_speed");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "spray_amount", PROPERTY_HINT_RANGE, "0,4,0.01,or_greater"), "set_spray_amount", "get_spray_amount");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "emission_width", PROPERTY_HINT_RANGE, "0,4,0.01,or_greater,suffix:m"), "set_emission_width", "get_emission_width");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "spray_lift", PROPERTY_HINT_RANGE, "0,30,0.1,or_greater,suffix:m/s"), "set_spray_lift", "get_spray_lift");
	ADD_PROPERTY(PropertyInfo(Variant::COLOR, "spray_color", PROPERTY_HINT_COLOR_NO_ALPHA), "set_spray_color", "get_spray_color");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "spray_opacity", PROPERTY_HINT_RANGE, "0,2,0.01,or_greater"), "set_spray_opacity", "get_spray_opacity");
}

VehicleSpray3D::VehicleSpray3D() {
	// A tail of mist is a long, thin cloud: a big box, and the motion-interpolated emission at the physics rate.
	set_amount(400);
	set_lifetime(1.6);
	set_fixed_fps(120);
	set_interpolate(false);
	set_fractional_delta(true);
	set_interpolate_emission(true);
	set_visibility_aabb(AABB(Vector3(-25, -3, -25), Vector3(50, 14, 50)));
	set_emitting(false);
}

#endif // _3D_DISABLED
