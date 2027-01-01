/**************************************************************************/
/*  dialogue_tree.h                                                       */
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

#include "core/math/vector2.h"
#include "core/string/ustring.h"
#include "core/templates/hash_map.h"
#include "core/templates/hash_set.h"
#include "core/templates/local_vector.h"
#include "core/templates/vector.h"
#include "core/variant/dictionary.h"
#include "core/variant/variant.h"

// The tree of a `.talk` file (braces syntax) and everything that works on it as text: the parser, the writer, the checker and the
// edit operations. The tree keeps what a writer typed (comments, translator notes, blank lines, line IDs, layout), so
// parse -> write -> parse gives the same tree and an editor that builds or changes the tree without text writes a file a writer
// can read. The runner (dialogue_runner.h) reads this tree as it is: it never has a second form of it.

namespace DialogueTalk {

enum StmtType {
	ST_COMMENT,
	ST_USE_CAST,
	ST_SPEAKER,
	ST_NODE,
	ST_POOL,
	ST_LINE,
	ST_CHOICES, // A run of choices (and comments between them) in one block: block 0 holds ST_CHOICE and ST_COMMENT.
	ST_CHOICE,
	ST_IF, // Block 0 is the "then" branch, block 1 (when there is one) the "else" branch.
	ST_SET,
	ST_DO,
	ST_CUE,
	ST_JUMP,
	ST_CALL,
	ST_TYPE_COUNT,
};

struct Pair {
	String key;
	String value;
};

struct Diagnostic {
	enum Severity {
		SEV_ERROR,
		SEV_WARNING,
		SEV_INFO,
	};
	int line = 0; // 1-based; 0 when the problem is not at a place
	int column = 0; // 1-based
	Severity severity = SEV_ERROR;
	String code;
	String message;

	Dictionary to_dictionary(const String &p_path = String()) const;
	String to_string(const String &p_path = String()) const;
};

struct Stmt {
	typedef LocalVector<Stmt *> Block;

	int id = 0;
	StmtType type = ST_COMMENT;
	int line = 0; // Where it was read from (0 for a statement made by code).
	int column = 0;
	bool blank_before = false; // A blank line in the text before it.

	String name; // node, pool, speaker id, cue name, set target, use cast path
	String display; // speaker: the name shown
	String speaker; // line: speaker id
	String mood; // line: the `(mood)` of the speaker
	String text; // line, choice and comment text
	String comment; // a `//` comment after the statement on its own line, what follows the `//` (empty for none)
	String expr; // node `when`, pool `when`, if condition, set right-hand side, do expression
	String op; // set: "=", "+=", "-=", "*=", "/="
	String target; // jump and call: `node`, `file:node`, `END`
	Vector<String> args; // cue arguments
	Vector<String> notes; // translator notes (`//:`) written above a line or choice
	String cond; // the `[if ...]` modifier of a line or choice
	bool once = false;
	bool fallback = false;
	bool locked = false; // `[locked "reason"]`
	String locked_reason;
	double cooldown = 0.0; // seconds, from `[cooldown 20s]`: a line of a pool is not said again for that long, a pool is not used again
	// Barks (a line of a pool, or the pool itself):
	double actor_cooldown = 0.0; // `[actor_cooldown 8s]`: the same actor does not use this line (or pool) again for that long
	bool has_priority = false; // `[priority 2]`: set; a line without one takes its pool's
	int priority = 0; // what a bark may interrupt: a higher one cuts a lower one off, and is picked before a lower one
	double weight = 1.0; // `[weight 3]`: among lines that match equally well, how likely this one is
	bool interrupt = false; // `[interrupt]`: may also cut off a bark of the same priority
	bool hold = false; // `[hold]`: nothing cuts this bark off while it shows
	bool braced = false; // a choice written with a body `{ }`
	bool elif = false; // an `if` written as `else if`
	bool is_note = false; // a comment that is a translator note (`//:`) not attached to a line
	Vector<Pair> tags; // `#id:mar-0001`, in the order written
	Vector<Pair> props; // speaker declarations: `portrait:res://a.png`

	LocalVector<Block> blocks;
	Stmt *parent = nullptr;
	int parent_block = 0;

	String get_tag(const String &p_key) const;
	bool has_tag(const String &p_key) const;
	void set_tag(const String &p_key, const String &p_value);
	void remove_tag(const String &p_key);
	String get_prop(const String &p_key) const;
	bool has_body() const { return blocks.size() > 0; }
};

// What the checker asks about other files.
class FileInfoProvider {
public:
	virtual ~FileInfoProvider() {}
	// Finds the file a jump or call names from the file at p_from_path. Returns false when it cannot be found.
	virtual bool lookup(const String &p_from_path, const String &p_file, String &r_path, HashSet<String> &r_nodes) = 0;
	// The speakers a cast file declares (p_cast is the path as `use cast` wrote it). Returns false when it cannot be found or read; the
	// checker then says nothing about undeclared speakers, since any of them might be in that file.
	virtual bool lookup_speakers(const String &p_from_path, const String &p_cast, HashSet<String> &r_speakers) {
		return false;
	}
};

class Tree {
	void _free_block(Stmt::Block &p_block);

public:
	Stmt::Block root;
	HashMap<int, Stmt *> index;
	int next_stmt_id = 1;
	int next_line_id = 0; // The highest line ID number given by assign_line_ids(): an ID is never given twice.

	struct LayoutEntry {
		String name;
		double x = 0.0;
		double y = 0.0;
	};
	Vector<LayoutEntry> layout;

	Tree() {}
	~Tree();
	Tree(const Tree &) = delete;
	Tree &operator=(const Tree &) = delete;

	void clear();
	Stmt *make(StmtType p_type);
	Stmt *get(int p_id) const;

	// Text. parse() replaces the content; the diagnostics are the parse problems.
	void parse(const String &p_text, Vector<Diagnostic> &r_diagnostics);
	String write() const;
	// The same text, and every statement's line and column set to where it was written: what an editor needs after it changed the
	// tree without text.
	String write_numbered();
	// One statement (and what is inside it) as text, from its own indentation level: a graph keeps what did not change by comparing it.
	String write_statement(const Stmt *p_stmt) const;
	// The tree the other one has, ignoring where each was read from and the statement numbers.
	bool equals(const Tree &p_other) const;
	void copy_from(const Tree &p_other);

	// Editing without text.
	Error insert(Stmt *p_parent, int p_block, int p_index, Stmt *p_stmt); // p_parent null: the file's top level
	void detach(Stmt *p_stmt);
	void erase_detached(Stmt *p_stmt); // frees a statement that is in no block
	void erase(Stmt *p_stmt); // detaches and frees it and everything inside it
	Error move(Stmt *p_stmt, Stmt *p_parent, int p_block, int p_index);
	Stmt::Block *get_block(Stmt *p_parent, int p_block);
	int get_line_count_of(const Stmt *p_stmt) const;

	Vector<Stmt *> find_all(StmtType p_type) const; // Anywhere in the file, in the order written.
	Stmt *find_top(StmtType p_type, const String &p_name) const;
	void get_layout(const String &p_name, double &r_x, double &r_y, bool &r_found) const;
	void set_layout(const String &p_name, double p_x, double p_y);
	void remove_layout(const String &p_name);

	// Gives every line and choice that has no `#id` one: `<prefix>-<4 digits>`, above every number used before. Returns how many.
	int assign_line_ids(const String &p_prefix);
	// Renames a node and every jump and call in this file that names it. Returns how many targets changed.
	int rename_target(const String &p_old, const String &p_new);

	// Problems that need no other file: a line without an ID or with one another line has, a jump to a node this file has not got, an
	// expression that does not parse, a second node of the same name that can never start, a speaker nobody declared, a node nothing in
	// this file leads to, a node or a choice that says nothing. p_provider (may be null) answers for jumps into other files.
	void check(const String &p_path, FileInfoProvider *p_provider, Vector<Diagnostic> &r_diagnostics) const;

	// The nodes and pools at the top level, in file order, with the name each has in a graph and in the `//@layout` footer: the name,
	// and `name#2`, `name#3` for the later nodes that share it (a `when` guard makes that normal).
	Vector<Stmt *> get_entries_in_order(Vector<String> *r_keys = nullptr) const;
	// The nodes a node's body jumps or calls to in this file (names; a name that is no node of this file is left out).
	void get_local_targets(const Stmt *p_entry, Vector<String> &r_targets) const;
	// Positions for a graph: a column for each step away from `start` (or from the first node when there is none), the nodes of a
	// column stacked. p_sizes gives a node's size by key (a default is used for the rest). Without p_all only the nodes with no
	// `//@layout` entry (and are not in p_placed, positions a graph chose and has not saved) get one, placed below what is already there.
	Vector<LayoutEntry> compute_layout(const HashMap<String, Vector2> &p_sizes, bool p_all, const HashMap<String, Vector2> *p_placed = nullptr) const;
};

// Helpers shared with the runner and the editor.
String stmt_type_name(StmtType p_type);
StmtType stmt_type_from_name(const String &p_name, bool &r_ok);
Dictionary stmt_to_dictionary(const Stmt *p_stmt);
Error stmt_apply_dictionary(Stmt *p_stmt, const Dictionary &p_spec);
// Splits `file:node`. The node part is empty when the target names only a file (or only a node: then r_file is empty).
void split_target(const String &p_target, String &r_file, String &r_node);
// The `and` (or `&&`) parts of a condition, outside brackets and strings: `a and b && c` gives three. A condition with none is empty.
Vector<String> split_conditions(const String &p_expr);
// A duration such as `20s`, `500ms`, `2m`: seconds, or -1 when it is not one.
double parse_duration(const String &p_text);
String format_duration(double p_seconds);
bool is_identifier(const String &p_text);
// Words split at white space, a double quote keeping white space inside a word (the cue arguments' form), and the inverse.
Vector<String> split_words(const String &p_text);
String join_words(const Vector<String> &p_words);
String quote_word(const String &p_word);
// Line text with `{expr}` markers: the expression texts and where each one is in the text.
struct Interpolation {
	int start = 0;
	int end = 0; // one past the closing brace
	String expr;
};
void find_interpolations(const String &p_text, Vector<Interpolation> &r_found);
// BBCode as written in line text, turned into markup the HtmlView accepts (text escaped), and into plain text.
String bbcode_to_html(const String &p_text);
String bbcode_to_plain(const String &p_text);

// Colours for one line of text (the script editor's highlighter reads them; a line needs nothing from the lines around it).
enum HighlightKind {
	HK_TEXT,
	HK_COMMENT,
	HK_NOTE, // a translator note, `//:`
	HK_KEYWORD,
	HK_NAME, // a node, pool or target name
	HK_SPEAKER,
	HK_MOOD,
	HK_STRING,
	HK_MODIFIER, // `[once]`, `[if ...]`
	HK_TAG,
	HK_ID, // the `#id:` tag
	HK_INTERP, // `{expr}` in text
	HK_BBCODE, // `[color=green]` in text
	HK_PUNCT,
};

struct HighlightSpan {
	int start = 0;
	int end = 0;
	HighlightKind kind = HK_TEXT;
};

void highlight_line(const String &p_line, Vector<HighlightSpan> &r_spans);

} // namespace DialogueTalk
