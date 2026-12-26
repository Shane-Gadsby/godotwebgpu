/**************************************************************************/
/*  test_dummy_material_storage.cpp                                       */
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

TEST_FORCE_LINK(test_dummy_material_storage)

#include "servers/rendering/rendering_server.h"
#include "tests/test_tools.h"

namespace TestDummyMaterialStorage {

// Every built-in sampler that can be handed to a function (the sky's RADIANCE cannot), handed to a function: the compiler has to know a sampler for each of them.
static const char *CANVAS_SHADER = R"(
shader_type canvas_item;
uniform float width = 1.0;
float alpha_of(sampler2D tex, vec2 uv) { return texture(tex, uv).a; }
float alpha_of_normal(sampler2D tex, vec2 uv) { return texture(tex, uv).a; }
float alpha_of_specular(sampler2D tex, vec2 uv) { return texture(tex, uv).a; }
float alpha_of_emission(sampler2D tex, vec2 uv) { return texture(tex, uv).a; }
void fragment() {
	COLOR.a = alpha_of(TEXTURE, UV) + alpha_of_normal(NORMAL_TEXTURE, UV);
	COLOR.a += alpha_of_specular(SPECULAR_SHININESS_TEXTURE, UV) + alpha_of_emission(EMISSION_TEXTURE, UV) * width;
}
)";

// The headless renderer compiles shaders only for their uniforms, and must do it without errors.
TEST_CASE("[SceneTree][RenderingServer] The dummy renderer compiles built-in samplers passed to functions") {
	ErrorDetector error_detector;
	RID shader = RS::get_singleton()->shader_create();
	RS::get_singleton()->shader_set_code(shader, CANVAS_SHADER);

	List<PropertyInfo> parameters;
	RS::get_singleton()->get_shader_parameter_list(shader, &parameters);
	CHECK_MESSAGE(parameters.size() == 1, "The shader compiled.");
	CHECK_FALSE_MESSAGE(error_detector.has_error, "Compiling logged no error.");
	RS::get_singleton()->free_rid(shader);
}

} // namespace TestDummyMaterialStorage
