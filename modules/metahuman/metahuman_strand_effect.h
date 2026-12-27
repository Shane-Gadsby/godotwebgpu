/**************************************************************************/
/*  metahuman_strand_effect.h                                             */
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

#include "metahuman_strand_data.h"

#include "core/math/projection.h"
#include "core/object/ref_counted.h"
#include "core/os/mutex.h"

#ifdef RD_ENABLED
#include "servers/rendering/renderer_rd/effects/strand_hair.h"
#endif

struct MetaHumanStrandGPU;

// Draws MetaHumanStrandData grooms: every strand at its true width, rasterised in compute with coverage
// below a pixel and shaded, for Forward+ to lay over the opaque scene (RendererRD::StrandHairSource). One a
// viewport: its MetaHumanStrandHair nodes hand it their heads and the scene's lights each frame.
class MetaHumanStrandEffect : public RefCounted {
	GDCLASS(MetaHumanStrandEffect, RefCounted);

public:
	static constexpr int MAX_INSTANCES = 64;
	static constexpr int MAX_DIRECTIONAL_LIGHTS = 4;
	static constexpr int MAX_LOCAL_LIGHTS = 8;

	struct Instance {
		Ref<MetaHumanStrandData> data;
		Transform3D transform; // World from the groom's space.
		Transform3D previous_transform; // The same, last frame.
	};

	enum LightType {
		LIGHT_DIRECTIONAL,
		LIGHT_OMNI,
		LIGHT_SPOT,
	};

	struct Light {
		LightType type = LIGHT_DIRECTIONAL;
		Color color; // Linear, energy included.
		Vector3 position;
		Vector3 direction; // Towards a directional light, a spot's axis.
		float range = 0.0;
		float decay = 1.0;
		float spot_angle = 45.0; // Degrees.
		float spot_attenuation = 1.0;
	};

	struct Frame {
		LocalVector<Instance> instances;
		LocalVector<Light> lights;
		Color ambient; // Linear.
	};

private:
	Mutex mutex;
	Frame frame;
	// Render thread only.
	MetaHumanStrandGPU *gpu = nullptr;

	float decimation_pixel_size = 0.0006;
	float decimation_minimum = 0.04;

	Dictionary statistics;

protected:
	static void _bind_methods();

public:
	void set_frame(const Frame &p_frame);
#ifdef RD_ENABLED
	// Draws the frame's hair into p_output's textures; on the render thread.
	bool draw(const RendererRD::StrandHairSource::Input &p_input, RendererRD::StrandHairSource::Output &r_output);
#endif
	// Makes p_effect what the renderer draws for the render target, or, when null, stops drawing there.
	static void attach(RID p_render_target, const Ref<MetaHumanStrandEffect> &p_effect);

	void set_decimation_pixel_size(float p_size) { decimation_pixel_size = p_size; }
	float get_decimation_pixel_size() const { return decimation_pixel_size; }
	void set_decimation_minimum(float p_share) { decimation_minimum = p_share; }
	float get_decimation_minimum() const { return decimation_minimum; }
	// What the last frame drew: instances, segments, lights.
	Dictionary get_statistics();

	// The share of strands to draw where a pixel covers p_pixel_size meters.
	static float decimation_share(float p_pixel_size, float p_full_detail_pixel_size, float p_minimum);

	MetaHumanStrandEffect();
	~MetaHumanStrandEffect();
};
