/**************************************************************************/
/*  fsr3.h                                                                */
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

#include "core/math/projection.h"
#include "core/math/vector2.h"
#include "core/math/vector2i.h"
#include "core/templates/rid.h"

// AMD FidelityFX Super Resolution 3 (the upscaler of FidelityFX SDK 1.1.4, MIT, thirdparty/amd-fsr3) on top of the
// RenderingDevice. The SDK's host component runs unchanged against a backend written for RenderingDevice (fsr3.cpp), the
// way FSR 2's does (fsr2.cpp). Nothing of the SDK is visible here: its headers clash with FSR 2's, so only fsr3.cpp
// includes them.
//
// The backend follows the one in godotengine/godot#111631 (HydrogenC, MIT), which integrates the same SDK version.
namespace RendererRD {

class FSR3Context;

class FSR3Effect {
public:
	struct Parameters {
		FSR3Context *context = nullptr;
		Size2i internal_size;
		Size2i target_size;
		RID color;
		// The reactivity is read from this texture's alpha (Godot keeps it in the color buffer's alpha).
		RID reactive;
		RID depth;
		// Dense motion vectors: previous minus current, in UV.
		RID velocity;
		RID exposure;
		RID output;
		float z_near = 0.0f;
		float z_far = 0.0f;
		float fovy = 0.0f;
		// The jitter in pixels of the render resolution.
		Vector2 jitter;
		float delta_time = 0.0f; // Seconds.
		// 0..1 as FSR 2's: the RCAS attenuation is 2 - 2 * sharpness stops. 0 skips the sharpening pass.
		float sharpness = 0.0f;
		bool reset_accumulation = false;
	};

	FSR3Effect();
	~FSR3Effect();

	// Null when the SDK's passes could not be set up.
	FSR3Context *create_context(Size2i p_max_render_size, Size2i p_display_size);
	static void destroy_context(FSR3Context *p_context);

	// The largest render size p_context accepts (what it was created with) and the size it upscales to.
	static Size2i get_max_render_size(const FSR3Context *p_context);
	static Size2i get_display_size(const FSR3Context *p_context);

	// Records the passes. False when the SDK refused the dispatch.
	bool upscale(const Parameters &p_params);

private:
	struct Impl;
	Impl *impl = nullptr;
};

} // namespace RendererRD
