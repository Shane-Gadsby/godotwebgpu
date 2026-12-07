/**************************************************************************/
/*  atmosphere_preset.cpp                                                 */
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


#include "atmosphere_preset.h"

#include "core/object/class_db.h"
#include "scene/resources/environment.h"

void AtmospherePreset::set_preset(Preset p_preset) {
	preset = p_preset;
	if (p_preset != PRESET_CUSTOM) {
		load_preset(p_preset);
	}
	notify_property_list_changed();
}

AtmospherePreset::Preset AtmospherePreset::get_preset() const {
	return preset;
}

void AtmospherePreset::load_preset(Preset p_preset) {
	switch (p_preset) {
		case PRESET_MARS_DUST: {
			// A thin carbon dioxide atmosphere carrying a lot of red dust: a butterscotch sky, a blue sunset (the dust takes red
			// out of the sun's path faster than blue), no ozone, a reddish ground. A planet about half Earth's size.
			planet_radius = 3389500.0;
			atmosphere_height = 120000.0;
			ground_albedo = Color(0.45, 0.25, 0.15);
			rayleigh_scattering = Color(0.1753, 0.4096, 1.0);
			rayleigh_density = 0.05;
			rayleigh_scale_height = 11100.0;
			mie_color = Color(1.0, 0.68, 0.42);
			mie_density = 8.0;
			mie_anisotropy = 0.6;
			mie_scale_height = 10000.0;
			ozone_density = 0.0;
			ozone_absorption = Color(0.3455, 1.0, 0.0452);
		} break;
		case PRESET_ALIEN_GREEN: {
			// A bigger, thicker world with a green sky: its air scatters green, and the absorber that stands in for ozone
			// takes red out of the sun's path, so sunsets go teal instead of red.
			planet_radius = 9100000.0;
			atmosphere_height = 160000.0;
			ground_albedo = Color(0.2, 0.34, 0.3);
			rayleigh_scattering = Color(0.35, 1.0, 0.45);
			rayleigh_density = 1.6;
			rayleigh_scale_height = 9500.0;
			mie_color = Color(0.85, 1.0, 0.9);
			mie_density = 1.2;
			mie_anisotropy = 0.75;
			mie_scale_height = 1500.0;
			ozone_density = 3.0;
			ozone_absorption = Color(1.0, 0.12, 0.55);
		} break;
		case PRESET_EARTH:
		default: {
			planet_radius = 6360000.0;
			atmosphere_height = 100000.0;
			ground_albedo = Color(0.3, 0.3, 0.3);
			rayleigh_scattering = Color(0.1753, 0.4096, 1.0);
			rayleigh_density = 1.0;
			rayleigh_scale_height = 8000.0;
			mie_color = Color(1, 1, 1);
			mie_density = 1.0;
			mie_anisotropy = 0.8;
			mie_scale_height = 1200.0;
			ozone_density = 1.0;
			ozone_absorption = Color(0.3455, 1.0, 0.0452);
		} break;
	}
	emit_changed();
}

void AtmospherePreset::apply_to(const Ref<Environment> &p_environment) const {
	ERR_FAIL_COND(p_environment.is_null());
	p_environment->set_atmosphere_planet_radius(planet_radius);
	p_environment->set_atmosphere_height(atmosphere_height);
	p_environment->set_atmosphere_ground_albedo(ground_albedo);
	p_environment->set_atmosphere_rayleigh_scattering(rayleigh_scattering);
	p_environment->set_atmosphere_rayleigh_density(rayleigh_density);
	p_environment->set_atmosphere_rayleigh_scale_height(rayleigh_scale_height);
	p_environment->set_atmosphere_mie_color(mie_color);
	p_environment->set_atmosphere_mie_density(mie_density);
	p_environment->set_atmosphere_mie_anisotropy(mie_anisotropy);
	p_environment->set_atmosphere_mie_scale_height(mie_scale_height);
	p_environment->set_atmosphere_ozone_density(ozone_density);
	p_environment->set_atmosphere_ozone_absorption(ozone_absorption);
}

void AtmospherePreset::_changed_by_property() {
	// A property edited by hand makes it custom, unless a built in preset is what is being loaded.
	preset = PRESET_CUSTOM;
	emit_changed();
}

void AtmospherePreset::set_planet_radius(float p_value) {
	planet_radius = p_value;
	_changed_by_property();
}

float AtmospherePreset::get_planet_radius() const {
	return planet_radius;
}

void AtmospherePreset::set_atmosphere_height(float p_value) {
	atmosphere_height = p_value;
	_changed_by_property();
}

float AtmospherePreset::get_atmosphere_height() const {
	return atmosphere_height;
}

void AtmospherePreset::set_ground_albedo(const Color & p_value) {
	ground_albedo = p_value;
	_changed_by_property();
}

Color AtmospherePreset::get_ground_albedo() const {
	return ground_albedo;
}

void AtmospherePreset::set_rayleigh_scattering(const Color & p_value) {
	rayleigh_scattering = p_value;
	_changed_by_property();
}

Color AtmospherePreset::get_rayleigh_scattering() const {
	return rayleigh_scattering;
}

void AtmospherePreset::set_rayleigh_density(float p_value) {
	rayleigh_density = p_value;
	_changed_by_property();
}

float AtmospherePreset::get_rayleigh_density() const {
	return rayleigh_density;
}

void AtmospherePreset::set_rayleigh_scale_height(float p_value) {
	rayleigh_scale_height = p_value;
	_changed_by_property();
}

float AtmospherePreset::get_rayleigh_scale_height() const {
	return rayleigh_scale_height;
}

void AtmospherePreset::set_mie_color(const Color & p_value) {
	mie_color = p_value;
	_changed_by_property();
}

Color AtmospherePreset::get_mie_color() const {
	return mie_color;
}

void AtmospherePreset::set_mie_density(float p_value) {
	mie_density = p_value;
	_changed_by_property();
}

float AtmospherePreset::get_mie_density() const {
	return mie_density;
}

void AtmospherePreset::set_mie_anisotropy(float p_value) {
	mie_anisotropy = p_value;
	_changed_by_property();
}

float AtmospherePreset::get_mie_anisotropy() const {
	return mie_anisotropy;
}

void AtmospherePreset::set_mie_scale_height(float p_value) {
	mie_scale_height = p_value;
	_changed_by_property();
}

float AtmospherePreset::get_mie_scale_height() const {
	return mie_scale_height;
}

void AtmospherePreset::set_ozone_density(float p_value) {
	ozone_density = p_value;
	_changed_by_property();
}

float AtmospherePreset::get_ozone_density() const {
	return ozone_density;
}

void AtmospherePreset::set_ozone_absorption(const Color & p_value) {
	ozone_absorption = p_value;
	_changed_by_property();
}

Color AtmospherePreset::get_ozone_absorption() const {
	return ozone_absorption;
}

void AtmospherePreset::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_preset", "preset"), &AtmospherePreset::set_preset);
	ClassDB::bind_method(D_METHOD("get_preset"), &AtmospherePreset::get_preset);
	ClassDB::bind_method(D_METHOD("load_preset", "preset"), &AtmospherePreset::load_preset);
	ClassDB::bind_method(D_METHOD("apply_to", "environment"), &AtmospherePreset::apply_to);
	ClassDB::bind_method(D_METHOD("set_planet_radius", "value"), &AtmospherePreset::set_planet_radius);
	ClassDB::bind_method(D_METHOD("get_planet_radius"), &AtmospherePreset::get_planet_radius);
	ClassDB::bind_method(D_METHOD("set_atmosphere_height", "value"), &AtmospherePreset::set_atmosphere_height);
	ClassDB::bind_method(D_METHOD("get_atmosphere_height"), &AtmospherePreset::get_atmosphere_height);
	ClassDB::bind_method(D_METHOD("set_ground_albedo", "value"), &AtmospherePreset::set_ground_albedo);
	ClassDB::bind_method(D_METHOD("get_ground_albedo"), &AtmospherePreset::get_ground_albedo);
	ClassDB::bind_method(D_METHOD("set_rayleigh_scattering", "value"), &AtmospherePreset::set_rayleigh_scattering);
	ClassDB::bind_method(D_METHOD("get_rayleigh_scattering"), &AtmospherePreset::get_rayleigh_scattering);
	ClassDB::bind_method(D_METHOD("set_rayleigh_density", "value"), &AtmospherePreset::set_rayleigh_density);
	ClassDB::bind_method(D_METHOD("get_rayleigh_density"), &AtmospherePreset::get_rayleigh_density);
	ClassDB::bind_method(D_METHOD("set_rayleigh_scale_height", "value"), &AtmospherePreset::set_rayleigh_scale_height);
	ClassDB::bind_method(D_METHOD("get_rayleigh_scale_height"), &AtmospherePreset::get_rayleigh_scale_height);
	ClassDB::bind_method(D_METHOD("set_mie_color", "value"), &AtmospherePreset::set_mie_color);
	ClassDB::bind_method(D_METHOD("get_mie_color"), &AtmospherePreset::get_mie_color);
	ClassDB::bind_method(D_METHOD("set_mie_density", "value"), &AtmospherePreset::set_mie_density);
	ClassDB::bind_method(D_METHOD("get_mie_density"), &AtmospherePreset::get_mie_density);
	ClassDB::bind_method(D_METHOD("set_mie_anisotropy", "value"), &AtmospherePreset::set_mie_anisotropy);
	ClassDB::bind_method(D_METHOD("get_mie_anisotropy"), &AtmospherePreset::get_mie_anisotropy);
	ClassDB::bind_method(D_METHOD("set_mie_scale_height", "value"), &AtmospherePreset::set_mie_scale_height);
	ClassDB::bind_method(D_METHOD("get_mie_scale_height"), &AtmospherePreset::get_mie_scale_height);
	ClassDB::bind_method(D_METHOD("set_ozone_density", "value"), &AtmospherePreset::set_ozone_density);
	ClassDB::bind_method(D_METHOD("get_ozone_density"), &AtmospherePreset::get_ozone_density);
	ClassDB::bind_method(D_METHOD("set_ozone_absorption", "value"), &AtmospherePreset::set_ozone_absorption);
	ClassDB::bind_method(D_METHOD("get_ozone_absorption"), &AtmospherePreset::get_ozone_absorption);

	ADD_PROPERTY(PropertyInfo(Variant::INT, "preset", PROPERTY_HINT_ENUM, "Earth,Mars (dust),Alien (green),Custom", PROPERTY_USAGE_EDITOR), "set_preset", "get_preset");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "planet_radius", PROPERTY_HINT_RANGE, "1000,100000000,1,or_greater,suffix:m"), "set_planet_radius", "get_planet_radius");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "atmosphere_height", PROPERTY_HINT_RANGE, "1000,10000000,1,or_greater,suffix:m"), "set_atmosphere_height", "get_atmosphere_height");
	ADD_PROPERTY(PropertyInfo(Variant::COLOR, "ground_albedo", PROPERTY_HINT_COLOR_NO_ALPHA), "set_ground_albedo", "get_ground_albedo");
	ADD_PROPERTY(PropertyInfo(Variant::COLOR, "rayleigh_scattering", PROPERTY_HINT_COLOR_NO_ALPHA), "set_rayleigh_scattering", "get_rayleigh_scattering");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "rayleigh_density", PROPERTY_HINT_RANGE, "0,16,0.001,or_greater"), "set_rayleigh_density", "get_rayleigh_density");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "rayleigh_scale_height", PROPERTY_HINT_RANGE, "100,1000000,1,or_greater,suffix:m"), "set_rayleigh_scale_height", "get_rayleigh_scale_height");
	ADD_PROPERTY(PropertyInfo(Variant::COLOR, "mie_color", PROPERTY_HINT_COLOR_NO_ALPHA), "set_mie_color", "get_mie_color");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "mie_density", PROPERTY_HINT_RANGE, "0,64,0.01,or_greater"), "set_mie_density", "get_mie_density");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "mie_anisotropy", PROPERTY_HINT_RANGE, "-0.99,0.99,0.01"), "set_mie_anisotropy", "get_mie_anisotropy");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "mie_scale_height", PROPERTY_HINT_RANGE, "100,1000000,1,or_greater,suffix:m"), "set_mie_scale_height", "get_mie_scale_height");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "ozone_density", PROPERTY_HINT_RANGE, "0,64,0.01,or_greater"), "set_ozone_density", "get_ozone_density");
	ADD_PROPERTY(PropertyInfo(Variant::COLOR, "ozone_absorption", PROPERTY_HINT_COLOR_NO_ALPHA), "set_ozone_absorption", "get_ozone_absorption");

	BIND_ENUM_CONSTANT(PRESET_EARTH);
	BIND_ENUM_CONSTANT(PRESET_MARS_DUST);
	BIND_ENUM_CONSTANT(PRESET_ALIEN_GREEN);
	BIND_ENUM_CONSTANT(PRESET_CUSTOM);
}

AtmospherePreset::AtmospherePreset() {}
