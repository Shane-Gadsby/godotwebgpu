/**************************************************************************/
/*  ocean_gpu.h                                                           */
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

#include "core/math/projection.h"
#include "servers/rendering/renderer_rd/shader_rd.h"
#include "servers/rendering/rendering_device.h"

#include "modules/water/ocean_fft.glsl.gen.h"
#include "modules/water/water_shore.glsl.gen.h"
#include "modules/water/ocean_spectrum.h"

// The GPU half of the ocean: it turns the initial spectrum into displacement and slope textures, every frame, in two
// compute passes per cascade set. Every method runs on the render thread. See webgpu_notes/TASKS.md section 2.79.
class OceanGPU {
public:
	struct FrameParams {
		float time = 0.0f; // Already wrapped to OceanSpectrum::LOOP_PERIOD.
		float choppiness = 1.0f;
		float foam_bias = 0.0f;
		float foam_gain = 1.0f;
		float foam_decay = 0.9f;
		float tile_length[OceanSpectrum::MAX_CASCADES] = {};
	};

	// What the shore simulation needs each frame. Distances in meters, times in seconds.
	struct ShoreParams {
		float tile_length[OceanSpectrum::MAX_CASCADES] = {};
		float time = 0.0f;
		float dt = 0.0f;
		float level = 0.0f;
		float wave_height = 1.0f;
		float period = 7.0f;
		float breaker_index = 0.78f;
		float dry_rate = 0.004f;
		float foam_decay = 0.6f;
		float shore_amount = 1.0f;
		float fft_floor = 0.15f;
	};

private:
	struct PushConstant {
		float tile_length[4];
		float time;
		float choppiness;
		float foam_bias;
		float foam_gain;
		float foam_decay;
		float pad[3];
	};

	struct ShoreGatherPush {
		float inv_proj[16];
		float cam_y;
		float near_d;
		float far_d;
		float texel;
		int32_t size;
		int32_t pad[3];
	};
	struct ShoreSimPush {
		float cascade_len[4];
		float origin[2];
		float prev_origin[2];
		float texel;
		float level;
		float time;
		float dt;
		float wave_height;
		float period;
		float gamma;
		float dry_rate;
		float foam_decay;
		float shore_amount;
		float fft_floor;
		int32_t size;
		int32_t reanchor;
		int32_t cascades;
		int32_t pad;
	};
	struct ShoreShared {
		WaterShoreShaderRD shader;
		RID version;
		RID pipelines[2]; // Gather, simulate.
		int users = 0;
	};
	static ShoreShared *shore_shared;

	// The shaders and pipelines, shared by every ocean and freed with the last one.
	struct Shared {
		OceanFftShaderRD shader;
		RID version;
		RID pipelines[3][2]; // Size (128, 256, 512) by pass (rows, columns).
		int users = 0;
	};
	static Shared *shared;

	int resolution = 0;
	int cascades = 0;
	int size_index = 0;
	RID h0_tex;
	RID inter_tex;
	RID disp_tex;
	RID norm_tex;
	RID rows_set;
	RID cols_set;

	// The shore: a square window of the world, its ground, and the waves and swash that run on it.
	int shore_size = 0;
	float shore_texel = 1.0f;
	Vector2 shore_origin;
	Vector2 shore_prev_origin;
	bool shore_has_ground = false;
	bool shore_reanchor = false;
	RID shore_ground_tex;
	RID shore_wave_tex;
	RID shore_swash_tex;
	RID shore_prev_wave_tex;
	RID shore_prev_swash_tex;
	RID shore_sampler_clamp;
	RID shore_sampler_repeat;
	RID shore_gather_set;
	RID shore_sim_set;
	RID shore_gather_depth; // The depth texture the gather set was made for.
	void _free_shore();

	void _free_textures();
	bool _create(int p_resolution, int p_cascades);

public:
	// True when this device can run the passes: a native Vulkan Forward+ device with enough compute shared memory.
	static bool device_supported(int p_resolution);
	static OceanGPU *create(int p_resolution, int p_cascades);
	~OceanGPU();

	int get_resolution() const { return resolution; }
	int get_cascades() const { return cascades; }
	RID get_displacement_texture() const { return disp_tex; }
	RID get_normal_texture() const { return norm_tex; }

	// The shore data. create_shore() makes the maps for a window of p_size texels a side; shore_gather() fills the ground
	// map from the depth of a top down orthographic capture whose texel is p_texel meters and whose corner is at
	// p_origin (world xz); shore_update() runs the waves and the swash on it. Render thread, like everything here.
	bool create_shore(int p_size);
	bool has_shore() const { return shore_size > 0; }
	bool shore_ready() const { return shore_has_ground; }
	RID get_shore_ground_texture() const { return shore_ground_tex; }
	RID get_shore_wave_texture() const { return shore_wave_tex; }
	RID get_shore_swash_texture() const { return shore_swash_tex; }
	Vector2 get_shore_origin() const { return shore_origin; }
	void shore_gather(RID p_depth, const Projection &p_projection, float p_camera_y, float p_near, float p_far, float p_texel, const Vector2 &p_origin);
	void shore_update(const ShoreParams &p_params);

	// Uploads the initial spectrum of every cascade (RGBA32F bytes) and clears the foam.
	void set_spectrum(const Vector<Vector<uint8_t>> &p_h0_layers);
	void update(const FrameParams &p_params);
	static void destroy(OceanGPU *p_ocean);
};
