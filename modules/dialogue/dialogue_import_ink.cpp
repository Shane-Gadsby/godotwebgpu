/**************************************************************************/
/*  dialogue_import_ink.cpp                                               */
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

#include "dialogue_import_internal.h"

// Ink stories (.ink source) to .talk. The compiled `.ink.json` is a stack machine and is not read: compile nothing, give the importer the source.
//
//   * Top-level text is node `start`; a knot `=== name ===` is node `name`, a stitch `= part` of it node `name_part`; a divert is `->`, a
//     tunnel `-> k ->` is `call`, `-> END` and `-> DONE` are `-> END`.
//   * A choice `* text [only the choice] and what is said after` is a choice (`*` once only: `[once]`; `+` sticky) whose body starts with the
//     line the player said (speaker `player`), then what follows it, and a nested choice (`**`) is a choice in that body. A gather `-` is
//     what follows the choices; a labelled gather at the top of a knot becomes a node of its own, so a divert to it works.
//   * `VAR` and `CONST` are `set` lines at the top of node `start`; `~ x = x + 1` is `set`; a function call is `do`; `{x > 1: a | b}` on a
//     line is an `if`; a knot's name in an expression is its visit count, `seen("name")`.
//   * A line `Name: text` is spoken by `name` (the option `speaker_lines`, default on).
// What has no equivalent (functions, lists, threads, sequences inside a line, knot parameters) is reported.

namespace DialogueImportImpl {

namespace {

struct ILine {
	int no = 0;
	String text;
};

struct Section {
	String node;
	String knot;
	String stitch;
	int line = 0;
	bool skip = false; // a function
	Vector<ILine> lines;
};

struct VarInit {
	String name;
	String value;
	int line = 0;
};

struct Ink {
	Out &o;
	Vector<Section> sections;
	Vector<VarInit> inits;
	HashSet<String> knots;
	HashMap<String, Vector<String>> stitches; // knot to its stitches
	HashMap<String, String> labels; // `knot` + "/" + label (and stitch variants) to the node a labelled gather became
	HashSet<String> reported;
	String scope;
	String player = "player";
	bool speaker_lines = true;
	Section *sec = nullptr;
	int split_count = 0;

	Ink(Out &p_out) :
			o(p_out) {}

	// ----- Reading

	static bool is_name_char(char32_t c) {
		return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || c > 127;
	}

	void note_once(int p_line, const String &p_key, const String &p_severity, const String &p_code, const String &p_what, const String &p_todo) {
		if (reported.has(p_key)) {
			return;
		}
		reported.insert(p_key);
		o.report(p_line, p_severity, p_code, p_what, p_todo);
	}

	void read(const String &p_source) {
		Vector<String> raw = read_lines(p_source);
		// Block comments out, keeping the line count.
		bool in_block = false;
		for (int i = 0; i < raw.size(); i++) {
			String t = raw[i];
			String out;
			int k = 0;
			while (k < t.length()) {
				if (in_block) {
					const int end = t.find("*/", k);
					if (end < 0) {
						k = t.length();
					} else {
						in_block = false;
						k = end + 2;
					}
				} else {
					const int start = t.find("/*", k);
					if (start < 0) {
						out += t.substr(k);
						k = t.length();
					} else {
						out += t.substr(k, start - k);
						in_block = true;
						k = start + 2;
					}
				}
			}
			const int sl = out.find("//");
			if (sl >= 0) {
				out = out.left(sl);
			}
			raw.write[i] = out;
		}
		Section top;
		top.node = "start";
		top.line = 1;
		sections.push_back(top);
		String cur_knot;
		for (int i = 0; i < raw.size(); i++) {
			const String t = raw[i].strip_edges();
			if (t.is_empty()) {
				continue;
			}
			ILine l;
			l.no = i + 1;
			l.text = t;
			if (t.begins_with("==")) {
				// `=== name(params) ===` or `=== function name(params) ===`
				String h = t;
				while (h.begins_with("=")) {
					h = h.substr(1);
				}
				while (h.ends_with("=")) {
					h = h.left(h.length() - 1);
				}
				h = h.strip_edges();
				Section s;
				s.line = l.no;
				if (h.begins_with("function ")) {
					s.skip = true;
					h = h.substr(9).strip_edges();
				}
				const int paren = h.find_char('(');
				String name = paren < 0 ? h : h.left(paren).strip_edges();
				if (paren >= 0 && !s.skip) {
					note_once(l.no, "params:" + name, "warning", "ink.params", "The knot `" + name + "` takes parameters (`" + h.substr(paren) + "`), which a node cannot.", "Pass them in the context of DialogueRunner.start, or `set` them before the jump.");
				}
				s.knot = sanitize_name(name);
				s.node = s.knot;
				if (s.skip) {
					o.warn(l.no, "ink.function", "The function `" + name + "` was left out.", "Write it in GDScript on an autoload; calls to it stay as written, and `~ " + name + "()` became `do " + name + "()`.");
				} else {
					knots.insert(s.knot);
				}
				cur_knot = s.knot;
				sections.push_back(s);
				continue;
			}
			if (t.begins_with("=") && !cur_knot.is_empty()) {
				String h = t.substr(1).strip_edges();
				const int paren = h.find_char('(');
				const String name = sanitize_name(paren < 0 ? h : h.left(paren).strip_edges());
				if (paren >= 0) {
					o.warn(l.no, "ink.params", "The stitch `" + name + "` takes parameters, which a node cannot.", "Pass them in the context, or `set` them before the jump.");
				}
				Section s;
				s.line = l.no;
				s.knot = cur_knot;
				s.stitch = name;
				s.node = cur_knot + "_" + name;
				s.skip = sections[sections.size() - 1].skip && sections[sections.size() - 1].knot == cur_knot;
				stitches[cur_knot].push_back(name);
				sections.push_back(s);
				continue;
			}
			sections.write[sections.size() - 1].lines.push_back(l);
		}
	}

	// VAR and CONST lines out of the sections into the start node's list, and the other top-level declarations reported.
	void prepass() {
		for (int si = 0; si < sections.size(); si++) {
			Section &s = sections.write[si];
			Vector<ILine> keep;
			for (const ILine &l : s.lines) {
				const String &t = l.text;
				if (t.begins_with("VAR ") || t.begins_with("CONST ")) {
					const String body = t.substr(t.find_char(' ') + 1);
					const int eq = body.find_char('=');
					if (eq > 0) {
						VarInit v;
						v.name = body.left(eq).strip_edges();
						v.value = body.substr(eq + 1).strip_edges();
						v.line = l.no;
						inits.push_back(v);
					}
					continue;
				}
				if (t.begins_with("INCLUDE ")) {
					o.warn(l.no, "ink.include", "`" + t + "` was not followed.", "Convert the included file too. Diverts into it become `file:node` only if you write them so.");
					continue;
				}
				if (t.begins_with("EXTERNAL ")) {
					o.info(l.no, "ink.external", "`" + t + "` declares a function the game provides.", "Calls to it stay as written: put the function on an autoload or in the conversation's context.");
					continue;
				}
				if (t.begins_with("LIST ")) {
					o.warn(l.no, "ink.list", "`" + t + "` was left out: Ink lists have no equivalent.", "Use numbers, strings or an Array in the game's variables.");
					continue;
				}
				keep.push_back(l);
			}
			s.lines = keep;
		}
		// Labelled gathers at the top of a section become nodes: `knot_label`.
		for (const Section &s : sections) {
			for (const ILine &l : s.lines) {
				String t = l.text;
				if (!t.begins_with("-") || t.begins_with("->")) {
					continue;
				}
				int k = 0;
				while (k < t.length() && (t[k] == '-' || t[k] == ' ')) {
					k++;
				}
				const int markers = t.left(k).replace(" ", "").length();
				if (markers == 1 && k < t.length() && t[k] == '(') {
					const int close = t.find_char(')', k);
					if (close > k) {
						const String label = sanitize_name(t.substr(k + 1, close - k - 1).strip_edges());
						labels[s.node + "/" + label] = s.node + "_" + label;
						labels[s.knot + "/" + label] = s.node + "_" + label;
					}
				}
			}
		}
	}

	// ----- Names

	String resolve(const String &p_target, const Section &p_section, int p_line) {
		String t = p_target.strip_edges();
		const int paren = t.find_char('(');
		if (paren >= 0) {
			o.warn(p_line, "ink.divert_params", "The divert `-> " + t + "` passes parameters, which `->` cannot.", "`set` the values before the jump, and read them in the target.");
			t = t.left(paren).strip_edges();
		}
		if (t == "END" || t == "DONE") {
			return "END";
		}
		if (t.contains_char('.')) {
			const String a = sanitize_name(t.get_slice(".", 0));
			const String b = sanitize_name(t.get_slice(".", 1));
			if (labels.has(a + "/" + b)) {
				return labels[a + "/" + b];
			}
			return a + "_" + b;
		}
		const String n = sanitize_name(t);
		if (labels.has(p_section.node + "/" + n)) {
			return labels[p_section.node + "/" + n];
		}
		if (labels.has(p_section.knot + "/" + n)) {
			return labels[p_section.knot + "/" + n];
		}
		if (!p_section.knot.is_empty() && stitches.has(p_section.knot) && stitches[p_section.knot].has(n) && !knots.has(n)) {
			return p_section.knot + "_" + n;
		}
		return n;
	}

	// ----- Expressions

	String expr(const String &p_in, int p_line) {
		Vector<Tok> toks = tokenize(p_in);
		for (int i = 0; i < toks.size(); i++) {
			Tok &k = toks.write[i];
			if (k.kind != Tok::IDENT) {
				continue;
			}
			const bool call = i + 1 < toks.size() && toks[i + 1].kind == Tok::OP && toks[i + 1].text == "(";
			const bool after_dot = i > 0 && toks[i - 1].kind == Tok::OP && toks[i - 1].text == ".";
			const String t = k.text;
			if (t == "and" || t == "or" || t == "not" || t == "true" || t == "false" || t == "null" || t == "in") {
				continue;
			}
			if (t == "mod") {
				k.text = "%";
				continue;
			}
			if (call) {
				if (t == "RANDOM") {
					k.text = "randi_range";
				} else if (t == "INT") {
					k.text = "int";
				} else if (t == "FLOOR") {
					k.text = "floor";
				} else if (t == "FLOAT") {
					k.text = "float";
				} else if (t == "POW") {
					k.text = "pow";
				} else if (t == "CHOICE_COUNT" || t == "TURNS" || t == "TURNS_SINCE" || t == "SEED_RANDOM" || t.begins_with("LIST_")) {
					note_once(p_line, "fn:" + t, "warning", "ink.builtin", "The Ink function `" + t + "()` has no equivalent and is kept as written.", "Track it yourself with a variable, or provide `" + t + "` on an autoload.");
				} else {
					note_once(p_line, "fn:" + t, "warning", "ink.function_call", "The function `" + t + "()` is kept as written.", "Provide it on an autoload or an object in the conversation's context.");
				}
				continue;
			}
			if (after_dot) {
				continue;
			}
			// `knot.stitch` as a number is its visit count.
			if (knots.has(sanitize_name(t)) && i + 2 < toks.size() && toks[i + 1].kind == Tok::OP && toks[i + 1].text == "." && toks[i + 2].kind == Tok::IDENT) {
				k.text = "seen(\"" + sanitize_name(t) + "_" + sanitize_name(toks[i + 2].text) + "\")";
				toks.write[i + 1].text = String();
				toks.write[i + 2].text = String();
				i += 2;
				continue;
			}
			if (knots.has(sanitize_name(t))) {
				k.text = "seen(\"" + sanitize_name(t) + "\")";
				continue;
			}
			if (sec && !sec->knot.is_empty() && stitches.has(sec->knot) && stitches[sec->knot].has(sanitize_name(t))) {
				k.text = "seen(\"" + sec->knot + "_" + sanitize_name(t) + "\")";
				continue;
			}
			if (!scope.is_empty()) {
				k.text = scope + "." + t;
			}
		}
		return join_tokens(toks).strip_edges();
	}

	// The text of a line: `{x}` is a value; `{a|b}` and `{c: a | b}` are not, and say so.
	static int top_level(const String &p_s, char32_t p_c) {
		int depth = 0;
		bool in_quote = false;
		for (int i = 0; i < p_s.length(); i++) {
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
			} else if (c == '(' || c == '{' || c == '[') {
				depth++;
			} else if (c == ')' || c == '}' || c == ']') {
				depth--;
			} else if (c == p_c && depth == 0) {
				return i;
			}
		}
		return -1;
	}

	String convert_text(const String &p_text, int p_line) {
		String t;
		for (int i = 0; i < p_text.length(); i++) {
			if (p_text[i] == '\\' && i + 1 < p_text.length() && p_text[i + 1] != '{' && p_text[i + 1] != '}' && p_text[i + 1] != '\\') {
				t += String::chr(p_text[++i]);
			} else {
				t += String::chr(p_text[i]);
			}
		}
		Vector<DialogueTalk::Interpolation> found;
		DialogueTalk::find_interpolations(t, found);
		for (int i = found.size() - 1; i >= 0; i--) {
			const DialogueTalk::Interpolation &ip = found[i];
			String inner = ip.expr;
			String replacement;
			const int colon = top_level(inner, ':');
			const int bar = top_level(inner, '|');
			if (colon > 0) {
				String then_part = inner.substr(colon + 1);
				const int b2 = top_level(then_part, '|');
				if (b2 >= 0) {
					then_part = then_part.left(b2);
				}
				replacement = then_part.strip_edges();
				o.warn(p_line, "ink.inline_condition", "The condition inside the line `{" + inner.left(40) + "}` has no equivalent in the middle of a line: it is read as its first text.", "Split the line in two, each with its own `[if ...]`.");
			} else if (bar >= 0 || inner.begins_with("&") || inner.begins_with("~") || inner.begins_with("!")) {
				String first = inner.trim_prefix("&").trim_prefix("~").trim_prefix("!");
				const int b2 = top_level(first, '|');
				replacement = (b2 >= 0 ? first.left(b2) : first).strip_edges();
				o.warn(p_line, "ink.sequence", "The sequence `{" + inner.left(40) + "}` has no equivalent: it is read as its first text.", "Write the variants as several lines in a `pool`, or count visits with `seen(\"node\")`.");
			} else {
				replacement = "{" + expr(inner, p_line) + "}";
			}
			t = t.substr(0, ip.start) + replacement + t.substr(ip.end);
		}
		return t.strip_edges();
	}

	// ----- Statements

	void emit_divert(const String &p_divert, const Out::At &p_at, int p_line) {
		// `a`, `a ->` (a tunnel: come back), `a -> b`
		Vector<String> parts = p_divert.split("->");
		for (int i = 0; i < parts.size(); i++) {
			const String part = parts[i].strip_edges();
			if (part.is_empty()) {
				continue;
			}
			const bool last = i == parts.size() - 1;
			o.cur_line = p_line;
			if (last) {
				o.jump(p_at, resolve(part, *sec, p_line));
			} else {
				o.call(p_at, resolve(part, *sec, p_line));
			}
		}
	}

	// Splits ` -> target` off the end of a line of text (not the `->` inside brackets or braces).
	static int divert_at(const String &p_s) {
		int depth = 0;
		for (int i = 0; i + 1 < p_s.length(); i++) {
			const char32_t c = p_s[i];
			if (c == '{' || c == '[' || c == '(') {
				depth++;
			} else if (c == '}' || c == ']' || c == ')') {
				depth--;
			} else if (depth == 0 && c == '-' && p_s[i + 1] == '>') {
				return i;
			}
		}
		return -1;
	}

	void take_tags(String &r_text, Dictionary &r_tags) {
		while (true) {
			const int hash = r_text.rfind(" #");
			int at = hash;
			if (at < 0 && r_text.begins_with("#")) {
				at = -1;
				const String tag = r_text.substr(1).strip_edges();
				add_tag(tag, r_tags);
				r_text = String();
				return;
			}
			if (at < 0) {
				return;
			}
			const String tag = r_text.substr(at + 2).strip_edges();
			if (tag.contains("{") || tag.contains("->")) {
				return;
			}
			add_tag(tag, r_tags);
			r_text = r_text.left(at).strip_edges();
		}
	}

	static void add_tag(const String &p_tag, Dictionary &r_tags) {
		const int colon = p_tag.find_char(':');
		if (colon > 0) {
			r_tags[sanitize_name(p_tag.left(colon).strip_edges())] = sanitize_tag_value(p_tag.substr(colon + 1).strip_edges());
		} else if (!p_tag.is_empty()) {
			r_tags[sanitize_name(p_tag)] = String();
		}
	}

	void emit_text(const String &p_text, const Out::At &p_at, const String &p_cond, int p_line) {
		String text = p_text.strip_edges();
		Dictionary tags;
		String divert;
		const int d = divert_at(text);
		if (d >= 0) {
			divert = text.substr(d + 2).strip_edges();
			text = text.left(d).strip_edges();
		}
		take_tags(text, tags);
		o.cur_line = p_line;
		if (!text.is_empty()) {
			String name;
			String mood;
			String rest = text;
			String spk = o.narrator;
			if (speaker_lines && !text.is_empty() && text[0] >= 'A' && text[0] <= 'Z' && speaker_prefix(text, name, mood, rest) && name.length() <= 24 && !rest.is_empty()) {
				spk = sanitize_name(name.to_lower());
				o.speaker(spk, name);
			} else {
				o.speaker(o.narrator, String());
			}
			o.line(p_at, spk, convert_text(rest, p_line), mood, p_cond, tags);
		}
		if (!divert.is_empty()) {
			if (!p_cond.is_empty() && text.is_empty()) {
				const int ifid = o.if_stmt(p_at, p_cond);
				emit_divert(divert, Out::At{ ifid, 0 }, p_line);
			} else {
				emit_divert(divert, p_at, p_line);
			}
		}
	}

	void emit_logic(const String &p_text, const Out::At &p_at, int p_line) {
		String t = p_text.strip_edges();
		o.cur_line = p_line;
		if (t.begins_with("temp ")) {
			t = t.substr(5).strip_edges();
			note_once(p_line, "temp", "info", "ink.temp", "`~ temp` variables are ordinary conversation variables here.", "Nothing, unless a name clashes with one of the game's.");
		}
		if (t.begins_with("return")) {
			return;
		}
		const Vector<Tok> toks = tokenize(t);
		if (toks.size() >= 3 && toks[0].kind == Tok::IDENT) {
			const String op = toks[1].kind == Tok::OP ? toks[1].text : String();
			String name = toks[0].text;
			if (!scope.is_empty()) {
				name = scope + "." + name;
			}
			if (op == "=" || op == "+=" || op == "-=" || op == "*=" || op == "/=") {
				const int at = t.find(op);
				o.set(p_at, name, op, expr(t.substr(at + op.length()), p_line));
				return;
			}
			if ((op == "++" || op == "--")) {
				o.set(p_at, name, op == "++" ? "+=" : "-=", "1");
				return;
			}
		}
		o.do_expr(p_at, expr(t, p_line));
	}

	// ----- The weave

	static int markers(const String &p_text, const char *p_set, int &r_end, char32_t &r_last) {
		int n = 0;
		int k = 0;
		r_last = 0;
		while (k < p_text.length()) {
			const char32_t c = p_text[k];
			bool in_set = false;
			for (const char *m = p_set; *m; m++) {
				if (c == (char32_t)*m) {
					in_set = true;
				}
			}
			if (in_set) {
				n++;
				r_last = c;
				k++;
			} else if (c == ' ' || c == '\t') {
				k++;
			} else {
				break;
			}
		}
		r_end = k;
		return n;
	}

	bool is_choice(const String &p_t, int &r_depth) const {
		int e = 0;
		char32_t last = 0;
		if (!(p_t.begins_with("*") || p_t.begins_with("+"))) {
			return false;
		}
		r_depth = markers(p_t, "*+", e, last);
		return true;
	}

	bool is_gather(const String &p_t, int &r_depth) const {
		if (!p_t.begins_with("-") || p_t.begins_with("->")) {
			return false;
		}
		int e = 0;
		char32_t last = 0;
		r_depth = markers(p_t, "-", e, last);
		// `- ->` is a gather with a divert, but `-->` is not a gather at all
		return true;
	}

	// The lines of a conditional block: `{ cond:` ... `- else:` ... `}`, or `{` then `- cond:` arms and `}`. Returns the index after it.
	int conditional_block(int p_i, int p_end, int p_level, Out::At &r_at) {
		struct Arm {
			String cond;
			bool is_else = false;
			int start = 0;
			int end = 0;
		};
		Vector<Arm> arms;
		// A block that opens and closes on one line: `{ cond: text | other }` is an `if` with a line in each branch.
		{
			const String &t = sec->lines[p_i].text;
			const int close = find_matching(t, 0);
			if (close > 0 && close == t.length() - 1) {
				const String inner = t.substr(1, close - 1).strip_edges();
				const int colon = top_level(inner, ':');
				if (colon > 0) {
					const int line_no = sec->lines[p_i].no;
					const String rest = inner.substr(colon + 1).strip_edges();
					const int bar = top_level(rest, '|');
					o.cur_line = line_no;
					const int id = o.if_stmt(r_at, expr(inner.left(colon), line_no));
					emit_text(bar >= 0 ? rest.left(bar) : rest, Out::At{ id, 0 }, String(), line_no);
					if (bar >= 0) {
						emit_text(rest.substr(bar + 1), Out::At{ id, 1 }, String(), line_no);
					}
					return p_i + 1;
				}
			}
		}
		// Where the block ends: the line where the braces are balanced.
		int depth = 0;
		int last = p_i;
		Vector<int> depth_before;
		for (int j = p_i; j < p_end; j++) {
			const String &t = sec->lines[j].text;
			depth_before.push_back(depth);
			for (int k = 0; k < t.length(); k++) {
				if (t[k] == '{') {
					depth++;
				} else if (t[k] == '}') {
					depth--;
				}
			}
			last = j;
			if (depth <= 0) {
				break;
			}
		}
		if (depth > 0) {
			o.warn(sec->lines[p_i].no, "ink.unclosed", "A `{` block is never closed with `}`.", "Check the Ink source.");
			emit_text(sec->lines[p_i].text, r_at, String(), sec->lines[p_i].no);
			return p_i + 1;
		}
		// The text after `{` on the first line, and before `}` on the last.
		String first = sec->lines[p_i].text.substr(1).strip_edges();
		String &last_text = sec->lines.write[last].text;
		if (last_text.ends_with("}")) {
			last_text = last_text.left(last_text.length() - 1).strip_edges();
		}
		const String first_after = sec->lines[p_i].text;
		(void)first_after;
		const int base = p_i;
		sec->lines.write[p_i].text = first;
		if (last == p_i) {
			sec->lines.write[p_i].text = first.trim_suffix("}").strip_edges();
		}
		int j = p_i;
		// Form A: `{ cond:` starts the first arm. Form B: the first line is empty and the arms start with `- `.
		Arm cur;
		bool open_arm = false;
		auto close_arm = [&](int p_at_line) {
			if (open_arm) {
				cur.end = p_at_line;
				arms.push_back(cur);
			}
			open_arm = false;
		};
		const String &head = sec->lines[p_i].text;
		if (!head.is_empty() && !head.begins_with("-")) {
			const int colon = top_level(head, ':');
			if (colon < 0) {
				// `{x}` on its own: a value in text.
				sec->lines.write[p_i].text = "{" + head + "}";
				if (last != p_i) {
					sec->lines.write[last].text += "}";
				}
				emit_text(sec->lines[p_i].text, r_at, String(), sec->lines[p_i].no);
				return p_i + 1;
			}
			cur.cond = head.left(colon).strip_edges();
			sec->lines.write[p_i].text = head.substr(colon + 1).strip_edges();
			cur.start = sec->lines[p_i].text.is_empty() ? p_i + 1 : p_i;
			open_arm = true;
			j = p_i + 1;
		} else if (head.is_empty()) {
			sec->lines.write[p_i].text = String();
			j = p_i + 1;
		} else {
			j = p_i;
		}
		for (; j <= last; j++) {
			const int rel = j - base;
			const String &t = sec->lines[j].text;
			if (rel < depth_before.size() && depth_before[rel] == 1 && t.begins_with("-") && !t.begins_with("->")) {
				close_arm(j);
				String body = t.substr(1).strip_edges();
				const int colon = top_level(body, ':');
				cur = Arm();
				if (colon >= 0) {
					const String c = body.left(colon).strip_edges();
					cur.is_else = c == "else";
					cur.cond = cur.is_else ? String() : c;
					sec->lines.write[j].text = body.substr(colon + 1).strip_edges();
					cur.start = sec->lines[j].text.is_empty() ? j + 1 : j;
				} else {
					cur.is_else = false;
					cur.cond = body;
					sec->lines.write[j].text = String();
					cur.start = j + 1;
				}
				open_arm = true;
			}
		}
		close_arm(last + 1);
		// Build the chain.
		int prev = 0;
		const Out::At start_at = r_at;
		for (int a = 0; a < arms.size(); a++) {
			const Arm &arm = arms[a];
			Out::At arm_at;
			if (a == 0) {
				o.cur_line = sec->lines[p_i].no;
				prev = o.if_stmt(start_at, expr(arm.cond, sec->lines[p_i].no));
				arm_at = Out::At{ prev, 0 };
			} else if (arm.is_else) {
				arm_at = Out::At{ prev, 1 };
			} else {
				o.cur_line = sec->lines[arm.start > 0 ? arm.start - 1 : p_i].no;
				prev = o.if_stmt(Out::At{ prev, 1 }, expr(arm.cond, o.cur_line), true);
				arm_at = Out::At{ prev, 0 };
			}
			int i2 = arm.start;
			// An empty text line can stand where the arm starts: skip it.
			while (i2 < arm.end && sec->lines[i2].text.is_empty()) {
				i2++;
			}
			weave(i2, arm.end, p_level, arm_at);
		}
		return last + 1;
	}

	void choice(int &r_i, int p_end, int p_depth, Out::At &r_at) {
		const ILine l = sec->lines[r_i];
		o.cur_line = l.no;
		int e = 0;
		char32_t last_marker = 0;
		markers(l.text, "*+", e, last_marker);
		String rest = l.text.substr(e).strip_edges();
		const bool once = last_marker == '*';
		// A label: `(name)`.
		if (rest.begins_with("(")) {
			const int close = rest.find_char(')');
			if (close > 0) {
				note_once(l.no, "label:" + rest.left(close), "info", "ink.choice_label", "The choice label `" + rest.left(close + 1) + "` was dropped: a choice has no name here.", "If the story diverts to it or reads its visit count, give the choice a node of its own.");
				rest = rest.substr(close + 1).strip_edges();
			}
		}
		// Conditions: `{a} {b}` in front.
		Vector<String> conds;
		while (rest.begins_with("{")) {
			const int close = find_matching(rest, 0);
			if (close < 0) {
				break;
			}
			conds.push_back(expr(rest.substr(1, close - 1), l.no));
			rest = rest.substr(close + 1).strip_edges();
		}
		String cond;
		if (conds.size() == 1) {
			cond = conds[0];
		} else if (conds.size() > 1) {
			Vector<String> wrapped;
			for (const String &c : conds) {
				wrapped.push_back("(" + c + ")");
			}
			cond = String(" and ").join(wrapped);
		}
		String divert;
		const int d = divert_at(rest);
		if (d >= 0) {
			divert = rest.substr(d + 2).strip_edges();
			rest = rest.left(d).strip_edges();
		}
		Dictionary tags;
		take_tags(rest, tags);
		String shown;
		String said;
		const int open = rest.find_char('[');
		if (open >= 0) {
			const int close = find_matching(rest, open);
			if (close > open) {
				const String before = rest.left(open);
				shown = before + rest.substr(open + 1, close - open - 1);
				said = before + rest.substr(close + 1);
			} else {
				shown = rest;
				said = rest;
			}
		} else {
			shown = rest;
			said = rest;
		}
		shown = shown.strip_edges();
		said = said.strip_edges();
		const bool fallback = shown.is_empty() && !divert.is_empty() && rest.is_empty();
		const int ch = o.choice(r_at, convert_text(shown, l.no), cond, once && !fallback, fallback, String(), false, tags);
		const Out::At body{ ch, 0 };
		if (!said.is_empty() && !fallback) {
			o.speaker(player, "You");
			o.cur_line = l.no;
			o.line(body, player, convert_text(said, l.no));
		}
		if (!divert.is_empty()) {
			emit_divert(divert, body, l.no);
		}
		r_i++;
		Out::At body_at = body;
		weave(r_i, p_end, p_depth + 1, body_at);
	}

	// One gather: `- (label) text`. At the top of a section, a label splits the node there.
	void gather(int &r_i, Out::At &r_at, int p_level) {
		const ILine l = sec->lines[r_i];
		int e = 0;
		char32_t last_marker = 0;
		markers(l.text, "-", e, last_marker);
		String rest = l.text.substr(e).strip_edges();
		o.cur_line = l.no;
		if (rest.begins_with("(")) {
			const int close = rest.find_char(')');
			if (close > 0) {
				const String label = sanitize_name(rest.substr(1, close - 1).strip_edges());
				rest = rest.substr(close + 1).strip_edges();
				const bool top = p_level == 1 && r_at.parent > 0 && r_at.block == 0 && r_at.parent == section_node;
				if (top && labels.has(sec->node + "/" + label)) {
					const String name = labels[sec->node + "/" + label];
					if (!o.ends_in_jump(r_at)) {
						o.jump(r_at, name);
					}
					section_node = o.node(name);
					r_at = Out::At{ section_node, 0 };
					split_count++;
				} else {
					note_once(l.no, "glabel:" + label, "warning", "ink.gather_label", "The gather label `(" + label + ")` is inside a choice, so it did not become a node.", "A divert to it will not work: move the lines after it into a knot or stitch of their own.");
				}
			}
		}
		if (!rest.is_empty()) {
			emit_text(rest, r_at, String(), l.no);
		}
		r_i++;
	}

	int section_node = 0;

	// The lines [r_i, p_end) at p_level: text, logic, choices and what is under them, gathers, conditional blocks and diverts.
	void weave(int &r_i, int p_end, int p_level, Out::At &r_at) {
		while (r_i < p_end) {
			const ILine l = sec->lines[r_i];
			String t = l.text;
			if (t.is_empty()) {
				r_i++;
				continue;
			}
			int depth = 0;
			if (is_choice(t, depth)) {
				if (depth < p_level) {
					return;
				}
				if (depth > p_level) {
					Out::At inner = r_at;
					weave(r_i, p_end, depth, inner);
					continue;
				}
				choice(r_i, p_end, depth, r_at);
				continue;
			}
			if (is_gather(t, depth)) {
				if (depth < p_level) {
					return;
				}
				gather(r_i, r_at, p_level);
				continue;
			}
			if (t.begins_with("{")) {
				r_i = conditional_block(r_i, p_end, p_level, r_at);
				continue;
			}
			if (t.begins_with("~")) {
				emit_logic(t.substr(1), r_at, l.no);
				r_i++;
				continue;
			}
			if (t.begins_with("<-")) {
				o.cur_line = l.no;
				o.comment(r_at, t);
				o.warn(l.no, "ink.thread", "The thread `" + t + "` has no equivalent and was kept as a comment.", "Fold the thread's lines into this node, or `call` its node.");
				r_i++;
				continue;
			}
			if (t.begins_with("TODO")) {
				o.cur_line = l.no;
				o.comment(r_at, t);
				r_i++;
				continue;
			}
			if (t == "->->") {
				note_once(l.no, "return", "info", "ink.tunnel_return", "`->->` (return from a tunnel) is the end of the node here: a node that was run with `call` returns when it ends.", "Check that nothing follows it in the node.");
				r_i++;
				continue;
			}
			// Glue: `text <>` and `<> more` are one line.
			while (t.ends_with("<>") && r_i + 1 < p_end && !sec->lines[r_i + 1].text.is_empty()) {
				const String next = sec->lines[r_i + 1].text;
				int dd = 0;
				if (is_choice(next, dd) || is_gather(next, dd) || next.begins_with("~") || next.begins_with("{")) {
					break;
				}
				t = t.left(t.length() - 2) + next.trim_prefix("<>");
				r_i++;
			}
			t = t.trim_prefix("<>").trim_suffix("<>");
			emit_text(t, r_at, String(), l.no);
			r_i++;
		}
	}

	void run() {
		// Everything that names a knot is known: now the nodes.
		for (int si = 0; si < sections.size(); si++) {
			Section &s = sections.write[si];
			if (s.skip) {
				continue;
			}
			sec = &s;
			const bool is_start = si == 0;
			if (is_start && s.lines.is_empty() && inits.is_empty()) {
				continue;
			}
			o.cur_line = s.line;
			section_node = o.node(s.node);
			Out::At at{ section_node, 0 };
			if (is_start) {
				for (const VarInit &v : inits) {
					o.cur_line = v.line;
					String name = v.name;
					if (!scope.is_empty()) {
						name = scope + "." + name;
					}
					o.set(at, name, "=", expr(v.value, v.line));
				}
				if (!inits.is_empty()) {
					o.info(inits[0].line, "ink.var", "`VAR` and `CONST` lines became `set` lines at the top of node `start`.", "Start the story at `start`, or `set` them in the game: a conversation started at another node does not run them.");
				}
			}
			int i = 0;
			weave(i, s.lines.size(), 1, at);
			// A knot with only stitches begins with its first one.
			if (!is_start && s.stitch.is_empty() && o.count_in(Out::At{ section_node, 0 }) == 0 && stitches.has(s.knot) && !stitches[s.knot].is_empty()) {
				o.jump(Out::At{ section_node, 0 }, s.knot + "_" + stitches[s.knot][0]);
			}
		}
	}
};

} // namespace

Error import_ink(const String &p_source, Out &p_out) {
	Ink ink(p_out);
	ink.scope = p_out.get_string("variable_scope", String());
	ink.player = sanitize_name(p_out.get_string("player", "player"));
	ink.speaker_lines = p_out.get_bool("speaker_lines", true);
	ink.read(p_source);
	ink.prepass();
	ink.run();
	if (p_out.res->get_node_names().is_empty()) {
		p_out.warn(0, "ink.empty", "The story has no content.", "Check that it is Ink source (.ink), not a compiled .json.");
	}
	return OK;
}

} // namespace DialogueImportImpl
