/**************************************************************************/
/*  engine_update_dialog.h                                                */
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

#include "scene/gui/dialogs.h"

class HTTPRequest;
class Label;
class ProgressBar;
class TemplateDownloader;

// WebGPU fork: installs a newer fork release in place, the editor together with the release's copies of
// the export templates installed for this editor (webgpu_notes/TASKS.md §2.68). An editor updated without
// its templates bakes shaders that the old templates' baked table never matches, so the two are one
// update: everything is downloaded first, nothing is replaced until all of it has arrived, and the
// replacement itself is undone if any step of it fails. Opened from EngineUpdateLabel in the Project
// Manager, which then restarts into the new editor.
class EngineUpdateDialog : public ConfirmationDialog {
	GDCLASS(EngineUpdateDialog, ConfirmationDialog);

public:
	// One file or directory to put in place: `staged` (already beside `dest`, on the same file system) is
	// renamed onto `dest`, whose old copy is kept as `backup` until the whole update has gone through.
	struct Swap {
		String dest;
		String staged;
		String backup;
		bool had_original = false;
		bool done = false;
	};

	// The release asset name suffix of this editor's build ("linux", "linux-double", "windows", "macos"),
	// or "" when releases ship no editor for it (another architecture, a double-precision Windows build).
	static String get_editor_platform();
	// The release's editor zip for p_platform: { name, url, size }, or an empty dictionary.
	static Dictionary get_editor_asset(const Dictionary &p_release, const String &p_platform);
	// The template files installed in p_dir (no hidden files, no leftovers of an earlier update).
	static PackedStringArray get_installed_template_files(const String &p_dir);
	// Whether a flat editor zip entry (Linux, Windows) is the editor executable itself.
	static bool is_editor_binary_entry(const String &p_entry, bool p_windows);

	// Unpacks a flat editor zip (Linux, Windows) next to the running editor: the editor binary as
	// p_executable_path, everything else into its directory, each as `<dest>.update-new`, keeping the
	// zip's Unix permissions. Appends one Swap per file. On failure removes what it unpacked.
	static Error stage_flat_editor_zip(const String &p_zip_path, const String &p_executable_path, Vector<Swap> &r_swaps, String &r_error);
	// Copies p_files from p_from_dir into p_to_dir as `<file>.update-new`, appending a Swap for each.
	static Error stage_templates(const String &p_from_dir, const PackedStringArray &p_files, const String &p_to_dir, Vector<Swap> &r_swaps, String &r_error);
	// Renames every staged file onto its destination. If any rename fails, undoes the ones before it and
	// returns the error: either all are replaced or none is.
	static Error apply_swaps(Vector<Swap> &r_swaps, String &r_error);
	// Undoes applied swaps and removes staged copies that were not applied.
	static void undo_swaps(Vector<Swap> &r_swaps);
	// Removes the backups of a finished update; what cannot be removed now (a running Windows executable,
	// a macOS bundle still in use) is recorded and removed by remove_update_leftovers() at the next start.
	static void finish_swaps(const Vector<Swap> &p_swaps);
	static void remove_update_leftovers();

private:
	enum class State {
		CONFIRM,
		DOWNLOADING,
		INSTALLING,
		FAILED,
	};

	State state = State::CONFIRM;

	Dictionary release;
	String release_name;
	String release_url;
	String release_commit;
	String editor_url;
	int64_t editor_size = 0;
	String templates_url;
	String templates_source_dir;
	String templates_target_dir;
	PackedStringArray template_files;

	String staging_dir;
	bool editor_downloaded = false;
	int template_index = 0;
	PackedStringArray downloaded_templates;
	PackedStringArray skipped_templates;

	Label *message = nullptr;
	Label *editor_label = nullptr;
	ProgressBar *editor_progress = nullptr;
	Label *templates_label = nullptr;
	ProgressBar *templates_progress = nullptr;
	Button *release_page_button = nullptr;

	HTTPRequest *editor_request = nullptr;
	TemplateDownloader *template_downloader = nullptr;

	void _start();
	void _cancel_downloads();
	void _fail(const String &p_reason);
	void _editor_request_completed(int p_result, int p_response_code, const PackedStringArray &p_headers, const PackedByteArray &p_body);
	void _download_next_template();
	void _template_completed(const String &p_file);
	void _template_failed(const String &p_file, const String &p_reason);
	void _check_finished();
	void _install();
	void _update_progress();
	void _open_release_page();
	void _canceled();

protected:
	void _notification(int p_what);

public:
	// Whether p_release can be installed in place by this editor (it has an editor zip for this platform).
	static bool can_install(const Dictionary &p_release);
	void popup_for_release(const Dictionary &p_release);

	EngineUpdateDialog();
};
