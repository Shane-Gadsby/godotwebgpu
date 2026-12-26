/**************************************************************************/
/*  test_shadow_defaults.cpp                                              */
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

TEST_FORCE_LINK(test_shadow_defaults)

#include "core/config/project_settings.h"
#include "servers/rendering/rendering_server.h"

namespace TestShadowDefaults {

TEST_CASE("[Rendering] Compatibility on the web takes its shadow default only where the project set nothing") {
	ProjectSettings *ps = ProjectSettings::get_singleton();
	const String name = "tests/shadow_defaults/size";
	GLOBAL_DEF(name, 4096);

	CHECK(int(RenderingServer::get_shadow_setting(name, 2048, true)) == 2048);
	CHECK_MESSAGE(int(RenderingServer::get_shadow_setting(name, 2048, false)) == 4096, "Native and WebGPU keep the plain default.");

	ps->set_setting(name, 8192);
	CHECK_MESSAGE(int(RenderingServer::get_shadow_setting(name, 2048, true)) == 8192, "A value the project set is kept.");

	ps->set_setting(name, 4096);
	ps->set_setting(name + ".web", 4096);
	CHECK_MESSAGE(int(RenderingServer::get_shadow_setting(name, 2048, true)) == 4096, "A .web override equal to the default is kept.");

	ps->set_setting(name + ".web", Variant());
	ps->set_setting(name, Variant());
}

} // namespace TestShadowDefaults
