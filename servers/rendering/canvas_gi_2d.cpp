/**************************************************************************/
/*  canvas_gi_2d.cpp                                                      */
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

#include "canvas_gi_2d.h"

#include "core/config/project_settings.h"
#include "core/os/os.h"

namespace CanvasGI2D {

void register_project_settings() {
	// Off by default everywhere, mobile adapters included: the phone probe (task 544) measured 10 ms at quarter resolution, so GI is
	// only an opt-in there, at an eighth resolution.
	GLOBAL_DEF("rendering/2d/gi/enabled", false);
	GLOBAL_DEF("rendering/2d/gi/allow_on_mobile", false);
	GLOBAL_DEF(PropertyInfo(Variant::INT, "rendering/2d/gi/resolution", PROPERTY_HINT_ENUM, "Full,Half,Quarter,Eighth"), RESOLUTION_HALF);
	GLOBAL_DEF(PropertyInfo(Variant::INT, "rendering/2d/gi/cascades", PROPERTY_HINT_RANGE, "2,6,1"), 5);
	GLOBAL_DEF(PropertyInfo(Variant::INT, "rendering/2d/gi/quality", PROPERTY_HINT_ENUM, "Low,Medium,High"), QUALITY_MEDIUM);
	GLOBAL_DEF(PropertyInfo(Variant::FLOAT, "rendering/2d/gi/occluder_bounce", PROPERTY_HINT_RANGE, "0.0,1.0,0.01"), 0.1f);
}

bool is_allowed_on_this_device() {
	static const bool mobile = OS::get_singleton()->has_feature("mobile") || OS::get_singleton()->has_feature("web_android") || OS::get_singleton()->has_feature("web_ios");
	return !mobile || GLOBAL_GET_CACHED(bool, "rendering/2d/gi/allow_on_mobile");
}

Settings read_settings() {
	Settings settings;
	settings.enabled = GLOBAL_GET("rendering/2d/gi/enabled");
	settings.resolution = Resolution(CLAMP(int(GLOBAL_GET("rendering/2d/gi/resolution")), 0, 3));
	settings.cascades = CLAMP(int(GLOBAL_GET("rendering/2d/gi/cascades")), int(MIN_CASCADES), int(MAX_CASCADES));
	settings.quality = Quality(CLAMP(int(GLOBAL_GET("rendering/2d/gi/quality")), 0, 2));
	settings.occluder_bounce = CLAMP(float(GLOBAL_GET("rendering/2d/gi/occluder_bounce")), 0.0f, 1.0f);
	return settings;
}

Layout compute_layout(const Size2i &p_viewport_size, const Settings &p_settings) {
	Layout layout;
	const int divisor = p_settings.divisor();
	layout.cascades = CLAMP(p_settings.cascades, int(MIN_CASCADES), int(MAX_CASCADES));
	layout.content = Size2i(MAX((p_viewport_size.x + divisor - 1) / divisor, 1), MAX((p_viewport_size.y + divisor - 1) / divisor, 1));
	const int unit = 1 << layout.cascades;
	layout.size = Size2i(((layout.content.x + unit - 1) / unit) * unit, ((layout.content.y + unit - 1) / unit) * unit);
	int jump = 1;
	while (jump * 2 < MAX(layout.content.x, layout.content.y)) {
		jump *= 2;
	}
	for (; jump >= 1; jump /= 2) {
		layout.jumps.push_back(jump);
	}
	return layout;
}

} // namespace CanvasGI2D
