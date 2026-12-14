/**************************************************************************/
/*  weather_preset.cpp                                                    */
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

#include "weather_preset.h"

#include "core/object/class_db.h"

void WeatherPreset::set_rain_intensity(float p_intensity) {
	rain_intensity = CLAMP(p_intensity, 0.0f, 1.0f);
}

float WeatherPreset::get_rain_intensity() const {
	return rain_intensity;
}

void WeatherPreset::set_wetness(float p_wetness) {
	wetness = CLAMP(p_wetness, 0.0f, 1.0f);
}

float WeatherPreset::get_wetness() const {
	return wetness;
}

void WeatherPreset::set_puddles(float p_puddles) {
	puddles = CLAMP(p_puddles, 0.0f, 1.0f);
}

float WeatherPreset::get_puddles() const {
	return puddles;
}

void WeatherPreset::set_wind(const Vector3 &p_wind) {
	wind = p_wind;
}

Vector3 WeatherPreset::get_wind() const {
	return wind;
}

void WeatherPreset::set_lens_drops(float p_amount) {
	lens_drops = CLAMP(p_amount, 0.0f, 1.0f);
}

float WeatherPreset::get_lens_drops() const {
	return lens_drops;
}

void WeatherPreset::set_rain_brightness(float p_brightness) {
	rain_brightness = MAX(p_brightness, 0.0f);
}

float WeatherPreset::get_rain_brightness() const {
	return rain_brightness;
}

void WeatherPreset::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_rain_intensity", "intensity"), &WeatherPreset::set_rain_intensity);
	ClassDB::bind_method(D_METHOD("get_rain_intensity"), &WeatherPreset::get_rain_intensity);
	ClassDB::bind_method(D_METHOD("set_wetness", "wetness"), &WeatherPreset::set_wetness);
	ClassDB::bind_method(D_METHOD("get_wetness"), &WeatherPreset::get_wetness);
	ClassDB::bind_method(D_METHOD("set_puddles", "puddles"), &WeatherPreset::set_puddles);
	ClassDB::bind_method(D_METHOD("get_puddles"), &WeatherPreset::get_puddles);
	ClassDB::bind_method(D_METHOD("set_wind", "wind"), &WeatherPreset::set_wind);
	ClassDB::bind_method(D_METHOD("get_wind"), &WeatherPreset::get_wind);
	ClassDB::bind_method(D_METHOD("set_lens_drops", "amount"), &WeatherPreset::set_lens_drops);
	ClassDB::bind_method(D_METHOD("get_lens_drops"), &WeatherPreset::get_lens_drops);
	ClassDB::bind_method(D_METHOD("set_rain_brightness", "brightness"), &WeatherPreset::set_rain_brightness);
	ClassDB::bind_method(D_METHOD("get_rain_brightness"), &WeatherPreset::get_rain_brightness);

	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "rain_intensity", PROPERTY_HINT_RANGE, "0,1,0.001"), "set_rain_intensity", "get_rain_intensity");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "wetness", PROPERTY_HINT_RANGE, "0,1,0.001"), "set_wetness", "get_wetness");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "puddles", PROPERTY_HINT_RANGE, "0,1,0.001"), "set_puddles", "get_puddles");
	ADD_PROPERTY(PropertyInfo(Variant::VECTOR3, "wind", PROPERTY_HINT_NONE, "suffix:m/s"), "set_wind", "get_wind");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "lens_drops", PROPERTY_HINT_RANGE, "0,1,0.001"), "set_lens_drops", "get_lens_drops");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "rain_brightness", PROPERTY_HINT_RANGE, "0,4,0.01,or_greater"), "set_rain_brightness", "get_rain_brightness");
}
