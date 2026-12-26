/**************************************************************************/
/*  render_scene_buffers_gles3.cpp                                        */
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

#include "render_scene_buffers_gles3.h"

#ifdef GLES3_ENABLED

#include "drivers/gles3/effects/copy_effects.h"
#include "drivers/gles3/rasterizer_util_gles3.h"
#include "drivers/gles3/storage/config.h"
#include "drivers/gles3/storage/texture_storage.h"
#include "drivers/gles3/storage/utilities.h"

// Will only be defined if GLES 3.2 headers are included
#ifndef GL_TEXTURE_2D_MULTISAMPLE_ARRAY
#define GL_TEXTURE_2D_MULTISAMPLE_ARRAY 0x9102
#endif

RenderSceneBuffersGLES3::RenderSceneBuffersGLES3() {
	for (int i = 0; i < GLES3::Glow::BUFFER_COUNT; i++) {
		glow.levels[i].color = 0;
		glow.levels[i].fbo = 0;
	}
}

RenderSceneBuffersGLES3::~RenderSceneBuffersGLES3() {
	free_render_buffer_data();
}

void RenderSceneBuffersGLES3::_rt_attach_textures(GLuint p_color, GLuint p_depth, GLsizei p_samples, uint32_t p_view_count, bool p_depth_has_stencil) {
	if (p_view_count > 1) {
		if (p_samples > 1) {
#if defined(ANDROID_ENABLED) || defined(WEB_ENABLED)
			glFramebufferTextureMultisampleMultiviewOVR(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, p_color, 0, p_samples, 0, p_view_count);
			glFramebufferTextureMultisampleMultiviewOVR(GL_FRAMEBUFFER, p_depth_has_stencil ? GL_DEPTH_STENCIL_ATTACHMENT : GL_DEPTH_ATTACHMENT, p_depth, 0, p_samples, 0, p_view_count);
#else
			ERR_PRINT_ONCE("Multiview MSAA isn't supported on this platform.");
#endif
		} else {
#ifndef IOS_ENABLED
			glFramebufferTextureMultiviewOVR(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, p_color, 0, 0, p_view_count);
			glFramebufferTextureMultiviewOVR(GL_FRAMEBUFFER, p_depth_has_stencil ? GL_DEPTH_STENCIL_ATTACHMENT : GL_DEPTH_ATTACHMENT, p_depth, 0, 0, p_view_count);
#else
			ERR_PRINT_ONCE("Multiview isn't supported on this platform.");
#endif
		}
	} else {
		if (p_samples > 1) {
#ifdef ANDROID_ENABLED
			glFramebufferTexture2DMultisampleEXT(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, p_color, 0, p_samples);
			glFramebufferTexture2DMultisampleEXT(GL_FRAMEBUFFER, p_depth_has_stencil ? GL_DEPTH_STENCIL_ATTACHMENT : GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, p_depth, 0, p_samples);
#else
			ERR_PRINT_ONCE("MSAA via EXT_multisampled_render_to_texture isn't supported on this platform.");
#endif
		} else {
			glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, p_color, 0);
			glFramebufferTexture2D(GL_FRAMEBUFFER, p_depth_has_stencil ? GL_DEPTH_STENCIL_ATTACHMENT : GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, p_depth, 0);
		}
	}
}

GLuint RenderSceneBuffersGLES3::_rt_get_cached_fbo(GLuint p_color, GLuint p_depth, GLsizei p_samples, uint32_t p_view_count, bool p_depth_has_stencil) {
	FBDEF new_fbo;

#if defined(ANDROID_ENABLED) || defined(WEB_ENABLED)
	// There shouldn't be more then 3 entries in this...
	for (const FBDEF &cached_fbo : msaa3d.cached_fbos) {
		if (cached_fbo.color == p_color && cached_fbo.depth == p_depth) {
			return cached_fbo.fbo;
		}
	}

	new_fbo.color = p_color;
	new_fbo.depth = p_depth;

	glGenFramebuffers(1, &new_fbo.fbo);
	glBindFramebuffer(GL_FRAMEBUFFER, new_fbo.fbo);

	_rt_attach_textures(p_color, p_depth, p_samples, p_view_count, p_depth_has_stencil);

	GLenum status = glCheckFramebufferStatus(GL_FRAMEBUFFER);
	if (status != GL_FRAMEBUFFER_COMPLETE) {
		WARN_PRINT("Could not create 3D MSAA framebuffer, status: " + GLES3::TextureStorage::get_singleton()->get_framebuffer_error(status));

		glDeleteFramebuffers(1, &new_fbo.fbo);

		new_fbo.fbo = 0;
	} else {
		// cache it!
		msaa3d.cached_fbos.push_back(new_fbo);
	}

	glBindFramebuffer(GL_FRAMEBUFFER, GLES3::TextureStorage::system_fbo);
#endif

	return new_fbo.fbo;
}

void RenderSceneBuffersGLES3::_set_color_format() {
	GLES3::TextureStorage *texture_storage = GLES3::TextureStorage::get_singleton();

	// Get color format data from our render target so we match those
	if (render_target.is_valid()) {
		color_internal_format = texture_storage->render_target_get_color_internal_format(render_target);
		color_format = texture_storage->render_target_get_color_format(render_target);
		color_type = texture_storage->render_target_get_color_type(render_target);
		color_format_size = texture_storage->render_target_get_color_format_size(render_target);
	} else {
		// reflection probe? or error?
		color_internal_format = GL_RGBA8;
		color_format = GL_RGBA;
		color_type = GL_UNSIGNED_BYTE;
		color_format_size = 4;
	}

	if (scene_linear && render_target.is_valid()) {
		// R11F_G11F_B10F is the size of the sRGB encoded formats. It has no alpha and only holds 6 bits of mantissa, so a
		// transparent or HDR viewport takes half floats.
		if (texture_storage->render_target_get_transparent(render_target) || texture_storage->render_target_is_using_hdr(render_target)) {
			color_internal_format = GL_RGBA16F;
			color_format = GL_RGBA;
			color_type = GL_HALF_FLOAT;
			color_format_size = 8;
		} else {
			color_internal_format = GL_R11F_G11F_B10F;
			color_format = GL_RGB;
			color_type = GL_UNSIGNED_INT_10F_11F_11F_REV;
			color_format_size = 4;
		}
	}
}

void RenderSceneBuffersGLES3::set_linear_scene(bool p_linear) {
	// A viewport's transparency or HDR can change without the buffers being configured again.
	const GLuint previous_format = color_internal_format;
	const bool was_linear = scene_linear;
	scene_linear = p_linear;
	_set_color_format();
	if (scene_linear != was_linear || color_internal_format != previous_format) {
		_clear_msaa3d_buffers();
		_clear_intermediate_buffers();
		_clear_back_buffers();
	}
}

void RenderSceneBuffersGLES3::configure(const RenderSceneBuffersConfiguration *p_config) {
	GLES3::Config *config = GLES3::Config::get_singleton();

	free_render_buffer_data();

	internal_size = p_config->get_internal_size();
	target_size = p_config->get_target_size();
	scaling_3d_mode = p_config->get_scaling_3d_mode();
	//texture_mipmap_bias = p_config->get_texture_mipmap_bias();
	//anisotropic_filtering_level = p_config->get_anisotropic_filtering_level();
	render_target = p_config->get_render_target();
	msaa3d.mode = p_config->get_msaa_3d();
	screen_space_aa = p_config->get_screen_space_aa();
	use_debanding = p_config->get_use_debanding();
	view_count = p_config->get_view_count();
	emulate_multiview = view_count > 1 && !config->multiview_supported;

	bool use_multiview = view_count > 1;

	scene_linear = false;
	_set_color_format();

	// Check our scaling mode
	if (scaling_3d_mode != RSE::VIEWPORT_SCALING_3D_MODE_OFF && internal_size.x == 0 && internal_size.y == 0) {
		// Disable, no size set.
		scaling_3d_mode = RSE::VIEWPORT_SCALING_3D_MODE_OFF;
	} else if (scaling_3d_mode != RSE::VIEWPORT_SCALING_3D_MODE_OFF && internal_size == target_size) {
		// If size matches, we won't use scaling.
		scaling_3d_mode = RSE::VIEWPORT_SCALING_3D_MODE_OFF;
	} else if (scaling_3d_mode != RSE::VIEWPORT_SCALING_3D_MODE_OFF && !(scaling_3d_mode == RSE::VIEWPORT_SCALING_3D_MODE_BILINEAR || scaling_3d_mode == RSE::VIEWPORT_SCALING_3D_MODE_NEAREST)) {
		WARN_PRINT_ONCE("The Compatibility rendering method only supports bilinear and nearest-neighbor scaling. Falling back to bilinear scaling.");
		scaling_3d_mode = RSE::VIEWPORT_SCALING_3D_MODE_BILINEAR;
	}
	// The viewport passes a sharpness only when an FSR mode was asked for, which here is bilinear plus sharpening.
	upscale_sharpness = -1.0f;
	if (scaling_3d_mode == RSE::VIEWPORT_SCALING_3D_MODE_BILINEAR && (internal_size.x < target_size.x || internal_size.y < target_size.y)) {
		upscale_sharpness = p_config->get_fsr_sharpness();
	}
	// Nearest/bilinear scaling decision is handled in `RasterizerSceneGLES3::_render_post_processing()`.

	// Check if we support MSAA.
	if (msaa3d.mode != RSE::VIEWPORT_MSAA_DISABLED && internal_size.x == 0 && internal_size.y == 0) {
		// Disable, no size set.
		msaa3d.mode = RSE::VIEWPORT_MSAA_DISABLED;
	} else if (!use_multiview && msaa3d.mode != RSE::VIEWPORT_MSAA_DISABLED && !config->msaa_supported && !config->rt_msaa_supported) {
		WARN_PRINT_ONCE("MSAA is not supported on this device.");
		msaa3d.mode = RSE::VIEWPORT_MSAA_DISABLED;
	} else if (use_multiview && msaa3d.mode != RSE::VIEWPORT_MSAA_DISABLED && !config->msaa_multiview_supported && !config->rt_msaa_multiview_supported) {
		WARN_PRINT_ONCE("Multiview MSAA is not supported on this device.");
		msaa3d.mode = RSE::VIEWPORT_MSAA_DISABLED;
	} else if (emulate_multiview && msaa3d.mode != RSE::VIEWPORT_MSAA_DISABLED) {
		WARN_PRINT_ONCE("MSAA is not supported when emulating multiview.");
		msaa3d.mode = RSE::VIEWPORT_MSAA_DISABLED;
	}

	// We don't create our buffers right away because post effects can be made active at any time and change our buffer configuration.
}

bool RenderSceneBuffersGLES3::get_use_debanding() const {
	// An HDR 2D viewport is not dithered, as in the other renderers. A reflection probe has no render target.
	return use_debanding && render_target.is_valid() && !GLES3::TextureStorage::get_singleton()->render_target_is_using_hdr(render_target);
}

void RenderSceneBuffersGLES3::_check_render_buffers() {
	GLES3::TextureStorage *texture_storage = GLES3::TextureStorage::get_singleton();
	GLES3::Config *config = GLES3::Config::get_singleton();

	ERR_FAIL_COND(view_count == 0);

	// FXAA and debanding are done by the post pass, which needs the 3D in a buffer of its own to read.
	bool use_internal_buffer = scaling_3d_mode != RSE::VIEWPORT_SCALING_3D_MODE_OFF || apply_environment_effects_in_post || apply_canvas_bg_exposure || get_use_fxaa() || get_use_debanding();
	// 3D that goes directly to the screen is drawn in buffers of its own, as for any render target, and the post pass turns it
	// the right way up on the way to the window (which on the web has no depth buffer either).
	use_internal_buffer = use_internal_buffer || texture_storage->render_target_get_direct_to_screen(render_target);
	GLenum depth_format = GL_DEPTH24_STENCIL8;
	uint32_t depth_format_size = 4;
	bool use_multiview = view_count > 1;

	if (!use_internal_buffer && internal3d.color != 0) {
		_clear_intermediate_buffers();
	}

	if ((!use_internal_buffer || internal3d.color != 0) && (msaa3d.mode == RSE::VIEWPORT_MSAA_DISABLED || msaa3d.fbo != 0)) {
		// already setup!
		return;
	}

	if (use_internal_buffer && internal3d.color == 0) {
		// Setup our internal buffer.
		GLenum texture_target = use_multiview ? GL_TEXTURE_2D_ARRAY : GL_TEXTURE_2D;

		// Create our color buffer.
		glGenTextures(1, &internal3d.color);
		glBindTexture(texture_target, internal3d.color);

		if (use_multiview) {
			glTexImage3D(texture_target, 0, color_internal_format, internal_size.x, internal_size.y, view_count, 0, color_format, color_type, nullptr);
		} else {
			glTexImage2D(texture_target, 0, color_internal_format, internal_size.x, internal_size.y, 0, color_format, color_type, nullptr);
		}

		glTexParameteri(texture_target, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
		glTexParameteri(texture_target, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
		glTexParameteri(texture_target, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
		glTexParameteri(texture_target, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);

		GLES3::Utilities::get_singleton()->texture_allocated_data(internal3d.color, internal_size.x * internal_size.y * view_count * color_format_size, "3D color texture");

		// Create our depth buffer.
		glGenTextures(1, &internal3d.depth);
		glBindTexture(texture_target, internal3d.depth);

		if (use_multiview) {
			glTexImage3D(texture_target, 0, depth_format, internal_size.x, internal_size.y, view_count, 0, GL_DEPTH_STENCIL, GL_UNSIGNED_INT_24_8, nullptr);
		} else {
			glTexImage2D(texture_target, 0, depth_format, internal_size.x, internal_size.y, 0, GL_DEPTH_STENCIL, GL_UNSIGNED_INT_24_8, nullptr);
		}

		glTexParameteri(texture_target, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
		glTexParameteri(texture_target, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
		glTexParameteri(texture_target, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
		glTexParameteri(texture_target, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);

		GLES3::Utilities::get_singleton()->texture_allocated_data(internal3d.depth, internal_size.x * internal_size.y * view_count * depth_format_size, "3D depth texture");

		// Create our internal 3D FBO.
		// Note that if MSAA is used and our rt_msaa_* extensions are available, this is only used for blitting and effects.
		glGenFramebuffers(1, &internal3d.fbo);
		glBindFramebuffer(GL_FRAMEBUFFER, internal3d.fbo);

#ifndef IOS_ENABLED
		if (emulate_multiview) {
			// Attach the first layer now so the FBO is complete.
			// Layer per eye is attached in RasterizerSceneGLES3::render_scene().
			glFramebufferTextureLayer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, internal3d.color, 0, 0);
			glFramebufferTextureLayer(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, internal3d.depth, 0, 0);
		} else if (use_multiview) {
			glFramebufferTextureMultiviewOVR(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, internal3d.color, 0, 0, view_count);
			glFramebufferTextureMultiviewOVR(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, internal3d.depth, 0, 0, view_count);
		} else {
#else
		{
#endif
			glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, texture_target, internal3d.color, 0);
			glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, texture_target, internal3d.depth, 0);
		}

		GLenum status = glCheckFramebufferStatus(GL_FRAMEBUFFER);
		if (status != GL_FRAMEBUFFER_COMPLETE) {
			_clear_intermediate_buffers();
			WARN_PRINT("Could not create 3D internal buffers, status: " + texture_storage->get_framebuffer_error(status));
		}

		glBindTexture(texture_target, 0);
		glBindFramebuffer(GL_FRAMEBUFFER, GLES3::TextureStorage::system_fbo);
	}

	if (msaa3d.mode == RSE::VIEWPORT_MSAA_DISABLED) {
		msaa3d.samples = 1;
		msaa3d.check_fbo_cache = false;
	} else if (msaa3d.fbo == 0) {
		// Setup MSAA.
		const GLsizei samples[] = { 1, 2, 4, 8 };
		msaa3d.samples = samples[msaa3d.mode];

		// Constrain by limits of OpenGL driver.
		if (msaa3d.samples > config->msaa_max_samples) {
			msaa3d.samples = config->msaa_max_samples;
		}

		if (!use_multiview && !config->rt_msaa_supported) {
			// Render to texture extensions not supported? fall back to MSAA framebuffer through GL_EXT_framebuffer_multisample.
			// Note, if 2D MSAA matches 3D MSAA and we're not scaling, it would be ideal if we reuse our 2D MSAA buffer here.
			// We can't however because we don't trigger a change in configuration if 2D MSAA changes.
			// We'll accept the overhead in this situation.

			msaa3d.needs_resolve = true;
			msaa3d.check_fbo_cache = false;

			// Create our color buffer.
			glGenRenderbuffers(1, &msaa3d.color);
			glBindRenderbuffer(GL_RENDERBUFFER, msaa3d.color);

			glRenderbufferStorageMultisample(GL_RENDERBUFFER, msaa3d.samples, color_internal_format, internal_size.x, internal_size.y);
			GLES3::Utilities::get_singleton()->render_buffer_allocated_data(msaa3d.color, internal_size.x * internal_size.y * view_count * 4 * msaa3d.samples, "MSAA 3D color render buffer");

			// Create our depth buffer.
			glGenRenderbuffers(1, &msaa3d.depth);
			glBindRenderbuffer(GL_RENDERBUFFER, msaa3d.depth);

			glRenderbufferStorageMultisample(GL_RENDERBUFFER, msaa3d.samples, depth_format, internal_size.x, internal_size.y);
			GLES3::Utilities::get_singleton()->render_buffer_allocated_data(msaa3d.depth, internal_size.x * internal_size.y * view_count * depth_format_size * msaa3d.samples, "MSAA 3D depth render buffer");

			// Create our MSAA 3D FBO.
			glGenFramebuffers(1, &msaa3d.fbo);
			glBindFramebuffer(GL_FRAMEBUFFER, msaa3d.fbo);

			glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, msaa3d.color);
			glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_RENDERBUFFER, msaa3d.depth);

			GLenum status = glCheckFramebufferStatus(GL_FRAMEBUFFER);
			if (status != GL_FRAMEBUFFER_COMPLETE) {
				_clear_msaa3d_buffers();
				msaa3d.mode = RSE::VIEWPORT_MSAA_DISABLED;
				WARN_PRINT("Could not create 3D MSAA buffers, status: " + texture_storage->get_framebuffer_error(status));
			}

			glBindRenderbuffer(GL_RENDERBUFFER, 0);
			glBindFramebuffer(GL_FRAMEBUFFER, GLES3::TextureStorage::system_fbo);
#if !defined(IOS_ENABLED) && !defined(WEB_ENABLED)
		} else if (use_multiview && !config->rt_msaa_multiview_supported) {
			// Render to texture extensions not supported? fall back to MSAA textures through GL_EXT_multiview_texture_multisample.
			msaa3d.needs_resolve = true;
			msaa3d.check_fbo_cache = false;

			// Create our color buffer.
			glGenTextures(1, &msaa3d.color);
			glBindTexture(GL_TEXTURE_2D_MULTISAMPLE_ARRAY, msaa3d.color);

#ifdef ANDROID_ENABLED
			glTexStorage3DMultisample(GL_TEXTURE_2D_MULTISAMPLE_ARRAY, msaa3d.samples, color_internal_format, internal_size.x, internal_size.y, view_count, GL_TRUE);
#else
			glTexImage3DMultisample(GL_TEXTURE_2D_MULTISAMPLE_ARRAY, msaa3d.samples, color_internal_format, internal_size.x, internal_size.y, view_count, GL_TRUE);
#endif

			GLES3::Utilities::get_singleton()->texture_allocated_data(msaa3d.color, internal_size.x * internal_size.y * view_count * color_format_size * msaa3d.samples, "MSAA 3D color texture");

			// Create our depth buffer.
			glGenTextures(1, &msaa3d.depth);
			glBindTexture(GL_TEXTURE_2D_MULTISAMPLE_ARRAY, msaa3d.depth);

#ifdef ANDROID_ENABLED
			glTexStorage3DMultisample(GL_TEXTURE_2D_MULTISAMPLE_ARRAY, msaa3d.samples, depth_format, internal_size.x, internal_size.y, view_count, GL_TRUE);
#else
			glTexImage3DMultisample(GL_TEXTURE_2D_MULTISAMPLE_ARRAY, msaa3d.samples, depth_format, internal_size.x, internal_size.y, view_count, GL_TRUE);
#endif

			GLES3::Utilities::get_singleton()->texture_allocated_data(msaa3d.depth, internal_size.x * internal_size.y * view_count * depth_format_size * msaa3d.samples, "MSAA 3D depth texture");

			// Create our MSAA 3D FBO.
			glGenFramebuffers(1, &msaa3d.fbo);
			glBindFramebuffer(GL_FRAMEBUFFER, msaa3d.fbo);

			glFramebufferTextureMultiviewOVR(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, msaa3d.color, 0, 0, view_count);
			glFramebufferTextureMultiviewOVR(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, msaa3d.depth, 0, 0, view_count);

			GLenum status = glCheckFramebufferStatus(GL_FRAMEBUFFER);
			if (status != GL_FRAMEBUFFER_COMPLETE) {
				_clear_msaa3d_buffers();
				msaa3d.mode = RSE::VIEWPORT_MSAA_DISABLED;
				WARN_PRINT("Could not create 3D MSAA buffers, status: " + texture_storage->get_framebuffer_error(status));
			}

			glBindTexture(GL_TEXTURE_2D_MULTISAMPLE_ARRAY, 0);
			glBindFramebuffer(GL_FRAMEBUFFER, GLES3::TextureStorage::system_fbo);
#endif
#if defined(ANDROID_ENABLED) || defined(WEB_ENABLED) // Only supported on OpenGLES!
		} else if (!use_internal_buffer) {
			// We are going to render directly into our render target textures,
			// these can change from frame to frame as we cycle through swapchains,
			// hence we'll use our FBO cache here.
			// Note: when applicable, the code in this branch will run every time _check_render_buffers is called, which is currently harmless.
			msaa3d.needs_resolve = false;
			msaa3d.check_fbo_cache = true;
		} else if (use_internal_buffer) {
			// We can combine MSAA and scaling/effects.
			msaa3d.needs_resolve = false;
			msaa3d.check_fbo_cache = false;

			// We render to our internal textures, MSAA is only done in tile memory only.
			// On mobile this means MSAA never leaves tile memory = efficiency!
			glGenFramebuffers(1, &msaa3d.fbo);
			glBindFramebuffer(GL_FRAMEBUFFER, msaa3d.fbo);

			_rt_attach_textures(internal3d.color, internal3d.depth, msaa3d.samples, view_count, true);

			GLenum status = glCheckFramebufferStatus(GL_FRAMEBUFFER);
			if (status != GL_FRAMEBUFFER_COMPLETE) {
				_clear_msaa3d_buffers();
				msaa3d.mode = RSE::VIEWPORT_MSAA_DISABLED;
				WARN_PRINT("Could not create 3D MSAA framebuffer, status: " + texture_storage->get_framebuffer_error(status));
			}

			glBindFramebuffer(GL_FRAMEBUFFER, GLES3::TextureStorage::system_fbo);
#endif
		} else {
			// HUH? how did we get here?
			WARN_PRINT_ONCE("MSAA is not supported on this device.");
			msaa3d.mode = RSE::VIEWPORT_MSAA_DISABLED;
			msaa3d.samples = 1;
			msaa3d.check_fbo_cache = false;
		}
	}
}

void RenderSceneBuffersGLES3::configure_for_probe(Size2i p_size) {
	internal_size = p_size;
	target_size = p_size;
	scaling_3d_mode = RSE::VIEWPORT_SCALING_3D_MODE_OFF;
	view_count = 1;

	// The probe's faces hold linear light, and the back buffer is a copy of one.
	const GLES3::Config *config = GLES3::Config::get_singleton();
	color_internal_format = config->radiance.internal_format;
	color_format = config->radiance.format;
	color_type = config->radiance.type;
	color_format_size = config->radiance.pixel_size;
}

void RenderSceneBuffersGLES3::_clear_msaa3d_buffers() {
	for (const FBDEF &cached_fbo : msaa3d.cached_fbos) {
		GLuint fbo = cached_fbo.fbo;
		glDeleteFramebuffers(1, &fbo);
	}
	msaa3d.cached_fbos.clear();

	if (msaa3d.fbo) {
		glDeleteFramebuffers(1, &msaa3d.fbo);
		msaa3d.fbo = 0;
	}

	if (msaa3d.color != 0) {
		if (view_count == 1) {
			GLES3::Utilities::get_singleton()->render_buffer_free_data(msaa3d.color);
		} else {
			GLES3::Utilities::get_singleton()->texture_free_data(msaa3d.color);
		}
		msaa3d.color = 0;
	}

	if (msaa3d.depth != 0) {
		if (view_count == 1) {
			GLES3::Utilities::get_singleton()->render_buffer_free_data(msaa3d.depth);
		} else {
			GLES3::Utilities::get_singleton()->texture_free_data(msaa3d.depth);
		}
		msaa3d.depth = 0;
	}

	msaa3d.samples = 1;
	msaa3d.needs_resolve = false;
	msaa3d.check_fbo_cache = false;
}

void RenderSceneBuffersGLES3::_clear_intermediate_buffers() {
	if (internal3d.fbo) {
		glDeleteFramebuffers(1, &internal3d.fbo);
		internal3d.fbo = 0;
	}

	if (internal3d.color != 0) {
		GLES3::Utilities::get_singleton()->texture_free_data(internal3d.color);
		internal3d.color = 0;
	}

	if (internal3d.depth != 0) {
		GLES3::Utilities::get_singleton()->texture_free_data(internal3d.depth);
		internal3d.depth = 0;
	}
}

void RenderSceneBuffersGLES3::check_backbuffer(bool p_need_color, bool p_need_depth, bool p_need_mipmaps) {
	GLES3::TextureStorage *texture_storage = GLES3::TextureStorage::get_singleton();

	int levels = 1;
	for (int longest = MAX(internal_size.x, internal_size.y); p_need_mipmaps && longest > 1; longest >>= 1) {
		levels++;
	}
	if (levels > backbuffer3d_levels && backbuffer3d.color != 0) {
		// Made again below, with the levels.
		GLES3::Utilities::get_singleton()->texture_free_data(backbuffer3d.color);
		backbuffer3d.color = 0;
	}

	// Setup our back buffer
	bool needs_init_check = false;

	if (backbuffer3d.fbo == 0) {
		glGenFramebuffers(1, &backbuffer3d.fbo);
		needs_init_check = true;
	}

	glBindFramebuffer(GL_FRAMEBUFFER, backbuffer3d.fbo);

	bool use_array = view_count > 1 && (GLES3::Config::get_singleton()->multiview_supported || emulate_multiview);
	GLenum texture_target = use_array ? GL_TEXTURE_2D_ARRAY : GL_TEXTURE_2D;
	GLenum depth_format = GL_DEPTH24_STENCIL8;
	uint32_t depth_format_size = 4;

	if (backbuffer3d.color == 0 && p_need_color) {
		glGenTextures(1, &backbuffer3d.color);
		glBindTexture(texture_target, backbuffer3d.color);

		backbuffer3d_levels = levels;
		uint32_t texels = 0;
		for (int i = 0; i < levels; i++) {
			const Size2i size = Size2i(internal_size.x >> i, internal_size.y >> i).maxi(1);
			texels += size.x * size.y;
		}
#ifdef GL_API_ENABLED
		if (RasterizerUtilGLES3::is_gles_over_gl()) {
			// glTexStorage is newer than the OpenGL 3.3 this renderer asks for.
			for (int i = 0; i < levels; i++) {
				const Size2i size = Size2i(internal_size.x >> i, internal_size.y >> i).maxi(1);
				if (use_array) {
					glTexImage3D(texture_target, i, color_internal_format, size.x, size.y, view_count, 0, color_format, color_type, nullptr);
				} else {
					glTexImage2D(texture_target, i, color_internal_format, size.x, size.y, 0, color_format, color_type, nullptr);
				}
			}
		}
#endif // GL_API_ENABLED
#ifdef GLES_API_ENABLED
		if (!RasterizerUtilGLES3::is_gles_over_gl()) {
			// Immutable: each level is drawn with the texture's base level moved to the one above, which a driver such as
			// ANGLE answers for a mutable texture by making the whole image again (0.6 ms a frame at 3840x2160).
			if (use_array) {
				glTexStorage3D(texture_target, levels, color_internal_format, internal_size.x, internal_size.y, view_count);
			} else {
				glTexStorage2D(texture_target, levels, color_internal_format, internal_size.x, internal_size.y);
			}
		}
#endif // GLES_API_ENABLED
		glTexParameteri(texture_target, GL_TEXTURE_MAX_LEVEL, levels - 1);

		// A material that filters otherwise binds a sampler (see the transparent pass).
		glTexParameteri(texture_target, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
		glTexParameteri(texture_target, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
		glTexParameteri(texture_target, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
		glTexParameteri(texture_target, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);

		GLES3::Utilities::get_singleton()->texture_allocated_data(backbuffer3d.color, texels * view_count * color_format_size, "3D Back buffer color texture");

#ifndef IOS_ENABLED
		if (emulate_multiview) {
			glFramebufferTextureLayer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, backbuffer3d.color, 0, 0);
		} else if (use_array) {
			glFramebufferTextureMultiviewOVR(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, backbuffer3d.color, 0, 0, view_count);
		} else {
#else
		{
#endif
			glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, texture_target, backbuffer3d.color, 0);
		}
		needs_init_check = true;

		for (const GLuint &level_fbo : backbuffer3d_level_fbos) {
			glDeleteFramebuffers(1, &level_fbo);
		}
		backbuffer3d_level_fbos.clear();
		for (uint32_t v = 0; levels > 1 && v < (use_array ? view_count : 1); v++) {
			for (int i = 1; i < levels; i++) {
				GLuint level_fbo = 0;
				glGenFramebuffers(1, &level_fbo);
				glBindFramebuffer(GL_FRAMEBUFFER, level_fbo);
				if (use_array) {
					glFramebufferTextureLayer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, backbuffer3d.color, i, v);
				} else {
					glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, backbuffer3d.color, i);
				}
				backbuffer3d_level_fbos.push_back(level_fbo);
			}
		}
		glBindFramebuffer(GL_FRAMEBUFFER, backbuffer3d.fbo);
	}

	if (backbuffer3d.depth == 0 && p_need_depth) {
		glGenTextures(1, &backbuffer3d.depth);
		glBindTexture(texture_target, backbuffer3d.depth);

		if (use_array) {
			glTexImage3D(texture_target, 0, depth_format, internal_size.x, internal_size.y, view_count, 0, GL_DEPTH_STENCIL, GL_UNSIGNED_INT_24_8, nullptr);
		} else {
			glTexImage2D(texture_target, 0, depth_format, internal_size.x, internal_size.y, 0, GL_DEPTH_STENCIL, GL_UNSIGNED_INT_24_8, nullptr);
		}

		glTexParameteri(texture_target, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
		glTexParameteri(texture_target, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
		glTexParameteri(texture_target, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
		glTexParameteri(texture_target, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);

		GLES3::Utilities::get_singleton()->texture_allocated_data(backbuffer3d.depth, internal_size.x * internal_size.y * view_count * depth_format_size, "3D back buffer depth texture");

#ifndef IOS_ENABLED
		if (emulate_multiview) {
			glFramebufferTextureLayer(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, backbuffer3d.depth, 0, 0);
		} else if (use_array) {
			glFramebufferTextureMultiviewOVR(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, backbuffer3d.depth, 0, 0, view_count);
		} else {
#else
		{
#endif
			glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, texture_target, backbuffer3d.depth, 0);
		}
		needs_init_check = true;
	}

	if (needs_init_check) {
		GLenum status = glCheckFramebufferStatus(GL_FRAMEBUFFER);
		if (status != GL_FRAMEBUFFER_COMPLETE) {
			_clear_back_buffers();
			WARN_PRINT("Could not create 3D back buffers, status: " + texture_storage->get_framebuffer_error(status));
		}
	}

	glBindTexture(texture_target, 0);
	glBindFramebuffer(GL_FRAMEBUFFER, GLES3::TextureStorage::system_fbo);
}

void RenderSceneBuffersGLES3::generate_backbuffer_mipmaps(uint32_t p_first_view, uint32_t p_view_count, float p_value_scale) {
	ERR_FAIL_COND(backbuffer3d_level_fbos.is_empty());
	GLES3::CopyEffects *copy_effects = GLES3::CopyEffects::get_singleton();

	const bool use_array = view_count > 1;
	const GLenum target = use_array ? GL_TEXTURE_2D_ARRAY : GL_TEXTURE_2D;
	glActiveTexture(GL_TEXTURE0);
	glBindTexture(target, backbuffer3d.color);
	for (uint32_t v = p_first_view; v < p_first_view + p_view_count; v++) {
		for (int i = 1; i < backbuffer3d_levels; i++) {
			const Size2i size = Size2i(internal_size.x >> i, internal_size.y >> i).maxi(1);
			glBindFramebuffer(GL_FRAMEBUFFER, backbuffer3d_level_fbos[v * (backbuffer3d_levels - 1) + i - 1]);
			// Only the level above is read: the texture's filter is nearest without mipmaps.
			glTexParameteri(target, GL_TEXTURE_BASE_LEVEL, i - 1);
			glTexParameteri(target, GL_TEXTURE_MAX_LEVEL, i);
			glViewport(0, 0, size.x, size.y);
			copy_effects->linear_mipmap(use_array, v, p_value_scale);
		}
	}
	glTexParameteri(target, GL_TEXTURE_BASE_LEVEL, 0);
	glTexParameteri(target, GL_TEXTURE_MAX_LEVEL, backbuffer3d_levels - 1);
	glBindTexture(target, 0);
}

void RenderSceneBuffersGLES3::_clear_back_buffers() {
	for (const GLuint &level_fbo : backbuffer3d_level_fbos) {
		glDeleteFramebuffers(1, &level_fbo);
	}
	backbuffer3d_level_fbos.clear();
	backbuffer3d_levels = 1;

	if (backbuffer3d.fbo) {
		glDeleteFramebuffers(1, &backbuffer3d.fbo);
		backbuffer3d.fbo = 0;
	}

	if (backbuffer3d.color != 0) {
		GLES3::Utilities::get_singleton()->texture_free_data(backbuffer3d.color);
		backbuffer3d.color = 0;
	}

	if (backbuffer3d.depth != 0) {
		GLES3::Utilities::get_singleton()->texture_free_data(backbuffer3d.depth);
		backbuffer3d.depth = 0;
	}
}

void RenderSceneBuffersGLES3::set_apply_environment_effects_in_post(bool p_apply_in_post) {
	apply_environment_effects_in_post = p_apply_in_post;
}

void RenderSceneBuffersGLES3::set_apply_canvas_bg_exposure(bool p_apply_canvas_bg_exposure) {
	apply_canvas_bg_exposure = p_apply_canvas_bg_exposure;
}

void RenderSceneBuffersGLES3::check_glow_buffers() {
	if (glow.levels[0].color != 0) {
		// already have these setup..
		return;
	}

	GLES3::TextureStorage *texture_storage = GLES3::TextureStorage::get_singleton();
	// Linear light above 1.0. R11F_G11F_B10F would take half the memory, but the GPU cuts its values short on every write,
	// and the blur's passes add that up to several steps of 8 bits. Where no float format can be rendered to, 10 bits
	// hold them square root encoded (glow.glsl).
	const GLES3::Config *config = GLES3::Config::get_singleton();
	const bool encoded = config->radiance.encoded;
	const GLenum internal_format = encoded ? GL_RGB10_A2 : GL_RGBA16F;
	const GLenum type = encoded ? GL_UNSIGNED_INT_2_10_10_10_REV : GL_HALF_FLOAT;
	const uint32_t pixel_size = encoded ? 4 : 8;
	for (int i = 0; i < GLES3::Glow::BUFFER_COUNT; i++) {
		const int shift = i % RSE::MAX_GLOW_LEVELS + 1;
		const Size2i level_size = Size2i(internal_size.x >> shift, internal_size.y >> shift).maxi(1);

		glow.levels[i].size = level_size;

		// Create our texture
		glGenTextures(1, &glow.levels[i].color);
		glActiveTexture(GL_TEXTURE0);
		glBindTexture(GL_TEXTURE_2D, glow.levels[i].color);

		glTexImage2D(GL_TEXTURE_2D, 0, internal_format, level_size.x, level_size.y, 0, GL_RGBA, type, nullptr);

		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);

		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_BASE_LEVEL, 0);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, 0);

		GLES3::Utilities::get_singleton()->texture_allocated_data(glow.levels[i].color, level_size.x * level_size.y * pixel_size, String("Glow buffer ") + String::num_int64(i));

		// Create our FBO
		glGenFramebuffers(1, &glow.levels[i].fbo);
		glBindFramebuffer(GL_FRAMEBUFFER, glow.levels[i].fbo);

		glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, glow.levels[i].color, 0);

		GLenum status = glCheckFramebufferStatus(GL_FRAMEBUFFER);
		if (status != GL_FRAMEBUFFER_COMPLETE) {
			WARN_PRINT("Could not create glow buffers, status: " + texture_storage->get_framebuffer_error(status));
			clear_glow_buffers();
			break;
		}
	}

	glBindTexture(GL_TEXTURE_2D, 0);
	glBindFramebuffer(GL_FRAMEBUFFER, GLES3::TextureStorage::system_fbo);
}

void RenderSceneBuffersGLES3::clear_glow_buffers() {
	for (int i = 0; i < GLES3::Glow::BUFFER_COUNT; i++) {
		if (glow.levels[i].fbo != 0) {
			glDeleteFramebuffers(1, &glow.levels[i].fbo);
			glow.levels[i].fbo = 0;
		}

		if (glow.levels[i].color != 0) {
			GLES3::Utilities::get_singleton()->texture_free_data(glow.levels[i].color);
			glow.levels[i].color = 0;
		}
	}
}

void RenderSceneBuffersGLES3::free_render_buffer_data() {
	_clear_msaa3d_buffers();
	_clear_intermediate_buffers();
	_clear_back_buffers();
	clear_glow_buffers();
	light_shafts_buffers.unref();
	dof_buffers.unref();
	ssao_buffers.unref();
	clear_ssao_depth_buffer();
	volumetric_fog_buffers.unref();
	camera_finish_buffers.unref();
	clear_sky_pass_buffers();
}

GLuint RenderSceneBuffersGLES3::ensure_sky_pass_fbo(int p_pass) {
	SKY_PASS &pass = sky_passes[p_pass];
	if (pass.color != 0) {
		return pass.fbo;
	}

	// Half float for the alpha and for colors over 1. Without a float target, 8 bits of the square root of up to 1.
	const bool hdr = !GLES3::Config::get_singleton()->radiance.encoded;
	const GLenum internal_format = hdr ? GL_RGBA16F : GL_RGBA8;
	const GLenum type = hdr ? GL_HALF_FLOAT : GL_UNSIGNED_BYTE;
	const Size2i size = get_sky_pass_size(p_pass);
	const GLenum target = view_count > 1 ? GL_TEXTURE_2D_ARRAY : GL_TEXTURE_2D;

	glActiveTexture(GL_TEXTURE0);
	glGenTextures(1, &pass.color);
	glBindTexture(target, pass.color);
	if (view_count > 1) {
		glTexImage3D(target, 0, internal_format, size.x, size.y, view_count, 0, GL_RGBA, type, nullptr);
	} else {
		glTexImage2D(target, 0, internal_format, size.x, size.y, 0, GL_RGBA, type, nullptr);
	}
	glTexParameteri(target, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
	glTexParameteri(target, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
	glTexParameteri(target, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
	glTexParameteri(target, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
	glTexParameteri(target, GL_TEXTURE_MAX_LEVEL, 0);
	GLES3::Utilities::get_singleton()->texture_allocated_data(pass.color, size.x * size.y * view_count * (hdr ? 8 : 4), p_pass == 0 ? "Sky half resolution texture" : "Sky quarter resolution texture");
	glBindTexture(target, 0);

	glGenFramebuffers(1, &pass.fbo);
	glBindFramebuffer(GL_FRAMEBUFFER, pass.fbo);
	if (view_count == 1) {
		glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, pass.color, 0);
	} else if (!emulate_multiview) {
#ifndef IOS_ENABLED
		glFramebufferTextureMultiviewOVR(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, pass.color, 0, 0, view_count);
#endif
	} else {
		// Each view's layer is attached as it is drawn.
		glFramebufferTextureLayer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, pass.color, 0, 0);
	}
	const GLenum status = glCheckFramebufferStatus(GL_FRAMEBUFFER);
	glBindFramebuffer(GL_FRAMEBUFFER, GLES3::TextureStorage::system_fbo);
	if (status != GL_FRAMEBUFFER_COMPLETE) {
		WARN_PRINT_ONCE("Sky resolution pass framebuffer is incomplete.");
		glDeleteFramebuffers(1, &pass.fbo);
		pass.fbo = 0;
	}
	return pass.fbo;
}

void RenderSceneBuffersGLES3::clear_sky_pass_buffers() {
	for (SKY_PASS &pass : sky_passes) {
		if (pass.color != 0) {
			GLES3::Utilities::get_singleton()->texture_free_data(pass.color);
			pass.color = 0;
		}
		if (pass.fbo != 0) {
			glDeleteFramebuffers(1, &pass.fbo);
			pass.fbo = 0;
		}
	}
}

GLuint RenderSceneBuffersGLES3::get_ssao_depth_buffer() {
	if (ssao_depth.depth != 0) {
		return ssao_depth.depth;
	}
	GLES3::TextureStorage *texture_storage = GLES3::TextureStorage::get_singleton();

	glActiveTexture(GL_TEXTURE0);
	glGenTextures(1, &ssao_depth.depth);
	glBindTexture(GL_TEXTURE_2D, ssao_depth.depth);
	glTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH24_STENCIL8, internal_size.x, internal_size.y, 0, GL_DEPTH_STENCIL, GL_UNSIGNED_INT_24_8, nullptr);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
	GLES3::Utilities::get_singleton()->texture_allocated_data(ssao_depth.depth, internal_size.x * internal_size.y * 4, "SSAO depth texture");

	glGenFramebuffers(1, &ssao_depth.fbo);
	glBindFramebuffer(GL_FRAMEBUFFER, ssao_depth.fbo);
	glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_TEXTURE_2D, ssao_depth.depth, 0);
	GLenum status = glCheckFramebufferStatus(GL_FRAMEBUFFER);
	glBindTexture(GL_TEXTURE_2D, 0);
	glBindFramebuffer(GL_FRAMEBUFFER, GLES3::TextureStorage::system_fbo);
	if (status != GL_FRAMEBUFFER_COMPLETE) {
		WARN_PRINT_ONCE("Could not create the SSAO depth buffer, status: " + texture_storage->get_framebuffer_error(status));
		clear_ssao_depth_buffer();
	}
	return ssao_depth.depth;
}

void RenderSceneBuffersGLES3::clear_ssao_depth_buffer() {
	if (ssao_depth.fbo != 0) {
		glDeleteFramebuffers(1, &ssao_depth.fbo);
		ssao_depth.fbo = 0;
	}
	if (ssao_depth.depth != 0) {
		GLES3::Utilities::get_singleton()->texture_free_data(ssao_depth.depth);
		ssao_depth.depth = 0;
	}
}

void RenderSceneBuffersGLES3::attach_backbuffer_layer(uint32_t p_view) {
	glBindFramebuffer(GL_FRAMEBUFFER, backbuffer3d.fbo);
	if (backbuffer3d.color != 0) {
		glFramebufferTextureLayer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, backbuffer3d.color, 0, p_view);
	}
	if (backbuffer3d.depth != 0) {
		glFramebufferTextureLayer(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, backbuffer3d.depth, 0, p_view);
	}
}

GLuint RenderSceneBuffersGLES3::get_render_fbo(int p_view) {
	GLES3::TextureStorage *texture_storage = GLES3::TextureStorage::get_singleton();
	GLuint rt_fbo = 0;

	_check_render_buffers();

	// The render target's depth buffer exists only while the 3D is drawn straight into the target (or into the target
	// with MSAA in tile memory, msaa3d.check_fbo_cache). Internal and MSAA buffers bring their own.
	if (msaa3d.check_fbo_cache || (msaa3d.fbo == 0 && internal3d.fbo == 0)) {
		texture_storage->render_target_ensure_depth(render_target);
	} else if (texture_storage->render_target_release_depth(render_target)) {
		// Cached FBOs would keep the freed texture alive.
		for (const FBDEF &cached_fbo : msaa3d.cached_fbos) {
			GLuint fbo = cached_fbo.fbo;
			glDeleteFramebuffers(1, &fbo);
		}
		msaa3d.cached_fbos.clear();
	}

	if (emulate_multiview && p_view >= 0) {
		GLuint color = 0;
		GLuint depth = 0;
		bool depth_has_stencil = true;
		if (internal3d.fbo != 0) {
			rt_fbo = internal3d.fbo;
			color = internal3d.color;
			depth = internal3d.depth;
		} else {
			rt_fbo = texture_storage->render_target_get_fbo(render_target);
			color = texture_storage->render_target_get_color(render_target);
			depth = texture_storage->render_target_get_depth(render_target);
			depth_has_stencil = texture_storage->render_target_get_depth_has_stencil(render_target);
		}

		glBindFramebuffer(GL_FRAMEBUFFER, rt_fbo);
		glFramebufferTextureLayer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, color, 0, p_view);
		glFramebufferTextureLayer(GL_FRAMEBUFFER, depth_has_stencil ? GL_DEPTH_STENCIL_ATTACHMENT : GL_DEPTH_ATTACHMENT, depth, 0, p_view);

		return rt_fbo;
	}

	if (msaa3d.check_fbo_cache) {
		GLuint color = texture_storage->render_target_get_color(render_target);
		GLuint depth = texture_storage->render_target_get_depth(render_target);
		bool depth_has_stencil = texture_storage->render_target_get_depth_has_stencil(render_target);

		rt_fbo = _rt_get_cached_fbo(color, depth, msaa3d.samples, view_count, depth_has_stencil);
		if (rt_fbo == 0) {
			// Somehow couldn't obtain this? Just render without MSAA.
			rt_fbo = texture_storage->render_target_get_fbo(render_target);
		}
	} else if (msaa3d.fbo != 0) {
		// We have an MSAA fbo, render to our MSAA buffer
		return msaa3d.fbo;
	} else if (internal3d.fbo != 0) {
		// We have an internal buffer, render to our internal buffer!
		return internal3d.fbo;
	} else {
		rt_fbo = texture_storage->render_target_get_fbo(render_target);
	}

	if (texture_storage->render_target_is_reattach_textures(render_target)) {
		GLuint color = texture_storage->render_target_get_color(render_target);
		GLuint depth = texture_storage->render_target_get_depth(render_target);
		bool depth_has_stencil = texture_storage->render_target_get_depth_has_stencil(render_target);

		glBindFramebuffer(GL_FRAMEBUFFER, rt_fbo);
		_rt_attach_textures(color, depth, msaa3d.samples, view_count, depth_has_stencil);
		glBindFramebuffer(GL_FRAMEBUFFER, texture_storage->system_fbo);
	}

	return rt_fbo;
}

#endif // GLES3_ENABLED
