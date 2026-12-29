/**************************************************************************/
/*  depth_of_field.h                                                      */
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

#include "drivers/gles3/effects/scratch_buffers.h"
#include "drivers/gles3/shaders/effects/depth_of_field.glsl.gen.h"
#include "servers/rendering/storage/camera_attributes_storage.h"

namespace GLES3 {

// CameraAttributes' depth of field in the Compatibility renderer (RendererRD::BokehDOF is the reference). It reads the
// internal 3D buffer and its depth and writes the blurred frame back into that buffer, so what reads the frame after it
// (glow, light shafts, the post pass) needs nothing of its own.
class DepthOfField {
public:
	// The buffers of one viewport, null while nothing uses them.
	struct Buffers {
		Ref<ScratchBuffers> coc; // Full size: the frame in linear light, the blur size in alpha.
		Ref<ScratchBuffers> full; // Full size: the first pass of a box or hexagon at High quality.
		Ref<ScratchBuffers> half; // Two half-size buffers.

		void unref() {
			coc.unref();
			full.unref();
			half.unref();
		}
	};

	struct Parameters {
		GLuint color = 0; // The internal buffer: read, and written back.
		GLuint depth = 0;
		bool multiview = false; // The two above are texture arrays.
		uint32_t view = 0;
		Size2i size;
		RID camera_attributes;
		Projection projection; // The one the depth was drawn with.
		Projection view_projection; // The camera's own, without the depth correction.
		bool orthogonal = false;
		bool flip_y = true; // The buffer's rows run from the top of the image down.
		bool msaa = false; // The two above were resolved from MSAA samples.
		bool source_linear = false; // False: sRGB-encoded scene light times the luminance multiplier.
		float luminance_multiplier = 1.0;
	};

	void process(const Parameters &p_params, Buffers &r_buffers);

	DepthOfField();
	~DepthOfField();

private:
	DepthOfFieldShaderGLES3 shader;
	RID shader_version;

	GLuint screen_triangle = 0;
	GLuint screen_triangle_array = 0;
	GLuint output_fbo = 0;

	void _draw_screen_triangle();
};

} // namespace GLES3

#endif // GLES3_ENABLED
