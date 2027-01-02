/**************************************************************************/
/*  test_engine_update_label.cpp                                          */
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

#include "tests/test_macros.h"

TEST_FORCE_LINK(test_engine_update_label)

#ifdef TOOLS_ENABLED

#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/zip_io.h"
#include "core/os/os.h"
#include "core/os/time.h"
#include "core/templates/pair.h"
#include "editor/export/editor_export_platform.h"
#include "editor/export/export_template_manager.h"
#include "editor/export/export_template_updater.h"
#include "editor/project_manager/engine_update_dialog.h"
#include "editor/project_manager/engine_update_label.h"

// WebGPU fork: the parsing and comparison steps of the update check against this fork's GitHub releases.
namespace TestEngineUpdateLabel {

using UpdateMode = EngineUpdateLabel::UpdateMode;

static Dictionary make_release(const String &p_name, const String &p_tag, const String &p_published_at, const String &p_asset, bool p_prerelease = false, bool p_draft = false) {
	Dictionary release;
	release["name"] = p_name;
	release["tag_name"] = p_tag;
	release["target_commitish"] = "main";
	release["published_at"] = p_published_at.is_empty() ? Variant() : Variant(p_published_at);
	release["prerelease"] = p_prerelease;
	release["draft"] = p_draft;
	release["html_url"] = "https://github.com/Shane-Gadsby/godotwebgpu/releases/tag/" + p_tag;
	Array assets;
	if (!p_asset.is_empty()) {
		Dictionary asset;
		asset["name"] = p_asset;
		assets.push_back(asset);
	}
	release["assets"] = assets;
	return release;
}

static const String SHA_151 = "f184b220602d64d04d86a48f82e7b3cf7a4eb25a";
static const String SHA_150 = "44f0cc3a5a5b1036d506968504c2dee515842041";
static const String SHA_100 = "f2036d700ed509247494bdbd35a805eab816b71d";

// The live list on 2026-10-26, newest first, as the API orders it.
static Array make_live_releases() {
	Array releases;
	releases.push_back(make_release("Godot WebGPU 4.8.dev 1.5.1 - OSX fix", "main-" + SHA_151, "2026-10-20T23:10:25Z", "godot-webgpu-editor-4.8.dev-linux.zip"));
	releases.push_back(make_release("Godot WebGPU Forward+ v1.5", "main-" + SHA_150, "2026-10-19T04:17:56Z", "godot-webgpu-export-templates-4.8.dev.tpz"));
	releases.push_back(make_release("Godot WebGPU Forward+ v1.0", "main-" + SHA_100, "2026-09-28T09:14:50Z", "godot-webgpu-export-templates-4.7.2.stable.tpz"));
	return releases;
}

TEST_CASE("[EngineUpdateLabel] Fork release commit and engine version") {
	const Array releases = make_live_releases();
	CHECK(EngineUpdateLabel::get_fork_release_commit(releases[0]) == SHA_151);
	CHECK(EngineUpdateLabel::get_fork_release_engine_version(releases[0]) == "4.8.dev");
	CHECK(EngineUpdateLabel::get_fork_release_engine_version(releases[1]) == "4.8.dev");
	CHECK(EngineUpdateLabel::get_fork_release_engine_version(releases[2]) == "4.7.2.stable");
	CHECK(EngineUpdateLabel::get_fork_release_display_name(releases[1]) == "Forward+ v1.5");

	// A tag that is not main-<sha> falls back to a full SHA in target_commitish, else no commit.
	Dictionary other = make_release("v2.0", "v2.0", "2026-11-01T00:00:00Z", "");
	CHECK(EngineUpdateLabel::get_fork_release_commit(other).is_empty());
	other["target_commitish"] = SHA_150.to_upper();
	CHECK(EngineUpdateLabel::get_fork_release_commit(other) == SHA_150);
	CHECK(EngineUpdateLabel::get_fork_release_commit(make_release("x", "main-1234", "2026-11-01T00:00:00Z", "")).is_empty());
	CHECK(EngineUpdateLabel::get_fork_release_engine_version(other).is_empty());
	CHECK(EngineUpdateLabel::get_fork_release_display_name(make_release("", "main-" + SHA_150, "", "")) == "main-" + SHA_150);
}

TEST_CASE("[EngineUpdateLabel] Picking the fork release to compare with") {
	Array releases = make_live_releases();
	CHECK(EngineUpdateLabel::pick_fork_release(releases, UpdateMode::NEWEST_UNSTABLE, 4, 8) == 0);
	CHECK(EngineUpdateLabel::pick_fork_release(releases, UpdateMode::NEWEST_STABLE, 4, 8) == 0);
	CHECK(EngineUpdateLabel::pick_fork_release(releases, UpdateMode::NEWEST_PATCH, 4, 8) == 0);
	// Another major version is never offered; Check Newest Patch stays on the minor version.
	CHECK(EngineUpdateLabel::pick_fork_release(releases, UpdateMode::NEWEST_STABLE, 5, 0) == -1);
	CHECK(EngineUpdateLabel::pick_fork_release(releases, UpdateMode::NEWEST_PATCH, 4, 7) == 2);
	CHECK(EngineUpdateLabel::pick_fork_release(releases, UpdateMode::NEWEST_STABLE, 4, 7) == 0);

	// Drafts never count; prereleases only for Check Newest Preview. Ordered by publication, not list order.
	releases.push_front(make_release("Godot WebGPU 4.8.dev @ abc", "main-" + SHA_100, "", "", false, true));
	releases.push_back(make_release("Godot WebGPU 1.6 beta", "main-" + SHA_150, "2026-10-25T00:00:00Z", "", true));
	CHECK(EngineUpdateLabel::pick_fork_release(releases, UpdateMode::NEWEST_UNSTABLE, 4, 8) == 4);
	CHECK(EngineUpdateLabel::pick_fork_release(releases, UpdateMode::NEWEST_STABLE, 4, 8) == 1);

	CHECK(EngineUpdateLabel::pick_fork_release(Array(), UpdateMode::NEWEST_UNSTABLE, 4, 8) == -1);
	Array junk;
	junk.push_back(42);
	junk.push_back(make_release("no commit", "v1", "2026-10-25T00:00:00Z", ""));
	CHECK(EngineUpdateLabel::pick_fork_release(junk, UpdateMode::NEWEST_UNSTABLE, 4, 8) == -1);
}

TEST_CASE("[EngineUpdateLabel] Whether a fork release is newer than this build") {
	// f184b22's committer date, 2026-10-20T21:14:35Z, as the commits API reports it.
	const int64_t release_time = Time::get_singleton()->get_unix_time_from_datetime_string("2026-10-20T21:14:35");
	CHECK(release_time == 1792530875);

	// The release's own build, by full or abbreviated hash, whatever the times say.
	CHECK_FALSE(EngineUpdateLabel::is_fork_release_newer(SHA_151, release_time, SHA_151, 0));
	CHECK_FALSE(EngineUpdateLabel::is_fork_release_newer(SHA_151, release_time, "F184B2206", 1));
	// An older build is told; a later one (e.g. webgpu-4.8 after the release) is not.
	CHECK(EngineUpdateLabel::is_fork_release_newer(SHA_151, release_time, SHA_150, 1792300000));
	CHECK_FALSE(EngineUpdateLabel::is_fork_release_newer(SHA_151, release_time, SHA_150, 1793006742));
	CHECK_FALSE(EngineUpdateLabel::is_fork_release_newer(SHA_151, release_time, SHA_150, release_time));
	// Unknown times (a build without git, a failed date parse) never report an update.
	CHECK_FALSE(EngineUpdateLabel::is_fork_release_newer(SHA_151, release_time, "", 0));
	CHECK_FALSE(EngineUpdateLabel::is_fork_release_newer(SHA_151, -1, SHA_150, 1792300000));
	// A hash too short to mean anything is not taken as a match.
	CHECK(EngineUpdateLabel::is_fork_release_newer(SHA_151, release_time, "f18", 1792300000));
}

// WebGPU fork: Manage Export Templates downloads from the release built from this editor's own commit.
TEST_CASE("[EngineUpdateLabel] Template mirrors from this editor's fork release") {
	Dictionary release = make_release("Godot WebGPU 4.8.beta", "main-21016864dd4872788e88bfe6e4a0088323902151", "2026-12-03T04:21:53Z", "");
	Array assets;
	const char *names[] = { "godot-webgpu-editor-4.8.beta-linux.zip", "godot-webgpu-export-templates-4.8.beta.tpz", "godot-webgpu-export-templates-4.8.dev.tpz" };
	for (const char *name : names) {
		Dictionary asset;
		asset["name"] = name;
		asset["browser_download_url"] = String("https://github.com/Shane-Gadsby/godotwebgpu/releases/download/main-21016864dd4872788e88bfe6e4a0088323902151/") + name;
		assets.push_back(asset);
	}
	release["assets"] = assets;

	const Array mirrors = ExportTemplateManager::get_fork_release_mirrors(release, "4.8.beta");
	REQUIRE(mirrors.size() == 1);
	const Dictionary mirror = mirrors[0];
	CHECK(String(mirror["url"]).ends_with("/godot-webgpu-export-templates-4.8.beta.tpz"));
	CHECK(String(mirror["name"]) == "GitHub: Godot WebGPU 4.8.beta");

	// Another version's templates are never offered: they would not match this editor.
	CHECK(ExportTemplateManager::get_fork_release_mirrors(release, "4.8.stable").is_empty());

	// A non-HTTPS or missing URL is ignored rather than handed to the downloader.
	Dictionary insecure = assets[1];
	insecure["browser_download_url"] = "http://example.com/godot-webgpu-export-templates-4.8.beta.tpz";
	CHECK(ExportTemplateManager::get_fork_release_mirrors(release, "4.8.beta").is_empty());
	CHECK(ExportTemplateManager::get_fork_release_mirrors(Dictionary(), "4.8.beta").is_empty());
}

// WebGPU fork: since 4.8 stable the fork's version carries ".webgpu" (version_fork.py), and so do its release assets.
TEST_CASE("[EngineUpdateLabel] Release assets named with the .webgpu version") {
	const Dictionary editor_only = make_release("Godot WebGPU 4.8.stable", "main-" + SHA_151, "2026-12-11T00:00:00Z", "godot-webgpu-editor-4.8.stable.webgpu-linux.zip");
	CHECK(EngineUpdateLabel::get_fork_release_engine_version(editor_only) == "4.8.stable.webgpu");

	Dictionary release = make_release("Godot WebGPU 4.8.stable", "main-" + SHA_151, "2026-12-11T00:00:00Z", "godot-webgpu-export-templates-4.8.stable.webgpu.tpz");
	CHECK(EngineUpdateLabel::get_fork_release_engine_version(release) == "4.8.stable.webgpu");
	Dictionary asset = Array(release["assets"])[0];
	asset["browser_download_url"] = "https://github.com/Shane-Gadsby/godotwebgpu/releases/download/main-x/godot-webgpu-export-templates-4.8.stable.webgpu.tpz";
	CHECK(ExportTemplateManager::get_fork_release_mirrors(release, "4.8.stable.webgpu").size() == 1);
	// An editor from before the suffix (4.8.stable) does not take them, nor the other way round: their folders differ.
	CHECK(ExportTemplateManager::get_fork_release_mirrors(release, "4.8.stable").is_empty());
}

static void write_template_zip(const String &p_path, const Vector<Pair<String, String>> &p_members) {
	Ref<FileAccess> io_fa;
	zlib_filefunc_def io = zipio_create_io(&io_fa);
	zipFile zip = zipOpen2(p_path.utf8().get_data(), APPEND_STATUS_CREATE, nullptr, &io);
	REQUIRE(zip != nullptr);
	for (const Pair<String, String> &member : p_members) {
		zipOpenNewFileInZip(zip, member.first.utf8().get_data(), nullptr, nullptr, 0, nullptr, 0, nullptr, Z_DEFLATED, Z_DEFAULT_COMPRESSION);
		const CharString content = member.second.utf8();
		zipWriteInFileInZip(zip, content.get_data(), content.length());
		zipCloseFileInZip(zip);
	}
	zipClose(zip, nullptr);
}

// WebGPU fork: the web exporter warns when a template was built with another shader toolchain than the editor, so
// that the shaders it bakes cannot load there.
TEST_CASE("[EngineUpdateLabel] Export template built with the editor's shader toolchain or another") {
	// This build's own id: the prefix and a 64-digit hash, which the exporter finds in a template binary.
	const String own_id = GODOT_SHADER_TOOLCHAIN_ID;
	REQUIRE(own_id.begins_with(GODOT_SHADER_TOOLCHAIN_PREFIX));
	CHECK(own_id.length() == String(GODOT_SHADER_TOOLCHAIN_PREFIX).length() + GODOT_SHADER_TOOLCHAIN_HASH_LENGTH);
	CHECK(EditorExportPlatform::find_shader_toolchain_id(("padding " + own_id + " padding").to_utf8_buffer()) == own_id);

	const String own = String(GODOT_SHADER_TOOLCHAIN_PREFIX) + String("0123456789abcdef").repeat(4);
	const String other = String(GODOT_SHADER_TOOLCHAIN_PREFIX) + String("fedcba9876543210").repeat(4);
	// The prefix alone, as an editor's own code holds it, is not an id.
	CHECK(EditorExportPlatform::find_shader_toolchain_id((String(GODOT_SHADER_TOOLCHAIN_PREFIX) + " not a hash " + own).to_utf8_buffer()) == own);
	CHECK(EditorExportPlatform::find_shader_toolchain_id(String(GODOT_SHADER_TOOLCHAIN_PREFIX).to_utf8_buffer()).is_empty());

	const String dir = OS::get_singleton()->get_cache_path().path_join("godot_test_template_bake_match");
	DirAccess::make_dir_recursive_absolute(dir);
	const Vector<String> web_members = { "godot.side.wasm", "godot.wasm" };

	// Each case gets its own file: results are cached per path, size and modification time.
	const String matching = dir.path_join("matching.zip");
	write_template_zip(matching, { { "godot.wasm", "wasm padding " + own + " more padding" } });
	CHECK(EditorExportPlatform::get_template_bake_match(matching, web_members, own) == EditorExportPlatform::TEMPLATE_BAKE_MATCH);

	const String stale = dir.path_join("stale.zip");
	write_template_zip(stale, { { "godot.wasm", "wasm padding " + other + " more padding" } });
	CHECK(EditorExportPlatform::get_template_bake_match(stale, web_members, own) == EditorExportPlatform::TEMPLATE_BAKE_MISMATCH);

	// A dlink template: the main module carries no engine code, the side module does.
	const String dlink = dir.path_join("dlink.zip");
	write_template_zip(dlink, { { "godot.wasm", "loader only" }, { "godot.side.wasm", "engine " + own + " engine" } });
	CHECK(EditorExportPlatform::get_template_bake_match(dlink, web_members, own) == EditorExportPlatform::TEMPLATE_BAKE_MATCH);

	// A template from before the toolchain key carries no id; its bake key was the commit, so nothing matches.
	const String old = dir.path_join("old.zip");
	write_template_zip(old, { { "godot.wasm", "wasm padding 57a9f1be3cd73ed45aaf5ecdfb4da22beafd730a" } });
	CHECK(EditorExportPlatform::get_template_bake_match(old, web_members, own) == EditorExportPlatform::TEMPLATE_BAKE_MISMATCH);

	// A bare binary (a native template) when no members are given.
	const String bare = dir.path_join("bare.bin");
	{
		Ref<FileAccess> f = FileAccess::open(bare, FileAccess::WRITE);
		REQUIRE(f.is_valid());
		f->store_string("elf " + own + " elf");
	}
	CHECK(EditorExportPlatform::get_template_bake_match(bare, Vector<String>(), own) == EditorExportPlatform::TEMPLATE_BAKE_MATCH);
	CHECK(EditorExportPlatform::get_template_bake_match(bare, Vector<String>(), other) == EditorExportPlatform::TEMPLATE_BAKE_MISMATCH);

	// Cannot tell: no such member, or no such file.
	CHECK(EditorExportPlatform::get_template_bake_match(stale, { "other.wasm" }, own) == EditorExportPlatform::TEMPLATE_BAKE_MATCH_UNKNOWN);
	CHECK(EditorExportPlatform::get_template_bake_match(dir.path_join("missing.zip"), web_members, own) == EditorExportPlatform::TEMPLATE_BAKE_MATCH_UNKNOWN);

	for (const String &file : { matching, stale, dlink, old, bare }) {
		DirAccess::remove_absolute(file);
	}
	DirAccess::remove_absolute(dir);
}

// WebGPU fork: the in-app updater (EngineUpdateDialog), which installs a release's editor and templates together.
TEST_CASE("[EngineUpdateLabel] The release's editor for this platform") {
	Dictionary release = make_release("Godot WebGPU 4.8.beta", "main-" + SHA_151, "2026-12-03T04:21:53Z", "");
	Array assets;
	for (const String &platform : PackedStringArray({ "linux-double", "linux", "macos", "windows" })) {
		Dictionary asset;
		asset["name"] = "godot-webgpu-editor-4.8.beta-" + platform + ".zip";
		asset["browser_download_url"] = "https://github.com/Shane-Gadsby/godotwebgpu/releases/download/main-" + SHA_151 + "/" + String(asset["name"]);
		asset["size"] = platform.length();
		assets.push_back(asset);
	}
	release["assets"] = assets;

	CHECK(String(EngineUpdateDialog::get_editor_asset(release, "linux").get("name", "")) == "godot-webgpu-editor-4.8.beta-linux.zip");
	CHECK(String(EngineUpdateDialog::get_editor_asset(release, "linux-double").get("name", "")) == "godot-webgpu-editor-4.8.beta-linux-double.zip");
	CHECK(int64_t(EngineUpdateDialog::get_editor_asset(release, "windows").get("size", 0)) == 7);
	CHECK(EngineUpdateDialog::get_editor_asset(release, "").is_empty());
	CHECK(EngineUpdateDialog::get_editor_asset(release, "android").is_empty());

	// The Dictionary is shared with the release's asset list: put the URL back afterwards, or a macOS editor's own
	// can_install() below would see the insecure one.
	Dictionary insecure = assets[2];
	const String secure_url = insecure["browser_download_url"];
	insecure["browser_download_url"] = "http://example.com/godot-webgpu-editor-4.8.beta-macos.zip";
	CHECK(EngineUpdateDialog::get_editor_asset(release, "macos").is_empty());
	insecure["browser_download_url"] = secure_url;
	CHECK_FALSE(EngineUpdateDialog::get_editor_asset(release, "macos").is_empty());

	// The build running these tests: an x86_64 Linux or Windows editor, or any macOS one, has a platform.
	const String own = EngineUpdateDialog::get_editor_platform();
	if (!own.is_empty()) {
		CHECK(EngineUpdateDialog::can_install(release));
	}
	CHECK_FALSE(EngineUpdateDialog::can_install(Dictionary()));
}

TEST_CASE("[EngineUpdateLabel] Which file in an editor zip is the editor") {
	CHECK(EngineUpdateDialog::is_editor_binary_entry("godot.linuxbsd.editor.x86_64", false));
	CHECK(EngineUpdateDialog::is_editor_binary_entry("godot.linuxbsd.editor.double.x86_64", false));
	CHECK_FALSE(EngineUpdateDialog::is_editor_binary_entry("wgsl_convert_cli", false));
	CHECK_FALSE(EngineUpdateDialog::is_editor_binary_entry("sub/godot.linuxbsd.editor.x86_64", false));
	CHECK(EngineUpdateDialog::is_editor_binary_entry("godot.windows.editor.x86_64.exe", true));
	CHECK_FALSE(EngineUpdateDialog::is_editor_binary_entry("godot.windows.editor.x86_64.console.exe", true));
	CHECK_FALSE(EngineUpdateDialog::is_editor_binary_entry("wgsl_convert_cli.exe", true));
	CHECK_FALSE(EngineUpdateDialog::is_editor_binary_entry("D3D12Core.dll", true));
}

static void write_file(const String &p_path, const String &p_content) {
	Ref<FileAccess> f = FileAccess::open(p_path, FileAccess::WRITE);
	REQUIRE(f.is_valid());
	f->store_string(p_content);
}

static String read_file(const String &p_path) {
	return FileAccess::get_file_as_string(p_path);
}

static void write_editor_zip(const String &p_path, const Vector<Pair<String, String>> &p_members, uint32_t p_mode) {
	Ref<FileAccess> io_fa;
	zlib_filefunc_def io = zipio_create_io(&io_fa);
	zipFile zip = zipOpen2(p_path.utf8().get_data(), APPEND_STATUS_CREATE, nullptr, &io);
	REQUIRE(zip != nullptr);
	for (const Pair<String, String> &member : p_members) {
		zip_fileinfo info = {};
		info.external_fa = p_mode << 16;
		zipOpenNewFileInZip(zip, member.first.utf8().get_data(), &info, nullptr, 0, nullptr, 0, nullptr, Z_DEFLATED, Z_DEFAULT_COMPRESSION);
		const CharString content = member.second.utf8();
		zipWriteInFileInZip(zip, content.get_data(), content.length());
		zipCloseFileInZip(zip);
	}
	zipClose(zip, nullptr);
}

static void remove_dir(const String &p_dir) {
	Ref<DirAccess> da = DirAccess::open(p_dir);
	if (da.is_valid()) {
		da->erase_contents_recursive();
		DirAccess::remove_absolute(p_dir);
	}
}

TEST_CASE("[EngineUpdateLabel] Installing an update replaces the editor and its templates together") {
	const String dir = OS::get_singleton()->get_cache_path().path_join("godot_test_engine_update");
	remove_dir(dir);
	const String editor_dir = dir.path_join("editor");
	const String download_dir = dir.path_join("download");
	const String templates_dir = dir.path_join("templates");
	DirAccess::make_dir_recursive_absolute(editor_dir);
	DirAccess::make_dir_recursive_absolute(download_dir);
	DirAccess::make_dir_recursive_absolute(templates_dir);

	// The running editor, renamed by its user, and the converter next to it.
	const String executable = editor_dir.path_join("my-godot");
	write_file(executable, "old editor");
	write_file(editor_dir.path_join("wgsl_convert_cli"), "old converter");
	write_file(templates_dir.path_join("web_release.zip"), "old web");
	write_file(templates_dir.path_join("switch_release.arm64.nro"), "local switch");

	// What the installed-template list offers to download: not hidden files or leftovers of an update.
	write_file(templates_dir.path_join(".hidden"), "");
	write_file(templates_dir.path_join("web_debug.zip.update-old"), "");
	CHECK(EngineUpdateDialog::get_installed_template_files(templates_dir) == PackedStringArray({ "switch_release.arm64.nro", "web_release.zip" }));
	CHECK(EngineUpdateDialog::get_installed_template_files(dir.path_join("none")).is_empty());
	DirAccess::remove_absolute(templates_dir.path_join(".hidden"));
	DirAccess::remove_absolute(templates_dir.path_join("web_debug.zip.update-old"));

	const String zip = download_dir.path_join("editor.zip");
	write_editor_zip(zip, { { "wgsl_convert_cli", "new converter" }, { "godot.linuxbsd.editor.x86_64", "new editor" } }, 0755);
	write_file(download_dir.path_join("web_release.zip"), "new web");

	SUBCASE("All of it, or none of it") {
		Vector<EngineUpdateDialog::Swap> swaps;
		String error;
		REQUIRE(EngineUpdateDialog::stage_flat_editor_zip(zip, executable, swaps, error) == OK);
		REQUIRE(EngineUpdateDialog::stage_templates(download_dir, { "web_release.zip" }, templates_dir, swaps, error) == OK);
		CHECK(swaps.size() == 3);
		// Staged, nothing replaced yet.
		CHECK(read_file(executable) == "old editor");
		CHECK(read_file(executable + ".update-new") == "new editor");

		// A swap that cannot be applied, last: the ones before it are undone.
		EngineUpdateDialog::Swap broken;
		broken.dest = templates_dir.path_join("web_debug.zip");
		broken.staged = broken.dest + ".update-new"; // Never written.
		broken.backup = broken.dest + ".update-old";
		swaps.push_back(broken);
		CHECK(EngineUpdateDialog::apply_swaps(swaps, error) != OK);
		CHECK_FALSE(error.is_empty());
		CHECK(read_file(executable) == "old editor");
		CHECK(read_file(editor_dir.path_join("wgsl_convert_cli")) == "old converter");
		CHECK(read_file(templates_dir.path_join("web_release.zip")) == "old web");
		CHECK_FALSE(FileAccess::exists(executable + ".update-new"));
		CHECK_FALSE(FileAccess::exists(executable + ".update-old"));
		CHECK_FALSE(FileAccess::exists(templates_dir.path_join("web_release.zip.update-new")));
		CHECK_FALSE(FileAccess::exists(templates_dir.path_join("web_debug.zip")));
	}

	SUBCASE("Everything arrives") {
		Vector<EngineUpdateDialog::Swap> swaps;
		String error;
		REQUIRE(EngineUpdateDialog::stage_flat_editor_zip(zip, executable, swaps, error) == OK);
		REQUIRE(EngineUpdateDialog::stage_templates(download_dir, { "web_release.zip" }, templates_dir, swaps, error) == OK);
		REQUIRE(EngineUpdateDialog::apply_swaps(swaps, error) == OK);
		EngineUpdateDialog::finish_swaps(swaps);

		// The editor keeps its user's name for it.
		CHECK(read_file(executable) == "new editor");
		CHECK_FALSE(FileAccess::exists(editor_dir.path_join("godot.linuxbsd.editor.x86_64")));
		CHECK(read_file(editor_dir.path_join("wgsl_convert_cli")) == "new converter");
		CHECK(read_file(templates_dir.path_join("web_release.zip")) == "new web");
		// A template the release does not ship is left alone.
		CHECK(read_file(templates_dir.path_join("switch_release.arm64.nro")) == "local switch");
		CHECK_FALSE(FileAccess::exists(executable + ".update-old"));
		CHECK_FALSE(FileAccess::exists(templates_dir.path_join("web_release.zip.update-old")));
#ifdef UNIX_ENABLED
		CHECK((FileAccess::get_unix_permissions(executable) & 0777) == 0755);
#endif
	}

	SUBCASE("A damaged editor zip stages nothing") {
		const String bad = download_dir.path_join("bad.zip");
		write_editor_zip(bad, { { "wgsl_convert_cli", "new converter" } }, 0755); // No editor in it.
		Vector<EngineUpdateDialog::Swap> swaps;
		String error;
		CHECK(EngineUpdateDialog::stage_flat_editor_zip(bad, executable, swaps, error) != OK);
		CHECK(swaps.is_empty());
		CHECK_FALSE(FileAccess::exists(editor_dir.path_join("wgsl_convert_cli.update-new")));

		const String unsafe = download_dir.path_join("unsafe.zip");
		write_editor_zip(unsafe, { { "godot.linuxbsd.editor.x86_64", "new editor" }, { "../escape", "x" } }, 0644);
		CHECK(EngineUpdateDialog::stage_flat_editor_zip(unsafe, executable, swaps, error) != OK);
		CHECK(swaps.is_empty());
		CHECK_FALSE(FileAccess::exists(executable + ".update-new"));
		CHECK_FALSE(FileAccess::exists(dir.path_join("escape.update-new")));
	}

	remove_dir(dir);
}

// The releases of 23 December 2026 and 2 January 2027 went out with an "untagged-..." tag, and no editor found them.
TEST_CASE("[EngineUpdateLabel] A release whose tag was lost is found by the commit in its name") {
	const String commit = "e71f8c6e3276a206111fef92872845fc8392d904";
	Dictionary lost;
	lost["tag_name"] = "untagged-3806767f8aef29f8afb8";
	lost["target_commitish"] = "main";
	lost["name"] = "Godot WebGPU 4.8.stable.webgpu @ " + commit;
	CHECK(EngineUpdateLabel::get_fork_release_commit(lost) == commit);

	Dictionary other;
	other["tag_name"] = "main-33f4cdbb4d8e0844a2af8dacf1d71c0165d6ac9a";
	Array releases;
	releases.push_back(other);
	releases.push_back(lost);
	CHECK(EngineUpdateLabel::find_fork_release(releases, commit) == lost);
	CHECK(EngineUpdateLabel::find_fork_release(releases, String("f").repeat(40)).is_empty());
	CHECK(EngineUpdateLabel::find_fork_release(Dictionary(), commit).is_empty());

	// The fork's name is left out of the label, the old one and the new one.
	CHECK(EngineUpdateLabel::get_fork_release_display_name(lost).begins_with("4.8.stable.webgpu @"));
	lost["name"] = "Estragon 4.9.stable.webgpu";
	CHECK(EngineUpdateLabel::get_fork_release_display_name(lost) == "4.9.stable.webgpu");

	lost["name"] = "Godot WebGPU 4.8.stable.webgpu - hotfix";
	CHECK(EngineUpdateLabel::get_fork_release_commit(lost).is_empty());
}

TEST_CASE("[ExportTemplateUpdater] Which installed templates are from another build") {
	const String commit = "e71f8c6e3276a206111fef92872845fc8392d904";
	const String older = "33f4cdbb4d8e0844a2af8dacf1d71c0165d6ac9a";
	const String id = String(GODOT_SHADER_TOOLCHAIN_PREFIX) + String("0123456789abcdef").repeat(4);
	// Longer than a scan chunk (4 MiB), with both marks laid across its end.
	const String padding = String(" ").repeat(4 * 1024 * 1024 - 20);

	const String dir = OS::get_singleton()->get_cache_path().path_join("godot_test_template_updater");
	remove_dir(dir);
	const String own = dir.path_join("4.8.stable.webgpu");
	const String cache = dir.path_join("cache.cfg");
	DirAccess::make_dir_recursive_absolute(own);
	const auto store = [](const String &p_path, const String &p_text) {
		Ref<FileAccess> f = FileAccess::open(p_path, FileAccess::WRITE);
		REQUIRE(f.is_valid());
		f->store_string(p_text);
	};

	store(own.path_join("linux_release.x86_64"), padding + commit + " " + id);
	store(own.path_join("linux_debug.x86_64"), padding + older + " " + id);
	store(own.path_join("windows_release_x86_64_console.exe"), "a wrapper, without the engine");
	write_template_zip(own.path_join("web_release.zip"), { { "godot.js", "script" }, { "godot.wasm", padding + id + commit } });
	write_template_zip(own.path_join("web_debug.zip"), { { "godot.js", "script" }, { "godot.wasm", padding + id + older } });
	write_template_zip(own.path_join("android_source.zip"), { { "libs/godot-lib.aar", "nested" } });

	const ExportTemplateUpdater::TemplateBuild across = ExportTemplateUpdater::read_template_build(own.path_join("linux_release.x86_64"), commit);
	CHECK(across.has_commit);
	CHECK(across.toolchain_id == id);

	for (int i = 0; i < 2; i++) { // The second time from the cache.
		const ExportTemplateUpdater::OutdatedTemplates outdated = ExportTemplateUpdater::find_outdated(dir, "4.8.stable.webgpu", commit, cache);
		CHECK(outdated.version == "4.8.stable.webgpu");
		CHECK(outdated.files == PackedStringArray({ "linux_debug.x86_64", "web_debug.zip", "android_source.zip" }));
	}

	// Another version whose folder is empty takes its list from the last one of this fork, not from stock Godot's.
	const String stock = dir.path_join("4.9.stable");
	DirAccess::make_dir_recursive_absolute(stock);
	store(stock.path_join("linux_release.x86_64"), "stock, no toolchain id");
	const ExportTemplateUpdater::OutdatedTemplates moved = ExportTemplateUpdater::find_outdated(dir, "4.9.stable.webgpu", older, cache);
	CHECK(moved.version == "4.8.stable.webgpu");
	CHECK(moved.files.size() == 6);
	CHECK(ExportTemplateUpdater::find_outdated(dir, "5.0.stable.webgpu", older, cache).files.is_empty());

	// All from this build: nothing to do, and the Android sources are not offered on their own.
	DirAccess::remove_absolute(own.path_join("linux_debug.x86_64"));
	DirAccess::remove_absolute(own.path_join("web_debug.zip"));
	CHECK(ExportTemplateUpdater::find_outdated(dir, "4.8.stable.webgpu", commit, cache).files.is_empty());

	remove_dir(dir);
}

} // namespace TestEngineUpdateLabel

#endif // TOOLS_ENABLED
