/**************************************************************************/
/*  lang_ide_files.cpp                                                    */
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

#include "lang_ide_files.h"

#include "core/config/engine.h"
#include "core/config/project_settings.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/json.h"

namespace HtmlUI {

String LangIdeFiles::get_engine_version() {
	const Dictionary info = Engine::get_singleton()->get_version_info();
	return vformat("%d.%d.%d", int(info.get("major", 0)), int(info.get("minor", 0)), int(info.get("patch", 0)));
}

Error LangIdeFiles::write_if_changed(const String &p_path, const String &p_text, bool &r_changed) {
	r_changed = false;
	if (FileAccess::exists(p_path)) {
		Error err = OK;
		Ref<FileAccess> existing = FileAccess::open(p_path, FileAccess::READ, &err);
		if (existing.is_valid() && existing->get_as_text() == p_text) {
			return OK;
		}
	}
	const Error dir_err = DirAccess::make_dir_recursive_absolute(p_path.get_base_dir());
	if (dir_err != OK) {
		return dir_err;
	}
	Error err = OK;
	Ref<FileAccess> file = FileAccess::open(p_path, FileAccess::WRITE, &err);
	if (file.is_null()) {
		return err == OK ? ERR_CANT_CREATE : err;
	}
	file->store_string(p_text);
	r_changed = true;
	return OK;
}

Error LangIdeFiles::link_web_types(const String &p_package_text, const String &p_web_types_path, const String &p_project_name, String &r_text, String &r_error) {
	Dictionary package;
	if (p_package_text.strip_edges().is_empty()) {
		String name;
		const String lower = p_project_name.to_lower();
		for (int i = 0; i < lower.length(); i++) {
			const char32_t c = lower[i];
			name += ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')) ? String::chr(c) : String("-");
		}
		while (name.begins_with("-")) {
			name = name.substr(1);
		}
		while (name.ends_with("-")) {
			name = name.substr(0, name.length() - 1);
		}
		package["name"] = name.is_empty() ? String("godot-project") : name;
		package["private"] = true;
	} else {
		Ref<JSON> json;
		json.instantiate();
		if (json->parse(p_package_text) != OK || json->get_data().get_type() != Variant::DICTIONARY) {
			r_error = "package.json is not a JSON object, so it was left as it is.";
			return ERR_PARSE_ERROR;
		}
		package = json->get_data();
	}

	Array paths;
	if (package.has("web-types")) {
		const Variant existing = package["web-types"];
		if (existing.get_type() == Variant::STRING) {
			paths.push_back(existing);
		} else if (existing.get_type() == Variant::ARRAY) {
			paths = Array(existing).duplicate();
		} else {
			r_error = "The \"web-types\" field of package.json is neither a string nor a list, so it was left as it is.";
			return ERR_PARSE_ERROR;
		}
	}
	const String wanted = p_web_types_path.begins_with("./") ? p_web_types_path.substr(2) : p_web_types_path;
	bool present = false;
	for (const Variant &v : paths) {
		const String have = String(v).begins_with("./") ? String(v).substr(2) : String(v);
		present = present || have == wanted;
	}
	if (!present) {
		paths.push_back("./" + wanted);
	}
	package["web-types"] = paths;
	// Insertion order is kept (sort_keys off), so a package.json that was already there keeps the order its owner gave it.
	r_text = JSON::stringify(package, "  ", false) + "\n";
	return OK;
}

LangIdeResult LangIdeFiles::generate(const Ref<ProjectIndexSnapshot> &p_snapshot, const LangIdeOptions &p_options) {
	LangIdeResult result;
	const LangDialect dialect = LangDialect::build(p_snapshot);

	LangWebTypesOptions web_types_options;
	web_types_options.version = p_options.version.is_empty() ? get_engine_version() : p_options.version;
	web_types_options.folder = p_options.web_types_path.get_base_dir();

	struct Output {
		String path;
		String text;
	};
	Vector<Output> outputs;
	outputs.push_back({ p_options.web_types_path, LangWebTypes::generate_web_types(dialect, web_types_options) });
	if (p_options.write_custom_data) {
		const String folder = p_options.web_types_path.get_base_dir();
		outputs.push_back({ folder.path_join("html-data.json"), LangWebTypes::generate_html_custom_data(dialect) });
		outputs.push_back({ folder.path_join("css-data.json"), LangWebTypes::generate_css_custom_data(dialect) });
	}
	for (const Output &o : outputs) {
		bool changed = false;
		const Error err = write_if_changed(o.path, o.text, changed);
		if (err != OK) {
			result.error = err;
			result.message = vformat("Could not write %s (%s).", o.path, error_names[err]);
			return result;
		}
		(changed ? result.written : result.unchanged).push_back(o.path);
	}

	if (p_options.link_package_json) {
		if (!p_options.web_types_path.begins_with("res://")) {
			result.error = ERR_INVALID_PARAMETER;
			result.message = "package.json can only link a Web-Types file that is inside the project.";
			return result;
		}
		const String package_path = "res://package.json";
		String existing;
		if (FileAccess::exists(package_path)) {
			existing = FileAccess::get_file_as_string(package_path);
		}
		String text;
		String error_text;
		const String project_name = GLOBAL_GET("application/config/name");
		const Error link_err = link_web_types(existing, "./" + LangWebTypes::project_relative(p_options.web_types_path), project_name, text, error_text);
		if (link_err != OK) {
			result.error = link_err;
			result.message = error_text;
			return result;
		}
		bool changed = false;
		const Error err = write_if_changed(package_path, text, changed);
		if (err != OK) {
			result.error = err;
			result.message = vformat("Could not write %s (%s).", package_path, error_names[err]);
			return result;
		}
		(changed ? result.written : result.unchanged).push_back(package_path);
	}
	result.message = vformat("%d file(s) written, %d already up to date.", result.written.size(), result.unchanged.size());
	return result;
}

} // namespace HtmlUI
