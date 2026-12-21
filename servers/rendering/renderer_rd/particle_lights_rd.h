/**************************************************************************/
/*  particle_lights_rd.h                                                  */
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

#include "core/templates/local_vector.h"
#include "servers/rendering/renderer_rd/cluster_builder_rd.h"
#include "servers/rendering/renderer_rd/shaders/particle_lights.glsl.gen.h"
#include "servers/rendering/renderer_rd/storage_rd/particles_storage.h"

namespace RendererRD {

// Lights made by GPUParticles3D (GPUParticles3D.particle_lights_enabled). Each emitter asks for a number of clustered
// omni lights; a compute pass picks one particle for each and writes the light and its cluster element straight into
// the buffers Forward+ reads, so the particles never leave the GPU and the CPU never sees how many are alive.
// The lights have no shadows and no volumetric fog contribution. webgpu_notes/TASKS.md section 2.78 has the design.
class ParticleLightsRD {
public:
	// Any device that has compute: the shader reads the particle buffer as a float array and writes the light and the
	// cluster element buffers as storage buffers, on WebGPU too (webgpu_notes/TASKS.md section 2.78).
	static bool device_supported();

	ParticleLightsRD();
	~ParticleLightsRD();

	// Loads the shader and makes the pipeline now, which otherwise wait for the first frame with a particle light.
	// The shader baker calls it so that a bake holds them.
	void enable_on_demand_shaders();

	// Reserves lights in p_builder for the emitters nearest the camera, up to the quality's cap, and fills them.
	// Call after the frame's real lights are in the builder and before it bakes. Returns the lights made.
	uint32_t add_to_cluster(ClusterBuilderRD *p_builder, RID p_omni_light_buffer, uint32_t p_max_lights, float p_exposure_normalization, bool p_physical_light_units);

private:
	struct PushConstant {
		float particle_to_view[16];

		float color[3];
		float energy;

		uint32_t amount;
		uint32_t trail_size;
		uint32_t particle_floats;
		uint32_t light_count;

		uint32_t first_light;
		uint32_t first_element;
		float range;
		float sphere_overfit;

		float z_near;
		float z_far;
		uint32_t orthogonal;
		uint32_t pad;
	};

	ParticleLightsShaderRD shader;
	RID shader_version;
	RID pipeline;
	bool shader_ready = false; // The shader group is on and the pipeline made.
	void _ensure_shader();
	LocalVector<ParticlesStorage::LightEmitter> emitters;
};

} // namespace RendererRD
