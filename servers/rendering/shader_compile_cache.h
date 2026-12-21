/**************************************************************************/
/*  shader_compile_cache.h                                                */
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
#include "core/templates/hash_map.h"
#include "core/variant/dictionary.h"
#include "servers/rendering/shader_compiler.h"

// What a shader's compile produced, kept so that a baked web export can skip the compile (task 522). Compiling a canvas shader means
// ShaderLanguage parsing the text and ShaderCompiler writing the GLSL pieces ShaderRD assembles, about 8 ms for the HTML UI painter's
// two shaders at a view's first paint, most of it a browser compiling the compiler's own WebAssembly on its first call. The export's
// shader baker already bakes what comes after that (the compiled variants); this is the step before it.
//
// While an export bakes, the shaders made for the bake are recorded here (RenderingServer is asked, `begin_recording()` /
// `end_recording()`), the export plugin adds the result to the pack as `FILE_PATH`, and a shader whose text is in that file gets its
// compile results from it. The file names the shader toolchain it was made with (shader_toolchain.h), which lists the compiler's
// own sources, so a template whose compiler differs from the editor's finds nothing and compiles, as before.
class ShaderCompileCache {
public:
	static constexpr const char *FILE_PATH = "res://.godot/shader_compile_cache.bin";

	// A compile's results, packed: the generated code, the uniforms the shader declares and `p_extra` for what the caller keeps
	// besides (a canvas shader's blend mode and usage flags). Written field by field, so a change to GeneratedCode or to
	// ShaderNode::Uniform must change this too: the unit test compares them all.
	static PackedByteArray encode(const ShaderCompiler::GeneratedCode &p_code, const HashMap<StringName, ShaderLanguage::ShaderNode::Uniform> &p_uniforms, const Dictionary &p_extra);
	static bool decode(const PackedByteArray &p_bytes, ShaderCompiler::GeneratedCode &r_code, HashMap<StringName, ShaderLanguage::ShaderNode::Uniform> &r_uniforms, Dictionary &r_extra);

	// Whether a compile of this text gives the same result anywhere: nothing it reads from the project (includes) or from global
	// shader parameters (their types are the project's, set at run time).
	static bool is_cacheable(const String &p_shader_code, const ShaderCompiler::GeneratedCode &p_code, const HashMap<StringName, ShaderLanguage::ShaderNode::Uniform> &p_uniforms);

	// A compile's packed result for this shader text, if the project's file has one. The file is read on the first call.
	static bool find(const String &p_shader_code, PackedByteArray &r_bytes);

	static void begin_recording();
	static bool is_recording();
	static void record(const String &p_shader_code, const PackedByteArray &p_bytes);
	// The file's contents, and recording stops.
	static PackedByteArray end_recording();

	// Reads this file (the project's by default) on the next `find()`. For tests.
	static void reset(const String &p_file_path = FILE_PATH);
};
