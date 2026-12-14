/**************************************************************************/
/*  lang_web_types.h                                                      */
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

#include "lang_dialect.h"

namespace HtmlUI {

struct LangWebTypesOptions {
	String name = "godot-html-ui"; // The library's name in the file.
	String version = "1.0.0"; // The engine's version, so the file says what made it.
	// The folder the file is written to, as res://, because a component's `source` is the path to its template from there. A file
	// outside the project (or standard output) has no such path, and the components are listed without it.
	String folder = "res://.godot/html_ui";
};

// The dialect (lang_dialect.h) in the formats other editors read:
// - web-types.json (JetBrains' Web-Types, which Rider, WebStorm and the other JetBrains IDEs read: html elements and attributes,
//   css properties and pseudo-classes and pseudo-elements). It is linked from a package.json `web-types` field.
// - HTML and CSS custom data (VS Code's format, read by VS Code and any editor built on vscode-html-languageservice and
//   vscode-css-languageservice), through the `html.customData` and `css.customData` settings.
// All three are plain JSON with sorted keys, so the same project makes the same bytes.
class LangWebTypes {
public:
	static String generate_web_types(const LangDialect &p_dialect, const LangWebTypesOptions &p_options = LangWebTypesOptions());
	static String generate_html_custom_data(const LangDialect &p_dialect);
	static String generate_css_custom_data(const LangDialect &p_dialect);

	// A res:// path as a path from the project folder (`res://components/a.html` is `components/a.html`).
	static String project_relative(const String &p_res_path);
};

} // namespace HtmlUI
