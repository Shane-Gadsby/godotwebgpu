/**************************************************************************/
/*  atmosphere.h                                                          */
/**************************************************************************/
/*                         This file is part of:                          */
/*                             GODOT ENGINE                               */
/*                        https://godotengine.org                         */
/**************************************************************************/
/* Copyright (c) 2014-present Godot Engine contributors (see AUTHORS.md). */
/* Copyright (c) 2007-2014 Juan Linietsky, Ariel Manzur.                  */
/*                                                                        */
/* Permission is hereby granted, free of charge, to any person obtaining  */
/* a copy of this software and associated documentation files (the       */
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
#include "core/math/vector3.h"
#include "servers/rendering/renderer_rd/environment/atmosphere_sun.h"
#include "servers/rendering/renderer_rd/shader_rd.h"
#include "servers/rendering/renderer_rd/shaders/environment/atmosphere.glsl.gen.h"
#include "servers/rendering/renderer_rd/storage_rd/render_scene_buffers_rd.h"
#include "servers/rendering/storage/environment_storage.h"

#define RB_SCOPE_ATMOSPHERE SNAME("Atmosphere")

class RenderDataRD;

namespace RendererRD {

// A physically based atmosphere after Hillaire, "A Scalable and Production Ready Sky and Atmosphere Rendering
// Technique" (EGSR 2020). Environment.atmosphere_* turn it on; it drives the sky, the colour of the sun reaching the
// scene and aerial perspective on everything the scene shaders draw. webgpu_notes/TASKS.md §2.77 has the design.
class Atmosphere {
public:
	// The same pass the shaders were written for: the device must be a native one. WebGPU never compiles any of this
	// (every atmosphere shader group carries a bake requirement the web target cannot meet, and the scene and sky
	// shaders only declare the extra binding when this is true).
	static bool device_supported();
	// The define the scene and sky shaders read, or an empty string where device_supported() is false.
	static String shader_define();

	// Sizes and step counts per RSE::EnvironmentAtmosphereQuality.
	struct QualityLevel {
		Size2i sky_view_size;
		int sky_view_steps;
		Vector3i aerial_size;
		int aerial_steps_per_slice;
	};
	static QualityLevel get_quality_level(uint32_t p_quality);

	struct UBO {
		float rayleigh_scattering[4];
		float mie_scattering[4];
		float mie_extinction[4];
		float ozone_extinction[4];
		float ground_albedo[4];
		float sun[4];
		float cam_right[4];
		float cam_up[4];
		float cam_back[4];
		float steps[4];
		float view_inv_projection[16];
	};

	// One per Forward+ render buffer: the LUTs, and what the frame's passes read of them.
	class RenderBuffersAtmosphere : public RenderBufferCustomDataRD {
		GDCLASS(RenderBuffersAtmosphere, RenderBufferCustomDataRD)

	public:
		bool active = false; // Set by prepare() each frame the atmosphere draws.
		bool aerial_active = false;

		uint32_t quality = UINT32_MAX;
		Size2i sky_view_size;
		Vector3i aerial_size;

		RID transmittance;
		RID multiscatter;
		RID sky_view;
		RID aerial;
		RID ubo;

		UBO last_ubo = {};
		bool luts_valid = false;
		bool sky_view_valid = false;
		bool aerial_valid = false;
		uint32_t sky_revision = 0; // Changes when the sky-view LUT changes enough for the radiance map to want a redraw.
		Vector3 radiance_sun_direction;
		float radiance_camera_radius = 0.0;

		// What this frame's scene and sky shaders read.
		UBO frame_ubo = {};
		float sun_illumination[3] = {}; // The sun's color times its energy, before the atmosphere.
		float sun_direction[3] = {};
		float sun_angular_radius = 0.0;
		float sun_disc_radiance[3] = {}; // Seen through the atmosphere, times the Environment's disc intensity.
		float bottom_radius = 6360.0;
		float camera_radius = 6360.0;
		float intensity = 1.0;
		float aerial_inv_length = 0.0;
		float aerial_depth_exponent = 0.5;
		float aerial_strength = 0.0;
		float aerial_color[4] = { 1, 1, 1, 0 }; // rgb: the hue, luminance 1; a: how far the inscatter is mixed towards it.
		bool affects_sky = true;

		virtual void configure(RenderSceneBuffersRD *p_render_buffers) override {}
		virtual void free_data() override;

		void ensure(uint32_t p_quality);
		void free_textures();
		~RenderBuffersAtmosphere();
	};

	static Atmosphere *get_singleton() { return singleton; }

	Atmosphere();
	~Atmosphere();

	// Reads the Environment, finds the sun and decides whether the atmosphere draws this frame. Fills
	// p_render_data->atmosphere_sun for the light buffers and the render buffers' frame state for the shaders. CPU only.
	// Call before anything reads those, at the start of the frame.
	void prepare(RenderDataRD *p_render_data);

	// Runs the LUT passes that changed. Needs prepare() first, and runs before the sky is drawn.
	void dispatch(RenderDataRD *p_render_data);

private:
	enum Mode {
		MODE_TRANSMITTANCE,
		MODE_MULTISCATTER,
		MODE_SKY_VIEW,
		MODE_AERIAL,
		MODE_MAX,
	};

	static Atmosphere *singleton;

	AtmosphereShaderRD shader;
	RID shader_version;
	RID pipelines[MODE_MAX];

	RID linear_sampler;

	void _fill_model(const RendererEnvironmentStorage::Atmosphere &p_settings, UBO &r_ubo, AtmosphereSunAttenuation &r_attenuation) const;
	void _dispatch_pass(Mode p_mode, RID p_ubo, RID p_dest, const Vector3i &p_size, RID p_transmittance, RID p_multiscatter);
};

} // namespace RendererRD
