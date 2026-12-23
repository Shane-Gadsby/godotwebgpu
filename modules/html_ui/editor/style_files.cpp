/**************************************************************************/
/*  style_files.cpp                                                       */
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

#include "style_files.h"

#include "core/io/file_access.h"
#include "core/io/resource.h"
#include "core/io/resource_loader.h"
#include "editor/editor_undo_redo_manager.h"
#include "editor/file_system/editor_file_system.h"
#include "editor/script/script_editor_base.h"
#include "editor/script/script_editor_plugin.h"
#include "scene/gui/code_edit.h"

static ScriptEditorBase *find_open_editor(const String &p_path) {
	ScriptEditor *script_editor = ScriptEditor::get_singleton();
	if (!script_editor) {
		return nullptr;
	}
	const TypedArray<ScriptEditorBase> editors = script_editor->call("get_open_script_editors");
	for (int i = 0; i < editors.size(); i++) {
		ScriptEditorBase *seb = Object::cast_to<ScriptEditorBase>(editors[i]);
		if (!seb) {
			continue;
		}
		const Ref<Resource> res = seb->get_edited_resource();
		if (res.is_valid() && res->get_path() == p_path) {
			return seb;
		}
	}
	return nullptr;
}

HashMap<String, String> &HtmlUIStyleFiles::test_unsaved_buffers() {
	static HashMap<String, String> buffers;
	return buffers;
}

bool HtmlUIStyleFiles::get_unsaved_buffer(const String &p_path, String &r_text) {
	const HashMap<String, String>::ConstIterator test_buffer = test_unsaved_buffers().find(p_path);
	if (test_buffer) {
		r_text = test_buffer->value;
		return true;
	}
	ScriptEditorBase *seb = find_open_editor(p_path);
	if (!seb || !seb->is_unsaved()) {
		return false;
	}
	CodeEdit *edit = Object::cast_to<CodeEdit>(seb->get_base_editor());
	if (!edit) {
		return false;
	}
	r_text = edit->get_text();
	return true;
}

// A built-in resource's path ("res://scene.tscn::CssStyleSheet_x") is no file: the text is the resource's `source`.
static Ref<Resource> get_built_in(const String &p_path) {
	if (!p_path.contains("::")) {
		return Ref<Resource>();
	}
	Ref<Resource> res = ResourceCache::get_ref(p_path);
	return res.is_valid() && res->has_method("get_source") && res->has_method("set_source") ? res : Ref<Resource>();
}

String HtmlUIStyleFiles::TextSource::get_text(const String &p_file) const {
	if (!own_path.is_empty() && p_file == own_path) {
		return own_text;
	}
	const Ref<Resource> built_in = get_built_in(p_file);
	if (built_in.is_valid()) {
		return String(built_in->call("get_source"));
	}
	String buffer;
	if (get_unsaved_buffer(p_file, buffer)) {
		return buffer;
	}
	return FileAccess::get_file_as_string(p_file);
}

bool HtmlUIStyleFiles::write_text(const String &p_path, const String &p_text, bool &r_buffer_only, String &r_error) {
	r_buffer_only = false;
	const Ref<Resource> built_in = get_built_in(p_path);
	if (built_in.is_valid()) {
		built_in->call("set_source", p_text);
		// No undo action of its own is made here (the callers' are the history), so the scene is told it is unsaved.
		EditorUndoRedoManager *ur = EditorUndoRedoManager::get_singleton();
		if (ur && ur->get_history_id_for_object(built_in.ptr()) != EditorUndoRedoManager::INVALID_HISTORY) {
			ur->set_history_as_unsaved(ur->get_history_id_for_object(built_in.ptr()));
		}
		return true;
	}
	const HashMap<String, String>::Iterator test_buffer = test_unsaved_buffers().find(p_path);
	if (test_buffer) {
		test_buffer->value = p_text;
		r_buffer_only = true;
		return true;
	}
	ScriptEditorBase *seb = find_open_editor(p_path);
	if (seb && seb->is_unsaved()) {
		CodeEdit *edit = Object::cast_to<CodeEdit>(seb->get_base_editor());
		if (edit) {
			const int line = edit->get_caret_line();
			const int column = edit->get_caret_column();
			edit->begin_complex_operation();
			edit->set_text(p_text);
			edit->set_caret_line(MIN(line, edit->get_line_count() - 1));
			edit->set_caret_column(column);
			edit->end_complex_operation();
			r_buffer_only = true;
			return true;
		}
	}
	Error err = OK;
	Ref<FileAccess> f = FileAccess::open(p_path, FileAccess::WRITE, &err);
	if (f.is_null()) {
		r_error = vformat("Could not write %s.", p_path);
		return false;
	}
	f->store_string(p_text);
	f.unref();
	// A resource loaded from the file (a stylesheet an HtmlView uses) re-reads it and tells its users.
	Ref<Resource> res = ResourceCache::get_ref(p_path);
	if (res.is_valid()) {
		res->reload_from_file();
	}
	if (EditorFileSystem::get_singleton()) {
		EditorFileSystem::get_singleton()->update_file(p_path);
	}
	if (seb && ScriptEditor::get_singleton()) {
		ScriptEditor::get_singleton()->reload_scripts(); // Open and saved: the tab shows what was written.
	}
	return true;
}
