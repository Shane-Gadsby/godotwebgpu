/**************************************************************************/
/*  auto_exposure.cpp                                                     */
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

#include "auto_exposure.h"

#ifdef GLES3_ENABLED

#include "drivers/gles3/rasterizer_util_gles3.h"
#include "drivers/gles3/storage/texture_storage.h"
#include "drivers/gles3/storage/utilities.h"

using namespace GLES3;

AutoExposure::AutoExposure() {
	shader.initialize();
	shader_version = shader.version_create();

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

AutoExposure::~AutoExposure() {
	glDeleteBuffers(1, &screen_triangle);
	glDeleteVertexArrays(1, &screen_triangle_array);
	shader.version_free(shader_version);
}

void AutoExposure::Buffers::free() {
	levels.clear();
	for (int i = 0; i < 2; i++) {
		if (history_fbos[i] != 0) {
			glDeleteFramebuffers(1, &history_fbos[i]);
			history_fbos[i] = 0;
		}
		if (history[i] != 0) {
			GLES3::Utilities::get_singleton()->texture_free_data(history[i]);
			history[i] = 0;
		}
	}
	valid = false;
}

// Float textures are only complete with nearest filtering on devices without OES_texture_float_linear.
static void _set_nearest(GLuint p_texture) {
	glBindTexture(GL_TEXTURE_2D, p_texture);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
}

GLuint AutoExposure::process(const Parameters &p_params, Buffers &r_buffers) {
	ERR_FAIL_COND_V(p_params.color == 0 || p_params.size.x < 1 || p_params.size.y < 1, 0);
	glActiveTexture(GL_TEXTURE0);

	LocalVector<Size2i> sizes;
	Size2i level_size = p_params.size;
	do {
		level_size = Size2i((level_size.x + 7) / 8, (level_size.y + 7) / 8);
		sizes.push_back(level_size);
	} while (level_size.x > 8 || level_size.y > 8);

	r_buffers.levels.resize(sizes.size());
	for (uint32_t i = 0; i < sizes.size(); i++) {
		Ref<ScratchBuffers> &level = r_buffers.levels[i];
		if (level.is_valid() && level->size == sizes[i]) {
			continue;
		}
		level = ScratchBuffers::acquire("auto exposure level", 1, sizes[i], GL_RG32F, GL_RG, GL_FLOAT, 8);
		if (level.is_null()) {
			return 0;
		}
		glActiveTexture(GL_TEXTURE0);
		_set_nearest(level->textures[0]);
	}

	if (r_buffers.history[0] == 0) {
		for (int i = 0; i < 2; i++) {
			glGenTextures(1, &r_buffers.history[i]);
			_set_nearest(r_buffers.history[i]);
			glTexImage2D(GL_TEXTURE_2D, 0, GL_R32F, 1, 1, 0, GL_RED, GL_FLOAT, nullptr);
			glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, 0);
			GLES3::Utilities::get_singleton()->texture_allocated_data(r_buffers.history[i], 4, "auto exposure luminance");
			glGenFramebuffers(1, &r_buffers.history_fbos[i]);
			glBindFramebuffer(GL_FRAMEBUFFER, r_buffers.history_fbos[i]);
			glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, r_buffers.history[i], 0);
		}
		r_buffers.valid = false;
	}

	uint64_t specialization = p_params.log_average ? (uint64_t)AutoExposureShaderGLES3::USE_LOG_AVERAGE : 0;
	const uint64_t first_specialization = specialization | (p_params.multiview ? (uint64_t)AutoExposureShaderGLES3::USE_MULTIVIEW : 0);
	// All three before drawing any: a program that is still compiling must not leave a half-made luminance behind.
	if (!shader.version_bind_shader(shader_version, AutoExposureShaderGLES3::MODE_FIRST, first_specialization) ||
			(sizes.size() > 1 && !shader.version_bind_shader(shader_version, AutoExposureShaderGLES3::MODE_REDUCE, specialization)) ||
			!shader.version_bind_shader(shader_version, AutoExposureShaderGLES3::MODE_ADAPT, specialization)) {
		return r_buffers.valid ? r_buffers.history[r_buffers.current] : 0;
	}

	glDisable(GL_DEPTH_TEST);
	glDepthMask(GL_FALSE);
	glDisable(GL_BLEND);
	glBindVertexArray(screen_triangle_array);

	const GLenum source_target = p_params.multiview ? GL_TEXTURE_2D_ARRAY : GL_TEXTURE_2D;
	glActiveTexture(GL_TEXTURE0);
	glBindTexture(source_target, p_params.color);
	glTexParameteri(source_target, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
	glTexParameteri(source_target, GL_TEXTURE_MIN_FILTER, GL_LINEAR);

	shader.version_bind_shader(shader_version, AutoExposureShaderGLES3::MODE_FIRST, first_specialization);
	for (uint32_t i = 0; i < sizes.size(); i++) {
		if (i == 1) {
			shader.version_bind_shader(shader_version, AutoExposureShaderGLES3::MODE_REDUCE, specialization);
		}
		glBindFramebuffer(GL_FRAMEBUFFER, r_buffers.levels[i]->fbos[0]);
		RasterizerUtilGLES3::invalidate_framebuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0);
		glViewport(0, 0, sizes[i].x, sizes[i].y);
		if (i > 0) {
			glBindTexture(GL_TEXTURE_2D, r_buffers.levels[i - 1]->textures[0]);
		}
		glDrawArrays(GL_TRIANGLES, 0, 3);
		if (i == 0) {
			glTexParameteri(source_target, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
			glTexParameteri(source_target, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
			glBindTexture(source_target, 0);
		}
	}

	const int next = 1 - r_buffers.current;
	const bool immediate = !r_buffers.valid || p_params.version != r_buffers.version;
	shader.version_bind_shader(shader_version, AutoExposureShaderGLES3::MODE_ADAPT, specialization);
	glActiveTexture(GL_TEXTURE1);
	glBindTexture(GL_TEXTURE_2D, r_buffers.history[r_buffers.current]);
	glActiveTexture(GL_TEXTURE0);
	glBindTexture(GL_TEXTURE_2D, r_buffers.levels[sizes.size() - 1]->textures[0]);
	shader.version_set_uniform(AutoExposureShaderGLES3::MIN_LUMINANCE, p_params.min_luminance, shader_version, AutoExposureShaderGLES3::MODE_ADAPT, specialization);
	shader.version_set_uniform(AutoExposureShaderGLES3::MAX_LUMINANCE, p_params.max_luminance, shader_version, AutoExposureShaderGLES3::MODE_ADAPT, specialization);
	// Forward+ does not limit it, but past 1.0 the adaptation overshoots what it moves to.
	shader.version_set_uniform(AutoExposureShaderGLES3::ADJUST, CLAMP(p_params.adjust, 0.0f, 1.0f), shader_version, AutoExposureShaderGLES3::MODE_ADAPT, specialization);
	shader.version_set_uniform(AutoExposureShaderGLES3::UP_STOPS, p_params.stops.x, shader_version, AutoExposureShaderGLES3::MODE_ADAPT, specialization);
	shader.version_set_uniform(AutoExposureShaderGLES3::DOWN_STOPS, p_params.stops.y, shader_version, AutoExposureShaderGLES3::MODE_ADAPT, specialization);
	shader.version_set_uniform(AutoExposureShaderGLES3::EXPOSURE, p_params.exposure, shader_version, AutoExposureShaderGLES3::MODE_ADAPT, specialization);
	shader.version_set_uniform(AutoExposureShaderGLES3::IMMEDIATE, immediate ? 1.0f : 0.0f, shader_version, AutoExposureShaderGLES3::MODE_ADAPT, specialization);
	glBindFramebuffer(GL_FRAMEBUFFER, r_buffers.history_fbos[next]);
	glViewport(0, 0, 1, 1);
	glDrawArrays(GL_TRIANGLES, 0, 3);

	glActiveTexture(GL_TEXTURE1);
	glBindTexture(GL_TEXTURE_2D, 0);
	glActiveTexture(GL_TEXTURE0);
	glBindTexture(GL_TEXTURE_2D, 0);
	glBindVertexArray(0);
	glEnable(GL_DEPTH_TEST);
	glDepthMask(GL_TRUE);
	glBindFramebuffer(GL_FRAMEBUFFER, GLES3::TextureStorage::system_fbo);

	r_buffers.current = next;
	r_buffers.version = p_params.version;
	r_buffers.valid = true;
	return r_buffers.history[next];
}

#endif // GLES3_ENABLED
