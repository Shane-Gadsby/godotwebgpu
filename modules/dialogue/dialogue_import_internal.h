/**************************************************************************/
/*  dialogue_import_internal.h                                            */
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

#include "dialogue_import.h"

#include "core/templates/hash_map.h"
#include "core/templates/hash_set.h"

// What the four importers share: the report, a builder over DialogueResource's edit methods and a small expression tokenizer.

namespace DialogueImportImpl {

using Item = DialogueImporter::Item;

// A word of an expression, with the white space before it kept apart so a converted expression reads like the original.
struct Tok {
	enum Kind {
		IDENT, // a name (a `$` or `@` in front belongs to it)
		NUMBER,
		STRING, // with its quotes
		OP, // one operator or punctuation mark
		END,
	};
	Kind kind = END;
	String text;
	String space; // the white space before it
};

Vector<Tok> tokenize(const String &p_text);
String join_tokens(const Vector<Tok> &p_toks);

// The shared state of one conversion: the resource being built, the report, and the options.
struct Out {
	Ref<DialogueResource> res;
	Vector<Item> *items = nullptr;
	String file; // the source's name, for the report
	Dictionary options;
	int cur_line = 0; // the source line the importer is working on (the builder notes it for each statement it makes)
	String narrator = "narrator";
	HashSet<String> speakers;
	HashSet<String> ids;
	HashMap<int, int> source_lines; // statement number to source line

	// A parent and the block of it a statement goes in. {0, 0} is the file's top level.
	struct At {
		int parent = 0;
		int block = 0;
	};

	void report(int p_line, const String &p_severity, const String &p_code, const String &p_what, const String &p_todo);
	void warn(int p_line, const String &p_code, const String &p_what, const String &p_todo) { report(p_line, "warning", p_code, p_what, p_todo); }
	void info(int p_line, const String &p_code, const String &p_what, const String &p_todo = String()) { report(p_line, "info", p_code, p_what, p_todo); }
	void error(int p_line, const String &p_code, const String &p_what, const String &p_todo) { report(p_line, "error", p_code, p_what, p_todo); }

	bool get_bool(const String &p_key, bool p_default) const;
	String get_string(const String &p_key, const String &p_default) const;

	int add(const At &p_at, Dictionary p_spec);
	int node(const String &p_name, const String &p_when = String());
	void comment(const At &p_at, const String &p_text);
	// A line. p_tags are `#key:value`; an `id` tag is kept unless another line already has it (then it is dropped and reported).
	int line(const At &p_at, const String &p_speaker, const String &p_text, const String &p_mood = String(), const String &p_cond = String(), const Dictionary &p_tags = Dictionary());
	int choice(const At &p_at, const String &p_text, const String &p_cond = String(), bool p_once = false, bool p_fallback = false, const String &p_locked_reason = String(), bool p_locked = false, const Dictionary &p_tags = Dictionary());
	int jump(const At &p_at, const String &p_target);
	int call(const At &p_at, const String &p_target);
	int set(const At &p_at, const String &p_name, const String &p_op, const String &p_expr);
	int do_expr(const At &p_at, const String &p_expr);
	int cue(const At &p_at, const String &p_name, const Vector<String> &p_args = Vector<String>());
	// An `if`; the "then" body is block 0 of the result, the else body block 1. For an else-if, make the `if` inside block 1 with p_elif.
	int if_stmt(const At &p_at, const String &p_expr, bool p_elif = false);
	void speaker(const String &p_id, const String &p_display, const Dictionary &p_props = Dictionary());
	// The last statement number of a block, or 0.
	int last_in(const At &p_at) const;
	int count_in(const At &p_at) const;
	// True when the block ends in a jump (nothing after it can run).
	bool ends_in_jump(const At &p_at) const;

	// The end: line IDs for lines that have none, the writer, and a check that the text reads back the same and has no problems. The
	// problems become items with the source line the statement came from.
	void finish(const String &p_out_path);
};

// A name that is a valid node name or speaker id: letters, digits and underscores, not starting with a digit.
String sanitize_name(const String &p_name);
// A tag value: no white space (the tag syntax ends at it).
String sanitize_tag_value(const String &p_value);
// Splits at the white space outside double quotes (keeps quotes' content together, removes the quotes).
Vector<String> split_args(const String &p_text);
// Source lines with `\r` removed.
Vector<String> read_lines(const String &p_text);
// `Name: text` or `Name (mood): text`: the speaker's name as written, the mood and the text. False when the line is plain text. The name is
// a few words of letters and digits (a sentence with a colon in it is not a speaker's line).
bool speaker_prefix(const String &p_text, String &r_name, String &r_mood, String &r_rest);
// The index of the `)` or `]` or `}` that closes the bracket at p_open (quotes keep brackets from counting), or -1.
int find_matching(const String &p_s, int p_open);

// The importers.
Error import_dialogic(const String &p_source, Out &p_out);
Error import_yarn(const String &p_source, Out &p_out);
Error import_ink(const String &p_source, Out &p_out);
Error import_articy(const String &p_source, Out &p_out);

} // namespace DialogueImportImpl
