/**************************************************************************/
/*  scene_feature_textures.h                                              */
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

#include "core/typedefs.h"

namespace RendererRD {

// Which native-only features may put their textures into the Forward+ scene shader (webgpu_notes/TASKS.md 4.122).
//
// The scene fragment stage on WebGPU has 48 sampled textures for the renderer's own, the material's and the VoxelGI
// or lightmap arrays, which expand into whatever is left. Each of these features adds one or two scene textures, so on
// a device whose stage is that tight (WebGPU, and the shader baker's web target) a feature's scene part is compiled
// in only when the project uses it: the web export finds out with the same scan as its warnings and records the
// answer in the project setting SETTING of the exported project (and hands it to the baker for the bake). A project
// that uses none keeps the scene shader it had before, byte for byte.
//
// Native drivers are answered "yes" through the SUPPORTS_TEXTURE_ARRAY_BINDINGS stand-in for "not WebGPU" (TASKS.md
// trap 2.77-a), so nothing changes there.
class SceneFeatureTextures {
public:
	enum Feature : uint32_t {
		AERIAL_PERSPECTIVE = 1 << 0, // The atmosphere's aerial perspective and the moon's volume (bindings 39, 45).
		CLOUD_SHADOW = 1 << 1, // The volumetric clouds' shadow (41).
		WEATHER = 1 << 2, // The weather's wetness and puddle mask (44).
		SHADOW_CLIPMAP = 1 << 3, // Cached directional shadow clipmaps (46).
	};

	static constexpr const char *SETTING = "rendering/webgpu/scene_feature_textures";
	static constexpr const char *SETTING_HINT = "Aerial Perspective,Cloud Shadow,Weather,Shadow Clipmaps";

	// Whether the current device (or the bake's target, inside the shader baker) may compile p_feature's scene part.
	static bool allows(Feature p_feature);

	// The shader baker's answer for its target, from the project being exported; -1 when no bake is running.
	static void set_bake_mask(int64_t p_mask);

private:
	static int64_t bake_mask;
};

} // namespace RendererRD
