/**************************************************************************/
/*  weather_preset.h                                                      */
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

#include "core/io/resource.h"
#include "core/math/vector3.h"

// One kind of weather: how hard it rains, how wet the ground ends up, how windy it is. Weather3D blends between them
// (see webgpu_notes/TASKS.md section 2.88).
class WeatherPreset : public Resource {
	GDCLASS(WeatherPreset, Resource);

	float rain_intensity = 0.0f;
	float wetness = 0.0f;
	float puddles = 0.0f;
	Vector3 wind;
	float lens_drops = 0.0f;
	float rain_brightness = 1.0f;

protected:
	static void _bind_methods();

public:
	void set_rain_intensity(float p_intensity);
	float get_rain_intensity() const;
	void set_wetness(float p_wetness);
	float get_wetness() const;
	void set_puddles(float p_puddles);
	float get_puddles() const;
	void set_wind(const Vector3 &p_wind);
	Vector3 get_wind() const;
	void set_lens_drops(float p_amount);
	float get_lens_drops() const;
	void set_rain_brightness(float p_brightness);
	float get_rain_brightness() const;
};
