/**************************************************************************/
/*  acoustic_material.h                                                   */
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

// What sound does at a collider: how much of it gets through and how much of its highs (dynamic occlusion,
// servers/audio/audio_occlusion.h), and how much of it a reflection takes (the path-traced reverb,
// servers/audio/audio_reverb.h). Looked up through a table with one material per physics layer (AudioServer) and
// AcousticSurface3D, which overrides it for one collider.
class AcousticMaterial : public Resource {
	GDCLASS(AcousticMaterial, Resource);

	float transmission = 0.3f;
	float cutoff_frequency = 1500.0f;
	float absorption = 0.2f;
	float high_frequency_absorption = 0.3f;
	// Below 0: the same as transmission and as absorption (what a resource saved before these were added has).
	float low_frequency_transmission = SAME;
	float mid_frequency_absorption = SAME;

protected:
	static void _bind_methods();

public:
	static constexpr float SAME = -1.0f;

	// Defaults that a sound heard through a closed wall of a building would roughly have.
	static constexpr float DEFAULT_TRANSMISSION = 0.3f;
	static constexpr float DEFAULT_CUTOFF_FREQUENCY = 1500.0f;
	static constexpr float DEFAULT_ABSORPTION = 0.2f;
	static constexpr float DEFAULT_HIGH_FREQUENCY_ABSORPTION = 0.3f;

	void set_transmission(float p_transmission);
	float get_transmission() const;
	void set_cutoff_frequency(float p_cutoff_frequency);
	float get_cutoff_frequency() const;
	void set_absorption(float p_absorption);
	float get_absorption() const;
	void set_high_frequency_absorption(float p_absorption);
	float get_high_frequency_absorption() const;
	void set_low_frequency_transmission(float p_transmission);
	float get_low_frequency_transmission() const;
	void set_mid_frequency_absorption(float p_absorption);
	float get_mid_frequency_absorption() const;

	// The values used, the ones left to follow filled in.
	float get_effective_low_transmission() const { return low_frequency_transmission < 0.0f ? transmission : low_frequency_transmission; }
	float get_effective_mid_absorption() const { return mid_frequency_absorption < 0.0f ? absorption : mid_frequency_absorption; }

	AcousticMaterial() {}
};
