/**************************************************************************/
/*  ssao.h                                                                */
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

#include "core/math/projection.h"
#include "drivers/gles3/effects/scratch_buffers.h"
#include "drivers/gles3/shaders/effects/ssao.glsl.gen.h"

namespace GLES3 {

// Screen-space ambient occlusion in the Compatibility renderer: computed from the depth pre-pass, at half the width and
// height unless the project asks for full size, blurred, and read by scene.glsl for the ambient light.
class SSAO {
private:
	SsaoShaderGLES3 shader;
	RID shader_version;

	GLuint screen_triangle = 0;
	GLuint screen_triangle_array = 0;

	void _draw_screen_triangle();

public:
	struct Parameters {
		GLuint depth = 0;
		bool depth_is_array = false;
		Size2i size; // Of the depth buffer.
		bool half_size = true;
		uint32_t view = 0; // The depth layer to read.
		uint32_t view_count = 1; // The views are stored next to each other.
		Projection projection; // The one the depth was drawn with.
		float radius = 1.0;
		float intensity = 2.0;
		float power = 1.5;
		float detail = 0.5;
		float horizon = 0.06;
		float sharpness = 0.98;
		float fadeout_from = 50.0;
		float fadeout_to = 300.0;
		int sample_count = 8;
		int blur_passes = 2;
	};

	// Renders one view's occlusion into r_buffers (see ScratchBuffers) and returns the texture that holds it, or 0.
	GLuint process(const Parameters &p_params, Ref<ScratchBuffers> &r_buffers);

	SSAO();
	~SSAO();
};

} // namespace GLES3

#endif // GLES3_ENABLED
