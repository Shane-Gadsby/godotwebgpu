/**************************************************************************/
/*  glow.h                                                                */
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

#include "drivers/gles3/shaders/effects/glow.glsl.gen.h"
#include "servers/rendering/rendering_server_enums.h"

namespace GLES3 {

class Glow {
private:
	static Glow *singleton;

	struct GlowShader {
		GlowShaderGLES3 shader;
		RID shader_version;
	} glow;

	float luminance_multiplier = 1.0;

	bool source_linear = false;

	GLuint auto_exposure_texture = 0;
	float auto_exposure_scale = 1.0;

	float glow_intensity = 1.0;
	float glow_bloom = 0.0;
	float glow_hdr_bleed_threshold = 1.0;
	float glow_hdr_bleed_scale = 2.0;
	float glow_hdr_luminance_cap = 12.0;
	float glow_strength = 1.0;
	// Weight of each level, as Environment.glow_levels. Level 0 is half resolution, as in Forward+, and each next one
	// half again.
	float glow_levels[RSE::MAX_GLOW_LEVELS] = {};

	// Use for full-screen effects. Slightly more efficient than screen_quad as this eliminates pixel overdraw along the diagonal.
	GLuint screen_triangle = 0;
	GLuint screen_triangle_array = 0;

public:
	// One buffer for each of Environment.glow_levels, then a second of each size for the separable blur and the sums.
	static constexpr int BUFFER_COUNT = RSE::MAX_GLOW_LEVELS * 2;

	struct Level {
		Size2i size;
		GLuint color = 0;
		GLuint fbo = 0;
	};

private:
	void _draw_pass(const Level &p_level, GLuint p_source);

public:
	// What the post pass reads: one texture, times scale.
	struct Result {
		GLuint color = 0;
		float scale = 1.0;
	};

	static Glow *get_singleton();

	Glow();
	~Glow();

	void set_intensity(float p_value) { glow_intensity = p_value; }
	void set_luminance_multiplier(float p_luminance_multiplier) { luminance_multiplier = p_luminance_multiplier; }
	void set_source_linear(bool p_linear) { source_linear = p_linear; }
	// As PostEffects::set_auto_exposure(), for the frames that follow.
	void set_auto_exposure(GLuint p_luminance, float p_scale) {
		auto_exposure_texture = p_luminance;
		auto_exposure_scale = p_scale;
	}
	void set_glow_bloom(float p_bloom) { glow_bloom = p_bloom; }
	void set_glow_hdr_bleed_threshold(float p_threshold) { glow_hdr_bleed_threshold = p_threshold; }
	void set_glow_hdr_bleed_scale(float p_scale) { glow_hdr_bleed_scale = p_scale; }
	void set_glow_hdr_luminance_cap(float p_cap) { glow_hdr_luminance_cap = p_cap; }

	void set_glow_strength(float p_strength) { glow_strength = p_strength; }
	void set_glow_levels(const Vector<float> &p_levels) {
		for (int i = 0; i < RSE::MAX_GLOW_LEVELS; i++) {
			glow_levels[i] = i < p_levels.size() ? p_levels[i] : 0.0f;
		}
	}

	// p_glow_buffers holds BUFFER_COUNT buffers, float or (without a renderable float format)
	// encoded, as RenderSceneBuffersGLES3::check_glow_buffers() makes them.
	Result process_glow(GLuint p_source_color, Size2i p_size, const Level *p_glow_buffers, uint32_t p_view = 0, bool p_use_multiview = false);
};

} //namespace GLES3

#endif // GLES3_ENABLED
