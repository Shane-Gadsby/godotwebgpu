/**************************************************************************/
/*  dialogue_tree.cpp                                                     */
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

#include "dialogue_tree.h"

#include "core/math/expression.h"
#include "core/string/string_builder.h"

namespace DialogueTalk {

// A graph position as short as it can be written and read back: 300, -40, 120.5.
static String _layout_number(double p_value) {
	String s = String::num(p_value, 3);
	if (s.contains(".")) {
		s = s.rstrip("0").rstrip(".");
	}
	return s;
}

// ---------------------------------------------------------------------------------------------------------------------------
// Small helpers

static bool _is_ident_start(char32_t p_c) {
	return (p_c >= 'a' && p_c <= 'z') || (p_c >= 'A' && p_c <= 'Z') || p_c == '_';
}

static bool _is_ident_char(char32_t p_c) {
	return _is_ident_start(p_c) || (p_c >= '0' && p_c <= '9');
}

static bool _is_space(char32_t p_c) {
	return p_c == ' ' || p_c == '\t';
}

bool is_identifier(const String &p_text) {
	if (p_text.is_empty() || !_is_ident_start(p_text[0])) {
		return false;
	}
	for (int i = 1; i < p_text.length(); i++) {
		if (!_is_ident_char(p_text[i])) {
			return false;
		}
	}
	return true;
}

static String _quote(const String &p_text) {
	return "\"" + p_text.replace("\\", "\\\\").replace("\"", "\\\"") + "\"";
}

// Where a `//` comment starts after code (a `set`, a jump, a header, ...): with white space (or the start of p_s) before it, and outside
// double quotes (and single quotes, in an expression). `res://a.png` and `"http://x"` hold no comment. -1 for none.
static int _code_comment_at(const String &p_s, bool p_single_quotes) {
	char32_t quote = 0;
	const int n = p_s.length();
	for (int i = 0; i < n; i++) {
		const char32_t c = p_s[i];
		if (quote != 0) {
			if (c == '\\') {
				i++;
			} else if (c == quote) {
				quote = 0;
			}
			continue;
		}
		if (c == '"' || (p_single_quotes && c == '\'')) {
			quote = c;
		} else if (c == '/' && i + 1 < n && p_s[i + 1] == '/' && (i == 0 || _is_space(p_s[i - 1]))) {
			return i;
		}
	}
	return -1;
}

// Takes the comment off the end of p_s: r_comment is what follows the `//`, p_s what came before it.
static void _cut_code_comment(String &r_s, bool p_single_quotes, String &r_comment) {
	const int at = _code_comment_at(r_s, p_single_quotes);
	r_comment = String();
	if (at < 0) {
		return;
	}
	r_comment = r_s.substr(at + 2).strip_edges(false, true);
	r_s = r_s.substr(0, at).strip_edges(false, true);
}

struct Word {
	String raw;
	String text;
	bool quoted = false;
};

// Words split at white space; a double quote keeps white space inside a word, `\"` and `\\` are escapes in it.
static Vector<Word> _split_words(const String &p_text) {
	Vector<Word> words;
	int i = 0;
	const int n = p_text.length();
	while (i < n) {
		while (i < n && _is_space(p_text[i])) {
			i++;
		}
		if (i >= n) {
			break;
		}
		Word w;
		bool in_quote = false;
		const int start = i;
		while (i < n && (in_quote || !_is_space(p_text[i]))) {
			const char32_t c = p_text[i];
			if (c == '"') {
				in_quote = !in_quote;
				w.quoted = true;
			} else if (in_quote && c == '\\' && i + 1 < n) {
				i++;
				w.text += p_text[i];
			} else {
				w.text += c;
			}
			i++;
		}
		w.raw = p_text.substr(start, i - start);
		words.push_back(w);
	}
	return words;
}

static String _word_out(const String &p_text) {
	bool needs = p_text.is_empty();
	for (int i = 0; i < p_text.length() && !needs; i++) {
		const char32_t c = p_text[i];
		needs = _is_space(c) || c == '"';
	}
	return needs ? _quote(p_text) : p_text;
}

Vector<String> split_words(const String &p_text) {
	Vector<String> out;
	const Vector<Word> words = _split_words(p_text);
	for (int i = 0; i < words.size(); i++) {
		out.push_back(words[i].text);
	}
	return out;
}

String quote_word(const String &p_word) {
	return _word_out(p_word);
}

String join_words(const Vector<String> &p_words) {
	String out;
	for (int i = 0; i < p_words.size(); i++) {
		out += (i ? " " : "") + _word_out(p_words[i]);
	}
	return out;
}

double parse_duration(const String &p_text) {
	const String t = p_text.strip_edges().to_lower();
	if (t.is_empty()) {
		return -1.0;
	}
	String number = t;
	double scale = 1.0;
	if (t.ends_with("ms")) {
		number = t.substr(0, t.length() - 2);
		scale = 0.001;
	} else if (t.ends_with("s")) {
		number = t.substr(0, t.length() - 1);
	} else if (t.ends_with("m")) {
		number = t.substr(0, t.length() - 1);
		scale = 60.0;
	}
	if (!number.is_valid_float()) {
		return -1.0;
	}
	return number.to_float() * scale;
}

static String _format_number(double p_value) {
	// 20 and not 20.0, so what a writer typed is what is written back.
	String t = rtos(p_value);
	if (t.contains(".") && !t.contains("e")) {
		t = t.rstrip("0").rstrip(".");
	}
	return t;
}

String format_duration(double p_seconds) {
	return _format_number(p_seconds) + "s";
}

Vector<String> split_conditions(const String &p_expr) {
	Vector<String> parts;
	const String e = p_expr.strip_edges();
	if (e.is_empty()) {
		return parts;
	}
	const int n = e.length();
	int depth = 0;
	char32_t quote = 0;
	int start = 0;
	bool has_or = false;
	Vector<int> cuts; // [from, to) of each separator
	auto is_word_char = [](char32_t p_c) {
		return (p_c >= 'a' && p_c <= 'z') || (p_c >= 'A' && p_c <= 'Z') || (p_c >= '0' && p_c <= '9') || p_c == '_' || p_c == '.';
	};
	for (int i = 0; i < n; i++) {
		const char32_t c = e[i];
		if (quote) {
			if (c == '\\') {
				i++;
			} else if (c == quote) {
				quote = 0;
			}
			continue;
		}
		if (c == '"' || c == '\'') {
			quote = c;
		} else if (c == '(' || c == '[' || c == '{') {
			depth++;
		} else if (c == ')' || c == ']' || c == '}') {
			depth--;
		} else if (depth == 0) {
			if (c == '&' && i + 1 < n && e[i + 1] == '&') {
				cuts.push_back(i);
				cuts.push_back(i + 2);
				i++;
			} else if (c == '|' && i + 1 < n && e[i + 1] == '|') {
				has_or = true;
			} else if ((c == 'a' || c == 'o') && (i == 0 || !is_word_char(e[i - 1]))) {
				if (c == 'a' && i + 3 <= n && e.substr(i, 3) == "and" && (i + 3 == n || !is_word_char(e[i + 3]))) {
					cuts.push_back(i);
					cuts.push_back(i + 3);
					i += 2;
				} else if (c == 'o' && i + 2 <= n && e.substr(i, 2) == "or" && (i + 2 == n || !is_word_char(e[i + 2]))) {
					has_or = true;
					i += 1;
				}
			}
		}
	}
	if (has_or || cuts.is_empty()) {
		parts.push_back(e);
		return parts;
	}
	for (int i = 0; i < cuts.size(); i += 2) {
		const String piece = e.substr(start, cuts[i] - start).strip_edges();
		if (!piece.is_empty()) {
			parts.push_back(piece);
		}
		start = cuts[i + 1];
	}
	const String last = e.substr(start).strip_edges();
	if (!last.is_empty()) {
		parts.push_back(last);
	}
	return parts;
}

void split_target(const String &p_target, String &r_file, String &r_node) {
	const String t = p_target.strip_edges();
	r_file = "";
	r_node = t;
	const int colon = t.rfind_char(':');
	if (colon < 0) {
		return;
	}
	const String tail = t.substr(colon + 1);
	if (is_identifier(tail)) {
		r_file = t.substr(0, colon);
		r_node = tail;
	} else {
		// `res://x/y.talk` with no node, or something that is not a target.
		r_file = t;
		r_node = "";
	}
}

String Stmt::get_tag(const String &p_key) const {
	for (int i = 0; i < tags.size(); i++) {
		if (tags[i].key == p_key) {
			return tags[i].value;
		}
	}
	return String();
}

bool Stmt::has_tag(const String &p_key) const {
	for (int i = 0; i < tags.size(); i++) {
		if (tags[i].key == p_key) {
			return true;
		}
	}
	return false;
}

void Stmt::set_tag(const String &p_key, const String &p_value) {
	for (int i = 0; i < tags.size(); i++) {
		if (tags[i].key == p_key) {
			tags.write[i].value = p_value;
			return;
		}
	}
	Pair p;
	p.key = p_key;
	p.value = p_value;
	tags.push_back(p);
}

void Stmt::remove_tag(const String &p_key) {
	for (int i = 0; i < tags.size(); i++) {
		if (tags[i].key == p_key) {
			tags.remove_at(i);
			return;
		}
	}
}

String Stmt::get_prop(const String &p_key) const {
	for (int i = 0; i < props.size(); i++) {
		if (props[i].key == p_key) {
			return props[i].value;
		}
	}
	return String();
}

Dictionary Diagnostic::to_dictionary(const String &p_path) const {
	Dictionary d;
	d["file"] = p_path;
	d["line"] = line;
	d["column"] = column;
	d["severity"] = severity == SEV_ERROR ? "error" : (severity == SEV_WARNING ? "warning" : "info");
	d["code"] = code;
	d["message"] = message;
	return d;
}

String Diagnostic::to_string(const String &p_path) const {
	const String where = p_path + ":" + itos(line) + ":" + itos(column);
	return where + ": " + (severity == SEV_ERROR ? "error" : (severity == SEV_WARNING ? "warning" : "info")) + ": " + message;
}

// ---------------------------------------------------------------------------------------------------------------------------
// Tree: memory and edits

Tree::~Tree() {
	clear();
}

void Tree::_free_block(Stmt::Block &p_block) {
	for (uint32_t i = 0; i < p_block.size(); i++) {
		Stmt *s = p_block[i];
		for (uint32_t b = 0; b < s->blocks.size(); b++) {
			_free_block(s->blocks[b]);
		}
		index.erase(s->id);
		memdelete(s);
	}
	p_block.clear();
}

void Tree::clear() {
	_free_block(root);
	index.clear();
	layout.clear();
	next_stmt_id = 1;
	next_line_id = 0;
}

Stmt *Tree::make(StmtType p_type) {
	Stmt *s = memnew(Stmt);
	s->type = p_type;
	s->id = next_stmt_id++;
	index[s->id] = s;
	if (p_type == ST_NODE || p_type == ST_POOL || p_type == ST_CHOICE) {
		s->blocks.resize(1);
		s->braced = true;
	} else if (p_type == ST_CHOICES) {
		s->blocks.resize(1);
	} else if (p_type == ST_IF) {
		s->blocks.resize(1);
	}
	return s;
}

Stmt *Tree::get(int p_id) const {
	HashMap<int, Stmt *>::ConstIterator it = index.find(p_id);
	return it ? it->value : nullptr;
}

Stmt::Block *Tree::get_block(Stmt *p_parent, int p_block) {
	if (!p_parent) {
		return p_block == 0 ? &root : nullptr;
	}
	if (p_block < 0 || p_block >= (int)p_parent->blocks.size()) {
		return nullptr;
	}
	return &p_parent->blocks[p_block];
}

Error Tree::insert(Stmt *p_parent, int p_block, int p_index, Stmt *p_stmt) {
	ERR_FAIL_NULL_V(p_stmt, ERR_INVALID_PARAMETER);
	ERR_FAIL_COND_V(p_stmt->parent != nullptr || root.find(p_stmt) >= 0, ERR_ALREADY_IN_USE);
	if (p_parent && p_block == (int)p_parent->blocks.size() && p_parent->type == ST_IF && p_block == 1) {
		p_parent->blocks.resize(2); // Giving an `if` its `else`.
	}
	Stmt::Block *block = get_block(p_parent, p_block);
	ERR_FAIL_NULL_V_MSG(block, ERR_INVALID_PARAMETER, "Dialogue: no such block to put a statement in.");
	if (p_index < 0 || p_index > (int)block->size()) {
		p_index = block->size();
	}
	block->insert(p_index, p_stmt);
	p_stmt->parent = p_parent;
	p_stmt->parent_block = p_block;
	return OK;
}

void Tree::detach(Stmt *p_stmt) {
	ERR_FAIL_NULL(p_stmt);
	Stmt::Block *block = get_block(p_stmt->parent, p_stmt->parent_block);
	if (block) {
		const int at = block->find(p_stmt);
		if (at >= 0) {
			block->remove_at(at);
		}
	}
	p_stmt->parent = nullptr;
	p_stmt->parent_block = 0;
}

void Tree::erase(Stmt *p_stmt) {
	ERR_FAIL_NULL(p_stmt);
	detach(p_stmt);
	Stmt::Block one;
	one.push_back(p_stmt);
	_free_block(one);
}

Error Tree::move(Stmt *p_stmt, Stmt *p_parent, int p_block, int p_index) {
	ERR_FAIL_NULL_V(p_stmt, ERR_INVALID_PARAMETER);
	// Never into itself.
	for (Stmt *s = p_parent; s; s = s->parent) {
		ERR_FAIL_COND_V_MSG(s == p_stmt, ERR_INVALID_PARAMETER, "Dialogue: a statement cannot be moved into itself.");
	}
	// An index in the block it leaves counts from before it left.
	if (p_stmt->parent == p_parent && p_stmt->parent_block == p_block) {
		Stmt::Block *block = get_block(p_parent, p_block);
		const int at = block ? block->find(p_stmt) : -1;
		if (at >= 0 && p_index > at) {
			p_index--;
		}
	}
	detach(p_stmt);
	return insert(p_parent, p_block, p_index, p_stmt);
}

static void _collect(const Stmt::Block &p_block, StmtType p_type, Vector<Stmt *> &r_out) {
	for (uint32_t i = 0; i < p_block.size(); i++) {
		Stmt *s = p_block[i];
		if (s->type == p_type) {
			r_out.push_back(s);
		}
		for (uint32_t b = 0; b < s->blocks.size(); b++) {
			_collect(s->blocks[b], p_type, r_out);
		}
	}
}

Vector<Stmt *> Tree::find_all(StmtType p_type) const {
	Vector<Stmt *> out;
	_collect(root, p_type, out);
	return out;
}

Stmt *Tree::find_top(StmtType p_type, const String &p_name) const {
	for (uint32_t i = 0; i < root.size(); i++) {
		if (root[i]->type == p_type && root[i]->name == p_name) {
			return root[i];
		}
	}
	return nullptr;
}

void Tree::get_layout(const String &p_name, double &r_x, double &r_y, bool &r_found) const {
	r_found = false;
	for (int i = 0; i < layout.size(); i++) {
		if (layout[i].name == p_name) {
			r_x = layout[i].x;
			r_y = layout[i].y;
			r_found = true;
			return;
		}
	}
}

void Tree::set_layout(const String &p_name, double p_x, double p_y) {
	for (int i = 0; i < layout.size(); i++) {
		if (layout[i].name == p_name) {
			layout.write[i].x = p_x;
			layout.write[i].y = p_y;
			return;
		}
	}
	LayoutEntry e;
	e.name = p_name;
	e.x = p_x;
	e.y = p_y;
	layout.push_back(e);
}

void Tree::remove_layout(const String &p_name) {
	for (int i = 0; i < layout.size(); i++) {
		if (layout[i].name == p_name) {
			layout.remove_at(i);
			return;
		}
	}
}

static void _walk_translatable(const Stmt::Block &p_block, Vector<Stmt *> &r_out) {
	for (uint32_t i = 0; i < p_block.size(); i++) {
		Stmt *s = p_block[i];
		if (s->type == ST_LINE || s->type == ST_CHOICE) {
			r_out.push_back(s);
		}
		for (uint32_t b = 0; b < s->blocks.size(); b++) {
			_walk_translatable(s->blocks[b], r_out);
		}
	}
}

// The number at the end of an ID such as `mar-0012`, or -1.
static int _id_number(const String &p_id) {
	const int dash = p_id.rfind_char('-');
	const String tail = dash >= 0 ? p_id.substr(dash + 1) : p_id;
	return tail.is_valid_int() ? tail.to_int() : -1;
}

int Tree::assign_line_ids(const String &p_prefix) {
	Vector<Stmt *> all;
	_walk_translatable(root, all);
	int highest = next_line_id;
	for (int i = 0; i < all.size(); i++) {
		const String id = all[i]->get_tag("id");
		if (!id.is_empty()) {
			highest = MAX(highest, _id_number(id));
		}
	}
	int made = 0;
	for (int i = 0; i < all.size(); i++) {
		if (all[i]->has_tag("id") && !all[i]->get_tag("id").is_empty()) {
			continue;
		}
		highest++;
		all[i]->set_tag("id", p_prefix + "-" + itos(highest).lpad(4, "0"));
		made++;
	}
	next_line_id = highest;
	return made;
}

int Tree::rename_target(const String &p_old, const String &p_new) {
	int changed = 0;
	Vector<Stmt *> jumps = find_all(ST_JUMP);
	jumps.append_array(find_all(ST_CALL));
	for (int i = 0; i < jumps.size(); i++) {
		Stmt *s = jumps[i];
		String file, node;
		split_target(s->target, file, node);
		if (file.is_empty() && node == p_old) {
			s->target = p_new;
			changed++;
		}
	}
	for (int i = 0; i < layout.size(); i++) {
		if (layout[i].name == p_old) {
			layout.write[i].name = p_new;
		}
	}
	Vector<Stmt *> nodes = find_all(ST_NODE);
	nodes.append_array(find_all(ST_POOL));
	for (int i = 0; i < nodes.size(); i++) {
		if (nodes[i]->name == p_old) {
			nodes[i]->name = p_new;
		}
	}
	return changed;
}

// ---------------------------------------------------------------------------------------------------------------------------
// Equality and copy

static bool _pairs_equal(const Vector<Pair> &p_a, const Vector<Pair> &p_b) {
	if (p_a.size() != p_b.size()) {
		return false;
	}
	for (int i = 0; i < p_a.size(); i++) {
		if (p_a[i].key != p_b[i].key || p_a[i].value != p_b[i].value) {
			return false;
		}
	}
	return true;
}

static bool _blocks_equal(const Stmt::Block &p_a, const Stmt::Block &p_b);

static bool _stmt_equal(const Stmt *p_a, const Stmt *p_b) {
	if (p_a->type != p_b->type || p_a->blank_before != p_b->blank_before || p_a->name != p_b->name || p_a->display != p_b->display ||
			p_a->speaker != p_b->speaker || p_a->mood != p_b->mood || p_a->text != p_b->text || p_a->comment != p_b->comment || p_a->expr != p_b->expr ||
			p_a->op != p_b->op || p_a->target != p_b->target || p_a->args != p_b->args || p_a->notes != p_b->notes ||
			p_a->cond != p_b->cond || p_a->once != p_b->once || p_a->fallback != p_b->fallback || p_a->locked != p_b->locked ||
			p_a->locked_reason != p_b->locked_reason || !Math::is_equal_approx(p_a->cooldown, p_b->cooldown) ||
			!Math::is_equal_approx(p_a->actor_cooldown, p_b->actor_cooldown) || p_a->has_priority != p_b->has_priority || (p_a->has_priority && p_a->priority != p_b->priority) ||
			!Math::is_equal_approx(p_a->weight, p_b->weight) || p_a->interrupt != p_b->interrupt || p_a->hold != p_b->hold ||
			p_a->braced != p_b->braced || p_a->elif != p_b->elif || p_a->is_note != p_b->is_note ||
			!_pairs_equal(p_a->tags, p_b->tags) || !_pairs_equal(p_a->props, p_b->props) || p_a->blocks.size() != p_b->blocks.size()) {
		return false;
	}
	for (uint32_t i = 0; i < p_a->blocks.size(); i++) {
		if (!_blocks_equal(p_a->blocks[i], p_b->blocks[i])) {
			return false;
		}
	}
	return true;
}

static bool _blocks_equal(const Stmt::Block &p_a, const Stmt::Block &p_b) {
	if (p_a.size() != p_b.size()) {
		return false;
	}
	for (uint32_t i = 0; i < p_a.size(); i++) {
		if (!_stmt_equal(p_a[i], p_b[i])) {
			return false;
		}
	}
	return true;
}

bool Tree::equals(const Tree &p_other) const {
	if (!_blocks_equal(root, p_other.root) || layout.size() != p_other.layout.size() || next_line_id != p_other.next_line_id) {
		return false;
	}
	for (int i = 0; i < layout.size(); i++) {
		if (layout[i].name != p_other.layout[i].name || !Math::is_equal_approx(layout[i].x, p_other.layout[i].x) ||
				!Math::is_equal_approx(layout[i].y, p_other.layout[i].y)) {
			return false;
		}
	}
	return true;
}

static Stmt *_clone(Tree &p_into, const Stmt *p_src) {
	Stmt *s = p_into.make(p_src->type);
	const int id = s->id;
	s->blocks.clear();
	*s = *p_src;
	s->id = id;
	p_into.index[id] = s;
	s->parent = nullptr;
	s->blocks.clear();
	s->blocks.resize(p_src->blocks.size());
	for (uint32_t b = 0; b < p_src->blocks.size(); b++) {
		for (uint32_t i = 0; i < p_src->blocks[b].size(); i++) {
			Stmt *c = _clone(p_into, p_src->blocks[b][i]);
			c->parent = s;
			c->parent_block = b;
			s->blocks[b].push_back(c);
		}
	}
	return s;
}

void Tree::copy_from(const Tree &p_other) {
	clear();
	for (uint32_t i = 0; i < p_other.root.size(); i++) {
		root.push_back(_clone(*this, p_other.root[i]));
	}
	layout = p_other.layout;
	next_line_id = p_other.next_line_id;
}

// ---------------------------------------------------------------------------------------------------------------------------
// Parser

namespace {

struct Parser {
	Tree &tree;
	Vector<Diagnostic> &diags;
	Vector<String> lines;
	int pos = 0;
	bool pending_blank = false;
	String elif_comment; // the comment after the `} else if x {` that read_if is about to open

	enum Term {
		T_EOF,
		T_CLOSE,
		T_ELSE,
		T_ELIF,
	};

	Parser(Tree &p_tree, Vector<Diagnostic> &p_diags) :
			tree(p_tree), diags(p_diags) {}

	void error(int p_line, int p_col, const String &p_code, const String &p_message, Diagnostic::Severity p_sev = Diagnostic::SEV_ERROR) {
		Diagnostic d;
		d.line = p_line;
		d.column = p_col;
		d.severity = p_sev;
		d.code = p_code;
		d.message = p_message;
		diags.push_back(d);
	}

	static bool match_speaker_line(const String &p_t, String &r_speaker, String &r_mood, String &r_text) {
		const int n = p_t.length();
		if (n == 0 || !_is_ident_start(p_t[0])) {
			return false;
		}
		int i = 0;
		while (i < n && _is_ident_char(p_t[i])) {
			i++;
		}
		const String id = p_t.substr(0, i);
		int j = i;
		while (j < n && _is_space(p_t[j])) {
			j++;
		}
		String mood;
		if (j < n && p_t[j] == '(') {
			const int close = p_t.find_char(')', j);
			if (close < 0) {
				return false;
			}
			mood = p_t.substr(j + 1, close - j - 1).strip_edges();
			if (mood.is_empty() || mood.contains_char(':')) {
				return false;
			}
			j = close + 1;
			while (j < n && _is_space(p_t[j])) {
				j++;
			}
		}
		if (j >= n || p_t[j] != ':') {
			return false;
		}
		r_speaker = id;
		r_mood = mood;
		r_text = p_t.substr(j + 1).strip_edges();
		return true;
	}

	// Does p_prefix end in something the tail of a line or choice reads: a modifier group, or a tag?
	static bool ends_in_tail(const String &p_prefix) {
		Tree scratch;
		Vector<Diagnostic> scratch_diags;
		Parser parser(scratch, scratch_diags);
		Stmt dummy;
		String p = p_prefix.strip_edges();
		const int before = p.length();
		parser.parse_tail(p, &dummy, 0, 0);
		return p.length() < before;
	}

	// A comment after a line or choice. Speech may hold `//` (a web address, a pause mark), so a `//` with white space before it starts a
	// comment only after something the tail reads (a modifier, a tag, or for a choice the `{` of its body). r_at is where the `//` is.
	static bool cut_speech_comment(const String &p_s, bool p_choice, String &r_head, String &r_comment, int &r_at) {
		const int n = p_s.length();
		for (int i = 1; i + 1 < n; i++) {
			if (p_s[i] != '/' || p_s[i + 1] != '/' || !_is_space(p_s[i - 1])) {
				continue;
			}
			const String prefix = p_s.substr(0, i).strip_edges();
			if (prefix.is_empty() || !((p_choice && prefix.ends_with("{")) || ends_in_tail(prefix))) {
				continue;
			}
			r_head = prefix;
			r_comment = p_s.substr(i + 2).strip_edges(false, true);
			r_at = i;
			return true;
		}
		return false;
	}

	// The escape for a `//` in speech that would be read as a comment: `\//` is `//`, `\\//` is `\//`, where the backslashes start at white space.
	static String unescape_slashes(const String &p_t) {
		if (!p_t.contains("//")) {
			return p_t;
		}
		String out;
		const int n = p_t.length();
		int i = 0;
		while (i < n) {
			if (p_t[i] == '\\' && (i == 0 || _is_space(p_t[i - 1]))) {
				int j = i;
				while (j < n && p_t[j] == '\\') {
					j++;
				}
				const bool slashes = j + 1 < n && p_t[j] == '/' && p_t[j + 1] == '/';
				out += p_t.substr(i, j - i - (slashes ? 1 : 0));
				i = j;
				continue;
			}
			out += p_t[i];
			i++;
		}
		return out;
	}

	// The inverse of unescape_slashes for the text a writer puts in a line or choice: a `//` that follows white space and would be read as a comment
	// gets a backslash, and one that has backslashes already gets one more.
	static String escape_slashes(const String &p_t, bool p_choice) {
		if (!p_t.contains("//")) {
			return p_t;
		}
		String out;
		const int n = p_t.length();
		int i = 0;
		while (i < n) {
			if (p_t[i] == '/' && i + 1 < n && p_t[i + 1] == '/') {
				int b = 0;
				while (b < out.length() && out[out.length() - 1 - b] == '\\') {
					b++;
				}
				const int start = out.length() - b;
				const bool after_space = start > 0 && _is_space(out[start - 1]);
				if (b >= 1 && (start == 0 || after_space)) {
					out += "\\";
				} else if (b == 0 && after_space) {
					String head, comment;
					int at = 0;
					if (cut_speech_comment(out + "//", p_choice, head, comment, at)) {
						out += "\\";
					}
				}
				out += "//";
				i += 2;
				continue;
			}
			out += p_t[i];
			i++;
		}
		return out;
	}

	// Is p_s[p_from..] one bracket group that ends the string? (Quotes keep brackets from counting.)
	static bool bracket_group_to_end(const String &p_s, int p_from) {
		int depth = 0;
		bool in_quote = false;
		for (int i = p_from; i < p_s.length(); i++) {
			const char32_t c = p_s[i];
			if (in_quote) {
				if (c == '\\') {
					i++;
				} else if (c == '"') {
					in_quote = false;
				}
				continue;
			}
			if (c == '"') {
				in_quote = true;
			} else if (c == '[') {
				depth++;
			} else if (c == ']') {
				depth--;
				if (depth == 0) {
					return i == p_s.length() - 1;
				}
			}
		}
		return false;
	}

	static bool is_tag_token(const String &p_tok) {
		if (p_tok.length() < 2 || p_tok[0] != '#' || !_is_ident_start(p_tok[1])) {
			return false;
		}
		int i = 2;
		while (i < p_tok.length() && (_is_ident_char(p_tok[i]) || p_tok[i] == '-')) {
			i++;
		}
		return i == p_tok.length() || p_tok[i] == ':';
	}

	// Takes the trailing `[modifiers]` and `#tags` off p_s and puts them on the statement.
	void parse_tail(String &r_s, Stmt *p_stmt, int p_line, int p_col, bool p_allow_tags = true) {
		Vector<Pair> tags_rev;
		while (true) {
			r_s = r_s.strip_edges();
			if (r_s.is_empty()) {
				break;
			}
			if (r_s.ends_with("]")) {
				bool taken = false;
				int p = r_s.rfind_char('[');
				while (p >= 0) {
					if ((p == 0 || _is_space(r_s[p - 1])) && bracket_group_to_end(r_s, p)) {
						const String body = r_s.substr(p + 1, r_s.length() - p - 2).strip_edges();
						if (apply_modifier(body, p_stmt, p_line, p_col)) {
							r_s = r_s.substr(0, p);
							taken = true;
							break;
						}
					}
					p = p > 0 ? r_s.rfind_char('[', p - 1) : -1;
				}
				if (taken) {
					continue;
				}
				break;
			}
			// A tag: the last word of the text, `#name` or `#name:value`.
			int ws = r_s.length();
			while (ws > 0 && !_is_space(r_s[ws - 1])) {
				ws--;
			}
			const String tok = r_s.substr(ws);
			if (p_allow_tags && is_tag_token(tok)) {
				Pair pr;
				const int colon = tok.find_char(':');
				pr.key = colon < 0 ? tok.substr(1) : tok.substr(1, colon - 1);
				pr.value = colon < 0 ? String() : tok.substr(colon + 1);
				tags_rev.push_back(pr);
				r_s = r_s.substr(0, ws);
				continue;
			}
			break;
		}
		for (int i = tags_rev.size() - 1; i >= 0; i--) {
			p_stmt->tags.push_back(tags_rev[i]);
		}
	}

	// A modifier group's inside. False when it is not one (the text then keeps its brackets: BBCode).
	bool apply_modifier(const String &p_body, Stmt *p_stmt, int p_line, int p_col) {
		if (p_body == "once") {
			p_stmt->once = true;
			return true;
		}
		if (p_body == "fallback") {
			p_stmt->fallback = true;
			return true;
		}
		if (p_body.begins_with("if ") || p_body.begins_with("if\t")) {
			const String e = p_body.substr(3).strip_edges();
			if (e.is_empty()) {
				return false;
			}
			p_stmt->cond = e;
			return true;
		}
		if (p_body == "locked" || p_body.begins_with("locked ") || p_body.begins_with("locked\t")) {
			p_stmt->locked = true;
			String reason = p_body.substr(6).strip_edges();
			if (reason.length() >= 2 && reason.begins_with("\"") && reason.ends_with("\"")) {
				reason = reason.substr(1, reason.length() - 2).replace("\\\"", "\"").replace("\\\\", "\\");
			}
			p_stmt->locked_reason = reason;
			return true;
		}
		if (p_body.begins_with("cooldown ") || p_body.begins_with("cooldown\t")) {
			const double d = parse_duration(p_body.substr(9));
			if (d < 0.0) {
				error(p_line, p_col, "parse.cooldown", "A cooldown is a duration such as 20s, 500ms or 2m.");
				return true;
			}
			p_stmt->cooldown = d;
			return true;
		}
		if (p_body.begins_with("actor_cooldown ") || p_body.begins_with("actor_cooldown\t")) {
			const double d = parse_duration(p_body.substr(15));
			if (d < 0.0) {
				error(p_line, p_col, "parse.cooldown", "An actor cooldown is a duration such as 8s, 500ms or 2m.");
				return true;
			}
			p_stmt->actor_cooldown = d;
			return true;
		}
		if (p_body.begins_with("priority ") || p_body.begins_with("priority\t")) {
			const String v = p_body.substr(9).strip_edges();
			if (!v.is_valid_int()) {
				error(p_line, p_col, "parse.priority", "A priority is a whole number, such as [priority 2].");
				return true;
			}
			p_stmt->has_priority = true;
			p_stmt->priority = v.to_int();
			return true;
		}
		if (p_body.begins_with("weight ") || p_body.begins_with("weight\t")) {
			const String v = p_body.substr(7).strip_edges();
			if (!v.is_valid_float() || v.to_float() <= 0.0) {
				error(p_line, p_col, "parse.weight", "A weight is a number above zero, such as [weight 3].");
				return true;
			}
			p_stmt->weight = v.to_float();
			return true;
		}
		if (p_body == "interrupt") {
			p_stmt->interrupt = true;
			return true;
		}
		if (p_body == "hold") {
			p_stmt->hold = true;
			return true;
		}
		return false;
	}

	static void split_header_end(String &r_t, bool &r_braced) {
		r_t = r_t.strip_edges();
		r_braced = false;
		if (r_t.ends_with("{")) {
			r_braced = true;
			r_t = r_t.substr(0, r_t.length() - 1).strip_edges();
		}
	}

	// Reads statements up to the `}` that closes the block (or the end of the file). p_top: the file's top level.
	Term parse_block(Stmt::Block &r_out, Stmt *p_owner, int p_block, bool p_top, String &r_elif_expr, int &r_close_line) {
		Vector<Stmt *> pending_notes;
		Term term = T_EOF;
		const int count_before = r_out.size();
		while (pos < lines.size()) {
			const String raw = lines[pos];
			const int line_no = pos + 1;
			const String t = raw.strip_edges();
			int col = 1;
			while (col <= raw.length() && _is_space(raw[col - 1])) {
				col++;
			}
			if (t.is_empty()) {
				pending_blank = true;
				pos++;
				continue;
			}
			if (t.begins_with("//@layout")) {
				const Vector<Word> w = _split_words(t.substr(9));
				if (w.size() == 3 && w[1].text.is_valid_float() && w[2].text.is_valid_float()) {
					tree.set_layout(w[0].text, w[1].text.to_float(), w[2].text.to_float());
				} else {
					error(line_no, col, "parse.layout", "A layout line is `//@layout node x y`.", Diagnostic::SEV_WARNING);
				}
				pos++;
				continue;
			}
			if (t.begins_with("//@next-id")) {
				tree.next_line_id = t.substr(10).strip_edges().to_int();
				pos++;
				continue;
			}
			if (t.begins_with("}")) {
				String rest = t.substr(1).strip_edges();
				String rest_comment;
				_cut_code_comment(rest, true, rest_comment);
				pos++;
				if (p_top) {
					error(line_no, col, "parse.close", "This `}` closes nothing.");
					continue;
				}
				r_close_line = line_no;
				if (rest.is_empty() && rest_comment.is_empty()) {
					term = T_CLOSE;
				} else if (rest.begins_with("else if ") && rest.ends_with("{")) {
					term = T_ELIF;
					r_elif_expr = rest.substr(8, rest.length() - 9).strip_edges();
					elif_comment = rest_comment;
				} else if (!rest_comment.is_empty() && (rest.is_empty() || rest == "else {")) {
					error(line_no, col, "parse.close", "A `}` or `} else {` line cannot take a comment: put it on the line above, or on the line that opens the block.");
					term = rest.is_empty() ? T_CLOSE : T_ELSE;
				} else if (rest == "else {") {
					term = T_ELSE;
				} else {
					error(line_no, col, "parse.close", "After `}` only `else {` or `else if condition {` can follow on the same line.");
					term = T_CLOSE;
				}
				break;
			}

			// Taken before the statement is read: a statement with a body reads that body first.
			const bool blank_above = pending_blank;
			pending_blank = false;
			Stmt *s = parse_statement(t, line_no, col);
			if (!s) {
				continue;
			}
			s->blank_before = blank_above;

			if (s->type == ST_COMMENT && s->is_note) {
				pending_notes.push_back(s);
				continue;
			}
			if (s->type == ST_COMMENT && !r_out.is_empty() && r_out[r_out.size() - 1]->type == ST_CHOICES && pending_notes.is_empty() &&
					next_significant_is_choice()) {
				attach(r_out[r_out.size() - 1], 0, s);
				continue;
			}

			if (!pending_notes.is_empty()) {
				if (s->type == ST_LINE || s->type == ST_CHOICE) {
					s->blank_before = pending_notes[0]->blank_before;
					for (int i = 0; i < pending_notes.size(); i++) {
						s->notes.push_back(pending_notes[i]->text);
						tree.erase_detached(pending_notes[i]);
					}
				} else {
					for (int i = 0; i < pending_notes.size(); i++) {
						place(r_out, p_owner, p_block, pending_notes[i]);
					}
				}
				pending_notes.clear();
			}

			if (s->type == ST_CHOICE) {
				Stmt *group = nullptr;
				if (!r_out.is_empty() && r_out[r_out.size() - 1]->type == ST_CHOICES) {
					group = r_out[r_out.size() - 1];
				}
				if (!group) {
					group = tree.make(ST_CHOICES);
					group->line = s->line;
					group->column = s->column;
					group->blank_before = s->blank_before;
					s->blank_before = false;
					place(r_out, p_owner, p_block, group);
				}
				attach(group, 0, s);
				continue;
			}
			place(r_out, p_owner, p_block, s);
		}
		for (int i = 0; i < pending_notes.size(); i++) {
			place(r_out, p_owner, p_block, pending_notes[i]);
		}
		if (count_before == 0 && !r_out.is_empty()) {
			r_out[0]->blank_before = false; // A blank line right after `{` is not kept.
		}
		pending_blank = false;
		return term;
	}

	bool next_significant_is_choice() const {
		for (int i = pos + 1; i < lines.size(); i++) {
			const String t = lines[i].strip_edges();
			if (t.is_empty() || (t.begins_with("//") && !t.begins_with("//:"))) {
				continue;
			}
			return (t == "-" || t.begins_with("- ")) && !t.begins_with("->");
		}
		return false;
	}

	void place(Stmt::Block &r_out, Stmt *p_owner, int p_block, Stmt *p_stmt) {
		p_stmt->parent = p_owner;
		p_stmt->parent_block = p_block;
		r_out.push_back(p_stmt);
	}

	void attach(Stmt *p_parent, int p_block, Stmt *p_child) {
		p_child->parent = p_parent;
		p_child->parent_block = p_block;
		p_parent->blocks[p_block].push_back(p_child);
	}

	// Reads a block for p_stmt (its `{` is on the line just read).
	void read_body(Stmt *p_stmt, int p_block) {
		String elif;
		int close_line = 0;
		const int opened = p_stmt->line;
		pending_blank = false;
		const Term term = parse_block(p_stmt->blocks[p_block], p_stmt, p_block, false, elif, close_line);
		if (term == T_EOF) {
			error(opened, p_stmt->column, "parse.unclosed", "This block is never closed: a `}` is missing.");
		} else if (term != T_CLOSE) {
			error(close_line, 1, "parse.else", "`else` belongs to an `if`.");
		}
	}

	void read_if(Stmt *p_stmt) {
		String elif;
		int close_line = 0;
		const int opened = p_stmt->line;
		pending_blank = false;
		Term term = parse_block(p_stmt->blocks[0], p_stmt, 0, false, elif, close_line);
		if (term == T_EOF) {
			error(opened, p_stmt->column, "parse.unclosed", "This block is never closed: a `}` is missing.");
			return;
		}
		if (term == T_ELSE) {
			p_stmt->blocks.resize(2);
			String elif2;
			pending_blank = false;
			const Term t2 = parse_block(p_stmt->blocks[1], p_stmt, 1, false, elif2, close_line);
			if (t2 == T_EOF) {
				error(close_line, 1, "parse.unclosed", "This `else` block is never closed: a `}` is missing.");
			} else if (t2 != T_CLOSE) {
				error(close_line, 1, "parse.else", "An `else` block cannot be followed by another `else`.");
			}
		} else if (term == T_ELIF) {
			p_stmt->blocks.resize(2);
			Stmt *nested = tree.make(ST_IF);
			nested->line = close_line;
			nested->column = 1;
			nested->expr = elif;
			nested->elif = true;
			nested->comment = elif_comment;
			elif_comment = String();
			place(p_stmt->blocks[1], p_stmt, 1, nested);
			if (elif.is_empty()) {
				error(close_line, 1, "parse.if", "`else if` needs a condition.");
			}
			read_if(nested);
		}
	}

	Stmt *parse_statement(const String &p_t, int p_line, int p_col) {
		// Comments
		if (p_t.begins_with("//")) {
			Stmt *s = tree.make(ST_COMMENT);
			s->line = p_line;
			s->column = p_col;
			if (p_t.begins_with("//:")) {
				s->is_note = true;
				s->text = p_t.substr(3);
			} else {
				s->text = p_t.substr(2);
			}
			pos++;
			return s;
		}

		String speaker, mood, rest;
		if (match_speaker_line(p_t, speaker, mood, rest)) {
			Stmt *s = tree.make(ST_LINE);
			s->line = p_line;
			s->column = p_col;
			s->speaker = speaker;
			s->mood = mood;
			String head;
			int comment_at = 0;
			if (cut_speech_comment(rest, false, head, s->comment, comment_at)) {
				rest = head;
			}
			parse_tail(rest, s, p_line, p_col);
			s->text = unescape_slashes(rest);
			pos++;
			return s;
		}

		// Choices
		if ((p_t == "-" || p_t.begins_with("- ") || p_t.begins_with("-\t")) && !p_t.begins_with("->")) {
			Stmt *s = tree.make(ST_CHOICE);
			s->line = p_line;
			s->column = p_col;
			String rest2 = p_t.substr(1);
			String head;
			int comment_at = 0;
			if (cut_speech_comment(rest2, true, head, s->comment, comment_at)) {
				rest2 = head;
			}
			bool braced = false;
			split_header_end(rest2, braced);
			parse_tail(rest2, s, p_line, p_col);
			s->text = unescape_slashes(rest2);
			s->braced = braced;
			pos++;
			if (braced) {
				read_body(s, 0);
			} else {
				s->blocks.clear();
			}
			return s;
		}

		// Jumps
		if (p_t.begins_with("->")) {
			Stmt *s = tree.make(ST_JUMP);
			s->line = p_line;
			s->column = p_col;
			String target = p_t.substr(2).strip_edges();
			_cut_code_comment(target, false, s->comment);
			s->target = target;
			if (s->target.is_empty()) {
				error(p_line, p_col, "parse.jump", "A jump needs a target: `-> node`, `-> file:node` or `-> END`.");
			}
			pos++;
			return s;
		}

		// Keyword statements
		int wend = 0;
		while (wend < p_t.length() && _is_ident_char(p_t[wend])) {
			wend++;
		}
		const String word = p_t.substr(0, wend);
		String rest3 = p_t.substr(wend).strip_edges();
		const bool spaced = wend < p_t.length() && _is_space(p_t[wend]);
		String comment; // after the code, on the same line
		if (spaced) {
			_cut_code_comment(rest3, word == "if" || word == "set" || word == "do" || word == "node" || word == "pool", comment);
		}

		if (word == "use" && spaced) {
			Stmt *s = tree.make(ST_USE_CAST);
			s->comment = comment;
			s->line = p_line;
			s->column = p_col;
			const Vector<Word> w = _split_words(rest3);
			if (w.size() == 2 && w[0].text == "cast") {
				s->name = w[1].text;
			} else {
				error(p_line, p_col, "parse.use", "`use` is `use cast \"res://path.cast\"`.");
			}
			pos++;
			return s;
		}
		if (word == "speaker" && spaced) {
			Stmt *s = tree.make(ST_SPEAKER);
			s->comment = comment;
			s->line = p_line;
			s->column = p_col;
			const Vector<Word> w = _split_words(rest3);
			if (w.is_empty() || !is_identifier(w[0].text)) {
				error(p_line, p_col, "parse.speaker", "A speaker declaration is `speaker id \"Display name\" portrait:res://a.png`.");
			} else {
				s->name = w[0].text;
			}
			for (int i = 1; i < w.size(); i++) {
				const String &raw = w[i].raw;
				int k = 0;
				while (k < raw.length() && _is_ident_char(raw[k])) {
					k++;
				}
				if (k > 0 && k < raw.length() && raw[k] == ':' && _is_ident_start(raw[0])) {
					Pair pr;
					pr.key = raw.substr(0, k);
					pr.value = w[i].text.substr(k + 1);
					s->props.push_back(pr);
				} else if (s->display.is_empty()) {
					s->display = w[i].text;
				} else {
					error(p_line, p_col, "parse.speaker", "Unexpected `" + raw + "` in a speaker declaration.");
				}
			}
			pos++;
			return s;
		}
		if ((word == "node" || word == "pool") && spaced) {
			Stmt *s = tree.make(word == "node" ? ST_NODE : ST_POOL);
			s->comment = comment;
			s->line = p_line;
			s->column = p_col;
			String head = rest3;
			bool braced = false;
			split_header_end(head, braced);
			if (!braced) {
				error(p_line, p_col, "parse.header", "`" + word + "` needs a `{` at the end of its line.");
			}
			int e = 0;
			while (e < head.length() && _is_ident_char(head[e])) {
				e++;
			}
			s->name = head.substr(0, e);
			if (s->name.is_empty()) {
				error(p_line, p_col, "parse.header", "A " + word + " needs a name.");
			}
			String after = head.substr(e).strip_edges();
			if (after.begins_with("when ") || after.begins_with("when\t")) {
				String ex = after.substr(5).strip_edges();
				parse_tail(ex, s, p_line, p_col, false);
				s->expr = ex;
			} else {
				parse_tail(after, s, p_line, p_col, false);
				if (!after.is_empty()) {
					error(p_line, p_col, "parse.header", "Unexpected `" + after + "` after the name.");
				}
			}
			pos++;
			if (braced) {
				read_body(s, 0);
			}
			return s;
		}
		if (word == "if" && spaced) {
			Stmt *s = tree.make(ST_IF);
			s->comment = comment;
			s->line = p_line;
			s->column = p_col;
			String head = rest3;
			bool braced = false;
			split_header_end(head, braced);
			if (!braced) {
				error(p_line, p_col, "parse.header", "`if` needs a `{` at the end of its line.");
			}
			s->expr = head;
			if (head.is_empty()) {
				error(p_line, p_col, "parse.if", "`if` needs a condition.");
			}
			pos++;
			if (braced) {
				read_if(s);
			}
			return s;
		}
		if (word == "set" && spaced) {
			Stmt *s = tree.make(ST_SET);
			s->comment = comment;
			s->line = p_line;
			s->column = p_col;
			// The first assignment operator outside quotes.
			int op_at = -1;
			int op_len = 0;
			bool in_quote = false;
			for (int i = 0; i < rest3.length(); i++) {
				const char32_t c = rest3[i];
				if (c == '"') {
					in_quote = !in_quote;
				}
				if (in_quote) {
					continue;
				}
				if (c == '=' && (i + 1 >= rest3.length() || rest3[i + 1] != '=')) {
					op_at = i;
					op_len = 1;
					if (i > 0 && (rest3[i - 1] == '+' || rest3[i - 1] == '-' || rest3[i - 1] == '*' || rest3[i - 1] == '/')) {
						op_at = i - 1;
						op_len = 2;
					}
					break;
				}
			}
			if (op_at <= 0) {
				error(p_line, p_col, "parse.set", "`set` is `set name = expression` (also `+=`, `-=`, `*=`, `/=`).");
				s->name = rest3;
				s->op = "=";
			} else {
				s->name = rest3.substr(0, op_at).strip_edges();
				s->op = rest3.substr(op_at, op_len);
				s->expr = rest3.substr(op_at + op_len).strip_edges();
				if (s->expr.is_empty()) {
					error(p_line, p_col, "parse.set", "`set` needs a value after the operator.");
				}
			}
			pos++;
			return s;
		}
		if (word == "do" && spaced) {
			Stmt *s = tree.make(ST_DO);
			s->comment = comment;
			s->line = p_line;
			s->column = p_col;
			s->expr = rest3;
			pos++;
			return s;
		}
		if (word == "cue" && spaced) {
			Stmt *s = tree.make(ST_CUE);
			s->comment = comment;
			s->line = p_line;
			s->column = p_col;
			const Vector<Word> w = _split_words(rest3);
			if (w.is_empty()) {
				error(p_line, p_col, "parse.cue", "A cue needs a name: `cue camera close_up marra`.");
			} else {
				s->name = w[0].text;
				for (int i = 1; i < w.size(); i++) {
					s->args.push_back(w[i].text);
				}
			}
			pos++;
			return s;
		}
		if (word == "call" && spaced) {
			Stmt *s = tree.make(ST_CALL);
			s->comment = comment;
			s->line = p_line;
			s->column = p_col;
			s->target = rest3;
			if (rest3.is_empty()) {
				error(p_line, p_col, "parse.call", "`call` needs a target: `call node` or `call file:node`.");
			}
			pos++;
			return s;
		}

		error(p_line, p_col, "parse.unexpected",
				"This line is not a speaker line (`name: text`), a choice (`- text`), or a command (`set`, `do`, `cue`, `call`, `if`, `->`).");
		pos++;
		return nullptr;
	}
};

} // namespace

void Tree::parse(const String &p_text, Vector<Diagnostic> &r_diagnostics) {
	clear();
	Parser p(*this, r_diagnostics);
	String text = p_text;
	if (text.begins_with(String::chr(0xFEFF))) {
		text = text.substr(1);
	}
	p.lines = text.replace("\r\n", "\n").replace("\r", "\n").split("\n", true);
	String elif;
	int close_line = 0;
	p.parse_block(root, nullptr, 0, true, elif, close_line);
}

void Tree::erase_detached(Stmt *p_stmt) {
	Stmt::Block one;
	one.push_back(p_stmt);
	_free_block(one);
}

// ---------------------------------------------------------------------------------------------------------------------------
// Highlighting

static bool _read_tag(const String &p_text, int p_at, String &r_body, int &r_end);

static void _add_span(Vector<HighlightSpan> &r_spans, int p_start, int p_end, HighlightKind p_kind) {
	if (p_end <= p_start) {
		return;
	}
	HighlightSpan s;
	s.start = p_start;
	s.end = p_end;
	s.kind = p_kind;
	r_spans.push_back(s);
}

// The text part of a line: `{expr}` and BBCode marked.
static void _highlight_text(const String &p_line, int p_from, int p_to, Vector<HighlightSpan> &r_spans) {
	const String text = p_line.substr(p_from, p_to - p_from);
	Vector<Interpolation> found;
	find_interpolations(text, found);
	for (int i = 0; i < found.size(); i++) {
		_add_span(r_spans, p_from + found[i].start, p_from + found[i].end, HK_INTERP);
	}
	int i = 0;
	while (i < text.length()) {
		if (text[i] == '[') {
			String body;
			int end = 0;
			if (_read_tag(text, i, body, end)) {
				_add_span(r_spans, p_from + i, p_from + end, HK_BBCODE);
				i = end;
				continue;
			}
		}
		i++;
	}
}

static void _highlight_tail(const String &p_line, int p_from, Vector<HighlightSpan> &r_spans) {
	int i = p_from;
	const int n = p_line.length();
	while (i < n) {
		if (p_line[i] == '[') {
			int depth = 0;
			bool in_quote = false;
			int j = i;
			for (; j < n; j++) {
				const char32_t c = p_line[j];
				if (in_quote) {
					if (c == '\\') {
						j++;
					} else if (c == '"') {
						in_quote = false;
					}
				} else if (c == '"') {
					in_quote = true;
				} else if (c == '[') {
					depth++;
				} else if (c == ']') {
					depth--;
					if (depth == 0) {
						break;
					}
				}
			}
			_add_span(r_spans, i, MIN(j + 1, n), HK_MODIFIER);
			i = j + 1;
		} else if (p_line[i] == '#') {
			int j = i;
			while (j < n && !_is_space(p_line[j]) && p_line[j] != '{') {
				j++;
			}
			_add_span(r_spans, i, j, p_line.substr(i, 4) == "#id:" ? HK_ID : HK_TAG);
			i = j;
		} else {
			i++;
		}
	}
}

static void _highlight_code(const String &p_line, Vector<HighlightSpan> &r_spans);

// Where the comment after code starts in p_line (the `//`), or -1.
static int _trailing_comment_at(const String &p_line) {
	const int n = p_line.length();
	int lead = 0;
	while (lead < n && _is_space(p_line[lead])) {
		lead++;
	}
	const String t = p_line.substr(lead).strip_edges();
	if (t.is_empty() || t.begins_with("//") || t.begins_with("}")) {
		return -1;
	}
	String speaker, mood, rest;
	String head, comment;
	int at = 0;
	if (Parser::match_speaker_line(t, speaker, mood, rest)) {
		return Parser::cut_speech_comment(rest, false, head, comment, at) ? lead + t.length() - rest.length() + at : -1;
	}
	if ((t == "-" || t.begins_with("- ")) && !t.begins_with("->")) {
		const String body = t.substr(1);
		return Parser::cut_speech_comment(body, true, head, comment, at) ? lead + 1 + at : -1;
	}
	if (t.begins_with("->")) {
		at = _code_comment_at(t.substr(2), false);
		return at < 0 ? -1 : lead + 2 + at;
	}
	int wend = 0;
	while (wend < t.length() && _is_ident_char(t[wend])) {
		wend++;
	}
	const String word = t.substr(0, wend);
	if (wend >= t.length() || !_is_space(t[wend])) {
		return -1;
	}
	static const char *KEYWORDS[] = { "node", "pool", "speaker", "use", "if", "set", "do", "cue", "call", nullptr };
	for (int k = 0; KEYWORDS[k]; k++) {
		if (word == KEYWORDS[k]) {
			at = _code_comment_at(t.substr(wend).strip_edges(true, false), word == "if" || word == "set" || word == "do" || word == "node" || word == "pool");
			if (at < 0) {
				return -1;
			}
			return lead + t.length() - t.substr(wend).strip_edges(true, false).length() + at;
		}
	}
	return -1;
}

void highlight_line(const String &p_line, Vector<HighlightSpan> &r_spans) {
	const int at = _trailing_comment_at(p_line);
	if (at < 0) {
		_highlight_code(p_line, r_spans);
		return;
	}
	_highlight_code(p_line.substr(0, at), r_spans);
	_add_span(r_spans, at, p_line.strip_edges(false, true).length(), HK_COMMENT);
}

static void _highlight_code(const String &p_line, Vector<HighlightSpan> &r_spans) {
	const int n = p_line.length();
	int lead = 0;
	while (lead < n && _is_space(p_line[lead])) {
		lead++;
	}
	if (lead >= n) {
		return;
	}
	const String t = p_line.substr(lead).strip_edges();
	if (t.begins_with("//:")) {
		_add_span(r_spans, lead, n, HK_NOTE);
		return;
	}
	if (t.begins_with("//")) {
		_add_span(r_spans, lead, n, HK_COMMENT);
		return;
	}
	if (t.begins_with("}")) {
		_add_span(r_spans, lead, lead + 1, HK_PUNCT);
		const int else_at = p_line.find("else", lead);
		if (else_at >= 0) {
			_add_span(r_spans, else_at, else_at + 4, HK_KEYWORD);
			const int if_at = p_line.find("if", else_at + 4);
			if (if_at >= 0) {
				_add_span(r_spans, if_at, if_at + 2, HK_KEYWORD);
			}
		}
		return;
	}
	Tree scratch;
	Vector<Diagnostic> diags;
	Parser parser(scratch, diags);
	const int body_end = p_line.strip_edges(false, true).length();

	String speaker, mood, rest;
	if (Parser::match_speaker_line(t, speaker, mood, rest)) {
		_add_span(r_spans, lead, lead + speaker.length(), HK_SPEAKER);
		const int open = p_line.find_char('(', lead + speaker.length());
		const int colon = p_line.find_char(':', lead + speaker.length());
		if (open >= 0 && open < colon) {
			_add_span(r_spans, open, p_line.find_char(')', open) + 1, HK_MOOD);
		}
		_add_span(r_spans, colon, colon + 1, HK_PUNCT);
		String body = p_line.substr(colon + 1);
		Stmt dummy;
		String stripped = body;
		parser.parse_tail(stripped, &dummy, 0, 0);
		const int text_end = colon + 1 + (body.length() - body.strip_edges(true, false).length()) + stripped.length();
		_highlight_text(p_line, colon + 1, text_end, r_spans);
		_highlight_tail(p_line, text_end, r_spans);
		return;
	}
	if (t == "-" || t.begins_with("- ")) {
		_add_span(r_spans, lead, lead + 1, HK_PUNCT);
		const String original = p_line.substr(lead + 1);
		String body = original;
		bool braced = false;
		Parser::split_header_end(body, braced);
		Stmt dummy;
		String stripped = body;
		parser.parse_tail(stripped, &dummy, 0, 0);
		const int text_end = lead + 1 + (original.length() - original.strip_edges(true, false).length()) + stripped.length();
		_highlight_text(p_line, lead + 1, text_end, r_spans);
		_highlight_tail(p_line, text_end, r_spans);
		if (braced) {
			_add_span(r_spans, body_end - 1, body_end, HK_PUNCT);
		}
		return;
	}
	if (t.begins_with("->")) {
		_add_span(r_spans, lead, lead + 2, HK_PUNCT);
		_add_span(r_spans, lead + 2, body_end, HK_NAME);
		return;
	}
	int wend = 0;
	while (wend < t.length() && _is_ident_char(t[wend])) {
		wend++;
	}
	const String word = t.substr(0, wend);
	static const char *KEYWORDS[] = { "node", "pool", "speaker", "use", "if", "set", "do", "cue", "call", nullptr };
	bool keyword = false;
	for (int k = 0; KEYWORDS[k]; k++) {
		keyword = keyword || word == KEYWORDS[k];
	}
	if (!keyword) {
		return;
	}
	_add_span(r_spans, lead, lead + wend, HK_KEYWORD);
	if (word == "node" || word == "pool" || word == "cue" || word == "speaker") {
		int s = lead + wend;
		while (s < n && _is_space(p_line[s])) {
			s++;
		}
		int e = s;
		while (e < n && _is_ident_char(p_line[e])) {
			e++;
		}
		_add_span(r_spans, s, e, word == "speaker" ? HK_SPEAKER : HK_NAME);
		if (word == "node" || word == "pool") {
			const int when_at = p_line.find(" when ", e);
			if (when_at >= 0) {
				_add_span(r_spans, when_at + 1, when_at + 5, HK_KEYWORD);
			}
			_highlight_tail(p_line, e, r_spans);
		} else if (word == "speaker") {
			int q = p_line.find_char('"', e);
			while (q >= 0) {
				const int q2 = p_line.find_char('"', q + 1);
				_add_span(r_spans, q, q2 < 0 ? n : q2 + 1, HK_STRING);
				q = q2 < 0 ? -1 : p_line.find_char('"', q2 + 1);
			}
		}
	} else if (word == "call") {
		_add_span(r_spans, lead + wend, body_end, HK_NAME);
	} else if (word == "use") {
		const int q = p_line.find_char('"', lead + wend);
		if (q >= 0) {
			_add_span(r_spans, q, body_end, HK_STRING);
		}
	}
}

// ---------------------------------------------------------------------------------------------------------------------------
// Writer

namespace {

struct Pair2 {
	int line = 0;
	int column = 0;
};

struct Writer {
	StringBuilder out;
	int line_no = 1; // the line the next character goes on
	HashMap<const Stmt *, Pair2> *lines = nullptr; // where each statement was written, when asked for

	void emit(const String &p_text) {
		out.append(p_text);
		for (int i = 0; i < p_text.length(); i++) {
			if (p_text[i] == '\n') {
				line_no++;
			}
		}
	}

	void note_place(const Stmt *p_s, int p_depth) {
		if (lines) {
			Pair2 p;
			p.line = line_no;
			p.column = p_depth * 4 + 1;
			(*lines)[p_s] = p;
		}
	}

	static String indent(int p_depth) {
		return String("    ").repeat(p_depth);
	}

	static String pairs_out(const Vector<Pair> &p_pairs) {
		String r;
		for (int i = 0; i < p_pairs.size(); i++) {
			r += (i ? " " : "") + String("#") + p_pairs[i].key + (p_pairs[i].value.is_empty() ? String() : ":" + p_pairs[i].value);
		}
		return r;
	}

	static String tail(const Stmt *p_s, bool p_with_text_gap, const String &p_text) {
		Vector<String> mods;
		if (p_s->once) {
			mods.push_back("[once]");
		}
		if (p_s->fallback) {
			mods.push_back("[fallback]");
		}
		if (!p_s->cond.is_empty()) {
			mods.push_back("[if " + p_s->cond + "]");
		}
		if (p_s->locked) {
			mods.push_back(p_s->locked_reason.is_empty() ? String("[locked]") : "[locked " + _quote(p_s->locked_reason) + "]");
		}
		if (p_s->cooldown > 0.0) {
			mods.push_back("[cooldown " + format_duration(p_s->cooldown) + "]");
		}
		if (p_s->actor_cooldown > 0.0) {
			mods.push_back("[actor_cooldown " + format_duration(p_s->actor_cooldown) + "]");
		}
		if (p_s->has_priority) {
			mods.push_back("[priority " + itos(p_s->priority) + "]");
		}
		if (!Math::is_equal_approx(p_s->weight, 1.0)) {
			mods.push_back("[weight " + _format_number(p_s->weight) + "]");
		}
		if (p_s->interrupt) {
			mods.push_back("[interrupt]");
		}
		if (p_s->hold) {
			mods.push_back("[hold]");
		}
		Vector<String> parts;
		if (!p_text.is_empty()) {
			parts.push_back(p_text);
		}
		if (!mods.is_empty()) {
			parts.push_back(String(" ").join(mods));
		}
		if (!p_s->tags.is_empty()) {
			parts.push_back(pairs_out(p_s->tags));
		}
		return String("  ").join(parts);
	}

	// The comment after code: ` // text`, or nothing.
	static String comment_out(const Stmt *p_s) {
		if (p_s->comment.is_empty()) {
			return String();
		}
		return " //" + p_s->comment.replace("\r", " ").replace("\n", " ").strip_edges(false, true);
	}

	// What follows the `:` of a line, or the `-` of a choice (before the `{` of its body).
	static String speech_body(const Stmt *p_s) {
		return tail(p_s, true, Parser::escape_slashes(p_s->text, p_s->type == ST_CHOICE));
	}

	// Can the parser read the comment of a line or choice where it would be written? If not, it goes on a line of its own above.
	static bool speech_comment_fits(const Stmt *p_s) {
		if (p_s->comment.is_empty() || (p_s->type == ST_CHOICE && p_s->braced)) {
			return true;
		}
		const String body = speech_body(p_s);
		String head, comment;
		int at = 0;
		return Parser::cut_speech_comment(" " + body + comment_out(p_s), p_s->type == ST_CHOICE, head, comment, at) && head == body;
	}

	void blank(const Stmt *p_s, bool p_first) {
		if (p_s->blank_before && !p_first) {
			emit("\n");
		}
	}

	void write_block(const Stmt::Block &p_block, int p_depth) {
		for (uint32_t i = 0; i < p_block.size(); i++) {
			write_stmt(p_block[i], p_depth, i == 0);
		}
	}

	void write_if(const Stmt *p_s, int p_depth, bool p_elif) {
		const String ind = indent(p_depth);
		note_place(p_s, p_depth);
		emit(ind + (p_elif ? "} else if " : "if ") + p_s->expr + " {" + comment_out(p_s) + "\n");
		write_block(p_s->blocks[0], p_depth + 1);
		if (p_s->blocks.size() > 1) {
			const Stmt::Block &e = p_s->blocks[1];
			if (e.size() == 1 && e[0]->type == ST_IF && e[0]->elif) {
				write_if(e[0], p_depth, true);
				return;
			}
			emit(ind + "} else {\n");
			write_block(e, p_depth + 1);
		}
		emit(ind + "}\n");
	}

	void write_stmt(const Stmt *p_s, int p_depth, bool p_first) {
		const String ind = indent(p_depth);
		if (p_s->type != ST_CHOICES) {
			blank(p_s, p_first);
		}
		const bool speech = p_s->type == ST_LINE || p_s->type == ST_CHOICE;
		const bool comment_above = speech && !speech_comment_fits(p_s);
		if (comment_above) {
			emit(ind + "//" + p_s->comment.replace("\r", " ").replace("\n", " ").strip_edges(false, true) + "\n");
		}
		for (int i = 0; i < p_s->notes.size(); i++) {
			emit(ind + "//:" + p_s->notes[i] + "\n");
		}
		if (p_s->type != ST_IF) {
			note_place(p_s, p_depth);
		}
		switch (p_s->type) {
			case ST_COMMENT: {
				emit(ind + (p_s->is_note ? "//:" : "//") + p_s->text + "\n");
			} break;
			case ST_USE_CAST: {
				emit(ind + "use cast " + _quote(p_s->name) + comment_out(p_s) + "\n");
			} break;
			case ST_SPEAKER: {
				String l = ind + "speaker " + p_s->name;
				if (!p_s->display.is_empty()) {
					l += " " + _quote(p_s->display);
				}
				for (int i = 0; i < p_s->props.size(); i++) {
					l += " " + p_s->props[i].key + ":" + _word_out(p_s->props[i].value);
				}
				emit(l + comment_out(p_s) + "\n");
			} break;
			case ST_NODE:
			case ST_POOL: {
				String l = ind + (p_s->type == ST_NODE ? "node " : "pool ") + p_s->name;
				if (!p_s->expr.is_empty()) {
					l += "  when " + p_s->expr;
				}
				const String mods = tail(p_s, false, String());
				if (!mods.is_empty()) {
					l += "  " + mods;
				}
				emit(l + " {" + comment_out(p_s) + "\n");
				if (!p_s->blocks.is_empty()) {
					write_block(p_s->blocks[0], p_depth + 1);
				}
				emit(ind + "}\n");
			} break;
			case ST_LINE: {
				String head = p_s->speaker;
				if (!p_s->mood.is_empty()) {
					head += " (" + p_s->mood + ")";
				}
				const String t = speech_body(p_s);
				emit(ind + head + ":" + (t.is_empty() ? String() : " " + t) + (comment_above ? String() : comment_out(p_s)) + "\n");
			} break;
			case ST_CHOICES: {
				if (p_s->blank_before && !p_first) {
					emit("\n");
				}
				if (!p_s->blocks.is_empty()) {
					write_block(p_s->blocks[0], p_depth);
				}
			} break;
			case ST_CHOICE: {
				const String t = speech_body(p_s);
				emit(ind + "-" + (t.is_empty() ? String() : " " + t) + (p_s->braced ? " {" : "") + (comment_above ? String() : comment_out(p_s)) + "\n");
				if (p_s->braced) {
					if (!p_s->blocks.is_empty()) {
						write_block(p_s->blocks[0], p_depth + 1);
					}
					emit(ind + "}\n");
				}
			} break;
			case ST_IF: {
				write_if(p_s, p_depth, false);
			} break;
			case ST_SET: {
				emit(ind + "set " + p_s->name + " " + (p_s->op.is_empty() ? String("=") : p_s->op) + " " + p_s->expr + comment_out(p_s) + "\n");
			} break;
			case ST_DO: {
				emit(ind + "do " + p_s->expr + comment_out(p_s) + "\n");
			} break;
			case ST_CUE: {
				String l = ind + "cue " + _word_out(p_s->name);
				for (int i = 0; i < p_s->args.size(); i++) {
					l += " " + _word_out(p_s->args[i]);
				}
				emit(l + comment_out(p_s) + "\n");
			} break;
			case ST_JUMP: {
				emit(ind + "-> " + p_s->target + comment_out(p_s) + "\n");
			} break;
			case ST_CALL: {
				emit(ind + "call " + p_s->target + comment_out(p_s) + "\n");
			} break;
			default:
				break;
		}
	}
};

} // namespace

String Tree::write() const {
	Writer w;
	w.write_block(root, 0);
	if (!layout.is_empty() || next_line_id > 0) {
		if (!root.is_empty()) {
			w.out.append("\n");
		}
		for (int i = 0; i < layout.size(); i++) {
			w.out.append("//@layout " + _word_out(layout[i].name) + " " + _layout_number(layout[i].x) + " " + _layout_number(layout[i].y) + "\n");
		}
		if (next_line_id > 0) {
			w.out.append("//@next-id " + itos(next_line_id) + "\n");
		}
	}
	return w.out.as_string();
}

String Tree::write_numbered() {
	Writer w;
	HashMap<const Stmt *, Pair2> lines;
	w.lines = &lines;
	w.write_block(root, 0);
	if (!layout.is_empty() || next_line_id > 0) {
		if (!root.is_empty()) {
			w.emit("\n");
		}
		for (int i = 0; i < layout.size(); i++) {
			w.emit("//@layout " + _word_out(layout[i].name) + " " + _layout_number(layout[i].x) + " " + _layout_number(layout[i].y) + "\n");
		}
		if (next_line_id > 0) {
			w.emit("//@next-id " + itos(next_line_id) + "\n");
		}
	}
	for (KeyValue<const Stmt *, Pair2> &kv : lines) {
		Stmt *s = const_cast<Stmt *>(kv.key);
		s->line = kv.value.line;
		s->column = kv.value.column;
	}
	return w.out.as_string();
}

String Tree::write_statement(const Stmt *p_stmt) const {
	Writer w;
	w.write_stmt(p_stmt, 0, true);
	return w.out.as_string();
}

// ---------------------------------------------------------------------------------------------------------------------------
// Names and Dictionary form (for scripts, tools and the graph editor)

static const char *TYPE_NAMES[ST_TYPE_COUNT] = {
	"comment", "use_cast", "speaker", "node", "pool", "line", "choices", "choice", "if", "set", "do", "cue", "jump", "call"
};

String stmt_type_name(StmtType p_type) {
	return p_type >= 0 && p_type < ST_TYPE_COUNT ? String(TYPE_NAMES[p_type]) : String();
}

StmtType stmt_type_from_name(const String &p_name, bool &r_ok) {
	for (int i = 0; i < ST_TYPE_COUNT; i++) {
		if (p_name == TYPE_NAMES[i]) {
			r_ok = true;
			return (StmtType)i;
		}
	}
	r_ok = false;
	return ST_COMMENT;
}

static Dictionary _pairs_to_dict(const Vector<Pair> &p_pairs) {
	Dictionary d;
	for (int i = 0; i < p_pairs.size(); i++) {
		d[p_pairs[i].key] = p_pairs[i].value;
	}
	return d;
}

Dictionary stmt_to_dictionary(const Stmt *p_stmt) {
	Dictionary d;
	d["id"] = p_stmt->id;
	d["type"] = stmt_type_name(p_stmt->type);
	d["line"] = p_stmt->line;
	d["column"] = p_stmt->column;
	d["blank_before"] = p_stmt->blank_before;
	d["name"] = p_stmt->name;
	d["display"] = p_stmt->display;
	d["speaker"] = p_stmt->speaker;
	d["mood"] = p_stmt->mood;
	d["text"] = p_stmt->text;
	d["comment"] = p_stmt->comment;
	d["expr"] = p_stmt->expr;
	d["op"] = p_stmt->op;
	d["target"] = p_stmt->target;
	d["args"] = p_stmt->args;
	d["notes"] = p_stmt->notes;
	d["cond"] = p_stmt->cond;
	d["once"] = p_stmt->once;
	d["fallback"] = p_stmt->fallback;
	d["locked"] = p_stmt->locked;
	d["locked_reason"] = p_stmt->locked_reason;
	d["cooldown"] = p_stmt->cooldown;
	d["actor_cooldown"] = p_stmt->actor_cooldown;
	d["has_priority"] = p_stmt->has_priority;
	d["priority"] = p_stmt->priority;
	d["weight"] = p_stmt->weight;
	d["interrupt"] = p_stmt->interrupt;
	d["hold"] = p_stmt->hold;
	d["braced"] = p_stmt->braced;
	d["elif"] = p_stmt->elif;
	d["is_note"] = p_stmt->is_note;
	d["tags"] = _pairs_to_dict(p_stmt->tags);
	d["props"] = _pairs_to_dict(p_stmt->props);
	Array blocks;
	for (uint32_t b = 0; b < p_stmt->blocks.size(); b++) {
		PackedInt32Array ids;
		for (uint32_t i = 0; i < p_stmt->blocks[b].size(); i++) {
			ids.push_back(p_stmt->blocks[b][i]->id);
		}
		blocks.push_back(ids);
	}
	d["blocks"] = blocks;
	return d;
}

static Vector<Pair> _dict_to_pairs(const Dictionary &p_d) {
	Vector<Pair> out;
	const Array keys = p_d.keys();
	for (int i = 0; i < keys.size(); i++) {
		Pair pr;
		pr.key = String(keys[i]);
		pr.value = String(p_d[keys[i]]);
		out.push_back(pr);
	}
	return out;
}

Error stmt_apply_dictionary(Stmt *p_stmt, const Dictionary &p_spec) {
	ERR_FAIL_NULL_V(p_stmt, ERR_INVALID_PARAMETER);
#define SPEC_STRING(key, field) \
	if (p_spec.has(key)) { \
		p_stmt->field = String(p_spec[key]); \
	}
#define SPEC_BOOL(key, field) \
	if (p_spec.has(key)) { \
		p_stmt->field = bool(p_spec[key]); \
	}
	SPEC_STRING("name", name)
	SPEC_STRING("display", display)
	SPEC_STRING("speaker", speaker)
	SPEC_STRING("mood", mood)
	SPEC_STRING("text", text)
	SPEC_STRING("comment", comment)
	SPEC_STRING("expr", expr)
	SPEC_STRING("op", op)
	SPEC_STRING("target", target)
	SPEC_STRING("cond", cond)
	SPEC_STRING("locked_reason", locked_reason)
	SPEC_BOOL("blank_before", blank_before)
	SPEC_BOOL("once", once)
	SPEC_BOOL("fallback", fallback)
	SPEC_BOOL("locked", locked)
	SPEC_BOOL("has_priority", has_priority)
	SPEC_BOOL("interrupt", interrupt)
	SPEC_BOOL("hold", hold)
	SPEC_BOOL("braced", braced)
	SPEC_BOOL("elif", elif)
	SPEC_BOOL("is_note", is_note)
#undef SPEC_STRING
#undef SPEC_BOOL
	if (p_spec.has("cooldown")) {
		p_stmt->cooldown = double(p_spec["cooldown"]);
	}
	if (p_spec.has("actor_cooldown")) {
		p_stmt->actor_cooldown = double(p_spec["actor_cooldown"]);
	}
	if (p_spec.has("priority")) {
		p_stmt->priority = int(p_spec["priority"]);
		if (!p_spec.has("has_priority")) {
			p_stmt->has_priority = true; // giving a priority sets one
		}
	}
	if (p_spec.has("weight")) {
		p_stmt->weight = MAX(double(p_spec["weight"]), 0.001);
	}
	if (!p_stmt->has_priority) {
		p_stmt->priority = 0; // a priority that is not set is not kept: the text cannot say it
	}
	if (p_spec.has("args")) {
		p_stmt->args = Vector<String>();
		const Array a = p_spec["args"];
		for (int i = 0; i < a.size(); i++) {
			p_stmt->args.push_back(String(a[i]));
		}
	}
	if (p_spec.has("notes")) {
		p_stmt->notes = Vector<String>();
		const Array a = p_spec["notes"];
		for (int i = 0; i < a.size(); i++) {
			p_stmt->notes.push_back(String(a[i]));
		}
	}
	if (p_spec.has("tags")) {
		p_stmt->tags = _dict_to_pairs(p_spec["tags"]);
	}
	if (p_spec.has("props")) {
		p_stmt->props = _dict_to_pairs(p_spec["props"]);
	}
	return OK;
}

// ---------------------------------------------------------------------------------------------------------------------------
// Text: interpolation and BBCode

void find_interpolations(const String &p_text, Vector<Interpolation> &r_found) {
	int i = 0;
	const int n = p_text.length();
	while (i < n) {
		const char32_t c = p_text[i];
		if (c == '\\' && i + 1 < n && (p_text[i + 1] == '{' || p_text[i + 1] == '}' || p_text[i + 1] == '\\')) {
			i += 2;
			continue;
		}
		if (c == '{') {
			int depth = 1;
			bool in_quote = false;
			int j = i + 1;
			for (; j < n; j++) {
				const char32_t d = p_text[j];
				if (in_quote) {
					if (d == '\\') {
						j++;
					} else if (d == '"') {
						in_quote = false;
					}
					continue;
				}
				if (d == '"') {
					in_quote = true;
				} else if (d == '{') {
					depth++;
				} else if (d == '}') {
					depth--;
					if (depth == 0) {
						break;
					}
				}
			}
			if (j < n && depth == 0) {
				Interpolation ip;
				ip.start = i;
				ip.end = j + 1;
				ip.expr = p_text.substr(i + 1, j - i - 1).strip_edges();
				r_found.push_back(ip);
				i = j + 1;
				continue;
			}
		}
		i++;
	}
}

static String _html_escape(const String &p_s) {
	return p_s.replace("&", "&amp;").replace("<", "&lt;").replace(">", "&gt;").replace("\"", "&quot;");
}

// One BBCode tag: [name], [name=value], [/name], with the tag text without brackets.
static bool _read_tag(const String &p_text, int p_at, String &r_body, int &r_end) {
	if (p_text[p_at] != '[') {
		return false;
	}
	const int close = p_text.find_char(']', p_at);
	if (close < 0) {
		return false;
	}
	r_body = p_text.substr(p_at + 1, close - p_at - 1);
	r_end = close + 1;
	return !r_body.is_empty() && !r_body.contains_char('[') && !r_body.contains_char(' ');
}

String bbcode_to_html(const String &p_text) {
	String out;
	Vector<String> open; // closing HTML for each open tag
	Vector<String> names;
	int i = 0;
	const int n = p_text.length();
	while (i < n) {
		const char32_t c = p_text[i];
		if (c == '\\' && i + 1 < n && (p_text[i + 1] == '{' || p_text[i + 1] == '}' || p_text[i + 1] == '\\' || p_text[i + 1] == '[' || p_text[i + 1] == '#')) {
			out += _html_escape(String::chr(p_text[i + 1]));
			i += 2;
			continue;
		}
		if (c == '[') {
			String body;
			int end = 0;
			if (_read_tag(p_text, i, body, end)) {
				const bool closing = body.begins_with("/");
				String name = closing ? body.substr(1) : body;
				String value;
				const int eq = name.find_char('=');
				if (eq >= 0) {
					value = name.substr(eq + 1).strip_edges();
					name = name.substr(0, eq);
				}
				if (value.length() >= 2 && value.begins_with("\"") && value.ends_with("\"")) {
					value = value.substr(1, value.length() - 2);
				}
				String html_open, html_close;
				bool known = true;
				if (name == "b") {
					html_open = "<b>";
					html_close = "</b>";
				} else if (name == "i") {
					html_open = "<i>";
					html_close = "</i>";
				} else if (name == "u") {
					html_open = "<u>";
					html_close = "</u>";
				} else if (name == "s") {
					html_open = "<s>";
					html_close = "</s>";
				} else if (name == "code") {
					html_open = "<code>";
					html_close = "</code>";
				} else if (name == "color") {
					html_open = "<span style=\"color: " + _html_escape(value) + "\">";
					html_close = "</span>";
				} else if (name == "bgcolor") {
					html_open = "<span style=\"background-color: " + _html_escape(value) + "\">";
					html_close = "</span>";
				} else if (name == "font_size") {
					html_open = "<span style=\"font-size: " + _html_escape(value) + "px\">";
					html_close = "</span>";
				} else if (name == "wave" || name == "shake" || name == "tornado" || name == "rainbow" || name == "pulse" || name == "fade") {
					html_open = "<span style=\"-godot-text-effect: " + name + "\">";
					html_close = "</span>";
				} else if (name == "url") {
					html_open = "<a href=\"" + _html_escape(value) + "\">";
					html_close = "</a>";
				} else if (name == "pause" && !closing) {
					out += "<span data-pause=\"" + _html_escape(value.is_empty() ? String("500") : value) + "\"></span>";
					i = end;
					continue;
				} else if (name == "wait" && !closing) {
					out += "<span data-pause=\"input\"></span>";
					i = end;
					continue;
				} else if (name == "speed" || name == "br") {
					// The typewriter has no speed change inside a line yet: the tag is dropped, never shown.
					if (name == "br" && !closing) {
						out += "<br>";
					}
					i = end;
					continue;
				} else {
					known = false;
				}
				if (known) {
					if (!closing) {
						out += html_open;
						open.push_back(html_close);
						names.push_back(name);
					} else {
						// Close back to the tag that opened with this name.
						int at = names.size() - 1;
						while (at >= 0 && names[at] != name) {
							at--;
						}
						if (at >= 0) {
							while ((int)names.size() > at) {
								out += open[open.size() - 1];
								open.remove_at(open.size() - 1);
								names.remove_at(names.size() - 1);
							}
						}
					}
					i = end;
					continue;
				}
			}
		}
		out += _html_escape(String::chr(c));
		i++;
	}
	while (!open.is_empty()) {
		out += open[open.size() - 1];
		open.remove_at(open.size() - 1);
	}
	return out;
}

String bbcode_to_plain(const String &p_text) {
	String out;
	int i = 0;
	const int n = p_text.length();
	while (i < n) {
		const char32_t c = p_text[i];
		if (c == '\\' && i + 1 < n && (p_text[i + 1] == '{' || p_text[i + 1] == '}' || p_text[i + 1] == '\\' || p_text[i + 1] == '[' || p_text[i + 1] == '#')) {
			out += p_text[i + 1];
			i += 2;
			continue;
		}
		if (c == '[') {
			String body;
			int end = 0;
			if (_read_tag(p_text, i, body, end)) {
				String name = body.begins_with("/") ? body.substr(1) : body;
				const int eq = name.find_char('=');
				if (eq >= 0) {
					name = name.substr(0, eq);
				}
				static const char *KNOWN[] = { "b", "i", "u", "s", "code", "color", "bgcolor", "font_size", "wave", "shake", "tornado", "rainbow", "pulse", "fade", "url", "pause", "wait", "speed", "br", nullptr };
				bool known = false;
				for (int k = 0; KNOWN[k]; k++) {
					if (name == KNOWN[k]) {
						known = true;
					}
				}
				if (known) {
					i = end;
					continue;
				}
			}
		}
		out += c;
		i++;
	}
	return out;
}

// ---------------------------------------------------------------------------------------------------------------------------
// Checker

namespace {

struct Checker {
	const Tree &tree;
	const String &path;
	FileInfoProvider *provider;
	Vector<Diagnostic> &out;
	HashSet<String> node_names;
	HashSet<String> pool_names;
	HashSet<String> declared_speakers;
	HashMap<String, int> id_lines; // line ID -> the line it was first seen at
	bool speakers_known = true; // every cast file was read: a speaker that is not declared really is missing

	Checker(const Tree &p_tree, const String &p_path, FileInfoProvider *p_provider, Vector<Diagnostic> &p_out) :
			tree(p_tree), path(p_path), provider(p_provider), out(p_out) {}

	void add(const Stmt *p_s, Diagnostic::Severity p_sev, const String &p_code, const String &p_message) {
		Diagnostic d;
		d.line = p_s->line;
		d.column = p_s->column;
		d.severity = p_sev;
		d.code = p_code;
		d.message = p_message;
		out.push_back(d);
	}

	void check_expression(const Stmt *p_s, const String &p_expr, const String &p_what) {
		if (p_expr.is_empty()) {
			return;
		}
		Expression e;
		if (e.parse(p_expr, Vector<String>()) != OK) {
			add(p_s, Diagnostic::SEV_ERROR, "expr.syntax", "The " + p_what + " `" + p_expr + "` is not a valid expression: " + e.get_error_text());
		}
	}

	void check_text(const Stmt *p_s) {
		Vector<Interpolation> found;
		find_interpolations(p_s->text, found);
		for (int i = 0; i < found.size(); i++) {
			check_expression(p_s, found[i].expr, "text marker {" + found[i].expr + "}");
		}
	}

	void check_target(const Stmt *p_s) {
		const String target = p_s->target.strip_edges();
		if (target == "END" && p_s->type == ST_JUMP) {
			return;
		}
		String file, node;
		split_target(target, file, node);
		if (file.is_empty()) {
			if (!node_names.has(node) && !pool_names.has(node)) {
				add(p_s, Diagnostic::SEV_ERROR, "target.unknown", "There is no node or pool called `" + node + "` in this file.");
			}
			return;
		}
		if (!provider) {
			return;
		}
		String other_path;
		HashSet<String> nodes;
		if (!provider->lookup(path, file, other_path, nodes)) {
			add(p_s, Diagnostic::SEV_WARNING, "target.file", "The file `" + file + "` was not found.");
			return;
		}
		const String want = node.is_empty() ? String("start") : node;
		if (!nodes.has(want)) {
			add(p_s, Diagnostic::SEV_ERROR, "target.unknown", "`" + other_path + "` has no node or pool called `" + want + "`.");
		}
	}

	void check_duplicate_id(const Stmt *p_s) {
		const String id = p_s->get_tag("id");
		HashMap<String, int>::Iterator it = id_lines.find(id);
		if (it) {
			add(p_s, Diagnostic::SEV_ERROR, "line.id_duplicate", "The ID `" + id + "` is also used" + (it->value > 0 ? " at line " + itos(it->value) : String()) + ". Translations and voice-over are keyed by it, so each line needs its own: remove this `#id:` and run Add line IDs.");
		} else {
			id_lines[id] = p_s->line;
		}
	}

	void check_flow() {
		// Nodes nothing in this file leads to.
		Vector<String> keys;
		const Vector<Stmt *> entries = tree.get_entries_in_order(&keys);
		if (entries.size() < 2) {
			return;
		}
		HashMap<String, int> by_name; // name -> the first entry of it
		for (int i = 0; i < entries.size(); i++) {
			if (!by_name.has(entries[i]->name)) {
				by_name[entries[i]->name] = i;
			}
		}
		HashSet<String> reached;
		Vector<String> queue;
		const String root = by_name.has("start") ? String("start") : entries[0]->name;
		queue.push_back(root);
		reached.insert(root);
		for (int q = 0; q < queue.size(); q++) {
			// Every node of this name is entered by it (a `when` picks one at run time).
			for (int i = 0; i < entries.size(); i++) {
				if (entries[i]->name != queue[q]) {
					continue;
				}
				Vector<String> targets;
				tree.get_local_targets(entries[i], targets);
				for (const String &t : targets) {
					if (!reached.has(t)) {
						reached.insert(t);
						queue.push_back(t);
					}
				}
			}
		}
		for (int i = 0; i < entries.size(); i++) {
			if (!reached.has(entries[i]->name)) {
				add(entries[i], Diagnostic::SEV_INFO, "node.unreachable", "Nothing in this file jumps or calls to `" + entries[i]->name + "`, and it is not where the conversation starts (`" + root + "`). That is fine if the game starts it by name.");
			}
		}
	}

	static bool only_comments(const Stmt::Block &p_block) {
		for (uint32_t i = 0; i < p_block.size(); i++) {
			if (p_block[i]->type != ST_COMMENT) {
				return false;
			}
		}
		return true;
	}

	// A choice with nothing in it ends the conversation when it is picked. That is allowed (a "Leave." choice), so it is information.
	void check_empty_choices() {
		const Vector<Stmt *> choices = tree.find_all(ST_CHOICE);
		for (int i = 0; i < choices.size(); i++) {
			const Stmt *c = choices[i];
			if (c->fallback || !c->braced || c->blocks.is_empty() || !only_comments(c->blocks[0])) {
				continue;
			}
			add(c, Diagnostic::SEV_INFO, "choice.dead_end", "Picking this choice leads nowhere: it has no line, no jump and no set, so the conversation ends. Add a reply or `-> END` if that is on purpose.");
		}
	}

	// The bark modifiers mean something on a pool and on a line directly in one; a pool uses only its lines.
	void check_bark_parts(const Stmt *p_s) {
		const bool in_pool = p_s->parent && p_s->parent->type == ST_POOL;
		const bool bark_only = p_s->has_priority || !Math::is_equal_approx(p_s->weight, 1.0) || p_s->interrupt || p_s->hold || p_s->actor_cooldown > 0.0;
		if (bark_only && p_s->type != ST_POOL && !(p_s->type == ST_LINE && in_pool)) {
			add(p_s, Diagnostic::SEV_WARNING, "bark.misplaced", "`priority`, `weight`, `interrupt`, `hold` and `actor_cooldown` only mean something on a pool or on a line in a pool.");
		}
		if (in_pool && p_s->type != ST_LINE && p_s->type != ST_COMMENT) {
			add(p_s, Diagnostic::SEV_WARNING, "pool.statement", "A pool uses only its lines, so this is never run. Put it in a node and `call` that.");
		}
	}

	void walk(const Stmt::Block &p_block) {
		for (uint32_t i = 0; i < p_block.size(); i++) {
			const Stmt *s = p_block[i];
			check_bark_parts(s);
			switch (s->type) {
				case ST_LINE: {
					if (s->get_tag("id").is_empty()) {
						add(s, Diagnostic::SEV_WARNING, "line.no_id", "This line has no `#id:` yet. Line IDs are what translations and voice-over are keyed by.");
					} else {
						check_duplicate_id(s);
					}
					if (!s->speaker.is_empty() && speakers_known && !declared_speakers.has(s->speaker)) {
						add(s, Diagnostic::SEV_WARNING, "speaker.undeclared", "The speaker `" + s->speaker + "` is not declared. Add `speaker " + s->speaker + " \"Name\"` or a cast file that has it.");
					}
					check_expression(s, s->cond, "condition");
					check_text(s);
				} break;
				case ST_CHOICE: {
					if (s->get_tag("id").is_empty() && !s->text.is_empty()) {
						add(s, Diagnostic::SEV_WARNING, "line.no_id", "This choice has no `#id:` yet. Line IDs are what translations and voice-over are keyed by.");
					} else if (!s->get_tag("id").is_empty()) {
						check_duplicate_id(s);
					}
					check_expression(s, s->cond, "condition");
					check_text(s);
				} break;
				case ST_IF: {
					check_expression(s, s->expr, "condition");
				} break;
				case ST_SET: {
					check_expression(s, s->expr, "value");
					if (s->name.is_empty()) {
						add(s, Diagnostic::SEV_ERROR, "set.target", "`set` needs a name to set.");
					}
				} break;
				case ST_DO: {
					check_expression(s, s->expr, "expression");
				} break;
				case ST_JUMP:
				case ST_CALL: {
					check_target(s);
				} break;
				case ST_NODE:
				case ST_POOL: {
					check_expression(s, s->expr, "`when` condition");
					if (!s->blocks.is_empty() && only_comments(s->blocks[0])) {
						add(s, Diagnostic::SEV_WARNING, "node.empty", "`" + s->name + "` has nothing in it, so starting it ends the conversation at once. Add a line or a jump.");
					}
				} break;
				default:
					break;
			}
			for (uint32_t b = 0; b < s->blocks.size(); b++) {
				walk(s->blocks[b]);
			}
		}
	}

	void run() {
		HashMap<String, const Stmt *> first_of_name;
		for (uint32_t i = 0; i < tree.root.size(); i++) {
			const Stmt *s = tree.root[i];
			if (s->type == ST_NODE || s->type == ST_POOL) {
				(s->type == ST_NODE ? node_names : pool_names).insert(s->name);
				HashMap<String, const Stmt *>::Iterator it = first_of_name.find(s->name);
				if (it) {
					if (it->value->expr.is_empty() && it->value->type == s->type) {
						add(s, Diagnostic::SEV_WARNING, "node.shadowed", "The node `" + s->name + "` above has no `when`, so it always starts first and this one never does.");
					}
				} else {
					first_of_name[s->name] = s;
				}
			} else if (s->type == ST_USE_CAST && provider) {
				String other;
				HashSet<String> nodes;
				if (!provider->lookup(path, s->name, other, nodes)) {
					add(s, Diagnostic::SEV_WARNING, "cast.file", "The cast file `" + s->name + "` was not found.");
				}
			}
		}
		// Speakers: declared here, or in a cast file that could be read.
		for (const Stmt *sp : tree.find_all(ST_SPEAKER)) {
			declared_speakers.insert(sp->name);
		}
		for (uint32_t i = 0; i < tree.root.size(); i++) {
			const Stmt *s = tree.root[i];
			if (s->type != ST_USE_CAST) {
				continue;
			}
			if (!provider || !provider->lookup_speakers(path, s->name, declared_speakers)) {
				speakers_known = false;
			}
		}
		walk(tree.root);
		check_flow();
		check_empty_choices();
	}
};

} // namespace

void Tree::check(const String &p_path, FileInfoProvider *p_provider, Vector<Diagnostic> &r_diagnostics) const {
	Checker c(*this, p_path, p_provider, r_diagnostics);
	c.run();
}

// ---------------------------------------------------------------------------------------------------------------------------
// The nodes of a graph: their keys, what they lead to, and where to put them

Vector<Stmt *> Tree::get_entries_in_order(Vector<String> *r_keys) const {
	Vector<Stmt *> out;
	HashMap<String, int> seen;
	for (uint32_t i = 0; i < root.size(); i++) {
		Stmt *s = root[i];
		if (s->type != ST_NODE && s->type != ST_POOL) {
			continue;
		}
		out.push_back(s);
		if (r_keys) {
			const int n = ++seen[s->name];
			r_keys->push_back(n == 1 ? s->name : s->name + "#" + itos(n));
		}
	}
	return out;
}

static void _collect_targets(const Stmt::Block &p_block, const HashSet<String> &p_names, Vector<String> &r_out) {
	for (uint32_t i = 0; i < p_block.size(); i++) {
		const Stmt *s = p_block[i];
		if (s->type == ST_JUMP || s->type == ST_CALL) {
			String file, node;
			split_target(s->target, file, node);
			if (file.is_empty() && p_names.has(node) && !r_out.has(node)) {
				r_out.push_back(node);
			}
		}
		for (uint32_t b = 0; b < s->blocks.size(); b++) {
			_collect_targets(s->blocks[b], p_names, r_out);
		}
	}
}

void Tree::get_local_targets(const Stmt *p_entry, Vector<String> &r_targets) const {
	HashSet<String> names;
	for (uint32_t i = 0; i < root.size(); i++) {
		if (root[i]->type == ST_NODE || root[i]->type == ST_POOL) {
			names.insert(root[i]->name);
		}
	}
	if (p_entry && !p_entry->blocks.is_empty()) {
		_collect_targets(p_entry->blocks[0], names, r_targets);
	}
}

Vector<Tree::LayoutEntry> Tree::compute_layout(const HashMap<String, Vector2> &p_sizes, bool p_all, const HashMap<String, Vector2> *p_placed) const {
	Vector<String> keys;
	const Vector<Stmt *> entries = get_entries_in_order(&keys);
	const int n = entries.size();
	HashMap<String, int> first_of; // name -> index of the first entry of it
	for (int i = 0; i < n; i++) {
		if (!first_of.has(entries[i]->name)) {
			first_of[entries[i]->name] = i;
		}
	}
	// Layers: steps away from `start` (or the first node); a node nothing reaches starts a layer 0 of its own, after the others.
	Vector<int> layer;
	layer.resize(n);
	for (int i = 0; i < n; i++) {
		layer.write[i] = -1;
	}
	Vector<int> roots;
	if (first_of.has("start")) {
		roots.push_back(first_of["start"]);
	}
	for (int i = 0; i < n; i++) {
		if (!roots.has(i)) {
			roots.push_back(i); // tried in file order; one already reached is skipped below
		}
	}
	Vector<Vector<int>> columns;
	for (int r = 0; r < roots.size(); r++) {
		if (layer[roots[r]] >= 0) {
			continue;
		}
		Vector<int> queue;
		layer.write[roots[r]] = 0;
		queue.push_back(roots[r]);
		for (int q = 0; q < queue.size(); q++) {
			Vector<String> targets;
			get_local_targets(entries[queue[q]], targets);
			for (const String &t : targets) {
				HashMap<String, int>::ConstIterator it = first_of.find(t);
				if (it && layer[it->value] < 0) {
					layer.write[it->value] = layer[queue[q]] + 1;
					queue.push_back(it->value);
				}
			}
		}
	}
	int max_layer = 0;
	for (int i = 0; i < n; i++) {
		max_layer = MAX(max_layer, layer[i]);
	}
	columns.resize(max_layer + 1);
	for (int i = 0; i < n; i++) {
		columns.write[layer[i]].push_back(i);
	}
	const Vector2 default_size(320, 180);
	const double gap_x = 90.0;
	const double gap_y = 40.0;
	Vector<LayoutEntry> out;
	double x = 0.0;
	for (int c = 0; c < columns.size(); c++) {
		double y = 0.0;
		double width = 0.0;
		for (int k = 0; k < columns[c].size(); k++) {
			const int i = columns[c][k];
			HashMap<String, Vector2>::ConstIterator sz = p_sizes.find(keys[i]);
			const Vector2 size = sz ? sz->value : default_size;
			width = MAX(width, (double)size.x);
			double have_x = 0.0, have_y = 0.0;
			bool found = false;
			get_layout(keys[i], have_x, have_y, found);
			if (!found && p_placed && p_placed->has(keys[i])) {
				found = true;
			}
			if (found && !p_all) {
				continue;
			}
			LayoutEntry e;
			e.name = keys[i];
			e.x = x;
			e.y = y;
			out.push_back(e);
			y += size.y + gap_y;
		}
		x += width + gap_x;
	}
	if (!p_all && !out.is_empty()) {
		// Nodes added next to a graph that already has positions go below it, not on top of it.
		double lowest = 0.0;
		bool any = false;
		for (int i = 0; i < n; i++) {
			double hx = 0.0, hy = 0.0;
			bool found = false;
			get_layout(keys[i], hx, hy, found);
			if (!found && p_placed) {
				HashMap<String, Vector2>::ConstIterator pl = p_placed->find(keys[i]);
				if (pl) {
					hx = pl->value.x;
					hy = pl->value.y;
					found = true;
				}
			}
			if (found) {
				HashMap<String, Vector2>::ConstIterator sz = p_sizes.find(keys[i]);
				lowest = MAX(lowest, hy + (sz ? sz->value.y : default_size.y));
				any = true;
			}
		}
		if (any) {
			for (int i = 0; i < out.size(); i++) {
				out.write[i].y += lowest + gap_y;
			}
		}
	}
	return out;
}

} // namespace DialogueTalk
