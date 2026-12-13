/**************************************************************************/
/*  test_html_ui_ui_kit.h                                                 */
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

#ifdef TOOLS_ENABLED

#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/os/os.h"
#include "tests/test_macros.h"

#include "modules/html_ui/editor/ui_kit_installer.h"

// Project > Tools > Add UI Kit: the files the editor carries, what an install writes, the look it starts with, the theme path it
// rewrites, and that it never replaces what a game edited.

namespace TestHtmlUIUiKit {

using namespace HtmlUI;

static String scratch(const String &p_name) {
	// A folder of its own for every run, so a leftover of an earlier one is never mistaken for this one's files.
	const String name = vformat("html_ui_ui_kit_%s_%d", p_name, (int64_t)OS::get_singleton()->get_ticks_usec());
	DirAccess::make_dir_recursive_absolute(OS::get_singleton()->get_user_data_dir().path_join(name));
	return "user://" + name;
}

static String text_of(const String &p_path) {
	return FileAccess::get_file_as_string(p_path);
}

TEST_CASE("[HtmlUI][EditorTools] the editor carries every file of the UI kit") {
	const Vector<String> files = UiKitInstaller::get_file_list();
	CHECK(files.size() > 30);
	for (const char *file_name : { "kit.gd", "kit.css", "ui.css", "tokens.css", "theme.tres", "README.md", "styles/clean.css", "styles/scifi.css", "styles/fantasy.css", "styles/neutral.css",
				 "screens/settings.gd", "screens/settings.html", "components/ui-meter.html", "scripts/settings.gd", "scripts/input_bindings.gd", "strings.gd", "fonts/Inter_Regular.woff2" }) {
		const String f = file_name;
		CHECK_MESSAGE(files.has(f), vformat("%s is not in the embedded kit", f));
	}
	Vector<uint8_t> data;
	REQUIRE(UiKitInstaller::get_file("styles/scifi.css", data));
	CHECK(String::utf8((const char *)data.ptr(), data.size()).contains("--ui-accent"));
	CHECK_FALSE(UiKitInstaller::get_file("nope.txt", data));
}

TEST_CASE("[HtmlUI][EditorTools] an install writes the kit, starts from the chosen look, names its own folder in the theme and keeps edits") {
	const String dir = scratch("install") + "/kit";
	UiKitInstallResult r = UiKitInstaller::install(dir, "scifi", false, false);
	CHECK(r.error.is_empty());
	CHECK(r.written.size() == UiKitInstaller::get_file_list().size());
	CHECK(r.skipped.is_empty());
	CHECK(FileAccess::exists(dir + "/screens/main_menu.gd"));
	CHECK(FileAccess::exists(dir + "/fonts/LICENSE.Inter.txt"));
	// tokens.css is the scifi sheet; the preset itself is still in styles/.
	CHECK(text_of(dir + "/tokens.css") == text_of(dir + "/styles/scifi.css"));
	CHECK(text_of(dir + "/tokens.css").contains("JetBrains Mono"));
	// The theme points at the folder it landed in, not at res://ui_kit.
	CHECK(text_of(dir + "/theme.tres").contains(dir + "/ui.css"));
	CHECK_FALSE(text_of(dir + "/theme.tres").contains("res://ui_kit/"));

	// A game edits tokens.css; a second install leaves it, and everything else that is there, alone.
	{
		Ref<FileAccess> f = FileAccess::open(dir + "/tokens.css", FileAccess::WRITE);
		f->store_string(":root { --ui-accent: #123456; }");
	}
	r = UiKitInstaller::install(dir, "fantasy", false, false);
	CHECK(r.error.is_empty());
	CHECK(r.written.is_empty());
	CHECK(r.skipped.has("tokens.css"));
	CHECK(text_of(dir + "/tokens.css") == ":root { --ui-accent: #123456; }");
	// Replacing is asked for, and then the new look wins.
	r = UiKitInstaller::install(dir, "fantasy", true, false);
	CHECK(r.written.has("tokens.css"));
	CHECK(text_of(dir + "/tokens.css") == text_of(dir + "/styles/fantasy.css"));

	// Every look the dialog offers is a style the kit has, and starts from its own sheet.
	for (int i = 0; i < UiKitInstaller::get_style_count(); i++) {
		const String look = scratch(String("look") + UiKitInstaller::STYLES[i]) + "/kit";
		r = UiKitInstaller::install(look, UiKitInstaller::STYLES[i], false, false);
		CHECK_MESSAGE(r.error.is_empty(), UiKitInstaller::STYLES[i]);
		CHECK(text_of(look + "/tokens.css") == text_of(look + "/styles/" + UiKitInstaller::STYLES[i] + ".css"));
	}
	CHECK(UiKitInstaller::get_style_count() == 4);

	// Clean is the kit's own tokens.css.
	const String clean = scratch("clean") + "/kit";
	r = UiKitInstaller::install(clean, "clean", false, false);
	CHECK(text_of(clean + "/tokens.css") == text_of(clean + "/styles/clean.css"));
}

TEST_CASE("[HtmlUI][EditorTools] an install refuses a folder outside the project and a style the kit does not have") {
	CHECK_FALSE(UiKitInstaller::install("/tmp/elsewhere", "", false, false).error.is_empty());
	CHECK_FALSE(UiKitInstaller::install("res://..", "", false, false).error.is_empty());
	CHECK_FALSE(UiKitInstaller::install("res://", "", false, false).error.is_empty());
	CHECK_FALSE(UiKitInstaller::install("user://html_ui_ui_kit_bad/kit", "neon", false, false).error.is_empty());
	CHECK_FALSE(FileAccess::exists("user://html_ui_ui_kit_bad/kit/kit.gd"));
}

} // namespace TestHtmlUIUiKit

#endif // TOOLS_ENABLED
