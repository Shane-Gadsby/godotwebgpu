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
	// The atmosphere has two halves, and a device can have one without the other.
	//
	// The sky half (sky_supported()): the transmittance, multiple scattering and sky-view look-up textures, computed in
	// compute passes, and the sky shader that reads them (sun and moon discs, stars, the sky colour, the radiance map
	// the sun drives). It needs compute and rgba16f storage textures, which every RenderingDevice has, WebGPU included.
	//
	// The scene half (device_supported()): the aerial perspective volume and the scene shader's extra bindings (39 and
	// 45) that read it. Forward+'s scene fragment stage on the web has little room for them (webgpu_notes/TASKS.md
	// 4.122), so there it is true only for a project that uses the atmosphere (SceneFeatureTextures::AERIAL_PERSPECTIVE,
	// which the shader baker answers for a web target from the same project scan); every native driver says yes.
	// The aerial shader group carries a bake requirement the baker marks unmet for a web target without it, and the
	// scene shader only declares its extra bindings when this is true.
	static bool sky_supported();
	static bool device_supported();
	// The define the sky shader reads, or an empty string where sky_supported() is false.
	static String sky_shader_define();
	// The define the scene shader reads, or an empty string where device_supported() is false.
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
		float extra[4]; // x: the sun's slot in the directional light buffer.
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
		// The moon's own sky-view and aerial perspective textures and parameters, made when a moon is in use.
		RID sky_view_moon;
		RID aerial_moon;
		RID ubo_moon;
		// The shafts' volume is made in two passes, through these.
		RID aerial_segment_scattering;
		RID aerial_segment_transmittance;

		UBO last_ubo = {};
		UBO last_ubo_moon = {};
		bool moon_valid = false;
		bool aerial_moon_valid = false;
		bool luts_valid = false;
		bool sky_view_valid = false;
		bool aerial_valid = false;
		uint32_t sky_revision = 0; // Changes when the sky-view LUT changes enough for the radiance map to want a redraw.
		Vector3 radiance_sun_direction;
		float radiance_camera_radius = 0.0;

		// What this frame's scene and sky shaders read.
		UBO frame_ubo = {};
		UBO frame_ubo_moon = {};
		float sun_illumination[3] = {}; // The sun's color times its energy, before the atmosphere.
		float sun_direction[3] = {};
		float sun_angular_radius = 0.0;
		float sun_disc_radiance[3] = {}; // The sun's illumination times the Environment's disc intensity; the sky shader dims it by the air.
		float sun_limb_darkening = 1.0;
		float sun_corona = 0.0;
		float sun_corona_size = 4.0;
		float top_radius = 6460.0;
		float shafts = 0.0; // Strength of the shadowed light shafts in the aerial volume; 0 is off.
		bool shafts_active = false; // This frame's sun has a shadow map the aerial volume can read.
		uint32_t shafts_light_index = 0; // The sun's slot in the directional light buffer.
		bool moon_active = false;
		float moon_direction[3] = {};
		float moon_illumination[3] = {};
		float moon_angular_radius = DEFAULT_SUN_ANGULAR_RADIUS;
		float moon_disc_intensity = 1.0;
		float stars_intensity = 0.0;
		float milky_way_intensity = 0.0;
		float stars_basis[3][3] = { { 1, 0, 0 }, { 0, 1, 0 }, { 0, 0, 1 } };
		float bottom_radius = 6360.0;
		float camera_radius = 6360.0;
		float intensity = 1.0;
		float aerial_inv_length = 0.0;
		float aerial_depth_exponent = 0.5;
		float aerial_strength = 0.0;
		float aerial_color[4] = { 1, 1, 1, 0 }; // rgb: the hue, luminance 1; a: how far the inscatter is mixed towards it.
		// The overcast dome (Environment.atmosphere_overcast), times the intensity: its zenith radiance and the amount in a,
		// and what the ground below the horizon sends back. radiance_overcast is what the radiance map was last drawn with.
		float overcast[4] = {};
		float overcast_ground[3] = {};
		float radiance_overcast[4] = {};
		bool affects_sky = true;

		virtual void configure(RenderSceneBuffersRD *p_render_buffers) override {}
		virtual void free_data() override;

		void ensure(uint32_t p_quality);
		void ensure_moon();
		void ensure_segments();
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

	// The aerial perspective volume when the sun's shadows are in it (Environment.atmosphere_shafts): needs the light
	// buffer and the directional shadow atlas, so it runs once the shadows are drawn and the lights uploaded.
	void dispatch_shafts(RenderDataRD *p_render_data, uint32_t p_directional_light_count);

	// Loads the shaders and makes the pipelines now, which otherwise wait for the first Environment that uses the atmosphere.
	// The shader baker calls it so that a bake holds them.
	void enable_on_demand_shaders();

private:
	enum Mode {
		// Sky half (shader group GROUP_SKY).
		MODE_TRANSMITTANCE,
		MODE_MULTISCATTER,
		MODE_SKY_VIEW,
		// Scene half (shader group GROUP_AERIAL, only with device_supported()).
		MODE_AERIAL,
		MODE_AERIAL_SEGMENTS, // The shafts' volume, first half: every slice on its own thread, reading the sun's shadow map.
		MODE_AERIAL_COMBINE, // Its second half: the slices laid end to end.
		MODE_MAX,
	};

	enum ShaderGroup {
		GROUP_SKY,
		GROUP_AERIAL,
	};

	static Atmosphere *singleton;

	AtmosphereShaderRD shader;
	RID shader_version;
	RID pipelines[MODE_MAX];
	bool aerial_supported = false; // device_supported() when the passes were made: no aerial pipeline exists otherwise.
	bool passes_ready = false; // The shader groups are on and the pipelines made.

	void _ensure_passes();

	RID linear_sampler;
	RID point_sampler;

	void _fill_model(const RendererEnvironmentStorage::Atmosphere &p_settings, UBO &r_ubo, AtmosphereSunAttenuation &r_attenuation) const;
	void _dispatch_pass(Mode p_mode, RID p_ubo, RID p_dest, const Vector3i &p_size, RID p_transmittance, RID p_multiscatter, RID p_light_buffer = RID(), RID p_shadow_atlas = RID(), RID p_extra_a = RID(), RID p_extra_b = RID());
};

} // namespace RendererRD
