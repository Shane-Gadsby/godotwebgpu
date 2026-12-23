/**************************************************************************/
/*  dialogue_fuzz.cpp                                                     */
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

#include "dialogue_fuzz.h"

#include "dialogue_runner.h"

#include "core/config/engine.h"
#include "core/io/file_access.h"
#include "core/math/random_number_generator.h"
#include "core/object/class_db.h"
#include "core/string/char_utils.h"
#include "core/templates/hash_set.h"

using namespace DialogueTalk;

namespace {

// ---------------------------------------------------------------------------------------------------------------------------
// Reading expressions: which names a file reads, and what each is compared with

struct Tok {
	enum Kind {
		IDENT,
		NUMBER,
		STRING,
		OP,
		PUNCT,
	};
	Kind kind = PUNCT;
	String s;
};

Tok make_tok(Tok::Kind p_kind, const String &p_s) {
	Tok t;
	t.kind = p_kind;
	t.s = p_s;
	return t;
}

Vector<Tok> tokenize(const String &p_expr) {
	Vector<Tok> out;
	const int n = p_expr.length();
	int i = 0;
	while (i < n) {
		const char32_t c = p_expr[i];
		if (c == ' ' || c == '\t' || c == '\n' || c == '\r') {
			i++;
		} else if (is_ascii_alphabet_char(c) || c == '_') {
			const int st = i;
			while (i < n && (is_ascii_alphanumeric_char(p_expr[i]) || p_expr[i] == '_')) {
				i++;
			}
			out.push_back(make_tok(Tok::IDENT, p_expr.substr(st, i - st)));
		} else if (is_digit(c)) {
			const int st = i;
			if (c == '0' && i + 1 < n && (p_expr[i + 1] == 'x' || p_expr[i + 1] == 'X')) {
				i += 2;
				while (i < n && is_hex_digit(p_expr[i])) {
					i++;
				}
			} else {
				while (i < n && is_digit(p_expr[i])) {
					i++;
				}
				if (i + 1 < n && p_expr[i] == '.' && is_digit(p_expr[i + 1])) {
					i++;
					while (i < n && is_digit(p_expr[i])) {
						i++;
					}
				}
				if (i < n && (p_expr[i] == 'e' || p_expr[i] == 'E')) {
					int j = i + 1;
					if (j < n && (p_expr[j] == '+' || p_expr[j] == '-')) {
						j++;
					}
					if (j < n && is_digit(p_expr[j])) {
						i = j;
						while (i < n && is_digit(p_expr[i])) {
							i++;
						}
					}
				}
			}
			out.push_back(make_tok(Tok::NUMBER, p_expr.substr(st, i - st)));
		} else if (c == '"' || c == '\'') {
			String value;
			i++;
			while (i < n && p_expr[i] != c) {
				if (p_expr[i] == '\\' && i + 1 < n) {
					i++;
				}
				value += p_expr[i];
				i++;
			}
			i++; // the closing quote
			out.push_back(make_tok(Tok::STRING, value));
		} else {
			static const char *const two[] = { "==", "!=", "<=", ">=", "&&", "||", "**", "<<", ">>", "+=", "-=", "*=", "/=" };
			bool matched = false;
			if (i + 1 < n) {
				const String pair = p_expr.substr(i, 2);
				for (const char *t : two) {
					if (pair == t) {
						out.push_back(make_tok(Tok::OP, pair));
						i += 2;
						matched = true;
						break;
					}
				}
			}
			if (!matched) {
				const String one = String::chr(c);
				const bool op = String("+-*/%<>=!&|^~").contains(one);
				out.push_back(make_tok(op ? Tok::OP : Tok::PUNCT, one));
				i++;
			}
		}
	}
	return out;
}

bool is_keyword(const String &p_name) {
	static const char *const words[] = { "and", "or", "not", "in", "is", "as", "true", "false", "null", "self", "PI", "TAU", "INF", "NAN", "if", "else" };
	for (const char *w : words) {
		if (p_name == w) {
			return true;
		}
	}
	return false;
}

bool tok_is(const Tok &p_tok, Tok::Kind p_kind, const char *p_s) {
	return p_tok.kind == p_kind && p_tok.s == p_s;
}

// What the expressions of a file say about one name: numbers it is compared with, strings it is compared with, and whether it takes part
// in arithmetic or ordering (so it must be a number: `null >= 3` is an error in the expression language, and a fuzzer should not make one).
struct PathSpec {
	bool num = false;
	bool str = false;
	bool fractional = false;
	Vector<double> nums;
	Vector<String> strs;
};

typedef HashMap<String, PathSpec> Specs;

void add_number(PathSpec &r_spec, const String &p_literal) {
	double v = 0.0;
	if (p_literal.begins_with("0x") || p_literal.begins_with("0X")) {
		v = double(p_literal.hex_to_int());
	} else {
		v = p_literal.to_float();
		if (p_literal.contains(".") || p_literal.contains("e") || p_literal.contains("E")) {
			r_spec.fractional = true;
		}
	}
	r_spec.nums.push_back(v);
}

// The side of a name an operator is on: p_op is that operator, p_other the token across it (or -1).
void read_operator(const Vector<Tok> &p_t, int p_op, int p_other, PathSpec &r_spec) {
	const Tok &op = p_t[p_op];
	if (op.kind != Tok::OP) {
		return;
	}
	// A minus in front of a number belongs to the number.
	if (p_other >= 0 && p_other < p_t.size() && p_t[p_other].kind == Tok::OP && p_t[p_other].s == "-" && p_other + 1 < p_t.size() && p_op < p_other) {
		p_other++;
	}
	const Tok *other = (p_other >= 0 && p_other < p_t.size()) ? &p_t[p_other] : nullptr;
	if (op.s == "<" || op.s == ">" || op.s == "<=" || op.s == ">=") {
		r_spec.num = true;
		if (other && other->kind == Tok::NUMBER) {
			add_number(r_spec, other->s);
		}
	} else if (op.s == "==" || op.s == "!=") {
		if (other && other->kind == Tok::NUMBER) {
			r_spec.num = true;
			add_number(r_spec, other->s);
		} else if (other && other->kind == Tok::STRING) {
			r_spec.str = true;
			r_spec.strs.push_back(other->s);
		}
	} else if (op.s == "+" || op.s == "-" || op.s == "*" || op.s == "/" || op.s == "%" || op.s == "**" || op.s == "<<" || op.s == ">>" || op.s == "&" || op.s == "|" || op.s == "^") {
		if (other && other->kind == Tok::STRING) {
			r_spec.str = true;
		} else {
			r_spec.num = true;
		}
	}
}

// Finds the names an expression reads. r_external is set when it calls a method on something (`Lighthouse.has_oil()`) or indexes
// something: a fuzzer has no game to answer that. r_specs (may be null) collects what each name is compared with.
void analyse_tokens(const Vector<Tok> &p_t, Specs *r_specs, bool &r_external) {
	const int n = p_t.size();
	for (int i = 0; i < n; i++) {
		if (p_t[i].kind != Tok::IDENT) {
			continue;
		}
		if (i > 0 && tok_is(p_t[i - 1], Tok::PUNCT, ".")) {
			continue;
		}
		if (is_keyword(p_t[i].s)) {
			continue;
		}
		String path = p_t[i].s;
		int depth = 1;
		int j = i + 1;
		while (j + 1 < n && tok_is(p_t[j], Tok::PUNCT, ".") && p_t[j + 1].kind == Tok::IDENT) {
			path += "." + p_t[j + 1].s;
			depth++;
			j += 2;
		}
		const bool call = j < n && tok_is(p_t[j], Tok::PUNCT, "(");
		const bool index = j < n && tok_is(p_t[j], Tok::PUNCT, "[");
		if (call || index) {
			if (depth > 1 || index) {
				r_external = true;
			}
			i = j - 1; // a bare call is the game's or the engine's; its arguments are read next
			continue;
		}
		if (r_specs) {
			PathSpec &spec = (*r_specs)[path];
			if (j < n) {
				read_operator(p_t, j, j + 1, spec);
			}
			if (i > 0) {
				read_operator(p_t, i - 1, i - 2, spec);
			}
		}
		i = j - 1;
	}
}

void analyse_expression(const String &p_expr, Specs *r_specs, bool &r_external) {
	analyse_tokens(tokenize(p_expr), r_specs, r_external);
}

void scan_stmt(const Stmt *p_stmt, Specs &r_specs) {
	bool ignored = false;
	switch (p_stmt->type) {
		case ST_IF:
		case ST_NODE:
		case ST_POOL:
		case ST_SET:
			if (!p_stmt->expr.is_empty()) {
				analyse_expression(p_stmt->expr, &r_specs, ignored);
			}
			break;
		default:
			break;
	}
	if (p_stmt->type == ST_SET && !p_stmt->name.is_empty()) {
		PathSpec &spec = r_specs[p_stmt->name];
		if (!p_stmt->op.is_empty() && p_stmt->op != "=") {
			spec.num = true;
		}
	}
	if (!p_stmt->cond.is_empty()) {
		analyse_expression(p_stmt->cond, &r_specs, ignored);
	}
	if (p_stmt->type == ST_LINE || p_stmt->type == ST_CHOICE) {
		Vector<Interpolation> found;
		find_interpolations(p_stmt->text, found);
		for (const Interpolation &f : found) {
			analyse_expression(f.expr, &r_specs, ignored);
		}
	}
	for (uint32_t b = 0; b < p_stmt->blocks.size(); b++) {
		for (uint32_t k = 0; k < p_stmt->blocks[b].size(); k++) {
			scan_stmt(p_stmt->blocks[b][k], r_specs);
		}
	}
}

// ---------------------------------------------------------------------------------------------------------------------------
// What a run saw

struct StmtStat {
	int hits = 0;
	int shown = 0;
	int enabled = 0;
	int taken = 0;
	int cond_true = 0;
	int cond_false = 0;
	bool external = false;
};

struct FileData {
	String path;
	Ref<DialogueResource> res;
	HashMap<int, StmtStat> stats;
};

struct RunHit {
	int count = 0;
	String file;
};

class Watcher : public DialogueObserver {
public:
	HashMap<String, FileData> files;
	HashMap<String, bool> external_cache;
	HashMap<String, int> taken_by_line; // file:line -> times taken, in every run so far
	HashMap<const Stmt *, RunHit> run_hits; // this run
	Ref<RandomNumberGenerator> rng;
	Vector<DialogueFuzzer::Finding> findings;
	HashMap<String, int> finding_index;

	void add_finding(const String &p_file, int p_line, int p_column, const String &p_severity, const String &p_code, const String &p_message) {
		const String key = p_file + "|" + itos(p_line) + "|" + itos(p_column) + "|" + p_code + "|" + p_message;
		HashMap<String, int>::Iterator it = finding_index.find(key);
		if (it) {
			findings.write[it->value].count++;
			return;
		}
		DialogueFuzzer::Finding f;
		f.file = p_file;
		f.line = p_line;
		f.column = p_column;
		f.severity = p_severity;
		f.code = p_code;
		f.message = p_message;
		finding_index[key] = findings.size();
		findings.push_back(f);
	}

	StmtStat *stat(const Ref<DialogueResource> &p_res, const Stmt *p_stmt) {
		if (p_res.is_null() || !p_stmt) {
			return nullptr;
		}
		HashMap<String, FileData>::Iterator it = files.find(p_res->get_path());
		if (!it) {
			return nullptr; // a file the fuzzer was not asked about
		}
		return &it->value.stats[p_stmt->id];
	}

	bool is_external(const String &p_expr) {
		HashMap<String, bool>::Iterator it = external_cache.find(p_expr);
		if (it) {
			return it->value;
		}
		bool external = false;
		analyse_expression(p_expr, nullptr, external);
		external_cache[p_expr] = external;
		return external;
	}

	static String condition_of(const Stmt *p_stmt) {
		return (p_stmt->type == ST_LINE || p_stmt->type == ST_CHOICE) ? p_stmt->cond : p_stmt->expr;
	}

	virtual void on_enter(const Ref<DialogueResource> &p_res, const Stmt *p_entry) override {
		StmtStat *s = stat(p_res, p_entry);
		if (s) {
			s->hits++;
		}
	}
	virtual void on_line(const Ref<DialogueResource> &p_res, const Stmt *p_line) override {
		StmtStat *s = stat(p_res, p_line);
		if (s) {
			s->hits++;
		}
		RunHit &h = run_hits[p_line];
		h.count++;
		h.file = p_res->get_path();
	}
	virtual void on_choice_shown(const Ref<DialogueResource> &p_res, const Stmt *p_choice, bool p_enabled) override {
		StmtStat *s = stat(p_res, p_choice);
		if (s) {
			s->shown++;
			if (p_enabled) {
				s->enabled++;
			}
		}
	}
	virtual void on_choice_taken(const Ref<DialogueResource> &p_res, const Stmt *p_choice) override {
		StmtStat *s = stat(p_res, p_choice);
		if (s) {
			s->taken++;
		}
		taken_by_line[p_res->get_path() + ":" + itos(p_choice->line)]++;
		RunHit &h = run_hits[p_choice];
		h.count++;
		h.file = p_res->get_path();
	}
	virtual void on_choices_none(const Ref<DialogueResource> &p_res, const Stmt *p_group) override {
		if (!files.has(p_res->get_path())) {
			return;
		}
		add_finding(p_res->get_path(), p_group->line, p_group->column, "warning", "choices.none_available", "Nothing could be chosen here: every choice was hidden, locked or already taken, so the conversation went on past it (or ended). Add a `[fallback]` choice if the player should always have a way out.");
	}
	virtual void on_condition(const Ref<DialogueResource> &p_res, const Stmt *p_stmt, bool p_result) override {
		StmtStat *s = stat(p_res, p_stmt);
		if (!s) {
			return;
		}
		if (p_result) {
			s->cond_true++;
		} else {
			s->cond_false++;
		}
		if (is_external(condition_of(p_stmt))) {
			s->external = true;
		}
	}
	virtual void on_dead_end(const Ref<DialogueResource> &p_res, const Stmt *p_stmt, const String &p_reason) override {
		if (!files.has(p_res->get_path()) || !p_stmt) {
			return;
		}
		String message;
		if (p_reason == "unavailable") {
			message = "Dead end: this jump leads to a node whose `when` guards all failed, so the conversation stopped here. Give the node a version with no `when` to fall back on.";
		} else if (p_reason == "no_line") {
			message = "Dead end: this pool had nothing to say (each line was spent by `[once]` or its condition was false), so the conversation stopped.";
		} else {
			message = "Dead end: no `" + p_stmt->name + "` could start, because every one of them has a `when` that failed.";
		}
		add_finding(p_res->get_path(), p_stmt->line, p_stmt->column, "warning", "dead_end", message);
	}
	virtual void on_error(const String &p_message, const Ref<DialogueResource> &p_res, const Stmt *p_stmt) override {
		const String file = p_res.is_valid() ? p_res->get_path() : String();
		if (p_message.contains("200,000 steps")) {
			add_finding(file, p_stmt ? p_stmt->line : 0, p_stmt ? p_stmt->column : 0, "error", "loop.no_exit", "The conversation looped through jumps for 200,000 steps without showing anything. A jump loop needs a line or a choice in it.");
			return;
		}
		add_finding(file, p_stmt ? p_stmt->line : 0, p_stmt ? p_stmt->column : 0, "error", "runtime.error", p_message);
	}
	virtual bool on_external(const String &p_expr, const Ref<DialogueResource> &p_res, const Stmt *p_where, Variant &r_value) override {
		if (!is_external(p_expr)) {
			return false;
		}
		if (p_where && p_where->type == ST_SET && p_expr == p_where->expr) {
			r_value = int64_t(rng->randi_range(0, 3));
		} else if (p_where && p_expr == condition_of(p_where)) {
			r_value = rng->randf() < 0.5;
		} else {
			r_value = String("?");
		}
		return true;
	}
	virtual bool on_do(const Ref<DialogueResource> &p_res, const Stmt *p_stmt) override {
		return true; // a tool has no game to run it in
	}
};

// ---------------------------------------------------------------------------------------------------------------------------
// Made-up state

Variant pick_value(const PathSpec &p_spec, int p_run, const Ref<RandomNumberGenerator> &p_rng) {
	if (p_spec.num) {
		if (p_run == 0) {
			return int64_t(0);
		}
		double top = 100.0;
		for (double v : p_spec.nums) {
			top = MAX(top, v + 1.0);
		}
		if (p_run == 1) {
			return p_spec.fractional ? Variant(top) : Variant(int64_t(top));
		}
		double v = 0.0;
		const double roll = p_rng->randf();
		if (!p_spec.nums.is_empty() && roll < 0.6) {
			// What the file tests it against, one less and one more: the places a condition changes.
			v = p_spec.nums[p_rng->randi_range(0, p_spec.nums.size() - 1)] + double(p_rng->randi_range(-1, 1));
		} else if (roll < 0.75) {
			v = double(p_rng->randi_range(0, 30));
		} else {
			static const double basics[] = { 0, 1, -1, 2, 5, 10, 100 };
			v = basics[p_rng->randi_range(0, 6)];
		}
		return p_spec.fractional ? Variant(v) : Variant(int64_t(v));
	}
	if (p_spec.str) {
		if (p_run == 0) {
			return String();
		}
		if (p_run == 1 && !p_spec.strs.is_empty()) {
			return p_spec.strs[p_spec.strs.size() - 1];
		}
		if (!p_spec.strs.is_empty() && p_rng->randf() < 0.7) {
			return p_spec.strs[p_rng->randi_range(0, p_spec.strs.size() - 1)];
		}
		return p_rng->randf() < 0.5 ? String() : String("x");
	}
	if (p_run == 0) {
		return false;
	}
	if (p_run == 1) {
		return true;
	}
	const double roll = p_rng->randf();
	if (roll < 0.45) {
		return true;
	}
	if (roll < 0.9) {
		return false;
	}
	return Variant();
}

Dictionary make_variables(const Specs &p_specs, int p_run, const Ref<RandomNumberGenerator> &p_rng) {
	Vector<String> paths;
	for (const KeyValue<String, PathSpec> &kv : p_specs) {
		paths.push_back(kv.key);
	}
	paths.sort();
	Dictionary vars;
	for (const String &path : paths) {
		bool container = false;
		for (const String &other : paths) {
			if (other.begins_with(path + ".")) {
				container = true;
				break;
			}
		}
		if (container) {
			continue;
		}
		const Vector<String> parts = path.split(".");
		if (Engine::get_singleton()->has_singleton(parts[0])) {
			continue; // the engine's own, not the game's
		}
		Dictionary cur = vars;
		for (int i = 0; i + 1 < parts.size(); i++) {
			const Variant existing = cur.get(parts[i], Variant());
			if (existing.get_type() == Variant::DICTIONARY) {
				cur = existing;
			} else {
				Dictionary next;
				cur[parts[i]] = next;
				cur = next;
			}
		}
		cur[parts[parts.size() - 1]] = pick_value(p_specs[path], p_run, p_rng);
	}
	return vars;
}

struct FindingLess {
	bool operator()(const DialogueFuzzer::Finding &p_a, const DialogueFuzzer::Finding &p_b) const {
		if (p_a.file != p_b.file) {
			return p_a.file < p_b.file;
		}
		if (p_a.line != p_b.line) {
			return p_a.line < p_b.line;
		}
		if (p_a.column != p_b.column) {
			return p_a.column < p_b.column;
		}
		return p_a.code < p_b.code;
	}
};

String excerpt(const String &p_text) {
	String t = bbcode_to_plain(p_text).strip_edges();
	if (t.is_empty()) {
		return "(no text)";
	}
	if (t.length() > 48) {
		t = t.substr(0, 45) + "...";
	}
	return t;
}

String percent(int p_part, int p_whole) {
	return p_whole <= 0 ? String("-") : itos(int(Math::round(100.0 * p_part / p_whole))) + "%";
}

// Walks a statement and what is inside it.
template <typename F>
void walk(const Stmt *p_stmt, F &p_fn) {
	p_fn(p_stmt);
	for (uint32_t b = 0; b < p_stmt->blocks.size(); b++) {
		for (uint32_t k = 0; k < p_stmt->blocks[b].size(); k++) {
			walk(p_stmt->blocks[b][k], p_fn);
		}
	}
}

// The statement above p_stmt that kept it from running (an entry nothing entered, a branch whose condition never went that way, a
// choice nobody took), or null when nothing above it did.
const Stmt *blocked_by(const Stmt *p_stmt, const HashMap<int, StmtStat> &p_stats, bool p_entry_ok) {
	const Stmt *child = p_stmt;
	for (const Stmt *p = p_stmt->parent; p; child = p, p = p->parent) {
		const StmtStat *st = p_stats.getptr(p->id);
		const int hits = st ? st->hits : 0;
		switch (p->type) {
			case ST_NODE:
			case ST_POOL:
				if (hits == 0 && !p_entry_ok) {
					return p;
				}
				break;
			case ST_IF: {
				const int needed = child->parent_block == 0 ? (st ? st->cond_true : 0) : (st ? st->cond_false : 0);
				if (needed == 0) {
					return p;
				}
			} break;
			case ST_CHOICE:
				if ((st ? st->taken : 0) == 0) {
					return p;
				}
				break;
			default:
				break;
		}
	}
	return nullptr;
}

} // namespace

// ---------------------------------------------------------------------------------------------------------------------------
// The fuzzer

Dictionary DialogueFuzzer::fuzz(const Array &p_resources) {
	findings.clear();
	coverage.clear();
	report.clear();
	text = String();

	Watcher w;
	w.rng.instantiate();
	w.rng->set_seed(seed);

	// Work on copies, written and read again, so every statement has the line it is written on (a graph edit leaves them stale) and the
	// caller's resources are not touched.
	Vector<Ref<DialogueResource>> targets;
	Dictionary resources;
	Specs specs;
	HashSet<String> scanned;
	for (int i = 0; i < p_resources.size(); i++) {
		Ref<DialogueResource> r = p_resources[i];
		if (r.is_null()) {
			continue;
		}
		const String path = r->get_path().is_empty() ? String("(unsaved)") : r->get_path();
		if (path.get_extension().to_lower() == "cast") {
			continue;
		}
		Ref<DialogueResource> c;
		c.instantiate();
		c->set_path_cache(path);
		c->set_source(r->get_source());
		if (c->has_errors()) {
			w.add_finding(path, 0, 0, "info", "fuzz.skipped", "Not fuzzed: the file has syntax errors, so it cannot be played.");
			continue;
		}
		targets.push_back(c);
		scanned.insert(path);
		resources[path] = c;
		resources[path.get_file()] = c;
		resources[path.get_file().get_basename()] = c;
		FileData fd;
		fd.path = path;
		fd.res = c;
		w.files[path] = fd;
	}
	// The names the targets read, and the files they jump into (read for their names too, not fuzzed).
	Vector<Ref<DialogueResource>> to_scan = targets;
	Vector<Ref<DialogueResource>> others; // keeps the extra files alive
	for (int k = 0; k < to_scan.size() && k < 64; k++) {
		const Ref<DialogueResource> &r = to_scan[k];
		for (uint32_t i = 0; i < r->get_tree().root.size(); i++) {
			scan_stmt(r->get_tree().root[i], specs);
		}
		Vector<Stmt *> jumps = r->get_tree().find_all(ST_JUMP);
		jumps.append_array(r->get_tree().find_all(ST_CALL));
		for (const Stmt *s : jumps) {
			String file, node;
			split_target(s->target, file, node);
			if (file.is_empty() || resources.has(file) || resources.has(file.get_file()) || resources.has(file.get_file().get_basename())) {
				continue;
			}
			const String resolved = DialogueResource::resolve_path(r->get_path(), file);
			if (resolved.is_empty() || scanned.has(resolved)) {
				continue;
			}
			scanned.insert(resolved);
			Ref<DialogueResource> other;
			other.instantiate();
			other->set_path_cache(resolved);
			if (other->load_file(resolved) == OK && !other->has_errors()) {
				others.push_back(other);
				to_scan.push_back(other);
			}
		}
	}

	DialogueRunner *runner = memnew(DialogueRunner);
	runner->set_observer(&w);
	runner->set_resources(resources);
	runner->set_voice_auto_play(false);
	runner->set_use_translations(false);

	int total_runs = 0;
	int total_steps = 0;
	int entry_points = 0;
	Dictionary reasons;
	for (const Ref<DialogueResource> &res : targets) {
		Vector<String> names;
		if (!entries.is_empty()) {
			for (const String &n : entries) {
				if (res->has_node(n)) {
					names.push_back(n);
				}
			}
		} else {
			const PackedStringArray nodes = res->get_node_names();
			if (nodes.has("start")) {
				names.push_back("start");
			} else if (!nodes.is_empty()) {
				names.push_back(nodes[0]);
			}
			for (const String &pool : res->get_pool_names()) {
				names.push_back(pool);
			}
		}
		for (const String &entry : names) {
			entry_points++;
			for (int run = 0; run < runs; run++) {
				total_runs++;
				w.run_hits.clear();
				runner->reset_memory();
				runner->set_variables(make_variables(specs, run, w.rng));
				runner->set_seed(int64_t(w.rng->randi()));
				const Error err = runner->start(res, entry);
				if (err == ERR_UNAVAILABLE) {
					const Vector<Stmt *> es = res->get_entries(entry);
					if (!es.is_empty()) {
						w.on_dead_end(res, es[0], "entry");
					}
					reasons["unavailable"] = int(reasons.get("unavailable", 0)) + 1;
					continue;
				}
				int steps = 0;
				bool capped = false;
				while (runner->is_active()) {
					if (++steps > max_steps) {
						capped = true;
						break;
					}
					const int state = runner->get_state_id();
					if (state == DialogueRunner::STATE_LINE) {
						runner->advance();
					} else if (state == DialogueRunner::STATE_CHOICES) {
						const Array ch = runner->get_choices();
						Vector<int> open;
						for (int i = 0; i < ch.size(); i++) {
							if (bool(Dictionary(ch[i]).get("enabled", true))) {
								open.push_back(i);
							}
						}
						if (open.is_empty()) {
							break;
						}
						int pick = open[w.rng->randi_range(0, open.size() - 1)];
						if (w.rng->randf() >= 0.25) {
							// Lean to what was taken least, so a path the random picks keep missing gets its turn.
							int least = INT32_MAX;
							Vector<int> tied;
							for (int idx : open) {
								const String key = runner->get_file() + ":" + itos(int(Dictionary(ch[idx]).get("line", 0)));
								const int taken = w.taken_by_line.has(key) ? w.taken_by_line[key] : 0;
								if (taken < least) {
									least = taken;
									tied.clear();
								}
								if (taken == least) {
									tied.push_back(idx);
								}
							}
							pick = tied[w.rng->randi_range(0, tied.size() - 1)];
						}
						runner->choose(pick);
					} else {
						break; // waiting for something a tool cannot give
					}
				}
				total_steps += MIN(steps, max_steps);
				if (capped) {
					const Stmt *worst = nullptr;
					int most = 0;
					String worst_file;
					for (const KeyValue<const Stmt *, RunHit> &kv : w.run_hits) {
						if (kv.value.count > most) {
							most = kv.value.count;
							worst = kv.key;
							worst_file = kv.value.file;
						}
					}
					if (worst) {
						w.add_finding(worst_file, worst->line, worst->column, "warning", "loop.no_exit", vformat("The conversation was still going after %d steps, and kept coming back here (%d times in one run). If the player cannot leave, add a choice or a condition that ends it. (Raise the step limit if it is only long.)", max_steps, most));
					}
					runner->stop();
					reasons["capped"] = int(reasons.get("capped", 0)) + 1;
				} else {
					const String reason = runner->get_finish_reason();
					reasons[reason] = int(reasons.get(reason, 0)) + 1;
				}
			}
		}
	}
	memdelete(runner);

	// What the runs left: lines, choices and conditions nobody reached.
	Array file_reports;
	for (const Ref<DialogueResource> &res : targets) {
		FileData &fd = w.files[res->get_path()];
		const String &path = fd.path;
		const DialogueTalk::Tree &tree = res->get_tree();
		Dictionary lines_cov;
		Dictionary choices_cov;
		Dictionary cond_cov;
		Dictionary nodes_cov;
		int lines_total = 0;
		int lines_reached = 0;
		int choices_total = 0;
		int choices_taken = 0;
		int cond_total = 0;
		int cond_both = 0;
		HashMap<String, int> name_count;
		for (uint32_t i = 0; i < tree.root.size(); i++) {
			const Stmt *entry = tree.root[i];
			if (entry->type != ST_NODE && entry->type != ST_POOL) {
				continue;
			}
			const StmtStat entry_stat = fd.stats.has(entry->id) ? fd.stats[entry->id] : StmtStat();
			// The entry points are the ones the fuzzer started; any other node is reached by a jump or never.
			int node_lines = 0;
			int node_reached = 0;
			auto visit = [&](const Stmt *s) {
				const StmtStat st = fd.stats.has(s->id) ? fd.stats[s->id] : StmtStat();
				if (s->type == ST_LINE) {
					node_lines++;
					lines_total++;
					if (st.hits > 0) {
						node_reached++;
						lines_reached++;
					}
					lines_cov[s->line] = st.hits;
				} else if (s->type == ST_CHOICE) {
					choices_total++;
					if (st.taken > 0) {
						choices_taken++;
					}
					Dictionary c;
					c["shown"] = st.shown;
					c["enabled"] = st.enabled;
					c["taken"] = st.taken;
					choices_cov[s->line] = c;
				}
				const String cond = Watcher::condition_of(s);
				const bool has_cond = !cond.is_empty() && (s->type == ST_IF || s->type == ST_NODE || s->type == ST_POOL || s->type == ST_LINE || s->type == ST_CHOICE);
				if (has_cond) {
					Dictionary c;
					c["true"] = st.cond_true;
					c["false"] = st.cond_false;
					c["external"] = st.external;
					cond_cov[s->line] = c;
					if (!st.external && st.cond_true + st.cond_false > 0) {
						cond_total++;
						if (st.cond_true > 0 && st.cond_false > 0) {
							cond_both++;
						}
					}
				}
			};
			walk(entry, visit);
			String key = entry->name;
			const int seen_before = name_count.has(key) ? name_count[key] : 0;
			name_count[key] = seen_before + 1;
			if (seen_before > 0) {
				key += "#" + itos(seen_before + 1);
			}
			Dictionary nc;
			nc["line"] = entry->line;
			nc["entered"] = entry_stat.hits;
			nc["lines_total"] = node_lines;
			nc["lines_reached"] = node_reached;
			nc["pool"] = entry->type == ST_POOL;
			nodes_cov[key] = nc;
		}

		// Findings.
		for (uint32_t i = 0; i < tree.root.size(); i++) {
			const Stmt *entry = tree.root[i];
			if (entry->type != ST_NODE && entry->type != ST_POOL) {
				continue;
			}
			const StmtStat entry_stat = fd.stats.has(entry->id) ? fd.stats[entry->id] : StmtStat();
			const bool entered = entry_stat.hits > 0;
			if (!entered) {
				int count = 0;
				auto counter = [&](const Stmt *s) {
					if (s->type == ST_LINE) {
						count++;
					}
				};
				walk(entry, counter);
				// A guard that never passed has its own finding below; a node nothing reached says so here.
				if (entry->expr.is_empty() || entry_stat.cond_true + entry_stat.cond_false == 0) {
					w.add_finding(path, entry->line, entry->column, "warning", "node.unreached", vformat("`%s` was never entered in %d run(s), so none of its %d line(s) were said. Nothing the fuzzer could do leads here.", entry->name, runs, count));
				}
			}
			auto check = [&](const Stmt *s) {
				const StmtStat st = fd.stats.has(s->id) ? fd.stats[s->id] : StmtStat();
				const String cond = Watcher::condition_of(s);
				const bool has_cond = !cond.is_empty() && (s->type == ST_IF || s->type == ST_NODE || s->type == ST_POOL || s->type == ST_LINE || s->type == ST_CHOICE);
				bool cond_reported = false;
				if (has_cond && !st.external && (s->type == ST_NODE || s->type == ST_POOL || entered) && !blocked_by(s, fd.stats, false)) {
					const int samples = st.cond_true + st.cond_false;
					if (samples >= MIN_CONDITION_SAMPLES) {
						if (st.cond_true == 0) {
							String what = " It was false all " + itos(samples) + " time(s) the fuzzer read it.";
							if (s->type == ST_IF) {
								what += " What is inside the `if` never ran.";
							} else if (s->type == ST_LINE || s->type == ST_CHOICE) {
								what += " The " + String(s->type == ST_LINE ? "line" : "choice") + " never showed.";
							}
							w.add_finding(path, s->line, s->column, "warning", "condition.never_true", "`" + cond + "` was never true." + what + " Is the name spelled the way the game spells it, or can the game ever make it true?");
							cond_reported = true;
						} else if (st.cond_false == 0) {
							w.add_finding(path, s->line, s->column, "info", "condition.never_false", "`" + cond + "` was always true (" + itos(samples) + " time(s)), so it never keeps anything out.");
						}
					}
				}
				if (!entered && entry->type == ST_NODE) {
					return; // said once for the node
				}
				if (blocked_by(s, fd.stats, entered)) {
					return; // the statement above it has its own finding
				}
				if (s->type == ST_LINE && st.hits == 0 && !cond_reported) {
					w.add_finding(path, s->line, s->column, "warning", "line.unreached", "This line was never said in " + itos(runs) + " run(s): \"" + excerpt(s->text) + "\".");
				} else if (s->type == ST_CHOICE && !cond_reported) {
					if (st.shown == 0) {
						w.add_finding(path, s->line, s->column, "warning", "choice.never_shown", "This choice was never shown to the player: " + excerpt(s->text) + ".");
					} else if (st.enabled == 0) {
						w.add_finding(path, s->line, s->column, "warning", "choice.always_locked", "This choice was shown " + itos(st.shown) + " time(s) and always locked, so it could never be taken: \"" + excerpt(s->text) + "\".");
					} else if (st.taken == 0) {
						w.add_finding(path, s->line, s->column, "info", "choice.never_taken", "This choice was shown " + itos(st.shown) + " time(s) and never picked: \"" + excerpt(s->text) + "\". (The fuzzer picks at random, so it may only be rare.)");
					}
				}
			};
			if (entered || !entry->expr.is_empty() || entry->type == ST_POOL) {
				walk(entry, check);
			}
		}

		Dictionary fr;
		fr["file"] = path;
		fr["lines_total"] = lines_total;
		fr["lines_reached"] = lines_reached;
		fr["choices_total"] = choices_total;
		fr["choices_taken"] = choices_taken;
		fr["conditions_total"] = cond_total;
		fr["conditions_both"] = cond_both;
		file_reports.push_back(fr);
		Dictionary cov;
		cov["lines"] = lines_cov;
		cov["choices"] = choices_cov;
		cov["conditions"] = cond_cov;
		cov["nodes"] = nodes_cov;
		cov["lines_total"] = lines_total;
		cov["lines_reached"] = lines_reached;
		coverage[path] = cov;
	}

	findings = w.findings;
	findings.sort_custom<FindingLess>();

	report["runs"] = total_runs;
	report["runs_per_entry"] = runs;
	report["entry_points"] = entry_points;
	report["steps"] = total_steps;
	report["seed"] = seed;
	report["max_steps"] = max_steps;
	report["finish_reasons"] = reasons;
	report["files"] = file_reports;
	report["findings"] = get_findings();
	report["coverage"] = coverage;
	text = get_text(true);
	return report;
}

Dictionary DialogueFuzzer::fuzz_files(const PackedStringArray &p_paths) {
	Array list;
	for (const String &path : p_paths) {
		Ref<DialogueResource> r;
		r.instantiate();
		r->set_path_cache(path);
		if (r->load_file(path) == OK) {
			list.push_back(r);
		}
	}
	return fuzz(list);
}

Array DialogueFuzzer::get_findings() const {
	Array out;
	for (const Finding &f : findings) {
		Dictionary d;
		d["file"] = f.file;
		d["line"] = f.line;
		d["column"] = f.column;
		d["severity"] = f.severity;
		d["code"] = f.code;
		d["message"] = f.message;
		d["count"] = f.count;
		out.push_back(d);
	}
	return out;
}

String DialogueFuzzer::format_findings(bool p_include_info) const {
	String out;
	for (const Finding &f : findings) {
		if (f.severity == "info" && !p_include_info) {
			continue;
		}
		String where = f.file;
		if (f.line > 0) {
			where += ":" + itos(f.line) + ":" + itos(MAX(f.column, 1));
		}
		out += where + ": " + f.severity + ": " + f.message + (f.count > 1 ? vformat(" (%d times)", f.count) : String()) + " [" + f.code + "]\n";
	}
	return out;
}

String DialogueFuzzer::get_text(bool p_include_info) const {
	String out;
	out += vformat("Fuzzed %d entry point(s), %d run(s) each (%d in all, %d steps), seed %d.\n", int(report.get("entry_points", 0)), int(report.get("runs_per_entry", runs)), int(report.get("runs", 0)), int(report.get("steps", 0)), int64_t(seed));
	const Array files = report.get("files", Array());
	for (int i = 0; i < files.size(); i++) {
		const Dictionary f = files[i];
		out += vformat("%s: lines %d/%d (%s), choices taken %d/%d, conditions both true and false %d/%d\n", String(f["file"]), int(f["lines_reached"]), int(f["lines_total"]), percent(int(f["lines_reached"]), int(f["lines_total"])), int(f["choices_taken"]), int(f["choices_total"]), int(f["conditions_both"]), int(f["conditions_total"]));
	}
	out += format_findings(p_include_info);
	int errors = 0;
	int warnings = 0;
	for (const Finding &f : findings) {
		errors += f.severity == "error" ? 1 : 0;
		warnings += f.severity == "warning" ? 1 : 0;
	}
	out += vformat("%d error(s), %d warning(s).\n", errors, warnings);
	return out;
}

void DialogueFuzzer::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_runs", "runs"), &DialogueFuzzer::set_runs);
	ClassDB::bind_method(D_METHOD("get_runs"), &DialogueFuzzer::get_runs);
	ClassDB::bind_method(D_METHOD("set_seed", "seed"), &DialogueFuzzer::set_seed);
	ClassDB::bind_method(D_METHOD("get_seed"), &DialogueFuzzer::get_seed);
	ClassDB::bind_method(D_METHOD("set_max_steps", "steps"), &DialogueFuzzer::set_max_steps);
	ClassDB::bind_method(D_METHOD("get_max_steps"), &DialogueFuzzer::get_max_steps);
	ClassDB::bind_method(D_METHOD("set_entries", "entries"), &DialogueFuzzer::set_entries);
	ClassDB::bind_method(D_METHOD("get_entries"), &DialogueFuzzer::get_entries);
	ClassDB::bind_method(D_METHOD("fuzz", "resources"), &DialogueFuzzer::fuzz);
	ClassDB::bind_method(D_METHOD("fuzz_files", "paths"), &DialogueFuzzer::fuzz_files);
	ClassDB::bind_method(D_METHOD("get_findings"), &DialogueFuzzer::get_findings);
	ClassDB::bind_method(D_METHOD("get_coverage"), &DialogueFuzzer::get_coverage);
	ClassDB::bind_method(D_METHOD("get_report"), &DialogueFuzzer::get_report);
	ClassDB::bind_method(D_METHOD("get_text", "include_info"), &DialogueFuzzer::get_text, DEFVAL(true));

	ADD_PROPERTY(PropertyInfo(Variant::INT, "runs", PROPERTY_HINT_RANGE, "1,100000,1"), "set_runs", "get_runs");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "seed"), "set_seed", "get_seed");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "max_steps", PROPERTY_HINT_RANGE, "10,100000,1"), "set_max_steps", "get_max_steps");
	ADD_PROPERTY(PropertyInfo(Variant::PACKED_STRING_ARRAY, "entries"), "set_entries", "get_entries");
}
