/**************************************************************************/
/*  lang_check.h                                                          */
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

#include "core/math/vector2i.h"
#include "core/string/ustring.h"
#include "core/templates/list.h"
#include "core/templates/vector.h"

// godot --headless --path <project> --html-check [paths] (tasks 653 and 646): checks the .html and .css files of a project the way the
// agent guide's html_check.gd does, with nothing to set up, and says what is wrong as `file:line:column: severity: message`.
//
// Two passes. The static one is the editor's problems feature (language/lang_problems.h) over every .html and .css file, with the
// project's index, so a missing file, an unknown handler or component and a CSS syntax error are found even in a file no page reaches.
// The page one loads every .html file that is not a component's template into an HtmlView at each --size (and --check-locale) and
// reports what the view says: CSS the engine drops, what the console holds (a missing style sheet, a handler no script has, a component
// that does not load, a sandbox refusal), text that does not fit, accessibility errors, and a budget on elements and draw operations.
//
// An error fails the run (exit code 1); a warning fails it only with --strict. A wrong command line is exit code 1 too, with its message on
// standard error (Main::start() can only answer the platform's success or failure).
namespace HtmlUI {

class LangCheck {
public:
	struct Problem {
		String file;
		int line = 0;
		int column = 0;
		String severity; // "error", "warning" or "info"
		String code; // "css.syntax", "html.unknown-handler", "page.css-dropped", "page.console", "page.text-overflow", "page.accessibility", "page.budget"
		String message;
		String context; // "1280x720", "locale fr": what the page was checked at; empty for the static pass
		int count = 1; // the same problem seen again (another size, or another time)
	};

	struct Options {
		String root = "res://"; // the project's folder: what an empty `paths` means, and what the index reads (tests point it elsewhere)
		Vector<String> paths; // files and folders; empty is the whole root
		Vector<Vector2i> sizes; // empty is 1280x720
		Vector<String> locales; // empty is the project's own
		bool strict = false; // warnings fail the run too
		bool all = false; // information and hints of the static pass too
		bool static_only = false; // no page is loaded
		bool json = false;
		int max_elements = 0; // 0 is no budget
		int max_draw_ops = 0;
	};

	// The checks, without the printing: tests and tools call this. Paths are res:// or file system paths.
	static Vector<Problem> check(const Options &p_options, int *r_files = nullptr);
	static int count_severity(const Vector<Problem> &p_problems, const String &p_severity);
	static String format_text(const Vector<Problem> &p_problems, int p_files);
	static String format_json(const Vector<Problem> &p_problems, int p_files);

	// --html-check: returns the process exit code.
	static int run(const List<String> &p_args);
	static const char *get_help();
};

} // namespace HtmlUI
