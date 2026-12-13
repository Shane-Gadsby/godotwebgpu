/**************************************************************************/
/*  lang_format_internal.h                                                */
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

#include "../editor/source_edit.h"
#include "lang_format.h"

// The pieces lang_format.cpp (the text and style sheet side, ranges and .editorconfig) and lang_format_html.cpp (the HTML layout) share:
// the writer that builds the result with its anchors, and the CSS formatter.

namespace HtmlUI {
namespace LangFormatInternal {

inline bool is_ws(char32_t p_c) {
	return p_c == ' ' || p_c == '\t' || p_c == '\n' || p_c == '\r' || p_c == '\f';
}

// What lies between two offsets of the text: white space only (clean), and how many line breaks it holds.
struct Gap {
	bool clean = true;
	bool ws = false;
	int newlines = 0;
};

inline Gap measure_gap(const String &p_src, int p_begin, int p_end) {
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
	bool pending_col0 = false;
	bool pending_space = false;
	bool pending_soft = true; // The space may turn into a break at the margin.
	bool content_on_line = false;
	String pending_raw; // White space written as it is before the next piece (a gap the HTML layout decided).
	bool has_raw = false;

public:
	String out;
	Vector<LangFormatAnchor> anchors;
	String eol = "\n";
	int col = 0;
	int wrap_level = 0; // Where a soft space that overflows continues.
	// A script or a style sheet inside HTML is indented by spaces of its own (Rider's JavaScript and CSS styles, not the HTML's):
	// while fixed_cols is not negative, a line break to level n is fixed_cols + n * fixed_unit spaces.
	int fixed_cols = -1;
	int fixed_unit = 4;

	FormatWriter(const String &p_src, const LangFormatOptions &p_opt) :
			src(p_src), opt(p_opt) {}

	int indent_width(int p_level) const {
		if (fixed_cols >= 0) {
			return fixed_cols + p_level * fixed_unit;
		}
		int w = 0;
		for (int i = 0; i < opt.indent.length(); i++) {
			w += opt.indent[i] == '\t' ? opt.tab_width : 1;
		}
		return w * p_level;
	}

	// A line break before the next piece, with p_blank blank lines, then p_level levels of indentation and p_extra spaces. A request
	// at the start of the output is dropped; two requests make the larger of the two.
	void brk(int p_level, int p_blank = 0, int p_extra = 0) {
		pending_col0 = false;
		pending_space = false;
		pending_breaks = MAX(pending_breaks, 1 + p_blank);
		pending_level = p_level;
		pending_extra = p_extra;
	}
	// A line break to the first column, whatever the indentation.
	void brk_col0(int p_blank = 0) {
		brk(0, p_blank, 0);
		pending_col0 = true;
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

	// White space written exactly as given (line breaks as p_text has them) before the next piece, where the HTML layout has decided
	// it. A request at the start of the output is dropped.
	void gap(const String &p_text) {
		has_raw = true;
		pending_raw = p_text;
		pending_breaks = 0;
		pending_space = false;
	}

	// A comment (or any text) as written: the lines after the first stay where they are, only the line breaks are the output's.
	void emit_verbatim(int p_begin, int p_end) {
		const String text = src.substr(p_begin, p_end - p_begin);
		const int first_end = text.find_char('\n');
		if (first_end < 0) {
			_write(_without_cr(text), p_begin);
			return;
		}
		_write(_without_cr(text.substr(0, first_end)), p_begin);
		int i = first_end;
		while (i < text.length()) {
			const int next = text.find_char('\n', i + 1);
			const int line_end = next < 0 ? text.length() : next;
			const int content = i + 1;
			const String line = _without_cr(text.substr(content, line_end - content));
			out += eol;
			if (!line.is_empty()) {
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
		if (has_raw) {
			has_raw = false;
			if (!out.is_empty()) {
				out += pending_raw;
				const int last_break = pending_raw.rfind_char('\n');
				if (last_break < 0) {
					col += _width(pending_raw);
				} else {
					col = _width(pending_raw.substr(last_break + 1));
					content_on_line = false;
				}
			}
			pending_raw = String();
			return;
		}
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
			if (pending_col0) {
				col = 0;
			} else if (fixed_cols >= 0) {
				col = fixed_cols + pending_level * fixed_unit + pending_extra;
				out += String(" ").repeat(MAX(col, 0));
			} else {
				out += opt.indent.repeat(pending_level);
				out += String(" ").repeat(pending_extra);
				col = indent_width(pending_level) + pending_extra;
			}
			pending_col0 = false;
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

inline String strip_space(const String &p_text, bool p_lower) {
	String s;
	for (int i = 0; i < p_text.length(); i++) {
		if (!is_ws(p_text[i])) {
			s += p_text[i];
		}
	}
	return p_lower ? s.to_lower() : s;
}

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
	bool inline_start = false; // The first thing of the sheet goes where the writer is, with no line break before it.
	bool verbatim_comments = false; // The lines of a comment stay as they are (Rider leaves them in a <style>).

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
			if (verbatim_comments) {
				w.emit_verbatim(t.begin, t.end);
			} else {
				w.emit_comment(t.begin, t.end);
			}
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

	// How Rider's CSS formatter spaces what it lays out: blank lines are added after a ruleset (and the at-rules it treats alike), and
	// a few at-rules never get one after them (webgpu_tests/html_rider_format, board task 390).
	enum Parent {
		PAR_TOP, // The sheet.
		PAR_STYLE, // A style rule: its nested rules.
		PAR_AT, // An at-rule with rules in it (@media, @layer, ...).
		PAR_PLAIN, // @scope, @document, @page: Rider puts no blank line between what they hold.
		PAR_KEYFRAMES,
	};
	enum ItemClass {
		IC_RULE, // A style rule, a declaration, or an at-rule Rider spaces like one: a blank line follows it.
		IC_PLAIN, // An at-rule Rider does not space: a blank line comes before it after a rule, none after it.
		IC_PROLOG, // @import, @layer and @namespace in the run that opens the sheet: none between them, one after the run.
		IC_DECL, // A declaration or an at-rule statement inside a block.
		IC_COMMENT,
	};

	static String _at_name(const String &p_keyword) {
		String name = p_keyword.to_lower();
		if (name.begins_with("@")) {
			name = name.substr(1);
		}
		if (name.begins_with("-")) {
			const int dash = name.find_char('-', 1);
			if (dash > 0) {
				name = name.substr(dash + 1);
			}
		}
		return name;
	}

	// The class of the item that starts at token p_pos.
	ItemClass _item_class(int p_pos, bool p_is_rule, bool p_top, bool p_prolog_alive, bool p_layer_in_prolog) const {
		if (T[p_pos].kind == TOKEN_CSS_COMMENT) {
			return IC_COMMENT;
		}
		if (T[p_pos].kind != TOKEN_CSS_AT_KEYWORD) {
			return p_top || p_is_rule ? IC_RULE : IC_DECL;
		}
		if (!p_top) {
			// A nested at-rule is never spaced; a nested rule is.
			return IC_PLAIN;
		}
		const String name = _at_name(src.substr(T[p_pos].begin, T[p_pos].end - T[p_pos].begin));
		if (name == "charset") {
			return IC_COMMENT; // Spaced like a comment, and it does not end the run of @import and @layer after it.
		}
		if (p_prolog_alive && (name == "import" || name == "layer" || (name == "namespace" && !p_layer_in_prolog))) {
			return IC_PROLOG;
		}
		static const char *const rule_like[] = { "scope", "property", "container", "starting-style", "view-transition", "font-palette-values", "counter-style", "page", "media", "supports", "font-face", "keyframes", "viewport", "layer", "namespace", nullptr };
		for (int i = 0; rule_like[i]; i++) {
			if (name == rule_like[i]) {
				return IC_RULE;
			}
		}
		if (name == "document" && p_is_rule) {
			return IC_RULE;
		}
		return IC_PLAIN;
	}

	// `name:value [line]`: a declaration with no space after its colon and a `[` after something else in the value. Rider's CSS parser
	// reads `name:value` as the selector of a rule there, and lays it out as such (see _bracket_declaration()).
	bool _is_bracket_declaration(int p_from, int p_end) const {
		if (p_from + 3 >= p_end || p_end > n || T[p_from].kind == TOKEN_CSS_AT_KEYWORD || !_is_punct(p_from + 1, ':')) {
			return false;
		}
		if (T[p_from + 1].begin != T[p_from].end || T[p_from + 2].begin != T[p_from + 1].end || _is_punct(p_from + 2, '[')) {
			return false;
		}
		for (int k = p_from + 2; k < p_end; k++) {
			if (_is_punct(k, '[')) {
				return true;
			}
		}
		return false;
	}

	// What Rider makes of it: the text as written with each run of white space one space (a line break stays), a blank line after a
	// `]` that something not a word or a `[` follows, and the `;` on a line of its own, one level out.
	void _bracket_declaration(int p_from, int p_end, int p_level) {
		const int begin = T[p_from].begin;
		const int stop = T[p_end - 1].end;
		Vector<String> words; // The words, and which of them are the first after a break the white space asked for.
		Vector<bool> breaks;
		int i = begin;
		while (i < stop) {
			bool newline = false;
			while (i < stop && is_ws(src[i])) {
				newline = newline || src[i] == '\n' || src[i] == '\r';
				i++;
			}
			const int word_begin = i;
			while (i < stop && !is_ws(src[i])) {
				i++;
			}
			if (i == word_begin) {
				break;
			}
			String word = src.substr(word_begin, i - word_begin);
			bool lines = newline;
			while (true) {
				// A `]` with something that is not a word or a `[` right behind it splits the word there.
				int cut = -1;
				for (int k = 0; k + 1 < word.length(); k++) {
					const char32_t c = word[k + 1];
					if (word[k] == ']' && !_is_word_start(c)) {
						cut = k + 1;
						break;
					}
				}
				if (cut < 0) {
					break;
				}
				words.push_back(word.substr(0, cut));
				breaks.push_back(lines);
				word = word.substr(cut);
				lines = true;
			}
			words.push_back(word);
			breaks.push_back(lines);
		}
		bool blank_line = false;
		for (int k = 0; k < words.size(); k++) {
			if (k > 0) {
				if (words[k - 1].ends_with("]") && !_is_word_start(words[k][0])) {
					w.brk(words[k][0] == '!' ? MAX(p_level - 1, 0) : p_level, 1); // `!important` is one level out, like the `;`.
					blank_line = true;
				} else if (breaks[k]) {
					w.brk(p_level);
				} else {
					w.space(false);
				}
			}
			w.lit(words[k]);
		}
		if (p_end < n && _is_punct(p_end, ';')) {
			if (!blank_line) {
				w.brk(MAX(p_level - 1, 0));
			}
			_emit_token(p_end);
		}
	}

	static bool _is_word_start(char32_t p_c) {
		return (p_c >= 'a' && p_c <= 'z') || (p_c >= 'A' && p_c <= 'Z') || p_c == '_' || p_c == '-' || p_c == '[';
	}

	bool _block(int p_level, bool p_top, int p_open = -1, int p_parent = PAR_TOP) {
		bool first = true;
		ItemClass prev_class = IC_DECL;
		bool prolog_alive = p_top;
		bool layer_in_prolog = false;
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
			bool is_rule = false;
			const int end = T[pos].kind == TOKEN_CSS_COMMENT ? pos : _statement_end(pos, is_rule);
			const ItemClass item_class = _item_class(pos, is_rule, p_top, prolog_alive, layer_in_prolog);
			bool add_blank = false;
			if (p_parent == PAR_TOP) {
				add_blank = prev_class == IC_RULE || (prev_class == IC_PROLOG && item_class != IC_PROLOG && item_class != IC_COMMENT);
			} else if (p_parent == PAR_STYLE) {
				add_blank = prev_class == IC_RULE || item_class == IC_RULE;
			} else if (p_parent == PAR_AT) {
				add_blank = prev_class == IC_RULE;
			}
			if (add_blank) {
				blank = MAX(blank, opt.css_blank_lines_between_rules_min);
			}
			if (p_top) {
				if (item_class == IC_PROLOG) {
					const String keyword = _at_name(src.substr(T[pos].begin, T[pos].end - T[pos].begin));
					layer_in_prolog = layer_in_prolog || keyword == "layer";
				} else if (item_class != IC_COMMENT) {
					prolog_alive = false;
				}
			}
			const ItemClass class_before = prev_class;
			prev_class = item_class;
			if (first) {
				blank = 0;
			}

			if (T[pos].kind == TOKEN_CSS_COMMENT) {
				// A comment on the line of a rule's closing brace is the next thing's, on its own line: Rider moves it.
				const bool trailing = g.newlines == 0 && pos > 0 && !after_rule;
				if (trailing) {
					prev_class = class_before;
					w.cancel_break();
					w.space(false);
				} else if (!(first && p_top && inline_start)) {
					w.brk(p_level, blank);
				}
				_emit_token(pos);
				w.brk(p_level);
				pos++;
				first = false;
				continue;
			}
			const bool bracket_declaration = !is_rule && _is_bracket_declaration(pos, end);
			if (bracket_declaration && !first) {
				blank = MAX(blank, 1);
			}
			if (!(first && p_top && inline_start)) {
				w.brk(p_level, blank);
			}
			first = false;

			if (bracket_declaration) {
				_bracket_declaration(pos, end, p_level);
				pos = end;
				if (pos < n && _is_punct(pos, ';')) {
					pos++;
				}
				w.brk(p_level);
				continue;
			}
			if (is_rule) {
				if (end > pos) {
					if (!_tokens(pos, end, p_level, CTX_PRELUDE)) {
						return false;
					}
					w.space(false);
				}
				w.lit("{");
				int parent_kind = PAR_STYLE;
				if (T[pos].kind == TOKEN_CSS_AT_KEYWORD) {
					const String name = _at_name(src.substr(T[pos].begin, T[pos].end - T[pos].begin));
					if (name == "keyframes") {
						parent_kind = PAR_KEYFRAMES;
					} else if (name == "scope" || name == "document" || name == "page") {
						parent_kind = PAR_PLAIN;
					} else {
						parent_kind = PAR_AT;
					}
				}
				pos = end + 1;
				closing_blank = 0;
				if (!_block(p_level + 1, false, T[end].begin, parent_kind)) {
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

// The text of a <script> laid out as Rider's JavaScript or JSON formatter does it (lang_format_js.cpp). The result is a list of
// operations on a FormatWriter, relative to the level the script's lines start at, so a caller can measure it before it knows where
// it will be written. False when the text uses something the formatter does not read: the caller keeps the text as it was.
struct JsOp {
	enum Type : uint8_t {
		BRK, // A line break: a = level, b = blank lines, c = spaces after the indentation (a = -1000: to the first column).
		SPACE,
		GAP, // White space as written (text).
		EMIT, // The source text [a, b).
		VERB, // The source text [a, b), more than one line, as it is.
		LIT,
	};
	Type type = BRK;
	int a = 0;
	int b = 0;
	int c = 0;
	String text;
};

bool format_script(const String &p_src, int p_begin, int p_end, bool p_json, const LangFormatOptions &p_opt, int p_base_level, int p_first_col, bool p_measure, Vector<JsOp> &r_ops, int p_base_cols = -1);
bool script_ops_multiline(const Vector<JsOp> &p_ops);
void replay_script(FormatWriter &p_w, const String &p_src, const Vector<JsOp> &p_ops, int p_base_level);

// The HTML layout (lang_format_html.cpp): lays the document out through the writer as Rider's HTML formatter does. False with the
// reason and the offset of the problem when the text cannot be formatted.
bool format_html(const LangDocument &p_doc, const LangFormatOptions &p_options, FormatWriter &p_writer, String &r_error, int &r_error_offset);

} // namespace LangFormatInternal
} // namespace HtmlUI
