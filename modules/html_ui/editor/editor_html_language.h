/**************************************************************************/
/*  editor_html_language.h                                                */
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

#include "../language/project_index.h"

#include "core/object/object.h"
#include "core/object/worker_thread_pool.h"
#include "core/os/mutex.h"
#include "core/templates/hash_map.h"
#include "core/templates/hash_set.h"

class EditorFileSystemDirectory;

// The editor's one HTML/CSS language service: the project index (language/project_index.h) kept current from EditorFileSystem.
// Every .html, .htm, .css, .gd and .gdb file the file system dock knows is read and analysed on a worker thread, once per
// modification time; a change to one file analyses that file and patches the index, so a big project never stalls the editor.
// The finished snapshot is what features read (completion, hover, problems, usages, outline): get_snapshot() is safe from any
// thread and never changes under a reader.
//
// An unsaved script editor buffer is not read by the scan: a feature that has the live text analyses it itself with
// analyse_buffer() (a LangDocument for that one text, nothing indexed) or pushes it into the index with update_buffer() so other
// files see its classes before it is saved.
class EditorHtmlLanguage : public Object {
	GDCLASS(EditorHtmlLanguage, Object);

	static inline EditorHtmlLanguage *singleton = nullptr;

	struct FileEntry {
		String path;
		uint64_t modified_time = 0;
	};

	Ref<HtmlUI::ProjectIndex> index;
	HashMap<String, uint64_t> indexed; // path -> modification time of the text the index holds (the worker's, then the main thread's).
	Vector<FileEntry> job_files;
	bool filesystem_connected = false;
	bool scan_running = false;
	bool scan_again = false;
	bool scanned_once = false;
	WorkerThreadPool::TaskID task_id = WorkerThreadPool::INVALID_TASK_ID;
	Mutex handoff;
	HashMap<String, uint64_t> job_indexed;
	HashSet<String> dirty_paths; // Pushed by update_buffer(): read again at the next scan.

	static void _scan_thread(void *p_self);
	void _run_scan();
	void _scan_done();
	void _start_scan(bool p_wait);
	void _set_job_files(const Vector<String> &p_paths);
	void _forget_dirty();
	void _collect_files(EditorFileSystemDirectory *p_dir, Vector<FileEntry> &r_files) const;
	void _filesystem_changed();
	void _resources_reimported(const PackedStringArray &p_resources);
	void _connect_filesystem();

protected:
	static void _bind_methods();

public:
	static EditorHtmlLanguage *get_singleton() { return singleton; }
	static void create();
	static void destroy();

	// Asks for a scan of the project's files; `index_changed` arrives when the index has the result.
	void refresh();
	// Scans exactly the given files now, on the calling thread (for tests and tools that know the files): the index then holds
	// those files and no others.
	void scan_files_now(const Vector<String> &p_paths);
	bool is_scanning() const { return scan_running; }
	bool has_scanned() const { return scanned_once; }

	// The index: read p_index->get_snapshot() on any thread.
	Ref<HtmlUI::ProjectIndex> get_index() const { return index; }
	Ref<HtmlUI::ProjectIndexSnapshot> get_snapshot() const { return index->get_snapshot(); }

	// The live text of a file the editor has open and unsaved. update_buffer() puts it into the index (so other files see its
	// classes at once); the saved file replaces it at the next scan. analyse_buffer() does not touch the index.
	void update_buffer(const String &p_path, const String &p_text, uint64_t p_version = 0);
	static Ref<HtmlUI::LangDocument> analyse_buffer(const String &p_path, const String &p_text, uint64_t p_version = 0);

	EditorHtmlLanguage();
	~EditorHtmlLanguage();
};
