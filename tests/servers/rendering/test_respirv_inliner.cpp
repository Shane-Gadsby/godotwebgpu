/**************************************************************************/
/*  test_respirv_inliner.cpp                                              */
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

TEST_FORCE_LINK(test_respirv_inliner)

#include "modules/modules_enabled.gen.h"

#if defined(VULKAN_ENABLED) && defined(MODULE_GLSLANG_ENABLED)

#include "modules/glslang/shader_compile.h"

#include <thirdparty/re-spirv/re-spirv.h>

namespace TestRespirvInliner {

constexpr uint32_t OP_FUNCTION = 54;
constexpr uint32_t OP_FUNCTION_END = 56;
constexpr uint32_t OP_VARIABLE = 59;
constexpr uint32_t OP_LABEL = 248;

static Vector<uint8_t> compile(const String &p_main) {
	const String source = R"(#version 450
layout(set = 0, binding = 0, std430) buffer Data { vec4 values[4]; uint index; } data;
layout(local_size_x = 1) in;
void helper() {
	vec4 picked[2];
	picked[0] = data.values[0];
	picked[1] = data.values[1];
	data.values[2] = picked[data.index & 1u];
}
void main() {
)" + p_main +
			"}\n";
	String error;
	Vector<uint8_t> spirv = compile_glslang_shader(RenderingDeviceCommons::SHADER_STAGE_COMPUTE, source, RenderingDeviceCommons::SHADER_LANGUAGE_VULKAN_VERSION_1_1, RenderingDeviceCommons::SHADER_SPIRV_VERSION_1_3, &error);
	CHECK_MESSAGE(!spirv.is_empty(), error);
	return spirv;
}

// Inlines the shader, then checks that one function is left and that all of its variables open its first block, as SPIR-V
// demands. Returns how many there are, or -1.
static int inlined_variables(const Vector<uint8_t> &p_spirv) {
	respv::Shader shader(p_spirv.ptr(), p_spirv.size(), true);
	REQUIRE_FALSE(shader.empty());
	const std::vector<uint32_t> &words = shader.inlinedSpirvWords;

	int functions = 0;
	int variables = 0;
	bool in_function = false;
	bool start_of_function = false;
	for (size_t i = 5; i < words.size();) {
		const uint32_t op = words[i] & 0xFFFF;
		const uint32_t word_count = words[i] >> 16;
		if (word_count == 0) {
			return -1;
		}
		if (op == OP_FUNCTION) {
			functions++;
			in_function = true;
			start_of_function = true;
		} else if (op == OP_FUNCTION_END) {
			in_function = false;
		} else if (in_function && op == OP_VARIABLE) {
			if (!start_of_function) {
				return -1;
			}
			variables++;
		} else if (op != OP_LABEL) {
			start_of_function = false;
		}
		i += word_count;
	}
	return functions == 1 ? variables : -1;
}

TEST_CASE("[Rendering][Vulkan] re-spirv inlines a function's variables into an entry point") {
	SUBCASE("That has no variables of its own") {
		// Wrote far outside of the buffer, as the space was only reserved at the entry point's first variable.
		CHECK(inlined_variables(compile("	helper();\n")) == 1);
	}

	SUBCASE("That has variables of its own") {
		CHECK(inlined_variables(compile("	vec4 own[2];\n	own[0] = vec4(1.0);\n	own[1] = vec4(2.0);\n	helper();\n	data.values[3] = own[data.index & 1u];\n")) == 2);
	}

	SUBCASE("Twice") {
		CHECK(inlined_variables(compile("	helper();\n	helper();\n")) == 2);
	}
}

} // namespace TestRespirvInliner

#endif // VULKAN_ENABLED && MODULE_GLSLANG_ENABLED
