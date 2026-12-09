/**************************************************************************/
/*  weather.h                                                             */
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

#include "core/string/ustring.h"

namespace RendererRD {

// The scene shaders' wet surfaces (webgpu_notes/TASKS.md section 2.88). The state is RenderingServer::weather_*; this is
// only the question of whether the device can run the term, and the define the Forward+ scene shader reads.
class Weather {
public:
	// What the weather itself needs: a rendering device. The rain, the lens drops and the spray are ordinary spatial
	// shaders and particles, so they run on every driver the Forward+ renderer does, WebGPU included.
	static bool device_supported();
	// Whether the scene shaders compile the wet surface term in (the WEATHER_ENABLED define and the binding-44 puddle
	// mask texture). Every native driver, and WebGPU only for a project that uses the weather: its scene fragment
	// stage has no texture to spare for one that does not (SceneFeatureTextures::WEATHER, webgpu_notes/TASKS.md section
	// 4.122). The define, the texture binding and the uniform set must all ask this one function, or
	// uniform_set_create fails on the extra binding.
	static bool scene_supported();
	// The define the scene shader reads, or an empty string where scene_supported() is false.
	static String shader_define();
};

} // namespace RendererRD
