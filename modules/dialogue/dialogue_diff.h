/**************************************************************************/
/*  dialogue_diff.h                                                       */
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

#include "core/object/object.h"
#include "core/string/ustring.h"
#include "core/templates/list.h"
#include "core/variant/dictionary.h"

// A readable "what changed in the story" between two versions of a `.talk` file (task 767). A text diff shows lines of a file; this
// reads both versions as conversations and compares them by structure: nodes by name (a rename is found by the line IDs inside), lines
// and choices by ID (so an edit to the text is one changed line, and a line moved to another node is one moved line, not a removal and
// an addition), and conditions, jumps, `set`, `do` and `cue` commands by what they say. Comments, blank lines, node positions and
// whitespace are not changes. The result is a Dictionary (see compare()), text, HTML, or the list the Dialogue editor shows.
class DialogueDiff : public Object {
	GDCLASS(DialogueDiff, Object);

protected:
	static void _bind_methods();

public:
	// { "old_name", "new_name", "empty": bool, "summary": { "added", "removed", "changed", "moved", "nodes_added", "nodes_removed",
	// "nodes_changed" }, "changes": [ { "kind": "added"|"removed"|"changed"|"moved", "what": "node"|"pool"|"line"|"choice"|"if"|"set"|
	// "do"|"cue"|"jump"|"call"|"speaker"|"cast", "node", "id", "old_line", "new_line", "old_text", "new_text", "context", "from_node",
	// "details": [String] } ] }
	static Dictionary compare(const String &p_old, const String &p_new, const String &p_old_name = String(), const String &p_new_name = String());
	static Dictionary compare_files(const String &p_old_path, const String &p_new_path);
	// p_path (a file in a git work tree) as it is in p_revision (default HEAD) against the file now, or against p_current_text when
	// that is not null (the editor's unsaved text). A file that was not in the revision is compared with an empty one. An empty
	// result with "error" set means git could not answer.
	static Dictionary compare_with_git(const String &p_path, const String &p_revision = "HEAD", const Variant &p_current_text = Variant());
	// The file as p_revision has it, or an empty String when there is none (r_error says why when git itself failed).
	static String get_git_text(const String &p_path, const String &p_revision = "HEAD", String *r_error = nullptr, bool *r_exists = nullptr);
	// One change as a line for a list: `+ line #id (line 12), in choice "x"`.
	static String change_title(const Dictionary &p_change);
	static String to_text(const Dictionary &p_diff);
	static String to_html(const Dictionary &p_diff, const String &p_title = String());

	// --dialogue-diff: returns the process exit code. Called by DialogueCheck::run() when the command line says so.
	static int run(const List<String> &p_args);
	static const char *get_help();
};
