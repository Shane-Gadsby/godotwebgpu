/**************************************************************************/
/*  ssao.cpp                                                              */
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

#include "ssao.h"

#ifdef GLES3_ENABLED

#include "drivers/gles3/storage/texture_storage.h"

using namespace GLES3;

SSAO::SSAO() {
	shader.initialize();
	shader_version = shader.version_create();

	glGenBuffers(1, &screen_triangle);
	glBindBuffer(GL_ARRAY_BUFFER, screen_triangle);
	const float qv[6] = { -1.0f, -1.0f, 3.0f, -1.0f, -1.0f, 3.0f };
	glBufferData(GL_ARRAY_BUFFER, sizeof(float) * 6, qv, GL_STATIC_DRAW);
	glBindBuffer(GL_ARRAY_BUFFER, 0);

	glGenVertexArrays(1, &screen_triangle_array);
	glBindVertexArray(screen_triangle_array);
	glBindBuffer(GL_ARRAY_BUFFER, screen_triangle);
	glVertexAttribPointer(RSE::ARRAY_VERTEX, 2, GL_FLOAT, GL_FALSE, sizeof(float) * 2, nullptr);
	glEnableVertexAttribArray(RSE::ARRAY_VERTEX);
	glBindVertexArray(0);
	glBindBuffer(GL_ARRAY_BUFFER, 0);
}

SSAO::~SSAO() {
	glDeleteBuffers(1, &screen_triangle);
	glDeleteVertexArrays(1, &screen_triangle_array);
	shader.version_free(shader_version);
}

void SSAO::_draw_screen_triangle() {
	glBindVertexArray(screen_triangle_array);
	glDrawArrays(GL_TRIANGLES, 0, 3);
	glBindVertexArray(0);
}

GLuint SSAO::process(const Parameters &p_params, Ref<ScratchBuffers> &r_buffers) {
	ERR_FAIL_COND_V(p_params.depth == 0 || p_params.view_count == 0, 0);

	const Size2i view_size = p_params.half_size ? Size2i((p_params.size.x + 1) / 2, (p_params.size.y + 1) / 2) : p_params.size;
	const Size2i buffer_size = Size2i(view_size.x * p_params.view_count, view_size.y);
	static const char *const label = "SSAO buffers";
	if (r_buffers.is_null() || !r_buffers->matches(label, buffer_size, GL_RGBA8)) {
		r_buffers.unref(); // First, so a resize does not hold both.
		r_buffers = ScratchBuffers::acquire(label, 2, buffer_size, GL_RGBA8, GL_RGBA, GL_UNSIGNED_BYTE, 4);
		if (r_buffers.is_null()) {
			return 0;
		}
	}

	const int column = view_size.x * p_params.view;
	const uint64_t flags = p_params.depth_is_array ? uint64_t(SsaoShaderGLES3::USE_MULTIVIEW) : 0;
	const SsaoShaderGLES3::ShaderVariant mode = SsaoShaderGLES3::MODE_SSAO;

	glViewport(column, 0, view_size.x, view_size.y);
	glBindFramebuffer(GL_FRAMEBUFFER, r_buffers->fbos[0]);
	if (!shader.version_bind_shader(shader_version, mode, flags)) {
		return 0;
	}

	const GLenum depth_target = p_params.depth_is_array ? GL_TEXTURE_2D_ARRAY : GL_TEXTURE_2D;
	glActiveTexture(GL_TEXTURE0);
	glBindTexture(depth_target, p_params.depth);
	glTexParameteri(depth_target, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
	glTexParameteri(depth_target, GL_TEXTURE_MIN_FILTER, GL_NEAREST);

	const Projection &p = p_params.projection;
	shader.version_set_uniform(SsaoShaderGLES3::VIEW, float(p_params.view), shader_version, mode, flags);
	shader.version_set_uniform(SsaoShaderGLES3::INV_PROJECTION, p.inverse(), shader_version, mode, flags);
	shader.version_set_uniform(SsaoShaderGLES3::RADIUS_INFO, Math::abs(p.columns[0][0]) * 0.5f, Math::abs(p.columns[1][1]) * 0.5f, p.columns[2][3], p.columns[3][3], shader_version, mode, flags);
	shader.version_set_uniform(SsaoShaderGLES3::TARGET_SIZE, float(view_size.x), float(view_size.y), shader_version, mode, flags);
	shader.version_set_uniform(SsaoShaderGLES3::TARGET_COLUMN, float(column), shader_version, mode, flags);
	shader.version_set_uniform(SsaoShaderGLES3::RADIUS, p_params.radius, shader_version, mode, flags);
	shader.version_set_uniform(SsaoShaderGLES3::INTENSITY, p_params.intensity, shader_version, mode, flags);
	shader.version_set_uniform(SsaoShaderGLES3::POWER, p_params.power, shader_version, mode, flags);
	shader.version_set_uniform(SsaoShaderGLES3::HORIZON, p_params.horizon, shader_version, mode, flags);
	shader.version_set_uniform(SsaoShaderGLES3::DETAIL, p_params.detail, shader_version, mode, flags);
	shader.version_set_uniform(SsaoShaderGLES3::FADE_FROM, p_params.fadeout_from, shader_version, mode, flags);
	shader.version_set_uniform(SsaoShaderGLES3::FADE_TO, p_params.fadeout_to, shader_version, mode, flags);
	shader.version_set_uniform(SsaoShaderGLES3::SAMPLE_COUNT, p_params.sample_count, shader_version, mode, flags);
	shader.version_set_uniform(SsaoShaderGLES3::NORMAL_STEP, p_params.half_size ? 2 : 1, shader_version, mode, flags);
	_draw_screen_triangle();

	glBindTexture(depth_target, 0);

	// The blur, a direction per pass, between the two textures.
	const SsaoShaderGLES3::ShaderVariant blur = SsaoShaderGLES3::MODE_BLUR;
	const float edge_threshold = (1.0f - CLAMP(p_params.sharpness, 0.0f, 1.0f)) * 2.0f + 0.005f;
	int source = 0;
	for (int pass = 0; pass < p_params.blur_passes; pass++) {
		glBindFramebuffer(GL_FRAMEBUFFER, r_buffers->fbos[1 - source]);
		if (!shader.version_bind_shader(shader_version, blur)) {
			break;
		}
		glBindTexture(GL_TEXTURE_2D, r_buffers->textures[source]);
		shader.version_set_uniform(SsaoShaderGLES3::COLUMN_RANGE, float(column), float(column + view_size.x - 1), shader_version, blur);
		shader.version_set_uniform(SsaoShaderGLES3::BLUR_DIRECTION, pass % 2 == 0 ? 1.0f : 0.0f, pass % 2 == 0 ? 0.0f : 1.0f, shader_version, blur);
		shader.version_set_uniform(SsaoShaderGLES3::EDGE_THRESHOLD, edge_threshold, shader_version, blur);
		_draw_screen_triangle();
		source = 1 - source;
	}

	glBindTexture(GL_TEXTURE_2D, 0);
	return r_buffers->textures[source];
}

#endif // GLES3_ENABLED
