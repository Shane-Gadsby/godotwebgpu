/**************************************************************************/
/*  lang_cli.h                                                            */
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

#include "lang_format.h"
#include "lang_ide_files.h"

#include "core/templates/list.h"

namespace HtmlUI {

// The command line tools of the language service (godot --headless --path <project> ...), run from Main::start() before anything
// else starts, like the GDScript formatter's.
class LangCli {
public:
	// Every .html, .htm, .css, .gd and .gdb file of the open project, indexed the way the editor does it. Folders that start with a dot
	// (.godot, .git) and folders with a .gdignore are not entered.
	static Ref<ProjectIndexSnapshot> index_project(const String &p_root = "res://");

	// --html-ui-web-types <out>: the Web-Types file for Rider and WebStorm. `-` prints it to standard output instead.
	//   --html-ui-custom-data   also html-data.json and css-data.json (VS Code) in the same folder
	//   --html-ui-package-json  also link it from res://package.json (made if the project has none)
	// Returns the process exit code.
	static int run_web_types(const List<String> &p_args);

	// --html-format <files or folders>: reformat .html, .htm and .css files in place, as the editor's Reformat Code does (task 283).
	//   --check [--diff]            only report what would change; the exit code is 1 when anything would
	//   --setting <key>=<value>     a style setting in .editorconfig's spelling, below .editorconfig (lang_format_editorconfig_keys())
	//   --indent-style tab|space, --indent-size <n>   override .editorconfig
	//   --stdin [--stdin-path <path>] [--range <first>:<last>]   format standard input to standard output
	// Returns the process exit code.
	static int run_format(const List<String> &p_args);

	// The text of the --help entries.
	static const char *get_web_types_help();
	static const char *get_format_help();
};

} // namespace HtmlUI
