/**************************************************************************/
/*  engine_update_dialog.cpp                                              */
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

#include "engine_update_dialog.h"

#include "core/config/engine.h"
#include "core/error/error_list.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/zip_io.h"
#include "core/object/callable_mp.h"
#include "core/os/os.h"
#include "core/version.h"
#include "editor/export/export_template_manager.h"
#include "editor/file_system/editor_paths.h"
#include "editor/project_manager/engine_update_label.h"
#include "editor/settings/editor_settings.h"
#include "editor/themes/editor_scale.h"
#include "scene/gui/box_container.h"
#include "scene/gui/button.h"
#include "scene/gui/label.h"
#include "scene/gui/progress_bar.h"
#include "scene/main/http_request.h"
#include "scene/main/scene_tree.h"
#include "scene/scene_string_names.h"

static const char *STAGED_SUFFIX = ".update-new";
static const char *BACKUP_SUFFIX = ".update-old";
static const char *LEFTOVERS_FILE = "engine_update_leftovers.txt";

static bool _path_exists(const String &p_path) {
	return FileAccess::exists(p_path) || DirAccess::dir_exists_absolute(p_path);
}

static Error _remove_path(const String &p_path) {
	if (DirAccess::dir_exists_absolute(p_path)) {
		Ref<DirAccess> da = DirAccess::open(p_path);
		if (da.is_null()) {
			return ERR_CANT_OPEN;
		}
		const Error err = da->erase_contents_recursive();
		if (err != OK) {
			return err;
		}
		return DirAccess::remove_absolute(p_path);
	}
	if (FileAccess::exists(p_path)) {
		return DirAccess::remove_absolute(p_path);
	}
	return OK;
}

String EngineUpdateDialog::get_editor_platform() {
	const String os_name = OS::get_singleton()->get_name();
	if (os_name == "macOS") {
		return "macos"; // Universal.
	}
	if (Engine::get_singleton()->get_architecture_name() != "x86_64") {
		return String();
	}
#ifdef REAL_T_IS_DOUBLE
	return os_name == "Linux" ? "linux-double" : String();
#else
	if (os_name == "Linux") {
		return "linux";
	}
	if (os_name == "Windows") {
		return "windows";
	}
	return String();
#endif
}

Dictionary EngineUpdateDialog::get_editor_asset(const Dictionary &p_release, const String &p_platform) {
	if (p_platform.is_empty()) {
		return Dictionary();
	}
	const Array assets = p_release.get("assets", Array());
	for (const Variant &asset_variant : assets) {
		const Dictionary asset = asset_variant;
		const String name = asset.get("name", "");
		// godot-webgpu-editor-<version>-<platform>.zip; "-linux.zip" never matches "-linux-double.zip".
		if (name.begins_with("godot-webgpu-editor-") && name.ends_with("-" + p_platform + ".zip")) {
			const String url = asset.get("browser_download_url", "");
			if (!url.begins_with("https://")) {
				continue;
			}
			Dictionary result;
			result["name"] = name;
			result["url"] = url;
			result["size"] = int64_t(asset.get("size", 0));
			return result;
		}
	}
	return Dictionary();
}

PackedStringArray EngineUpdateDialog::get_installed_template_files(const String &p_dir) {
	PackedStringArray result;
	if (!DirAccess::dir_exists_absolute(p_dir)) {
		return result;
	}
	for (const String &file : DirAccess::get_files_at(p_dir)) {
		if (file.begins_with(".") || file.ends_with(STAGED_SUFFIX) || file.ends_with(BACKUP_SUFFIX) || file.ends_with(".part") || file == "version.txt") {
			continue;
		}
		result.push_back(file);
	}
	result.sort();
	return result;
}

bool EngineUpdateDialog::is_editor_binary_entry(const String &p_entry, bool p_windows) {
	if (p_entry.contains_char('/') || !p_entry.begins_with("godot.") || !p_entry.contains(".editor.")) {
		return false;
	}
	if (p_windows) {
		return p_entry.ends_with(".exe") && !p_entry.ends_with(".console.exe");
	}
	return !p_entry.ends_with(".exe");
}

Error EngineUpdateDialog::stage_flat_editor_zip(const String &p_zip_path, const String &p_executable_path, Vector<Swap> &r_swaps, String &r_error) {
	const bool windows = p_executable_path.ends_with(".exe");
	const String executable_dir = p_executable_path.get_base_dir();
	const int first_swap = r_swaps.size();

	Ref<FileAccess> io_fa;
	zlib_filefunc_def io = zipio_create_io(&io_fa);
	unzFile uzf = unzOpen2(p_zip_path.utf8().get_data(), &io);
	if (!uzf) {
		r_error = vformat(TTR("Could not open the downloaded editor archive: %s."), p_zip_path);
		return ERR_FILE_CORRUPT;
	}

	Error err = OK;
	int editor_binaries = 0;
	for (int ret = unzGoToFirstFile(uzf); ret == UNZ_OK; ret = unzGoToNextFile(uzf)) {
		unz_file_info info;
		char name_buffer[16384];
		if (unzGetCurrentFileInfo(uzf, &info, name_buffer, sizeof(name_buffer), nullptr, 0, nullptr, 0) != UNZ_OK) {
			r_error = TTR("Could not read the downloaded editor archive.");
			err = ERR_FILE_CORRUPT;
			break;
		}
		const String entry = String::utf8(name_buffer);
		if (entry.ends_with("/")) {
			continue;
		}
		if (entry.begins_with("/") || entry.contains_char(':') || entry.contains_char('\\') || entry.split("/").has("..")) {
			r_error = vformat(TTR("The downloaded editor archive has an unsafe path: %s."), entry);
			err = ERR_FILE_CORRUPT;
			break;
		}

		const bool is_editor = is_editor_binary_entry(entry, windows);
		const String dest = is_editor ? p_executable_path : executable_dir.path_join(entry);
		const String staged = dest + STAGED_SUFFIX;
		editor_binaries += is_editor ? 1 : 0;

		DirAccess::make_dir_recursive_absolute(staged.get_base_dir());
		Ref<FileAccess> out = FileAccess::open(staged, FileAccess::WRITE);
		if (out.is_null()) {
			r_error = vformat(TTR("Could not write next to the editor (%s). Is its folder writable?"), staged);
			err = ERR_FILE_CANT_WRITE;
			break;
		}
		Swap swap;
		swap.dest = dest;
		swap.staged = staged;
		swap.backup = dest + BACKUP_SUFFIX;
		r_swaps.push_back(swap);

		if (unzOpenCurrentFile(uzf) != UNZ_OK) {
			r_error = vformat(TTR("Could not read %s from the downloaded editor archive."), entry);
			err = ERR_FILE_CORRUPT;
			break;
		}
		PackedByteArray chunk;
		chunk.resize(1 << 20);
		int read = 0;
		while ((read = unzReadCurrentFile(uzf, chunk.ptrw(), chunk.size())) > 0) {
			out->store_buffer(chunk.ptr(), read);
		}
		const int close_ret = unzCloseCurrentFile(uzf);
		out.unref();
		if (read < 0 || close_ret != UNZ_OK) {
			r_error = vformat(TTR("%s in the downloaded editor archive is damaged."), entry);
			err = ERR_FILE_CORRUPT;
			break;
		}

		if (!windows) {
			// Info-ZIP keeps the Unix mode in the upper half of the external attributes.
			uint32_t mode = (info.external_fa >> 16) & 0777;
			if (mode == 0) {
				mode = is_editor ? 0755 : 0644;
			}
			FileAccess::set_unix_permissions(staged, BitField<FileAccess::UnixPermissionFlags>(mode));
		}
	}
	unzClose(uzf);

	if (err == OK && editor_binaries != 1) {
		r_error = vformat(TTR("The downloaded editor archive holds %d editor executables, expected one."), editor_binaries);
		err = ERR_FILE_CORRUPT;
	}
	if (err != OK) {
		for (int i = first_swap; i < r_swaps.size(); i++) {
			_remove_path(r_swaps[i].staged);
		}
		r_swaps.resize(first_swap);
	}
	return err;
}

Error EngineUpdateDialog::stage_templates(const String &p_from_dir, const PackedStringArray &p_files, const String &p_to_dir, Vector<Swap> &r_swaps, String &r_error) {
	const int first_swap = r_swaps.size();
	Error err = DirAccess::make_dir_recursive_absolute(p_to_dir);
	if (err != OK) {
		r_error = vformat(TTR("Could not create the export templates folder %s."), p_to_dir);
		return err;
	}
	for (const String &file : p_files) {
		Swap swap;
		swap.dest = p_to_dir.path_join(file);
		swap.staged = swap.dest + STAGED_SUFFIX;
		swap.backup = swap.dest + BACKUP_SUFFIX;
		err = DirAccess::copy_absolute(p_from_dir.path_join(file), swap.staged);
		if (err != OK) {
			r_error = vformat(TTR("Could not copy the export template %s into %s."), file, p_to_dir);
			_remove_path(swap.staged);
			break;
		}
		r_swaps.push_back(swap);
	}
	if (err != OK) {
		for (int i = first_swap; i < r_swaps.size(); i++) {
			_remove_path(r_swaps[i].staged);
		}
		r_swaps.resize(first_swap);
	}
	return err;
}

Error EngineUpdateDialog::apply_swaps(Vector<Swap> &r_swaps, String &r_error) {
	for (Swap &swap : r_swaps) {
		swap.had_original = _path_exists(swap.dest);
		if (swap.had_original) {
			_remove_path(swap.backup); // A leftover of an earlier, interrupted update.
			if (DirAccess::rename_absolute(swap.dest, swap.backup) != OK) {
				swap.had_original = false;
				r_error = vformat(TTR("Could not move %s aside. Nothing was changed."), swap.dest);
				undo_swaps(r_swaps);
				return ERR_FILE_CANT_WRITE;
			}
		}
		if (DirAccess::rename_absolute(swap.staged, swap.dest) != OK) {
			if (swap.had_original) {
				DirAccess::rename_absolute(swap.backup, swap.dest);
				swap.had_original = false;
			}
			r_error = vformat(TTR("Could not replace %s. Nothing was changed."), swap.dest);
			undo_swaps(r_swaps);
			return ERR_FILE_CANT_WRITE;
		}
		swap.done = true;
	}
	return OK;
}

void EngineUpdateDialog::undo_swaps(Vector<Swap> &r_swaps) {
	for (int i = r_swaps.size() - 1; i >= 0; i--) {
		Swap &swap = r_swaps.write[i];
		if (swap.done) {
			_remove_path(swap.dest);
			if (swap.had_original && DirAccess::rename_absolute(swap.backup, swap.dest) != OK) {
				ERR_PRINT(vformat("Engine update: could not restore %s from %s.", swap.dest, swap.backup));
			}
			swap.done = false;
		} else {
			_remove_path(swap.staged);
		}
	}
}

void EngineUpdateDialog::finish_swaps(const Vector<Swap> &p_swaps) {
	PackedStringArray leftovers;
	for (const Swap &swap : p_swaps) {
		if (!swap.done || !swap.had_original) {
			continue;
		}
		// A directory is a macOS bundle the running editor may still read from: removed at the next start.
		if (DirAccess::dir_exists_absolute(swap.backup) || _remove_path(swap.backup) != OK) {
			leftovers.push_back(swap.backup);
		}
	}
	if (leftovers.is_empty()) {
		return;
	}
	const String list_path = EditorPaths::get_singleton()->get_data_dir().path_join(LEFTOVERS_FILE);
	Ref<FileAccess> f = FileAccess::open(list_path, FileAccess::READ_WRITE);
	if (f.is_null()) {
		f = FileAccess::open(list_path, FileAccess::WRITE);
	}
	ERR_FAIL_COND_MSG(f.is_null(), "Engine update: could not record the old editor files to remove at the next start.");
	f->seek_end();
	for (const String &path : leftovers) {
		f->store_line(path);
	}
}

void EngineUpdateDialog::remove_update_leftovers() {
	if (!EditorPaths::get_singleton()) {
		return;
	}
	const String list_path = EditorPaths::get_singleton()->get_data_dir().path_join(LEFTOVERS_FILE);
	if (!FileAccess::exists(list_path)) {
		return;
	}
	PackedStringArray remaining;
	for (const String &line : FileAccess::get_file_as_string(list_path).split("\n", false)) {
		const String path = line.strip_edges();
		// Only ever the backups an update made.
		if (!path.is_absolute_path() || !path.ends_with(BACKUP_SUFFIX)) {
			continue;
		}
		if (_remove_path(path) != OK && _path_exists(path)) {
			remaining.push_back(path);
		}
	}
	if (remaining.is_empty()) {
		DirAccess::remove_absolute(list_path);
		return;
	}
	Ref<FileAccess> f = FileAccess::open(list_path, FileAccess::WRITE);
	if (f.is_valid()) {
		f->store_string(String("\n").join(remaining) + "\n");
	}
}

bool EngineUpdateDialog::can_install(const Dictionary &p_release) {
	return !get_editor_asset(p_release, get_editor_platform()).is_empty();
}

void EngineUpdateDialog::popup_for_release(const Dictionary &p_release) {
	_cancel_downloads();
	release = p_release;
	release_name = EngineUpdateLabel::get_fork_release_display_name(p_release);
	release_url = p_release.get("html_url", "");
	release_commit = EngineUpdateLabel::get_fork_release_commit(p_release);

	const Dictionary editor_asset = get_editor_asset(p_release, get_editor_platform());
	editor_url = editor_asset.get("url", "");
	editor_size = editor_asset.get("size", 0);

	String version = EngineUpdateLabel::get_fork_release_engine_version(p_release);
	if (version.is_empty()) {
		version = GODOT_VERSION_FULL_CONFIG;
	}
	const String templates_dir = EditorPaths::get_singleton()->get_export_templates_dir();
	templates_source_dir = templates_dir.path_join(GODOT_VERSION_FULL_CONFIG);
	templates_target_dir = templates_dir.path_join(version);
	template_files = get_installed_template_files(templates_source_dir);
	const Array mirrors = ExportTemplateManager::get_fork_release_mirrors(p_release, version);
	templates_url = mirrors.is_empty() ? String() : String(Dictionary(mirrors[0]).get("url", ""));

	String text = vformat(TTR("Update to %s?"), release_name) + "\n\n";
	bool can_update = !editor_url.is_empty();
	if (!can_update) {
		text += TTR("This release has no editor for this platform. Open its page to update by hand.");
	} else if (template_files.is_empty()) {
		text += vformat(TTR("Downloads the editor (%s). No export templates are installed for this version, so there are none to update."), String::humanize_size(editor_size));
	} else if (templates_url.is_empty()) {
		can_update = false;
		text += TTR("This release has no export templates, and updating the editor without them would leave the installed ones from another build: their baked shaders would match nothing the new editor bakes. Open its page to update by hand.");
	} else {
		text += vformat(TTR("Downloads the editor (%s) and this release's copies of the %d export templates installed for this version:"), String::humanize_size(editor_size), template_files.size());
		text += "\n" + String(", ").join(template_files) + "\n\n";
		text += TTR("Nothing is replaced until all of them have arrived. Then the editor and its templates are replaced together, because a new editor exporting with old templates loads shaders slowly, and the Project Manager restarts.");
		if (templates_target_dir != templates_source_dir) {
			text += "\n\n" + vformat(TTR("The templates go into %s."), templates_target_dir);
		}
	}
	message->set_text(text);

	state = State::CONFIRM;
	get_ok_button()->set_text(TTR("Update and Restart"));
	get_ok_button()->set_disabled(!can_update);
	get_ok_button()->show();
	get_cancel_button()->set_disabled(false);
	release_page_button->set_visible(release_url.begins_with("https://github.com/"));
	editor_label->hide();
	editor_progress->hide();
	templates_label->hide();
	templates_progress->hide();
	popup_centered(Size2(560, 0) * EDSCALE);
}

void EngineUpdateDialog::_start() {
	if (state != State::CONFIRM || editor_url.is_empty()) {
		return;
	}
	staging_dir = EditorPaths::get_singleton()->get_temp_dir().path_join("engine_update_" + release_commit.left(12));
	_remove_path(staging_dir);
	const Error err = DirAccess::make_dir_recursive_absolute(staging_dir.path_join("templates"));
	if (err != OK) {
		_fail(vformat(TTR("Could not create the download folder %s."), staging_dir));
		return;
	}

	state = State::DOWNLOADING;
	editor_downloaded = false;
	template_index = 0;
	downloaded_templates.clear();
	skipped_templates.clear();

	message->set_text(vformat(TTR("Downloading %s. Nothing is replaced until everything has arrived."), release_name));
	get_ok_button()->hide();
	editor_label->show();
	editor_progress->show();
	editor_progress->set_value(0);
	templates_label->set_visible(!template_files.is_empty());
	templates_progress->set_visible(!template_files.is_empty());
	templates_progress->set_value(0);

	editor_request->set_download_file(staging_dir.path_join("editor.zip"));
	const Error request_err = editor_request->request(editor_url);
	if (request_err != OK) {
		_fail(vformat(TTR("Could not start the editor download: %s."), error_names[request_err]));
		return;
	}

	if (template_downloader) {
		template_downloader->queue_free();
	}
	template_downloader = memnew(TemplateDownloader(staging_dir.path_join("templates")));
	template_downloader->connect("download_completed", callable_mp(this, &EngineUpdateDialog::_template_completed));
	template_downloader->connect("download_failed", callable_mp(this, &EngineUpdateDialog::_template_failed));
	add_child(template_downloader);
	_download_next_template();
	set_process(true);
}

void EngineUpdateDialog::_download_next_template() {
	if (state != State::DOWNLOADING) {
		return;
	}
	if (template_index >= template_files.size()) {
		_check_finished();
		return;
	}
	const Error err = template_downloader->download_template(template_files[template_index], templates_url);
	if (err != OK) {
		_fail(vformat(TTR("Could not start downloading the export template %s: %s."), template_files[template_index], error_names[err]));
	}
}

void EngineUpdateDialog::_template_completed(const String &p_file) {
	if (state != State::DOWNLOADING) {
		return;
	}
	downloaded_templates.push_back(p_file);
	template_index++;
	callable_mp(this, &EngineUpdateDialog::_download_next_template).call_deferred();
}

void EngineUpdateDialog::_template_failed(const String &p_file, const String &p_reason) {
	if (state != State::DOWNLOADING) {
		return;
	}
	if (template_downloader->is_missing_from_archive()) {
		// Built locally (a platform the release does not ship): left as it is.
		skipped_templates.push_back(p_file);
		template_index++;
		callable_mp(this, &EngineUpdateDialog::_download_next_template).call_deferred();
		return;
	}
	_fail(vformat(TTR("Downloading the export template %s failed: %s"), p_file, p_reason));
}

void EngineUpdateDialog::_editor_request_completed(int p_result, int p_response_code, const PackedStringArray &p_headers, const PackedByteArray &p_body) {
	if (state != State::DOWNLOADING) {
		return;
	}
	if (p_result != HTTPRequest::RESULT_SUCCESS || p_response_code != HTTPClient::RESPONSE_OK) {
		_fail(vformat(TTR("Downloading the editor failed (result %d, HTTP %d)."), p_result, p_response_code));
		return;
	}
	const String zip_path = staging_dir.path_join("editor.zip");
	Ref<FileAccess> f = FileAccess::open(zip_path, FileAccess::READ);
	const int64_t downloaded_size = f.is_valid() ? int64_t(f->get_length()) : -1;
	if (editor_size > 0 && downloaded_size != editor_size) {
		_fail(vformat(TTR("The downloaded editor is %d bytes, the release lists %d."), downloaded_size, editor_size));
		return;
	}
	editor_downloaded = true;
	_check_finished();
}

void EngineUpdateDialog::_check_finished() {
	if (state == State::DOWNLOADING && editor_downloaded && template_index >= template_files.size()) {
		set_process(false);
		// Let the dialog draw "Installing" before the copies block the main thread.
		state = State::INSTALLING;
		get_cancel_button()->set_disabled(true);
		release_page_button->hide();
		message->set_text(vformat(TTR("Installing %s..."), release_name));
		_update_progress();
		callable_mp(this, &EngineUpdateDialog::_install).call_deferred();
	}
}

void EngineUpdateDialog::_install() {
	const String executable_path = OS::get_singleton()->get_executable_path();
	const String zip_path = staging_dir.path_join("editor.zip");
	Vector<Swap> swaps;
	String error;
	Error err = OK;

	if (OS::get_singleton()->get_name() == "macOS") {
		// .../Godot.app/Contents/MacOS/Godot. ditto keeps the bundle's permissions, symlinks and signature.
		const String bundle = executable_path.get_base_dir().get_base_dir().get_base_dir();
		if (!bundle.ends_with(".app")) {
			_fail(vformat(TTR("The editor is not inside an .app bundle (%s), so it cannot be replaced in place."), executable_path));
			return;
		}
		const String extract_dir = bundle.get_base_dir().path_join("." + bundle.get_file() + ".update-unpack");
		_remove_path(extract_dir);
		DirAccess::make_dir_recursive_absolute(extract_dir);
		String output;
		int exit_code = -1;
		List<String> args;
		args.push_back("-x");
		args.push_back("-k");
		args.push_back(zip_path);
		args.push_back(extract_dir);
		err = OS::get_singleton()->execute("/usr/bin/ditto", args, &output, &exit_code, true);
		String unpacked_app;
		for (const String &dir : DirAccess::get_directories_at(extract_dir)) {
			if (dir.ends_with(".app")) {
				unpacked_app = extract_dir.path_join(dir);
			}
		}
		Swap swap;
		swap.dest = bundle;
		swap.staged = bundle + STAGED_SUFFIX;
		swap.backup = bundle + BACKUP_SUFFIX;
		_remove_path(swap.staged);
		if (err != OK || exit_code != 0 || unpacked_app.is_empty() || DirAccess::rename_absolute(unpacked_app, swap.staged) != OK) {
			_remove_path(extract_dir);
			_fail(vformat(TTR("Could not unpack the downloaded editor next to %s: %s"), bundle, output.strip_edges()));
			return;
		}
		_remove_path(extract_dir);
		swaps.push_back(swap);
	} else {
		err = stage_flat_editor_zip(zip_path, executable_path, swaps, error);
		if (err != OK) {
			_fail(error);
			return;
		}
	}

	err = stage_templates(staging_dir.path_join("templates"), downloaded_templates, templates_target_dir, swaps, error);
	if (err == OK) {
		err = apply_swaps(swaps, error);
	} else {
		undo_swaps(swaps);
	}
	if (err != OK) {
		_fail(error);
		return;
	}
	finish_swaps(swaps);
	_remove_path(staging_dir);

	print_line(vformat("Updated to %s (%s): the editor and %d export templates.", release_name, release_commit, downloaded_templates.size()));
	if (!skipped_templates.is_empty()) {
		print_line(vformat("Not in the release, left as they were: %s.", String(", ").join(skipped_templates)));
	}

	// The path taken before the swap: on Linux the running executable's own path now names the old binary
	// (/proc/self/exe reads "<path>.update-old (deleted)"), so create_instance() would start that.
	const Error restart_err = OS::get_singleton()->create_process(executable_path, OS::get_singleton()->get_cmdline_args());
	if (restart_err != OK) {
		state = State::FAILED;
		message->set_text(vformat(TTR("Updated to %s, but the new editor could not be started. Start it again by hand."), release_name));
		get_cancel_button()->set_disabled(false);
		return;
	}
	get_tree()->quit();
}

void EngineUpdateDialog::_cancel_downloads() {
	set_process(false);
	if (editor_request) {
		editor_request->cancel_request();
	}
	if (template_downloader) {
		template_downloader->cancel_download();
	}
	if (!staging_dir.is_empty()) {
		_remove_path(staging_dir);
		staging_dir = String();
	}
}

void EngineUpdateDialog::_fail(const String &p_reason) {
	_cancel_downloads();
	state = State::FAILED;
	message->set_text(vformat(TTR("Updating to %s failed. Nothing was changed.\n\n%s"), release_name, p_reason));
	get_ok_button()->hide();
	get_cancel_button()->set_disabled(false);
	release_page_button->set_visible(release_url.begins_with("https://github.com/"));
	editor_label->hide();
	editor_progress->hide();
	templates_label->hide();
	templates_progress->hide();
	if (!is_visible()) {
		popup_centered(Size2(560, 0) * EDSCALE);
	}
}

void EngineUpdateDialog::_update_progress() {
	int64_t downloaded = editor_downloaded ? editor_size : editor_request->get_downloaded_bytes();
	int64_t total = MAX(editor_size, int64_t(editor_request->get_body_size()));
	editor_progress->set_value(total > 0 ? 100.0 * double(downloaded) / double(total) : 0.0);
	editor_label->set_text(vformat(TTR("Editor: %s of %s"), String::humanize_size(downloaded), String::humanize_size(total)));

	if (!template_files.is_empty()) {
		double done = template_index;
		if (template_index < template_files.size() && template_downloader && template_downloader->is_downloading()) {
			done += template_downloader->get_download_progress();
		}
		templates_progress->set_value(100.0 * done / template_files.size());
		if (template_index < template_files.size()) {
			templates_label->set_text(vformat(TTR("Export templates: %d of %d (%s)"), template_index + 1, template_files.size(), template_files[template_index]));
		} else {
			templates_label->set_text(vformat(TTR("Export templates: %d of %d"), template_files.size(), template_files.size()));
		}
	}
}

void EngineUpdateDialog::_open_release_page() {
	if (release_url.begins_with("https://github.com/")) {
		OS::get_singleton()->shell_open(release_url);
	}
}

void EngineUpdateDialog::_canceled() {
	if (state == State::DOWNLOADING) {
		_cancel_downloads();
	}
	state = State::CONFIRM;
}

void EngineUpdateDialog::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_POSTINITIALIZE: {
			// Not in the constructor: this class is not registered, so its own signals exist only from here on.
			connect("custom_action", callable_mp(this, &EngineUpdateDialog::_open_release_page).unbind(1));
			connect(SceneStringName(confirmed), callable_mp(this, &EngineUpdateDialog::_start));
			connect("canceled", callable_mp(this, &EngineUpdateDialog::_canceled));
		} break;
		case NOTIFICATION_PROCESS: {
			if (state == State::DOWNLOADING) {
				_update_progress();
			}
		} break;
		case NOTIFICATION_PREDELETE: {
			_cancel_downloads();
		} break;
	}
}

EngineUpdateDialog::EngineUpdateDialog() {
	// EngineUpdateLabel, the parent, does not translate its own text.
	set_auto_translate_mode(AUTO_TRANSLATE_MODE_ALWAYS);
	set_title(TTRC("Update Godot WebGPU"));
	set_hide_on_ok(false);
	set_close_on_escape(false);

	VBoxContainer *vbox = memnew(VBoxContainer);
	add_child(vbox);

	message = memnew(Label);
	message->set_autowrap_mode(TextServer::AUTOWRAP_WORD_SMART);
	message->set_custom_minimum_size(Size2(520, 0) * EDSCALE);
	vbox->add_child(message);

	editor_label = memnew(Label);
	vbox->add_child(editor_label);
	editor_progress = memnew(ProgressBar);
	vbox->add_child(editor_progress);
	templates_label = memnew(Label);
	vbox->add_child(templates_label);
	templates_progress = memnew(ProgressBar);
	vbox->add_child(templates_progress);

	release_page_button = add_button(TTRC("Release Page"), false, "release_page");

	editor_request = memnew(HTTPRequest);
	editor_request->set_use_threads(true);
	editor_request->set_https_proxy(EDITOR_GET("network/http_proxy/host"), EDITOR_GET("network/http_proxy/port"));
	editor_request->connect("request_completed", callable_mp(this, &EngineUpdateDialog::_editor_request_completed));
	add_child(editor_request);
}
