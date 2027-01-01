/**************************************************************************/
/*  render_scene_buffers_gles3.h                                          */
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

#include "drivers/gles3/effects/auto_exposure.h"
#include "drivers/gles3/effects/depth_of_field.h"
#include "drivers/gles3/effects/glow.h"
#include "drivers/gles3/effects/scratch_buffers.h"
#include "drivers/gles3/effects/volumetric_fog.h"
#include "servers/rendering/storage/render_scene_buffers.h"

#include <platform_gl.h>

class RenderSceneBuffersGLES3 : public RenderSceneBuffers {
	GDCLASS(RenderSceneBuffersGLES3, RenderSceneBuffers);

public:
	Size2i internal_size; // Size of the buffer we render 3D content to.
	Size2i target_size; // Size of our output buffer (render target).
	RSE::ViewportScaling3DMode scaling_3d_mode = RSE::VIEWPORT_SCALING_3D_MODE_OFF;
	float upscale_sharpness = -1.0f; // FSR sharpness to sharpen the upscale with; negative for none.
	RSE::ViewportScreenSpaceAA screen_space_aa = RSE::VIEWPORT_SCREEN_SPACE_AA_DISABLED;
	//bool use_taa = false;
	bool use_debanding = false;
	uint32_t view_count = 1;
	bool emulate_multiview = false;
	bool apply_environment_effects_in_post = false;
	bool apply_canvas_bg_exposure = false;
	bool scene_linear = false; // The 3D buffers hold linear light in a float format (set_linear_scene()).

	RID render_target;

	// Color format details from our render target
	GLuint color_internal_format = GL_RGBA8;
	GLuint color_format = GL_RGBA;
	GLuint color_type = GL_UNSIGNED_BYTE;
	uint32_t color_format_size = 4;

	struct FBDEF {
		GLuint color = 0;
		GLuint depth = 0;
		GLuint fbo = 0;
	};

	struct RTMSAA3D {
		RSE::ViewportMSAA mode = RSE::VIEWPORT_MSAA_DISABLED;
		bool needs_resolve = false;
		GLsizei samples = 1;
		GLuint color = 0;
		GLuint depth = 0;
		GLuint fbo = 0;

		bool check_fbo_cache = false;
		Vector<FBDEF> cached_fbos;
	} msaa3d; // MSAA buffers used to render 3D

	FBDEF internal3d; // buffers used to either render 3D (scaled/post) or to resolve MSAA into

	FBDEF backbuffer3d; // our back buffer
	// The back buffer's levels below the first, for materials that read the screen texture by level. Allocated on first
	// use: one framebuffer for each level of each view.
	int backbuffer3d_levels = 1;
	LocalVector<GLuint> backbuffer3d_level_fbos;

	FBDEF ssao_depth; // the depth pre-pass of multisampled render buffers, resolved for SSAO

	// Buffers for our glow implementation
	// A sky shader's half and quarter resolution passes, seen from this viewport. Allocated on first use.
	struct SKY_PASS {
		GLuint color = 0; // A 2D texture, or a 2D array with a layer for each view.
		GLuint fbo = 0;
	} sky_passes[2];

	struct GLOW {
		GLES3::Glow::Level levels[GLES3::Glow::BUFFER_COUNT];
	} glow;

	// Scratch buffers of the effects this viewport runs, null while they are off.
	Ref<GLES3::ScratchBuffers> light_shafts_buffers;
	Ref<GLES3::ScratchBuffers> camera_finish_buffers;
	Ref<GLES3::ScratchBuffers> ssao_buffers;
	// This view's froxel grid, kept for temporal reprojection; null without volumetric fog.
	Ref<GLES3::VolumetricFogBuffers> volumetric_fog_buffers;
	GLES3::DepthOfField::Buffers dof_buffers;
	// Auto exposure and what it has adapted to, kept when the buffers are resized.
	GLES3::AutoExposure::Buffers auto_exposure_buffers;

private:
	void _check_render_buffers();
	void _set_color_format();
	void _clear_msaa3d_buffers();
	void _clear_intermediate_buffers();
	void _clear_back_buffers();

	void _rt_attach_textures(GLuint p_color, GLuint p_depth, GLsizei p_samples, uint32_t p_view_count, bool p_depth_has_stencil);
	GLuint _rt_get_cached_fbo(GLuint p_color, GLuint p_depth, GLsizei p_samples, uint32_t p_view_count, bool p_depth_has_stencil);

public:
	RenderSceneBuffersGLES3();
	virtual ~RenderSceneBuffersGLES3();
	virtual void configure(const RenderSceneBuffersConfiguration *p_config) override;
	void configure_for_probe(Size2i p_size);

	virtual void set_anisotropic_filtering_level(RSE::ViewportAnisotropicFiltering p_anisotropic_filtering_level) override {}
	virtual void set_fsr_sharpness(float p_fsr_sharpness) override {} // Read in configure().
	virtual void set_texture_mipmap_bias(float p_texture_mipmap_bias) override {}
	virtual void set_use_debanding(bool p_use_debanding) override { use_debanding = p_use_debanding; }
	void set_apply_environment_effects_in_post(bool p_apply_environment_effects_in_post);
	void set_apply_canvas_bg_exposure(bool p_apply_canvas_bg_exposure);
	// Needs a float color buffer. The buffers are made again when it changes.
	void set_linear_scene(bool p_linear);
	_FORCE_INLINE_ bool is_scene_linear() const { return scene_linear; }

	void free_render_buffer_data();

	void check_backbuffer(bool p_need_color, bool p_need_depth, bool p_need_mipmaps = false); // Check if we need to initialize our backbuffer.
	void generate_backbuffer_mipmaps(uint32_t p_first_view, uint32_t p_view_count, float p_value_scale);
	bool has_backbuffer_mipmaps() const { return backbuffer3d_levels > 1; }
	void check_glow_buffers(); // Check if we need to initialize our glow buffers.
	void clear_glow_buffers();

	// Pass 0 is the half resolution one, pass 1 the quarter resolution one.
	Size2i get_sky_pass_size(int p_pass) const { return Size2i(MAX(internal_size.x >> (p_pass + 1), 1), MAX(internal_size.y >> (p_pass + 1), 1)); }
	GLuint get_sky_pass_texture(int p_pass) const { return sky_passes[p_pass].color; }
	GLuint ensure_sky_pass_fbo(int p_pass); // 0 if it can't be made.
	void clear_sky_pass_buffers();

	GLuint get_ssao_depth_buffer(); // Allocated on first use.
	GLuint get_ssao_depth_fbo() const { return ssao_depth.fbo; }
	void clear_ssao_depth_buffer();

	GLuint get_render_fbo(int p_view = -1);
	void attach_backbuffer_layer(uint32_t p_view);

	GLuint get_msaa3d_fbo() {
		_check_render_buffers();
		return msaa3d.fbo;
	}
	GLuint get_msaa3d_color() {
		_check_render_buffers();
		return msaa3d.color;
	}
	GLuint get_msaa3d_depth() {
		_check_render_buffers();
		return msaa3d.depth;
	}
	bool get_msaa_needs_resolve() {
		_check_render_buffers();
		return msaa3d.needs_resolve;
	}
	GLuint get_internal_fbo() {
		_check_render_buffers();
		return internal3d.fbo;
	}
	GLuint get_internal_color() {
		_check_render_buffers();
		return internal3d.color;
	}
	GLuint get_internal_depth() {
		_check_render_buffers();
		return internal3d.depth;
	}
	GLuint get_backbuffer_fbo() const { return backbuffer3d.fbo; }
	GLuint get_backbuffer() const { return backbuffer3d.color; }
	GLuint get_backbuffer_depth() const { return backbuffer3d.depth; }

	const GLES3::Glow::Level *get_glow_buffers() const { return &glow.levels[0]; }

	// Getters

	_FORCE_INLINE_ RID get_render_target() const { return render_target; }
	_FORCE_INLINE_ uint32_t get_view_count() const { return view_count; }
	_FORCE_INLINE_ Size2i get_internal_size() const { return internal_size; }
	_FORCE_INLINE_ Size2i get_target_size() const { return target_size; }
	_FORCE_INLINE_ RSE::ViewportScaling3DMode get_scaling_3d_mode() const { return scaling_3d_mode; }
	_FORCE_INLINE_ float get_upscale_sharpness() const { return upscale_sharpness; }
	_FORCE_INLINE_ RSE::ViewportMSAA get_msaa_3d() const { return msaa3d.mode; }
	_FORCE_INLINE_ bool get_use_fxaa() const { return screen_space_aa == RSE::VIEWPORT_SCREEN_SPACE_AA_FXAA; }
	//_FORCE_INLINE_ bool get_use_taa() const { return use_taa; }
	bool get_use_debanding() const;
	// True when the scene's shaders tonemap, so the post pass has nothing left to apply to what they drew.
	_FORCE_INLINE_ bool is_source_finished() const { return !apply_environment_effects_in_post; }
};

#endif // GLES3_ENABLED
