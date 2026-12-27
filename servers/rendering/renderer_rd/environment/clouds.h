/**************************************************************************/
/*  clouds.h                                                              */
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

#include "core/math/basis.h"
#include "core/math/projection.h"
#include "core/math/vector3.h"
#include "core/templates/local_vector.h"
#include "servers/rendering/renderer_rd/environment/atmosphere.h"
#include "servers/rendering/renderer_rd/pipeline_cache_rd.h"
#include "servers/rendering/renderer_rd/shader_rd.h"
#include "servers/rendering/renderer_rd/shaders/environment/clouds.glsl.gen.h"
#include "servers/rendering/renderer_rd/shaders/environment/clouds_compose.glsl.gen.h"
#include "servers/rendering/renderer_rd/storage_rd/render_scene_buffers_rd.h"
#include "servers/rendering/storage/environment_storage.h"

#define RB_SCOPE_CLOUDS SNAME("VolumetricClouds")

class RenderDataRD;

namespace RendererRD {

// Volumetric clouds: a raymarched shell above the atmosphere's planet, resolved over time at a fraction of the frame's
// size, laid over the sky by depth, and casting a shadow map the scene shaders read. webgpu_notes/TASKS.md section 2.80
// has the design.
class Clouds {
public:
	// The clouds ride on the atmosphere (the sun's light, the sky's ambient and the aerial perspective all come from its
	// tables), so they exist wherever its scene half does, and on the web only for a project that uses them
	// (SceneFeatureTextures::CLOUD_SHADOW, webgpu_notes/TASKS.md 2.80 "On the web").
	static bool device_supported();
	// The define the scene shader reads for the cloud shadow's binding (41), or an empty string where device_supported() is
	// false: the same answer, so the shadow texture is declared exactly when something can bind it.
	static String shader_define();

	struct QualityLevel {
		float scale; // The trace image's size, as a fraction of the frame's.
		int vertical_steps; // Steps through the layer's thickness; slanted rays take more.
		int max_steps;
		int light_steps; // Toward the sun.
		bool detail; // The detail erosion.
		int shadow_size;
		int shadow_steps;
		int light_every = 1; // A march toward the sun at every n-th sample of a ray; the samples between take the last one's light.
		float stop_transmittance = 0.02f; // A ray ends when what is left of the sky is under this.
	};
	static QualityLevel get_quality_level(uint32_t p_quality);

	struct UBO {
		float cam_right[4];
		float cam_up[4];
		float cam_back[4];
		float cam_delta[4];
		float sun[4];
		float illum[4];
		float planet[4];
		float shell[4];
		float atm[4];
		float ground[4];
		float look0[4];
		float look1[4];
		float weather[4];
		float shape[4];
		float detail[4];
		float quality[4];
		float sizes[4];
		float shadow_right[4];
		float shadow_up[4];
		float tint[4];
		float ambient[4];
		float aerial_hue[4];
		float trace2[4];
		float overcast[4];
		float view_inv_projection[16];
		float reproject[16];
	};

	// One per Forward+ render buffer: the trace, the history it resolves into and the shadow map.
	class RenderBuffersClouds : public RenderBufferCustomDataRD {
		GDCLASS(RenderBuffersClouds, RenderBufferCustomDataRD)

	public:
		bool active = false; // Set by prepare() each frame the clouds draw.
		bool shadow_active = false;

		uint32_t quality = UINT32_MAX;
		Size2i trace_size;
		Size2i frame_size;
		int shadow_size = 0;

		RID cur_color; // This frame's trace.
		RID cur_dist;
		RID hist_color[2]; // The resolved clouds, ping-ponged.
		RID hist_dist[2];
		RID shadow;
		RID ubo;
		int hist_index = 0; // The one holding the latest resolve.
		bool history_valid = false;
		uint32_t frame = 0;

		// The camera as the last resolved frame had it.
		bool have_prev = false;
		Vector3 prev_position;
		Basis prev_basis;
		Projection prev_projection; // The view projection as the shaders had it, before the depth correction.

		UBO frame_ubo = {};
		float view_inv_projection_push[16] = {};

		// What the scene shaders read of the shadow map.
		float shadow_strength = 1.0;
		float shadow_inv_extent = 0.0;
		float shadow_base_y = 0.0;
		float shadow_top_y = 0.0;
		float shadow_right[3] = {};
		float shadow_up[3] = {};
		float shadow_offset_a = 0.0;
		float shadow_offset_b = 0.0;
		float shadow_sun[3] = {};

		virtual void configure(RenderSceneBuffersRD *p_render_buffers) override;
		virtual void free_data() override;

		void ensure(uint32_t p_quality, const Size2i &p_trace_size, const Size2i &p_frame_size, int p_shadow_size);
		void free_textures();
		RID get_result_color() const { return hist_color[hist_index]; }
		RID get_result_dist() const { return hist_dist[hist_index]; }
		~RenderBuffersClouds();
	};

	static Clouds *get_singleton() { return singleton; }

	Clouds();
	~Clouds();

	// Reads the Environment and the atmosphere's frame, and decides whether the clouds draw this frame. CPU only; call
	// after Atmosphere::prepare() and before anything reads the render buffers' cloud data (the scene's uniform buffer).
	void prepare(RenderDataRD *p_render_data, float p_time);

	// Loads the shaders and makes the pipelines now, which otherwise wait for the first Environment that draws clouds.
	// The shader baker calls it so that a bake holds them.
	void enable_on_demand_shaders();

	// The noise and the shadow map, before the opaque pass reads it. Needs prepare() and Atmosphere::dispatch() first.
	void dispatch(RenderDataRD *p_render_data);

	// The trace (each ray stopped at the depth texture's nearest surface in its texel) and the resolve, then lays the clouds
	// over the colour texture by that depth (a framebuffer of the colour alone, so the depth can be read), after the sky.
	void compose(RenderDataRD *p_render_data, RID p_color_texture, RD::TextureSamples p_samples, RID p_depth_texture);

private:
	enum Mode {
		MODE_NOISE_WEATHER,
		MODE_NOISE_SHAPE,
		MODE_NOISE_DETAIL,
		MODE_TRACE,
		MODE_RESOLVE,
		MODE_SHADOW,
		MODE_MAX,
	};

	struct ComposePushConstant {
		float view_inv_projection[16];
		float params[4];
	};

	static Clouds *singleton;

	CloudsShaderRD shader;
	RID shader_version;
	RID pipelines[MODE_MAX];
	bool passes_ready = false; // The shader groups are on and the pipelines made.

	void _ensure_passes();

	CloudsComposeShaderRD compose_shader;
	RID compose_shader_version;
	PipelineCacheRD compose_pipelines[RD::TEXTURE_SAMPLES_MAX];
	bool compose_pipeline_ready[RD::TEXTURE_SAMPLES_MAX] = {};

	RID noise_weather;
	RID noise_shape;
	RID noise_detail;
	bool noise_ready = false;

	RID linear_clamp_sampler;
	RID linear_repeat_sampler;
	RID nearest_sampler;

	void _generate_noise();
	void _dispatch(Mode p_mode, RID p_ubo, const LocalVector<RD::Uniform> &p_images, const LocalVector<RD::Uniform> &p_textures, const Vector3i &p_groups);
};

} // namespace RendererRD
