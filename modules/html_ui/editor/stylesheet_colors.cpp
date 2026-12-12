/**************************************************************************/
/*  stylesheet_colors.cpp                                                 */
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

#include "stylesheet_colors.h"

#include "../style/css_values.h"

#include "core/io/file_access.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "core/string/translation_server.h"
#include "editor/file_system/editor_file_system.h"
#include "editor/script/script_editor_plugin.h"
#include "scene/gui/color_picker.h"

using namespace HtmlUI;

EditorStylesheetColors::EditorStylesheetColors() {
}

EditorStylesheetColors::~EditorStylesheetColors() {
	if (task_id != WorkerThreadPool::INVALID_TASK_ID) {
		WorkerThreadPool::get_singleton()->wait_for_task_completion(task_id);
	}
	if (singleton == this) {
		singleton = nullptr;
	}
}

void EditorStylesheetColors::create() {
	if (singleton) {
		return;
	}
	Ref<EditorStylesheetColors> source;
	source.instantiate();
	singleton = source.ptr();
	// The global list keeps it alive (and ColorPicker::clear_global_named_color_sources() lets go of it at shutdown).
	ColorPicker::add_global_named_color_source(source);
	source->_connect_filesystem();
	source->refresh();
}

void EditorStylesheetColors::destroy() {
	if (!singleton) {
		return;
	}
	ColorPicker::remove_global_named_color_source(Ref<NamedColorSource>(singleton));
}

void EditorStylesheetColors::_bind_methods() {
}

void EditorStylesheetColors::_connect_filesystem() {
	EditorFileSystem *fs = EditorFileSystem::get_singleton();
	if (filesystem_connected || !fs) {
		return;
	}
	filesystem_connected = true;
	fs->connect("filesystem_changed", callable_mp(this, &EditorStylesheetColors::_filesystem_changed));
	fs->connect("resources_reimported", callable_mp(this, &EditorStylesheetColors::_resources_reimported));
}

void EditorStylesheetColors::_filesystem_changed() {
	refresh();
}

void EditorStylesheetColors::_resources_reimported(const PackedStringArray &p_resources) {
	for (const String &path : p_resources) {
		if (StylesheetVariables::is_stylesheet_path(path)) {
			refresh();
			return;
		}
	}
}

void EditorStylesheetColors::_collect_files(EditorFileSystemDirectory *p_dir, Vector<FileEntry> &r_files) const {
	for (int i = 0; i < p_dir->get_file_count(); i++) {
		const String path = p_dir->get_file_path(i);
		if (StylesheetVariables::is_stylesheet_path(path)) {
			FileEntry entry;
			entry.path = path;
			entry.modified_time = p_dir->get_file_modified_time(i);
			r_files.push_back(entry);
		}
	}
	for (int i = 0; i < p_dir->get_subdir_count(); i++) {
		_collect_files(p_dir->get_subdir(i), r_files);
	}
}

void EditorStylesheetColors::refresh() {
	_connect_filesystem();
	EditorFileSystem *fs = EditorFileSystem::get_singleton();
	if (!fs || !fs->get_filesystem()) {
		return;
	}
	if (scan_running) {
		scan_again = true;
		return;
	}
	job_files.clear();
	_collect_files(fs->get_filesystem(), job_files);
	_start_scan(false);
}

void EditorStylesheetColors::_set_job_files(const Vector<String> &p_paths) {
	job_files.clear();
	for (const String &path : p_paths) {
		FileEntry entry;
		entry.path = path;
		entry.modified_time = FileAccess::get_modified_time(path);
		job_files.push_back(entry);
	}
}

void EditorStylesheetColors::scan_files_now(const Vector<String> &p_paths) {
	ERR_FAIL_COND_MSG(scan_running, "A scan is running.");
	_set_job_files(p_paths);
	_start_scan(true);
}

void EditorStylesheetColors::scan_files_async(const Vector<String> &p_paths) {
	ERR_FAIL_COND_MSG(scan_running, "A scan is running.");
	_set_job_files(p_paths);
	_start_scan(false);
}

void EditorStylesheetColors::_start_scan(bool p_wait) {
	scan_running = true;
	if (p_wait) {
		_run_scan();
		_scan_done();
		return;
	}
	task_id = WorkerThreadPool::get_singleton()->add_native_task(&EditorStylesheetColors::_scan_thread, this, false, "Scan style sheet variables");
}

void EditorStylesheetColors::_scan_thread(void *p_self) {
	EditorStylesheetColors *self = static_cast<EditorStylesheetColors *>(p_self);
	self->_run_scan();
	callable_mp(self, &EditorStylesheetColors::_scan_done).call_deferred();
}

// On the worker (or the caller's thread, for scan_files_now): reads what changed, builds the index.
void EditorStylesheetColors::_run_scan() {
	HashSet<String> present;
	for (const FileEntry &file : job_files) {
		present.insert(file.path);
		HashMap<String, Cached>::Iterator it = cache.find(file.path);
		if (it && it->value.modified_time == file.modified_time) {
			continue;
		}
		Cached entry;
		entry.modified_time = file.modified_time;
		Error err = OK;
		const String text = FileAccess::get_file_as_string(file.path, &err);
		entry.scan.path = file.path;
		// No custom property can be declared without two hyphens, no font face without its at-keyword.
		if (err == OK && (text.contains("--") || text.contains("@font-face"))) {
			entry.scan = StylesheetVariables::scan_text(text, file.path);
		}
		cache[file.path] = entry;
	}
	Vector<String> gone;
	for (const KeyValue<String, Cached> &kv : cache) {
		if (!present.has(kv.key)) {
			gone.push_back(kv.key);
		}
	}
	for (const String &path : gone) {
		cache.erase(path);
	}

	StylesheetVariableIndex built;
	for (const KeyValue<String, Cached> &kv : cache) {
		if (!kv.value.scan.variables.is_empty() || !kv.value.scan.font_faces.is_empty()) {
			built.set_file(kv.value.scan);
		}
	}
	built.resolve();
	MutexLock lock(handoff);
	job_index = built;
}

void EditorStylesheetColors::_scan_done() {
	if (task_id != WorkerThreadPool::INVALID_TASK_ID) {
		WorkerThreadPool::get_singleton()->wait_for_task_completion(task_id);
		task_id = WorkerThreadPool::INVALID_TASK_ID;
	}
	{
		MutexLock lock(handoff);
		index = job_index;
		job_index.clear();
	}
	scan_running = false;
	scanned_once = true;
	_rebuild_groups();
	notify_changed();
	if (scan_again) {
		scan_again = false;
		refresh();
	}
}

String EditorStylesheetColors::get_title() const {
	return TTR("Stylesheet variables");
}

TypedArray<Dictionary> EditorStylesheetColors::get_groups() const {
	return groups;
}

void EditorStylesheetColors::_rebuild_groups() {
	groups.clear();
	for (const StylesheetFileScan &file : index.get_files()) {
		HashMap<String, int> name_count;
		for (const StylesheetVariable &v : file.variables) {
			if (v.is_color) {
				name_count[v.name]++;
			}
		}
		Array colors;
		for (const StylesheetVariable &v : file.variables) {
			if (!v.is_color) {
				continue;
			}
			Dictionary entry;
			entry["name"] = v.name;
			entry["color"] = v.color;
			// The same name declared in several rules of a file (:root and .dark): the selector tells them apart.
			entry["label"] = name_count[v.name] > 1 && !v.selector.is_empty() ? vformat("%s  (%s)", v.name, v.selector) : v.name;
			String hex = StylesheetVariables::color_to_css(v.color);
			String value = v.value_text;
			if (value.to_lower() != hex) {
				value += "\n= " + hex;
			}
			String tooltip = vformat("%s\n%s\n%s:%d", v.name, value, file.path, v.line);
			if (!v.selector.is_empty()) {
				tooltip += "\n" + v.selector;
			}
			entry["tooltip"] = tooltip;
			PackedStringArray actions;
			actions.push_back(TTR("Open File at Rule"));
			entry["actions"] = actions;
			Dictionary meta;
			meta["file"] = file.path;
			meta["line"] = v.line;
			meta["column"] = v.column;
			meta["selector"] = v.selector;
			meta["value"] = v.value_text;
			entry["metadata"] = meta;
			colors.push_back(entry);
		}
		if (colors.is_empty()) {
			continue;
		}
		Dictionary group;
		group["title"] = file.path.begins_with("res://") ? file.path.trim_prefix("res://") : file.path;
		group["tooltip"] = file.path;
		group["colors"] = colors;
		groups.push_back(group);
	}
}

void EditorStylesheetColors::perform_action(const Dictionary &p_entry, const String &p_action) {
	const Dictionary meta = p_entry.get("metadata", Dictionary());
	const String file = meta.get("file", String());
	if (file.is_empty() || !ScriptEditor::get_singleton()) {
		return;
	}
	Ref<Resource> res = ScriptEditor::get_singleton()->open_file(file);
	if (res.is_valid()) {
		ScriptEditor::get_singleton()->edit(res, int(meta.get("line", 1)) - 1, int(meta.get("column", 1)) - 1, true);
	}
}

bool EditorStylesheetColors::value_to_color(const String &p_value, const String &p_file, Color &r_color) {
	CssTokenList tokens;
	css_tokenize(p_value, tokens);
	while (!tokens.is_empty() && (tokens[tokens.size() - 1].type == CSS_TOKEN_EOF || tokens[tokens.size() - 1].type == CSS_TOKEN_WHITESPACE)) {
		tokens.resize(tokens.size() - 1);
	}
	if (singleton && css_has_var(tokens)) {
		CssTokenList substituted;
		if (!singleton->index.substitute(tokens, p_file, substituted)) {
			return false;
		}
		tokens = substituted;
	}
	return StylesheetVariables::parse_color(tokens, r_color);
}

String EditorStylesheetColors::color_to_text(const Color &p_color) {
	return StylesheetVariables::color_to_css(p_color);
}
