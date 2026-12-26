/**************************************************************************/
/*  glow.cpp                                                              */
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

#include "glow.h"

#ifdef GLES3_ENABLED

#include "drivers/gles3/rasterizer_util_gles3.h"
#include "drivers/gles3/storage/config.h"
#include "drivers/gles3/storage/texture_storage.h"

using namespace GLES3;

Glow *Glow::singleton = nullptr;

Glow *Glow::get_singleton() {
	return singleton;
}

Glow::Glow() {
	singleton = this;

	glow.shader.initialize();
	glow.shader_version = glow.shader.version_create();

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

Glow::~Glow() {
	glDeleteBuffers(1, &screen_triangle);
	glDeleteVertexArrays(1, &screen_triangle_array);

	glow.shader.version_free(glow.shader_version);

	singleton = nullptr;
}

void Glow::_draw_pass(const Level &p_level, GLuint p_source) {
	glBindFramebuffer(GL_FRAMEBUFFER, p_level.fbo);
	// Each glow pass writes its whole level, so there is nothing to load first.
	RasterizerUtilGLES3::invalidate_framebuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0);
	glViewport(0, 0, p_level.size.x, p_level.size.y);
	glBindTexture(GL_TEXTURE_2D, p_source);
	glDrawArrays(GL_TRIANGLES, 0, 3);
}

Glow::Result Glow::process_glow(GLuint p_source_color, Size2i p_size, const Glow::Level *p_glow_buffers, uint32_t p_view, bool p_use_multiview) {
	Result result;
	ERR_FAIL_COND_V(p_source_color == 0, result);
	ERR_FAIL_COND_V(p_glow_buffers[BUFFER_COUNT - 1].color == 0, result);

	// The chain of blurs runs down to the coarsest level that has a weight. The weighted levels are then added back up to
	// the finest one that has a weight, which is what the post pass samples.
	int first = -1;
	int last = 0;
	for (int i = 0; i < RSE::MAX_GLOW_LEVELS; i++) {
		if (glow_levels[i] > 0.01f) {
			first = first < 0 ? i : first;
			last = i;
		}
	}

	const Level *levels = p_glow_buffers;
	const Level *temps = p_glow_buffers + RSE::MAX_GLOW_LEVELS;
	const uint64_t encoded = Config::get_singleton()->radiance.encoded ? (uint64_t)GlowShaderGLES3::ENCODED_BUFFERS : 0;

	// Reset some OpenGL state...
	glDisable(GL_BLEND);
	glDisable(GL_DEPTH_TEST);
	glDepthMask(GL_FALSE);

	// Every pass draws the same triangle: bind it once for the whole chain.
	glBindVertexArray(screen_triangle_array);
	glActiveTexture(GL_TEXTURE0);

#define GLOW_UNIFORM(m_name, m_mode, m_specialization, ...) \
	glow.shader.version_set_uniform(GlowShaderGLES3::m_name, __VA_ARGS__, glow.shader_version, GlowShaderGLES3::m_mode, m_specialization)
#define GLOW_BIND(m_mode, m_specialization) \
	if (!glow.shader.version_bind_shader(glow.shader_version, GlowShaderGLES3::m_mode, m_specialization)) { \
		glBindVertexArray(0); \
		return result; \
	}

	// Level 0, half resolution: the scene in linear light, blurred, then the threshold.
	{
		const uint64_t specialization = encoded | (p_use_multiview ? (uint64_t)GlowShaderGLES3::USE_MULTIVIEW : 0) | (source_linear ? (uint64_t)GlowShaderGLES3::SOURCE_LINEAR : 0) | (auto_exposure_texture != 0 ? (uint64_t)GlowShaderGLES3::USE_AUTO_EXPOSURE : 0);
		GLOW_BIND(MODE_FILTER, specialization);
		GLOW_UNIFORM(VIEW, MODE_FILTER, specialization, float(p_view));
		GLOW_UNIFORM(LUMINANCE_MULTIPLIER, MODE_FILTER, specialization, luminance_multiplier);
		GLOW_UNIFORM(GLOW_LUMINANCE_CAP, MODE_FILTER, specialization, glow_hdr_luminance_cap);
		if (auto_exposure_texture != 0) {
			glActiveTexture(GL_TEXTURE1);
			glBindTexture(GL_TEXTURE_2D, auto_exposure_texture);
			glActiveTexture(GL_TEXTURE0);
			GLOW_UNIFORM(AUTO_EXPOSURE_SCALE, MODE_FILTER, specialization, auto_exposure_scale);
		}
		glBindFramebuffer(GL_FRAMEBUFFER, levels[0].fbo);
		RasterizerUtilGLES3::invalidate_framebuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0);
		glViewport(0, 0, levels[0].size.x, levels[0].size.y);
		glBindTexture(p_use_multiview ? GL_TEXTURE_2D_ARRAY : GL_TEXTURE_2D, p_source_color);
		glDrawArrays(GL_TRIANGLES, 0, 3);

		GLOW_BIND(MODE_BLUR, encoded);
		GLOW_UNIFORM(PIXEL_STEP, MODE_BLUR, encoded, 1.0 / levels[0].size.x, 0.0);
		GLOW_UNIFORM(GLOW_STRENGTH, MODE_BLUR, encoded, 1.0);
		_draw_pass(temps[0], levels[0].color);

		GLOW_BIND(MODE_THRESHOLD, encoded);
		GLOW_UNIFORM(PIXEL_STEP, MODE_THRESHOLD, encoded, 0.0, 1.0 / levels[0].size.y);
		GLOW_UNIFORM(GLOW_STRENGTH, MODE_THRESHOLD, encoded, glow_strength);
		GLOW_UNIFORM(GLOW_BLOOM, MODE_THRESHOLD, encoded, glow_bloom);
		GLOW_UNIFORM(GLOW_HDR_THRESHOLD, MODE_THRESHOLD, encoded, glow_hdr_bleed_threshold);
		GLOW_UNIFORM(GLOW_HDR_SCALE, MODE_THRESHOLD, encoded, glow_hdr_bleed_scale);
		GLOW_UNIFORM(GLOW_LUMINANCE_CAP, MODE_THRESHOLD, encoded, glow_hdr_luminance_cap);
		_draw_pass(levels[0], temps[0].color);
	}

	for (int i = 1; i <= last; i++) {
		GLOW_BIND(MODE_DOWNSAMPLE, encoded);
		GLOW_UNIFORM(PIXEL_STEP, MODE_DOWNSAMPLE, encoded, 1.0 / levels[i].size.x, 0.0);
		_draw_pass(temps[i], levels[i - 1].color);

		GLOW_BIND(MODE_BLUR, encoded);
		GLOW_UNIFORM(PIXEL_STEP, MODE_BLUR, encoded, 0.0, 1.0 / levels[i].size.y);
		GLOW_UNIFORM(GLOW_STRENGTH, MODE_BLUR, encoded, glow_strength);
		_draw_pass(levels[i], temps[i].color);
	}

	// Add the levels up, coarsest first, each at its weight. The sums go to the second buffer of each size.
	result.color = levels[last].color;
	result.scale = glow_levels[MAX(first, 0)];
	if (first < 0) {
		result.scale = 0.0;
	} else if (first < last) {
		GLOW_BIND(MODE_UPSAMPLE, encoded);
		for (int i = last - 1; i >= first; i--) {
			glActiveTexture(GL_TEXTURE1);
			glBindTexture(GL_TEXTURE_2D, result.color);
			glActiveTexture(GL_TEXTURE0);
			GLOW_UNIFORM(LEVEL_WEIGHT, MODE_UPSAMPLE, encoded, glow_levels[i] > 0.01f ? glow_levels[i] : 0.0f);
			// The coarsest level has not been weighted yet.
			GLOW_UNIFORM(COARSER_WEIGHT, MODE_UPSAMPLE, encoded, i == last - 1 ? glow_levels[last] : 1.0f);
			_draw_pass(temps[i], levels[i].color);
			result.color = temps[i].color;
		}
		result.scale = 1.0;
		glActiveTexture(GL_TEXTURE1);
		glBindTexture(GL_TEXTURE_2D, 0);
		glActiveTexture(GL_TEXTURE0);
	}

#undef GLOW_UNIFORM
#undef GLOW_BIND

	glEnable(GL_DEPTH_TEST);
	glDepthMask(GL_TRUE);
	glBindTexture(GL_TEXTURE_2D, 0);
	glBindVertexArray(0);
	glBindFramebuffer(GL_FRAMEBUFFER, GLES3::TextureStorage::system_fbo);

	return result;
}

#endif // GLES3_ENABLED
