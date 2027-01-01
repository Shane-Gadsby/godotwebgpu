/**************************************************************************/
/*  web_renderer.h                                                        */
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
#include "core/templates/vector.h"
#include "core/variant/array.h"
#include "core/variant/dictionary.h"

// WebGPU fork: what the Web export's `variant/renderer` option (webgpu_notes/TASKS.md §4.130) means. Kept free of the
// editor so a unit test can check the option against the configuration the shell receives.
namespace WebRenderer {

// The option's values, in the order of its enum hint.
enum Mode {
	MODE_WEBGPU, // The project's own renderer (Forward+ or Mobile) on WebGPU, as before the option existed.
	MODE_WEBGL2, // Compatibility on WebGL 2, whatever the project's web renderer says.
	MODE_WEBGPU_WEBGL2_FALLBACK, // Both builds in one export: WebGPU where the browser has it, WebGL 2 elsewhere.
	MODE_MAX,
};

inline const char *get_enum_hint() {
	return "WebGPU,WebGL 2 (Compatibility),WebGPU with WebGL 2 fallback";
}

// What an export in a mode ships and bakes.
struct Plan {
	// The export carries the WebGPU build (the page's main template: its HTML, JavaScript and engine).
	bool webgpu_build = true;
	// The export carries the WebGL 2 build. With the WebGPU build too, it is a second engine beside the first.
	bool webgl_build = false;
	// WebGPU-only files: baked shaders, shader extras. Only a WebGPU build reads them.
	bool webgpu_shader_files = true;
	// Whether the page decides between the builds at load.
	bool has_fallback = false;
};

inline Plan get_plan(int p_mode) {
	Plan plan;
	switch (p_mode) {
		case MODE_WEBGL2:
			plan.webgpu_build = false;
			plan.webgl_build = true;
			plan.webgpu_shader_files = false;
			break;
		case MODE_WEBGPU_WEBGL2_FALLBACK:
			plan.webgl_build = true;
			plan.has_fallback = true;
			break;
		case MODE_WEBGPU:
		default:
			break;
	}
	return plan;
}

// Whether "Compile shaders while loading" (shader_warmup/compile_shaders_while_loading, board task 382) does anything in a mode:
// only a WebGL 2 build compiles programs ahead (WebGPU bakes its shaders instead), so a WebGPU export ignores the option.
inline bool compiles_shaders_while_loading(int p_mode, bool p_option) {
	return p_option && get_plan(p_mode).webgl_build;
}

// "web[_dlink][_nothreads]_{debug,release}.zip" for the WebGPU templates, with "web_webgl..." for the WebGL 2 ones.
inline String get_template_name(bool p_extension, bool p_thread_support, bool p_debug, bool p_webgl) {
	String name = p_webgl ? "web_webgl" : "web";
	if (p_extension) {
		name += "_dlink";
	}
	if (!p_thread_support) {
		name += "_nothreads";
	}
	name += p_debug ? "_debug.zip" : "_release.zip";
	return name;
}

// The Compatibility renderer, as the command line the engine takes it: main.cpp lets it win over the project's own
// `rendering/renderer/rendering_method` and its web override, which is why one pack serves both builds.
inline Vector<String> get_webgl_args() {
	Vector<String> args;
	args.push_back("--rendering-method");
	args.push_back("gl_compatibility");
	args.push_back("--rendering-driver");
	args.push_back("opengl3");
	return args;
}

// The WebGL 2 build's name in a fallback export: `<name>.webgl.wasm` (and `.side.wasm`), `<name>.webgl.js`.
inline String get_webgl_executable(const String &p_name) {
	return p_name + ".webgl";
}

// The WebGPU build's glue on its own in a fallback export: `<name>.webgpu.js`.
inline String get_webgpu_glue(const String &p_name) {
	return p_name + ".webgpu.js";
}

inline bool is_rd_method(const String &p_rendering_method) {
	return p_rendering_method == "forward_plus" || p_rendering_method == "mobile";
}

// Whether the project's web renderer fits the mode: WebGPU runs Forward+ and Mobile only, so a Compatibility project
// needs WebGL 2 (a WebGPU template shows it a black canvas, TASKS.md §3 trap 44), and so does a fallback export's WebGPU half.
inline bool project_fits_mode(int p_mode, const String &p_rendering_method) {
	if (p_mode == MODE_WEBGL2) {
		return true;
	}
	return is_rd_method(p_rendering_method);
}

// Fills the renderer's part of the shell's configuration (the keys engine.js reads) and the engine's command line.
// p_rendering_method is the project's `rendering/renderer/rendering_method.web`.
inline void apply_to_config(int p_mode, const String &p_rendering_method, const String &p_name, Dictionary &r_config, Array &r_args) {
	switch (p_mode) {
		case MODE_WEBGL2: {
			r_config["renderingDriver"] = "opengl3";
			for (const String &arg : get_webgl_args()) {
				r_args.push_back(arg);
			}
		} break;
		case MODE_WEBGPU_WEBGL2_FALLBACK: {
			// WebGPU is the preference: the shell asks the browser for an adapter and the engine switches to the
			// WebGL 2 build described here when there is none.
			r_config["renderingDriver"] = "webgpu";
			Dictionary fallback;
			fallback["executable"] = get_webgl_executable(p_name);
			fallback["glue"] = get_webgl_executable(p_name) + ".js";
			Array fallback_args;
			for (const String &arg : get_webgl_args()) {
				fallback_args.push_back(arg);
			}
			fallback["args"] = fallback_args;
			r_config["webglFallback"] = fallback;
		} break;
		case MODE_WEBGPU:
		default: {
			r_config["renderingDriver"] = is_rd_method(p_rendering_method) ? "webgpu" : "opengl3";
		} break;
	}
}

} //namespace WebRenderer
