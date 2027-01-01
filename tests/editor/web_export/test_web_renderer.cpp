/**************************************************************************/
/*  test_web_renderer.cpp                                                 */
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

TEST_FORCE_LINK(test_web_renderer)

#ifdef TOOLS_ENABLED

#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "tests/test_utils.h"

#include "platform/web/export/export_plugin.h"
#include "platform/web/export/web_renderer.h"

// WebGPU fork: the Web export's `variant/renderer` option and the configuration the page receives for it.
namespace TestWebRenderer {

static Array webgl_args_array() {
	Array args;
	for (const String &arg : WebRenderer::get_webgl_args()) {
		args.push_back(arg);
	}
	return args;
}

TEST_CASE("[WebExport] The renderer option's modes ship the right builds") {
	const WebRenderer::Plan webgpu = WebRenderer::get_plan(WebRenderer::MODE_WEBGPU);
	CHECK(webgpu.webgpu_build);
	CHECK_FALSE(webgpu.webgl_build);
	CHECK(webgpu.webgpu_shader_files);
	CHECK_FALSE(webgpu.has_fallback);

	// A WebGL 2 export has no WebGPU build, so nothing to bake shaders for.
	const WebRenderer::Plan webgl = WebRenderer::get_plan(WebRenderer::MODE_WEBGL2);
	CHECK_FALSE(webgl.webgpu_build);
	CHECK(webgl.webgl_build);
	CHECK_FALSE(webgl.webgpu_shader_files);
	CHECK_FALSE(webgl.has_fallback);

	const WebRenderer::Plan fallback = WebRenderer::get_plan(WebRenderer::MODE_WEBGPU_WEBGL2_FALLBACK);
	CHECK(fallback.webgpu_build);
	CHECK(fallback.webgl_build);
	CHECK(fallback.webgpu_shader_files);
	CHECK(fallback.has_fallback);

	// A value an old preset or a typo could hold is the default's behaviour, never a build-less export.
	CHECK(WebRenderer::get_plan(-1).webgpu_build);
	CHECK(WebRenderer::get_plan(99).webgpu_build);
}

TEST_CASE("[WebExport] Template names") {
	CHECK(WebRenderer::get_template_name(false, false, false, false) == "web_nothreads_release.zip");
	CHECK(WebRenderer::get_template_name(true, true, true, false) == "web_dlink_debug.zip");
	CHECK(WebRenderer::get_template_name(false, false, false, true) == "web_webgl_nothreads_release.zip");
	CHECK(WebRenderer::get_template_name(true, false, true, true) == "web_webgl_dlink_nothreads_debug.zip");
	CHECK(WebRenderer::get_template_name(false, true, true, true) == "web_webgl_debug.zip");
}

TEST_CASE("[WebExport] WebGPU mode keeps what the project's renderer decides") {
	Dictionary config;
	Array args;
	WebRenderer::apply_to_config(WebRenderer::MODE_WEBGPU, "forward_plus", "game", config, args);
	CHECK(config["renderingDriver"] == "webgpu");
	CHECK_FALSE(config.has("webglFallback"));
	CHECK(args.is_empty());

	// Exports made before the option existed: a Compatibility project asked for WebGL.
	config.clear();
	WebRenderer::apply_to_config(WebRenderer::MODE_WEBGPU, "gl_compatibility", "game", config, args);
	CHECK(config["renderingDriver"] == "opengl3");
}

TEST_CASE("[WebExport] WebGL 2 mode runs Compatibility whatever the project says") {
	for (const char *method : { "forward_plus", "mobile", "gl_compatibility" }) {
		Dictionary config;
		Array args;
		WebRenderer::apply_to_config(WebRenderer::MODE_WEBGL2, method, "game", config, args);
		CHECK(config["renderingDriver"] == "opengl3");
		CHECK_FALSE(config.has("webglFallback"));
		// The command line that overrides the project's own renderer (main.cpp).
		CHECK(args == webgl_args_array());
		CHECK(WebRenderer::project_fits_mode(WebRenderer::MODE_WEBGL2, method));
	}
}

TEST_CASE("[WebExport] Fallback mode prefers WebGPU and names the WebGL 2 build") {
	Dictionary config;
	Array args;
	WebRenderer::apply_to_config(WebRenderer::MODE_WEBGPU_WEBGL2_FALLBACK, "mobile", "my game", config, args);
	CHECK(config["renderingDriver"] == "webgpu");
	// The WebGPU half runs on the project's own settings: no renderer on the command line until the page falls back.
	CHECK(args.is_empty());
	REQUIRE(config.has("webglFallback"));
	const Dictionary fallback = config["webglFallback"];
	CHECK(fallback["executable"] == "my game.webgl");
	CHECK(fallback["glue"] == "my game.webgl.js");
	CHECK(Array(fallback["args"]) == webgl_args_array());
}

TEST_CASE("[WebExport] Only Forward+ and Mobile projects fit a WebGPU build") {
	for (int mode : { int(WebRenderer::MODE_WEBGPU), int(WebRenderer::MODE_WEBGPU_WEBGL2_FALLBACK) }) {
		CHECK(WebRenderer::project_fits_mode(mode, "forward_plus"));
		CHECK(WebRenderer::project_fits_mode(mode, "mobile"));
		CHECK_FALSE(WebRenderer::project_fits_mode(mode, "gl_compatibility"));
		CHECK_FALSE(WebRenderer::project_fits_mode(mode, ""));
	}
}

#ifdef WEBGPU_SHADER_BAKER_ENABLED
// A web preset that bakes WebGPU shaders must not lose a missing wgsl_convert_cli in one log line (board task 794).
TEST_CASE("[WebExport] A missing wgsl_convert_cli is reported, naming the path it looked for") {
	const String dir = TestUtils::get_temp_path("wgsl_converter_lookup");
	DirAccess::make_dir_recursive_absolute(dir);
#ifdef WINDOWS_ENABLED
	const String tool = dir.path_join("wgsl_convert_cli.exe");
#else
	const String tool = dir.path_join("wgsl_convert_cli");
#endif
	if (FileAccess::exists(tool)) {
		DirAccess::remove_absolute(tool);
	}

	// Absent: the text names the exact path, the way to get the tool and the fact that the game converts in the browser.
	const String missing = EditorExportPlatformWeb::get_wgsl_converter_problem(dir);
	CHECK_FALSE(missing.is_empty());
	CHECK(missing.contains(tool));
	CHECK(missing.contains("wgsl_cli/build.sh"));
	CHECK(missing.contains("in the browser"));
	CHECK(missing.contains("shader_baker/enabled"));
	CHECK(missing.contains("shader_baker/allow_unbaked"));

	// Present: nothing to say.
	Ref<FileAccess> f = FileAccess::open(tool, FileAccess::WRITE);
	REQUIRE(f.is_valid());
	f->store_string("#!/bin/sh\n");
	f.unref();
	CHECK(EditorExportPlatformWeb::get_wgsl_converter_problem(dir).is_empty());

	DirAccess::remove_absolute(tool);
	CHECK_FALSE(EditorExportPlatformWeb::get_wgsl_converter_problem(dir).is_empty());
	DirAccess::remove_absolute(dir);
}
#endif // WEBGPU_SHADER_BAKER_ENABLED

} //namespace TestWebRenderer

#endif // TOOLS_ENABLED
