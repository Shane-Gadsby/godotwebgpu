/**************************************************************************/
/*  atmosphere_time_of_day.h                                              */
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

class DirectionalLight3D;
class Environment;

// Places the sun and a moon in the sky from a place on a planet, a date and an hour, turns the stars with the local
// sidereal time, and can run the clock. Low precision astronomy (a few hundredths of a degree for the sun, a degree for the
// moon), which is far more than a sky needs. webgpu_notes/TASKS.md section 2.77, phase 2.
class AtmosphereTimeOfDay : public Node {
	GDCLASS(AtmosphereTimeOfDay, Node);

	double latitude = 45.0;
	double longitude = 0.0;
	double utc_offset = 0.0;
	int year = 2026;
	int month = 6;
	int day = 21;
	double hour = 12.0;
	double north_angle = 0.0;

	NodePath sun_path;
	NodePath moon_path;
	Ref<Environment> environment;
	double moon_light_energy = 0.15;

	double day_length = 0.0;
	bool playing = false;
	double time_scale = 1.0;

	void _update();
	void _find_lights(DirectionalLight3D *&r_sun, DirectionalLight3D *&r_moon) const;

protected:
	static void _bind_methods();
	void _notification(int p_what);

public:
	// Where the sky is for a place and a moment: sun_direction and moon_direction (unit vectors toward them, +Y up),
	// sun_elevation and sun_azimuth in degrees (azimuth clockwise from north), moon_phase (0 new, 0.25 first quarter,
	// 0.5 full, 0.75 last quarter), moon_illumination (the lit fraction, 0 to 1) and stars_basis (the Basis the
	// Environment's atmosphere_stars_rotation turns into: world to celestial frame).
	static Dictionary calculate(double p_latitude, double p_longitude, double p_utc_offset, int p_year, int p_month, int p_day, double p_hour, double p_north_angle);
	Dictionary get_sky() const;

	void set_latitude(double p_value);
	double get_latitude() const;
	void set_longitude(double p_value);
	double get_longitude() const;
	void set_utc_offset(double p_value);
	double get_utc_offset() const;
	void set_year(int p_value);
	int get_year() const;
	void set_month(int p_value);
	int get_month() const;
	void set_day(int p_value);
	int get_day() const;
	void set_hour(double p_value);
	double get_hour() const;
	void set_north_angle(double p_value);
	double get_north_angle() const;
	void set_sun_path(const NodePath &p_path);
	NodePath get_sun_path() const;
	void set_moon_path(const NodePath &p_path);
	NodePath get_moon_path() const;
	void set_environment(const Ref<Environment> &p_environment);
	Ref<Environment> get_environment() const;
	void set_moon_light_energy(double p_value);
	double get_moon_light_energy() const;
	void set_day_length(double p_value);
	double get_day_length() const;
	void set_playing(bool p_playing);
	bool is_playing() const;
	void set_time_scale(double p_value);
	double get_time_scale() const;

	AtmosphereTimeOfDay();
};
