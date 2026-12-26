/**************************************************************************/
/*  post_effects.h                                                        */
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

#include "drivers/gles3/effects/glow.h"
#include "drivers/gles3/shaders/effects/post.glsl.gen.h"

namespace GLES3 {

class PostEffects {
private:
	struct Post {
		PostShaderGLES3 shader;
		RID shader_version;
	} post;

	static PostEffects *singleton;

	// Use for full-screen effects. Slightly more efficient than screen_quad as this eliminates pixel overdraw along the diagonal.
	GLuint screen_triangle = 0;
	GLuint screen_triangle_array = 0;

	void _draw_screen_triangle();

	// Light shafts for the next post_copy() only (GLES3::LightShafts).
	GLuint light_shafts_texture = 0;
	Color light_shafts_scale;
	// Auto exposure for the next post_copy() only (GLES3::AutoExposure).
	GLuint auto_exposure_texture = 0;
	float auto_exposure_scale = 1.0;

public:
	// The glow the post pass composites: one fetch of color (GLES3::Glow::Result), blended as the Environment says.
	struct GlowSettings {
		Glow::Result glow;
		float intensity = 1.0; // The mix amount in GLOW_BLEND_MODE_MIX.
		RSE::EnvironmentGlowBlendMode blend_mode = RSE::ENV_GLOW_BLEND_MODE_SCREEN;
		GLuint map = 0; // 0 for none.
		float map_strength = 0.0;
	};

	static PostEffects *get_singleton();

	PostEffects();
	~PostEffects();

	// The next post_copy() adds p_texture times p_scale (rgb) to the frame in linear light; 0 for none.
	void set_light_shafts(GLuint p_texture, const Color &p_scale) {
		light_shafts_texture = p_texture;
		light_shafts_scale = p_scale;
	}

	// The next post_copy() scales the frame by p_scale over the luminance in p_luminance; 0 for no auto exposure.
	void set_auto_exposure(GLuint p_luminance, float p_scale) {
		auto_exposure_texture = p_luminance;
		auto_exposure_scale = p_scale;
	}

	// p_upscale_sharpness: fsr_sharpness, to sharpen the upscale with; negative for none.
	void post_copy(GLuint p_dest_framebuffer, Size2i p_dest_size, GLuint p_source_color,
			Size2i p_source_size, float p_luminance_multiplier, const GlowSettings *p_glow,
			float p_glow_white, uint32_t p_view = 0, bool p_use_multiview = false, uint64_t p_spec_constants = 0, bool p_bilinear_filtering = true, float p_upscale_sharpness = -1.0, const Point2i &p_dest_origin = Point2i(), bool p_flip_y = false);
};

} //namespace GLES3

#endif // GLES3_ENABLED
