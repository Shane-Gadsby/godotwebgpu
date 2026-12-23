/**************************************************************************/
/*  dialogue_check.cpp                                                    */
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

#include "dialogue_check.h"

#include "dialogue_resource.h"

#include "core/config/project_settings.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/json.h"
#include "core/os/os.h"

static bool _is_dialogue_file(const String &p_path) {
	const String ext = p_path.get_extension().to_lower();
	return ext == "talk" || ext == "cast";
}

void DialogueCheck::collect_files(const String &p_path, Vector<String> &r_files) {
	if (_is_dialogue_file(p_path) && FileAccess::exists(p_path)) {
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
	String name = dir->get_next();
	while (!name.is_empty()) {
		if (!name.begins_with(".")) {
			if (dir->current_is_dir()) {
				folders.push_back(name);
			} else if (_is_dialogue_file(name)) {
				files.push_back(name);
			}
		}
		name = dir->get_next();
	}
	dir->list_dir_end();
	files.sort();
	folders.sort();
	for (const String &f : files) {
		r_files.push_back(p_path.path_join(f));
	}
	for (const String &f : folders) {
		collect_files(p_path.path_join(f), r_files);
	}
}

Vector<DialogueCheck::Problem> DialogueCheck::check(const Options &p_options, int *r_files) {
	Vector<String> files;
	if (p_options.paths.is_empty()) {
		collect_files("res://", files);
	} else {
		for (const String &p : p_options.paths) {
			collect_files(p, files);
		}
	}
	Vector<Problem> out;
	for (const String &path : files) {
		Ref<DialogueResource> res;
		res.instantiate();
		res->set_path_cache(path);
		if (res->load_file(path) != OK) {
			Problem pr;
			pr.file = path;
			pr.severity = "error";
			pr.code = "file.read";
			pr.message = "The file could not be read.";
			out.push_back(pr);
			continue;
		}
		const Array problems = res->get_problems(true);
		for (int i = 0; i < problems.size(); i++) {
			const Dictionary d = problems[i];
			Problem pr;
			pr.file = path;
			pr.line = d["line"];
			pr.column = d["column"];
			pr.severity = d["severity"];
			pr.code = d["code"];
			pr.message = d["message"];
			if (pr.severity == "info" && !p_options.all) {
				continue;
			}
			out.push_back(pr);
		}
	}
	if (r_files) {
		*r_files = files.size();
	}
	return out;
}

int DialogueCheck::count_severity(const Vector<Problem> &p_problems, const String &p_severity) {
	int n = 0;
	for (const Problem &p : p_problems) {
		if (p.severity == p_severity) {
			n++;
		}
	}
	return n;
}

String DialogueCheck::format_text(const Vector<Problem> &p_problems, int p_files) {
	String out;
	for (const Problem &p : p_problems) {
		String where = p.file;
		if (p.line > 0) {
			where += ":" + itos(p.line) + ":" + itos(MAX(p.column, 1));
		}
		out += where + ": " + p.severity + ": " + p.message + " [" + p.code + "]\n";
	}
	out += vformat("%d file(s) checked: %d error(s), %d warning(s).\n", p_files, count_severity(p_problems, "error"), count_severity(p_problems, "warning"));
	return out;
}

String DialogueCheck::format_json(const Vector<Problem> &p_problems, int p_files) {
	Array list;
	for (const Problem &p : p_problems) {
		Dictionary d;
		d["file"] = p.file;
		d["line"] = p.line;
		d["column"] = p.column;
		d["severity"] = p.severity;
		d["code"] = p.code;
		d["message"] = p.message;
		list.push_back(d);
	}
	Dictionary root;
	root["files"] = p_files;
	root["errors"] = count_severity(p_problems, "error");
	root["warnings"] = count_severity(p_problems, "warning");
	root["problems"] = list;
	return JSON::stringify(root, "  ");
}

int DialogueCheck::run(const List<String> &p_args) {
	Options options;
	bool seen = false;
	for (const List<String>::Element *E = p_args.front(); E; E = E->next()) {
		const String &arg = E->get();
		if (!seen) {
			seen = arg == "--dialogue-check";
			continue;
		}
		if (arg == "--strict") {
			options.strict = true;
		} else if (arg == "--all") {
			options.all = true;
		} else if (arg == "--json") {
			options.json = true;
		} else if (arg == "--path" && E->next()) {
			E = E->next(); // the project, which the engine has read already
		} else if (!arg.begins_with("-")) {
			options.paths.push_back(arg);
		}
	}
	if (options.paths.is_empty() && ProjectSettings::get_singleton()->get_resource_path().is_empty()) {
		OS::get_singleton()->printerr("--dialogue-check works on a Godot project: run it in the project's folder, add --path <project>, or give the files or folders to check.\n");
		return 1;
	}
	int files = 0;
	const Vector<Problem> problems = check(options, &files);
	if (options.json) {
		OS::get_singleton()->print("%s\n", format_json(problems, files).utf8().get_data());
	} else {
		OS::get_singleton()->print("%s", format_text(problems, files).utf8().get_data());
	}
	const bool failed = count_severity(problems, "error") > 0 || (options.strict && count_severity(problems, "warning") > 0);
	return failed ? 1 : 0;
}

const char *DialogueCheck::get_help() {
	return "Check the .talk and .cast files of the project given by --path (or the files and folders after it) and say what is wrong as file:line:column: severity: message [code]: syntax errors, jumps to nodes that do not exist, speakers nobody declared, lines without an ID or sharing one, nodes nothing leads to, empty nodes, and expressions that do not parse. Exit code 1 when there is an error (--strict: or a warning) or the command line is wrong (that message is on standard error); 0 otherwise. Add --json for machine-readable output and --all for the information messages too.\n";
}
