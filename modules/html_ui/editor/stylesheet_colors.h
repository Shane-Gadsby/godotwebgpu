/**************************************************************************/
/*  stylesheet_colors.h                                                   */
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

#include "../style/stylesheet_variables.h"

#include "core/object/worker_thread_pool.h"
#include "core/os/mutex.h"
#include "core/templates/hash_map.h"
#include "scene/gui/named_color_source.h"

class EditorFileSystemDirectory;

// The colour variables of the project's style sheets, as the "Stylesheet variables" section of every ColorPicker in the editor
// (registered as a global NamedColorSource), and the project-wide variable index other editor features read (a Theme linked to a
// style sheet, the Styles pane's colour swatches).
//
// The files are the .css and .html files EditorFileSystem knows. Each is read and parsed on a worker thread, once per
// modification time; the index is built there too and handed to the main thread whole, so a big project never stalls the editor.
// A scan is asked for by EditorFileSystem's filesystem_changed and resources_reimported signals, and by refresh(); requests that
// arrive during a scan make one more scan after it, not one each. An unsaved script editor buffer is not read: a variable shows up
// when its file is saved.
class EditorStylesheetColors : public NamedColorSource {
	GDCLASS(EditorStylesheetColors, NamedColorSource);

	static inline EditorStylesheetColors *singleton = nullptr;

	struct Cached {
		uint64_t modified_time = 0;
		HtmlUI::StylesheetFileScan scan;
	};
	struct FileEntry {
		String path;
		uint64_t modified_time = 0;
	};

	// Main thread.
	HtmlUI::StylesheetVariableIndex index;
	TypedArray<Dictionary> groups;
	bool filesystem_connected = false;
	bool scan_running = false;
	bool scan_again = false;
	bool scanned_once = false;

	// The scan: owned by the worker thread while scan_running, by the main thread otherwise.
	HashMap<String, Cached> cache;
	Vector<FileEntry> job_files;
	HtmlUI::StylesheetVariableIndex job_index;
	WorkerThreadPool::TaskID task_id = WorkerThreadPool::INVALID_TASK_ID;
	Mutex handoff;

	static void _scan_thread(void *p_self);
	void _run_scan();
	void _scan_done();
	void _start_scan(bool p_wait);
	void _set_job_files(const Vector<String> &p_paths);
	void _collect_files(EditorFileSystemDirectory *p_dir, Vector<FileEntry> &r_files) const;
	void _filesystem_changed();
	void _resources_reimported(const PackedStringArray &p_resources);
	void _rebuild_groups();
	void _connect_filesystem();

protected:
	static void _bind_methods();

public:
	static EditorStylesheetColors *get_singleton() { return singleton; }
	// Registers the source with every ColorPicker and starts the first scan. Safe to call twice.
	static void create();
	static void destroy();

	// Asks for a scan of the project's files; the answer arrives with `changed`.
	void refresh();
	// Scans the given files now, on the calling thread, and publishes the result: for tests and tools that know the files.
	void scan_files_now(const Vector<String> &p_paths);
	// The same on the worker thread; the result arrives with `changed`.
	void scan_files_async(const Vector<String> &p_paths);
	// True while a scan is running.
	bool is_scanning() const { return scan_running; }

	// The variables as of the last scan, var() chains resolved: what other editor features read.
	const HtmlUI::StylesheetVariableIndex &get_index() const { return index; }
	// A CSS value written in a file (`#fff`, `var(--brand)`, `color-mix(in srgb, var(--a), red)`) as a colour, with the project's
	// variables substituted. Works without a singleton (then without variables).
	static bool value_to_color(const String &p_value, const String &p_file, Color &r_color);
	// The text a picker writes where the value was a colour: `var(--name)` for a named pick, else a hex colour.
	static String color_to_text(const Color &p_color);

	virtual String get_title() const override;
	virtual TypedArray<Dictionary> get_groups() const override;
	virtual void perform_action(const Dictionary &p_entry, const String &p_action) override;

	EditorStylesheetColors();
	~EditorStylesheetColors();
};
