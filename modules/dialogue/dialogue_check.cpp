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

#include "dialogue_diff.h"
#include "dialogue_fuzz.h"
#include "dialogue_localisation.h"
#include "dialogue_resource.h"
#include "dialogue_voice_bank.h"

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

// The checker itself is a tool (SCsub): a template keeps collect_files() above, which DialogueLocalisation uses, and nothing below.
#if defined(TOOLS_ENABLED) || defined(TESTS_ENABLED)

Vector<DialogueCheck::Problem> DialogueCheck::check(const Options &p_options, int *r_files, int *r_ids_added, Dictionary *r_fuzz) {
	Vector<String> files;
	if (p_options.paths.is_empty()) {
		collect_files("res://", files);
	} else {
		for (const String &p : p_options.paths) {
			collect_files(p, files);
		}
	}
	Vector<Problem> out;
	if (p_options.fill_ids) {
		PackedStringArray talk_files;
		for (const String &f : files) {
			talk_files.push_back(f);
		}
		const int added = DialogueLocalisation::fill_line_ids(talk_files);
		if (r_ids_added) {
			*r_ids_added = added;
		}
	}
	Ref<DialogueVoiceBank> bank;
	PackedStringArray locales;
	for (const String &l : p_options.locales) {
		locales.push_back(l);
	}
	if (p_options.missing_audio) {
		bank.instantiate();
		if (!p_options.voice_folder.is_empty()) {
			bank->set_folder(p_options.voice_folder);
		}
		if (!DirAccess::dir_exists_absolute(bank->get_folder())) {
			Problem pr;
			pr.file = "(project)";
			pr.severity = "warning";
			pr.code = "voice.none";
			pr.message = "There is no voice folder `" + bank->get_folder() + "`: give one with --voice-folder, or set `dialogue/voice/folder`.";
			out.push_back(pr);
			bank.unref();
		}
	}
	if (p_options.missing_translations && locales.is_empty() && DialogueLocalisation::get_translation_locales().is_empty()) {
		Problem pr;
		pr.file = "(project)";
		pr.severity = "warning";
		pr.code = "translation.none";
		pr.message = "The project has no translations to check against (`internationalization/locale/translations`): give the locales with --locales.";
		out.push_back(pr);
	}
	HashMap<String, String> id_owner; // line ID -> `file:line`, to find one used in two files
	Array fuzz_targets;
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
		if (path.get_extension().to_lower() != "talk") {
			continue;
		}
		if (p_options.fuzz_runs > 0) {
			fuzz_targets.push_back(res);
		}
		// An ID is a key for the whole project: a translation or a recording is found by it alone.
		Vector<DialogueTalk::Stmt *> keyed = res->get_tree().find_all(DialogueTalk::ST_LINE);
		keyed.append_array(res->get_tree().find_all(DialogueTalk::ST_CHOICE));
		for (const DialogueTalk::Stmt *s : keyed) {
			const String id = s->get_tag("id");
			if (id.is_empty()) {
				continue;
			}
			HashMap<String, String>::Iterator it = id_owner.find(id);
			if (it && !it->value.begins_with(path + ":")) {
				Problem pr;
				pr.file = path;
				pr.line = s->line;
				pr.column = s->column;
				pr.severity = "error";
				pr.code = "line.id_duplicate_file";
				pr.message = "The ID `" + id + "` is also used at " + it->value + ". A translation or a recording is found by the ID alone, so each line of the project needs its own.";
				out.push_back(pr);
			} else if (!it) {
				id_owner[id] = path + ":" + itos(s->line);
			}
		}
		const bool voice = p_options.missing_audio && bank.is_valid();
		if (p_options.missing_translations || voice) {
			const Array found = DialogueLocalisation::get_file_problems(res, path, "warning", locales, p_options.missing_translations, voice, bank, p_options.include_choices);
			for (int i = 0; i < found.size(); i++) {
				const Dictionary d = found[i];
				Problem pr;
				pr.file = path;
				pr.line = d["line"];
				pr.column = d["column"];
				pr.severity = d["severity"];
				pr.code = d["code"];
				pr.message = d["message"];
				out.push_back(pr);
			}
		}
	}
	if (p_options.fuzz_runs > 0) {
		Ref<DialogueFuzzer> fuzzer;
		fuzzer.instantiate();
		fuzzer->set_runs(p_options.fuzz_runs);
		fuzzer->set_seed(p_options.fuzz_seed);
		fuzzer->set_max_steps(p_options.fuzz_steps);
		PackedStringArray entries;
		for (const String &e : p_options.fuzz_entries) {
			entries.push_back(e);
		}
		fuzzer->set_entries(entries);
		const Dictionary report = fuzzer->fuzz(fuzz_targets);
		for (const DialogueFuzzer::Finding &f : fuzzer->get_finding_list()) {
			if (f.severity == "info" && !p_options.all) {
				continue;
			}
			Problem pr;
			pr.file = f.file;
			pr.line = f.line;
			pr.column = f.column;
			pr.severity = f.severity;
			pr.code = f.code;
			pr.message = f.message + (f.count > 1 ? vformat(" (%d times)", f.count) : String());
			out.push_back(pr);
		}
		if (r_fuzz) {
			*r_fuzz = report;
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

String DialogueCheck::format_fuzz_summary(const Dictionary &p_report) {
	String out = vformat("Fuzzed %d entry point(s), %d run(s) each (%d in all, %d steps), seed %d.\n", int(p_report.get("entry_points", 0)), int(p_report.get("runs_per_entry", 0)), int(p_report.get("runs", 0)), int(p_report.get("steps", 0)), int64_t(p_report.get("seed", 0)));
	const Array files = p_report.get("files", Array());
	for (int i = 0; i < files.size(); i++) {
		const Dictionary f = files[i];
		out += vformat("%s: lines reached %d/%d, choices taken %d/%d, conditions both true and false %d/%d\n", String(f["file"]), int(f["lines_reached"]), int(f["lines_total"]), int(f["choices_taken"]), int(f["choices_total"]), int(f["conditions_both"]), int(f["conditions_total"]));
	}
	return out;
}

String DialogueCheck::format_json(const Vector<Problem> &p_problems, int p_files, const Dictionary &p_fuzz) {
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
	if (!p_fuzz.is_empty()) {
		Dictionary fuzz = p_fuzz.duplicate();
		fuzz.erase("findings"); // they are in `problems`
		root["fuzz"] = fuzz;
	}
	return JSON::stringify(root, "  ");
}

int DialogueCheck::run(const List<String> &p_args) {
	if (p_args.find("--dialogue-diff")) {
		return DialogueDiff::run(p_args); // task 767: the same entry in main.cpp serves both
	}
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
		} else if (arg == "--fill-ids") {
			options.fill_ids = true;
		} else if (arg == "--missing-translations") {
			options.missing_translations = true;
		} else if (arg == "--missing-audio") {
			options.missing_audio = true;
		} else if (arg == "--include-choices") {
			options.include_choices = true;
		} else if (arg == "--locales" && E->next()) {
			E = E->next();
			for (const String &l : E->get().split(",", false)) {
				options.locales.push_back(l.strip_edges());
			}
		} else if (arg == "--voice-folder" && E->next()) {
			E = E->next();
			options.voice_folder = E->get();
		} else if (arg == "--fuzz" && E->next()) {
			E = E->next();
			options.fuzz_runs = E->get().to_int();
			if (options.fuzz_runs < 1) {
				OS::get_singleton()->printerr("--fuzz needs a number of runs (1 or more).\n");
				return 1;
			}
		} else if (arg == "--fuzz-seed" && E->next()) {
			E = E->next();
			options.fuzz_seed = E->get().to_int();
		} else if (arg == "--fuzz-steps" && E->next()) {
			E = E->next();
			options.fuzz_steps = E->get().to_int();
		} else if (arg == "--fuzz-entries" && E->next()) {
			E = E->next();
			for (const String &n : E->get().split(",", false)) {
				options.fuzz_entries.push_back(n.strip_edges());
			}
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
	int ids_added = 0;
	Dictionary fuzz_report;
	const Vector<Problem> problems = check(options, &files, &ids_added, &fuzz_report);
	if (options.fill_ids && !options.json) {
		OS::get_singleton()->print("%d line ID(s) added.\n", ids_added);
	}
	if (options.json) {
		OS::get_singleton()->print("%s\n", format_json(problems, files, fuzz_report).utf8().get_data());
	} else {
		OS::get_singleton()->print("%s", format_text(problems, files).utf8().get_data());
		if (options.fuzz_runs > 0) {
			OS::get_singleton()->print("%s", format_fuzz_summary(fuzz_report).utf8().get_data());
		}
	}
	const bool failed = count_severity(problems, "error") > 0 || (options.strict && count_severity(problems, "warning") > 0);
	return failed ? 1 : 0;
}

const char *DialogueCheck::get_help() {
	return "Check the .talk and .cast files of the project given by --path (or the files and folders after it) and say what is wrong as file:line:column: severity: message [code]: syntax errors, jumps to nodes that do not exist, speakers nobody declared, lines without an ID or sharing one, nodes nothing leads to, empty nodes, and expressions that do not parse. Add --fill-ids to give every line and choice without an ID one and write the files back; --fuzz N to play every conversation N times from each entry point (`start` and every pool, or --fuzz-entries a,b) with made-up variable values and random choices, and report the lines and choices never reached, conditions never true or never false, dead ends, loops with no way out and runtime errors (--fuzz-seed S for a different run, --fuzz-steps N for the longest a run may go, --all for the information messages); --missing-translations and --missing-audio to list the lines the project's translations (or --locales de,fr) and the voice folder (--voice-folder, default dialogue/voice/folder; --include-choices for what the player says) lack. Exit code 1 when there is an error (--strict: or a warning) or the command line is wrong (that message is on standard error); 0 otherwise. Add --json for machine-readable output and --all for the information messages too.\n\nTo see what changed in the story between two versions of a file, use --dialogue-diff (see its own help).\n";
}

#endif // TOOLS_ENABLED || TESTS_ENABLED
