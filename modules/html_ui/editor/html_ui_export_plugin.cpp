/**************************************************************************/
/*  html_ui_export_plugin.cpp                                             */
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

#ifdef TOOLS_ENABLED

#include "html_ui_export_plugin.h"

#include "core/config/project_settings.h"
#include "core/io/file_access.h"

void HtmlUIExportPlugin::_export_begin(const HashSet<String> &p_features, bool p_debug, const String &p_path, int p_flags) {
	added.clear();
	mode = GLOBAL_GET("html_ui/export/svg_files");
}

static bool is_path_delimiter(char32_t c) {
	return c == '"' || c == '\'' || c == '(' || c == ')' || c == '=' || c == ',' || c == '<' || c == '>' || c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == ';' || c == '{' || c == '}';
}

void HtmlUIExportPlugin::find_svg_references(const String &p_text, const String &p_base_dir, Vector<String> &r_paths) {
	const String lower = p_text.to_lower();
	int from = 0;
	while (true) {
		int at = lower.find(".svg", from);
		if (at < 0) {
			break;
		}
		from = at + 4;
		// What follows must end the name: a quote, a parenthesis, a fragment, a query or white space, not `.svgz` or `.svgfoo`.
		if (from < lower.length() && !is_path_delimiter(lower[from]) && lower[from] != '#' && lower[from] != '?' && lower[from] != '/') {
			continue;
		}
		int start = at;
		while (start > 0 && !is_path_delimiter(p_text[start - 1])) {
			start--;
		}
		String ref = p_text.substr(start, from - start).strip_edges();
		if (ref.is_empty() || ref.begins_with("data:") || ref.begins_with("http:") || ref.begins_with("https:") || ref.begins_with("#")) {
			continue;
		}
		String path = ref;
		if (!path.contains("://")) {
			path = path.begins_with("/") ? "res://" + path.substr(1) : p_base_dir.path_join(path);
		}
		path = path.simplify_path();
		if (path.contains("://") && FileAccess::exists(path) && !r_paths.has(path)) {
			r_paths.push_back(path);
		}
	}
}

void HtmlUIExportPlugin::_export_file(const String &p_path, const String &p_type, const HashSet<String> &p_features) {
	if (mode == 2) {
		return;
	}
	Vector<String> svgs;
	if (p_path.get_extension().to_lower() == "svg") {
		if (mode == 1) {
			svgs.push_back(p_path);
		}
	} else if (mode == 0) {
		const String ext = p_path.get_extension().to_lower();
		if (ext != "html" && ext != "css") {
			return;
		}
		find_svg_references(FileAccess::get_file_as_string(p_path), p_path.get_base_dir(), svgs);
	}
	for (const String &svg : svgs) {
		if (added.has(svg)) {
			continue;
		}
		added.insert(svg);
		const Vector<uint8_t> bytes = FileAccess::get_file_as_bytes(svg);
		if (!bytes.is_empty()) {
			add_file(svg, bytes, false); // the file itself: the import's texture stays where it is, the source goes in beside it
		}
	}
}

#endif // TOOLS_ENABLED
