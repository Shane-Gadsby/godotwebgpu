/**************************************************************************/
/*  lang_format_js.cpp                                                    */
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

#include "lang_format_internal.h"

#include "core/templates/hash_set.h"

// The text of a <script>, laid out the way the IntelliJ platform's JavaScript and JSON formatters do it (the ones Rider and WebStorm
// share), on the shapes a page's script uses: statements, functions and arrows, classes, objects and arrays, calls and member chains,
// control flow, templates and comments. webgpu_tests/html_rider_format holds it to Rider's own output.
//
// It is not the platform's engine but a reading of the code into the same decisions, in two steps. A scanner and a parser that
// accepts what a page writes (not the whole language: anything it does not know makes the whole script fail, and the caller keeps
// the text as it was) mark every token with how it is spaced from the one before it (`sp`), whether a line break is forced
// (`lf_min`), kept when the source has one (`keep`), and which line's indentation it is counted from (`ref`, `add`: the token whose
// line it hangs from and how many levels in). Then a printer walks the tokens, writes the breaks, blank lines, comments and
// spaces as operations (JsOp), and decides the one thing that depends on columns: an object literal that does not fit the margin
// (or that has a line break inside it in the source) is written one property to a line, as Rider's "chop down if long".
// Rider's rules that are matched here: statements start lines, braces stay at the end of a line, objects chop, arrays and calls do
// not wrap, line breaks that are there stay (one blank line kept up to two, one added around functions and methods), a wrapped
// argument list indents what its first argument holds, comments keep their place on the line. JSON puts every member and element
// on a line of its own.

namespace HtmlUI {
namespace LangFormatInternal {

namespace {

enum JKind : uint8_t {
	JK_IDENT,
	JK_NUM,
	JK_STR,
	JK_REGEX,
	JK_PUNCT,
	JK_TPL, // A piece of a template literal: from the back tick or the `}` to the next `${` or the closing back tick.
	JK_LINE, // A comment.
	JK_BLOCK,
};

struct JTok {
	JKind kind = JK_PUNCT;
	int b = 0;
	int e = 0;
	int nl = 0; // Line breaks in the white space before it.
	int ws_b = 0; // Where that white space starts.
	String s; // The text of an identifier or an operator.
	bool tpl_open = false; // JK_TPL: ends in `${`.
	bool multiline = false;

	// How it is laid out.
	int lf_min = 0; // 1: a line break is always before it.
	int blank_min = 0; // Blank lines at least, when a break is before it.
	int blank_pre_fn = 0; // The same, but only where no comment comes before it (a function's own).
	bool first_prop = false;
	int align = -1; // The token whose column a line break before this one lines it up with.
	bool keep = true; // A line break that is in the source stays.
	int sp = 1; // Spaces before it when there is no break.
	int ref = -1; // The line whose indentation it is counted from: the line of this token (-1: the script's own).
	int add = 1; // Levels more than that.
	int vshift = 0;
	bool ann = false; // Its layout was set by whoever starts it.
	int grp = -1; // The object literal it belongs to (role 1 first token of a property, 2 closing brace, 3 opening brace).
	int role = 0;
	bool is_closer = false;
	int before_sig = 0; // A comment: the token it comes before.
	bool compound = false; // `else`, `catch`, `finally` or the `while` of a do: a part of the statement before it.
};

struct JGroup {
	int opener = -1;
	int closer = -1;
	bool empty = true;
	bool has_break = false; // Something inside is on a line of its own, so the braces are too.
};

class JsLayout {
public:
	const String &src;
	const LangFormatOptions &opt;
	int begin;
	int end;
	bool json;

	Vector<JTok> T;
	Vector<JTok> C;
	Vector<JGroup> groups;

	int pos = 0;
	int cref = -1;
	bool failed = false;
	int depth = 0; // How deep the reader is: a script nested past what a page writes is not read.
	int last_item_kind = 0; // What the last statement of the script (or block) was: 0 other, 1 function or class, 2 import.
	bool no_in = false;
	int tpl_depth = 0;

	JsLayout(const String &p_src, const LangFormatOptions &p_opt, int p_begin, int p_end, bool p_json) :
			src(p_src), opt(p_opt), begin(p_begin), end(p_end), json(p_json) {}

	// ---- Scanner ----

	static bool _is_ident_start(char32_t c) {
		return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_' || c == '$' || c == '#' || c >= 128;
	}
	static bool _is_ident_char(char32_t c) {
		return _is_ident_start(c) || (c >= '0' && c <= '9');
	}
	static bool _is_digit(char32_t c) { return c >= '0' && c <= '9'; }

	bool _regex_allowed() const {
		if (T.is_empty()) {
			return true;
		}
		const JTok &t = T[T.size() - 1];
		if (t.kind == JK_PUNCT) {
			return t.s != ")" && t.s != "]" && t.s != "}" && t.s != "++" && t.s != "--";
		}
		if (t.kind == JK_TPL) {
			return t.tpl_open;
		}
		if (t.kind == JK_IDENT) {
			static const char *const kw[] = { "return", "typeof", "instanceof", "in", "of", "new", "delete", "void", "throw", "case", "do", "else", "yield", "await", nullptr };
			for (int i = 0; kw[i]; i++) {
				if (t.s == kw[i]) {
					return true;
				}
			}
		}
		return false;
	}

	// Scans template text from p_i (the back tick, or the `}` that closes an expression) to the next `${` or closing back tick.
	bool _scan_template(int &p_i, JTok &r_t) {
		int i = p_i + 1;
		r_t.kind = JK_TPL;
		r_t.b = p_i;
		while (i < end) {
			const char32_t c = src[i];
			if (c == '\\') {
				i += 2;
				continue;
			}
			if (c == '`') {
				r_t.e = i + 1;
				r_t.tpl_open = false;
				p_i = r_t.e;
				r_t.multiline = src.substr(r_t.b, r_t.e - r_t.b).contains_char('\n');
				return true;
			}
			if (c == '$' && i + 1 < end && src[i + 1] == '{') {
				r_t.e = i + 2;
				r_t.tpl_open = true;
				p_i = r_t.e;
				r_t.multiline = src.substr(r_t.b, r_t.e - r_t.b).contains_char('\n');
				return true;
			}
			i++;
		}
		return false;
	}

	bool tokenize() {
		static const char *const puncts[] = {
			">>>=", "...", "===", "!==", "**=", "<<=", ">>=", ">>>", "&&=", "||=", "\?\?=",
			"=>", "==", "!=", "<=", ">=", "&&", "||", "??", "?.", "++", "--", "+=", "-=", "*=", "/=", "%=", "&=", "|=", "^=", "<<", ">>", "**",
			nullptr
		};
		int i = begin;
		Vector<int> tpl_stack;
		int brace_depth = 0;
		int prev_end = begin;
		while (true) {
			const int ws_b = prev_end;
			int nl = 0;
			while (i < end && (is_ws(src[i]) || src[i] == 0xA0 || src[i] == 0xFEFF)) {
				if (src[i] == '\n') {
					nl++;
				} else if (src[i] == '\r' && !(i + 1 < end && src[i + 1] == '\n')) {
					nl++;
				}
				i++;
			}
			if (i >= end) {
				break;
			}
			JTok t;
			t.nl = nl;
			t.ws_b = ws_b;
			const char32_t c = src[i];
			if (c == '/' && i + 1 < end && src[i + 1] == '/') {
				int j = i;
				while (j < end && src[j] != '\n' && src[j] != '\r') {
					j++;
				}
				int e = j;
				while (e > i && (src[e - 1] == ' ' || src[e - 1] == '\t')) {
					e--;
				}
				t.kind = JK_LINE;
				t.b = i;
				t.e = e;
				t.before_sig = T.size();
				C.push_back(t);
				i = j;
				prev_end = j;
				continue;
			}
			if (c == '/' && i + 1 < end && src[i + 1] == '*') {
				const int close = src.find("*/", i + 2);
				if (close < 0 || close + 2 > end) {
					return false;
				}
				t.kind = JK_BLOCK;
				t.b = i;
				t.e = close + 2;
				t.multiline = src.substr(t.b, t.e - t.b).contains_char('\n');
				t.before_sig = T.size();
				C.push_back(t);
				i = t.e;
				prev_end = i;
				continue;
			}
			if (c == '}' && !tpl_stack.is_empty() && tpl_stack[tpl_stack.size() - 1] == brace_depth) {
				tpl_stack.resize(tpl_stack.size() - 1);
				int j = i;
				if (!_scan_template(j, t)) {
					return false;
				}
				if (t.tpl_open) {
					tpl_stack.push_back(brace_depth);
				}
				i = j;
			} else if (c == '`') {
				int j = i;
				if (!_scan_template(j, t)) {
					return false;
				}
				if (t.tpl_open) {
					tpl_stack.push_back(brace_depth);
				}
				i = j;
			} else if (_is_ident_start(c)) {
				int j = i + 1;
				while (j < end && _is_ident_char(src[j])) {
					j++;
				}
				t.kind = JK_IDENT;
				t.b = i;
				t.e = j;
				t.s = src.substr(i, j - i);
				i = j;
			} else if (_is_digit(c) || (c == '.' && i + 1 < end && _is_digit(src[i + 1]))) {
				int j = i + 1;
				const bool hex = c == '0' && j < end && (src[j] == 'x' || src[j] == 'X');
				while (j < end) {
					const char32_t d = src[j];
					if (_is_ident_char(d) || d == '.') {
						j++;
					} else if ((d == '+' || d == '-') && !hex && (src[j - 1] == 'e' || src[j - 1] == 'E')) {
						j++;
					} else {
						break;
					}
				}
				t.kind = JK_NUM;
				t.b = i;
				t.e = j;
				t.s = src.substr(i, j - i);
				i = j;
			} else if (c == '"' || c == '\'') {
				int j = i + 1;
				bool closed = false;
				while (j < end) {
					if (src[j] == '\\') {
						if (j + 1 < end && (src[j + 1] == '\n' || src[j + 1] == '\r')) {
							t.multiline = true;
						}
						j += 2;
						continue;
					}
					if (src[j] == c) {
						closed = true;
						j++;
						break;
					}
					if (src[j] == '\n' || src[j] == '\r') {
						break;
					}
					j++;
				}
				if (!closed) {
					return false;
				}
				t.kind = JK_STR;
				t.b = i;
				t.e = j;
				t.s = src.substr(i, j - i);
				i = j;
			} else if (c == '/' && _regex_allowed()) {
				int j = i + 1;
				bool in_class = false;
				bool closed = false;
				while (j < end) {
					const char32_t d = src[j];
					if (d == '\n' || d == '\r') {
						break;
					}
					if (d == '\\') {
						j += 2;
						continue;
					}
					if (d == '[') {
						in_class = true;
					} else if (d == ']') {
						in_class = false;
					} else if (d == '/' && !in_class) {
						closed = true;
						j++;
						break;
					}
					j++;
				}
				if (!closed) {
					return false;
				}
				while (j < end && _is_ident_char(src[j])) {
					j++;
				}
				t.kind = JK_REGEX;
				t.b = i;
				t.e = j;
				t.s = src.substr(i, j - i);
				i = j;
			} else {
				String found;
				for (int k = 0; puncts[k]; k++) {
					const int len = String(puncts[k]).length();
					if (src.substr(i, len) == puncts[k]) {
						found = puncts[k];
						break;
					}
				}
				if (found == "?.") {
					if (i + 2 < end && _is_digit(src[i + 2])) {
						found = "?";
					}
				}
				if (found.is_empty()) {
					if (String("{}()[];,<>+-*/%&|^!~?:=.").contains_char(c)) {
						found = String::chr(c);
					} else {
						return false;
					}
				}
				if (found == "{") {
					brace_depth++;
				} else if (found == "}") {
					brace_depth--;
				}
				t.kind = JK_PUNCT;
				t.b = i;
				t.e = i + found.length();
				t.s = found;
				i = t.e;
			}
			prev_end = i;
			T.push_back(t);
		}
		return tpl_stack.is_empty();
	}

	// ---- Parser: marks every token ----

	bool _at_end() const { return pos >= T.size(); }
	bool P(int i, const char *p_s) const { return i >= 0 && i < T.size() && T[i].kind == JK_PUNCT && T[i].s == p_s; }
	bool I(int i) const { return i >= 0 && i < T.size() && T[i].kind == JK_IDENT; }
	bool K(int i, const char *p_s) const { return i >= 0 && i < T.size() && T[i].kind == JK_IDENT && T[i].s == p_s; }
	bool _fail() {
		failed = true;
		return false;
	}

	int take(int p_sp) {
		if (pos >= T.size()) {
			_fail();
			return T.size() - 1;
		}
		const int i = pos++;
		JTok &t = T.write[i];
		t.sp = p_sp;
		if (!t.ann) {
			t.ref = cref;
			t.add = 1;
			t.keep = true;
		}
		if (tpl_depth > 0) {
			t.keep = false;
		}
		return i;
	}

	void _start(int p_ref, int p_add, int p_lf) {
		if (pos >= T.size()) {
			return;
		}
		JTok &t = T.write[pos];
		t.lf_min = p_lf;
		t.ref = p_ref;
		t.add = p_add;
		t.keep = true;
		t.ann = true;
	}

	bool _is_binop(int i) const {
		if (i >= T.size()) {
			return false;
		}
		const JTok &t = T[i];
		if (t.kind == JK_IDENT) {
			return (t.s == "instanceof") || (t.s == "in" && !no_in);
		}
		if (t.kind != JK_PUNCT) {
			return false;
		}
		static const char *const ops[] = { "+", "-", "*", "/", "%", "**", "==", "!=", "===", "!==", "<", ">", "<=", ">=", "<<", ">>", ">>>", "&", "|", "^", "&&", "||", "??", "=", "+=", "-=", "*=", "/=", "%=", "**=", "<<=", ">>=", ">>>=", "&=", "|=", "^=", "&&=", "||=", "\?\?=",
			nullptr };
		for (int k = 0; ops[k]; k++) {
			if (t.s == ops[k]) {
				return true;
			}
		}
		return false;
	}

	int _match_close(int i) const {
		int nesting = 0;
		for (int j = i; j < T.size(); j++) {
			if (P(j, "(") || P(j, "[") || P(j, "{")) {
				nesting++;
			} else if (P(j, ")") || P(j, "]") || P(j, "}")) {
				nesting--;
				if (nesting == 0) {
					return j;
				}
			}
		}
		return -1;
	}

	bool _is_reserved(const String &s) const {
		static const char *const kw[] = { "if", "else", "for", "while", "do", "switch", "case", "default", "try", "catch", "finally", "function", "class", "var", "let", "const", "return", "throw", "break", "continue", "new", "delete", "typeof", "void", "in", "instanceof", "this", "super", "null", "true", "false", "import", "export", "debugger", "with", "yield", "await", nullptr };
		for (int i = 0; kw[i]; i++) {
			if (s == kw[i]) {
				return true;
			}
		}
		return false;
	}

	bool _is_arrow_start() const {
		int i = pos;
		if (i >= T.size()) {
			return false;
		}
		if (K(i, "async") && i + 1 < T.size() && T[i + 1].nl == 0 && (T[i + 1].kind == JK_IDENT || P(i + 1, "("))) {
			if (T[i + 1].kind == JK_IDENT && P(i + 2, "=>")) {
				return true;
			}
			if (P(i + 1, "(")) {
				const int c = _match_close(i + 1);
				return c >= 0 && P(c + 1, "=>");
			}
			return false;
		}
		if (T[i].kind == JK_IDENT && !_is_reserved(T[i].s)) {
			return P(i + 1, "=>");
		}
		if (P(i, "(")) {
			const int c = _match_close(i);
			return c >= 0 && P(c + 1, "=>");
		}
		return false;
	}

	void parse_all() {
		_parse_items(-1, false);
		if (!failed && !_at_end()) {
			_fail();
		}
	}

	// Statements until the closing brace of the block (or the end), one to a line.
	void _parse_items(int p_opener, bool p_case_body) {
		Vector<int> firsts;
		Vector<int> fn;
		while (!failed && !_at_end()) {
			if (P(pos, "}")) {
				break;
			}
			if (p_case_body && (K(pos, "case") || (K(pos, "default") && P(pos + 1, ":")))) {
				break;
			}
			const int ft = pos;
			if (p_case_body) {
				// The block that opens on the line of its `case` stays there.
				if (P(pos, "{") && T[pos].nl == 0 && firsts.is_empty()) {
					T.write[pos].ann = true;
					T.write[pos].keep = false;
					T.write[pos].lf_min = 0;
					T.write[pos].ref = p_opener;
					T.write[pos].add = 0;
					cref = pos;
				} else {
					_start(p_opener, 1, 1);
					cref = pos;
				}
			} else {
				_start(p_opener, p_opener >= 0 ? 1 : 0, 1);
				cref = pos;
			}
			int is_fn = 0;
			const int before = pos;
			_parse_statement(p_case_body && P(pos, "{") && T[pos].nl == 0 && firsts.is_empty() ? 1 : 0, is_fn);
			if (pos == before) {
				_fail();
				return;
			}
			firsts.push_back(ft);
			fn.push_back(is_fn);
		}
		last_item_kind = fn.is_empty() ? 0 : fn[fn.size() - 1];
		for (int i = 1; i < firsts.size(); i++) {
			if (fn[i - 1] == 1 || (fn[i - 1] == 2 && fn[i] != 2)) {
				T.write[firsts[i]].blank_min = 1;
			} else if (fn[i] == 1) {
				T.write[firsts[i]].blank_pre_fn = 1;
			}
		}
	}

	void _simple_end() {
		// A `;` that starts a line and holds the next `(` or `[` to it is the next statement's (`;(function () {})()`).
		if (!failed && P(pos, ";") && T[pos].nl > 0 && (P(pos + 1, "(") || P(pos + 1, "[")) && T[pos + 1].nl == 0) {
			return;
		}
		if (!failed && P(pos, ";")) {
			const int s = take(0);
			T.write[s].keep = false;
		}
	}

	// A block's statements hang from the line of the thing it belongs to (p_owner: the `if`, the `function`; -1 its own brace), not
	// from the line its brace is on.
	void _parse_block(int p_sp, int p_owner = -1) {
		if (!P(pos, "{")) {
			_fail();
			return;
		}
		const int op = take(p_sp);
		T.write[op].keep = false;
		if (p_owner < 0) {
			p_owner = op;
		}
		const int saved = cref;
		_parse_items(p_owner, false);
		cref = saved;
		if (failed || !P(pos, "}")) {
			_fail();
			return;
		}
		const int cl = take(0);
		JTok &c = T.write[cl];
		c.lf_min = 1;
		c.ref = p_owner;
		c.add = 0;
		c.keep = true;
		c.is_closer = true;
	}

	// The body of an if, for, while, else or do: a block stays on the line of its keyword, a single statement is indented when it is
	// on a line of its own. True for a block.
	bool _parse_body(int p_owner) {
		if (P(pos, "{")) {
			_parse_block(1, p_owner);
			return true;
		}
		if (_at_end()) {
			_fail();
			return false;
		}
		JTok &t = T.write[pos];
		t.ann = true;
		t.lf_min = 0;
		t.keep = true;
		t.ref = p_owner;
		t.add = 1;
		const int saved = cref;
		cref = pos;
		int fn = 0;
		_parse_statement(1, fn);
		cref = saved;
		return false;
	}

	void _expect_close(int p_open, int p_sp = 0) {
		if (!P(pos, ")")) {
			_fail();
			return;
		}
		const int cl = take(p_sp);
		T.write[cl].ref = p_open;
		T.write[cl].add = 0;
		T.write[cl].is_closer = true;
	}

	void _parse_condition(int &r_open) {
		if (!P(pos, "(")) {
			_fail();
			return;
		}
		r_open = take(1);
		const int saved = cref;
		cref = r_open;
		_parse_expr(0);
		cref = saved;
		_expect_close(r_open);
	}

	void _parse_if(int p_sp) {
		const int it = take(p_sp);
		int op = -1;
		_parse_condition(op);
		if (failed) {
			return;
		}
		const bool block = _parse_body(it);
		if (!failed && K(pos, "else")) {
			const int et = take(1);
			T.write[et].compound = true;
			T.write[et].keep = !block;
			T.write[et].ref = it;
			T.write[et].add = 0;
			if (K(pos, "if")) {
				T.write[pos].ann = true;
				T.write[pos].keep = false;
				T.write[pos].lf_min = 0;
				T.write[pos].ref = it;
				T.write[pos].add = 0;
				const int saved = cref;
				cref = pos;
				_parse_if(1);
				cref = saved;
			} else {
				_parse_body(et);
			}
		}
	}

	void _parse_for(int p_sp) {
		const int ft = take(p_sp);
		if (K(pos, "await")) {
			take(1);
		}
		if (!P(pos, "(")) {
			_fail();
			return;
		}
		const int op = take(1);
		const int saved = cref;
		cref = op;
		const bool saved_no_in = no_in;
		no_in = true;
		bool first = true;
		if (!P(pos, ";")) {
			if (K(pos, "var") || K(pos, "const") || (K(pos, "let") && (I(pos + 1) || P(pos + 1, "[") || P(pos + 1, "{")))) {
				_parse_var(0);
			} else {
				_parse_expr(0);
			}
			first = false;
		}
		no_in = saved_no_in;
		if (K(pos, "of") || K(pos, "in")) {
			take(1);
			_parse_assign(1);
		} else {
			if (!P(pos, ";")) {
				_fail();
				cref = saved;
				return;
			}
			int prev_semi = take(0);
			(void)first;
			T.write[prev_semi].keep = false;
			if (!P(pos, ";")) {
				_parse_expr(1);
			}
			if (!P(pos, ";")) {
				_fail();
				cref = saved;
				return;
			}
			const int s2 = take(P(prev_semi + 1, ";") ? 1 : 0);
			T.write[s2].keep = false;
			if (!P(pos, ")")) {
				_parse_expr(1);
			}
		}
		cref = saved;
		_expect_close(op);
		_parse_body(ft);
	}

	void _parse_var(int p_sp) {
		take(p_sp);
		int sp = 1;
		while (!failed) {
			if (P(pos, "{")) {
				_parse_object(sp);
			} else if (P(pos, "[")) {
				_parse_array(sp);
			} else if (!_at_end() && T[pos].kind == JK_IDENT) {
				take(sp);
			} else {
				_fail();
				return;
			}
			if (P(pos, "=")) {
				take(1);
				_parse_assign(1);
			}
			if (P(pos, ",")) {
				const int c = take(0);
				T.write[c].keep = false;
				sp = 1;
				continue;
			}
			break;
		}
	}

	struct DepthGuard {
		JsLayout &layout;
		explicit DepthGuard(JsLayout &p_layout) :
				layout(p_layout) {
			if (++layout.depth > 200) {
				layout.failed = true;
			}
		}
		~DepthGuard() { layout.depth--; }
	};

	void _parse_statement(int p_sp, int &r_kind) {
		DepthGuard guard(*this);
		if (failed || _at_end()) {
			_fail();
			return;
		}
		if (P(pos, "{")) {
			_parse_block(p_sp);
			return;
		}
		if (P(pos, ";")) {
			// `;(function () {})()` and `;[1, 2].forEach(f)`: the semicolon belongs to the statement after it.
			if ((P(pos + 1, "(") || P(pos + 1, "[")) && T[pos + 1].nl == 0) {
				const int s = take(p_sp);
				T.write[s].keep = false;
				_parse_expr(0);
				_simple_end();
				return;
			}
			const int s = take(p_sp);
			T.write[s].keep = false;
			return;
		}
		if (T[pos].kind == JK_IDENT) {
			const String kw = T[pos].s;
			if (kw == "if") {
				_parse_if(p_sp);
				return;
			}
			if (kw == "for") {
				_parse_for(p_sp);
				return;
			}
			if (kw == "while") {
				const int wt = take(p_sp);
				int op = -1;
				_parse_condition(op);
				if (!failed) {
					_parse_body(wt);
				}
				return;
			}
			if (kw == "do") {
				const int dt = take(p_sp);
				_parse_body(dt);
				if (failed) {
					return;
				}
				if (!K(pos, "while")) {
					_fail();
					return;
				}
				const int wt = take(1);
				T.write[wt].compound = true;
				T.write[wt].ref = dt;
				T.write[wt].add = 0;
				int op = -1;
				_parse_condition(op);
				_simple_end();
				return;
			}
			if (kw == "switch") {
				_parse_switch(p_sp);
				return;
			}
			if (kw == "try") {
				const int tt = take(p_sp);
				_parse_block(1, tt);
				if (!failed && K(pos, "catch")) {
					const int ct = take(1);
					T.write[ct].compound = true;
					T.write[ct].ref = tt;
					T.write[ct].add = 0;
					T.write[ct].keep = false;
					if (P(pos, "(")) {
						const int op = take(1);
						const int saved = cref;
						cref = op;
						_parse_assign(0);
						cref = saved;
						_expect_close(op);
					}
					_parse_block(1, tt);
				}
				if (!failed && K(pos, "finally")) {
					const int ft = take(1);
					T.write[ft].compound = true;
					T.write[ft].ref = tt;
					T.write[ft].add = 0;
					T.write[ft].keep = false;
					_parse_block(1, tt);
				}
				return;
			}
			if (kw == "function") {
				r_kind = 1;
				_parse_function(p_sp);
				return;
			}
			if (kw == "async" && K(pos + 1, "function") && T[pos + 1].nl == 0) {
				r_kind = 1;
				take(p_sp);
				_parse_function(1);
				return;
			}
			if (kw == "class") {
				r_kind = 1;
				_parse_class(p_sp);
				return;
			}
			if (kw == "var" || kw == "const" || (kw == "let" && (I(pos + 1) || P(pos + 1, "[") || P(pos + 1, "{")))) {
				_parse_var(p_sp);
				_simple_end();
				return;
			}
			if (kw == "return" || kw == "throw") {
				take(p_sp);
				if (!_at_end() && !P(pos, ";") && !P(pos, "}") && T[pos].nl == 0) {
					_parse_expr(1);
				}
				_simple_end();
				return;
			}
			if (kw == "break" || kw == "continue") {
				take(p_sp);
				if (!_at_end() && T[pos].kind == JK_IDENT && T[pos].nl == 0 && !_is_reserved(T[pos].s)) {
					take(1);
				}
				_simple_end();
				return;
			}
			if (kw == "debugger") {
				take(p_sp);
				_simple_end();
				return;
			}
			if (kw == "import" && !P(pos + 1, "(") && !P(pos + 1, ".")) {
				r_kind = 2;
				_parse_import_export(p_sp);
				return;
			}
			if (kw == "export") {
				take(p_sp);
				if (K(pos, "default")) {
					take(1);
					if (K(pos, "function")) {
						_parse_function(1);
					} else if (K(pos, "class")) {
						_parse_class(1);
					} else if (K(pos, "async") && K(pos + 1, "function")) {
						take(1);
						_parse_function(1);
					} else {
						_parse_assign(1);
						_simple_end();
					}
					return;
				}
				if (P(pos, "{") || P(pos, "*")) {
					_parse_import_export(1, true);
					return;
				}
				if (_at_end()) {
					_fail();
					return;
				}
				int fn = 0;
				T.write[pos].ann = true;
				T.write[pos].lf_min = 0;
				T.write[pos].keep = false;
				T.write[pos].ref = cref;
				T.write[pos].add = 0;
				_parse_statement(1, fn);
				r_kind = fn;
				return;
			}
			if (!_is_reserved(kw) && P(pos + 1, ":")) {
				take(p_sp);
				const int colon = take(0);
				T.write[colon].keep = false;
				if (_at_end()) {
					_fail();
					return;
				}
				const int sp = T[pos].nl == 0 && T[pos].b > T[colon].e ? 1 : 0;
				T.write[pos].ann = true;
				T.write[pos].lf_min = 0;
				T.write[pos].keep = true;
				T.write[pos].ref = cref;
				T.write[pos].add = 0;
				int fn = 0;
				_parse_statement(sp, fn);
				return;
			}
		}
		_parse_expr(p_sp);
		_simple_end();
	}

	void _parse_switch(int p_sp) {
		const int st = take(p_sp);
		int cop = -1;
		_parse_condition(cop);
		if (failed) {
			return;
		}
		if (!P(pos, "{")) {
			_fail();
			return;
		}
		const int op = take(1);
		T.write[op].keep = false;
		while (!failed && !_at_end() && !P(pos, "}")) {
			if (!(K(pos, "case") || K(pos, "default"))) {
				_fail();
				return;
			}
			_start(st, 1, 1);
			const int ct = take(0);
			cref = ct;
			if (T[ct].s == "case") {
				_parse_expr(1);
			}
			if (!P(pos, ":")) {
				_fail();
				return;
			}
			const int colon = take(0);
			T.write[colon].keep = false;
			const int saved = cref;
			_parse_items(ct, true);
			cref = saved;
		}
		if (failed || !P(pos, "}")) {
			_fail();
			return;
		}
		const int cl = take(0);
		T.write[cl].lf_min = 1;
		T.write[cl].ref = st;
		T.write[cl].add = 0;
		T.write[cl].is_closer = true;
	}

	void _parse_braces_list(int p_sp) {
		const int op = take(p_sp);
		bool first = true;
		while (!failed && !_at_end() && !P(pos, "}")) {
			if (P(pos, ",")) {
				take(0);
			} else {
				take(first ? 0 : 1);
				first = false;
			}
		}
		if (!P(pos, "}")) {
			_fail();
			return;
		}
		const int cl = take(0);
		T.write[cl].ref = op;
		T.write[cl].add = 0;
		T.write[cl].is_closer = true;
	}

	void _parse_import_export(int p_sp, bool p_already = false) {
		if (!p_already) {
			take(p_sp);
		}
		while (!failed && !_at_end() && !P(pos, ";")) {
			if (P(pos, "{")) {
				_parse_braces_list(1);
			} else if (P(pos, ",")) {
				take(0);
			} else if (T[pos].kind == JK_STR) {
				take(1);
				break;
			} else if (T[pos].kind == JK_IDENT || P(pos, "*")) {
				take(1);
			} else {
				_fail();
				return;
			}
		}
		_simple_end();
	}

	// ---- Functions and classes ----

	void _parse_function(int p_sp) {
		const int ft = take(p_sp); // `function`
		if (P(pos, "*")) {
			take(0);
		}
		bool named = false;
		if (!_at_end() && T[pos].kind == JK_IDENT) {
			take(1);
			named = true;
		}
		_parse_args(named ? 0 : 1, true);
		_parse_block(1, ft);
	}

	void _parse_arrow(int p_sp) {
		const int at = pos;
		int sp = p_sp;
		if (K(pos, "async") && (I(pos + 1) || P(pos + 1, "(")) && !P(pos + 1, "=>")) {
			take(sp);
			sp = 1;
		}
		if (!_at_end() && T[pos].kind == JK_IDENT) {
			take(sp);
		} else {
			_parse_args(sp, true);
		}
		if (!P(pos, "=>")) {
			_fail();
			return;
		}
		take(1);
		if (P(pos, "{")) {
			_parse_block(1, at);
		} else {
			_parse_assign(1);
		}
	}

	void _parse_class(int p_sp) {
		const int clt = take(p_sp);
		if (!_at_end() && T[pos].kind == JK_IDENT && !K(pos, "extends")) {
			take(1);
		}
		if (K(pos, "extends")) {
			take(1);
			_parse_postfix(1);
		}
		if (!P(pos, "{")) {
			_fail();
			return;
		}
		const int op = take(1);
		T.write[op].keep = false;
		Vector<int> firsts;
		Vector<bool> methods;
		const int saved = cref;
		while (!failed && !_at_end() && !P(pos, "}")) {
			if (P(pos, ";")) {
				take(0);
				continue;
			}
			firsts.push_back(pos);
			_start(clt, 1, 1);
			cref = pos;
			bool method = false;
			_parse_member(method);
			methods.push_back(method);
		}
		cref = saved;
		for (int i = 1; i < firsts.size(); i++) {
			if (methods[i - 1]) {
				T.write[firsts[i]].blank_min = 1;
			} else if (methods[i]) {
				T.write[firsts[i]].blank_pre_fn = 1;
			}
		}
		if (failed || !P(pos, "}")) {
			_fail();
			return;
		}
		const int cl = take(0);
		T.write[cl].lf_min = 1;
		T.write[cl].ref = clt;
		T.write[cl].add = 0;
		T.write[cl].is_closer = true;
	}

	bool _is_modifier(int i) const {
		if (!(K(i, "get") || K(i, "set") || K(i, "async") || K(i, "static"))) {
			return false;
		}
		if (i + 1 >= T.size()) {
			return false;
		}
		return !(P(i + 1, "(") || P(i + 1, "=") || P(i + 1, ";") || P(i + 1, "}") || P(i + 1, ",") || P(i + 1, ":"));
	}

	// The name of a member of a class or an object: modifiers, `*`, then an identifier, string, number or [computed key].
	void _parse_member_key(int &r_sp) {
		while (!failed && _is_modifier(pos)) {
			if (K(pos, "static") && P(pos + 1, "{")) {
				return;
			}
			take(r_sp);
			r_sp = 1;
		}
		if (P(pos, "*")) {
			const bool after_modifier = r_sp == 1;
			take(after_modifier ? 0 : r_sp);
			r_sp = after_modifier ? 1 : 0;
		}
		if (P(pos, "[")) {
			const int op = take(r_sp);
			const int saved = cref;
			cref = op;
			_parse_assign(0);
			cref = saved;
			if (!P(pos, "]")) {
				_fail();
				return;
			}
			const int cl = take(0);
			T.write[cl].ref = op;
			T.write[cl].add = 0;
			T.write[cl].is_closer = true;
		} else if (!_at_end() && (T[pos].kind == JK_IDENT || T[pos].kind == JK_STR || T[pos].kind == JK_NUM)) {
			take(r_sp);
		} else {
			_fail();
		}
	}

	void _parse_member(bool &r_method) {
		const int mt = pos;
		if (K(pos, "static") && P(pos + 1, "{")) {
			take(0);
			_parse_block(1, mt);
			r_method = true;
			return;
		}
		int sp = 0;
		_parse_member_key(sp);
		if (failed) {
			return;
		}
		if (P(pos, "(")) {
			_parse_args(0, true);
			_parse_block(1, mt);
			r_method = true;
			return;
		}
		if (P(pos, "=")) {
			take(1);
			_parse_assign(1);
		}
		_simple_end();
	}

	// ---- Expressions ----

	void _parse_expr(int p_sp) {
		_parse_assign(p_sp);
		while (!failed && P(pos, ",")) {
			const int c = take(0);
			T.write[c].keep = false;
			_parse_assign(1);
		}
	}

	void _parse_assign(int p_sp) {
		_parse_unary(p_sp);
		while (!failed && !_at_end()) {
			if (_is_binop(pos)) {
				take(1);
				_parse_unary(1);
				continue;
			}
			if (P(pos, "?")) {
				take(1);
				const bool saved_no_in = no_in;
				no_in = false;
				_parse_assign(1);
				no_in = saved_no_in;
				if (!P(pos, ":")) {
					_fail();
					return;
				}
				take(1);
				_parse_assign(1);
				continue;
			}
			break;
		}
	}

	void _parse_unary(int p_sp) {
		DepthGuard guard(*this);
		if (failed || _at_end()) {
			_fail();
			return;
		}
		if (_is_arrow_start()) {
			_parse_arrow(p_sp);
			return;
		}
		const JTok &t = T[pos];
		if (t.kind == JK_PUNCT && (t.s == "!" || t.s == "~" || t.s == "+" || t.s == "-" || t.s == "++" || t.s == "--")) {
			const String op = t.s;
			take(p_sp);
			const int sp = (P(pos, "-") || P(pos, "+") || P(pos, "--") || P(pos, "++")) && (op == "-" || op == "+" || op == "--" || op == "++") ? 1 : 0;
			_parse_unary(sp);
			return;
		}
		if (t.kind == JK_IDENT && (t.s == "typeof" || t.s == "void" || t.s == "delete" || t.s == "await")) {
			take(p_sp);
			_parse_unary(1);
			return;
		}
		if (t.kind == JK_IDENT && t.s == "yield") {
			take(p_sp);
			if (P(pos, "*")) {
				take(0);
			}
			if (!_at_end() && T[pos].nl == 0 && !P(pos, ")") && !P(pos, "]") && !P(pos, "}") && !P(pos, ",") && !P(pos, ";") && !P(pos, ":")) {
				_parse_assign(1);
			}
			return;
		}
		if (t.kind == JK_PUNCT && t.s == "...") {
			take(p_sp);
			_parse_assign(0);
			return;
		}
		_parse_postfix(p_sp);
	}

	void _parse_postfix(int p_sp) {
		bool chain_continued = false; // A member of the chain starts a line, so the lines after it are indented.
		_parse_primary(p_sp);
		while (!failed && !_at_end()) {
			if (P(pos, ".") || P(pos, "?.")) {
				const bool opt_chain = P(pos, "?.");
				chain_continued = chain_continued || T[pos].nl > 0;
				take(0);
				if (opt_chain && (P(pos, "(") || P(pos, "["))) {
					continue;
				}
				if (_at_end() || T[pos].kind != JK_IDENT) {
					_fail();
					return;
				}
				take(0);
				continue;
			}
			if (P(pos, "[")) {
				const int op = take(0);
				const int saved = cref;
				cref = op;
				_parse_expr(0);
				cref = saved;
				if (!P(pos, "]")) {
					_fail();
					return;
				}
				const int cl = take(0);
				T.write[cl].ref = op;
				T.write[cl].add = 0;
				T.write[cl].is_closer = true;
				continue;
			}
			if (P(pos, "(")) {
				const int open = pos;
				_parse_args(0);
				if (T[open].nl > 0 && !chain_continued) {
					T.write[open].add = 0; // A call whose `(` starts a line is not a continuation for Rider.
				}
				continue;
			}
			if (T[pos].kind == JK_TPL && src[T[pos].b] == '`') {
				_parse_template(0);
				continue;
			}
			if ((P(pos, "++") || P(pos, "--")) && T[pos].nl == 0) {
				const int p = take(0);
				T.write[p].keep = false;
				continue;
			}
			break;
		}
	}

	void _parse_template(int p_sp) {
		const int first = take(p_sp);
		T.write[first].keep = false;
		if (!T[first].tpl_open) {
			return;
		}
		tpl_depth++;
		const bool saved_no_in = no_in;
		no_in = false;
		while (!failed) {
			_parse_expr(0);
			if (failed || _at_end() || T[pos].kind != JK_TPL || src[T[pos].b] != '}') {
				_fail();
				break;
			}
			const int piece = take(0);
			if (!T[piece].tpl_open) {
				break;
			}
		}
		no_in = saved_no_in;
		tpl_depth--;
	}

	void _parse_primary(int p_sp) {
		if (_at_end()) {
			_fail();
			return;
		}
		const JTok &t = T[pos];
		switch (t.kind) {
			case JK_NUM:
			case JK_STR:
			case JK_REGEX:
				take(p_sp);
				return;
			case JK_TPL:
				if (src[t.b] != '`') {
					_fail();
					return;
				}
				_parse_template(p_sp);
				return;
			case JK_IDENT: {
				if (t.s == "function") {
					_parse_function(p_sp);
					return;
				}
				if (t.s == "async" && K(pos + 1, "function") && T[pos + 1].nl == 0) {
					take(p_sp);
					_parse_function(1);
					return;
				}
				if (t.s == "class") {
					_parse_class(p_sp);
					return;
				}
				if (t.s == "new") {
					take(p_sp);
					if (P(pos, ".")) {
						take(0);
						take(0);
						return;
					}
					_parse_primary(1);
					while (!failed && !_at_end() && (P(pos, ".") || P(pos, "["))) {
						if (P(pos, ".")) {
							take(0);
							take(0);
						} else {
							const int op = take(0);
							_parse_expr(0);
							if (!P(pos, "]")) {
								_fail();
								return;
							}
							const int cl = take(0);
							T.write[cl].ref = op;
							T.write[cl].add = 0;
						}
					}
					if (P(pos, "(")) {
						_parse_args(0);
					}
					return;
				}
				take(p_sp);
				return;
			}
			case JK_PUNCT:
				if (t.s == "(") {
					const int op = take(p_sp);
					const int saved = cref;
					cref = op;
					const bool saved_no_in = no_in;
					no_in = false;
					_parse_expr(0);
					no_in = saved_no_in;
					cref = saved;
					_expect_close(op);
					return;
				}
				if (t.s == "[") {
					_parse_array(p_sp);
					return;
				}
				if (t.s == "{") {
					_parse_object(p_sp);
					return;
				}
				_fail();
				return;
			default:
				_fail();
				return;
		}
	}

	// A parenthesised list: the arguments of a call or the parameters of a function.
	void _parse_args(int p_sp, bool p_align = false) {
		if (!P(pos, "(")) {
			_fail();
			return;
		}
		const int op = take(p_sp);
		const int saved = cref;
		const bool saved_no_in = no_in;
		no_in = false;
		cref = op;
		_parse_list(op, ")", p_align);
		no_in = saved_no_in;
		cref = saved;
	}

	void _parse_array(int p_sp) {
		const int op = take(p_sp);
		const int saved = cref;
		const bool saved_no_in = no_in;
		no_in = false;
		cref = op;
		_parse_list(op, "]", false);
		no_in = saved_no_in;
		cref = saved;
	}

	void _parse_list(int p_op, const char *p_close, bool p_align) {
		int first_begin = -1;
		int first_end = -1;
		bool wrapped = false;
		bool prev_comma = false;
		bool any = false;
		while (!failed && !_at_end() && !P(pos, p_close)) {
			if (P(pos, ",")) {
				// The comma after an element, or an elision.
				const int c = take(prev_comma ? 1 : 0);
				T.write[c].keep = false;
				prev_comma = true;
				any = true;
				continue;
			}
			if (first_begin < 0) {
				first_begin = pos;
			} else {
				if (T[pos].nl > 0) {
					wrapped = true;
				}
				if (p_align && T[first_begin].nl == 0) {
					T.write[pos].align = first_begin;
				}
			}
			const bool is_first_element = first_end < 0 && first_begin == pos;
			_parse_assign(any ? 1 : 0);
			if (is_first_element) {
				first_end = pos;
			}
			any = true;
			prev_comma = false;
			if (!P(pos, ",") && !P(pos, p_close)) {
				_fail();
				return;
			}
		}
		if (failed || !P(pos, p_close)) {
			_fail();
			return;
		}
		const int cl = take(0);
		T.write[cl].ref = p_op;
		T.write[cl].add = 0;
		T.write[cl].is_closer = true;
		if (T[cl].nl > 0 && first_begin >= 0 && first_end > first_begin) {
			wrapped = true;
		}
		if (wrapped && first_begin >= 0 && first_end > first_begin && T[first_begin].nl == 0) {
			// The first element is on the opening line, a later one is not: what the first one holds is indented as if it had been
			// moved in with the rest.
			for (int i = first_begin; i < first_end; i++) {
				if (T[i].ref >= first_begin && T[i].ref < first_end) {
					T.write[i].vshift++;
				}
			}
		}
	}

	void _parse_object(int p_sp) {
		const int op = take(p_sp);
		const int gid = groups.size();
		JGroup g;
		g.opener = op;
		groups.push_back(g);
		T.write[op].grp = gid;
		T.write[op].role = 3;
		const int saved = cref;
		const bool saved_no_in = no_in;
		no_in = false;
		bool first = true;
		bool any = false;
		while (!failed && !_at_end() && !P(pos, "}")) {
			JTok &pt = T.write[pos];
			pt.grp = gid;
			pt.role = 1;
			pt.ref = op;
			pt.add = 1;
			pt.ann = true;
			pt.lf_min = 0;
			pt.keep = true;
			pt.first_prop = first;
			cref = pos;
			_parse_property(first ? 0 : 1);
			any = true;
			first = false;
			if (P(pos, ",")) {
				const int c = take(0);
				T.write[c].keep = false;
			} else {
				break;
			}
		}
		cref = saved;
		no_in = saved_no_in;
		if (failed || !P(pos, "}")) {
			_fail();
			return;
		}
		const int cl = take(0);
		JTok &c = T.write[cl];
		c.ref = op;
		c.add = 0;
		c.is_closer = true;
		if (any) {
			c.grp = gid;
			c.role = 2;
		} else {
			c.keep = false;
		}
		groups.write[gid].closer = cl;
		groups.write[gid].empty = !any;
	}

	void _parse_property(int p_sp) {
		const int mt = pos;
		if (P(pos, "...")) {
			take(p_sp);
			_parse_assign(0);
			return;
		}
		int sp = p_sp;
		_parse_member_key(sp);
		if (failed) {
			return;
		}
		if (P(pos, "(")) {
			_parse_args(0, true);
			_parse_block(1, mt);
			return;
		}
		if (P(pos, ":")) {
			const int c = take(0);
			T.write[c].keep = false;
			_parse_assign(1);
			return;
		}
		if (P(pos, "=")) {
			take(1);
			_parse_assign(1);
		}
	}

	// ---- JSON ----

	void json_value() {
		DepthGuard guard(*this);
		if (failed || _at_end()) {
			_fail();
			return;
		}
		const JTok &t = T[pos];
		if (t.kind == JK_PUNCT && (t.s == "{" || t.s == "[")) {
			const bool obj = t.s == "{";
			const char *close = obj ? "}" : "]";
			const int op = take(0);
			T.write[op].role = 10;
			if (P(pos, close)) {
				const int cl = take(0);
				T.write[cl].role = 12;
				return;
			}
			while (!failed) {
				T.write[pos].lf_min = 1;
				if (obj) {
					if (_at_end() || T[pos].kind != JK_STR) {
						_fail();
						return;
					}
					take(0);
					if (!P(pos, ":")) {
						_fail();
						return;
					}
					take(0);
				}
				json_value();
				if (failed) {
					return;
				}
				if (P(pos, ",")) {
					take(0);
					if (P(pos, close)) {
						_fail();
						return;
					}
					continue;
				}
				break;
			}
			if (failed || !P(pos, close)) {
				_fail();
				return;
			}
			const int cl = take(0);
			T.write[cl].role = 13;
			return;
		}
		if (t.kind == JK_PUNCT && t.s == "-") {
			take(0);
			if (_at_end() || T[pos].kind != JK_NUM) {
				_fail();
				return;
			}
			take(0);
			return;
		}
		if (t.kind == JK_STR || t.kind == JK_NUM || (t.kind == JK_IDENT && (t.s == "true" || t.s == "false" || t.s == "null"))) {
			take(0);
			return;
		}
		_fail();
	}
};

// ---- Printer ----

class JsPrinter {
	JsLayout &L;
	Vector<JsOp> &ops;
	const String &src;
	const LangFormatOptions &opt;
	int base_level;
	int base_cols; // The column the lines start at, when it is not a whole number of indents (-1: base_level indents).
	int margin;
	int unit_w;

	int cur_level = 0;
	int col;
	bool started = false;
	bool prev_line_comment = false;
	bool prev_own_block = false;
	int pending_min = 0;
	int ci = 0;
	Vector<int> line_level;
	Vector<int> col_of;
	Vector<bool> chopped; // Every property of the object literal on a line of its own.
	Vector<bool> dependent; // Its braces are on lines of their own (something inside spans lines).
	Vector<bool> forced_chop; // Chopped because a longer line holds it.

	bool _nested_forced(int p_gid) const {
		const JGroup &g = L.groups[p_gid];
		for (int z = 0; z < L.groups.size(); z++) {
			if (forced_chop[z] && L.groups[z].opener > g.opener && L.groups[z].closer < g.closer) {
				return true;
			}
		}
		return false;
	}

	// The object literal a line that is too long gives up first: the last one that ends in it, as deep as the braces close together.
	int _pick_nested(int p_gid) const {
		const JGroup &g = L.groups[p_gid];
		int best = -1;
		for (int z = 0; z < L.groups.size(); z++) {
			const JGroup &y = L.groups[z];
			if (y.opener > g.opener && y.closer < g.closer && (best < 0 || y.closer > L.groups[best].closer)) {
				best = z;
			}
		}
		while (best >= 0) {
			int deeper = -1;
			for (int z = 0; z < L.groups.size(); z++) {
				const JGroup &y = L.groups[z];
				if (y.opener > L.groups[best].opener && y.closer == L.groups[best].closer - 1) {
					deeper = z;
				}
			}
			if (deeper < 0) {
				break;
			}
			best = deeper;
		}
		return best;
	}

	int _width(int p_b, int p_e) const {
		int w = 0;
		for (int i = p_b; i < p_e; i++) {
			w += src[i] == '\t' ? opt.tab_width : 1;
		}
		return w;
	}

	int _tok_width(const JTok &p_t) const {
		if (p_t.multiline) {
			int e = p_t.b;
			while (e < p_t.e && src[e] != '\n' && src[e] != '\r') {
				e++;
			}
			return _width(p_t.b, e);
		}
		return _width(p_t.b, p_t.e);
	}

	int _level_of(int p_ref, int p_add, int p_vshift, int p_index) const {
		const int base = (p_ref >= 0 && p_ref < p_index) ? line_level[p_ref] : 0;
		return base + p_add + p_vshift;
	}

	void _brk(int p_level, int p_blank, int p_extra = 0) {
		JsOp o;
		o.type = JsOp::BRK;
		o.a = p_level;
		o.b = p_blank;
		o.c = p_extra;
		ops.push_back(o);
		if (p_level == -1000) {
			cur_level = 0;
			col = 0;
			return;
		}
		cur_level = p_level;
		col = (base_cols >= 0 ? base_cols : base_level * unit_w) + p_level * unit_w + p_extra;
	}

	void _space(int p_n) {
		if (p_n <= 0) {
			return;
		}
		JsOp o;
		o.type = JsOp::SPACE;
		ops.push_back(o);
		col += 1;
	}

	void _emit(int p_b, int p_e, bool p_multiline) {
		JsOp o;
		o.type = p_multiline ? JsOp::VERB : JsOp::EMIT;
		o.a = p_b;
		o.b = p_e;
		ops.push_back(o);
		if (p_multiline) {
			int last = p_b;
			for (int i = p_b; i < p_e; i++) {
				if (src[i] == '\n') {
					last = i + 1;
				}
			}
			col = _width(last, p_e);
		} else {
			col += _width(p_b, p_e);
		}
		started = true;
	}

	static int _blanks(int p_nl) { return p_nl >= 2 ? MIN(p_nl - 1, 2) : 0; }

	bool _overflows(int p_gid, int p_col) const {
		if (margin <= 0) {
			return false;
		}
		const JGroup &g = L.groups[p_gid];
		int w = 1;
		for (int j = g.opener + 1; j <= g.closer && j < L.T.size(); j++) {
			const JTok &x = L.T[j];
			if (x.lf_min > 0 || (x.keep && x.nl > 0)) {
				return p_col + w > margin;
			}
			w += x.sp + _tok_width(x);
			if (x.multiline) {
				return p_col + w > margin;
			}
		}
		for (int j = g.closer + 1; j < L.T.size(); j++) {
			const JTok &x = L.T[j];
			if (x.lf_min > 0 || (x.keep && x.nl > 0) || ((x.role == 1 || x.role == 2) && x.grp >= 0 && chopped[x.grp])) {
				break;
			}
			w += x.sp + _tok_width(x);
			if (x.multiline) {
				break;
			}
		}
		return p_col + w > margin;
	}

	bool _jsdoc_like(const JTok &p_c) const {
		int i = src.find_char('\n', p_c.b);
		if (i < 0 || i >= p_c.e) {
			return false;
		}
		while (i >= 0 && i < p_c.e) {
			int j = i + 1;
			while (j < p_c.e && (src[j] == ' ' || src[j] == '\t')) {
				j++;
			}
			const int ls = j;
			while (j < p_c.e && src[j] != '\n' && src[j] != '\r') {
				j++;
			}
			if (j > ls && src[ls] != '*') {
				return false;
			}
			i = src.find_char('\n', j);
			if (i < 0 || i >= p_c.e) {
				break;
			}
		}
		return true;
	}

	// How many brackets are open before the token.
	int _depth_before(int p_index) {
		if (depth_before.is_empty()) {
			depth_before.resize(L.T.size() + 1);
			int depth = 0;
			for (int i = 0; i < L.T.size(); i++) {
				depth_before.write[i] = depth;
				const JTok &t = L.T[i];
				if (t.kind == JK_PUNCT && (t.s == "(" || t.s == "[" || t.s == "{")) {
					depth++;
				} else if (t.kind == JK_PUNCT && (t.s == ")" || t.s == "]" || t.s == "}")) {
					depth = MAX(depth - 1, 0);
				}
			}
			depth_before.write[L.T.size()] = depth;
		}
		return depth_before[p_index];
	}
	Vector<int> depth_before;

	void _print_comment(int p_c, int p_next) {
		const JTok &cm = L.C[p_c];
		const bool is_line = cm.kind == JK_LINE;
		bool lf = false;
		if (started) {
			lf = prev_line_comment || cm.nl > 0;
		}
		const bool own = !started || lf;
		int level = 0;
		if (p_next >= 0 && p_next < L.T.size()) {
			const JTok &nx = L.T[p_next];
			level = _level_of(nx.ref, nx.add + (nx.is_closer ? 1 : 0), nx.vshift, p_next);
		}
		if (lf) {
			// A line comment at the first column of a line that is inside a statement (a block, an argument list, between the
			// parts of an if) stays at the first column: the IntelliJ JavaScript formatter's "line comment at first column".
			const bool first_column = is_line && cm.b > 0 && src[cm.b - 1] == '\n';
			if (first_column && p_next >= 0 && p_next < L.T.size() && (_depth_before(p_next) > 0 || L.T[p_next].compound)) {
				level = -1000;
			}
			_brk(level, MAX(_blanks(cm.nl), pending_min));
			pending_min = 0;
		} else if (started) {
			const int gb = cm.ws_b;
			const int ge = cm.b;
			if (ge > gb) {
				JsOp o;
				o.type = JsOp::GAP;
				o.text = src.substr(gb, ge - gb);
				ops.push_back(o);
				col += _width(gb, ge);
			}
		}
		if (!cm.multiline) {
			_emit(cm.b, cm.e, false);
		} else if (_jsdoc_like(cm)) {
			int line_end = cm.b;
			while (line_end < cm.e && src[line_end] != '\n' && src[line_end] != '\r') {
				line_end++;
			}
			int fe = line_end;
			while (fe > cm.b && (src[fe - 1] == ' ' || src[fe - 1] == '\t')) {
				fe--;
			}
			_emit(cm.b, fe, false);
			int i = src.find_char('\n', cm.b);
			int blanks = 0;
			while (i >= 0 && i < cm.e) {
				int j = i + 1;
				while (j < cm.e && (src[j] == ' ' || src[j] == '\t')) {
					j++;
				}
				const int ls = j;
				while (j < cm.e && src[j] != '\n' && src[j] != '\r') {
					j++;
				}
				int le = j;
				while (le > ls && (src[le - 1] == ' ' || src[le - 1] == '\t')) {
					le--;
				}
				if (le == ls) {
					blanks++;
				} else {
					_brk(cur_level, blanks, 1);
					blanks = 0;
					_emit(ls, le, false);
				}
				i = src.find_char('\n', j);
			}
		} else {
			_emit(cm.b, cm.e, true);
		}
		prev_line_comment = is_line;
		prev_own_block = !is_line && own;
	}

	void _print_token(int p_i) {
		JTok &t = L.T.write[p_i];
		const bool has_lead = ci < L.C.size() && L.C[ci].before_sig == p_i;
		pending_min = MAX(t.blank_min, (!has_lead || L.C[ci].nl > 0) ? t.blank_pre_fn : 0);
		while (ci < L.C.size() && L.C[ci].before_sig == p_i) {
			_print_comment(ci, p_i);
			ci++;
		}
		bool lf = false;
		if (started) {
			if (prev_line_comment) {
				lf = true;
			} else if (t.lf_min > 0 || (t.role == 1 && t.grp >= 0 && (chopped[t.grp] || (t.first_prop && dependent[t.grp]))) || (t.role == 2 && t.grp >= 0 && (chopped[t.grp] || dependent[t.grp]))) {
				lf = true;
			} else if (t.keep && t.nl > 0) {
				lf = true;
			} else if (t.compound && has_lead && t.nl > 0) {
				lf = true; // `else`, `catch` and the like keep a line break that a comment before them has.
			}
			if (lf && prev_own_block && t.nl == 0 && !prev_line_comment) {
				lf = false;
			}
		}
		int level = _level_of(t.ref, t.add, t.vshift, p_i);
		int extra = 0;
		if (lf && t.align >= 0 && t.align < p_i) {
			level = line_level[t.align];
			extra = MAX(col_of[t.align] - ((base_cols >= 0 ? base_cols : base_level * unit_w) + level * unit_w), 0);
		}
		if (lf) {
			_brk(level, MAX(_blanks(t.nl), pending_min), extra);
		} else if (started) {
			_space(prev_own_block ? 1 : t.sp);
		}
		pending_min = 0;
		line_level.write[p_i] = cur_level;
		col_of.write[p_i] = col;
		if (t.role == 3 && t.grp >= 0) {
			const JGroup &g = L.groups[t.grp];
			bool chop_all = forced_chop[t.grp];
			bool nested = _nested_forced(t.grp);
			if (!chop_all && !nested && _overflows(t.grp, col)) {
				const int z = _pick_nested(t.grp);
				if (z >= 0) {
					forced_chop.write[z] = true;
					nested = true;
				} else {
					chop_all = true;
				}
			}
			chopped.write[t.grp] = chop_all;
			dependent.write[t.grp] = chop_all || g.has_break || nested;
		}
		_emit(t.b, t.e, t.multiline);
		prev_line_comment = false;
		prev_own_block = false;
	}

public:
	JsPrinter(JsLayout &p_layout, Vector<JsOp> &p_ops, int p_base_level, int p_first_col, bool p_measure, int p_base_cols) :
			L(p_layout), ops(p_ops), src(p_layout.src), opt(p_layout.opt), base_level(p_base_level), base_cols(p_base_cols) {
		margin = p_measure ? 0 : opt.max_line_length;
		int w = 0;
		for (int i = 0; i < opt.indent.length(); i++) {
			w += opt.indent[i] == '\t' ? opt.tab_width : 1;
		}
		unit_w = MAX(w, 1);
		col = p_first_col;
	}

	void run() {
		line_level.resize(L.T.size());
		col_of.resize(L.T.size());
		chopped.resize(L.groups.size());
		dependent.resize(L.groups.size());
		forced_chop.resize(L.groups.size());
		for (int i = 0; i < chopped.size(); i++) {
			chopped.write[i] = false;
			dependent.write[i] = false;
			forced_chop.write[i] = false;
		}
		for (int i = 0; i < L.T.size(); i++) {
			_print_token(i);
		}
		pending_min = L.last_item_kind == 1 ? 1 : 0;
		while (ci < L.C.size()) {
			_print_comment(ci, -1);
			ci++;
		}
	}

	// The newlines in the source between two offsets.
	int _newlines_between(int p_from, int p_to) const {
		int n = 0;
		for (int i = p_from; i < p_to; i++) {
			if (src[i] == '\n') {
				n++;
			}
		}
		return n;
	}

	// JSON, with the comments Rider's JSON formatter reads: inside a value they are on lines of their own, one level in (a block
	// comment between a key and its colon or a colon and its value stays where it is, and one before a comma has the comma
	// glued behind it), outside every value they stay on the line they were on; a blank line is kept after a comment, not before it.
	bool run_json() {
		int level = 0;
		int c = 0;
		bool after_comment = false; // The last thing written is a comment.
		int comment_end = 0;
		const int n = L.T.size();
		for (int i = 0; i <= n; i++) {
			const bool end_of_text = i == n;
			const JTok *t = end_of_text ? nullptr : &L.T[i];
			bool glued = false; // The token follows a comment that stays on its line.
			bool top_comment = false; // The last comment is outside every value: it stays on the line it was on.
			while (c < L.C.size() && L.C[c].before_sig == i) {
				const JTok &cm = L.C[c];
				const bool is_line = cm.kind == JK_LINE;
				const bool after_colon = i > 0 && L.P(i - 1, ":");
				const bool before_colon = !end_of_text && L.P(i, ":");
				const bool top = level == 0;
				const int newlines = started ? _newlines_between(after_comment ? comment_end : L.T[i - 1].e, cm.b) : 0;
				if (top) {
					if (started) {
						if (newlines > 0 || prev_line_comment) {
							_brk(0, after_comment ? _blanks(newlines) : 0);
						} else {
							JsOp o;
							o.type = JsOp::GAP;
							o.text = src.substr(cm.ws_b, cm.b - cm.ws_b);
							ops.push_back(o);
							col += _width(cm.ws_b, cm.b);
						}
					}
				} else if (after_colon || before_colon) {
					if (is_line) {
						return false;
					}
					if (after_colon || cm.b > cm.ws_b) {
						_space(1);
					}
				} else {
					_brk(level, after_comment ? _blanks(newlines) : 0);
				}
				_emit(cm.b, cm.e, cm.multiline);
				prev_line_comment = is_line;
				after_comment = true;
				comment_end = cm.e;
				c++;
				top_comment = top;
				glued = !top && (after_colon || before_colon);
			}
			if (end_of_text) {
				break;
			}
			const bool comma_or_colon = t->kind == JK_PUNCT && (t->s == "," || t->s == ":");
			const bool empty_close_with_comment = t->role == 12 && after_comment; // `{ /* c */ }`: the brace goes on a line of its own.
			if (t->role == 13 || empty_close_with_comment) {
				level--;
			}
			if (started && !comma_or_colon) {
				const int blank = after_comment ? _blanks(_newlines_between(comment_end, t->b)) : 0;
				if (top_comment) {
					if (prev_line_comment || _newlines_between(comment_end, t->b) > 0) {
						_brk(level, blank);
					} else {
						_space(1);
					}
				} else if (glued) {
					_space(1);
				} else if (t->lf_min > 0 || t->role == 13 || empty_close_with_comment || (after_comment && prev_line_comment)) {
					_brk(level, blank);
				} else if (L.P(i - 1, ":")) {
					_space(1);
				}
			}
			_emit(t->b, t->e, false);
			after_comment = false;
			prev_line_comment = false;
			if (t->role == 10) {
				level++;
			} else if (t->role == 12 && !empty_close_with_comment) {
				level--;
			}
		}
		return true;
	}
};

} // namespace

bool format_script(const String &p_src, int p_begin, int p_end, bool p_json, const LangFormatOptions &p_opt, int p_base_level, int p_first_col, bool p_measure, Vector<JsOp> &r_ops, int p_base_cols) {
	JsLayout L(p_src, p_opt, p_begin, p_end, p_json);
	if (!L.tokenize()) {
		return false;
	}
	if (L.T.is_empty()) {
		return false;
	}
	if (p_json) {
		L.json_value();
		if (L.failed || !L._at_end()) {
			return false;
		}
	} else {
		L.parse_all();
		if (L.failed) {
			return false;
		}
		for (int gi = 0; gi < L.groups.size(); gi++) {
			JGroup &g = L.groups.write[gi];
			for (int j = g.opener + 1; j <= g.closer && !g.has_break; j++) {
				if (L.T[j].lf_min > 0 || (L.T[j].keep && L.T[j].nl > 0)) {
					g.has_break = true;
				}
			}
			for (int c = 0; c < L.C.size() && !g.has_break; c++) {
				const JTok &cm = L.C[c];
				if (cm.before_sig > g.opener && cm.before_sig <= g.closer && (cm.nl > 0 || cm.kind == JK_LINE)) {
					g.has_break = true;
				}
			}
		}
	}
	Vector<JsOp> ops;
	JsPrinter printer(L, ops, p_base_level, p_first_col, p_measure, p_base_cols);
	if (p_json) {
		if (!printer.run_json()) {
			return false;
		}
	} else {
		printer.run();
	}
	r_ops = ops;
	return true;
}

bool script_ops_multiline(const Vector<JsOp> &p_ops) {
	for (const JsOp &o : p_ops) {
		if (o.type == JsOp::BRK) {
			return true;
		}
	}
	return false;
}

void replay_script(FormatWriter &p_w, const String &p_src, const Vector<JsOp> &p_ops, int p_base_level) {
	for (const JsOp &o : p_ops) {
		switch (o.type) {
			case JsOp::BRK:
				if (o.a == -1000) {
					p_w.brk_col0(o.b);
				} else {
					p_w.brk(p_base_level + o.a, o.b, o.c);
				}
				break;
			case JsOp::SPACE:
				p_w.space(false);
				break;
			case JsOp::GAP:
				p_w.gap(o.text);
				break;
			case JsOp::EMIT:
				p_w.emit(o.a, o.b);
				break;
			case JsOp::VERB:
				p_w.emit_verbatim(o.a, o.b);
				break;
			case JsOp::LIT:
				p_w.lit(o.text);
				break;
		}
	}
}

} // namespace LangFormatInternal
} // namespace HtmlUI
