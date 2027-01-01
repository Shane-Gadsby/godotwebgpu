/**************************************************************************/
/*  cubemap_filter.h                                                      */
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

#include "core/templates/hash_map.h"
#include "core/templates/local_vector.h"
#include "drivers/gles3/shaders/effects/cubemap_filter.glsl.gen.h"
#include "drivers/gles3/shaders/effects/sky_irradiance.glsl.gen.h"

namespace GLES3 {

class CubemapFilter {
private:
	struct CMF {
		CubemapFilterShaderGLES3 shader;
		RID shader_version;
	} cubemap_filter;

	struct Irradiance {
		SkyIrradianceShaderGLES3 shader;
		RID shader_version;
	} irradiance;
	// Without attributes: the projection's vertices read the source cubemap alone.
	GLuint empty_array = 0;

	static CubemapFilter *singleton;

	// Use for full-screen effects. Slightly more efficient than screen_quad as this eliminates pixel overdraw along the diagonal.
	GLuint screen_triangle = 0;
	GLuint screen_triangle_array = 0;

	uint32_t ggx_samples = 128;
	int roughness_layers = 8;

	void _set_filter_uniforms(CubemapFilterShaderGLES3::ShaderVariant p_mode, int p_source_size, int p_level_count, int p_layer, bool p_fast);

	// The samples of one roughness level. They follow from the key alone, so they are worked out once and kept: a sky
	// that is filtered every frame only uploads them.
	struct SampleTable {
		LocalVector<float> directions; // Four floats a sample: the direction and the source mipmap.
		float weight = 0.0;
		uint32_t count = 0; // Samples above the horizon.
	};
	HashMap<uint64_t, SampleTable> sample_tables;
	static void _fill_sample_table(SampleTable &r_table, int p_source_size, int p_level_count, int p_layer, int p_level, uint32_t p_sample_count);

public:
	// Spherical harmonics of the first three bands, a vec4 each.
	static constexpr int IRRADIANCE_SH_COUNT = 9;

	static CubemapFilter *get_singleton() {
		return singleton;
	}

	CubemapFilter();
	~CubemapFilter();

	// How many mipmaps of a radiance map with p_mipmap_count of them hold filtered roughness levels: level i of n is
	// filtered for the perceptual roughness i / (n - 1) and read at sqrt(roughness) * (n - 1), as in the other renderers.
	int get_roughness_levels(int p_mipmap_count) const { return CLAMP(roughness_layers, 1, MAX(p_mipmap_count, 1)); }

	void filter_radiance(GLuint p_source_cubemap, GLuint p_dest_cubemap, GLuint p_dest_framebuffer, int p_source_size, int p_level_count, int p_layer, bool p_fast = false);
	// The same filter into level p_layer of an octahedral map, layer p_dest_layer of a 2D array.
	void filter_radiance_octahedral(GLuint p_source_cubemap, GLuint p_dest_array, int p_dest_layer, int p_dest_size, float p_border, GLuint p_dest_framebuffer, int p_source_size, int p_level_count, int p_layer);

	// A buffer of IRRADIANCE_SH_COUNT vec4, zeroed, for project_irradiance() to write.
	GLuint create_irradiance_buffer();
	// Writes the ambient light of p_source_cubemap, which must have mipmaps, into p_buffer on the GPU.
	void project_irradiance(GLuint p_source_cubemap, int p_source_size, GLuint p_buffer);
};

} //namespace GLES3

#endif // GLES3_ENABLED
