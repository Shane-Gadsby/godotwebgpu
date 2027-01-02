/**************************************************************************/
/*  export_template_updater.cpp                                           */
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

#include "export_template_updater.h"

#include "core/io/config_file.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/json.h"
#include "core/io/zip_io.h"
#include "core/object/callable_mp.h"
#include "core/object/worker_thread_pool.h"
#include "core/version.h"
#include "editor/export/editor_export_platform.h"
#include "editor/export/export_template_manager.h"
#include "editor/file_system/editor_paths.h"
#include "editor/gui/editor_toaster.h"
#include "editor/project_manager/engine_update_label.h"
#include "editor/settings/editor_settings.h"
#include "editor/themes/editor_scale.h"
#include "scene/gui/box_container.h"
#include "scene/gui/button.h"
#include "scene/gui/label.h"
#include "scene/gui/progress_bar.h"
#include "scene/main/http_request.h"
#include "servers/rendering/shader_toolchain.h"

// Smaller members are scripts, icons and plists.
static constexpr uint64_t MIN_ENGINE_BINARY_SIZE = 1024 * 1024;
static constexpr int SCAN_CHUNK_SIZE = 4 * 1024 * 1024;

// Looks for a commit and a shader toolchain id in a stream of chunks, including across a chunk border.
struct BuildScanner {
	CharString commit;
	ExportTemplateUpdater::TemplateBuild build;
	Vector<uint8_t> window;
	int kept = 0;

	static constexpr int OVERLAP = 128; // Longer than either.

	BuildScanner(const String &p_commit) {
		commit = p_commit.to_lower().ascii();
		window.resize(OVERLAP + SCAN_CHUNK_SIZE);
	}

	uint8_t *get_chunk() { return window.ptrw() + kept; }

	bool is_done() const { return build.has_commit && !build.toolchain_id.is_empty(); }

	void chunk_read(int p_size) {
		const int filled = kept + p_size;
		const uint8_t *bytes = window.ptr();
		if (!build.has_commit && commit.length() == 40) {
			for (int i = 0; i + 40 <= filled; i++) {
				if (bytes[i] == uint8_t(commit[0]) && memcmp(bytes + i, commit.get_data(), 40) == 0) {
					build.has_commit = true;
					break;
				}
			}
		}
		if (build.toolchain_id.is_empty()) {
			build.toolchain_id = EditorExportPlatform::find_shader_toolchain_id(window.slice(0, filled));
		}
		kept = MIN(filled, OVERLAP);
		memmove(window.ptrw(), window.ptr() + filled - kept, kept);
	}

	void end_of_binary() { kept = 0; }
};

ExportTemplateUpdater::TemplateBuild ExportTemplateUpdater::read_template_build(const String &p_path, const String &p_commit, const SafeFlag *p_abort) {
	BuildScanner scanner(p_commit);
	const String extension = p_path.get_extension().to_lower();

	if (extension != "zip" && extension != "apk" && extension != "aab") {
		Ref<FileAccess> f = FileAccess::open(p_path, FileAccess::READ);
		while (f.is_valid() && !scanner.is_done() && !(p_abort && p_abort->is_set())) {
			const uint64_t read = f->get_buffer(scanner.get_chunk(), SCAN_CHUNK_SIZE);
			if (read == 0) {
				break;
			}
			scanner.chunk_read(read);
		}
		return scanner.build;
	}

	Ref<FileAccess> io_fa;
	zlib_filefunc_def io = zipio_create_io(&io_fa);
	unzFile archive = unzOpen2(p_path.utf8().get_data(), &io);
	if (!archive) {
		return scanner.build;
	}
	for (int ret = unzGoToFirstFile(archive); ret == UNZ_OK && !scanner.is_done(); ret = unzGoToNextFile(archive)) {
		if (p_abort && p_abort->is_set()) {
			break;
		}
		unz_file_info info;
		if (unzGetCurrentFileInfo(archive, &info, nullptr, 0, nullptr, 0, nullptr, 0) != UNZ_OK || info.uncompressed_size < MIN_ENGINE_BINARY_SIZE || unzOpenCurrentFile(archive) != UNZ_OK) {
			continue;
		}
		int read = 0;
		while (!scanner.is_done() && !(p_abort && p_abort->is_set()) && (read = unzReadCurrentFile(archive, scanner.get_chunk(), SCAN_CHUNK_SIZE)) > 0) {
			scanner.chunk_read(read);
		}
		scanner.end_of_binary();
		unzCloseCurrentFile(archive);
	}
	unzClose(archive);
	return scanner.build;
}

// The answer for a file that has not changed since it was last read comes from p_cache, so that only the first editor
// start after an install reads the templates themselves (about 100 MB each).
static ExportTemplateUpdater::TemplateBuild _read_template_build_cached(const String &p_path, const String &p_commit, const Ref<ConfigFile> &p_cache, const SafeFlag *p_abort) {
	const String key = p_path.md5_text();
	const String stamp = vformat("%d %d %s", FileAccess::get_size(p_path), FileAccess::get_modified_time(p_path), p_commit);
	ExportTemplateUpdater::TemplateBuild build;
	const Array cached = p_cache->get_value("builds", key, Array());
	if (cached.size() == 3 && String(cached[0]) == stamp) {
		build.has_commit = cached[1];
		build.toolchain_id = cached[2];
		return build;
	}
	build = ExportTemplateUpdater::read_template_build(p_path, p_commit, p_abort);
	if (!(p_abort && p_abort->is_set())) {
		p_cache->set_value("builds", key, Array{ stamp, build.has_commit, build.toolchain_id });
	}
	return build;
}

ExportTemplateUpdater::OutdatedTemplates ExportTemplateUpdater::find_outdated(const String &p_templates_dir, const String &p_version, const String &p_commit, const String &p_cache_file, const SafeFlag *p_abort) {
	OutdatedTemplates result;
	Ref<ConfigFile> cache;
	cache.instantiate();
	cache->load(p_cache_file); // No file yet is fine.

	const String own_dir = p_templates_dir.path_join(p_version);
	const PackedStringArray own_files = EngineUpdateDialog::get_installed_template_files(own_dir);
	if (!own_files.is_empty()) {
		result.directory = own_dir;
		result.version = p_version;
		bool has_android_source = false;
		for (const String &file : own_files) {
			if (p_abort && p_abort->is_set()) {
				return OutdatedTemplates();
			}
			// The engine is two archives deep in this one, so it goes along with the others.
			if (file == "android_source.zip") {
				has_android_source = true;
				continue;
			}
			const TemplateBuild build = _read_template_build_cached(own_dir.path_join(file), p_commit, cache, p_abort);
			// Without an id it may not be an engine binary at all (a console wrapper, a library beside a template).
			if (!build.has_commit && !build.toolchain_id.is_empty()) {
				result.files.push_back(file);
			}
		}
		if (has_android_source && !result.files.is_empty()) {
			result.files.push_back("android_source.zip");
		}
	} else if (DirAccess::dir_exists_absolute(p_templates_dir)) {
		const String major = p_version.get_slicec('.', 0) + ".";
		uint64_t newest = 0;
		for (const String &version : DirAccess::get_directories_at(p_templates_dir)) {
			if (version == p_version || !version.begins_with(major)) {
				continue;
			}
			const String dir = p_templates_dir.path_join(version);
			const PackedStringArray files = EngineUpdateDialog::get_installed_template_files(dir);
			uint64_t modified = 0;
			bool from_fork = false;
			for (const String &file : files) {
				if (p_abort && p_abort->is_set()) {
					return OutdatedTemplates();
				}
				modified = MAX(modified, FileAccess::get_modified_time(dir.path_join(file)));
				// Stock Godot's templates have no toolchain id.
				from_fork = from_fork || !_read_template_build_cached(dir.path_join(file), p_commit, cache, p_abort).toolchain_id.is_empty();
			}
			if (from_fork && modified > newest) {
				newest = modified;
				result.directory = dir;
				result.version = version;
				result.files = files;
			}
		}
	}

	cache->save(p_cache_file);
	return result;
}

void ExportTemplateUpdater::_scan_thread(void *p_userdata) {
	ExportTemplateUpdater *self = static_cast<ExportTemplateUpdater *>(p_userdata);
	self->outdated = find_outdated(self->scan_templates_dir, GODOT_VERSION_FULL_CONFIG, self->scan_commit, self->scan_cache_file, &self->scan_abort);
}

void ExportTemplateUpdater::_begin(Purpose p_purpose, const Callable &p_continuation) {
	purpose = p_purpose;
	continuation = p_continuation;
	outdated = OutdatedTemplates();
	templates_url = String();
	looking_in_list = false;
	accepted = false;
	downloaded.clear();
	skipped.clear();
	template_index = 0;

	int64_t timestamp = 0;
	EngineUpdateLabel::get_own_build(scan_commit, timestamp);
	scan_commit = scan_commit.to_lower();
	scan_templates_dir = EditorPaths::get_singleton()->get_export_templates_dir();
	scan_cache_file = EditorPaths::get_singleton()->get_cache_dir().path_join("export_template_builds.cfg");
#ifdef REAL_T_IS_DOUBLE
	const bool can_update = false; // Releases have no double-precision templates.
#else
	const bool can_update = scan_commit.length() == 40 && EngineUpdateLabel::FORK_RELEASES_REPO[0] != '\0';
#endif
	if (!can_update) {
		_cannot_update(TTR("No release has export templates for this build of the editor. Build them from the same commit as the editor."));
		return;
	}

	state = State::SCANNING;
	scan_abort.clear();
	scan_task = WorkerThreadPool::get_singleton()->add_native_task(&ExportTemplateUpdater::_scan_thread, this, false, "Export template check");
	set_process(true);
	if (purpose == Purpose::EXPORT) {
		message->set_text(TTR("The installed export templates were built with other shader tools than this editor, so the exported game would not find its baked shaders and would compile every one at its first start.\n\nLooking for matching templates..."));
		_show();
	}
}

void ExportTemplateUpdater::_scan_finished() {
	set_process(false);
	if (outdated.files.is_empty()) {
		if (purpose == Purpose::EXPORT) {
			_cannot_update(TTR("The template that does not match is not one of the installed ones: this preset uses a custom template. Build it again from the same commit as the editor."));
		} else {
			if (purpose == Purpose::COMMAND_LINE) {
				print_line("Export templates: all installed ones are from this editor's build.");
			}
			_finish(true);
		}
		return;
	}
	if (purpose == Purpose::EDITOR_START && _get_config_value("declined") == _get_list_text()) {
		_finish(false);
		return;
	}
	if (purpose != Purpose::COMMAND_LINE && int(EDITOR_GET("network/connection/network_mode")) != EditorSettings::NETWORK_ONLINE) {
		if (purpose == Purpose::EDITOR_START) {
			_finish(false);
		} else {
			_confirm(); // Its button goes online first.
		}
		return;
	}
	_look_up_release();
}

void ExportTemplateUpdater::_look_up_release() {
	state = State::LOOKING_UP;
	const PackedStringArray headers = { "Accept: application/vnd.github+json", "X-GitHub-Api-Version: 2022-11-28" };
	const String releases = vformat("https://api.github.com/repos/%s/releases", EngineUpdateLabel::FORK_RELEASES_REPO);
	const Error err = release_request->request(looking_in_list ? releases + "?per_page=30" : releases + "/tags/main-" + scan_commit, headers);
	if (err != OK) {
		_cannot_update(vformat(TTR("Could not ask GitHub for this editor's release: %s."), error_names[err]));
	}
}

void ExportTemplateUpdater::_release_request_completed(int p_result, int p_response_code, const PackedStringArray &p_headers, const PackedByteArray &p_body) {
	if (state != State::LOOKING_UP) {
		return;
	}
	if (p_result == HTTPRequest::RESULT_SUCCESS && p_response_code == HTTPClient::RESPONSE_NOT_FOUND && !looking_in_list) {
		// Published under another tag, perhaps: its name can still say the commit.
		looking_in_list = true;
		_look_up_release();
		return;
	}
	if (p_result != HTTPRequest::RESULT_SUCCESS || p_response_code != HTTPClient::RESPONSE_OK) {
		_cannot_update(vformat(TTR("Could not ask GitHub for this editor's release (result %d, HTTP %d)."), p_result, p_response_code));
		return;
	}
	const Variant answer = JSON::parse_string(String::utf8((const char *)p_body.ptr(), p_body.size()));
	const Dictionary release = looking_in_list ? EngineUpdateLabel::find_fork_release(answer, scan_commit) : Dictionary(answer);
	const Array mirrors = ExportTemplateManager::get_fork_release_mirrors(release, GODOT_VERSION_FULL_CONFIG);
	if (mirrors.is_empty()) {
		_cannot_update(TTR("No release was made from this editor's commit, so there are no matching templates to download. Build them from the same commit as the editor."));
		return;
	}
	templates_url = Dictionary(mirrors[0]).get("url", "");

	if (accepted || purpose == Purpose::COMMAND_LINE || (purpose == Purpose::EDITOR_START && int(EDITOR_GET("network/connection/update_export_templates")) == UPDATE_AUTOMATIC)) {
		_start_download();
	} else {
		_confirm();
	}
}

String ExportTemplateUpdater::_get_list_text() const {
	return scan_commit + " " + outdated.version + " " + String(",").join(outdated.files);
}

String ExportTemplateUpdater::_get_config_value(const String &p_key) const {
	Ref<ConfigFile> config;
	config.instantiate();
	config->load(scan_cache_file);
	return config->get_value("updater", p_key, String());
}

void ExportTemplateUpdater::_set_config_value(const String &p_key, const String &p_value) {
	Ref<ConfigFile> config;
	config.instantiate();
	config->load(scan_cache_file);
	config->set_value("updater", p_key, p_value);
	config->save(scan_cache_file);
}

void ExportTemplateUpdater::_show() {
	progress_label->hide();
	progress->hide();
	get_ok_button()->set_visible(state == State::CONFIRM);
	export_anyway->set_visible(purpose == Purpose::EXPORT && state != State::DOWNLOADING);
	set_cancel_button_text(purpose == Purpose::EXPORT || state == State::DOWNLOADING ? TTRC("Cancel") : (state == State::FAILED ? TTRC("Close") : TTRC("Not Now")));
	reset_size();
	if (!is_visible()) {
		popup_centered(Size2(560, 0) * EDSCALE);
	}
}

void ExportTemplateUpdater::_confirm() {
	state = State::CONFIRM;
	String text;
	if (outdated.version != GODOT_VERSION_FULL_CONFIG) {
		text = vformat(TTRN("This editor (%s) has no export templates yet. %d is installed for %s:", "This editor (%s) has no export templates yet. %d are installed for %s:", outdated.files.size()), GODOT_VERSION_FULL_CONFIG, outdated.files.size(), outdated.version);
	} else {
		text = vformat(TTRN("%d installed export template is from another build than this editor:", "%d installed export templates are from another build than this editor:", outdated.files.size()), outdated.files.size());
	}
	text += "\n" + String(", ").join(outdated.files) + "\n\n";
	if (purpose == Purpose::EXPORT) {
		text += TTR("The exported game would not find its baked shaders, and would compile every one at its first start.") + " ";
	}
	text += TTR("Update downloads the ones from this editor's own release. Nothing is replaced until all of them have arrived.");
	const bool online = int(EDITOR_GET("network/connection/network_mode")) == EditorSettings::NETWORK_ONLINE;
	if (!online) {
		text += "\n\n" + TTR("The editor is in offline mode. Updating switches it to online.");
	}
	message->set_text(text);
	set_ok_button_text(purpose == Purpose::EXPORT ? TTRC("Update and Export") : TTRC("Update"));
	_show();
}

void ExportTemplateUpdater::_start_download() {
	// Its own folder: the one at editor start and the one of the export dialog can both be at work.
	staging_dir = EditorPaths::get_singleton()->get_temp_dir().path_join("export_template_update_" + itos(uint64_t(get_instance_id())));
	const Error err = DirAccess::make_dir_recursive_absolute(staging_dir);
	if (err != OK) {
		_cannot_update(TTR("Could not create a folder for the download."));
		return;
	}
	state = State::DOWNLOADING;

	downloader = memnew(TemplateDownloader(staging_dir));
	downloader->connect("download_completed", callable_mp(this, &ExportTemplateUpdater::_template_completed));
	downloader->connect("download_failed", callable_mp(this, &ExportTemplateUpdater::_template_failed));
	add_child(downloader);

	if (is_visible()) {
		message->set_text(TTR("Downloading the export templates of this editor's release. Nothing is replaced until all of them have arrived."));
		_show();
		progress_label->show();
		progress->set_value(0);
		progress->show();
	}
	set_process(true);
	_download_next();
}

void ExportTemplateUpdater::_download_next() {
	if (state != State::DOWNLOADING) {
		return;
	}
	if (template_index >= outdated.files.size()) {
		_install();
		return;
	}
	const String file = outdated.files[template_index];
	if (purpose == Purpose::COMMAND_LINE) {
		print_line(vformat("Export templates: downloading %s (%d of %d).", file, template_index + 1, outdated.files.size()));
	}
	const Error err = downloader->download_template(file, templates_url);
	if (err != OK) {
		_cannot_update(vformat(TTR("Could not start downloading the export template %s: %s."), file, error_names[err]));
	}
}

void ExportTemplateUpdater::_template_completed(const String &p_file) {
	if (state != State::DOWNLOADING) {
		return;
	}
	const TemplateBuild build = read_template_build(staging_dir.path_join(p_file), scan_commit);
	if (!build.has_commit && !build.toolchain_id.is_empty()) {
		_cannot_update(vformat(TTR("The release's %s was built from another commit than the release says."), p_file));
		return;
	}
	downloaded.push_back(p_file);
	template_index++;
	callable_mp(this, &ExportTemplateUpdater::_download_next).call_deferred();
}

void ExportTemplateUpdater::_template_failed(const String &p_file, const String &p_reason) {
	if (state != State::DOWNLOADING) {
		return;
	}
	if (!downloader->is_missing_from_archive()) {
		_cannot_update(vformat(TTR("Downloading the export template %s failed: %s"), p_file, p_reason));
		return;
	}
	skipped.push_back(p_file); // One the release does not ship, built by the user: left as it is.
	template_index++;
	callable_mp(this, &ExportTemplateUpdater::_download_next).call_deferred();
}

void ExportTemplateUpdater::_install() {
	set_process(false);
	const String target = scan_templates_dir.path_join(GODOT_VERSION_FULL_CONFIG);
	Vector<EngineUpdateDialog::Swap> swaps;
	String error;
	Error err = EngineUpdateDialog::stage_templates(staging_dir, downloaded, target, swaps, error);
	if (err == OK) {
		err = EngineUpdateDialog::apply_swaps(swaps, error);
	}
	if (err != OK) {
		_cannot_update(error);
		return;
	}
	EngineUpdateDialog::finish_swaps(swaps);

	// So that the ones the release does not have are not offered again at every start.
	if (!skipped.is_empty() && outdated.version == GODOT_VERSION_FULL_CONFIG) {
		outdated.files = skipped;
		_set_config_value("declined", _get_list_text());
	}
	if (downloaded.is_empty()) {
		_cannot_update(vformat(TTR("This editor's release does not have these templates: %s."), String(", ").join(skipped)));
		return;
	}
	const String done = vformat(TTRN("Updated %d export template to this editor's build.", "Updated %d export templates to this editor's build.", downloaded.size()), downloaded.size());
	print_line(done + " " + String(", ").join(downloaded));
	if (!skipped.is_empty()) {
		print_line(vformat("Not in this editor's release, left as they were: %s.", String(", ").join(skipped)));
	}
	if (purpose != Purpose::COMMAND_LINE && EditorToaster::get_singleton()) {
		EditorToaster::get_singleton()->popup_str(done);
	}
	_finish(true);
}

// Nothing was replaced. An export can still go on with the templates as they are; at editor start, something that fails
// before the user was asked is not worth a window.
void ExportTemplateUpdater::_cannot_update(const String &p_reason) {
	const bool asked = state == State::DOWNLOADING || accepted;
	_stop();
	if (purpose == Purpose::COMMAND_LINE) {
		ERR_PRINT("Export templates were not updated: " + p_reason);
		_finish(false);
		return;
	}
	if (purpose == Purpose::EDITOR_START && !(asked && is_visible())) {
		print_verbose("Export templates were not updated: " + p_reason);
		_finish(false);
		return;
	}
	state = State::FAILED;
	String text = p_reason;
	if (purpose == Purpose::EXPORT) {
		text += "\n\n" + TTR("You can still export, but the game will compile every shader at its first start.");
	}
	message->set_text(text);
	_show();
}

void ExportTemplateUpdater::_stop() {
	set_process(false);
	if (scan_task != -1) {
		scan_abort.set();
		WorkerThreadPool::get_singleton()->wait_for_task_completion(scan_task);
		scan_task = -1;
	}
	if (release_request) {
		release_request->cancel_request();
	}
	if (downloader) {
		downloader->cancel_download();
		downloader->queue_free();
		downloader = nullptr;
	}
	if (!staging_dir.is_empty()) {
		for (const String &file : DirAccess::get_files_at(staging_dir)) {
			DirAccess::remove_absolute(staging_dir.path_join(file));
		}
		DirAccess::remove_absolute(staging_dir);
		staging_dir = String();
	}
}

void ExportTemplateUpdater::_finish(bool p_continue) {
	_stop();
	state = State::IDLE;
	hide();
	const Callable then = continuation;
	continuation = Callable();
	if (!then.is_valid()) {
		return;
	}
	if (purpose == Purpose::COMMAND_LINE) {
		then.call_deferred(p_continue);
	} else if (p_continue) {
		then.call_deferred();
	}
}

void ExportTemplateUpdater::_confirmed() {
	if (state != State::CONFIRM) {
		return;
	}
	if (!templates_url.is_empty()) {
		_start_download();
		return;
	}
	EditorSettings::get_singleton()->set("network/connection/network_mode", EditorSettings::NETWORK_ONLINE);
	EditorSettings::get_singleton()->notify_changes();
	EditorSettings::get_singleton()->save();
	accepted = true;
	message->set_text(TTR("Looking for matching templates..."));
	_look_up_release();
	if (state == State::LOOKING_UP) {
		_show();
	}
}

void ExportTemplateUpdater::_canceled() {
	if (state == State::IDLE) {
		return;
	}
	if (purpose == Purpose::EDITOR_START && state == State::CONFIRM) {
		_set_config_value("declined", _get_list_text());
	}
	_finish(false);
}

void ExportTemplateUpdater::_custom_action(const StringName &p_action) {
	if (p_action == SNAME("export_anyway") && purpose == Purpose::EXPORT && state != State::IDLE) {
		_finish(true);
	}
}

void ExportTemplateUpdater::check_at_editor_start() {
	if (is_busy() || int(EDITOR_GET("network/connection/update_export_templates")) == UPDATE_DISABLED) {
		return;
	}
	_begin(Purpose::EDITOR_START, Callable());
}

void ExportTemplateUpdater::update_before_export(const Callable &p_export) {
	if (is_busy()) {
		return;
	}
	_begin(Purpose::EXPORT, p_export);
}

void ExportTemplateUpdater::update_for_command_line(const Callable &p_finished) {
	if (is_busy()) {
		_finish(false);
	}
	_begin(Purpose::COMMAND_LINE, p_finished);
}

void ExportTemplateUpdater::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_POSTINITIALIZE: {
			// Not in the constructor: this class is not registered, so its own signals exist only from here on.
			connect(SceneStringName(confirmed), callable_mp(this, &ExportTemplateUpdater::_confirmed));
			connect("canceled", callable_mp(this, &ExportTemplateUpdater::_canceled));
			connect("custom_action", callable_mp(this, &ExportTemplateUpdater::_custom_action));
		} break;
		case NOTIFICATION_PROCESS: {
			if (state == State::SCANNING && WorkerThreadPool::get_singleton()->is_task_completed(scan_task)) {
				WorkerThreadPool::get_singleton()->wait_for_task_completion(scan_task);
				scan_task = -1;
				_scan_finished();
			} else if (state == State::DOWNLOADING && template_index < outdated.files.size()) {
				const double done = template_index + (downloader->is_downloading() ? downloader->get_download_progress() : 0.0);
				progress->set_value(100.0 * done / outdated.files.size());
				progress_label->set_text(vformat(TTR("Export templates: %d of %d (%s)"), template_index + 1, outdated.files.size(), outdated.files[template_index]));
			}
		} break;
	}
}

ExportTemplateUpdater::ExportTemplateUpdater() {
	set_title(TTRC("Update Export Templates"));
	set_hide_on_ok(false);

	VBoxContainer *vbox = memnew(VBoxContainer);
	add_child(vbox);
	message = memnew(Label);
	message->set_autowrap_mode(TextServer::AUTOWRAP_WORD_SMART);
	message->set_custom_minimum_size(Size2(520, 0) * EDSCALE);
	vbox->add_child(message);
	progress_label = memnew(Label);
	progress_label->hide();
	vbox->add_child(progress_label);
	progress = memnew(ProgressBar);
	progress->hide();
	vbox->add_child(progress);

	export_anyway = add_button(TTRC("Export Anyway"), false, "export_anyway");

	release_request = memnew(HTTPRequest);
	release_request->set_use_threads(true);
	release_request->set_https_proxy(EDITOR_GET("network/http_proxy/host"), EDITOR_GET("network/http_proxy/port"));
	release_request->connect("request_completed", callable_mp(this, &ExportTemplateUpdater::_release_request_completed));
	add_child(release_request);
}

ExportTemplateUpdater::~ExportTemplateUpdater() {
	// The scan writes into this object.
	if (scan_task != -1) {
		scan_abort.set();
		WorkerThreadPool::get_singleton()->wait_for_task_completion(scan_task);
	}
}
