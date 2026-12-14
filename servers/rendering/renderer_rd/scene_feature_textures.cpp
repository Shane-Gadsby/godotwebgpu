/**************************************************************************/
/*  scene_feature_textures.cpp                                            */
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

#include "scene_feature_textures.h"

#include "core/config/project_settings.h"
#include "servers/rendering/rendering_device.h"

namespace RendererRD {

int64_t SceneFeatureTextures::bake_mask = -1;

bool SceneFeatureTextures::allows(Feature p_feature) {
	RenderingDevice *rd = RenderingDevice::get_singleton();
	if (rd == nullptr) {
		return false;
	}
	if (rd->has_feature(RD::SUPPORTS_TEXTURE_ARRAY_BINDINGS)) {
		return true; // A native driver: its stages have room to spare.
	}
	// Inside the baker, has_feature() answers as the web target, and the project's answer comes from the baker.
	if (bake_mask >= 0) {
		return (uint64_t(bake_mask) & p_feature) != 0;
	}
	ProjectSettings *ps = ProjectSettings::get_singleton();
	return ps != nullptr && ps->has_setting(SETTING) && (uint64_t(int64_t(ps->get_setting(SETTING))) & p_feature) != 0;
}

void SceneFeatureTextures::set_bake_mask(int64_t p_mask) {
	bake_mask = p_mask;
}

} // namespace RendererRD
