/**************************************************************************/
/*  lang_check.cpp                                                        */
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

#include "lang_check.h"

#include "../style/css_lint.h"
#include "../view/html_console.h"
#include "../view/html_element.h"
#include "../view/html_view.h"
#include "lang_cli.h"
#include "lang_problems.h"

#include "core/config/project_settings.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/json.h"
#include "core/os/os.h"
#include "core/string/translation_server.h"

namespace HtmlUI {

namespace {

String to_project_path(const String &p_path) {
	if (p_path.begins_with("res://") || p_path.begins_with("user://")) {
		return p_path.simplify_path();
	}
	String absolute = p_path;
	if (!p_path.is_absolute_path()) {
		Ref<DirAccess> dir = DirAccess::create(DirAccess::ACCESS_FILESYSTEM);
		absolute = dir->get_current_dir().path_join(p_path);
	}
	return ProjectSettings::get_singleton()->localize_path(absolute.simplify_path());
}

bool is_checked_extension(const String &p_name) {
	const String ext = p_name.get_extension().to_lower();
	return ext == "html" || ext == "htm" || ext == "css";
}

void collect_files(const String &p_path, Vector<String> &r_files) {
	if (FileAccess::exists(p_path)) {
		if (is_checked_extension(p_path) && !r_files.has(p_path)) {
			r_files.push_back(p_path);
		}
		return;
	}
	Ref<DirAccess> dir = DirAccess::open(p_path);
	if (dir.is_null() || dir->file_exists(".gdignore")) {
		return;
	}
	Vector<String> folders;
	Vector<String> files;
	dir->list_dir_begin();
	for (String name = dir->get_next(); !name.is_empty(); name = dir->get_next()) {
		if (name.begins_with(".")) {
			continue; // .godot, .git
		}
		if (dir->current_is_dir()) {
			folders.push_back(name);
		} else if (is_checked_extension(name)) {
			files.push_back(name);
		}
	}
	dir->list_dir_end();
	folders.sort();
	files.sort();
	for (const String &f : files) {
		r_files.push_back(p_path.path_join(f));
	}
	for (const String &f : folders) {
		collect_files(p_path.path_join(f), r_files);
	}
}

// The same problem found again (another size, another pass at the same place) is one problem with a count.
struct Collector {
	Vector<LangCheck::Problem> problems;
	HashMap<String, int> index;

	void add(const LangCheck::Problem &p_problem) {
		const String key = vformat("%s:%d:%d:%s:%s", p_problem.file, p_problem.line, p_problem.column, p_problem.severity, p_problem.message);
		HashMap<String, int>::Iterator it = index.find(key);
		if (it) {
			problems.write[it->value].count += p_problem.count;
			return;
		}
		index[key] = problems.size();
		problems.push_back(p_problem);
	}
	// The static pass says it first. A page problem at the same place is the same finding seen by the engine: it adds nothing, except that what
	// the engine really drops on a page is an error, whatever the editor's Problems call it.
	bool merge_page_problem(const LangCheck::Problem &p_page) {
		if (!p_page.context.is_empty() || p_page.line <= 0) {
			return false;
		}
		for (LangCheck::Problem &p : problems) {
			if (p.file != p_page.file || p.line != p_page.line || !p.context.is_empty()) {
				continue;
			}
			const bool same_place = p.column == p_page.column;
			const bool missing_file_twice = p.code.ends_with(".missing-file") && p_page.code == "page.console";
			// A web address the static pass named and the drawn page reports again: one line.
			const bool remote_file_twice = p.code.ends_with(".remote-file") && p_page.message.begins_with("remote-file:");
			if (same_place || missing_file_twice || remote_file_twice) {
				if (p_page.severity == "error" && p.severity != "error") {
					p.severity = "error";
				}
				return true;
			}
		}
		return false;
	}
};

void static_pass(const Vector<String> &p_files, const LangCheck::Options &p_options, const Ref<ProjectIndexSnapshot> &p_snapshot, Collector &r_out) {
	for (const String &file : p_files) {
		Error err = OK;
		const String text = FileAccess::get_file_as_string(file, &err);
		if (err != OK) {
			LangCheck::Problem p;
			p.file = file;
			p.severity = "error";
			p.code = "file.unreadable";
			p.message = "the file cannot be read. Check the path and the file's permissions.";
			r_out.add(p);
			continue;
		}
		const Ref<LangDocument> doc = LangDocument::analyse(file, text);
		for (const LangDiagnostic &d : lang_find_problems(**doc, p_snapshot.ptr())) {
			if (!p_options.all && (d.severity == SEVERITY_INFORMATION || d.severity == SEVERITY_HINT)) {
				continue;
			}
			LangCheck::Problem p;
			p.file = file;
			css_offset_to_line_column(text, MAX(d.range.begin, 0), p.line, p.column);
			p.code = d.code;
			p.message = d.message;
			const bool missing_file = d.code.ends_with(".missing-file");
			p.severity = d.severity == SEVERITY_ERROR || missing_file ? "error" : (d.severity == SEVERITY_WARNING ? "warning" : "info");
			r_out.add(p);
		}
	}
}

void add_location(LangCheck::Problem &r_problem, const Dictionary &p_location, const String &p_fallback_file) {
	r_problem.file = p_location.get("file", p_fallback_file);
	if (r_problem.file.is_empty()) {
		r_problem.file = p_fallback_file;
	}
	r_problem.line = p_location.get("line", 0);
	r_problem.column = p_location.get("column", 0);
}

void page_pass(const String &p_file, const Vector2i &p_size, const String &p_locale, const LangCheck::Options &p_options, Collector &r_out) {
	Error err = OK;
	const String source = FileAccess::get_file_as_string(p_file, &err);
	if (err != OK) {
		return; // the static pass said so
	}
	String context = vformat("%dx%d", p_size.x, p_size.y);
	if (!p_locale.is_empty()) {
		context += ", locale " + p_locale;
	}
	HtmlView *view = memnew(HtmlView);
	view->set_content_minimum_size(false);
	view->set_bind_preview(true); // bindings read the page's own html-sample-model, and say what is wrong verbosely only
	view->set_size(Size2(p_size));
	view->load_html_string(source, p_file);
	view->update_now();

	for (const Variant &v : view->get_css_warnings()) {
		const Dictionary w = v;
		LangCheck::Problem p;
		add_location(p, w, p_file);
		p.severity = "error";
		p.code = "page.css-dropped";
		p.message = vformat("%s: %s", String(w.get("kind", "css")), String(w.get("message", "")));
		r_out.add(p);
	}
	for (const HtmlConsole::Entry &e : view->get_console().get_entries()) {
		if (e.level < HtmlConsole::LEVEL_WARNING) {
			continue;
		}
		LangCheck::Problem p;
		p.file = e.stack.is_empty() || e.stack[0].file.is_empty() ? p_file : e.stack[0].file;
		p.line = e.stack.is_empty() ? 0 : e.stack[0].line;
		p.severity = e.level == HtmlConsole::LEVEL_ERROR ? "error" : "warning";
		p.code = "page.console";
		p.message = e.element.is_empty() || e.text.contains(e.element) ? e.text : vformat("%s: %s", e.element, e.text);
		r_out.add(p);
	}
	for (const Variant &v : view->find_text_overflows()) {
		const Dictionary o = v;
		if (bool(o.get("ellipsis", false))) {
			continue; // cut on purpose
		}
		const Ref<HtmlElement> element = o.get("element", Variant());
		LangCheck::Problem p;
		add_location(p, element.is_valid() ? view->get_source_location(element->get_node()) : Dictionary(), p_file);
		p.severity = "error";
		p.code = "page.text-overflow";
		p.context = context;
		p.message = vformat("the text does not fit its box (by %d px): '%s'. Widen the box, allow wrapping, or shorten the text.", int(Math::ceil(MAX(Vector2(o.get("overflow", Vector2())).x, Vector2(o.get("overflow", Vector2())).y))), element.is_valid() ? element->get_text_content().strip_edges().left(40) : String());
		r_out.add(p);
	}
	for (const Variant &v : view->audit_accessibility()) {
		const Dictionary a = v;
		if (String(a.get("severity", "")) != "error") {
			continue;
		}
		const Ref<HtmlElement> element = a.get("element", Variant());
		LangCheck::Problem p;
		add_location(p, element.is_valid() ? view->get_source_location(element->get_node()) : Dictionary(), p_file);
		p.severity = "error";
		p.code = "page.accessibility";
		p.message = vformat("%s: %s", String(a.get("selector", "")), String(a.get("message", "")));
		r_out.add(p);
	}
	if (p_options.max_elements > 0 || p_options.max_draw_ops > 0) {
		const Dictionary stats = view->get_update_stats();
		const int elements = stats.get("elements", 0);
		const int ops = stats.get("display_ops", 0);
		if (p_options.max_elements > 0 && elements > p_options.max_elements) {
			LangCheck::Problem p;
			p.file = p_file;
			p.severity = "error";
			p.code = "page.budget";
			p.context = context;
			p.message = vformat("the page has %d elements, over the budget of %d. Show less at once, or split the page.", elements, p_options.max_elements);
			r_out.add(p);
		}
		if (p_options.max_draw_ops > 0 && ops > p_options.max_draw_ops) {
			LangCheck::Problem p;
			p.file = p_file;
			p.severity = "error";
			p.code = "page.budget";
			p.context = context;
			p.message = vformat("the page makes %d draw operations, over the budget of %d. Simplify shadows, filters and nested layers.", ops, p_options.max_draw_ops);
			r_out.add(p);
		}
	}
	memdelete(view);
}

} // namespace

Vector<LangCheck::Problem> LangCheck::check(const Options &p_options, int *r_files) {
	Vector<String> files;
	if (p_options.paths.is_empty()) {
		collect_files(p_options.root, files);
	} else {
		for (const String &path : p_options.paths) {
			collect_files(to_project_path(path), files);
		}
	}
	if (r_files) {
		*r_files = files.size();
	}
	Collector out;
	const Ref<ProjectIndexSnapshot> snapshot = LangCli::index_project(p_options.root);
	static_pass(files, p_options, snapshot, out);
	if (p_options.static_only) {
		return out.problems;
	}
	String components_folder = "res://components/";
	if (ProjectSettings::get_singleton()->has_setting("html_ui/components/folder")) {
		components_folder = ProjectSettings::get_singleton()->get_setting("html_ui/components/folder");
	}
	if (!components_folder.ends_with("/")) {
		components_folder += "/";
	}
	Vector<Vector2i> sizes = p_options.sizes;
	if (sizes.is_empty()) {
		sizes.push_back(Vector2i(1280, 720));
	}
	Vector<String> locales = p_options.locales;
	if (locales.is_empty()) {
		locales.push_back(String());
	}
	TranslationServer *translations = TranslationServer::get_singleton();
	const String original_locale = translations ? translations->get_locale() : String();
	Collector page_out;
	for (const String &file : files) {
		const String ext = file.get_extension().to_lower();
		if ((ext != "html" && ext != "htm") || file.begins_with(components_folder)) {
			continue; // a style sheet is checked as the page that links it, a component's template as the page that uses it
		}
		for (const String &locale : locales) {
			if (translations && !locale.is_empty()) {
				translations->set_locale(locale);
			}
			for (const Vector2i &size : sizes) {
				page_pass(file, size, locale, p_options, page_out);
			}
		}
	}
	if (translations && !original_locale.is_empty()) {
		translations->set_locale(original_locale);
	}
	for (const Problem &p : page_out.problems) {
		if (out.merge_page_problem(p)) {
			continue; // the static pass found it already
		}
		out.add(p);
	}
	return out.problems;
}

int LangCheck::count_severity(const Vector<Problem> &p_problems, const String &p_severity) {
	int n = 0;
	for (const Problem &p : p_problems) {
		n += p.severity == p_severity ? 1 : 0;
	}
	return n;
}

String LangCheck::format_text(const Vector<Problem> &p_problems, int p_files) {
	String out;
	for (const Problem &p : p_problems) {
		String place = p.file;
		if (p.line > 0) {
			place += ":" + itos(p.line);
			if (p.column > 0) {
				place += ":" + itos(p.column);
			}
		}
		out += vformat("%s: %s: %s%s%s\n", place, p.severity, p.message, p.context.is_empty() ? String() : vformat(" (at %s)", p.context), p.count > 1 ? vformat(" (x%d)", p.count) : String());
	}
	out += vformat("%d file(s) checked, %d error(s), %d warning(s).\n", p_files, count_severity(p_problems, "error"), count_severity(p_problems, "warning"));
	return out;
}

String LangCheck::format_json(const Vector<Problem> &p_problems, int p_files) {
	Array list;
	for (const Problem &p : p_problems) {
		Dictionary d;
		d["file"] = p.file;
		d["line"] = p.line;
		d["column"] = p.column;
		d["severity"] = p.severity;
		d["code"] = p.code;
		d["message"] = p.message;
		d["context"] = p.context;
		d["count"] = p.count;
		list.push_back(d);
	}
	Dictionary root;
	root["files"] = p_files;
	root["errors"] = count_severity(p_problems, "error");
	root["warnings"] = count_severity(p_problems, "warning");
	root["problems"] = list;
	return JSON::stringify(root, "  ");
}

int LangCheck::run(const List<String> &p_args) {
	Options options;
	bool seen = false;
	for (const List<String>::Element *E = p_args.front(); E; E = E->next()) {
		const String &arg = E->get();
		if (!seen) {
			seen = arg == "--html-check";
			continue;
		}
		if (arg == "--strict") {
			options.strict = true;
		} else if (arg == "--all") {
			options.all = true;
		} else if (arg == "--static") {
			options.static_only = true;
		} else if (arg == "--json") {
			options.json = true;
		} else if (arg.begins_with("--size=")) {
			const Vector<String> wh = arg.trim_prefix("--size=").split("x");
			if (wh.size() != 2 || wh[0].to_int() <= 0 || wh[1].to_int() <= 0) {
				OS::get_singleton()->printerr("%s: expected --size=<width>x<height>, such as --size=1280x720.\n", arg.utf8().get_data());
				return 1;
			}
			options.sizes.push_back(Vector2i(wh[0].to_int(), wh[1].to_int()));
		} else if (arg.begins_with("--check-locale=")) {
			options.locales.push_back(arg.trim_prefix("--check-locale="));
		} else if (arg.begins_with("--budget-elements=")) {
			options.max_elements = arg.trim_prefix("--budget-elements=").to_int();
		} else if (arg.begins_with("--budget-draw-ops=")) {
			options.max_draw_ops = arg.trim_prefix("--budget-draw-ops=").to_int();
		} else if (arg == "--path" && E->next()) {
			E = E->next(); // the project, which the engine has read already
		} else if (!arg.begins_with("-")) {
			options.paths.push_back(arg);
		}
	}
	if (ProjectSettings::get_singleton()->get_resource_path().is_empty()) {
		OS::get_singleton()->printerr("--html-check works on a Godot project: run it in the project's folder, or add --path <project>.\n");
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

const char *LangCheck::get_help() {
	return "Check the .html and .css files of the project given by --path (or the paths after it) and say what is wrong as file:line:column: severity: message: CSS the engine drops, syntax errors, files that are missing, handlers and components that do not exist, text that does not fit its box, and accessibility errors. Every page is laid out at each --size=<width>x<height> (default 1280x720) and each --check-locale=<locale>. Exit code 1 when there is an error (--strict: or a warning) or the command line is wrong (that message is on standard error); 0 otherwise. Add --json for machine-readable output, --static to only read the files, --all for the information and hints of the editor's Problems too, and --budget-elements=<n> and --budget-draw-ops=<n> to fail a page that is over.\n";
}

} // namespace HtmlUI
