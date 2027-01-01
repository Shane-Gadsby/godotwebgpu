/**************************************************************************/
/*  vehicle_spray_3d.h                                                    */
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

#include "scene/3d/gpu_particles_3d.h"

class ParticleProcessMaterial;
class ShaderMaterial;

// The mist a wheel throws up on a wet road: a GPUParticles3D that sets itself up (a soft puff, billboarded, thrown up
// and back) and then emits in proportion to the vehicle's speed and to how much water is on the ground, read from the
// weather the engine is drawing (RenderingServer.weather_*). Put one at each wheel, or one across the tail. It uses the
// motion-interpolated emission of GPUParticles3D, so at 250 m/s the mist is a trail and not a row of dashes. See
// webgpu_notes/TASKS.md section 2.88.
class VehicleSpray3D : public GPUParticles3D {
	GDCLASS(VehicleSpray3D, GPUParticles3D);

	float speed_threshold = 8.0f;
	float full_speed = 60.0f;
	float spray_amount = 1.0f;
	float emission_width = 0.4f;
	float spray_lift = 3.5f;
	Color spray_color = Color(0.86f, 0.9f, 0.95f);
	float spray_opacity = 0.5f;

	bool external_velocity = false;
	Vector3 velocity;
	Vector3 last_position;
	bool have_last_position = false;
	float strength = 0.0f;
	bool configured = false;

	Ref<ParticleProcessMaterial> process;
	Ref<ShaderMaterial> draw_material;

	void _configure();
	void _apply_width();
	void _update_strength(double p_delta);

protected:
	void _notification(int p_what);
	static void _bind_methods();

public:
	// The materials a spray made in code creates when it enters the tree, created now for the export's shader bake.
	void configure_for_bake() { _configure(); }

	void set_speed_threshold(float p_speed);
	float get_speed_threshold() const;
	void set_full_speed(float p_speed);
	float get_full_speed() const;
	void set_spray_amount(float p_amount);
	float get_spray_amount() const;
	void set_emission_width(float p_width);
	float get_emission_width() const;
	void set_spray_lift(float p_speed);
	float get_spray_lift() const;
	void set_spray_color(const Color &p_color);
	Color get_spray_color() const;
	void set_spray_opacity(float p_opacity);
	float get_spray_opacity() const;

	void set_vehicle_velocity(const Vector3 &p_velocity);
	void clear_vehicle_velocity();
	float get_spray_strength() const;

	VehicleSpray3D();
};
