/**************************************************************************/
/*  lang_cli.cpp                                                          */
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

#include "lang_cli.h"

#include "core/config/project_settings.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/os/os.h"

namespace HtmlUI {

static void collect(const String &p_dir, Vector<String> &r_files) {
	Ref<DirAccess> dir = DirAccess::open(p_dir);
	if (dir.is_null()) {
		return;
	}
	if (dir->file_exists(".gdignore")) {
		return;
	}
	Vector<String> folders;
	Vector<String> files;
	dir->list_dir_begin();
	for (String name = dir->get_next(); !name.is_empty(); name = dir->get_next()) {
		if (name.begins_with(".")) {
			continue;
		}
		if (dir->current_is_dir()) {
			folders.push_back(name);
		} else if (ProjectIndex::is_indexed_path(name)) {
			files.push_back(name);
		}
	}
	dir->list_dir_end();
	// Sorted, so the same project always indexes in the same order.
	folders.sort();
	files.sort();
	for (const String &f : files) {
		r_files.push_back(p_dir.path_join(f));
	}
	for (const String &f : folders) {
		collect(p_dir.path_join(f), r_files);
	}
}

Ref<ProjectIndexSnapshot> LangCli::index_project(const String &p_root) {
	Ref<ProjectIndex> index;
	index.instantiate();
	ProjectIndexConfig config;
	if (ProjectSettings::get_singleton() && ProjectSettings::get_singleton()->has_setting("html_ui/components/folder")) {
		config.components_folder = ProjectSettings::get_singleton()->get_setting("html_ui/components/folder");
	}
	index->set_config(config);

	Vector<String> files;
	collect(p_root, files);
	Vector<Ref<LangDocument>> documents;
	for (const String &path : files) {
		Error err = OK;
		const String text = FileAccess::get_file_as_string(path, &err);
		if (err == OK) {
			documents.push_back(LangDocument::analyse(path, text));
		}
	}
	index->update_documents(documents);
	return index->get_snapshot();
}

int LangCli::run_web_types(const List<String> &p_args) {
	String out;
	bool custom_data = false;
	bool package_json = false;
	for (const List<String>::Element *E = p_args.front(); E; E = E->next()) {
		const String &arg = E->get();
		if (arg == "--html-ui-web-types") {
			if (!E->next() || (E->next()->get().begins_with("-") && E->next()->get() != "-")) {
				OS::get_singleton()->print("--html-ui-web-types needs the file to write, or - for standard output.\n");
				return 2;
			}
			out = E->next()->get();
		} else if (arg == "--html-ui-custom-data") {
			custom_data = true;
		} else if (arg == "--html-ui-package-json") {
			package_json = true;
		}
	}
	if (out.is_empty()) {
		OS::get_singleton()->print("--html-ui-web-types needs the file to write, or - for standard output.\n");
		return 2;
	}
	if (ProjectSettings::get_singleton()->get_resource_path().is_empty()) {
		OS::get_singleton()->print("--html-ui-web-types needs a project: add --path <folder with project.godot>.\n");
		return 2;
	}

	const Ref<ProjectIndexSnapshot> snapshot = index_project();
	if (out == "-") {
		const String text = LangWebTypes::generate_web_types(LangDialect::build(snapshot), LangWebTypesOptions{ "godot-html-ui", LangIdeFiles::get_engine_version(), String() });
		OS::get_singleton()->print("%s", text.utf8().get_data());
		return 0;
	}

	LangIdeOptions options;
	// A path inside the project becomes res://, which is what package.json is linked from.
	options.web_types_path = ProjectSettings::get_singleton()->localize_path(out.is_absolute_path() ? out : OS::get_singleton()->get_cwd().path_join(out));
	options.write_custom_data = custom_data;
	options.link_package_json = package_json;
	const LangIdeResult result = LangIdeFiles::generate(snapshot, options);
	if (result.error != OK) {
		OS::get_singleton()->print("%s\n", result.message.utf8().get_data());
		return 1;
	}
	for (const String &path : result.written) {
		OS::get_singleton()->print("wrote %s\n", path.utf8().get_data());
	}
	for (const String &path : result.unchanged) {
		OS::get_singleton()->print("up to date %s\n", path.utf8().get_data());
	}
	return 0;
}

namespace {

String absolute_path(const String &p_path) {
	if (p_path.is_absolute_path()) {
		return p_path.simplify_path();
	}
	Ref<DirAccess> dir = DirAccess::create(DirAccess::ACCESS_FILESYSTEM);
	return dir->get_current_dir().path_join(p_path).simplify_path();
}

void collect_format_files(const String &p_path, Vector<String> &r_files) {
	if (FileAccess::exists(p_path)) {
		r_files.push_back(p_path);
		return;
	}
	Ref<DirAccess> dir = DirAccess::open(p_path);
	if (dir.is_null()) {
		return;
	}
	Vector<String> folders;
	Vector<String> files;
	dir->list_dir_begin();
	for (String name = dir->get_next(); !name.is_empty(); name = dir->get_next()) {
		if (name.begins_with(".")) {
			continue; // `.godot`, `.git`.
		}
		if (dir->current_is_dir()) {
			folders.push_back(name);
		} else {
			const String ext = name.get_extension().to_lower();
			if (ext == "html" || ext == "htm" || ext == "css") {
				files.push_back(name);
			}
		}
	}
	dir->list_dir_end();
	folders.sort();
	files.sort();
	for (const String &f : files) {
		r_files.push_back(p_path.path_join(f));
	}
	for (const String &f : folders) {
		collect_format_files(p_path.path_join(f), r_files);
	}
}

String read_stdin() {
	Vector<uint8_t> bytes;
	for (;;) {
		const PackedByteArray chunk = OS::get_singleton()->get_stdin_buffer(65536);
		if (chunk.is_empty()) {
			break;
		}
		bytes.append_array(chunk);
	}
	return String::utf8(reinterpret_cast<const char *>(bytes.ptr()), bytes.size());
}

// The lines that differ, from the first to the last, with a line of context either side: not a full diff, but enough to see what
// --check found.
String change_summary(const String &p_before, const String &p_after, const String &p_path) {
	const Vector<String> a = p_before.split("\n");
	const Vector<String> b = p_after.split("\n");
	int head = 0;
	while (head < a.size() && head < b.size() && a[head] == b[head]) {
		head++;
	}
	int tail = 0;
	while (tail < a.size() - head && tail < b.size() - head && a[a.size() - 1 - tail] == b[b.size() - 1 - tail]) {
		tail++;
	}
	const int from = MAX(head - 1, 0);
	String out = vformat("--- %s\n+++ %s (formatted)\n@@ line %d @@\n", p_path, p_path, from + 1);
	if (from < head) {
		out += " " + a[from] + "\n";
	}
	for (int i = head; i < a.size() - tail; i++) {
		out += "-" + a[i] + "\n";
	}
	for (int i = head; i < b.size() - tail; i++) {
		out += "+" + b[i] + "\n";
	}
	if (a.size() - tail < a.size()) {
		out += " " + a[a.size() - tail] + "\n";
	}
	return out;
}

} // namespace

int LangCli::run_format(const List<String> &p_args) {
	bool check = false;
	bool diff = false;
	bool use_stdin = false;
	String stdin_path;
	Vector<Vector2i> ranges;
	HashMap<String, String> settings;
	String indent_style;
	int indent_size = 0;
	Vector<String> paths;

	bool ours = false;
	for (const List<String>::Element *E = p_args.front(); E; E = E->next()) {
		const String &arg = E->get();
		if (!ours) {
			ours = arg == "--html-format";
			continue;
		}
		if (arg == "--check") {
			check = true;
		} else if (arg == "--diff") {
			diff = true;
		} else if (arg == "--stdin") {
			use_stdin = true;
		} else if (arg == "--stdin-path" && E->next()) {
			E = E->next();
			stdin_path = E->get();
		} else if (arg == "--range" && E->next()) {
			E = E->next();
			const String range = E->get();
			const int first = range.get_slicec(':', 0).to_int();
			const int last = range.contains_char(':') ? range.get_slicec(':', 1).to_int() : first;
			if (first < 1 || last < first) {
				OS::get_singleton()->printerr("--range %s: expected <first line>:<last line>, from 1.\n", range.utf8().get_data());
				return 2;
			}
			ranges.push_back(Vector2i(first, last));
		} else if (arg == "--setting" && E->next()) {
			E = E->next();
			const String setting = E->get();
			if (!setting.contains_char('=')) {
				OS::get_singleton()->printerr("--setting %s: expected <key>=<value>.\n", setting.utf8().get_data());
				return 2;
			}
			settings[setting.get_slicec('=', 0).strip_edges()] = setting.substr(setting.find_char('=') + 1).strip_edges();
		} else if (arg == "--indent-style" && E->next()) {
			E = E->next();
			indent_style = E->get();
		} else if (arg == "--indent-size" && E->next()) {
			E = E->next();
			indent_size = E->get().to_int();
		} else if (!arg.begins_with("-")) {
			paths.push_back(arg);
		}
	}

	auto options_for = [&](const String &p_path) {
		LangFormatOptions defaults;
		for (const KeyValue<String, String> &kv : settings) {
			if (!lang_format_set_option(defaults, kv.key, kv.value)) {
				OS::get_singleton()->printerr("--setting %s: not a setting of the HTML and CSS formatter.\n", kv.key.utf8().get_data());
			}
		}
		LangFormatOptions options = lang_format_options_for_path(p_path, defaults);
		if (indent_size > 0) {
			options.tab_width = indent_size;
			if (options.indent != "\t") {
				options.indent = String(" ").repeat(indent_size);
			}
		}
		if (indent_style == "tab") {
			options.indent = "\t";
		} else if (indent_style == "space") {
			options.indent = String(" ").repeat(indent_size > 0 ? indent_size : MAX(options.tab_width, 1));
		}
		return options;
	};

	if (use_stdin) {
		const String path = stdin_path.is_empty() ? String("stdin.html") : absolute_path(stdin_path);
		const Ref<LangDocument> doc = LangDocument::analyse(path, read_stdin());
		const LangFormatResult result = lang_format(**doc, options_for(path), ranges);
		if (result.error != OK) {
			OS::get_singleton()->printerr("%s:%d: %s\n", path.utf8().get_data(), result.line, result.message.utf8().get_data());
			return 1;
		}
		OS::get_singleton()->print("%s", result.text.utf8().get_data());
		return 0;
	}
	if (paths.is_empty()) {
		OS::get_singleton()->printerr("Usage: godot --headless --html-format [--check [--diff]] [--setting <key>=<value>]... [--indent-style tab|space] [--indent-size <n>] [--stdin [--stdin-path <path>] [--range <first>:<last>]...] <files or folders>\n");
		return 2;
	}

	Vector<String> files;
	for (const String &path : paths) {
		collect_format_files(absolute_path(path), files);
	}
	int errors = 0;
	int changed = 0;
	for (const String &file : files) {
		Error err = OK;
		const String source = FileAccess::get_file_as_string(file, &err);
		if (err != OK) {
			OS::get_singleton()->printerr("%s: cannot read the file.\n", file.utf8().get_data());
			errors++;
			continue;
		}
		const Ref<LangDocument> doc = LangDocument::analyse(file, source);
		const LangFormatResult result = lang_format(**doc, options_for(file));
		if (result.error != OK) {
			OS::get_singleton()->printerr("%s:%d: %s\n", file.utf8().get_data(), result.line, result.message.utf8().get_data());
			errors++;
			continue;
		}
		if (!result.changed) {
			continue;
		}
		changed++;
		if (check) {
			OS::get_singleton()->print("Would reformat %s\n", file.utf8().get_data());
			if (diff) {
				OS::get_singleton()->print("%s", change_summary(source, result.text, file).utf8().get_data());
			}
			continue;
		}
		Ref<FileAccess> f = FileAccess::open(file, FileAccess::WRITE, &err);
		if (f.is_null()) {
			OS::get_singleton()->printerr("%s: cannot write the file.\n", file.utf8().get_data());
			errors++;
			continue;
		}
		f->store_string(result.text);
		OS::get_singleton()->print("Formatted %s\n", file.utf8().get_data());
	}
	OS::get_singleton()->print("%d file(s) checked, %d %s, %d error(s).\n", (int)files.size(), changed, check ? "would change" : "changed", errors);
	return (errors > 0 || (check && changed > 0)) ? 1 : 0;
}

const char *LangCli::get_format_help() {
	return "Format the .html, .htm and .css files and folders in <paths> in place, as the editor's Reformat Code does (JetBrains Rider's default HTML and CSS style, with indentation from .editorconfig). Add --check to only report what would change (--diff to show it; the exit code is 1 when anything would), --setting <key>=<value> for a style setting (.editorconfig's spelling, below .editorconfig), --indent-style tab|space and --indent-size <n> to override .editorconfig, or --stdin [--stdin-path <path>] [--range <first>:<last>] to format standard input (or only those lines of it) to standard output.\n";
}

const char *LangCli::get_web_types_help() {
	return "Write the Web-Types file that teaches Rider, WebStorm and the other JetBrains IDEs the HTML UI dialect (the bind: and on: attributes, godot-* elements, -godot-* properties and pseudo-classes, and the project's components), read from the project given by --path. - writes it to standard output. Add --html-ui-custom-data for VS Code's custom data files beside it, and --html-ui-package-json to link it from res://package.json.\n";
}

} // namespace HtmlUI
