/**************************************************************************/
/*  test_metahuman_shared_shader.h                                        */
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

#include "tests/test_macros.h"

#ifdef TOOLS_ENABLED

#include "../editor/metahuman_shared_shader.h"

#include "core/io/file_access.h"
#include "tests/test_utils.h"

namespace TestMetaHumanSharedShader {

TEST_CASE("[MetaHuman][SceneTree] Imported characters share one shader file per source") {
	const String folder = TestUtils::get_temp_path("metahuman_shaders");
	const String code = "shader_type spatial;\n// one\n";
	const String path = folder.path_join("skin.gdshader");

	Ref<Shader> first = metahuman_shared_shader(folder, "skin", code);
	REQUIRE(first.is_valid());
	CHECK(first->get_path() == path);
	CHECK_MESSAGE(metahuman_shared_shader(folder, "skin", code) == first, "A second character must get the same Shader object.");

	// A newer importer source replaces a file nobody touched, in the object already in use.
	const String newer = "shader_type spatial;\n// two\n";
	CHECK(metahuman_shared_shader(folder, "skin", newer) == first);
	CHECK(first->get_code().ends_with(newer));
	CHECK(FileAccess::get_file_as_string(path).ends_with(newer));

	// An edited file is the user's.
	const String edited = FileAccess::get_file_as_string(path) + "// mine\n";
	FileAccess::open(path, FileAccess::WRITE)->store_string(edited);
	ERR_PRINT_OFF;
	CHECK(metahuman_shared_shader(folder, "skin", code) == first);
	ERR_PRINT_ON;
	CHECK(FileAccess::get_file_as_string(path) == edited);
}

} // namespace TestMetaHumanSharedShader

#endif // TOOLS_ENABLED
