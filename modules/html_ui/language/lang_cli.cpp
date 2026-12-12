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
		const String text = LangWebTypes::generate_web_types(LangDialect::build(snapshot), LangWebTypesOptions{ "godot-html-ui", LangIdeFiles::get_engine_version() });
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

const char *LangCli::get_web_types_help() {
	return "Write the Web-Types file that teaches Rider, WebStorm and the other JetBrains IDEs the HTML UI dialect (the bind: and on: attributes, godot-* elements, -godot-* properties and pseudo-classes, and the project's components), read from the project given by --path. - writes it to standard output. Add --html-ui-custom-data for VS Code's custom data files beside it, and --html-ui-package-json to link it from res://package.json.\n";
}

} // namespace HtmlUI
