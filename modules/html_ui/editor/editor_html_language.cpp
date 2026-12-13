/**************************************************************************/
/*  editor_html_language.cpp                                              */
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

#include "editor_html_language.h"

#include "editor_html_ide_files.h"

#include "core/config/project_settings.h"
#include "core/io/file_access.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "editor/file_system/editor_file_system.h"
#include "scene/main/scene_tree.h"

using namespace HtmlUI;

EditorHtmlLanguage::EditorHtmlLanguage() {
	index.instantiate();
}

EditorHtmlLanguage::~EditorHtmlLanguage() {
	if (poll_timer.is_valid() && poll_timer->is_connected("timeout", callable_mp(this, &EditorHtmlLanguage::_poll_timeout))) {
		poll_timer->disconnect("timeout", callable_mp(this, &EditorHtmlLanguage::_poll_timeout));
	}
	if (task_id != WorkerThreadPool::INVALID_TASK_ID) {
		WorkerThreadPool::get_singleton()->wait_for_task_completion(task_id);
	}
	if (singleton == this) {
		singleton = nullptr;
	}
}

void EditorHtmlLanguage::_bind_methods() {
	ADD_SIGNAL(MethodInfo("index_changed"));
}

void EditorHtmlLanguage::create() {
	if (singleton) {
		return;
	}
	singleton = memnew(EditorHtmlLanguage);
	singleton->_connect_filesystem();
	singleton->refresh();
	singleton->_arm_poll();
	EditorHtmlIdeFiles::create(); // The Web-Types and VS Code files, written from this index.
}

void EditorHtmlLanguage::destroy() {
	EditorHtmlIdeFiles::destroy();
	if (singleton) {
		memdelete(singleton);
		singleton = nullptr;
	}
}

void EditorHtmlLanguage::_connect_filesystem() {
	EditorFileSystem *fs = EditorFileSystem::get_singleton();
	if (filesystem_connected || !fs) {
		return;
	}
	filesystem_connected = true;
	fs->connect("filesystem_changed", callable_mp(this, &EditorHtmlLanguage::_filesystem_changed));
	fs->connect("resources_reimported", callable_mp(this, &EditorHtmlLanguage::_resources_reimported));
}

void EditorHtmlLanguage::_filesystem_changed() {
	refresh();
}

void EditorHtmlLanguage::_arm_poll() {
	SceneTree *tree = SceneTree::get_singleton();
	if (!tree || poll_interval <= 0.0 || poll_timer.is_valid()) {
		return;
	}
	poll_timer = tree->create_timer(poll_interval, true, false, true);
	poll_timer->connect("timeout", callable_mp(this, &EditorHtmlLanguage::_poll_timeout), CONNECT_ONE_SHOT);
}

void EditorHtmlLanguage::_poll_timeout() {
	poll_timer.unref();
	poll_external_edits();
	_arm_poll();
}

void EditorHtmlLanguage::set_poll_interval(double p_seconds) {
	poll_interval = p_seconds;
	if (poll_interval <= 0.0 && poll_timer.is_valid()) {
		poll_timer->disconnect("timeout", callable_mp(this, &EditorHtmlLanguage::_poll_timeout));
		poll_timer.unref();
	}
	_arm_poll();
}

bool EditorHtmlLanguage::poll_external_edits() {
	if (scan_running || indexed.is_empty()) {
		return false;
	}
	Vector<String> paths;
	bool changed = false;
	for (const KeyValue<String, uint64_t> &kv : indexed) {
		if (!FileAccess::exists(kv.key)) {
			changed = true; // left out of the job: the scan drops it from the index
			continue;
		}
		paths.push_back(kv.key);
		changed = changed || FileAccess::get_modified_time(kv.key) != kv.value;
	}
	if (!changed) {
		return false;
	}
	_set_job_files(paths);
	_start_scan(false);
	return true;
}

void EditorHtmlLanguage::_resources_reimported(const PackedStringArray &p_resources) {
	for (const String &path : p_resources) {
		if (ProjectIndex::is_indexed_path(path)) {
			refresh();
			return;
		}
	}
}

void EditorHtmlLanguage::_collect_files(EditorFileSystemDirectory *p_dir, Vector<FileEntry> &r_files) const {
	for (int i = 0; i < p_dir->get_file_count(); i++) {
		const String path = p_dir->get_file_path(i);
		if (ProjectIndex::is_indexed_path(path)) {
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

void EditorHtmlLanguage::refresh() {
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

void EditorHtmlLanguage::_set_job_files(const Vector<String> &p_paths) {
	job_files.clear();
	for (const String &path : p_paths) {
		FileEntry entry;
		entry.path = path;
		entry.modified_time = FileAccess::get_modified_time(path);
		job_files.push_back(entry);
	}
}

void EditorHtmlLanguage::_forget_dirty() {
	// What update_buffer() put into the index is read from disk again by the scan that starts now.
	for (const String &path : dirty_paths) {
		indexed.erase(path);
	}
	dirty_paths.clear();
}

void EditorHtmlLanguage::scan_files_now(const Vector<String> &p_paths) {
	ERR_FAIL_COND_MSG(scan_running, "A scan is running.");
	_set_job_files(p_paths);
	_forget_dirty();
	scan_running = true;
	_run_scan();
	_scan_done();
}

void EditorHtmlLanguage::scan_files_async(const Vector<String> &p_paths) {
	ERR_FAIL_COND_MSG(scan_running, "A scan is running.");
	_set_job_files(p_paths);
	_start_scan(false);
}

void EditorHtmlLanguage::_start_scan(bool p_wait) {
	_forget_dirty();
	scan_running = true;
	if (p_wait) {
		_run_scan();
		_scan_done();
		return;
	}
	task_id = WorkerThreadPool::get_singleton()->add_native_task(&EditorHtmlLanguage::_scan_thread, this, false, "Index HTML and CSS files");
}

void EditorHtmlLanguage::_scan_thread(void *p_self) {
	EditorHtmlLanguage *self = static_cast<EditorHtmlLanguage *>(p_self);
	self->_run_scan();
	callable_mp(self, &EditorHtmlLanguage::_scan_done).call_deferred();
}

// On the worker (or the caller's thread, for scan_files_now): reads what changed, analyses it, gives the index one batch.
void EditorHtmlLanguage::_run_scan() {
	ProjectIndexConfig config;
	if (ProjectSettings::get_singleton() && ProjectSettings::get_singleton()->has_setting("html_ui/components/folder")) {
		config.components_folder = ProjectSettings::get_singleton()->get_setting("html_ui/components/folder");
	}
	index->set_config(config);

	HashMap<String, uint64_t> now;
	Vector<Ref<LangDocument>> changed;
	for (const FileEntry &file : job_files) {
		now[file.path] = file.modified_time;
		HashMap<String, uint64_t>::Iterator it = indexed.find(file.path);
		if (it && it->value == file.modified_time) {
			continue;
		}
		// A scene is read for the HTML and CSS it holds; a huge one (baked data) is not worth reading.
		if (LangDocument::file_kind_for_path(file.path) == FILE_SCENE) {
			Ref<FileAccess> probe = FileAccess::open(file.path, FileAccess::READ);
			if (probe.is_valid() && probe->get_length() > 8 * 1024 * 1024) {
				changed.push_back(LangDocument::analyse(file.path, String(), file.modified_time));
				continue;
			}
		}
		Error err = OK;
		const String text = FileAccess::get_file_as_string(file.path, &err);
		if (err != OK) {
			now.erase(file.path);
			continue;
		}
		changed.push_back(LangDocument::analyse(file.path, text, file.modified_time));
	}
	Vector<String> gone;
	for (const KeyValue<String, uint64_t> &kv : indexed) {
		if (!now.has(kv.key)) {
			gone.push_back(kv.key);
		}
	}
	if (!changed.is_empty()) {
		index->update_documents(changed);
	}
	if (!gone.is_empty()) {
		index->remove_files(gone);
	}
	MutexLock lock(handoff);
	job_indexed = now;
}

void EditorHtmlLanguage::_scan_done() {
	if (task_id != WorkerThreadPool::INVALID_TASK_ID) {
		WorkerThreadPool::get_singleton()->wait_for_task_completion(task_id);
		task_id = WorkerThreadPool::INVALID_TASK_ID;
	}
	{
		MutexLock lock(handoff);
		indexed = job_indexed;
		job_indexed.clear();
	}
	scan_running = false;
	scanned_once = true;
	_restore_buffers();
	emit_signal("index_changed");
	if (scan_again) {
		scan_again = false;
		refresh();
	}
}

void EditorHtmlLanguage::update_buffer(const String &p_path, const String &p_text, uint64_t p_version) {
	index->update_file(p_path, p_text, p_version);
	// The saved file is read again at the next scan, whatever its modification time says.
	dirty_paths.insert(p_path);
	emit_signal("index_changed");
}

void EditorHtmlLanguage::_restore_buffers() {
	// The scan read the files from disk; an unsaved buffer is newer than its file.
	Vector<Ref<LangDocument>> stale;
	const Ref<ProjectIndexSnapshot> snapshot = index->get_snapshot();
	for (const KeyValue<String, Vector<OpenBuffer>> &kv : open_buffers) {
		if (kv.value.is_empty()) {
			continue;
		}
		const Ref<LangDocument> &latest = kv.value[kv.value.size() - 1].document;
		const Ref<LangDocument> held = snapshot->get_document(kv.key);
		if (held.is_null() || held->get_text() != latest->get_text()) {
			stale.push_back(latest);
		}
	}
	if (!stale.is_empty()) {
		index->update_documents(stale);
		for (const Ref<LangDocument> &doc : stale) {
			dirty_paths.insert(doc->get_path());
		}
	}
}

void EditorHtmlLanguage::_put_buffer(const Ref<LangDocument> &p_document) {
	const String path = p_document->get_path();
	const Ref<LangDocument> held = index->get_snapshot()->get_document(path);
	if (held.is_valid() && held->get_text() == p_document->get_text()) {
		return;
	}
	index->update_documents(Vector<Ref<LangDocument>>{ p_document });
	dirty_paths.insert(path);
	emit_signal("index_changed");
}

void EditorHtmlLanguage::flush_buffers() {
	flush_scheduled = false;
	Vector<String> paths;
	for (const String &path : pending_buffers) {
		paths.push_back(path);
	}
	pending_buffers.clear();
	for (const String &path : paths) {
		// Closed or saved while it waited: the file is the truth.
		HashMap<String, Vector<OpenBuffer>>::Iterator it = open_buffers.find(path);
		if (it && !it->value.is_empty()) {
			_put_buffer(it->value[it->value.size() - 1].document);
		}
	}
}

void EditorHtmlLanguage::update_buffer_document(const Ref<LangDocument> &p_document, bool p_unsaved, uint64_t p_owner) {
	ERR_FAIL_COND(p_document.is_null());
	const String path = p_document->get_path();
	if (path.is_empty() || !ProjectIndex::is_indexed_path(path)) {
		return;
	}
	Vector<OpenBuffer> &list = open_buffers[path];
	for (int i = 0; i < list.size(); i++) {
		if (list[i].owner == p_owner) {
			list.remove_at(i);
			break;
		}
	}
	if (!p_unsaved) {
		if (list.is_empty()) {
			open_buffers.erase(path);
			pending_buffers.erase(path);
		} else {
			// Another editor of the file still has text of its own: that is the index's.
			pending_buffers.insert(path);
			flush_buffers();
		}
		return;
	}
	list.push_back({ p_owner, p_document });
	SceneTree *tree = SceneTree::get_singleton();
	if (buffer_delay <= 0.0 || !tree) {
		_put_buffer(p_document);
		return;
	}
	pending_buffers.insert(path);
	if (!flush_scheduled) {
		flush_scheduled = true;
		tree->create_timer(buffer_delay)->connect("timeout", callable_mp(this, &EditorHtmlLanguage::flush_buffers), CONNECT_ONE_SHOT);
	}
}

void EditorHtmlLanguage::forget_buffer(const String &p_path, uint64_t p_owner) {
	HashMap<String, Vector<OpenBuffer>>::Iterator it = open_buffers.find(p_path);
	if (!it) {
		pending_buffers.erase(p_path);
		return;
	}
	bool removed = false;
	for (int i = 0; i < it->value.size(); i++) {
		if (it->value[i].owner == p_owner) {
			it->value.remove_at(i);
			removed = true;
			break;
		}
	}
	if (!removed) {
		return;
	}
	if (!it->value.is_empty()) {
		// Another editor of the file is still open with text of its own: the index follows it.
		pending_buffers.insert(p_path);
		flush_buffers();
		return;
	}
	open_buffers.erase(p_path);
	pending_buffers.erase(p_path);
	// The index holds text the user may have thrown away: the file's own text comes back with a scan (the path is dirty).
	dirty_paths.insert(p_path);
	refresh();
}

Ref<LangDocument> EditorHtmlLanguage::analyse_buffer(const String &p_path, const String &p_text, uint64_t p_version) {
	return LangDocument::analyse(p_path, p_text, p_version);
}
