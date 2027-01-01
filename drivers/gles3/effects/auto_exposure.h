/**************************************************************************/
/*  auto_exposure.h                                                       */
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
#include "drivers/gles3/shaders/effects/auto_exposure.glsl.gen.h"

namespace GLES3 {

// CameraAttributes' auto exposure in the Compatibility renderer, average metering as RendererRD::Luminance does it for
// Forward+: the frame is reduced to the one texel holding the luminance the camera has adapted to, which the glow and
// post shaders read. Nothing is read back to the CPU. Needs a float color buffer.
class AutoExposure {
public:
	// The state of one viewport, empty while it has no auto exposure.
	struct Buffers {
		LocalVector<Ref<ScratchBuffers>> levels; // The reduction's levels, shared between viewports of one size.
		GLuint history[2] = {}; // The adapted luminance of this frame and of the one before, 1x1 each.
		GLuint history_fbos[2] = {};
		int current = 0;
		uint64_t version = 0;
		bool valid = false; // history[current] holds a luminance.

		void free();
		~Buffers() { free(); }
	};

	struct Parameters {
		GLuint color = 0; // The internal buffer, holding linear light.
		bool multiview = false; // It is a texture array, whose first layer is metered.
		Size2i size;
		float min_luminance = 0.0;
		float max_luminance = 0.0;
		float adjust = 0.0; // The adaptation speed times the frame's time step.
		Vector2 stops = Vector2(-1.0, -1.0); // Stops up and down this frame (auto_exposure_speed_up/_down); -1 moves by adjust.
		float exposure = 1.0; // The Environment's exposure, which the buffer already has in it.
		bool log_average = false;
		uint64_t version = 0; // Changes when auto exposure is turned on: the first frame then adapts at once.
	};

	// The texture holding the adapted luminance, or 0 if nothing could be metered.
	GLuint process(const Parameters &p_params, Buffers &r_buffers);

	AutoExposure();
	~AutoExposure();

private:
	AutoExposureShaderGLES3 shader;
	RID shader_version;

	GLuint screen_triangle = 0;
	GLuint screen_triangle_array = 0;
};

} //namespace GLES3

#endif // GLES3_ENABLED
