/**************************************************************************/
/*  test_html_ui_check.h                                                  */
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

// The language service is editor code (language/, built only in editor builds).
#ifdef TOOLS_ENABLED

#include "core/config/project_settings.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "tests/test_macros.h"

#include "modules/html_ui/language/lang_check.h"

// `godot --html-check` (task 653): the checks of LangCheck on a scratch folder of pages with known errors, the findings with their file and
// line, the text and JSON output, and the budget. The command line itself (exit codes, arguments) is tests/html_check/run.sh.

namespace TestHtmlUICheck {

using namespace HtmlUI;

// The test pages live in a scratch folder, which a page may read only when the project says so.
struct ScratchRoot {
	ProjectSettings *ps = ProjectSettings::get_singleton();
	bool had = ps->has_setting("html_ui/security/allowed_roots");
	Variant before = had ? ps->get_setting("html_ui/security/allowed_roots") : Variant();
	Ref<DirAccess> dir;
	String root;
	explicit ScratchRoot(const String &p_name) {
		Error err = OK; // (create_temp() writes to it on success)
		dir = DirAccess::create_temp(p_name, false, &err);
		REQUIRE(dir.is_valid());
		root = dir->get_current_dir();
		ps->set_setting("html_ui/security/allowed_roots", PackedStringArray({ "res://", root }));
	}
	~ScratchRoot() { ps->set_setting("html_ui/security/allowed_roots", had ? before : Variant()); }
};

static void write_file(const String &p_path, const String &p_text) {
	DirAccess::make_dir_recursive_absolute(p_path.get_base_dir());
	Ref<FileAccess> f = FileAccess::open(p_path, FileAccess::WRITE);
	REQUIRE(f.is_valid());
	f->store_string(p_text);
}

TEST_CASE("[HtmlUI][Check] --html-check finds a missing style sheet, dropped CSS and a syntax error, with file:line, and says clean for a clean page") {
	ScratchRoot scratch("html_check_test");
	const String root = scratch.root;
	write_file(root + "/ui/bad.html", "<html><head>\n<link rel=\"stylesheet\" href=\"nothere.css\">\n<style>\np { colour: red; width: 10px }\n</style></head>\n<body><p>x</p></body></html>\n");
	write_file(root + "/ui/good.html", "<html><head><style>p { color: #222 }</style></head><body><p>hello</p></body></html>\n");
	LangCheck::Options options;
	options.root = root;
	options.sizes.push_back(Vector2i(640, 480));

	int files = 0;
	const Vector<LangCheck::Problem> problems = LangCheck::check(options, &files);
	CHECK(files == 2);
	bool missing_link = false, dropped = false;
	for (const LangCheck::Problem &p : problems) {
		CHECK(p.file != root + "/ui/good.html");
		if (p.file == root + "/ui/bad.html" && p.line == 2 && p.message.contains("nothere.css")) {
			missing_link = p.severity == "error";
		}
		if (p.file == root + "/ui/bad.html" && p.line == 4 && p.message.contains("colour")) {
			dropped = true;
		}
	}
	CHECK(missing_link);
	CHECK(dropped);
	CHECK(LangCheck::count_severity(problems, "error") >= 2);

	const String text = LangCheck::format_text(problems, files);
	CHECK(text.contains(root + "/ui/bad.html:2:"));
	CHECK(text.contains("error: "));
	CHECK(text.contains("2 file(s) checked"));
	const String json = LangCheck::format_json(problems, files);
	CHECK(json.contains("\"severity\": \"error\""));
	CHECK(json.contains("\"line\": 2"));

	// Only the clean page: nothing to say.
	LangCheck::Options clean = options;
	clean.paths.push_back(root + "/ui/good.html");
	CHECK(LangCheck::count_severity(LangCheck::check(clean), "error") == 0);
}

TEST_CASE("[HtmlUI][Check] --html-check's budget fails a page that has too many elements") {
	ScratchRoot scratch("html_check_budget");
	const String root = scratch.root;
	write_file(root + "/p.html", "<html><body><p>a</p><p>b</p><p>c</p><p>d</p></body></html>\n");
	LangCheck::Options options;
	options.root = root;
	options.max_elements = 3;
	const Vector<LangCheck::Problem> problems = LangCheck::check(options);
	bool over = false;
	for (const LangCheck::Problem &p : problems) {
		over = over || (p.code == "page.budget" && p.message.contains("over the budget of 3"));
	}
	CHECK(over);
	options.max_elements = 10000;
	CHECK(LangCheck::count_severity(LangCheck::check(options), "error") == 0);
}

} // namespace TestHtmlUICheck

#endif // TOOLS_ENABLED
