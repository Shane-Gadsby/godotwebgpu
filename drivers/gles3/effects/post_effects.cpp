/**************************************************************************/
/*  post_effects.cpp                                                      */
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

#include "post_effects.h"

#include "drivers/gles3/storage/config.h"

#ifdef GLES3_ENABLED

#include "drivers/gles3/rasterizer_util_gles3.h"
#include "drivers/gles3/storage/texture_storage.h"

using namespace GLES3;

PostEffects *PostEffects::singleton = nullptr;

PostEffects *PostEffects::get_singleton() {
	return singleton;
}

PostEffects::PostEffects() {
	singleton = this;

	post.shader.initialize();
	post.shader_version = post.shader.version_create();

	{ // Screen Triangle.
		glGenBuffers(1, &screen_triangle);
		glBindBuffer(GL_ARRAY_BUFFER, screen_triangle);

		const float qv[6] = {
			-1.0f,
			-1.0f,
			3.0f,
			-1.0f,
			-1.0f,
			3.0f,
		};

		glBufferData(GL_ARRAY_BUFFER, sizeof(float) * 6, qv, GL_STATIC_DRAW);
		glBindBuffer(GL_ARRAY_BUFFER, 0); //unbind

		glGenVertexArrays(1, &screen_triangle_array);
		glBindVertexArray(screen_triangle_array);
		glBindBuffer(GL_ARRAY_BUFFER, screen_triangle);
		glVertexAttribPointer(RSE::ARRAY_VERTEX, 2, GL_FLOAT, GL_FALSE, sizeof(float) * 2, nullptr);
		glEnableVertexAttribArray(RSE::ARRAY_VERTEX);
		glBindVertexArray(0);
		glBindBuffer(GL_ARRAY_BUFFER, 0); //unbind
	}
}

PostEffects::~PostEffects() {
	singleton = nullptr;
	glDeleteBuffers(1, &screen_triangle);
	glDeleteVertexArrays(1, &screen_triangle_array);
	post.shader.version_free(post.shader_version);
}

void PostEffects::_draw_screen_triangle() {
	glBindVertexArray(screen_triangle_array);
	glDrawArrays(GL_TRIANGLES, 0, 3);
	glBindVertexArray(0);
}

void PostEffects::post_copy(
		GLuint p_dest_framebuffer, Size2i p_dest_size, GLuint p_source_color,
		Size2i p_source_size, float p_luminance_multiplier, const GlowSettings *p_glow,
		float p_glow_white, uint32_t p_view, bool p_use_multiview, uint64_t p_spec_constants, bool p_bilinear_filtering, float p_upscale_sharpness, const Point2i &p_dest_origin, bool p_flip_y) {
	glDisable(GL_DEPTH_TEST);
	glDepthMask(GL_FALSE);
	glDisable(GL_BLEND);

	glBindFramebuffer(GL_FRAMEBUFFER, p_dest_framebuffer);
	glViewport(p_dest_origin.x, p_dest_origin.y, p_dest_size.x, p_dest_size.y);

	PostShaderGLES3::ShaderVariant mode = PostShaderGLES3::MODE_DEFAULT;
	uint64_t flags = p_spec_constants;
	if (p_use_multiview) {
		flags |= PostShaderGLES3::USE_MULTIVIEW;
	}
	if (p_glow != nullptr) {
		flags |= PostShaderGLES3::USE_GLOW;
		switch (p_glow->blend_mode) {
			case RSE::ENV_GLOW_BLEND_MODE_ADDITIVE:
				flags |= PostShaderGLES3::USE_GLOW_ADD;
				break;
			case RSE::ENV_GLOW_BLEND_MODE_SOFTLIGHT:
				flags |= PostShaderGLES3::USE_GLOW_SOFTLIGHT;
				break;
			case RSE::ENV_GLOW_BLEND_MODE_REPLACE:
				flags |= PostShaderGLES3::USE_GLOW_REPLACE;
				break;
			case RSE::ENV_GLOW_BLEND_MODE_MIX:
				flags |= PostShaderGLES3::USE_GLOW_MIX;
				break;
			case RSE::ENV_GLOW_BLEND_MODE_SCREEN:
				break;
		}
		if (p_glow->map != 0) {
			flags |= PostShaderGLES3::USE_GLOW_MAP;
		}
		if (Config::get_singleton()->radiance.encoded) {
			flags |= PostShaderGLES3::USE_ENCODED_GLOW;
		}
	}
	if (p_luminance_multiplier != 1.0) {
		flags |= PostShaderGLES3::USE_LUMINANCE_MULTIPLIER;
	}
	if (light_shafts_texture != 0 && !p_use_multiview) {
		flags |= PostShaderGLES3::USE_LIGHT_SHAFTS;
	}

	if (auto_exposure_texture != 0) {
		flags |= PostShaderGLES3::USE_AUTO_EXPOSURE;
	}

	if (p_upscale_sharpness >= 0.0) {
		flags |= PostShaderGLES3::USE_UPSCALE_SHARPEN;
	}

	if (p_flip_y) {
		flags |= PostShaderGLES3::FLIP_Y;
	}

	bool success = post.shader.version_bind_shader(post.shader_version, mode, flags);
	if (!success) {
		return;
	}
	if (p_dest_framebuffer != GLES3::TextureStorage::system_fbo) {
		// Every pixel is written below, so there is nothing to load first.
		RasterizerUtilGLES3::invalidate_framebuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0);
	}

	GLenum texture_target = p_use_multiview ? GL_TEXTURE_2D_ARRAY : GL_TEXTURE_2D;
	glActiveTexture(GL_TEXTURE0);
	glBindTexture(texture_target, p_source_color);

	// FXAA blends by reading between texels.
	const bool filter_linear = p_bilinear_filtering || (flags & PostShaderGLES3::USE_FXAA);
	glTexParameteri(texture_target, GL_TEXTURE_MAG_FILTER, filter_linear ? GL_LINEAR : GL_NEAREST);
	glTexParameteri(texture_target, GL_TEXTURE_MIN_FILTER, filter_linear ? GL_LINEAR : GL_NEAREST);

	if (p_glow != nullptr) {
		glActiveTexture(GL_TEXTURE1);
		glBindTexture(GL_TEXTURE_2D, p_glow->glow.color);
		if (p_glow->map != 0) {
			glActiveTexture(GL_TEXTURE7);
			glBindTexture(GL_TEXTURE_2D, p_glow->map);
			post.shader.version_set_uniform(PostShaderGLES3::GLOW_MAP_STRENGTH, p_glow->map_strength, post.shader_version, mode, flags);
		}

		post.shader.version_set_uniform(PostShaderGLES3::GLOW_SCALE, p_glow->glow.scale, post.shader_version, mode, flags);
		post.shader.version_set_uniform(PostShaderGLES3::GLOW_INTENSITY, p_glow->intensity, post.shader_version, mode, flags);
		post.shader.version_set_uniform(PostShaderGLES3::GLOW_WHITE, p_glow_white, post.shader_version, mode, flags);
	}

	if (flags & PostShaderGLES3::USE_LIGHT_SHAFTS) {
		glActiveTexture(GL_TEXTURE6);
		glBindTexture(GL_TEXTURE_2D, light_shafts_texture);
		post.shader.version_set_uniform(PostShaderGLES3::LIGHT_SHAFTS_SCALE, light_shafts_scale.r, light_shafts_scale.g, light_shafts_scale.b, post.shader_version, mode, flags);
	}

	if (flags & PostShaderGLES3::USE_AUTO_EXPOSURE) {
		glActiveTexture(GL_TEXTURE3);
		glBindTexture(GL_TEXTURE_2D, auto_exposure_texture);
		post.shader.version_set_uniform(PostShaderGLES3::AUTO_EXPOSURE_SCALE, auto_exposure_scale, post.shader_version, mode, flags);
	}

	if (flags & PostShaderGLES3::USE_UPSCALE_SHARPEN) {
		post.shader.version_set_uniform(PostShaderGLES3::SHARPEN_STEP, 1.0 / p_dest_size.x, 1.0 / p_dest_size.y, post.shader_version, mode, flags);
		post.shader.version_set_uniform(PostShaderGLES3::SHARPEN_AMOUNT, Math::pow(2.0f, -p_upscale_sharpness), post.shader_version, mode, flags);
	}
	post.shader.version_set_uniform(PostShaderGLES3::VIEW, float(p_view), post.shader_version, mode, flags);
	post.shader.version_set_uniform(PostShaderGLES3::LUMINANCE_MULTIPLIER, p_luminance_multiplier, post.shader_version, mode, flags);

	_draw_screen_triangle();

	// Reset state
	if (p_glow != nullptr) {
		glActiveTexture(GL_TEXTURE1);
		glBindTexture(GL_TEXTURE_2D, 0);
		if (p_glow->map != 0) {
			glActiveTexture(GL_TEXTURE7);
			glBindTexture(GL_TEXTURE_2D, 0);
		}
	}

	if (flags & PostShaderGLES3::USE_LIGHT_SHAFTS) {
		glActiveTexture(GL_TEXTURE6);
		glBindTexture(GL_TEXTURE_2D, 0);
	}
	light_shafts_texture = 0; // One frame's shafts at a time.

	if (flags & PostShaderGLES3::USE_AUTO_EXPOSURE) {
		glActiveTexture(GL_TEXTURE3);
		glBindTexture(GL_TEXTURE_2D, 0);
	}
	auto_exposure_texture = 0;

	// Return back to nearest
	glActiveTexture(GL_TEXTURE0);
	glTexParameteri(texture_target, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
	glTexParameteri(texture_target, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
	glBindTexture(texture_target, 0);

	glDisable(GL_BLEND);
	glEnable(GL_DEPTH_TEST);
	glDepthMask(GL_TRUE);
	glBindFramebuffer(GL_FRAMEBUFFER, GLES3::TextureStorage::system_fbo);
}

#endif // GLES3_ENABLED
