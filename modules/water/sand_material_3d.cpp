/**************************************************************************/
/*  sand_material_3d.cpp                                                  */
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

#include "sand_material_3d.h"

#include "core/io/file_access.h"
#include "core/object/class_db.h"
#include "core/os/os.h"

#include "modules/water/sand_shaders.h"

Ref<Shader> SandMaterial3D::shared_shader;

String SandMaterial3D::get_shader_source() {
	return sand_get_shader_code();
}

void SandMaterial3D::cleanup_statics() {
	shared_shader.unref();
}

void SandMaterial3D::_validate_property(PropertyInfo &p_property) const {
	// The shader belongs to the class: it is not saved with the material, so an engine update reaches old scenes.
	if (p_property.name == "shader") {
		p_property.usage = PROPERTY_USAGE_NONE;
	}
}

void SandMaterial3D::_bind_methods() {
	ClassDB::bind_static_method("SandMaterial3D", D_METHOD("get_shader_source"), &SandMaterial3D::get_shader_source);
}

SandMaterial3D::SandMaterial3D() {
	if (shared_shader.is_null()) {
		shared_shader.instantiate();
		String code = sand_get_shader_code();
		// A developer aid: GODOT_SAND_SHADER names a file that replaces the shader, so a look can be tuned without relinking.
		const String override_path = OS::get_singleton()->get_environment("GODOT_SAND_SHADER");
		if (!override_path.is_empty()) {
			code = FileAccess::get_file_as_string(override_path);
		}
		shared_shader->set_code(code);
	}
	set_shader(shared_shader);
}
