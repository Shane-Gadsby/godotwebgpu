/**************************************************************************/
/*  cubemap_filter.cpp                                                    */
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

#include "cubemap_filter.h"

#ifdef GLES3_ENABLED

#include "core/config/project_settings.h"
#include "drivers/gles3/storage/config.h"
#include "drivers/gles3/storage/texture_storage.h"
#include "drivers/gles3/storage/utilities.h"

using namespace GLES3;

CubemapFilter *CubemapFilter::singleton = nullptr;

CubemapFilter::CubemapFilter() {
	singleton = this;
	// Use a factor 4 larger for the compatibility renderer to make up for the fact
	// That we don't use an array texture. We will reduce samples on low roughness
	// to compensate.
	ggx_samples = 4 * uint32_t(GLOBAL_GET("rendering/reflections/sky_reflections/ggx_samples"));
	roughness_layers = GLOBAL_GET("rendering/reflections/sky_reflections/roughness_layers");

	{
		String defines;
		defines += "\n#define MAX_SAMPLE_COUNT " + itos(ggx_samples) + "\n";
		if (GLES3::Config::get_singleton()->radiance.encoded) {
			defines += "\n#define RADIANCE_ENCODED\n";
		}
		cubemap_filter.shader.initialize(defines);
		cubemap_filter.shader_version = cubemap_filter.shader.version_create();
	}

	{
		irradiance.shader.initialize(GLES3::Config::get_singleton()->radiance.encoded ? "\n#define RADIANCE_ENCODED\n" : "");
		irradiance.shader_version = irradiance.shader.version_create();
		glGenVertexArrays(1, &empty_array);
	}

	{ // Screen Triangle.
		glGenBuffers(1, &screen_triangle);
		glBindBuffer(GL_ARRAY_BUFFER, screen_triangle);

		const float qv[6] = {
			-1.0f,
			-1.0f,
			-1.0f,
			3.0f,
			3.0f,
			-1.0f,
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

CubemapFilter::~CubemapFilter() {
	glDeleteBuffers(1, &screen_triangle);
	glDeleteVertexArrays(1, &screen_triangle_array);

	glDeleteVertexArrays(1, &empty_array);
	cubemap_filter.shader.version_free(cubemap_filter.shader_version);
	irradiance.shader.version_free(irradiance.shader_version);
	singleton = nullptr;
}

// Helper functions for IBL filtering

Vector3 importance_sample_GGX(Vector2 xi, float roughness4) {
	// Compute distribution direction
	float phi = 2.0 * Math::PI * xi.x;
	float cos_theta = std::sqrt((1.0 - xi.y) / (1.0 + (roughness4 - 1.0) * xi.y));
	float sin_theta = std::sqrt(1.0 - cos_theta * cos_theta);

	// Convert to spherical direction
	Vector3 half_vector;
	half_vector.x = sin_theta * std::cos(phi);
	half_vector.y = sin_theta * std::sin(phi);
	half_vector.z = cos_theta;

	return half_vector;
}

float distribution_GGX(float NdotH, float roughness4) {
	float NdotH2 = NdotH * NdotH;
	float denom = (NdotH2 * (roughness4 - 1.0) + 1.0);
	denom = Math::PI * denom * denom;

	return roughness4 / denom;
}

float radical_inverse_vdC(uint32_t bits) {
	bits = (bits << 16) | (bits >> 16);
	bits = ((bits & 0x55555555) << 1) | ((bits & 0xAAAAAAAA) >> 1);
	bits = ((bits & 0x33333333) << 2) | ((bits & 0xCCCCCCCC) >> 2);
	bits = ((bits & 0x0F0F0F0F) << 4) | ((bits & 0xF0F0F0F0) >> 4);
	bits = ((bits & 0x00FF00FF) << 8) | ((bits & 0xFF00FF00) >> 8);

	return float(bits) * 2.3283064365386963e-10;
}

Vector2 hammersley(uint32_t i, uint32_t N) {
	return Vector2(float(i) / float(N), radical_inverse_vdC(i));
}

void CubemapFilter::_fill_sample_table(SampleTable &r_table, int p_source_size, int p_level_count, int p_layer, int p_level, uint32_t p_sample_count) {
	float roughness = float(p_layer) / (p_level_count - 1);
	roughness *= roughness; // Convert to non-perceptual roughness.
	float roughness4 = roughness * roughness;
	roughness4 *= roughness4;

	float solid_angle_texel = 4.0 * Math::PI / float(6 * p_source_size * p_source_size);

	r_table.directions.resize(4 * p_sample_count);

	uint32_t index = 0;
	float weight = 0.0;
	for (uint32_t i = 0; i < p_sample_count; i++) {
		Vector2 xi = hammersley(i, p_sample_count);
		Vector3 dir = importance_sample_GGX(xi, roughness4);
		Vector3 light_vec = (2.0 * dir.z * dir - Vector3(0.0, 0.0, 1.0));

		if (light_vec.z <= 0.0) {
			continue;
		}

		r_table.directions[index * 4] = light_vec.x;
		r_table.directions[index * 4 + 1] = light_vec.y;
		r_table.directions[index * 4 + 2] = light_vec.z;

		float D = distribution_GGX(dir.z, roughness4);
		float pdf = D * dir.z / (4.0 * dir.z) + 0.0001;

		float solid_angle_sample = 1.0 / (float(p_sample_count) * pdf + 0.0001);

		float mip_level = MAX(0.5 * std::log2(solid_angle_sample / solid_angle_texel) + float(MAX(1, p_level - 3)), 1.0);

		r_table.directions[index * 4 + 3] = mip_level;
		weight += light_vec.z;
		index++;
	}

	r_table.weight = weight;
	r_table.count = index;
}

void CubemapFilter::_set_filter_uniforms(CubemapFilterShaderGLES3::ShaderVariant p_mode, int p_source_size, int p_level_count, int p_layer, bool p_fast) {
	const uint32_t sample_counts[5] = { 1, ggx_samples / 16, ggx_samples / 8, ggx_samples / 4, ggx_samples };
	// The level of the default 8 this roughness falls on: fewer levels must not mean fewer samples for a wide filter.
	const int level = p_layer * 7 / (p_level_count - 1);
	uint32_t sample_count = sample_counts[MIN(4, level)];
	if (p_fast) {
		// For a map that is filtered again every frame: half the texture reads in all. The source mipmap a sample
		// reads follows from the number of samples, so fewer of them blur more instead of leaving gaps.
		const uint32_t fast_counts[5] = { 1, ggx_samples / 32, ggx_samples / 16, ggx_samples / 8, ggx_samples / 2 };
		sample_count = MIN(sample_count, MAX(4u, fast_counts[MIN(4, level)]));
	}

	const uint64_t key = uint64_t(p_source_size) << 32 | uint64_t(p_level_count) << 24 | uint64_t(p_layer) << 16 | sample_count;
	SampleTable *table = sample_tables.getptr(key);
	if (!table) {
		table = &sample_tables.insert(key, SampleTable())->value;
		_fill_sample_table(*table, p_source_size, p_level_count, p_layer, level, sample_count);
	}

	glUniform4fv(cubemap_filter.shader.version_get_uniform(CubemapFilterShaderGLES3::SAMPLE_DIRECTIONS_MIP, cubemap_filter.shader_version, p_mode), sample_count, table->directions.ptr());
	cubemap_filter.shader.version_set_uniform(CubemapFilterShaderGLES3::WEIGHT, table->weight, cubemap_filter.shader_version, p_mode);
	cubemap_filter.shader.version_set_uniform(CubemapFilterShaderGLES3::SAMPLE_COUNT, table->count, cubemap_filter.shader_version, p_mode);
}

void CubemapFilter::filter_radiance(GLuint p_source_cubemap, GLuint p_dest_cubemap, GLuint p_dest_framebuffer, int p_source_size, int p_level_count, int p_layer, bool p_fast) {
	glActiveTexture(GL_TEXTURE0);
	glBindTexture(GL_TEXTURE_CUBE_MAP, p_source_cubemap);
	glBindFramebuffer(GL_FRAMEBUFFER, p_dest_framebuffer);

	CubemapFilterShaderGLES3::ShaderVariant mode = CubemapFilterShaderGLES3::MODE_DEFAULT;

	if (p_layer == 0) {
		glGenerateMipmap(GL_TEXTURE_CUBE_MAP);
		// Copy over base layer without filtering.
		mode = CubemapFilterShaderGLES3::MODE_COPY;
	}

	int size = p_source_size >> p_layer;
	glViewport(0, 0, size, size);
	glBindVertexArray(screen_triangle_array);

	bool success = cubemap_filter.shader.version_bind_shader(cubemap_filter.shader_version, mode);
	if (!success) {
		return;
	}

	if (p_layer > 0) {
		_set_filter_uniforms(mode, p_source_size, p_level_count, p_layer, p_fast);
	}

	for (int i = 0; i < 6; i++) {
		glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_CUBE_MAP_POSITIVE_X + i, p_dest_cubemap, p_layer);
#ifdef DEBUG_ENABLED
		GLenum status = glCheckFramebufferStatus(GL_FRAMEBUFFER);
		if (status != GL_FRAMEBUFFER_COMPLETE) {
			WARN_PRINT("Could not bind sky radiance face: " + itos(i) + ", status: " + GLES3::TextureStorage::get_singleton()->get_framebuffer_error(status));
		}
#endif
		cubemap_filter.shader.version_set_uniform(CubemapFilterShaderGLES3::FACE_ID, i, cubemap_filter.shader_version, mode);

		glDrawArrays(GL_TRIANGLES, 0, 3);
	}
	glBindVertexArray(0);
	glBindFramebuffer(GL_FRAMEBUFFER, GLES3::TextureStorage::system_fbo);
}

void CubemapFilter::filter_radiance_octahedral(GLuint p_source_cubemap, GLuint p_dest_array, int p_dest_layer, int p_dest_size, float p_border, GLuint p_dest_framebuffer, int p_source_size, int p_level_count, int p_layer) {
	glActiveTexture(GL_TEXTURE0);
	glBindTexture(GL_TEXTURE_CUBE_MAP, p_source_cubemap);
	glBindFramebuffer(GL_FRAMEBUFFER, p_dest_framebuffer);

	CubemapFilterShaderGLES3::ShaderVariant mode = CubemapFilterShaderGLES3::MODE_OCTAHEDRAL;

	if (p_layer == 0) {
		glGenerateMipmap(GL_TEXTURE_CUBE_MAP);
		mode = CubemapFilterShaderGLES3::MODE_OCTAHEDRAL_COPY;
	}

	const int size = p_dest_size >> p_layer;
	glViewport(0, 0, size, size);
	glBindVertexArray(screen_triangle_array);

	if (!cubemap_filter.shader.version_bind_shader(cubemap_filter.shader_version, mode)) {
		return;
	}

	if (p_layer > 0) {
		_set_filter_uniforms(mode, p_source_size, p_level_count, p_layer, false);
	}
	cubemap_filter.shader.version_set_uniform(CubemapFilterShaderGLES3::BORDER, p_border, cubemap_filter.shader_version, mode);

	glFramebufferTextureLayer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, p_dest_array, p_layer, p_dest_layer);
	glDrawArrays(GL_TRIANGLES, 0, 3);

	glBindVertexArray(0);
	glBindFramebuffer(GL_FRAMEBUFFER, GLES3::TextureStorage::system_fbo);
}

GLuint CubemapFilter::create_irradiance_buffer() {
	const float zero[IRRADIANCE_SH_COUNT * 4] = {};
	GLuint buffer = 0;
	glGenBuffers(1, &buffer);
	glBindBuffer(GL_COPY_WRITE_BUFFER, buffer);
	GLES3::Utilities::get_singleton()->buffer_allocate_data(GL_COPY_WRITE_BUFFER, buffer, sizeof(zero), zero, GL_DYNAMIC_COPY, "Sky ambient buffer");
	glBindBuffer(GL_COPY_WRITE_BUFFER, 0);
	return buffer;
}

void CubemapFilter::project_irradiance(GLuint p_source_cubemap, int p_source_size, GLuint p_buffer) {
	const SkyIrradianceShaderGLES3::ShaderVariant mode = SkyIrradianceShaderGLES3::MODE_DEFAULT;
	if (!irradiance.shader.version_bind_shader(irradiance.shader_version, mode)) {
		return;
	}

	// A mipmap of 16 texels a face holds all that nine coefficients can tell, and keeps a small sun's energy.
	const int face_size = MIN(16, p_source_size);
	irradiance.shader.version_set_uniform(SkyIrradianceShaderGLES3::FACE_SIZE, face_size, irradiance.shader_version, mode);
	irradiance.shader.version_set_uniform(SkyIrradianceShaderGLES3::SOURCE_LOD, float(Math::log2(double(p_source_size) / face_size)), irradiance.shader_version, mode);

	glActiveTexture(GL_TEXTURE0);
	glBindTexture(GL_TEXTURE_CUBE_MAP, p_source_cubemap);
	glBindVertexArray(empty_array);
	glBindBufferBase(GL_TRANSFORM_FEEDBACK_BUFFER, 0, p_buffer);
	glEnable(GL_RASTERIZER_DISCARD);
	glBeginTransformFeedback(GL_POINTS);
	glDrawArrays(GL_POINTS, 0, IRRADIANCE_SH_COUNT);
	glEndTransformFeedback();
	glDisable(GL_RASTERIZER_DISCARD);
	glBindBufferBase(GL_TRANSFORM_FEEDBACK_BUFFER, 0, 0);
	glBindVertexArray(0);
}

#endif // GLES3_ENABLED
