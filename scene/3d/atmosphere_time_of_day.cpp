/**************************************************************************/
/*  atmosphere_time_of_day.cpp                                            */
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


#include "atmosphere_time_of_day.h"

#include "core/config/engine.h"
#include "core/object/class_db.h"
#include "core/math/math_funcs.h"
#include "scene/3d/light_3d.h"
#include "scene/main/viewport.h"
#include "scene/resources/environment.h"

// An equatorial position (right ascension and declination, degrees) as a direction in the world: the horizon frame is
// east, north, up, with north turned by p_north_angle about +Y from -Z.
static Vector3 _equatorial_to_world(double p_ra, double p_dec, double p_lst, double p_lat, double p_north_angle) {
	const double h = Math::deg_to_rad(p_lst - p_ra);
	const double dec = Math::deg_to_rad(p_dec);
	const double lat = Math::deg_to_rad(p_lat);
	const double up = Math::sin(lat) * Math::sin(dec) + Math::cos(lat) * Math::cos(dec) * Math::cos(h);
	const double north = Math::cos(lat) * Math::sin(dec) - Math::sin(lat) * Math::cos(dec) * Math::cos(h);
	const double east = -Math::cos(dec) * Math::sin(h);
	const Vector3 north_world(Math::sin(p_north_angle), 0, -Math::cos(p_north_angle));
	const Vector3 east_world(Math::cos(p_north_angle), 0, Math::sin(p_north_angle));
	return (east_world * east + north_world * north + Vector3(0, 1, 0) * up).normalized();
}

static double _wrap_degrees(double p_degrees) {
	return p_degrees - 360.0 * Math::floor(p_degrees / 360.0);
}

Dictionary AtmosphereTimeOfDay::calculate(double p_latitude, double p_longitude, double p_utc_offset, int p_year, int p_month, int p_day, double p_hour, double p_north_angle) {
	// Days since J2000.0 (Meeus' calendar formula, good from 1901 to 2099).
	const double ut = p_hour - p_utc_offset;
	const int y = p_year;
	const int m = p_month;
	const double jd = 367.0 * y - Math::floor(7.0 * (y + Math::floor((m + 9) / 12.0)) / 4.0) + Math::floor(275.0 * m / 9.0) + p_day + 1721013.5 + ut / 24.0;
	const double d = jd - 2451545.0;

	const double epsilon = 23.4393 - 3.563e-7 * d;
	const double sin_e = Math::sin(Math::deg_to_rad(epsilon));
	const double cos_e = Math::cos(Math::deg_to_rad(epsilon));

	// The sun.
	const double sun_mean_longitude = 280.460 + 0.9856474 * d;
	const double sun_anomaly = Math::deg_to_rad(357.528 + 0.9856003 * d);
	const double sun_longitude = Math::deg_to_rad(sun_mean_longitude + 1.915 * Math::sin(sun_anomaly) + 0.020 * Math::sin(2.0 * sun_anomaly));
	const double sun_ra = Math::rad_to_deg(Math::atan2(cos_e * Math::sin(sun_longitude), Math::cos(sun_longitude)));
	const double sun_dec = Math::rad_to_deg(Math::asin(sin_e * Math::sin(sun_longitude)));

	// The moon: its principal terms.
	const double moon_longitude = Math::deg_to_rad(218.316 + 13.176396 * d + 6.289 * Math::sin(Math::deg_to_rad(134.963 + 13.064993 * d)));
	const double moon_latitude = Math::deg_to_rad(5.128 * Math::sin(Math::deg_to_rad(93.272 + 13.229350 * d)));
	const double moon_ra = Math::rad_to_deg(Math::atan2(Math::sin(moon_longitude) * cos_e - Math::tan(moon_latitude) * sin_e, Math::cos(moon_longitude)));
	const double moon_dec = Math::rad_to_deg(Math::asin(Math::sin(moon_latitude) * cos_e + Math::cos(moon_latitude) * sin_e * Math::sin(moon_longitude)));

	// Local sidereal time, degrees.
	const double lst = _wrap_degrees(280.46061837 + 360.98564736629 * d + p_longitude);

	const double north_angle = p_north_angle;
	const Vector3 sun_direction = _equatorial_to_world(sun_ra, sun_dec, lst, p_latitude, north_angle);
	const Vector3 moon_direction = _equatorial_to_world(moon_ra, moon_dec, lst, p_latitude, north_angle);

	// The celestial frame the sky shader uses: x toward the March equinox, y the celestial pole, z toward right ascension
	// 270 degrees. Its columns in the world, transposed, are what the shader multiplies a direction by.
	const Vector3 frame_x = _equatorial_to_world(0.0, 0.0, lst, p_latitude, north_angle);
	const Vector3 frame_y = _equatorial_to_world(0.0, 90.0, lst, p_latitude, north_angle);
	const Vector3 frame_z = -_equatorial_to_world(90.0, 0.0, lst, p_latitude, north_angle);
	Basis celestial_to_world;
	celestial_to_world.set_column(0, frame_x);
	celestial_to_world.set_column(1, frame_y);
	celestial_to_world.set_column(2, frame_z);
	const Basis stars_basis = celestial_to_world.transposed();

	// The phase: how far the moon has gone round from the sun, along the ecliptic.
	const double age = _wrap_degrees(Math::rad_to_deg(moon_longitude) - Math::rad_to_deg(sun_longitude)) / 360.0;
	const double elongation = Math::acos(CLAMP(Math::cos(moon_latitude) * Math::cos(moon_longitude - sun_longitude), -1.0, 1.0));
	const double illumination = 0.5 * (1.0 - Math::cos(elongation));

	Dictionary result;
	result["sun_direction"] = sun_direction;
	result["moon_direction"] = moon_direction;
	result["sun_elevation"] = Math::rad_to_deg(Math::asin(CLAMP(sun_direction.y, -1.0, 1.0)));
	// Clockwise from north, seen from above.
	const Vector3 north_world(Math::sin(north_angle), 0, -Math::cos(north_angle));
	const Vector3 east_world(Math::cos(north_angle), 0, Math::sin(north_angle));
	result["sun_azimuth"] = _wrap_degrees(Math::rad_to_deg(Math::atan2(sun_direction.dot(east_world), sun_direction.dot(north_world))));
	result["moon_phase"] = age;
	result["moon_illumination"] = illumination;
	result["stars_basis"] = stars_basis;
	result["local_sidereal_time"] = lst / 15.0;
	return result;
}

Dictionary AtmosphereTimeOfDay::get_sky() const {
	return calculate(latitude, longitude, utc_offset, year, month, day, hour, Math::deg_to_rad(north_angle));
}

void AtmosphereTimeOfDay::_find_lights(DirectionalLight3D *&r_sun, DirectionalLight3D *&r_moon) const {
	r_sun = nullptr;
	r_moon = nullptr;
	if (!is_inside_tree()) {
		return;
	}
	r_sun = Object::cast_to<DirectionalLight3D>(get_node_or_null(sun_path));
	r_moon = Object::cast_to<DirectionalLight3D>(get_node_or_null(moon_path));
}

void AtmosphereTimeOfDay::_update() {
	if (!is_inside_tree()) {
		return;
	}
	const Dictionary sky = get_sky();
	DirectionalLight3D *sun = nullptr;
	DirectionalLight3D *moon = nullptr;
	_find_lights(sun, moon);

	// A directional light shines along its -Z, so +Z points at the light.
	auto aim = [](DirectionalLight3D *p_light, const Vector3 &p_to_light) {
		const Vector3 up = Math::abs(p_to_light.y) > 0.999 ? Vector3(1, 0, 0) : Vector3(0, 1, 0);
		p_light->set_global_basis(Basis::looking_at(-p_to_light, up));
	};
	if (sun) {
		aim(sun, sky["sun_direction"]);
	}
	if (moon) {
		aim(moon, sky["moon_direction"]);
		// The new moon gives no light.
		moon->set_param(Light3D::PARAM_ENERGY, moon_light_energy * double(sky["moon_illumination"]));
	}
	if (environment.is_valid()) {
		const Basis stars_basis = sky["stars_basis"];
		environment->set_atmosphere_stars_rotation(stars_basis.get_euler());
	}
}

void AtmosphereTimeOfDay::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_READY:
		case NOTIFICATION_ENTER_TREE: {
			_update();
		} break;
		case NOTIFICATION_INTERNAL_PROCESS: {
			if (playing && day_length > 0.0) {
				const double delta = get_process_delta_time() * time_scale;
				double h = hour + delta * 24.0 / day_length;
				// A day passes: the date moves on, a day at a time (a month is as long as it is in a common year).
				while (h >= 24.0) {
					h -= 24.0;
					static const int days_in_month[12] = { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };
					const bool leap = (year % 4 == 0 && year % 100 != 0) || year % 400 == 0;
					const int limit = days_in_month[month - 1] + ((leap && month == 2) ? 1 : 0);
					day++;
					if (day > limit) {
						day = 1;
						month++;
						if (month > 12) {
							month = 1;
							year++;
						}
					}
				}
				hour = h;
				_update();
			}
		} break;
	}
}

void AtmosphereTimeOfDay::set_latitude(double p_value) {
	latitude = p_value;
	_update();
}

double AtmosphereTimeOfDay::get_latitude() const {
	return latitude;
}

void AtmosphereTimeOfDay::set_longitude(double p_value) {
	longitude = p_value;
	_update();
}

double AtmosphereTimeOfDay::get_longitude() const {
	return longitude;
}

void AtmosphereTimeOfDay::set_utc_offset(double p_value) {
	utc_offset = p_value;
	_update();
}

double AtmosphereTimeOfDay::get_utc_offset() const {
	return utc_offset;
}

void AtmosphereTimeOfDay::set_north_angle(double p_value) {
	north_angle = p_value;
	_update();
}

double AtmosphereTimeOfDay::get_north_angle() const {
	return north_angle;
}

void AtmosphereTimeOfDay::set_year(int p_value) {
	year = p_value;
	_update();
}

int AtmosphereTimeOfDay::get_year() const {
	return year;
}

void AtmosphereTimeOfDay::set_month(int p_value) {
	month = p_value;
	_update();
}

int AtmosphereTimeOfDay::get_month() const {
	return month;
}

void AtmosphereTimeOfDay::set_day(int p_value) {
	day = p_value;
	_update();
}

int AtmosphereTimeOfDay::get_day() const {
	return day;
}

void AtmosphereTimeOfDay::set_hour(double p_value) {
	hour = p_value;
	_update();
}

double AtmosphereTimeOfDay::get_hour() const {
	return hour;
}

void AtmosphereTimeOfDay::set_sun_path(const NodePath &p_path) {
	sun_path = p_path;
	_update();
}

NodePath AtmosphereTimeOfDay::get_sun_path() const {
	return sun_path;
}

void AtmosphereTimeOfDay::set_moon_path(const NodePath &p_path) {
	moon_path = p_path;
	_update();
}

NodePath AtmosphereTimeOfDay::get_moon_path() const {
	return moon_path;
}

void AtmosphereTimeOfDay::set_environment(const Ref<Environment> &p_environment) {
	environment = p_environment;
	_update();
}

Ref<Environment> AtmosphereTimeOfDay::get_environment() const {
	return environment;
}

void AtmosphereTimeOfDay::set_moon_light_energy(double p_value) {
	moon_light_energy = MAX(p_value, 0.0);
	_update();
}

double AtmosphereTimeOfDay::get_moon_light_energy() const {
	return moon_light_energy;
}

void AtmosphereTimeOfDay::set_day_length(double p_value) {
	day_length = MAX(p_value, 0.0);
}

double AtmosphereTimeOfDay::get_day_length() const {
	return day_length;
}

void AtmosphereTimeOfDay::set_playing(bool p_playing) {
	playing = p_playing;
	set_process_internal(playing && !Engine::get_singleton()->is_editor_hint());
}

bool AtmosphereTimeOfDay::is_playing() const {
	return playing;
}

void AtmosphereTimeOfDay::set_time_scale(double p_value) {
	time_scale = p_value;
}

double AtmosphereTimeOfDay::get_time_scale() const {
	return time_scale;
}

void AtmosphereTimeOfDay::_bind_methods() {
	ClassDB::bind_static_method("AtmosphereTimeOfDay", D_METHOD("calculate", "latitude", "longitude", "utc_offset", "year", "month", "day", "hour", "north_angle"), &AtmosphereTimeOfDay::calculate);
	ClassDB::bind_method(D_METHOD("get_sky"), &AtmosphereTimeOfDay::get_sky);
	ClassDB::bind_method(D_METHOD("set_latitude", "value"), &AtmosphereTimeOfDay::set_latitude);
	ClassDB::bind_method(D_METHOD("get_latitude"), &AtmosphereTimeOfDay::get_latitude);
	ClassDB::bind_method(D_METHOD("set_longitude", "value"), &AtmosphereTimeOfDay::set_longitude);
	ClassDB::bind_method(D_METHOD("get_longitude"), &AtmosphereTimeOfDay::get_longitude);
	ClassDB::bind_method(D_METHOD("set_utc_offset", "value"), &AtmosphereTimeOfDay::set_utc_offset);
	ClassDB::bind_method(D_METHOD("get_utc_offset"), &AtmosphereTimeOfDay::get_utc_offset);
	ClassDB::bind_method(D_METHOD("set_north_angle", "value"), &AtmosphereTimeOfDay::set_north_angle);
	ClassDB::bind_method(D_METHOD("get_north_angle"), &AtmosphereTimeOfDay::get_north_angle);
	ClassDB::bind_method(D_METHOD("set_year", "value"), &AtmosphereTimeOfDay::set_year);
	ClassDB::bind_method(D_METHOD("get_year"), &AtmosphereTimeOfDay::get_year);
	ClassDB::bind_method(D_METHOD("set_month", "value"), &AtmosphereTimeOfDay::set_month);
	ClassDB::bind_method(D_METHOD("get_month"), &AtmosphereTimeOfDay::get_month);
	ClassDB::bind_method(D_METHOD("set_day", "value"), &AtmosphereTimeOfDay::set_day);
	ClassDB::bind_method(D_METHOD("get_day"), &AtmosphereTimeOfDay::get_day);
	ClassDB::bind_method(D_METHOD("set_hour", "value"), &AtmosphereTimeOfDay::set_hour);
	ClassDB::bind_method(D_METHOD("get_hour"), &AtmosphereTimeOfDay::get_hour);
	ClassDB::bind_method(D_METHOD("set_sun_path", "path"), &AtmosphereTimeOfDay::set_sun_path);
	ClassDB::bind_method(D_METHOD("get_sun_path"), &AtmosphereTimeOfDay::get_sun_path);
	ClassDB::bind_method(D_METHOD("set_moon_path", "path"), &AtmosphereTimeOfDay::set_moon_path);
	ClassDB::bind_method(D_METHOD("get_moon_path"), &AtmosphereTimeOfDay::get_moon_path);
	ClassDB::bind_method(D_METHOD("set_environment", "environment"), &AtmosphereTimeOfDay::set_environment);
	ClassDB::bind_method(D_METHOD("get_environment"), &AtmosphereTimeOfDay::get_environment);
	ClassDB::bind_method(D_METHOD("set_moon_light_energy", "energy"), &AtmosphereTimeOfDay::set_moon_light_energy);
	ClassDB::bind_method(D_METHOD("get_moon_light_energy"), &AtmosphereTimeOfDay::get_moon_light_energy);
	ClassDB::bind_method(D_METHOD("set_day_length", "seconds"), &AtmosphereTimeOfDay::set_day_length);
	ClassDB::bind_method(D_METHOD("get_day_length"), &AtmosphereTimeOfDay::get_day_length);
	ClassDB::bind_method(D_METHOD("set_playing", "playing"), &AtmosphereTimeOfDay::set_playing);
	ClassDB::bind_method(D_METHOD("is_playing"), &AtmosphereTimeOfDay::is_playing);
	ClassDB::bind_method(D_METHOD("set_time_scale", "scale"), &AtmosphereTimeOfDay::set_time_scale);
	ClassDB::bind_method(D_METHOD("get_time_scale"), &AtmosphereTimeOfDay::get_time_scale);

	ADD_GROUP("Place", "");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "latitude", PROPERTY_HINT_RANGE, "-90,90,0.01,suffix:\u00b0"), "set_latitude", "get_latitude");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "longitude", PROPERTY_HINT_RANGE, "-180,180,0.01,suffix:\u00b0"), "set_longitude", "get_longitude");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "utc_offset", PROPERTY_HINT_RANGE, "-12,14,0.25,suffix:h"), "set_utc_offset", "get_utc_offset");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "north_angle", PROPERTY_HINT_RANGE, "-180,180,0.1,radians_as_degrees"), "set_north_angle", "get_north_angle");
	ADD_GROUP("Date and time", "");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "year", PROPERTY_HINT_RANGE, "1901,2099,1"), "set_year", "get_year");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "month", PROPERTY_HINT_RANGE, "1,12,1"), "set_month", "get_month");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "day", PROPERTY_HINT_RANGE, "1,31,1"), "set_day", "get_day");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "hour", PROPERTY_HINT_RANGE, "0,24,0.01,or_less,or_greater,suffix:h"), "set_hour", "get_hour");
	ADD_GROUP("Lights", "");
	ADD_PROPERTY(PropertyInfo(Variant::NODE_PATH, "sun_path", PROPERTY_HINT_NODE_PATH_VALID_TYPES, "DirectionalLight3D"), "set_sun_path", "get_sun_path");
	ADD_PROPERTY(PropertyInfo(Variant::NODE_PATH, "moon_path", PROPERTY_HINT_NODE_PATH_VALID_TYPES, "DirectionalLight3D"), "set_moon_path", "get_moon_path");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "moon_light_energy", PROPERTY_HINT_RANGE, "0,16,0.001,or_greater"), "set_moon_light_energy", "get_moon_light_energy");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "environment", PROPERTY_HINT_RESOURCE_TYPE, "Environment"), "set_environment", "get_environment");
	ADD_GROUP("Clock", "");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "day_length", PROPERTY_HINT_RANGE, "0,86400,0.1,or_greater,suffix:s"), "set_day_length", "get_day_length");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "playing"), "set_playing", "is_playing");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "time_scale", PROPERTY_HINT_RANGE, "0,1000,0.01,or_greater"), "set_time_scale", "get_time_scale");
}

AtmosphereTimeOfDay::AtmosphereTimeOfDay() {}
