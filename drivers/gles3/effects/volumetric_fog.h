/**************************************************************************/
/*  volumetric_fog.h                                                      */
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

#ifdef GLES3_ENABLED

#include "core/math/projection.h"
#include "core/math/transform_3d.h"
#include "core/object/ref_counted.h"
#include "core/templates/local_vector.h"
#include "drivers/gles3/shaders/effects/volumetric_fog.glsl.gen.h"

namespace GLES3 {

struct FogMaterialData;

// The textures of one view's froxel grid, kept between frames for temporal reprojection.
class VolumetricFogBuffers : public RefCounted {
	GDSOFTCLASS(VolumetricFogBuffers, RefCounted);

public:
	enum Texture {
		TEXTURE_LIT_0, // The lit cells of this frame and of the last one, in turn.
		TEXTURE_LIT_1,
		TEXTURE_FILTER_X,
		TEXTURE_FILTER_Y,
		TEXTURE_RESULT,
		TEXTURE_VOLUME_SCATTERING, // FogVolumes, written together.
		TEXTURE_VOLUME_EMISSION,
		TEXTURE_SHADOWED_LIGHTS,
		TEXTURE_MAX
	};

	Vector3i grid;
	int columns = 0;
	Size2i atlas_size;
	GLuint textures[TEXTURE_MAX] = {};
	GLuint framebuffers[TEXTURE_MAX] = {};

	int current = 0;
	bool has_history = false;
	uint64_t last_frame = 0;
	Transform3D last_cam_transform;

	void configure(const Vector3i &p_grid);
	// Allocates on first use. The volume scattering's framebuffer has the emission as its second attachment.
	bool ensure(Texture p_texture);
	void release(Texture p_texture);
	~VolumetricFogBuffers();
};

// The Compatibility renderer's volumetric fog: a froxel grid like Forward+'s, but filled by fragment passes into a 2D
// atlas, one tile per depth slice. FogVolume materials, then the lights and the last frame's cells, then a blur, then
// the sum from the camera outwards, which scene.glsl and sky.glsl read.
class VolumetricFog {
public:
	static const int MAX_LIGHTS = 128; // Of each of omni, spot and area, as in the shader.
	static const int MAX_DIRECTIONAL_LIGHTS = 8;

	struct Light {
		float position_inv_radius[4] = {};
		float color_attenuation[4] = {};
		float direction_spot_attenuation[4] = {};
		float cos_angle_shadow_opacity[4] = {};
	};

	struct AreaLight {
		float position_inv_radius[4] = {};
		float color_attenuation[4] = {};
		float direction_inv_center_range[4] = {};
		float width[4] = {}; // The sides, in view space.
		float height[4] = {};
	};

	struct DirectionalLight {
		float direction_shadow_opacity[4] = {};
		float color_shadow_index[4] = {};
	};

	// A shadowed omni or spot light, drawn on its own with its shadow map.
	struct ShadowedLight {
		bool omni = true;
		int index = 0; // Into the lights of its kind.
		int shadow_index = 0; // Into the scene's positional shadows.
		GLuint texture = 0;
	};

	struct Volume {
		FogMaterialData *material = nullptr;
		int shape = 0;
		Vector3 size;
		Transform3D transform;
	};

	struct Parameters {
		Vector3i grid;
		Projection cam_projection;
		Transform3D cam_transform;
		uint64_t frame = 0;
		float time = 0.0;

		float density = 0.0;
		Color albedo; // Linear, as all the colors here.
		Color emission; // With its energy.
		float anisotropy = 0.0;
		float length = 64.0;
		float detail_spread = 2.0;
		bool temporal_reprojection = true;
		float temporal_amount = 0.9;
		bool filter = true;

		float ambient_inject = 0.0; // With the ambient light's energy.
		Color ambient_color;
		float sky_contribution = 0.0;
		GLuint radiance = 0; // The sky's radiance cubemap, for the sky's share of the ambient light.
		float radiance_max_lod = 0.0;
		Basis radiance_basis;

		// The unshadowed lights first; the ones drawn with their shadow maps follow them.
		const Light *omni_lights = nullptr;
		const Light *spot_lights = nullptr;
		uint32_t omni_count = 0; // Those lit in one draw.
		uint32_t spot_count = 0;
		uint32_t omni_total = 0;
		uint32_t spot_total = 0;
		const AreaLight *area_lights = nullptr; // Compatibility draws no area light shadows.
		uint32_t area_count = 0;
		const DirectionalLight *directional_lights = nullptr;
		uint32_t directional_count = 0;
		GLuint directional_shadow = 0; // 0 without a shadowed sun.
		const ShadowedLight *shadowed_lights = nullptr;
		uint32_t shadowed_count = 0;

		const Volume *volumes = nullptr;
		uint32_t volume_count = 0;
	};

	// The extent of the grid at the camera and at its end, and where its middle is off the view's axis there (an off-centre
	// projection: a frustum camera, or an XR view), for those who read it.
	static void get_frustum(const Projection &p_projection, float p_length, Vector2 &r_near, Vector2 &r_far, Vector2 &r_near_center, Vector2 &r_far_center);
	static int get_columns(int p_depth) { return Math::ceil(Math::sqrt((float)p_depth)); }
	// The cells of the grid: as in Forward+, the two sides follow the screen's shape.
	static Vector3i get_grid(int p_size, int p_depth, const Size2i &p_screen_size) {
		const float ratio = float(p_screen_size.x) / float(MAX(1, (p_screen_size.x + p_screen_size.y) / 2));
		return Vector3i(MAX(1, int(p_size * ratio)), MAX(1, int(p_size / MAX(0.001f, ratio))), MAX(1, p_depth));
	}

	// Fills the grid. Returns the atlas to read (light in rgb, transmittance in a), or 0.
	GLuint process(const Parameters &p_params, Ref<VolumetricFogBuffers> &r_buffers);

	VolumetricFog();
	~VolumetricFog();

private:
	struct ParamsUBO {
		float to_prev_view[16];
		float cam_transform[16];
		float radiance_basis[16];
		float frustum[4];
		float grid[4];
		float z[4];
		float jitter[4];
		float base_emission_density[4];
		float base_scattering_ambient[4];
		float ambient_color_sky[4];
		uint32_t light_counts[4];
		float frustum_center[4];
		uint32_t area_light_count[4];
	};
	static_assert(sizeof(ParamsUBO) % 16 == 0);

	VolumetricFogShaderGLES3 shader;
	RID shader_version;

	GLuint screen_triangle = 0;
	GLuint screen_triangle_array = 0;
	GLuint params_buffer = 0;
	GLuint omni_buffer = 0;
	GLuint spot_buffer = 0;
	GLuint area_buffer = 0;
	GLuint directional_buffer = 0;

	void _draw_volumes(const Parameters &p_params, VolumetricFogBuffers &p_buffers, const Vector2 &p_near, const Vector2 &p_far, const Vector2 &p_near_center, const Vector2 &p_far_center);
	void _draw_screen_triangle();
};

} // namespace GLES3

#endif // GLES3_ENABLED
