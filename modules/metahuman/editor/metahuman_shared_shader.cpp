/**************************************************************************/
/*  metahuman_shared_shader.cpp                                           */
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

#include "metahuman_shared_shader.h"

#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/resource_loader.h"
#include "editor/file_system/editor_file_system.h"

namespace {

// The first line of a file this importer wrote, followed by the MD5 of the rest.
const String HEADER = "// MetaHuman importer: shared by every imported character and updated on reimport. Edit it and it is left alone. Hash: ";

bool _write_shader(const String &p_path, const String &p_code) {
	Ref<FileAccess> file = FileAccess::open(p_path, FileAccess::WRITE);
	ERR_FAIL_COND_V_MSG(file.is_null(), false, vformat("MetaHuman: could not write '%s'.", p_path));
	file->store_string(HEADER + p_code.md5_text() + "\n" + p_code);
	return true;
}

} // namespace

Ref<Shader> metahuman_shared_shader(const String &p_folder, const String &p_kind, const String &p_code) {
	const String path = p_folder.path_join(p_kind + ".gdshader");
	bool written = false;
	if (FileAccess::exists(path)) {
		const String text = FileAccess::get_file_as_string(path);
		const int newline = text.find_char('\n');
		const String body = text.substr(newline + 1);
		if (newline >= 0 && text.begins_with(HEADER) && text.substr(HEADER.length(), newline - HEADER.length()).strip_edges() == body.md5_text()) {
			if (body != p_code) {
				written = _write_shader(path, p_code);
			}
		} else if (body != p_code) {
			WARN_PRINT(vformat("MetaHuman: '%s' has been edited, so it is used as it is. Delete it and reimport to get this editor's version.", path));
		}
	} else {
		ERR_FAIL_COND_V(DirAccess::make_dir_recursive_absolute(p_folder) != OK, Ref<Shader>());
		written = _write_shader(path, p_code);
		ERR_FAIL_COND_V(!written, Ref<Shader>());
	}

	Ref<Shader> shader = ResourceLoader::load(path, "Shader");
	ERR_FAIL_COND_V_MSG(shader.is_null(), Ref<Shader>(), vformat("MetaHuman: could not load '%s'.", path));
	// The loader may hand back a copy cached from before the file changed.
	if (written && shader->get_code() != FileAccess::get_file_as_string(path)) {
		shader->set_code(FileAccess::get_file_as_string(path));
	}
	if (written && EditorFileSystem::get_singleton()) {
		EditorFileSystem::get_singleton()->update_file(path);
	}
	return shader;
}
