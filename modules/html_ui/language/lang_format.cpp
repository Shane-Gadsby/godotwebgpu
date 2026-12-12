/**************************************************************************/
/*  lang_format.cpp                                                       */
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

#include "lang_format.h"

#include "../editor/source_edit.h"

#include "core/config/project_settings.h"
#include "core/io/file_access.h"

namespace HtmlUI {

namespace {

bool is_ws(char32_t p_c) {
	return p_c == ' ' || p_c == '\t' || p_c == '\n' || p_c == '\r' || p_c == '\f';
}

// What lies between two offsets of the text: white space only (clean), and how many line breaks it holds.
struct Gap {
	bool clean = true;
	bool ws = false;
	int newlines = 0;
};

Gap measure_gap(const String &p_src, int p_begin, int p_end) {
	Gap g;
	for (int i = MAX(p_begin, 0); i < p_end && i < p_src.length(); i++) {
		const char32_t c = p_src[i];
		if (!is_ws(c)) {
			g.clean = false;
			continue;
		}
		g.ws = true;
		if (c == '\n') {
			g.newlines++;
		} else if (c == '\r' && !(i + 1 < p_end && p_src[i + 1] == '\n')) {
			g.newlines++;
		}
	}
	return g;
}

// ---- The output ----

// Builds the formatted text. White space is never written directly: a break, a soft space (which turns into a break when the next
// word would pass the margin) or an indent is requested, and written when the next piece of text arrives. That keeps trailing white
// space out, lets a later request raise an earlier one, and drops everything requested before the first piece.
class FormatWriter {
	const String &src;
	const LangFormatOptions &opt;

	int pending_breaks = 0; // Line breaks wanted before the next piece.
	int pending_level = 0;
	int pending_extra = 0; // Spaces of alignment after the indentation.
	bool pending_space = false;
	bool pending_soft = true; // The space may turn into a break at the margin.
	bool content_on_line = false;

public:
	String out;
	Vector<LangFormatAnchor> anchors;
	String eol = "\n";
	int col = 0;
	int wrap_level = 0; // Where a soft space that overflows continues.

	FormatWriter(const String &p_src, const LangFormatOptions &p_opt) :
			src(p_src), opt(p_opt) {}

	int indent_width(int p_level) const {
		int w = 0;
		for (int i = 0; i < opt.indent.length(); i++) {
			w += opt.indent[i] == '\t' ? opt.tab_width : 1;
		}
		return w * p_level;
	}

	// A line break before the next piece, with p_blank blank lines, then p_level levels of indentation and p_extra spaces. A request
	// at the start of the output is dropped; two requests make the larger of the two.
	void brk(int p_level, int p_blank = 0, int p_extra = 0) {
		pending_space = false;
		pending_breaks = MAX(pending_breaks, 1 + p_blank);
		pending_level = p_level;
		pending_extra = p_extra;
	}
	// A space before the next piece; soft ones wrap at the margin.
	void space(bool p_soft = true) {
		if (pending_breaks > 0) {
			return;
		}
		pending_space = true;
		pending_soft = p_soft;
	}
	// A request for a break withdrawn: what follows stays on the line.
	void cancel_break() {
		pending_breaks = 0;
		pending_space = false;
	}
	bool has_pending_break() const { return pending_breaks > 0; }

	void emit(int p_begin, int p_end) { _write(src.substr(p_begin, p_end - p_begin), p_begin); }
	// The text of the source with another spelling of the same length (a hex colour's case).
	void emit_as(int p_begin, const String &p_text) { _write(p_text, p_begin); }
	void lit(const String &p_text) { _write(p_text, -1); }

	// A comment as written, but with the lines after the first moved by as much as the first line moved: its indentation in the
	// text, p_old_indent, becomes the indentation the line has in the result. Blank lines stay empty.
	void emit_comment(int p_begin, int p_end) {
		const String text = src.substr(p_begin, p_end - p_begin);
		const int first_end = text.find_char('\n');
		if (first_end < 0) {
			_write(text, p_begin);
			return;
		}
		String old_indent;
		if (SourceText::only_space_before_on_line(src, p_begin)) {
			old_indent = SourceText::line_indent(src, p_begin);
		}
		_write(_without_cr(text.substr(0, first_end)), p_begin); // Flushes what is pending: the line's indentation is known after it.
		const int line_begin = out.rfind_char('\n') + 1;
		int indent_end = line_begin;
		while (indent_end < out.length() && (out[indent_end] == ' ' || out[indent_end] == '\t')) {
			indent_end++;
		}
		const String new_indent = out.substr(line_begin, indent_end - line_begin);
		int i = first_end;
		while (i < text.length()) {
			// The text at i is a line break, and the line follows it.
			const int next = text.find_char('\n', i + 1);
			const int line_end = next < 0 ? text.length() : next;
			int content = i + 1;
			if (text.substr(content, line_end - content).begins_with(old_indent)) {
				content += old_indent.length();
			}
			const String line = _without_cr(text.substr(content, line_end - content));
			out += eol;
			if (!line.strip_edges().is_empty()) {
				out += new_indent;
				LangFormatAnchor a;
				a.src = p_begin + content;
				a.out = out.length();
				a.length = line.length();
				anchors.push_back(a);
				out += line;
			}
			i = line_end;
		}
		col = _width(out.substr(out.rfind_char('\n') + 1));
		content_on_line = true;
	}

	// The text must end (nothing pending is written), with its final line break as asked.
	void finish() {
		pending_breaks = 0;
		pending_space = false;
	}

private:
	static String _without_cr(const String &p_text) {
		return p_text.ends_with("\r") ? p_text.substr(0, p_text.length() - 1) : p_text;
	}

	void _write(const String &p_text, int p_src) {
		if (p_text.is_empty()) {
			return;
		}
		int first_line = p_text.find_char('\n');
		first_line = first_line < 0 ? p_text.length() : first_line;
		_flush(first_line);
		if (p_src >= 0) {
			LangFormatAnchor a;
			a.src = p_src;
			a.out = out.length();
			a.length = p_text.length();
			anchors.push_back(a);
		}
		out += p_text;
		const int last_break = p_text.rfind_char('\n');
		if (last_break < 0) {
			col += _width(p_text);
		} else {
			col = _width(p_text.substr(last_break + 1));
		}
		content_on_line = true;
	}

	int _width(const String &p_text) const {
		int w = 0;
		for (int i = 0; i < p_text.length(); i++) {
			w += p_text[i] == '\t' ? opt.tab_width : 1;
		}
		return w;
	}

	void _flush(int p_upcoming) {
		if (out.is_empty()) {
			pending_breaks = 0;
			pending_space = false;
			return;
		}
		if (pending_space && pending_soft && opt.max_line_length > 0 && content_on_line && col + 1 + p_upcoming > opt.max_line_length) {
			pending_space = false;
			pending_breaks = 1;
			pending_level = wrap_level;
			pending_extra = 0;
		}
		if (pending_breaks > 0) {
			for (int i = 0; i < pending_breaks; i++) {
				out += eol;
			}
			out += opt.indent.repeat(pending_level);
			out += String(" ").repeat(pending_extra);
			col = indent_width(pending_level) + pending_extra;
			pending_breaks = 0;
			pending_extra = 0;
			content_on_line = false;
		} else if (pending_space) {
			out += " ";
			col++;
		}
		pending_space = false;
	}
};

String strip_space(const String &p_text, bool p_lower) {
	String s;
	for (int i = 0; i < p_text.length(); i++) {
		if (!is_ws(p_text[i])) {
			s += p_text[i];
		}
	}
	return p_lower ? s.to_lower() : s;
}

} // namespace

namespace {

// ---- CSS ----

// Lays the tokens of one style sheet (a .css file or the text of a <style> element) out through the writer, from p_level.
class CssFormatter {
	const String &src;
	const LangFormatOptions &opt;
	FormatWriter &w;
	const Vector<LangToken> &T;
	int n;
	int pos = 0;
	int region_begin;

	enum Context {
		CTX_PRELUDE,
		CTX_VALUE,
	};

public:
	String error;
	int error_offset = -1;

	CssFormatter(const String &p_src, const LangFormatOptions &p_opt, FormatWriter &p_writer, const Vector<LangToken> &p_tokens, int p_region_begin) :
			src(p_src), opt(p_opt), w(p_writer), T(p_tokens), n(p_tokens.size()), region_begin(p_region_begin) {}

	bool run(int p_level) {
		if (!_block(p_level, true)) {
			return false;
		}
		return error.is_empty();
	}

private:
	bool _is_punct(int p_i, char32_t p_c) const {
		return p_i >= 0 && p_i < n && T[p_i].kind == TOKEN_CSS_PUNCT && T[p_i].end - T[p_i].begin == 1 && src[T[p_i].begin] == p_c;
	}
	bool _is_open(int p_i) const {
		if (T[p_i].kind == TOKEN_CSS_PUNCT) {
			return _is_punct(p_i, '(') || _is_punct(p_i, '[');
		}
		if (T[p_i].kind == TOKEN_CSS_VALUE_FUNCTION || T[p_i].kind == TOKEN_CSS_SELECTOR_PSEUDO) {
			return src[T[p_i].end - 1] == '(';
		}
		return false;
	}
	bool _is_close(int p_i) const { return _is_punct(p_i, ')') || _is_punct(p_i, ']'); }

	Gap _gap_before(int p_i) const {
		return measure_gap(src, p_i > 0 ? T[p_i - 1].end : region_begin, T[p_i].begin);
	}

	bool _fail(int p_offset, const String &p_message) {
		if (error.is_empty()) {
			error = p_message;
			error_offset = p_offset;
		}
		return false;
	}

	void _emit_token(int p_i) {
		const LangToken &t = T[p_i];
		if (t.kind == TOKEN_CSS_COMMENT) {
			w.emit_comment(t.begin, t.end);
		} else if (t.kind == TOKEN_CSS_VALUE_URL && src.substr(t.begin, t.end - t.begin).to_lower().begins_with("url(") && src[t.end - 1] == ')') {
			// url( a.png ): the white space inside the parentheses goes, as Rider does.
			w.lit(src.substr(t.begin, 4) + src.substr(t.begin + 4, t.end - t.begin - 5).strip_edges() + ")");
		} else if (t.kind == TOKEN_CSS_VALUE_COLOR && opt.hex_case != HEX_CASE_KEEP) {
			const String text = src.substr(t.begin, t.end - t.begin);
			w.emit_as(t.begin, opt.hex_case == HEX_CASE_LOWER ? text.to_lower() : text.to_upper());
		} else {
			w.emit(t.begin, t.end);
		}
	}

	enum Sep {
		SEP_NONE,
		SEP_SPACE,
		SEP_BREAK_SAME,
		SEP_BREAK_CONT,
	};

	// The colon that follows a declaration's name: the only one of a declaration that is laid out (a value may hold JSON).
	int decl_colon = -1;
	// What the statement being laid out is, as far as its spacing goes (set by _tokens()).
	bool at_media = false; // `@media`: its conditions are laid out, range operators included.
	bool keep_spacing = false; // `@supports` and `@container`: the white space is as written, as Rider leaves it.
	bool grid_template = false; // grid-template*: no space is added after the colon.
	Vector<bool> selector_parens; // The parentheses open now: true for a pseudo-class's (`:is(.a,.b)`, which keeps its spacing).

	bool _is_range_op(int p_i) const {
		if (p_i < 0 || p_i >= n || T[p_i].end - T[p_i].begin != 1) {
			return false;
		}
		const char32_t c = src[T[p_i].begin];
		return c == '<' || c == '>' || c == '=';
	}

	// Is the colon at p_i one that is laid out: a declaration's own, or a media feature's inside parentheses.
	bool _spaced_colon(int p_i, Context p_context, int p_depth) const {
		return _is_punct(p_i, ':') && (p_context == CTX_VALUE ? p_i == decl_colon : p_depth > 0);
	}

	// What goes between two tokens of one statement.
	Sep _separator(int p_a, int p_b, Context p_context, int p_depth) const {
		const Gap g = _gap_before(p_b);
		if (p_context == CTX_PRELUDE && T[p_a].kind == TOKEN_CSS_AT_KEYWORD && _is_open(p_b)) {
			return SEP_SPACE; // `@media(min-width: 1px)` is `@media (min-width: 1px)`.
		}
		if (T[p_a].kind != TOKEN_CSS_COMMENT && T[p_b].kind != TOKEN_CSS_COMMENT && ((p_context == CTX_PRELUDE && keep_spacing) || (!selector_parens.is_empty() && selector_parens[selector_parens.size() - 1]))) {
			return g.ws ? SEP_SPACE : SEP_NONE;
		}
		if (p_context == CTX_PRELUDE && at_media && p_depth > 0 && (_is_range_op(p_a) != _is_range_op(p_b)) && !_is_open(p_a) && !_is_close(p_b)) {
			return SEP_SPACE; // `(width>=600px)` is `(width >= 600px)`.
		}
		if (p_context == CTX_VALUE && p_depth > 0 && !_is_open(p_a) && !_is_close(p_b) && T[p_a].kind != TOKEN_CSS_COMMENT && ((T[p_a].kind == TOKEN_CSS_OPERATOR && T[p_a].end - T[p_a].begin == 1 && (src[T[p_a].begin] == '*' || src[T[p_a].begin] == '/')) || (T[p_b].kind == TOKEN_CSS_OPERATOR && T[p_b].end - T[p_b].begin == 1 && (src[T[p_b].begin] == '*' || src[T[p_b].begin] == '/')))) {
			return SEP_SPACE; // calc(100%/3) is calc(100% / 3).
		}
		if (_is_open(p_a) && T[p_a].kind != TOKEN_CSS_COMMENT) {
			return SEP_NONE;
		}
		if (_is_close(p_b) || _is_punct(p_b, ',') || _spaced_colon(p_b, p_context, p_depth)) {
			return SEP_NONE;
		}
		if (_is_punct(p_a, ',')) {
			if (g.newlines > 0) {
				// A line break after a comma is kept, under the line's own start (Rider does not indent the continuation).
				return p_depth == 0 ? SEP_BREAK_SAME : SEP_BREAK_CONT;
			}
			return SEP_SPACE;
		}
		if (_spaced_colon(p_a, p_context, p_depth)) {
			return grid_template ? (g.ws ? SEP_SPACE : SEP_NONE) : SEP_SPACE;
		}
		if (T[p_b].kind == TOKEN_CSS_IMPORTANT) {
			return SEP_SPACE;
		}
		if (T[p_a].kind == TOKEN_CSS_SELECTOR_COMBINATOR || T[p_b].kind == TOKEN_CSS_SELECTOR_COMBINATOR) {
			return SEP_SPACE;
		}
		return g.ws ? SEP_SPACE : SEP_NONE;
	}

	// Tokens [p_from, p_to) of one statement: a prelude (selectors, an at-rule's condition) or a declaration.
	bool _tokens(int p_from, int p_to, int p_level, Context p_context) {
		int depth = 0;
		decl_colon = -1;
		at_media = false;
		keep_spacing = false;
		grid_template = false;
		selector_parens.clear();
		if (p_context == CTX_PRELUDE && p_from < p_to && T[p_from].kind == TOKEN_CSS_AT_KEYWORD) {
			const String at = src.substr(T[p_from].begin, T[p_from].end - T[p_from].begin).to_lower();
			at_media = at == "@media";
			keep_spacing = at == "@supports" || at == "@container";
		}
		if (p_context == CTX_VALUE && p_from < p_to) {
			grid_template = src.substr(T[p_from].begin, T[p_from].end - T[p_from].begin).to_lower().begins_with("grid-template");
		}
		if (p_context == CTX_VALUE) {
			int d = 0;
			for (int i = p_from; i < p_to; i++) {
				if (_is_open(i)) {
					d++;
				} else if (_is_close(i)) {
					d = MAX(d - 1, 0);
				} else if (d == 0 && _is_punct(i, ':')) {
					decl_colon = i;
					break;
				}
			}
		}
		for (int i = p_from; i < p_to; i++) {
			if (T[i].kind == TOKEN_CSS_INVALID) {
				return _fail(T[i].begin, "a string or url that is never closed");
			}
			if (i > p_from) {
				const Sep sep = _separator(i - 1, i, p_context, depth);
				switch (sep) {
					case SEP_NONE:
						break;
					case SEP_SPACE:
						w.space(false); // CSS is not wrapped at the margin: its line breaks are the ones written.
						break;
					case SEP_BREAK_SAME:
						w.brk(p_level);
						break;
					case SEP_BREAK_CONT:
						w.brk(p_level + 1);
						break;
				}
			}
			if (_is_close(i)) {
				depth = MAX(depth - 1, 0);
			}
			_emit_token(i);
			if (_is_close(i) && !selector_parens.is_empty()) {
				selector_parens.resize(selector_parens.size() - 1);
			}
			if (_is_open(i)) {
				depth++;
				selector_parens.push_back(p_context == CTX_PRELUDE && T[i].kind == TOKEN_CSS_SELECTOR_PSEUDO);
			}
		}
		return true;
	}

	// Where the statement that starts at p_from ends: the index of its `{` (rule), its `;` or the `}` that closes the block it is in,
	// or n. r_is_rule says which kind.
	int _statement_end(int p_from, bool &r_is_rule) const {
		r_is_rule = false;
		const bool custom = T[p_from].kind == TOKEN_CSS_CUSTOM_PROPERTY;
		int depth = 0;
		int braces = 0;
		for (int i = p_from; i < n; i++) {
			if (T[i].kind == TOKEN_CSS_COMMENT) {
				continue;
			}
			if (_is_open(i)) {
				depth++;
			} else if (_is_close(i)) {
				depth = MAX(depth - 1, 0);
			} else if (T[i].kind == TOKEN_CSS_PUNCT && depth == 0) {
				if (_is_punct(i, '{')) {
					if (!custom) {
						r_is_rule = true;
						return i;
					}
					braces++;
				} else if (_is_punct(i, '}')) {
					if (braces == 0) {
						return i;
					}
					braces--;
				} else if (_is_punct(i, ';') && braces == 0) {
					return i;
				}
			}
		}
		return n;
	}

	// The statements of a block, up to its `}` (not consumed) or the end.
	// The blank lines to keep between the `{` and the `}` of a block with nothing in it, which the caller puts before the `}`.
	int closing_blank = 0;

	// Does the statement before p_from (which is the `;` or `}` that ended it) start with the at-keyword p_name?
	bool _previous_statement_starts_with(int p_end, const char *p_name) const {
		int k = p_end - 1;
		while (k >= 0 && !(T[k].kind == TOKEN_CSS_PUNCT && T[k].end - T[k].begin == 1 && (src[T[k].begin] == ';' || src[T[k].begin] == '}' || src[T[k].begin] == '{'))) {
			k--;
		}
		k++;
		while (k < p_end && T[k].kind == TOKEN_CSS_COMMENT) {
			k++;
		}
		return k < p_end && T[k].kind == TOKEN_CSS_AT_KEYWORD && src.substr(T[k].begin, T[k].end - T[k].begin).to_lower() == p_name;
	}

	bool _block(int p_level, bool p_top, int p_open = -1, bool p_keyframes = false) {
		bool first = true;
		while (pos < n) {
			if (_is_punct(pos, '}')) {
				if (p_top) {
					return _fail(T[pos].begin, "a `}` with no `{`");
				}
				if (first && p_open >= 0) {
					const Gap inside = measure_gap(src, p_open + 1, T[pos].begin);
					closing_blank = inside.clean && inside.newlines > 1 ? MIN(inside.newlines - 1, opt.css_blank_lines_max) : 0;
				}
				return true;
			}
			if (_is_punct(pos, ';')) {
				// A semicolon with nothing before it: kept, on the line of what came before.
				w.cancel_break();
				_emit_token(pos);
				w.brk(p_level);
				pos++;
				continue;
			}
			const Gap g = pos > 0 ? _gap_before(pos) : measure_gap(src, region_begin, T[pos].begin);
			if (!g.clean) {
				return _fail(T[pos].begin, "text the scanner did not read");
			}
			const bool after_rule = pos > 0 && _is_punct(pos - 1, '}');
			int blank = g.newlines > 0 ? g.newlines - 1 : 0;
			blank = MIN(blank, opt.css_blank_lines_max);
			if (after_rule && !p_keyframes) {
				blank = MAX(blank, opt.css_blank_lines_between_rules_min);
			}
			bool is_rule = false;
			const int end = T[pos].kind == TOKEN_CSS_COMMENT ? pos : _statement_end(pos, is_rule);
			if (is_rule && !first && pos > 0 && _is_punct(pos - 1, ';') && !p_keyframes && (!p_top ? true : _previous_statement_starts_with(pos - 1, "@layer"))) {
				// A rule that follows a declaration (a nested rule), or an @layer statement: Rider's blank line around nested blocks.
				blank = MAX(blank, opt.css_blank_lines_between_rules_min);
			}
			if (first) {
				blank = 0;
			}

			if (T[pos].kind == TOKEN_CSS_COMMENT) {
				// A comment on the line of a rule's closing brace is the next thing's, on its own line: Rider moves it.
				const bool trailing = g.newlines == 0 && pos > 0 && !after_rule;
				if (trailing) {
					w.cancel_break();
					w.space(false);
				} else {
					w.brk(p_level, blank);
				}
				_emit_token(pos);
				w.brk(p_level);
				pos++;
				first = false;
				continue;
			}
			w.brk(p_level, blank);
			first = false;

			if (is_rule) {
				if (end > pos) {
					if (!_tokens(pos, end, p_level, CTX_PRELUDE)) {
						return false;
					}
					w.space(false);
				}
				w.lit("{");
				const bool keyframes = T[pos].kind == TOKEN_CSS_AT_KEYWORD && src.substr(T[pos].begin, T[pos].end - T[pos].begin).to_lower().ends_with("keyframes");
				pos = end + 1;
				closing_blank = 0;
				if (!_block(p_level + 1, false, T[end].begin, keyframes)) {
					return false;
				}
				if (pos >= n || !_is_punct(pos, '}')) {
					return _fail(T[end].begin, "a `{` that is never closed");
				}
				w.brk(p_level, closing_blank);
				closing_blank = 0;
				_emit_token(pos);
				pos++;
				// What follows a rule is on a line of its own, unless it is a comment on the same line (handled above).
				w.brk(p_level);
				continue;
			}
			// A declaration, or an at-rule that ends in `;`.
			if (!_tokens(pos, end, p_level, CTX_VALUE)) {
				return false;
			}
			pos = end;
			if (pos < n && _is_punct(pos, ';')) {
				if (end > 0 && _is_punct(end - 1, ':') && _gap_before(end).ws) {
					w.space(false); // `--x: ;` and `--x:;` are two different values.
				}
				_emit_token(pos);
				pos++;
			}
			w.brk(p_level);
		}
		if (!p_top) {
			return _fail(p_open, "a `{` that is never closed");
		}
		return true;
	}
};

} // namespace

namespace {

// ---- HTML ----

bool tag_in(const String &p_tag, const char *const *p_list) {
	for (int i = 0; p_list[i]; i++) {
		if (p_tag == p_list[i]) {
			return true;
		}
	}
	return false;
}

// Elements that are blocks by the user agent style sheet (and the ones that show nothing): a line break around one changes nothing
// on the page. Everything else, a component's tag included, is part of the line it stands in.
bool is_block_tag(const String &p_tag) {
	static const char *const tags[] = { "address", "article", "aside", "base", "blockquote", "body", "caption", "colgroup", "dd", "details", "dialog", "div", "dl", "dt", "fieldset", "figcaption", "figure", "footer", "form", "h1", "h2", "h3", "h4", "h5", "h6", "head", "header", "hgroup", "hr", "html", "legend", "li", "link", "main", "menu", "meta", "nav", "noscript", "ol", "optgroup", "option", "p", "pre", "script", "search", "section", "summary", "style", "table", "tbody", "td", "template", "tfoot", "th", "thead", "title", "tr", "ul", nullptr };
	return tag_in(p_tag, tags);
}

// The elements Rider lays out as part of their line (its "inline elements" list): the others are blocks to it.
bool is_rider_inline_tag(const String &p_tag) {
	static const char *const tags[] = { "a", "abbr", "acronym", "b", "basefont", "bdo", "big", "br", "cite", "code", "dfn", "em", "font", "i", "img", "input", "kbd", "label", "q", "s", "samp", "select", "small", "span", "strike", "strong", "sub", "sup", "textarea", "tt", "u", "var", "del", "ins", nullptr };
	return tag_in(p_tag, tags);
}

// Elements whose children are all elements: each goes on a line of its own.
bool is_structural_tag(const String &p_tag) {
	static const char *const tags[] = { "html", "head", "ul", "ol", "menu", "table", "thead", "tbody", "tfoot", "tr", "colgroup", "select", "optgroup", "datalist", "dl", nullptr };
	return tag_in(p_tag, tags);
}

// Elements whose text is white space sensitive: laid out as written, end tag and all.
bool is_preformatted_tag(const String &p_tag) {
	static const char *const tags[] = { "pre", "textarea", "listing", "xmp", "plaintext", nullptr };
	return tag_in(p_tag, tags);
}

class HtmlFormatter {
	const LangDocument &doc;
	const String &src;
	const HtmlSourceTree &tree;
	const LangFormatOptions &opt;
	FormatWriter &w;
	HashSet<String> no_indent;
	bool inline_risk = false; // The page makes something inline: no white space is added where there was none.
	bool text_risk = false; // The page keeps white space somewhere (white-space: pre, pre-wrap, pre-line, break-spaces): the text of an element that holds text is left as written.

	struct Item {
		enum Kind : uint8_t {
			TEXT,
			ELEMENT,
			COMMENT,
			DIRECTIVE,
		};
		Kind kind = TEXT;
		int node = -1;
		int begin = 0;
		int end = 0;
	};

public:
	String error;
	int error_offset = -1;

	HtmlFormatter(const LangDocument &p_doc, const LangFormatOptions &p_opt, FormatWriter &p_writer) :
			doc(p_doc), src(p_doc.get_text()), tree(p_doc.get_tree()), opt(p_opt), w(p_writer) {
		for (const String &t : opt.html_no_indent_children.split(",", false)) {
			no_indent.insert(t.strip_edges().to_lower());
		}
		const String lower = src.to_lower();
		int from = 0;
		while (true) {
			const int at = lower.find("display", from);
			if (at < 0) {
				break;
			}
			from = at + 7;
			int i = from;
			while (i < lower.length() && (is_ws(lower[i]) || lower[i] == ':')) {
				i++;
			}
			const String rest = lower.substr(i, 14);
			if (rest.begins_with("inline") || rest.begins_with("contents") || rest.begins_with("table-cell") || rest.begins_with("table-row") || rest.begins_with("flow")) {
				inline_risk = true;
				break;
			}
		}
		from = 0;
		while (true) {
			const int at = lower.find("white-space", from);
			if (at < 0) {
				break;
			}
			from = at + 11;
			int i = from;
			while (i < lower.length() && (is_ws(lower[i]) || lower[i] == ':')) {
				i++;
			}
			const String rest = lower.substr(i, 12);
			if (rest.begins_with("pre") || rest.begins_with("break-spaces")) {
				text_risk = true;
				break;
			}
		}
	}

	bool run() {
		if (!tree.stray_end_tags.is_empty()) {
			return _fail(tree.stray_end_tags[0].span.begin, "an end tag with no start tag: </" + tree.stray_end_tags[0].tag + ">");
		}
		Vector<Item> items;
		if (!_build_items(0, 0, src.length(), true, items)) {
			return false;
		}
		w.wrap_level = 0;
		_emit_children(items, 0, true, true);
		return error.is_empty();
	}

private:
	bool _fail(int p_offset, const String &p_message) {
		if (error.is_empty()) {
			error = p_message;
			error_offset = p_offset;
		}
		return false;
	}

	bool _is_block(const Item &p_item) const {
		if (p_item.kind == Item::DIRECTIVE) {
			return true;
		}
		return p_item.kind == Item::ELEMENT && is_block_tag(tree.nodes[p_item.node].tag);
	}

	// A start tag that ends in `/>` and has no end tag: written as a leaf, though HTML itself would read what follows it as its content.
	bool _is_self_closed(int p_node) const {
		const HtmlSourceNode &n = tree.nodes[p_node];
		if (!n.self_closing || n.end_tag_span.is_valid() || HtmlSourceTree::is_void_tag(n.tag)) {
			return false;
		}
		const int slash = n.start_tag_span.end - 2;
		for (const HtmlSourceNode::Attr &a : n.attributes) {
			if (a.span.end > slash) {
				return false; // The slash belongs to an unquoted value.
			}
		}
		return true;
	}

	bool _collect_items(int p_owner, Vector<Item> &r_items) {
		const HtmlSourceNode &n = tree.nodes[p_owner];
		for (int i = 0; i < n.children.size(); i++) {
			const HtmlSourceNode &c = tree.nodes[n.children[i]];
			Item item;
			item.node = n.children[i];
			item.begin = c.span.begin;
			item.end = c.span.end;
			switch (c.type) {
				case HtmlSourceNode::TEXT: {
					while (item.begin < item.end && is_ws(src[item.begin])) {
						item.begin++;
					}
					while (item.end > item.begin && is_ws(src[item.end - 1])) {
						item.end--;
					}
					if (item.begin == item.end) {
						continue;
					}
					item.kind = Item::TEXT;
				} break;
				case HtmlSourceNode::COMMENT:
					if (c.unterminated) {
						return _fail(c.span.begin, "a comment that is never closed");
					}
					item.kind = Item::COMMENT;
					break;
				case HtmlSourceNode::ELEMENT:
					item.kind = Item::ELEMENT;
					if (_is_self_closed(n.children[i])) {
						item.end = c.start_tag_span.end;
						r_items.push_back(item);
						if (!_collect_items(n.children[i], r_items)) {
							return false;
						}
						continue;
					}
					break;
				default:
					continue;
			}
			r_items.push_back(item);
		}
		return true;
	}

	// The things a container holds, in order, each with the extent that is not white space. Directives are not nodes of the tree: they
	// are found by position.
	bool _build_items(int p_node, int p_inner_begin, int p_inner_end, bool p_check_end, Vector<Item> &r_items) {
		if (!_collect_items(p_node, r_items)) {
			return false;
		}
		for (const SourceSpan &d : tree.directives) {
			if (d.begin < p_inner_begin || d.begin >= p_inner_end) {
				continue;
			}
			bool inside = false;
			for (const Item &item : r_items) {
				if (d.begin >= item.begin && d.begin < item.end) {
					inside = true;
					break;
				}
			}
			if (inside) {
				continue;
			}
			Item item;
			item.kind = Item::DIRECTIVE;
			item.begin = d.begin;
			item.end = d.end;
			r_items.push_back(item);
		}
		// Sorted by position (the directives came last).
		for (int i = 1; i < r_items.size(); i++) {
			for (int j = i; j > 0 && r_items[j].begin < r_items[j - 1].begin; j--) {
				SWAP(r_items.write[j], r_items.write[j - 1]);
			}
		}
		int prev_end = p_inner_begin;
		for (const Item &item : r_items) {
			if (item.begin < prev_end || !measure_gap(src, prev_end, item.begin).clean) {
				return _fail(item.begin, "text the scanner did not read");
			}
			prev_end = item.end;
		}
		if (p_check_end && !measure_gap(src, prev_end, p_inner_end).clean) {
			return _fail(prev_end, "text the scanner did not read");
		}
		return true;
	}

	// The separator between two neighbours: a break, a space or nothing, as the white space that was there and the page allow.
	void _separate(const Item &p_prev, const Item &p_next, bool p_structural, bool p_can_add, int p_level) {
		const Gap g = measure_gap(src, p_prev.end, p_next.begin);
		const int blank = MIN(MAX(g.newlines - 1, 0), opt.html_blank_lines_max);
		const bool edge = _is_block(p_prev) || _is_block(p_next) || (p_structural && (p_prev.kind != Item::TEXT || p_next.kind != Item::TEXT));
		if (edge) {
			// Where there was no white space, a line break is added only between two things that are not text, in a container that
			// is a block: the rest is part of a line, and a space there would show.
			if (g.ws || (p_can_add && !inline_risk && p_prev.kind != Item::TEXT && p_next.kind != Item::TEXT)) {
				w.brk(p_level, blank);
			}
		} else if (g.ws) {
			if (g.newlines > 0) {
				w.brk(p_level, blank);
			} else {
				w.space();
			}
		}
	}

	void _emit_children(const Vector<Item> &p_items, int p_level, bool p_structural, bool p_can_add) {
		for (int i = 0; i < p_items.size(); i++) {
			if (i > 0) {
				_separate(p_items[i - 1], p_items[i], p_structural, p_can_add, p_level);
			}
			const Item &item = p_items[i];
			switch (item.kind) {
				case Item::TEXT:
					_emit_text(item, p_level);
					break;
				case Item::ELEMENT:
					_emit_element(item.node, p_level);
					break;
				case Item::COMMENT:
					w.emit_comment(item.begin, item.end);
					break;
				default:
					w.emit(item.begin, item.end);
					break;
			}
		}
	}

	// Words on a line, a space between; the line breaks of the text kept, as Rider keeps them, and a line that would pass the margin
	// wrapped at a space. `{{ }}` stays one word.
	void _emit_text(const Item &p_item, int p_level) {
		int prev_end = -1;
		int i = p_item.begin;
		while (i < p_item.end) {
			while (i < p_item.end && is_ws(src[i])) {
				i++;
			}
			if (i >= p_item.end) {
				break;
			}
			const int begin = i;
			while (i < p_item.end && !is_ws(src[i])) {
				if (src[i] == '{' && i + 1 < p_item.end && src[i + 1] == '{') {
					const int close = src.find("}}", i + 2);
					if (close >= 0 && close + 2 <= p_item.end) {
						i = close + 2;
						continue;
					}
				}
				i++;
			}
			if (prev_end >= 0) {
				const Gap g = measure_gap(src, prev_end, begin);
				if (g.newlines > 0) {
					w.brk(p_level, MIN(g.newlines - 1, opt.html_blank_lines_max));
				} else {
					w.space();
				}
			}
			w.emit(begin, i);
			prev_end = i;
		}
	}

	// Set by _emit_start_tag(): the tag it wrote has a line break in it.
	bool last_tag_wrapped = false;

	void _emit_start_tag(int p_node, int p_level) {
		const HtmlSourceNode &n = tree.nodes[p_node];
		last_tag_wrapped = false;
		w.emit(n.start_tag_span.begin, n.name_span.end);
		const int gt = n.start_tag_span.end - 1;
		const int align = w.col + 1;
		// Attributes that start on a line of their own, one under the other, as Rider keeps them: two levels in, whatever the tag's length.
		const bool own_lines = !n.attributes.is_empty() && measure_gap(src, n.name_span.end, n.attributes[0].name_span.begin).newlines > 0;
		bool slash = n.self_closing;
		int prev_end = n.name_span.end;
		for (int i = 0; i < n.attributes.size(); i++) {
			const HtmlSourceNode::Attr &a = n.attributes[i];
			if (a.unterminated) {
				_fail(a.span.begin, "an attribute value that is never closed");
				return;
			}
			if (a.span.end > gt - 1) {
				slash = false; // The slash is part of an unquoted value.
			}
			int value_begin = -1;
			int value_end = -1;
			if (a.has_value) {
				value_begin = a.value_span.begin - (a.quote ? 1 : 0);
				value_end = a.value_span.end + (a.quote ? 1 : 0);
			}
			const int end = a.has_value ? value_end : a.name_span.end;
			int first_line = end - a.name_span.begin;
			const int line_break = src.find_char('\n', a.name_span.begin);
			if (line_break >= 0 && line_break < end) {
				first_line = line_break - a.name_span.begin;
			}
			const Gap g = measure_gap(src, prev_end, a.name_span.begin);
			if (i == 0) {
				if (own_lines) {
					w.brk(p_level + 2);
					last_tag_wrapped = true;
				} else {
					w.space(false);
				}
			} else {
				const int closing = (i == n.attributes.size() - 1) ? (slash ? 2 : 1) : 0;
				const bool too_long = opt.max_line_length > 0 && w.col + 1 + first_line + closing > opt.max_line_length;
				if (g.newlines > 0 || too_long) {
					if (own_lines) {
						w.brk(p_level + 2);
					} else {
						w.brk(p_level, 0, MAX(align - w.indent_width(p_level), 0));
					}
					last_tag_wrapped = true;
				} else {
					w.space(false);
				}
			}
			w.emit(a.name_span.begin, a.name_span.end);
			if (a.has_value) {
				w.lit("=");
				w.emit(value_begin, value_end);
			}
			prev_end = end;
		}
		// What is left between the last attribute and the `>` is white space and the slash.
		for (int i = prev_end; i < gt; i++) {
			if (!is_ws(src[i]) && src[i] != '/') {
				_fail(i, "unexpected text in a tag");
				return;
			}
		}
		if (!slash && src[gt] != '>') {
			_fail(gt, "a tag that is never closed");
			return;
		}
		w.lit(slash ? "/>" : ">");
	}

	void _emit_end_tag(int p_node) {
		const HtmlSourceNode &n = tree.nodes[p_node];
		if (!n.end_tag_span.is_valid()) {
			return;
		}
		int i = n.end_tag_span.begin + 2;
		const int name_begin = i;
		while (i < n.end_tag_span.end && !is_ws(src[i]) && src[i] != '>') {
			i++;
		}
		w.lit("</");
		w.emit(name_begin, i);
		w.lit(">");
	}

	bool _has_text_child(int p_node) const {
		for (int c : tree.nodes[p_node].children) {
			if (tree.nodes[c].type == HtmlSourceNode::TEXT) {
				return true;
			}
		}
		return false;
	}

	bool _find_style_region(int p_node, int &r_region) const {
		const Vector<LangRegion> &regions = doc.get_regions();
		for (int i = 0; i < regions.size(); i++) {
			// The region's node is the style element's text.
			if (regions[i].kind == REGION_CSS_SHEET && regions[i].node >= 0 && tree.nodes[regions[i].node].parent == p_node) {
				r_region = i;
				return true;
			}
		}
		return false;
	}

	void _emit_style(int p_node, int p_level, int p_child_level) {
		int region = -1;
		if (!_find_style_region(p_node, region)) {
			return;
		}
		Vector<LangToken> tokens;
		for (const LangToken &t : doc.get_tokens()) {
			if (t.region == region) {
				tokens.push_back(t);
			}
		}
		if (!tokens.is_empty()) {
			w.brk(p_child_level);
			CssFormatter css(src, opt, w, tokens, doc.get_regions()[region].range.begin);
			if (!css.run(p_child_level)) {
				_fail(css.error_offset, css.error);
				return;
			}
			w.brk(p_level);
		}
		_emit_end_tag(p_node);
	}

	void _emit_script(int p_node, int p_level) {
		const HtmlSourceNode &n = tree.nodes[p_node];
		const int inner_begin = n.start_tag_span.end;
		const int inner_end = n.end_tag_span.is_valid() ? n.end_tag_span.begin : n.span.end;
		int first = inner_begin;
		while (first < inner_end && is_ws(src[first])) {
			first++;
		}
		int last = inner_end;
		while (last > first && is_ws(src[last - 1])) {
			last--;
		}
		if (first < last) {
			const Gap lead = measure_gap(src, inner_begin, first);
			const String code = src.substr(first, last - first);
			// Text that holds a template literal or a line continued with a backslash is meaningful in its white space.
			const bool white_space_matters = code.contains_char('`') || code.contains("\\\n");
			if (lead.newlines > 0 && !white_space_matters) {
				// As Rider lays the code out under its tag: the block moves as a whole, one level in, and its own indentation is kept
				// relative to its first line. (Rider also formats JavaScript, which the engine does not: the lines stay as written.)
				w.brk(p_level + 1);
				w.emit_comment(first, last);
			} else if (lead.newlines > 0) {
				// The text keeps its own indentation: it is code the engine reads as written.
				const int line_start = src.rfind_char('\n', first) + 1;
				w.brk(0);
				w.emit(MAX(line_start, inner_begin), last);
			} else {
				if (lead.ws) {
					w.space(false);
				}
				w.emit(first, last);
			}
			const Gap trail = measure_gap(src, last, inner_end);
			if (trail.newlines > 0) {
				w.brk(p_level);
			} else if (trail.ws) {
				w.space(false);
			}
		}
		_emit_end_tag(p_node);
	}

	void _emit_element(int p_node, int p_level) {
		if (!error.is_empty()) {
			return;
		}
		const HtmlSourceNode &n = tree.nodes[p_node];
		if (n.start_tag_unterminated) {
			_fail(n.start_tag_span.begin, "a tag that is never closed");
			return;
		}
		const int saved_wrap = w.wrap_level;
		_emit_start_tag(p_node, p_level);
		if (!error.is_empty() || HtmlSourceTree::is_void_tag(n.tag) || _is_self_closed(p_node)) {
			return;
		}
		const bool has_end = n.end_tag_span.is_valid();
		const int inner_begin = n.start_tag_span.end;
		const int inner_end = has_end ? n.end_tag_span.begin : n.span.end;
		const bool no_indent_here = no_indent.has(n.tag);
		const int child_level = p_level + (no_indent_here ? 0 : 1);

		if (is_preformatted_tag(n.tag) || (text_risk && !is_structural_tag(n.tag) && n.tag != "body" && _has_text_child(p_node))) {
			w.emit(inner_begin, inner_end);
			_emit_end_tag(p_node);
			return;
		}
		if (n.tag == "script") {
			_emit_script(p_node, p_level);
			return;
		}
		if (n.tag == "style") {
			_emit_style(p_node, p_level, child_level);
			return;
		}

		Vector<Item> items;
		if (!_build_items(p_node, inner_begin, inner_end, has_end, items)) {
			return;
		}
		const bool block_container = is_block_tag(n.tag);
		if (items.is_empty()) {
			if (has_end) {
				if (measure_gap(src, inner_begin, inner_end).ws && !block_container) {
					w.space(false);
				}
				_emit_end_tag(p_node);
			}
			return;
		}
		const bool structural = is_structural_tag(n.tag);
		bool has_block_child = false;
		for (const Item &item : items) {
			if (_is_block(item)) {
				has_block_child = true;
				break;
			}
		}
		const Gap start_gap = measure_gap(src, inner_begin, items[0].begin);
		const Gap end_gap = has_end ? measure_gap(src, items[items.size() - 1].end, inner_end) : Gap();
		const bool wrapped_block = last_tag_wrapped && !is_rider_inline_tag(n.tag);
		// A block whose start tag is wrapped has its end tag on a line of its own: that break is the layout's, not the text's.
		const bool expanded = ((has_block_child || structural) && (block_container || structural)) || start_gap.newlines > 0 || (end_gap.newlines > 0 && !wrapped_block);

		w.wrap_level = child_level;
		if (expanded) {
			w.brk(child_level);
		} else if (start_gap.ws && !block_container) {
			w.space();
		}
		_emit_children(items, child_level, structural, block_container || structural);
		if (has_end) {
			if (expanded || wrapped_block) {
				w.brk(p_level);
			} else if (end_gap.ws && !block_container) {
				w.space();
			}
			_emit_end_tag(p_node);
		}
		w.wrap_level = saved_wrap;
	}
};

} // namespace

// ---- The result ----

int LangFormatResult::map_offset(int p_offset) const {
	// With line ranges the text outside the pieces is as it was, moved by what the pieces before it grew by.
	int shift_before = 0;
	const LangFormatPiece *inside = nullptr;
	for (const LangFormatPiece &piece : pieces) {
		if (p_offset < piece.src_begin) {
			return p_offset + shift_before;
		}
		if (p_offset < piece.src_end) {
			inside = &piece;
			break;
		}
		shift_before = piece.text_end - piece.src_end;
	}
	if (!pieces.is_empty() && !inside) {
		return p_offset + shift_before;
	}
	if (anchors.is_empty()) {
		return inside ? inside->text_begin : 0;
	}
	// The last anchor that starts at or before the offset.
	int lo = 0;
	int hi = anchors.size() - 1;
	int found = -1;
	while (lo <= hi) {
		const int mid = (lo + hi) / 2;
		if (anchors[mid].src <= p_offset) {
			found = mid;
			lo = mid + 1;
		} else {
			hi = mid - 1;
		}
	}
	int out = 0;
	if (found < 0) {
		out = anchors[0].out;
	} else {
		const LangFormatAnchor &a = anchors[found];
		if (p_offset <= a.src + a.length) {
			out = a.out + (p_offset - a.src);
		} else if (found + 1 < anchors.size() && gap_breaks.has(found)) {
			out = anchors[found + 1].out;
		} else {
			out = a.out + a.length;
		}
	}
	if (inside) {
		return CLAMP(out, inside->text_begin, inside->text_end);
	}
	return out;
}

namespace {

struct Vector2iSort {
	bool operator()(const Vector2i &p_a, const Vector2i &p_b) const { return p_a.x < p_b.x || (p_a.x == p_b.x && p_a.y < p_b.y); }
};

int leading_columns(const String &p_text, int p_line_begin, const LangFormatOptions &p_options) {
	int w = 0;
	for (int i = p_line_begin; i < p_text.length(); i++) {
		if (p_text[i] == ' ') {
			w++;
		} else if (p_text[i] == '\t') {
			w += p_options.tab_width;
		} else {
			break;
		}
	}
	return w;
}

bool blank_line(const String &p_text, int p_line_begin) {
	for (int i = p_line_begin; i < p_text.length() && p_text[i] != '\n'; i++) {
		if (p_text[i] != ' ' && p_text[i] != '\t' && p_text[i] != '\r') {
			return false;
		}
	}
	return true;
}

// How many columns the lines of a piece move: the line that holds the piece (the nearest line above it in the layout that is less
// indented than the piece's first line) is at some column in the layout and at another in the text, and the piece follows the text.
int _range_indent_shift(const String &p_src, const String &p_out, const Vector<LangFormatAnchor> &p_anchors, int p_first_anchor, int p_out_begin, const LangFormatOptions &p_options) {
	const int first_line = SourceText::line_start(p_out, p_out_begin);
	const int first_width = leading_columns(p_out, first_line, p_options);
	int line = first_line;
	while (line > 0) {
		// The line above: its start.
		const int above = SourceText::line_start(p_out, line - 1);
		line = above;
		if (blank_line(p_out, above)) {
			continue;
		}
		if (leading_columns(p_out, above, p_options) >= first_width) {
			continue;
		}
		// The holder. Its first anchor gives the same line in the text.
		int line_end = p_out.find_char('\n', above);
		line_end = line_end < 0 ? p_out.length() : line_end;
		for (int i = p_first_anchor - 1; i >= 0; i--) {
			const LangFormatAnchor &a = p_anchors[i];
			if (a.out >= above && a.out < line_end) {
				const int src_line = SourceText::line_start(p_src, a.src);
				return leading_columns(p_src, src_line, p_options) - leading_columns(p_out, above, p_options);
			}
			if (a.out < above) {
				break;
			}
		}
		return 0;
	}
	return 0;
}

String make_indent(int p_columns, const LangFormatOptions &p_options) {
	p_columns = MAX(p_columns, 0);
	if (p_options.indent.contains("\t") && p_options.tab_width > 0) {
		return String("\t").repeat(p_columns / p_options.tab_width) + String(" ").repeat(p_columns % p_options.tab_width);
	}
	return String(" ").repeat(p_columns);
}

// The text of a piece with the indentation of its lines moved by p_shift columns (the first line's only when the piece starts a
// line), and the piece's anchors, with their out offsets relative to the new text.
String _shift_indentation(const String &p_text, bool p_first_line_starts, int p_shift, const LangFormatOptions &p_options, const Vector<LangFormatAnchor> &p_anchors, int p_first, int p_last, int p_out_begin, Vector<LangFormatAnchor> &r_anchors) {
	String result;
	int moved = 0; // How much the text so far grew against p_text.
	int line_begin = 0;
	int next_anchor = p_first;
	while (line_begin <= p_text.length()) {
		int line_end = p_text.find_char('\n', line_begin);
		const bool last_line = line_end < 0;
		line_end = last_line ? p_text.length() : line_end;
		int content = line_begin;
		while (content < line_end && (p_text[content] == ' ' || p_text[content] == '\t')) {
			content++;
		}
		const bool shifted = p_shift != 0 && (line_begin > 0 || p_first_line_starts) && content < line_end;
		String indent = p_text.substr(line_begin, content - line_begin);
		if (shifted) {
			indent = make_indent(leading_columns(p_text, line_begin, p_options) + p_shift, p_options);
		}
		result += indent;
		const int grow = indent.length() - (content - line_begin);
		// The anchors on this line move by what the earlier lines grew, and by this one's growth when they are past the indentation.
		while (next_anchor <= p_last && p_anchors[next_anchor].out - p_out_begin < (last_line ? p_text.length() + 1 : line_end + 1)) {
			LangFormatAnchor a = p_anchors[next_anchor];
			const int at = a.out - p_out_begin;
			a.out = at + moved + (at >= content ? grow : 0);
			r_anchors.push_back(a);
			next_anchor++;
		}
		moved += grow;
		result += p_text.substr(content, line_end - content);
		if (last_line) {
			break;
		}
		result += "\n";
		line_begin = line_end + 1;
	}
	return result;
}

} // namespace

LangFormatResult lang_format(const LangDocument &p_doc, const LangFormatOptions &p_options, const Vector<Vector2i> &p_line_ranges) {
	LangFormatResult result;
	const String &src = p_doc.get_text();
	if (p_doc.get_file_kind() != FILE_HTML && p_doc.get_file_kind() != FILE_CSS) {
		result.error = ERR_UNAVAILABLE;
		result.message = "only .html, .htm and .css files can be formatted";
		return result;
	}

	LangFormatOptions options = p_options;
	if (options.eol.is_empty()) {
		options.eol = SourceText::detect_eol(src);
	}
	FormatWriter writer(src, options);
	writer.eol = options.eol;

	String error;
	int error_offset = -1;
	if (p_doc.get_file_kind() == FILE_HTML) {
		HtmlFormatter html(p_doc, options, writer);
		if (!html.run()) {
			error = html.error;
			error_offset = html.error_offset;
		}
	} else {
		Vector<LangToken> tokens;
		for (const LangToken &t : p_doc.get_tokens()) {
			if (t.region == 0) {
				tokens.push_back(t);
			}
		}
		CssFormatter css(src, options, writer, tokens, 0);
		if (!css.run(0)) {
			error = css.error;
			error_offset = css.error_offset;
		}
	}
	if (!error.is_empty()) {
		result.error = ERR_PARSE_ERROR;
		result.message = "cannot format: " + error;
		result.line = p_doc.get_lines().position_at(CLAMP(error_offset, 0, src.length())).line + 1;
		return result;
	}

	writer.finish();
	String out = writer.out;
	bool final_newline = src.length() > 0 && (src[src.length() - 1] == '\n' || src[src.length() - 1] == '\r');
	if (options.final_newline == 0) {
		final_newline = false;
	} else if (options.final_newline == 1) {
		final_newline = true;
	}
	if (final_newline && !out.is_empty()) {
		out += options.eol;
	}

	// Only white space (and a hex colour's case) may differ from what was read.
	const bool lower = options.hex_case != HEX_CASE_KEEP;
	const String before = strip_space(src, lower);
	const String after = strip_space(out, lower);
	if (before != after) {
		int at = 0;
		while (at < before.length() && at < after.length() && before[at] == after[at]) {
			at++;
		}
		result.error = ERR_BUG;
		result.message = vformat("cannot format: the result would not read the same, so the file was left as it is (it differs at `%s` against `%s`)", before.substr(MAX(at - 10, 0), 30), after.substr(MAX(at - 10, 0), 30));
		return result;
	}

	result.anchors = writer.anchors;
	for (int i = 0; i + 1 < result.anchors.size(); i++) {
		const LangFormatAnchor &a = result.anchors[i];
		if (measure_gap(src, a.src + a.length, result.anchors[i + 1].src).newlines > 0) {
			result.gap_breaks.insert(i);
		}
	}

	if (p_line_ranges.is_empty()) {
		result.text = out;
		result.changed = out != src;
		return result;
	}

	// Only the lines asked for. Each range is laid out by itself: the pieces between the first and last anchor on its lines are replaced
	// by what the whole file's layout made of them, and everything else stays as it was. The indentation is Rider's: the lines of a
	// piece sit under the line of the element or rule that holds them as that line is in the text now, not as the whole file would
	// have it (a misindented parent keeps its children relative to it).
	const LineIndex &lines = p_doc.get_lines();
	Vector<Vector2i> ranges;
	for (const Vector2i &r : p_line_ranges) {
		ranges.push_back(Vector2i(CLAMP(MIN(r.x, r.y) - 1, 0, lines.get_line_count() - 1), CLAMP(MAX(r.x, r.y) - 1, 0, lines.get_line_count() - 1)));
	}
	ranges.sort_custom<Vector2iSort>();
	Vector<Vector2i> merged_ranges; // Overlapping or touching ranges are one.
	for (const Vector2i &r : ranges) {
		if (!merged_ranges.is_empty() && r.x <= merged_ranges[merged_ranges.size() - 1].y + 1) {
			merged_ranges.write[merged_ranges.size() - 1].y = MAX(merged_ranges[merged_ranges.size() - 1].y, r.y);
		} else {
			merged_ranges.push_back(r);
		}
	}

	Vector<LangFormatPiece> pieces;
	Vector<LangFormatAnchor> piece_anchors;
	Vector<int> piece_first_anchor; // Where the anchors of each piece start in piece_anchors.
	for (const Vector2i &r : merged_ranges) {
		const int range_begin = lines.get_line_start(r.x);
		const int range_end = lines.get_line_end(r.y, src);
		int first = -1;
		int last = -1;
		for (int i = 0; i < result.anchors.size(); i++) {
			const LangFormatAnchor &a = result.anchors[i];
			if (a.src >= range_begin && a.src + a.length <= range_end) {
				if (first < 0) {
					first = i;
				}
				last = i;
			}
		}
		if (first < 0) {
			continue;
		}
		const LangFormatAnchor &fa = result.anchors[first];
		const LangFormatAnchor &la = result.anchors[last];
		int src_begin = fa.src;
		if (SourceText::only_space_before_on_line(src, src_begin)) {
			src_begin = SourceText::line_start(src, src_begin);
		}
		int out_begin = fa.out;
		const bool at_line_start = SourceText::only_space_before_on_line(out, out_begin);
		if (at_line_start) {
			out_begin = SourceText::line_start(out, out_begin);
		}
		const int src_end = la.src + la.length;
		const int out_end = la.out + la.length;
		if (!pieces.is_empty() && src_begin < pieces[pieces.size() - 1].src_end) {
			continue; // Reached into the previous piece: it is already laid out.
		}

		// The indentation of the line the piece starts on is moved by as much as its holder's line is in the text against the layout.
		const int shift = _range_indent_shift(src, out, result.anchors, first, out_begin, options);
		// In a style sheet the white space before the piece is Rider's too: a rule gets its blank line before it as well as after.
		bool starts_line = at_line_start;
		if (p_doc.get_file_kind() == FILE_CSS && at_line_start && first > 0) {
			const LangFormatAnchor &previous = result.anchors[first - 1];
			const int previous_end = previous.src + previous.length;
			if (previous_end >= (pieces.is_empty() ? 0 : pieces[pieces.size() - 1].src_end) && previous_end <= src_begin && measure_gap(src, previous_end, src_begin).clean) {
				src_begin = previous_end;
				out_begin = previous.out + previous.length;
				starts_line = false;
			}
		}
		LangFormatPiece piece;
		piece.src_begin = src_begin;
		piece.src_end = src_end;
		piece_first_anchor.push_back(piece_anchors.size());
		String text = out.substr(out_begin, out_end - out_begin);
		piece.text = _shift_indentation(text, starts_line, shift, options, result.anchors, first, last, out_begin, piece_anchors);
		pieces.push_back(piece);
	}
	piece_first_anchor.push_back(piece_anchors.size());
	if (pieces.is_empty()) {
		result.text = src;
		result.anchors.clear();
		return result;
	}

	// The text: the source with each piece replaced; and where each piece's text begins in it.
	String text;
	int cursor = 0;
	for (int i = 0; i < pieces.size(); i++) {
		LangFormatPiece &piece = pieces.write[i];
		text += src.substr(cursor, piece.src_begin - cursor);
		piece.text_begin = text.length();
		text += piece.text;
		piece.text_end = text.length();
		for (int k = piece_first_anchor[i]; k < piece_first_anchor[i + 1]; k++) {
			piece_anchors.write[k].out += piece.text_begin; // The anchors' out offsets are relative to their piece's text so far.
		}
		cursor = piece.src_end;
	}
	text += src.substr(cursor);
	result.text = text;
	result.changed = text != src;
	result.pieces = pieces;
	result.anchors = piece_anchors;
	result.gap_breaks.clear();
	for (int i = 0; i + 1 < result.anchors.size(); i++) {
		const LangFormatAnchor &a = result.anchors[i];
		if (measure_gap(src, a.src + a.length, result.anchors[i + 1].src).newlines > 0) {
			result.gap_breaks.insert(i);
		}
	}
	return result;
}

// ---- .editorconfig ----

namespace {

void expand_braces(const String &p_pattern, Vector<String> &r_out) {
	const int open = p_pattern.find_char('{');
	if (open < 0) {
		r_out.push_back(p_pattern);
		return;
	}
	int depth = 0;
	int close = -1;
	Vector<int> commas;
	for (int i = open; i < p_pattern.length(); i++) {
		if (p_pattern[i] == '{') {
			depth++;
		} else if (p_pattern[i] == '}') {
			depth--;
			if (depth == 0) {
				close = i;
				break;
			}
		} else if (p_pattern[i] == ',' && depth == 1) {
			commas.push_back(i);
		}
	}
	if (close < 0) {
		r_out.push_back(p_pattern);
		return;
	}
	const String head = p_pattern.substr(0, open);
	const String tail = p_pattern.substr(close + 1);
	int from = open + 1;
	commas.push_back(close);
	for (int c : commas) {
		expand_braces(head + p_pattern.substr(from, c - from) + tail, r_out);
		from = c + 1;
	}
}

bool glob_match(const String &p_pattern, int p_pi, const String &p_text, int p_ti) {
	while (p_pi < p_pattern.length()) {
		const char32_t c = p_pattern[p_pi];
		if (c == '*') {
			const bool deep = p_pi + 1 < p_pattern.length() && p_pattern[p_pi + 1] == '*';
			const int next = p_pi + (deep ? 2 : 1);
			for (int t = p_ti; t <= p_text.length(); t++) {
				if (glob_match(p_pattern, next, p_text, t)) {
					return true;
				}
				if (t < p_text.length() && p_text[t] == '/' && !deep) {
					break;
				}
			}
			return false;
		}
		if (p_ti >= p_text.length()) {
			return false;
		}
		if (c == '?') {
			if (p_text[p_ti] == '/') {
				return false;
			}
		} else if (c == '[') {
			const int close = p_pattern.find_char(']', p_pi + 1);
			if (close < 0) {
				return false;
			}
			String set = p_pattern.substr(p_pi + 1, close - p_pi - 1);
			bool negate = false;
			if (set.begins_with("!")) {
				negate = true;
				set = set.substr(1);
			}
			bool in_set = false;
			for (int i = 0; i < set.length(); i++) {
				if (i + 2 < set.length() && set[i + 1] == '-') {
					in_set = in_set || (p_text[p_ti] >= set[i] && p_text[p_ti] <= set[i + 2]);
					i += 2;
				} else {
					in_set = in_set || set[i] == p_text[p_ti];
				}
			}
			if (in_set == negate) {
				return false;
			}
			p_pi = close;
		} else if (c != p_text[p_ti]) {
			return false;
		}
		p_pi++;
		p_ti++;
	}
	return p_ti == p_text.length();
}

// Does an .editorconfig section header match a file: a pattern with a slash is anchored to the file's folder, one without matches
// the name anywhere below it.
bool section_matches(const String &p_header, const String &p_relative_path) {
	Vector<String> patterns;
	expand_braces(p_header, patterns);
	for (String pattern : patterns) {
		if (pattern.contains("/")) {
			if (pattern.begins_with("/")) {
				pattern = pattern.substr(1);
			}
			if (glob_match(pattern, 0, p_relative_path, 0)) {
				return true;
			}
		} else if (glob_match(pattern, 0, p_relative_path.get_file(), 0)) {
			return true;
		}
	}
	return false;
}

} // namespace

String lang_format_editorconfig_keys() {
	return "indent_style = tab | space\n"
		   "indent_size = <n> | tab\n"
		   "tab_width = <n>\n"
		   "max_line_length = <n> | off (where text and attributes wrap)\n"
		   "end_of_line = lf | crlf\n"
		   "insert_final_newline = true | false\n"
		   "html_blank_lines_max = <n> (blank lines kept between things in HTML, default 2)\n"
		   "css_blank_lines_max = <n> (blank lines kept between things in CSS, default 2)\n"
		   "css_blank_lines_between_rules_min = <n> (blank lines added after a rule, default 1)\n"
		   "html_do_not_indent_children_of = <tag list> (default html, body, thead, tbody, tfoot)\n"
		   "css_hex_color_case = keep | lower | upper (default keep)\n";
}

LangFormatOptions lang_format_options_for_path(const String &p_path, const LangFormatOptions &p_defaults) {
	LangFormatOptions options = p_defaults;
	String path = p_path;
	if (ProjectSettings::get_singleton() && (path.begins_with("res://") || path.begins_with("user://"))) {
		path = ProjectSettings::get_singleton()->globalize_path(path);
	}
	path = path.simplify_path();

	// The .editorconfig files from the nearest folder up to the first with `root = true`.
	Vector<String> files;
	String dir = path.get_base_dir();
	while (true) {
		const String candidate = dir.path_join(".editorconfig");
		if (FileAccess::exists(candidate)) {
			files.push_back(candidate);
			const String text = FileAccess::get_file_as_string(candidate);
			bool root = false;
			for (const String &raw : text.split("\n")) {
				const String line = raw.strip_edges();
				if (line.begins_with("[")) {
					break;
				}
				const int eq = line.find_char('=');
				if (eq > 0 && line.substr(0, eq).strip_edges().to_lower() == "root" && line.substr(eq + 1).strip_edges().to_lower() == "true") {
					root = true;
				}
			}
			if (root) {
				break;
			}
		}
		const String parent = dir.get_base_dir();
		if (parent == dir || parent.is_empty()) {
			break;
		}
		dir = parent;
	}

	// Farthest first, so the nearest file has the last word.
	HashMap<String, String> values;
	for (int f = files.size() - 1; f >= 0; f--) {
		const String config_dir = files[f].get_base_dir();
		String relative = path;
		if (path.begins_with(config_dir)) {
			relative = path.substr(config_dir.length());
			if (relative.begins_with("/")) {
				relative = relative.substr(1);
			}
		}
		bool in_match = false;
		for (const String &raw : FileAccess::get_file_as_string(files[f]).split("\n")) {
			const String line = raw.strip_edges();
			if (line.is_empty() || line.begins_with("#") || line.begins_with(";")) {
				continue;
			}
			if (line.begins_with("[") && line.ends_with("]")) {
				in_match = section_matches(line.substr(1, line.length() - 2), relative);
				continue;
			}
			const int eq = line.find_char('=');
			if (in_match && eq > 0) {
				values[line.substr(0, eq).strip_edges().to_lower()] = line.substr(eq + 1).strip_edges().to_lower();
			}
		}
	}

	String style;
	int size = -1;
	int tab_width = -1;
	for (const KeyValue<String, String> &kv : values) {
		if (kv.key == "indent_style") {
			style = kv.value;
		} else if (kv.key == "indent_size") {
			size = kv.value == "tab" ? -2 : kv.value.to_int();
		} else if (kv.key == "tab_width") {
			tab_width = kv.value.to_int();
		} else {
			lang_format_set_option(options, kv.key, kv.value);
		}
	}
	if (tab_width > 0) {
		options.tab_width = tab_width;
	} else if (size > 0) {
		options.tab_width = size;
	}
	if (style == "tab") {
		options.indent = "\t";
	} else if (style == "space" || (size > 0 && options.indent != "\t")) {
		const int width = size > 0 ? size : (options.indent == "\t" ? options.tab_width : options.indent.length());
		options.indent = String(" ").repeat(MAX(width, 1));
	}
	return options;
}

bool lang_format_set_option(LangFormatOptions &r_options, const String &p_key, const String &p_value) {
	if (p_key == "max_line_length") {
		r_options.max_line_length = p_value == "off" ? 0 : MAX(p_value.to_int(), 0);
	} else if (p_key == "end_of_line") {
		r_options.eol = p_value == "crlf" ? "\r\n" : (p_value == "lf" ? "\n" : r_options.eol);
	} else if (p_key == "insert_final_newline") {
		r_options.final_newline = p_value == "true" ? 1 : 0;
	} else if (p_key == "html_blank_lines_max") {
		r_options.html_blank_lines_max = CLAMP(p_value.to_int(), 0, 20);
	} else if (p_key == "css_blank_lines_max") {
		r_options.css_blank_lines_max = CLAMP(p_value.to_int(), 0, 20);
	} else if (p_key == "css_blank_lines_between_rules_min") {
		r_options.css_blank_lines_between_rules_min = CLAMP(p_value.to_int(), 0, 20);
	} else if (p_key == "html_do_not_indent_children_of") {
		r_options.html_no_indent_children = p_value;
	} else if (p_key == "css_hex_color_case") {
		r_options.hex_case = p_value == "lower" ? HEX_CASE_LOWER : (p_value == "upper" ? HEX_CASE_UPPER : HEX_CASE_KEEP);
	} else {
		return false;
	}
	return true;
}

} // namespace HtmlUI
