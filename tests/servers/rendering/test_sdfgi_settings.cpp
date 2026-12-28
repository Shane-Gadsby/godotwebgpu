/**************************************************************************/
/*  test_sdfgi_settings.cpp                                               */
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

#include "tests/test_macros.h"

TEST_FORCE_LINK(test_sdfgi_settings)

#include "core/config/project_settings.h"
#include "servers/rendering/rendering_server.h"

namespace TestSDFGISettings {

TEST_CASE("[Rendering][SceneTree] The SDFGI ray count setting names the count each value gives") {
	List<PropertyInfo> properties;
	ProjectSettings::get_singleton()->get_property_list(&properties);
	const String name = "rendering/global_illumination/sdfgi/probe_ray_count";
	PropertyInfo info;
	for (const PropertyInfo &E : properties) {
		if (E.name == name) {
			info = E;
		}
	}
	REQUIRE(info.name == name);

	// The counts of RSE::EnvironmentSDFGIRayCount, which the renderer indexes with the setting's value.
	const int counts[RSE::ENV_SDFGI_RAY_COUNT_MAX] = { 4, 8, 16, 32, 64, 96, 128 };
	const Vector<String> labels = info.hint_string.split(",");
	REQUIRE(labels.size() == RSE::ENV_SDFGI_RAY_COUNT_MAX);
	for (int i = 0; i < labels.size(); i++) {
		CHECK(labels[i].to_int() == counts[i]);
	}
	CHECK_MESSAGE(int(ProjectSettings::get_singleton()->property_get_revert(name)) == RSE::ENV_SDFGI_RAY_COUNT_8, "The default stays 8 rays.");
}

} // namespace TestSDFGISettings
