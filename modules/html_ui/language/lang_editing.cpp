/**************************************************************************/
/*  lang_editing.cpp                                                      */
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

#include "lang_editing.h"

#include "core/templates/hash_map.h"

namespace HtmlUI {

namespace {

bool is_blank(char32_t p_c) {
	return p_c == ' ' || p_c == '\t' || p_c == '\r' || p_c == '\n' || p_c == '\f';
}

bool is_word(char32_t p_c) {
	return (p_c >= 'a' && p_c <= 'z') || (p_c >= 'A' && p_c <= 'Z') || (p_c >= '0' && p_c <= '9') || p_c == '_' || p_c == '-' || p_c > 127;
}

int line_of(const LangDocument &p_doc, int p_offset) {
	return p_doc.get_lines().position_at(p_offset).line;
}

// The first token whose end is after p_offset (the one that holds it, or the next one).
int first_token_ending_after(const LangDocument &p_doc, int p_offset) {
	const Vector<LangToken> &tokens = p_doc.get_tokens();
	int lo = 0;
	int hi = tokens.size();
	while (lo < hi) {
		const int mid = (lo + hi) / 2;
		if (tokens[mid].end <= p_offset) {
			lo = mid + 1;
		} else {
			hi = mid;
		}
	}
	return lo;
}

// ---- Brackets ----

bool is_bracket_char(char32_t p_c) {
	return p_c == '(' || p_c == ')' || p_c == '[' || p_c == ']' || p_c == '{' || p_c == '}';
}

bool is_opener(char32_t p_c) {
	return p_c == '(' || p_c == '[' || p_c == '{';
}

char32_t partner_of(char32_t p_c) {
	switch (p_c) {
		case '(':
			return ')';
		case ')':
			return '(';
		case '[':
			return ']';
		case ']':
			return '[';
		case '{':
			return '}';
		default:
			return '{';
	}
}

// The bracket a token holds: a lone punctuation token, or the opening parenthesis a function or a pseudo-class token ends in.
bool bracket_in_token(const LangDocument &p_doc, const LangToken &p_token, int &r_offset, char32_t &r_char) {
	const String &text = p_doc.get_text();
	switch (p_token.kind) {
		case TOKEN_CSS_PUNCT:
		case TOKEN_EXPR_PUNCT: {
			if (p_token.end - p_token.begin == 1 && is_bracket_char(text[p_token.begin])) {
				r_offset = p_token.begin;
				r_char = text[p_token.begin];
				return true;
			}
			return false;
		}
		case TOKEN_CSS_VALUE_FUNCTION:
		case TOKEN_CSS_SELECTOR_PSEUDO: {
			if (p_token.end - p_token.begin >= 2 && text[p_token.end - 1] == '(') {
				r_offset = p_token.end - 1;
				r_char = '(';
				return true;
			}
			return false;
		}
		default:
			return false;
	}
}

// The offset of the bracket matching the one at p_bracket (-1 when it has none), -2 when p_bracket is not a bracket.
int match_bracket_at(const LangDocument &p_doc, int p_bracket) {
	const Vector<LangToken> &tokens = p_doc.get_tokens();
	int index = first_token_ending_after(p_doc, p_bracket);
	if (index >= tokens.size() || tokens[index].begin > p_bracket) {
		return -2;
	}
	int off = 0;
	char32_t c = 0;
	if (!bracket_in_token(p_doc, tokens[index], off, c) || off != p_bracket) {
		return -2;
	}
	const int region = tokens[index].region;
	const bool forward = is_opener(c);
	const char32_t other = partner_of(c);
	int depth = 0;
	for (int j = index + (forward ? 1 : -1); j >= 0 && j < tokens.size(); j += forward ? 1 : -1) {
		if (tokens[j].region != region) {
			continue;
		}
		int o2 = 0;
		char32_t c2 = 0;
		if (!bracket_in_token(p_doc, tokens[j], o2, c2)) {
			continue;
		}
		if (c2 == c) {
			depth++;
		} else if (c2 == other) {
			if (depth == 0) {
				return o2;
			}
			depth--;
		}
	}
	return -1;
}

// `{{` and `}}` of an interpolation: the other delimiter token of the pair (invalid when there is none).
bool delimiter_match(const LangDocument &p_doc, int p_token_index, LangRange &r_from, LangRange &r_to) {
	const Vector<LangToken> &tokens = p_doc.get_tokens();
	const LangToken &t = tokens[p_token_index];
	r_from = t.range();
	r_to = LangRange();
	const bool opening = p_doc.get_text()[t.begin] == '{';
	for (int j = p_token_index + (opening ? 1 : -1); j >= 0 && j < tokens.size(); j += opening ? 1 : -1) {
		if (tokens[j].kind == TOKEN_EXPR_DELIMITER) {
			const bool other_opening = p_doc.get_text()[tokens[j].begin] == '{';
			if (other_opening != opening) {
				r_to = tokens[j].range();
			}
			return true;
		}
	}
	return true;
}

LangMatch match_tag(const LangDocument &p_doc, int p_offset) {
	LangMatch result;
	const HtmlSourceTree &tree = p_doc.get_tree();
	int best_score = 0;
	for (int n = 1; n < tree.nodes.size(); n++) {
		const HtmlSourceNode &e = tree.nodes[n];
		if (e.type != HtmlSourceNode::ELEMENT || !e.name_span.is_valid() || !e.end_tag_span.is_valid()) {
			continue;
		}
		const LangRange start_name(e.name_span.begin, e.name_span.end);
		const int end_name_begin = e.end_tag_span.begin + 2;
		const LangRange end_name(end_name_begin, MIN(end_name_begin + start_name.length(), e.end_tag_span.end));
		int score = 0;
		bool on_start = false;
		if (start_name.touches(p_offset)) {
			score = 3;
			on_start = true;
		} else if (end_name.touches(p_offset)) {
			score = 3;
		} else if (p_offset == e.start_tag_span.begin || p_offset == e.start_tag_span.end) {
			score = 1;
			on_start = true;
		} else if (p_offset == e.end_tag_span.begin || p_offset == e.end_tag_span.end) {
			score = 1;
		}
		if (score > best_score) {
			best_score = score;
			result.kind = MATCH_TAG;
			result.from = on_start ? start_name : end_name;
			result.to = on_start ? end_name : start_name;
		}
	}
	return result;
}

} // namespace

// ---- Matching ----

LangMatch lang_find_match(const LangDocument &p_doc, int p_offset) {
	LangMatch result;
	const Vector<LangToken> &tokens = p_doc.get_tokens();
	// Brackets: the one before the caret if it closes, then the one after it if it opens, then the rest.
	const int first = first_token_ending_after(p_doc, MAX(0, p_offset - 1));
	int cand[4] = { -1, -1, -1, -1 }; // closer before, opener after, opener before, closer after.
	int delimiter_token = -1;
	for (int i = first; i < tokens.size() && tokens[i].begin <= p_offset; i++) {
		if (tokens[i].kind == TOKEN_EXPR_DELIMITER && tokens[i].range().touches(p_offset)) {
			delimiter_token = i;
		}
		int off = 0;
		char32_t c = 0;
		if (!bracket_in_token(p_doc, tokens[i], off, c)) {
			continue;
		}
		if (off == p_offset - 1) {
			cand[is_opener(c) ? 2 : 0] = off;
		} else if (off == p_offset) {
			cand[is_opener(c) ? 1 : 3] = off;
		}
	}
	for (int k = 0; k < 4; k++) {
		if (cand[k] < 0) {
			continue;
		}
		result.kind = MATCH_BRACKET;
		result.from = LangRange(cand[k], cand[k] + 1);
		const int other = match_bracket_at(p_doc, cand[k]);
		if (other >= 0) {
			result.to = LangRange(other, other + 1);
		}
		return result;
	}
	if (delimiter_token >= 0) {
		result.kind = MATCH_BRACKET;
		delimiter_match(p_doc, delimiter_token, result.from, result.to);
		return result;
	}
	return match_tag(p_doc, p_offset);
}

// ---- Folding ----

Vector<LangFoldRange> lang_fold_ranges(const LangDocument &p_doc) {
	Vector<LangFoldRange> ranges;
	const String &text = p_doc.get_text();
	const HtmlSourceTree &tree = p_doc.get_tree();
	for (int n = 1; n < tree.nodes.size(); n++) {
		const HtmlSourceNode &e = tree.nodes[n];
		if (e.type != HtmlSourceNode::ELEMENT || !e.start_tag_span.is_valid() || !e.end_tag_span.is_valid()) {
			continue;
		}
		LangFoldRange r;
		r.kind = FOLD_ELEMENT;
		r.start_line = line_of(p_doc, e.start_tag_span.begin);
		r.end_line = line_of(p_doc, MAX(e.end_tag_span.begin, e.end_tag_span.end - 1));
		if (r.end_line > r.start_line) {
			ranges.push_back(r);
		}
	}
	struct Open {
		int line;
		int region;
	};
	Vector<Open> stack;
	for (const LangToken &t : p_doc.get_tokens()) {
		if (t.kind == TOKEN_CSS_PUNCT && t.end - t.begin == 1) {
			const char32_t c = text[t.begin];
			if (c == '{') {
				stack.push_back({ line_of(p_doc, t.begin), t.region });
			} else if (c == '}' && !stack.is_empty() && stack[stack.size() - 1].region == t.region) {
				LangFoldRange r;
				r.kind = FOLD_BLOCK;
				r.start_line = stack[stack.size() - 1].line;
				r.end_line = line_of(p_doc, t.begin);
				stack.resize(stack.size() - 1);
				if (r.end_line > r.start_line) {
					ranges.push_back(r);
				}
			}
		} else if (t.kind == TOKEN_CSS_COMMENT || t.kind == TOKEN_HTML_COMMENT) {
			LangFoldRange r;
			r.kind = FOLD_COMMENT;
			r.start_line = line_of(p_doc, t.begin);
			r.end_line = line_of(p_doc, t.end - 1);
			if (r.end_line > r.start_line) {
				ranges.push_back(r);
			}
		}
	}
	struct Order {
		bool operator()(const LangFoldRange &p_a, const LangFoldRange &p_b) const {
			return p_a.start_line != p_b.start_line ? p_a.start_line < p_b.start_line : p_a.end_line > p_b.end_line;
		}
	};
	ranges.sort_custom<Order>();
	return ranges;
}

// ---- Comments ----

namespace {

struct CommentSyntax {
	const char *open;
	const char *close;
	LangTokenKind kind;
};

const CommentSyntax HTML_COMMENT_SYNTAX = { "<!--", "-->", TOKEN_HTML_COMMENT };
const CommentSyntax CSS_COMMENT_SYNTAX = { "/*", "*/", TOKEN_CSS_COMMENT };

bool starts_with_at(const String &p_text, int p_offset, const char *p_what) {
	for (int i = 0; p_what[i]; i++) {
		if (p_offset + i >= p_text.length() || p_text[p_offset + i] != (char32_t)p_what[i]) {
			return false;
		}
	}
	return true;
}

} // namespace

Vector<SourceEdit> lang_toggle_comment(const LangDocument &p_doc, int p_selection_begin, int p_selection_end) {
	Vector<SourceEdit> edits;
	const String &text = p_doc.get_text();
	const LineIndex &lines = p_doc.get_lines();
	const int sel_begin = CLAMP(MIN(p_selection_begin, p_selection_end), 0, text.length());
	const int sel_end = CLAMP(MAX(p_selection_begin, p_selection_end), 0, text.length());

	// The caret or the selection inside one multi-line comment: that comment's delimiters go.
	for (const LangToken &t : p_doc.get_tokens()) {
		if ((t.kind != TOKEN_CSS_COMMENT && t.kind != TOKEN_HTML_COMMENT) || t.begin > sel_begin || t.end < sel_end) {
			continue;
		}
		if (line_of(p_doc, t.begin) == line_of(p_doc, t.end - 1)) {
			break;
		}
		const CommentSyntax &syntax = t.kind == TOKEN_CSS_COMMENT ? CSS_COMMENT_SYNTAX : HTML_COMMENT_SYNTAX;
		const int open_len = String(syntax.open).length();
		const int close_len = String(syntax.close).length();
		int open_end = t.begin + open_len;
		if (open_end < t.end && text[open_end] == ' ') {
			open_end++;
		}
		edits.push_back(SourceEdit(t.begin, open_end, String()));
		if (t.end - t.begin >= open_len + close_len && starts_with_at(text, t.end - close_len, syntax.close)) {
			int close_begin = t.end - close_len;
			if (close_begin > open_end && text[close_begin - 1] == ' ') {
				close_begin--;
			}
			edits.push_back(SourceEdit(close_begin, t.end, String()));
		}
		return edits;
	}

	int first_line = lines.position_at(sel_begin).line;
	int last_line = lines.position_at(sel_end).line;
	if (sel_end > sel_begin && last_line > first_line && lines.get_line_start(last_line) == sel_end) {
		last_line--;
	}

	struct Line {
		int first; // first non-blank
		int last; // one past the last non-blank
	};
	Vector<Line> content;
	for (int l = first_line; l <= last_line; l++) {
		const int begin = lines.get_line_start(l);
		const int end = lines.get_line_end(l, text);
		const LangRange trimmed = lang_trim_range(text, begin, end);
		if (trimmed.length() > 0) {
			content.push_back({ trimmed.begin, trimmed.end });
		}
	}
	if (content.is_empty()) {
		return edits;
	}

	const LangPositionInfo info = p_doc.query_position(content[0].first);
	if (info.region_kind == REGION_SCRIPT) {
		return edits; // A <script>: its language is not ours to comment.
	}
	const bool css = info.context >= CONTEXT_CSS_COMMENT || (p_doc.get_file_kind() == FILE_CSS && info.context == CONTEXT_NONE);
	if (!css && info.context == CONTEXT_NONE) {
		return edits; // A <script>: its language is not ours to comment.
	}
	const CommentSyntax &syntax = css ? CSS_COMMENT_SYNTAX : HTML_COMMENT_SYNTAX;
	const int open_len = String(syntax.open).length();
	const int close_len = String(syntax.close).length();

	Vector<bool> commented;
	bool all_commented = true;
	for (const Line &l : content) {
		const int index = p_doc.get_token_index_at(l.first, false);
		bool is_comment = false;
		if (index >= 0) {
			const LangToken &t = p_doc.get_tokens()[index];
			is_comment = t.kind == syntax.kind && t.begin == l.first && t.end == l.last;
		}
		commented.push_back(is_comment);
		all_commented = all_commented && is_comment;
	}
	for (int i = 0; i < content.size(); i++) {
		const Line &l = content[i];
		if (all_commented) {
			int open_end = l.first + open_len;
			if (open_end < l.last && text[open_end] == ' ') {
				open_end++;
			}
			edits.push_back(SourceEdit(l.first, open_end, String()));
			if (l.last - l.first >= open_len + close_len && starts_with_at(text, l.last - close_len, syntax.close)) {
				int close_begin = l.last - close_len;
				if (close_begin > open_end && text[close_begin - 1] == ' ') {
					close_begin--;
				}
				edits.push_back(SourceEdit(close_begin, l.last, String()));
			}
		} else if (!commented[i]) {
			edits.push_back(SourceEdit(l.first, l.first, String(syntax.open) + " "));
			edits.push_back(SourceEdit(l.last, l.last, String(" ") + syntax.close));
		}
	}
	return edits;
}

int lang_map_offset(const Vector<SourceEdit> &p_edits, int p_offset, bool p_after_inserts) {
	int delta = 0;
	for (const SourceEdit &e : p_edits) {
		if (e.begin == e.end) {
			if (e.begin < p_offset || (e.begin == p_offset && p_after_inserts)) {
				delta += e.replacement.length();
			}
		} else if (e.end <= p_offset) {
			delta += e.replacement.length() - (e.end - e.begin);
		} else if (e.begin < p_offset) {
			delta += e.begin - p_offset + e.replacement.length();
		}
	}
	return p_offset + delta;
}

// ---- Typing ----

namespace {

// The innermost element whose start tag holds the caret (a tag still being typed has no '>').
int start_tag_at(const LangDocument &p_doc, int p_offset) {
	const HtmlSourceTree &tree = p_doc.get_tree();
	int best = -1;
	for (int n = 1; n < tree.nodes.size(); n++) {
		const HtmlSourceNode &e = tree.nodes[n];
		if (e.type != HtmlSourceNode::ELEMENT || !e.start_tag_span.is_valid() || !e.name_span.is_valid()) {
			continue;
		}
		const int end = e.start_tag_unterminated ? e.start_tag_span.end : e.start_tag_span.end - 1;
		if (p_offset > e.start_tag_span.begin && p_offset <= end && (best < 0 || e.start_tag_span.begin > tree.nodes[best].start_tag_span.begin)) {
			best = n;
		}
	}
	return best;
}

// The attribute of an element whose quoted value holds the offset (between its quotes), -1 for none.
int quoted_value_at(const HtmlSourceNode &p_element, int p_offset) {
	for (int i = 0; i < p_element.attributes.size(); i++) {
		const HtmlSourceNode::Attr &a = p_element.attributes[i];
		if (a.quote != 0 && a.value_span.is_valid() && p_offset >= a.value_span.begin && p_offset <= a.value_span.end) {
			return i;
		}
	}
	return -1;
}

bool is_css_context(LangContext p_context) {
	return p_context >= CONTEXT_CSS_TOP_LEVEL;
}

bool is_expression_context(LangContext p_context) {
	return p_context == CONTEXT_HTML_BINDING || p_context == CONTEXT_HTML_HANDLER || p_context == CONTEXT_HTML_INTERPOLATION;
}

// Where in a string token of CSS or of an expression the caret is: the quote, or 0 when it is not inside one. p_at_end: the caret
// is just before the closing quote.
char32_t inside_string(const LangDocument &p_doc, int p_offset, bool &r_at_end) {
	r_at_end = false;
	const int index = p_doc.get_token_index_at(p_offset, true);
	if (index < 0) {
		return 0;
	}
	const LangToken &t = p_doc.get_tokens()[index];
	if (t.kind != TOKEN_CSS_VALUE_STRING && t.kind != TOKEN_EXPR_STRING && t.kind != TOKEN_CSS_INVALID) {
		return 0;
	}
	const String &text = p_doc.get_text();
	const char32_t quote = text[t.begin];
	if (quote != '"' && quote != '\'') {
		return 0;
	}
	const bool closed = t.end - t.begin >= 2 && text[t.end - 1] == quote;
	const int last = closed ? t.end - 1 : t.end;
	if (p_offset <= t.begin || p_offset > last) {
		return 0;
	}
	r_at_end = closed && p_offset == last;
	return quote;
}

// The caret is inside a comment (an unterminated one reaches the end of the text).
bool inside_comment(const LangDocument &p_doc, int p_offset) {
	const int index = p_doc.get_token_index_at(p_offset, true);
	if (index < 0) {
		return false;
	}
	const LangToken &t = p_doc.get_tokens()[index];
	if (t.kind != TOKEN_CSS_COMMENT && t.kind != TOKEN_HTML_COMMENT) {
		return false;
	}
	const String &text = p_doc.get_text();
	const char *close = t.kind == TOKEN_CSS_COMMENT ? "*/" : "-->";
	const int close_len = t.kind == TOKEN_CSS_COMMENT ? 2 : 3;
	const bool closed = t.end - t.begin >= close_len + 1 && starts_with_at(text, t.end - close_len, close);
	return p_offset > t.begin && (closed ? p_offset < t.end - close_len + 1 : p_offset <= t.end);
}

LangTyped plain() {
	return LangTyped();
}

LangTyped insert_text(int p_at, const String &p_text, int p_caret) {
	LangTyped r;
	r.handled = true;
	r.edits.push_back(SourceEdit(p_at, p_at, p_text));
	r.caret = p_caret;
	return r;
}

LangTyped move_caret(int p_to) {
	LangTyped r;
	r.handled = true;
	r.caret = p_to;
	return r;
}

} // namespace

LangTyped lang_type_char(const LangDocument &p_doc, int p_selection_begin, int p_selection_end, char32_t p_char, bool p_pair) {
	const String &text = p_doc.get_text();
	const int sb = CLAMP(MIN(p_selection_begin, p_selection_end), 0, text.length());
	const int se = CLAMP(MAX(p_selection_begin, p_selection_end), 0, text.length());
	const bool has_selection = se > sb;
	const char32_t prev = sb > 0 ? text[sb - 1] : 0;
	const char32_t next = se < text.length() ? text[se] : 0;
	const bool at_line_end = next == 0 || next == '\n' || next == '\r';
	const LangPositionInfo info = p_doc.query_position(sb);
	const int tag_node = start_tag_at(p_doc, sb);
	const HtmlSourceNode *tag = tag_node >= 0 ? &p_doc.get_tree().nodes[tag_node] : nullptr;
	const int quoted_attribute = tag ? quoted_value_at(*tag, sb) : -1;
	const bool expression = is_expression_context(info.context);
	const bool css = is_css_context(info.context);
	const bool in_comment = info.context == CONTEXT_HTML_COMMENT || info.context == CONTEXT_CSS_COMMENT || inside_comment(p_doc, sb);
	// A place where a closing bracket or quote may be added: the end of the line, or before white space or a closer.
	const bool room_after = at_line_end || is_blank(next) || next == ')' || next == ']' || next == '}' || next == ';' || next == ',' || next == '>' || next == '/' || next == '"' || next == '\'';

	// Closers typed over the same closer already there.
	if (!has_selection && (p_char == ')' || p_char == ']' || p_char == '}') && next == p_char) {
		if (p_char == '}' && info.context == CONTEXT_HTML_INTERPOLATION) {
			return move_caret(sb + 1);
		}
		const int tok = p_doc.get_token_index_at(sb, false);
		if (p_char == '}' && tok >= 0 && p_doc.get_tokens()[tok].kind == TOKEN_EXPR_DELIMITER && p_doc.get_tokens()[tok].begin < sb && p_doc.get_tokens()[tok].end > sb) {
			return move_caret(sb + 1);
		}
		if ((css || expression) && !in_comment && match_bracket_at(p_doc, sb) >= 0) {
			return move_caret(sb + 1);
		}
		return plain();
	}

	switch (p_char) {
		case '(':
		case '[':
		case '{': {
			if (!p_pair) {
				return plain();
			}
			const char32_t closer = partner_of(p_char);
			bool in_string_at_end = false;
			if ((css || expression) && !in_comment && inside_string(p_doc, sb, in_string_at_end) == 0) {
				if (has_selection) {
					LangTyped r;
					r.handled = true;
					r.edits.push_back(SourceEdit(sb, sb, String::chr(p_char)));
					r.edits.push_back(SourceEdit(se, se, String::chr(closer)));
					r.selection_begin = sb + 1;
					r.caret = se + 1;
					return r;
				}
				if (room_after) {
					return insert_text(sb, String::chr(p_char) + String::chr(closer), sb + 1);
				}
				return plain();
			}
			// {{ in text or in a plain attribute value starts an interpolation.
			if (p_char == '{' && !has_selection && prev == '{' && (info.context == CONTEXT_HTML_TEXT || (quoted_attribute >= 0 && !expression && !css)) && !(sb >= 2 && text[sb - 2] == '{') && !(next == '}' && sb + 1 < text.length() && text[sb + 1] == '}')) {
				return insert_text(sb, "{}}", sb + 1);
			}
			return plain();
		}
		case '"':
		case '\'': {
			if (!p_pair && !(next == p_char)) {
				return plain();
			}
			if (in_comment || (info.context == CONTEXT_NONE && p_doc.get_file_kind() == FILE_HTML && !tag)) {
				return plain();
			}
			bool at_end = false;
			const char32_t in_quote = (css || expression) ? inside_string(p_doc, sb, at_end) : 0;
			if (in_quote != 0) {
				if (!has_selection && in_quote == p_char && at_end) {
					return move_caret(sb + 1);
				}
				return plain();
			}
			if (tag && !expression && !css) {
				if (quoted_attribute >= 0) {
					const HtmlSourceNode::Attr &a = tag->attributes[quoted_attribute];
					if (!has_selection && a.quote == p_char && sb == a.value_span.end && next == p_char) {
						return move_caret(sb + 1);
					}
					return plain();
				}
				// An attribute value starts after '='.
				int k = sb - 1;
				while (k >= 0 && is_blank(text[k])) {
					k--;
				}
				if (!has_selection && k >= 0 && text[k] == '=' && (at_line_end || is_blank(next) || next == '>' || next == '/')) {
					return insert_text(sb, String::chr(p_char) + String::chr(p_char), sb + 1);
				}
				return plain();
			}
			if (css || expression) {
				if (has_selection) {
					LangTyped r;
					r.handled = true;
					r.edits.push_back(SourceEdit(sb, sb, String::chr(p_char)));
					r.edits.push_back(SourceEdit(se, se, String::chr(p_char)));
					r.selection_begin = sb + 1;
					r.caret = se + 1;
					return r;
				}
				if (!is_word(prev) && prev != p_char && room_after) {
					return insert_text(sb, String::chr(p_char) + String::chr(p_char), sb + 1);
				}
				return plain();
			}
			// A quoted attribute value whose quotes are the caret's neighbours (an empty value, or the end of one).
			if (!has_selection && next == p_char && info.context == CONTEXT_HTML_ATTRIBUTE_VALUE) {
				return move_caret(sb + 1);
			}
			return plain();
		}
		case '=': {
			if (!p_pair || has_selection || !tag || quoted_attribute >= 0 || css || expression) {
				return plain();
			}
			for (const HtmlSourceNode::Attr &a : tag->attributes) {
				if (a.name_span.is_valid() && a.name_span.end == sb && !a.has_value && next != '=' && next != '"' && next != '\'') {
					return insert_text(sb, "=\"\"", sb + 2);
				}
			}
			return plain();
		}
		case '>': {
			if (!p_pair || has_selection || !tag || quoted_attribute >= 0 || css || expression || prev == '/') {
				return plain();
			}
			if (tag->end_tag_span.is_valid() || HtmlSourceTree::is_void_tag(tag->tag) || tag->self_closing) {
				return plain();
			}
			// A '>' further along the same line closes this tag already.
			for (int k = se; k < text.length() && text[k] != '\n'; k++) {
				if (text[k] == '>') {
					return plain();
				}
			}
			const String name = text.substr(tag->name_span.begin, tag->name_span.end - tag->name_span.begin);
			return insert_text(sb, ">" + String("</") + name + ">", sb + 1);
		}
		case '/': {
			if (!p_pair || has_selection || prev != '<' || info.context == CONTEXT_HTML_COMMENT) {
				return plain();
			}
			// </ closes the innermost element that is still open at the '<'.
			const HtmlSourceTree &tree = p_doc.get_tree();
			const int lt = sb - 1;
			int best = -1;
			for (int n = 1; n < tree.nodes.size(); n++) {
				const HtmlSourceNode &e = tree.nodes[n];
				if (e.type != HtmlSourceNode::ELEMENT || !e.name_span.is_valid() || e.start_tag_unterminated || e.self_closing || e.end_tag_span.is_valid() || HtmlSourceTree::is_void_tag(e.tag)) {
					continue;
				}
				if (e.start_tag_span.end <= lt && e.start_tag_span.begin < lt && (best < 0 || e.start_tag_span.begin > tree.nodes[best].start_tag_span.begin)) {
					best = n;
				}
			}
			if (best < 0) {
				return plain();
			}
			// An element closed by an end tag that comes later is not open here: the outermost of those wins nothing.
			const HtmlSourceNode &open = tree.nodes[best];
			const String name = text.substr(open.name_span.begin, open.name_span.end - open.name_span.begin);
			LangTyped r;
			r.handled = true;
			r.edits.push_back(SourceEdit(sb, sb, "/" + name + ">"));
			r.caret = sb + 1 + name.length() + 1;
			// On a line of its own, the end tag lines up with its start tag.
			const LineIndex &lines = p_doc.get_lines();
			const int line_start = lines.get_line_start(lines.position_at(lt).line);
			bool only_space = true;
			for (int k = line_start; k < lt; k++) {
				only_space = only_space && (text[k] == ' ' || text[k] == '\t');
			}
			if (only_space) {
				const int open_line_start = lines.get_line_start(lines.position_at(open.start_tag_span.begin).line);
				int indent_end = open_line_start;
				while (indent_end < text.length() && (text[indent_end] == ' ' || text[indent_end] == '\t')) {
					indent_end++;
				}
				const String indent = text.substr(open_line_start, indent_end - open_line_start);
				r.edits.push_back(SourceEdit(line_start, lt, indent));
				r.caret += indent.length() - (lt - line_start);
			}
			return r;
		}
		default:
			return plain();
	}
}

LangTyped lang_enter(const LangDocument &p_doc, int p_offset, const String &p_indent_unit) {
	const String &text = p_doc.get_text();
	if (p_offset <= 0 || p_offset > text.length() || text[p_offset - 1] != '>') {
		return plain();
	}
	const HtmlSourceTree &tree = p_doc.get_tree();
	for (int n = 1; n < tree.nodes.size(); n++) {
		const HtmlSourceNode &e = tree.nodes[n];
		if (e.type != HtmlSourceNode::ELEMENT || !e.start_tag_span.is_valid() || e.start_tag_span.end != p_offset || e.start_tag_unterminated || e.self_closing || HtmlSourceTree::is_void_tag(e.tag)) {
			continue;
		}
		const LineIndex &lines = p_doc.get_lines();
		const int line_start = lines.get_line_start(lines.position_at(e.start_tag_span.begin).line);
		int indent_end = line_start;
		while (indent_end < text.length() && (text[indent_end] == ' ' || text[indent_end] == '\t')) {
			indent_end++;
		}
		const String indent = text.substr(line_start, indent_end - line_start);
		const String inner = "\n" + indent + p_indent_unit;
		if (e.end_tag_span.is_valid() && e.end_tag_span.begin == p_offset) {
			return insert_text(p_offset, inner + "\n" + indent, p_offset + inner.length());
		}
		return insert_text(p_offset, inner, p_offset + inner.length());
	}
	return plain();
}

} // namespace HtmlUI
