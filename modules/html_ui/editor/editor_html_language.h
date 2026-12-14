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
#include "scene/main/scene_tree.h"

class EditorFileSystemDirectory;

// The editor's one HTML/CSS language service: the project index (language/project_index.h) kept current from EditorFileSystem.
// Every .html, .htm, .css, .gd and .gdb file the file system dock knows is read and analysed on a worker thread, once per
// modification time; a change to one file analyses that file and patches the index, so a big project never stalls the editor.
// The finished snapshot is what features read (completion, hover, problems, usages, outline): get_snapshot() is safe from any
// thread and never changes under a reader.
//
// An unsaved script editor buffer is not read by the scan: the code editor (html_code_editor) pushes the text it has analysed with
// update_buffer_document() whenever it differs from the file's, so other files, the colour pickers and the Styles pane see its
// classes and variables before it is saved; the service puts it back after each scan. A feature that has live text of its own
// analyses it with analyse_buffer() (a LangDocument for that one text, nothing indexed) or pushes it with update_buffer().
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
	// update_buffer_document(): the unsaved text a scan must not replace with the file's. Each editor of a file has its own entry
	// (p_owner), the one that changed last is last; the index holds that one, and when an editor lets go the one before it takes over.
	struct OpenBuffer {
		uint64_t owner = 0;
		Ref<HtmlUI::LangDocument> document;
	};
	HashMap<String, Vector<OpenBuffer>> open_buffers;
	HashSet<String> pending_buffers; // ... paths handed over but not yet in the index: typing coalesces to one patch.
	bool flush_scheduled = false;
	double buffer_delay = 0.2; // Seconds a pushed buffer waits for the next keystroke; 0 puts it in the index at once.

	static void _scan_thread(void *p_self);
	void _run_scan();
	void _scan_done();
	void _start_scan(bool p_wait);
	void _set_job_files(const Vector<String> &p_paths);
	void _forget_dirty();
	void _restore_buffers();
	void _put_buffer(const Ref<HtmlUI::LangDocument> &p_document);
	void _collect_files(EditorFileSystemDirectory *p_dir, Vector<FileEntry> &r_files) const;
	void _filesystem_changed();
	void _resources_reimported(const PackedStringArray &p_resources);
	void _connect_filesystem();
	// External edits: a file changed by another program is not seen by EditorFileSystem until the editor window takes focus again, so
	// the files the index holds are looked at on a timer too (a stat of each, never a read).
	Ref<SceneTreeTimer> poll_timer;
	double poll_interval = 2.0;
	void _arm_poll();
	void _poll_timeout();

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
	// The same on the worker thread; `index_changed` arrives when the index has the result.
	void scan_files_async(const Vector<String> &p_paths);
	// Looks at the modification time of every indexed file and scans again when one changed or is gone: what the timer does every
	// poll_interval seconds. False when nothing changed, or a scan is running (it is looked at again at the next poll).
	bool poll_external_edits();
	void set_poll_interval(double p_seconds); // 0 stops the timer
	bool is_scanning() const { return scan_running; }
	bool has_scanned() const { return scanned_once; }

	// The index: read p_index->get_snapshot() on any thread.
	Ref<HtmlUI::ProjectIndex> get_index() const { return index; }
	Ref<HtmlUI::ProjectIndexSnapshot> get_snapshot() const { return index->get_snapshot(); }

	// The live text of a file the editor has open and unsaved. update_buffer() puts it into the index (so other files see its
	// classes at once); the saved file replaces it at the next scan. analyse_buffer() does not touch the index.
	void update_buffer(const String &p_path, const String &p_text, uint64_t p_version = 0);
	static Ref<HtmlUI::LangDocument> analyse_buffer(const String &p_path, const String &p_text, uint64_t p_version = 0);
	// A code editor's own analysis of its text (it has made the LangDocument already, so nothing is analysed twice). With p_unsaved the
	// text differs from the file's: the document goes into the index (other files and the colour pickers see its classes and
	// variables at once) and stays there across scans until the editor closes, forget_buffer(), or says it is saved. Does nothing when
	// the index holds that very text.
	// p_owner tells two editors on one file apart (an editor passes its instance id; 0 is anybody): each holds its own buffer, the
	// one that changed last is the index's, and one letting go does not take the other's text away.
	void update_buffer_document(const Ref<HtmlUI::LangDocument> &p_document, bool p_unsaved, uint64_t p_owner = 0);
	// Patching the index costs milliseconds (every variable of the project is resolved again), so a buffer pushed while the user types
	// waits for a pause of p_seconds; 0 patches at once (tests).
	void set_buffer_delay(double p_seconds) { buffer_delay = p_seconds; }
	// Puts the buffers that are waiting into the index now.
	void flush_buffers();
	void forget_buffer(const String &p_path, uint64_t p_owner = 0);

	EditorHtmlLanguage();
	~EditorHtmlLanguage();
};
