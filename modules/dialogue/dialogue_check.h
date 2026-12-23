/**************************************************************************/
/*  dialogue_check.h                                                      */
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

#include "core/string/ustring.h"
#include "core/templates/list.h"
#include "core/templates/vector.h"
#include "core/variant/dictionary.h"

// godot --headless --path <project> --dialogue-check [paths] (task 758): checks the .talk and .cast files of a project (or the paths given)
// the way the editor's Problems list does, and says what is wrong as `file:line:column: severity: message [code]`: unknown jump targets,
// speakers nobody declared, missing or repeated line IDs, nodes nothing leads to, nodes and choices that say nothing, bad expressions and
// syntax errors. An error fails the run (exit code 1); a warning only with --strict. A wrong command line is exit code 1 too, with its
// message on standard error (Main::start() can only answer the platform's success or failure).
class DialogueCheck {
public:
	struct Problem {
		String file;
		int line = 0;
		int column = 0;
		String severity; // "error", "warning" or "info"
		String code;
		String message;
	};

	struct Options {
		Vector<String> paths; // files and folders; empty is the whole project
		bool strict = false; // warnings fail the run too
		bool all = false; // information too
		bool json = false;
		// Task 759.
		bool fill_ids = false; // give every line and choice with no ID one, and write the file back (--fill-ids)
		bool missing_translations = false; // lines the project's translations do not have (--missing-translations)
		bool missing_audio = false; // lines the voice folder has no recording of (--missing-audio)
		bool include_choices = false; // what the player says counts as voiced (--include-choices)
		Vector<String> locales; // --locales de,fr: empty is every locale with translations, or every folder of the voice folder
		String voice_folder; // --voice-folder: empty is the project's `dialogue/voice/folder`
		// Task 762.
		int fuzz_runs = 0; // --fuzz N: play every conversation N times from each entry point with made-up state; 0 is off
		int64_t fuzz_seed = 1; // --fuzz-seed
		int fuzz_steps = 400; // --fuzz-steps: lines and choices in one run before it counts as a loop
		Vector<String> fuzz_entries; // --fuzz-entries start,bark: empty is `start` and every pool
	};

	// The checks without the printing: tests and tools call this. Paths are res:// or file system paths.
	// p_fuzz (may be null) receives the fuzzer's report when Options::fuzz_runs is set: its summary lines and coverage.
	static Vector<Problem> check(const Options &p_options, int *r_files = nullptr, int *r_ids_added = nullptr, Dictionary *r_fuzz = nullptr);
	static int count_severity(const Vector<Problem> &p_problems, const String &p_severity);
	static String format_text(const Vector<Problem> &p_problems, int p_files);
	static String format_json(const Vector<Problem> &p_problems, int p_files, const Dictionary &p_fuzz = Dictionary());
	static String format_fuzz_summary(const Dictionary &p_report);
	// Every .talk and .cast file under a folder, or the file itself.
	static void collect_files(const String &p_path, Vector<String> &r_files);

	// --dialogue-check: returns the process exit code.
	static int run(const List<String> &p_args);
	static const char *get_help();
};
