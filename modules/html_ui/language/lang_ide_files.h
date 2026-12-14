/**************************************************************************/
/*  lang_ide_files.h                                                      */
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

#include "lang_web_types.h"

#include "core/error/error_list.h"

namespace HtmlUI {

struct LangIdeOptions {
	// Where the Web-Types file goes. Rider, WebStorm and the other JetBrains IDEs find it through `package.json`, wherever it is in
	// the project. `.godot/` is the cache Godot keeps out of version control: the file is made again by anyone who opens the
	// project in the editor, and no one commits it.
	String web_types_path = "res://.godot/html_ui/web-types.json";
	// html-data.json and css-data.json (VS Code's custom data) beside it.
	bool write_custom_data = false;
	// Add the Web-Types file to the `web-types` field of res://package.json, making the file if the project has none.
	bool link_package_json = false;
	// What the file says made it; the engine's version (4.8.0) when empty.
	String version;
};

struct LangIdeResult {
	Error error = OK;
	String message; // What went wrong, or a line saying what was done.
	Vector<String> written; // Files whose text changed.
	Vector<String> unchanged; // Files that already had this text (and so were not touched, which keeps an IDE from re-reading them).
};

// Makes the files other editors read from the dialect (lang_dialect.h), and the package.json link Rider needs.
class LangIdeFiles {
public:
	// The engine's version as major.minor.patch.
	static String get_engine_version();

	static LangIdeResult generate(const Ref<ProjectIndexSnapshot> &p_snapshot, const LangIdeOptions &p_options);

	// Writes the text unless the file already has exactly it.
	static Error write_if_changed(const String &p_path, const String &p_text, bool &r_changed);
	// p_package_text with p_web_types_path (relative to the package.json, `./.godot/html_ui/web-types.json`) in its `web-types` field,
	// everything else as it was. An empty p_package_text starts a new package.json named p_project_name.
	static Error link_web_types(const String &p_package_text, const String &p_web_types_path, const String &p_project_name, String &r_text, String &r_error);
};

} // namespace HtmlUI
