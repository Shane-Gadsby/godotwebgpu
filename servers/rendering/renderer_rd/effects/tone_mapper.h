/**************************************************************************/
/*  tone_mapper.h                                                         */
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

#include "servers/rendering/renderer_rd/pipeline_cache_rd.h"
#include "servers/rendering/renderer_rd/shaders/effects/tonemap.glsl.gen.h"
#include "servers/rendering/renderer_rd/shaders/effects/tonemap_mobile.glsl.gen.h"
#include "servers/rendering/renderer_rd/storage_rd/render_buffer_custom_data_rd.h"
#include "servers/rendering/storage/camera_attributes_storage.h"
#include "servers/rendering/storage/environment_storage.h"

class RenderSceneBuffersRD;

namespace RendererRD {

// A viewport's own CameraEffects uniform buffer (camera_effects_inc.glsl). Each viewport has one, so several viewports
// in a frame never share a buffer whose contents change between their tonemap passes.
class CameraEffectsBufferRD : public RenderBufferCustomDataRD {
	GDCLASS(CameraEffectsBufferRD, RenderBufferCustomDataRD);

public:
	RID buffer;
	CameraEffectsUBO contents; // What the buffer holds, to skip uploads when nothing changed.

	virtual void configure(RenderSceneBuffersRD *p_render_buffers) override {}
	virtual void free_data() override;
	~CameraEffectsBufferRD();
};

// A viewport's own EnvironmentEffects uniform buffer (environment_effects_inc.glsl), for the same reason.
class EnvironmentEffectsBufferRD : public RenderBufferCustomDataRD {
	GDCLASS(EnvironmentEffectsBufferRD, RenderBufferCustomDataRD);

public:
	RID buffer;
	RendererEnvironmentStorage::EnvironmentEffectsUBO contents; // What the buffer holds, to skip uploads when nothing changed.

	virtual void configure(RenderSceneBuffersRD *p_render_buffers) override {}
	virtual void free_data() override;
	~EnvironmentEffectsBufferRD();
};

class ToneMapper {
private:
	bool using_mobile_version = false;
	enum TonemapMode {
		TONEMAP_MODE_NORMAL,
		TONEMAP_MODE_BICUBIC_GLOW_FILTER,
		TONEMAP_MODE_1D_LUT,
		TONEMAP_MODE_BICUBIC_GLOW_FILTER_1D_LUT,

		TONEMAP_MODE_NORMAL_MULTIVIEW,
		TONEMAP_MODE_BICUBIC_GLOW_FILTER_MULTIVIEW,
		TONEMAP_MODE_1D_LUT_MULTIVIEW,
		TONEMAP_MODE_BICUBIC_GLOW_FILTER_1D_LUT_MULTIVIEW,

		// The same eight with the camera effects compiled in (USE_CAMERA_EFFECTS): this plus one of the above.
		TONEMAP_MODE_CAMERA_EFFECTS,
		TONEMAP_MODE_MAX = TONEMAP_MODE_CAMERA_EFFECTS * 2
	};

	enum TonemapModeMobile {
		TONEMAP_MOBILE_MODE_NORMAL,
		TONEMAP_MOBILE_MODE_1D_LUT,
		TONEMAP_MOBILE_MODE_SUBPASS,
		TONEMAP_MOBILE_MODE_SUBPASS_1D_LUT,

		TONEMAP_MOBILE_MODE_NORMAL_MULTIVIEW,
		TONEMAP_MOBILE_MODE_1D_LUT_MULTIVIEW,
		TONEMAP_MOBILE_MODE_SUBPASS_MULTIVIEW,
		TONEMAP_MOBILE_MODE_SUBPASS_1D_LUT_MULTIVIEW,

		// The same eight with the camera effects compiled in (USE_CAMERA_EFFECTS): this plus one of the above.
		TONEMAP_MOBILE_MODE_CAMERA_EFFECTS,
		TONEMAP_MOBILE_MODE_MAX = TONEMAP_MOBILE_MODE_CAMERA_EFFECTS * 2
	};

	enum Flags {
		TONEMAP_FLAG_USE_BCS = (1 << 0),
		TONEMAP_FLAG_USE_GLOW = (1 << 1),
		TONEMAP_FLAG_USE_AUTO_EXPOSURE = (1 << 2),
		TONEMAP_FLAG_USE_COLOR_CORRECTION = (1 << 3),
		TONEMAP_FLAG_USE_FXAA = (1 << 4),
		TONEMAP_FLAG_USE_8_BIT_DEBANDING = (1 << 5),
		TONEMAP_FLAG_CONVERT_TO_SRGB = (1 << 6),
		TONEMAP_FLAG_USE_WHITE_BALANCE = (1 << 7),
		// Bits 8-23 hold the packed CameraAttributes LUT parameters.
		TONEMAP_FLAG_CAMERA_LUT_SHIFT = 8,
		// The 3D color correction LUT holds lattice points (the Environment's color grading LUT), not texel centers.
		TONEMAP_FLAG_COLOR_CORRECTION_LATTICE = (1 << 24),
		// Write alpha 1 (TonemapSettings::opaque_alpha).
		TONEMAP_FLAG_OPAQUE_ALPHA = (1 << 25),
	};

	enum FlagsMobile {
		TONEMAP_MOBILE_FLAG_USE_BCS = (1 << 0),
		TONEMAP_MOBILE_FLAG_USE_GLOW = (1 << 1),
		TONEMAP_MOBILE_FLAG_USE_GLOW_MAP = (1 << 2),
		TONEMAP_MOBILE_FLAG_USE_COLOR_CORRECTION = (1 << 3),
		TONEMAP_MOBILE_FLAG_USE_FXAA = (1 << 4),
		TONEMAP_MOBILE_FLAG_USE_8_BIT_DEBANDING = (1 << 5),
		TONEMAP_MOBILE_FLAG_USE_10_BIT_DEBANDING = (1 << 6),
		TONEMAP_MOBILE_FLAG_CONVERT_TO_SRGB = (1 << 7),

		TONEMAP_MOBILE_FLAG_TONEMAPPER_LINEAR = (1 << 8),
		TONEMAP_MOBILE_FLAG_TONEMAPPER_REINHARD = (1 << 9),
		TONEMAP_MOBILE_FLAG_TONEMAPPER_FILMIC = (1 << 10),
		TONEMAP_MOBILE_FLAG_TONEMAPPER_ACES = (1 << 11),
		TONEMAP_MOBILE_FLAG_TONEMAPPER_AGX = (1 << 12),

		TONEMAP_MOBILE_FLAG_GLOW_MODE_ADD = (1 << 13),
		TONEMAP_MOBILE_FLAG_GLOW_MODE_SCREEN = (1 << 14),
		TONEMAP_MOBILE_FLAG_GLOW_MODE_SOFTLIGHT = (1 << 15),
		TONEMAP_MOBILE_FLAG_GLOW_MODE_REPLACE = (1 << 16),
		TONEMAP_MOBILE_FLAG_GLOW_MODE_MIX = (1 << 17),
		TONEMAP_MOBILE_FLAG_USE_WHITE_BALANCE = (1 << 18),
		TONEMAP_MOBILE_FLAG_TONEMAPPER_CUSTOM = (1 << 19),
		TONEMAP_MOBILE_FLAG_TONEMAPPER_CUSTOM_ACESCG = (1 << 20),
		TONEMAP_MOBILE_FLAG_SCENE_GRADING = (1 << 21),
		TONEMAP_MOBILE_ADRENO_BUG = (1 << 22), // Needs to be last so we force the pipeline cache to specify specializations for all variants.
	};

	struct TonemapPushConstant {
		float bcs[3]; // 12 - 12
		uint32_t flags; //  4 - 16

		float pixel_size[2]; //  8 - 24
		uint32_t tonemapper; //  4 - 28
		float output_max_value; //  4 - 32

		uint32_t glow_texture_size[2]; //  8 - 40
		float glow_intensity; //  4 - 44
		float glow_map_strength; //  4 - 48

		uint32_t glow_mode; //  4 - 52
		float glow_levels[7]; // 28 - 80

		float exposure; //  4 - 84
		float white; //  4 - 88
		float auto_exposure_scale; //  4 - 92
		float luminance_multiplier; //  4 - 96

		float tonemapper_params[4]; //  16 - 112

		// CameraAttributes white balance: Bradford cone-space gains, used with TONEMAP_FLAG_USE_WHITE_BALANCE.
		// This brings the block to 128 bytes, the most Vulkan guarantees for push constants.
		float white_balance[3]; //  12 - 124
		// CameraAttributes grain, packed (RendererCameraAttributes::camera_attributes_get_grain_packed()); 0 when off.
		uint32_t grain; //  4 - 128
	};
	static_assert(sizeof(TonemapPushConstant) <= 128, "The tonemap push constant must fit the 128 bytes every Vulkan device supports.");

	struct TonemapPushConstantMobile {
		float bcs[3]; // 12 - 12
		float luminance_multiplier; //  4 - 16

		float src_pixel_size[2]; //  8 - 24
		float dest_pixel_size[2]; //  8 - 32

		float glow_intensity; //  4 - 36
		float glow_map_strength; //  4 - 40
		float exposure; //  4 - 44
		float white; //  4 - 48

		float tonemapper_params[4]; //  16 - 64
		float output_max_value; //  4 - 68
		float white_balance[3]; //  12 - 80 (with TONEMAP_MOBILE_FLAG_USE_WHITE_BALANCE)

		uint32_t grain; //  4 - 84 (packed, 0 when off)
		uint32_t camera_lut; //  4 - 88 (packed, 0 when off)
		uint32_t color_correction_lattice; //  4 - 92 (1: the 3D color correction LUT holds lattice points)
		uint32_t opaque_alpha; //  4 - 96 (1: write alpha 1, TonemapSettings::opaque_alpha)
	};

	/* tonemap actually writes to a framebuffer, which is
	 * better to do using the raster pipeline rather than
	 * compute, as that framebuffer might be in different formats
	 */
	struct Tonemap {
		TonemapPushConstant push_constant;
		TonemapShaderRD shader;
		RID shader_version;
		PipelineCacheRD pipelines[TONEMAP_MODE_MAX];
	} tonemap;

	struct TonemapMobile {
		TonemapPushConstantMobile push_constant;
		TonemapMobileShaderRD shader;
		RID shader_version;
		PipelineCacheRD pipelines[TONEMAP_MOBILE_MODE_MAX];
	} tonemap_mobile;

	RID default_camera_effects_buffer; // All zeros: no CameraEffects effect runs.
	RID default_environment_effects_buffer; // All zeros: nothing reads the EnvironmentEffects buffer.
	// The glare chain's sampler: trilinear, and anisotropic so that the starburst's textureGrad() reads integrate along
	// a spike while staying thin across it. Reads with an explicit lod are unaffected.
	RID glare_sampler;

public:
	ToneMapper(bool p_use_mobile_version);
	~ToneMapper();

	struct TonemapSettings {
		bool use_glow = false;
		RSE::EnvironmentGlowBlendMode glow_mode = RSE::ENV_GLOW_BLEND_MODE_SCREEN;
		float glow_intensity = 0.3;
		float glow_map_strength = 0.0f;
		float glow_levels[7] = { 1.0, 0.8, 0.4, 0.1, 0.0, 0.0, 0.0 };
		Vector2i glow_texture_size;
		bool glow_use_bicubic_upscale = false;
		RID glow_texture;
		RID glow_map;

		RSE::EnvironmentToneMapper tonemap_mode = RSE::ENV_TONE_MAPPER_LINEAR;
		float tonemapper_params[4] = { 0.0, 0.0, 0.0, 0.0 };
		float exposure = 1.0;
		float white = 1.0;
		float max_value = 1.0;

		bool use_auto_exposure = false;
		float auto_exposure_scale = 0.5;
		RID exposure_texture;
		float luminance_multiplier = 1.0;

		bool use_white_balance = false;
		Vector3 white_balance_gains = Vector3(1.0, 1.0, 1.0);

		uint32_t grain = 0; // Packed CameraAttributes grain for this pass's output size and frame; 0 when off.

		uint32_t camera_lut = 0; // Packed CameraAttributes LUT parameters; 0 when off.
		RID camera_lut_texture; // A 3D texture; the default 3D white texture when there is none.

		RID camera_effects_buffer; // The CameraEffects uniform buffer; the default all-zero one when invalid.
		RID environment_effects_buffer; // The EnvironmentEffects uniform buffer; the default all-zero one when invalid.
		bool tonemap_custom_acescg = false; // The Custom tonemapper's working space, which the mobile shader compiles out otherwise.
		bool use_scene_grading = false; // The Environment's scene grade (in the environment effects buffer); compiled out otherwise.
		RID glare_texture; // The glare chain (whole mip chain) when glare is on; a black texture when invalid.
		RID auto_white_balance_texture; // CameraMetering's state (gains in texel 0); read when the buffer says so.
		RID local_exposure_grid; // CameraLocalExposure's bilateral grid (3D); read when the buffer says so.

		bool use_bcs = false;
		float brightness = 1.0;
		float contrast = 1.0;
		float saturation = 1.0;

		bool use_color_correction = false;
		bool use_1d_color_correction = false;
		RID color_correction_texture;
		// The Environment's color grading LUT is in color_correction_texture: sample it at lattice points.
		bool color_correction_lattice = false;

		bool use_fxaa = false;
		enum DebandingMode {
			DEBANDING_MODE_DISABLED,
			DEBANDING_MODE_8_BIT,
			DEBANDING_MODE_10_BIT,
		};
		DebandingMode debanding_mode = DEBANDING_MODE_DISABLED;
		Vector2i texture_size;
		Vector2i dest_texture_size;
		uint32_t view_count = 1;
		bool bilinear_filtering = true;

		bool convert_to_srgb = false;

		// Write alpha 1 instead of the scene's alpha: the destination is an opaque render target whose texture
		// cannot show alpha 1 through a view swizzle (TextureStorage::render_target_needs_opaque_alpha(), WebGPU).
		// Everything after this pass (SMAA, scaling, FSR 1) keeps an alpha of 1.
		bool opaque_alpha = false;
	};

	// The CameraEffects uniform buffer for a tonemap pass of these render buffers: their own, updated to the camera
	// attributes' current parameters, or the shared all-zero buffer when no effect uses it. Call it before the pass's
	// draw list begins (buffers cannot be updated inside one).
	// Whether a pass needs the tonemap variants with the camera effects compiled in (USE_CAMERA_EFFECTS).
	bool _uses_camera_effects(const TonemapSettings &p_settings) const;
	// The tonemap shaders' groups: the variants without the camera effects, and those with them, which are only loaded once a camera uses one.
	enum ShaderGroup {
		SHADER_GROUP_BASE,
		SHADER_GROUP_CAMERA_EFFECTS,
	};
	void _enable_camera_effects_group(ShaderRD &p_shader, RID p_version, int p_mode);
	// Loads the variants with the camera effects now, which otherwise wait for the first camera that uses one. The shader
	// baker calls it so that a bake holds them.
	void enable_on_demand_shaders();
	RID get_camera_effects_buffer(const Ref<RenderSceneBuffersRD> &p_render_buffers, RID p_camera_attributes, const CameraEffectsContext &p_context);

	// The EnvironmentEffects uniform buffer for a tonemap pass of these render buffers: their own, filled from the
	// environment, or the shared all-zero buffer when nothing reads it. With p_update false (inside a render pass, where
	// buffers cannot be updated) it returns the buffer only if an earlier call this frame already holds these contents.
	RID get_environment_effects_buffer(const Ref<RenderSceneBuffersRD> &p_render_buffers, RID p_environment, bool p_update);

	void tonemapper(RID p_source_color, RID p_dst_framebuffer, const TonemapSettings &p_settings);
	void tonemapper_mobile(RID p_source_color, RID p_dst_framebuffer, const TonemapSettings &p_settings);
	void tonemapper_subpass(RD::DrawListID p_subpass_draw_list, RID p_source_color, RD::FramebufferFormatID p_dst_format_id, const TonemapSettings &p_settings);
};

} // namespace RendererRD
