/**************************************************************************/
/*  atmosphere_preset.h                                                   */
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
#include "core/math/color.h"

class Environment;

// The medium of a physically based atmosphere as a resource: the planet's size, the three scattering and absorbing
// media and their colours. Environment.atmosphere_preset uses it in place of the Environment's own medium properties,
// so one resource can be shared by every scene on a planet (webgpu_notes/TASKS.md section 2.77, phase 2).
class AtmospherePreset : public Resource {
	GDCLASS(AtmospherePreset, Resource);

public:
	enum Preset {
		PRESET_EARTH,
		PRESET_MARS_DUST,
		PRESET_ALIEN_GREEN,
		PRESET_CUSTOM,
	};

private:
	Preset preset = PRESET_EARTH;

	float planet_radius = 6360000.0;
	float atmosphere_height = 100000.0;
	Color ground_albedo = Color(0.3, 0.3, 0.3);
	Color rayleigh_scattering = Color(0.1753, 0.4096, 1.0);
	float rayleigh_density = 1.0;
	float rayleigh_scale_height = 8000.0;
	Color mie_color = Color(1, 1, 1);
	float mie_density = 1.0;
	float mie_anisotropy = 0.8;
	float mie_scale_height = 1200.0;
	float ozone_density = 1.0;
	Color ozone_absorption = Color(0.3455, 1.0, 0.0452);

	void _changed_by_property();

protected:
	static void _bind_methods();

public:
	void set_preset(Preset p_preset);
	Preset get_preset() const;
	// Loads the values of a built in preset into the properties (and leaves the others alone for PRESET_CUSTOM).
	void load_preset(Preset p_preset);
	// Copies the medium into an Environment's own atmosphere_* properties, to tweak from there.
	void apply_to(const Ref<Environment> &p_environment) const;

	void set_planet_radius(float p_value);
	float get_planet_radius() const;
	void set_atmosphere_height(float p_value);
	float get_atmosphere_height() const;
	void set_ground_albedo(const Color &p_value);
	Color get_ground_albedo() const;
	void set_rayleigh_scattering(const Color &p_value);
	Color get_rayleigh_scattering() const;
	void set_rayleigh_density(float p_value);
	float get_rayleigh_density() const;
	void set_rayleigh_scale_height(float p_value);
	float get_rayleigh_scale_height() const;
	void set_mie_color(const Color &p_value);
	Color get_mie_color() const;
	void set_mie_density(float p_value);
	float get_mie_density() const;
	void set_mie_anisotropy(float p_value);
	float get_mie_anisotropy() const;
	void set_mie_scale_height(float p_value);
	float get_mie_scale_height() const;
	void set_ozone_density(float p_value);
	float get_ozone_density() const;
	void set_ozone_absorption(const Color &p_value);
	Color get_ozone_absorption() const;

	AtmospherePreset();
};

VARIANT_ENUM_CAST(AtmospherePreset::Preset);
