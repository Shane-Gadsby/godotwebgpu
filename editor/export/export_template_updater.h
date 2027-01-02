/**************************************************************************/
/*  export_template_updater.h                                             */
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

#include "core/templates/safe_refcount.h"
#include "core/variant/callable.h"
#include "editor/project_manager/engine_update_dialog.h"
#include "scene/gui/dialogs.h"

class Button;
class HTTPRequest;
class Label;
class ProgressBar;
class TemplateDownloader;

// WebGPU fork: finds installed export templates that were built from another commit than this editor, and replaces
// them with the ones from this editor's own release. EngineUpdateDialog updates the editor and its templates together;
// this covers everybody else: an editor unpacked by hand over an older one, or a new version whose template folder is
// still empty. Opened at editor start, before an export whose baked shaders would not load, and, without a window, by
// --update-export-templates.
class ExportTemplateUpdater : public ConfirmationDialog {
	GDCLASS(ExportTemplateUpdater, ConfirmationDialog);

public:
	enum UpdateMode {
		UPDATE_DISABLED,
		UPDATE_ASK,
		UPDATE_AUTOMATIC,
	};

	// What a template file says about the build it came from.
	struct TemplateBuild {
		bool has_commit = false; // The commit that was searched for is in it.
		String toolchain_id; // Empty when there is none: not an engine binary, or one too deep inside an archive.
	};

	struct OutdatedTemplates {
		String directory; // Where the files were found.
		String version; // The version folder they were found in.
		PackedStringArray files;
	};

	// Reads a bare binary, or every large member of a zip or apk, in chunks. Stops early when r_abort is set.
	static TemplateBuild read_template_build(const String &p_path, const String &p_commit, const SafeFlag *p_abort = nullptr);
	// The templates of p_version in p_templates_dir that were not built from p_commit. When that folder has no templates
	// at all, the ones of the newest other folder of the same major version that holds this fork's templates.
	static OutdatedTemplates find_outdated(const String &p_templates_dir, const String &p_version, const String &p_commit, const String &p_cache_file, const SafeFlag *p_abort = nullptr);

private:
	enum class Purpose {
		EDITOR_START,
		EXPORT,
		COMMAND_LINE,
	};

	enum class State {
		IDLE,
		SCANNING,
		LOOKING_UP,
		CONFIRM,
		DOWNLOADING,
		FAILED,
	};

	State state = State::IDLE;
	Purpose purpose = Purpose::EDITOR_START;
	Callable continuation;

	int64_t scan_task = -1;
	SafeFlag scan_abort;
	String scan_commit;
	String scan_templates_dir;
	String scan_cache_file;
	OutdatedTemplates outdated;

	bool looking_in_list = false;
	bool accepted = false; // The user said yes before the release was looked up.
	String templates_url;
	String staging_dir;
	int template_index = 0;
	PackedStringArray downloaded;
	PackedStringArray skipped;

	Label *message = nullptr;
	Label *progress_label = nullptr;
	ProgressBar *progress = nullptr;
	Button *export_anyway = nullptr;
	HTTPRequest *release_request = nullptr;
	TemplateDownloader *downloader = nullptr;

	static void _scan_thread(void *p_userdata);
	void _begin(Purpose p_purpose, const Callable &p_continuation);
	void _scan_finished();
	void _look_up_release();
	void _release_request_completed(int p_result, int p_response_code, const PackedStringArray &p_headers, const PackedByteArray &p_body);
	void _confirm();
	void _start_download();
	void _download_next();
	void _template_completed(const String &p_file);
	void _template_failed(const String &p_file, const String &p_reason);
	void _install();
	void _cannot_update(const String &p_reason);
	void _finish(bool p_continue);
	void _stop();
	void _show();
	String _get_list_text() const;
	String _get_config_value(const String &p_key) const;
	void _set_config_value(const String &p_key, const String &p_value);

	void _confirmed();
	void _canceled();
	void _custom_action(const StringName &p_action);

protected:
	void _notification(int p_what);

public:
	// Silent unless something can be updated, and asks about the same templates only once.
	void check_at_editor_start();
	// Asks, then calls p_export, after the update or without it. Not called when the user cancels.
	void update_before_export(const Callable &p_export);
	// No window. Calls p_finished(success) when done; prints what it did.
	void update_for_command_line(const Callable &p_finished);
	bool is_busy() const { return state != State::IDLE; }

	ExportTemplateUpdater();
	~ExportTemplateUpdater();
};
