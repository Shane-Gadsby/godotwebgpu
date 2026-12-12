/**************************************************************************/
/*  lang_query.cpp                                                        */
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

#include "lang_document.h"
#include "lang_expression.h"

namespace HtmlUI {

namespace {

bool is_name_char(char32_t c) {
	return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_' || c == ':' || c == '.' || c > 127;
}

// One rule or dropped rule, seen the same way.
struct RuleView {
	bool valid = false;
	bool dropped = false;
	int index = -1;
	CssRuleType type = CSS_RULE_STYLE;
	bool at_rule = false;
	String at_name;
	SourceSpan span;
	SourceSpan prelude_span;
	SourceSpan block_span;
	const CssRule *rule = nullptr;
};

} // namespace

// ---- Tokens, symbols, ranges ----

int LangDocument::get_token_index_at(int p_offset, bool p_prefer_before) const {
	const int n = tokens.size();
	int lo = 0;
	int hi = n;
	while (lo < hi) {
		const int mid = (lo + hi) / 2;
		if (tokens[mid].begin <= p_offset) {
			lo = mid + 1;
		} else {
			hi = mid;
		}
	}
	// lo is the first token that begins after the offset.
	int before = lo - 1;
	int starting = -1; // The token that begins exactly at the offset.
	if (before >= 0 && tokens[before].begin == p_offset) {
		starting = before;
		before--;
	}
	// before: the last token that begins ahead of the offset.
	if (before >= 0 && tokens[before].end > p_offset) {
		return before; // The offset is inside it.
	}
	const bool ends_here = before >= 0 && tokens[before].end == p_offset;
	if (ends_here && starting >= 0) {
		return p_prefer_before ? before : starting;
	}
	if (ends_here) {
		return before;
	}
	return starting;
}

const LangSymbol *LangDocument::get_symbol_at(int p_offset) const {
	const int n = symbols.size();
	int lo = 0;
	int hi = n;
	while (lo < hi) {
		const int mid = (lo + hi) / 2;
		if (symbols[mid].range.begin <= p_offset) {
			lo = mid + 1;
		} else {
			hi = mid;
		}
	}
	const LangSymbol *best = nullptr;
	for (int i = lo - 1, looked = 0; i >= 0 && looked < 24; i--, looked++) {
		const LangSymbol &s = symbols[i];
		if (s.range.touches(p_offset)) {
			// A character inside beats a caret at the end; the smaller range beats the larger.
			const bool inside = s.range.contains(p_offset);
			const bool best_inside = best && best->range.contains(p_offset);
			if (!best || (inside && !best_inside) || (inside == best_inside && s.range.length() < best->range.length())) {
				best = &s;
			}
		}
	}
	// A symbol that begins exactly at the caret (the caret is before its first character).
	if (!best && lo < n && symbols[lo].range.begin == p_offset) {
		best = &symbols[lo];
	}
	return best;
}

Vector<LangDiagnostic> LangDocument::get_diagnostics_in(const LangRange &p_range) const {
	Vector<LangDiagnostic> out;
	for (const LangDiagnostic &d : diagnostics) {
		if (d.range.begin <= p_range.end && d.range.end >= p_range.begin) {
			out.push_back(d);
		}
	}
	return out;
}

void LangDocument::get_tokens_in(const LangRange &p_range, Vector<LangToken> &r_tokens) const {
	int lo = 0;
	int hi = tokens.size();
	while (lo < hi) {
		const int mid = (lo + hi) / 2;
		if (tokens[mid].end <= p_range.begin) {
			lo = mid + 1;
		} else {
			hi = mid;
		}
	}
	for (int i = lo; i < tokens.size() && tokens[i].begin < p_range.end; i++) {
		r_tokens.push_back(tokens[i]);
	}
}

int LangDocument::_region_at(int p_offset) const {
	int best = regions.is_empty() ? -1 : 0;
	int best_length = INT32_MAX;
	for (int i = 0; i < regions.size(); i++) {
		const LangRegion &r = regions[i];
		if (!r.range.touches(p_offset)) {
			continue;
		}
		const bool root = i == 0 && (r.kind == REGION_HTML || (r.kind == REGION_CSS_SHEET && file_kind == FILE_CSS));
		if (root) {
			continue;
		}
		if (r.range.length() <= best_length) {
			best = i;
			best_length = r.range.length();
		}
	}
	return best;
}

// ---- HTML ----

void LangDocument::_query_html(int p_offset, LangPositionInfo &r_info) const {
	const HtmlSourceTree &t = tree;
	int node = 0;
	int element = -1;
	Vector<String> chain; // Tags from the outside in, the innermost element last.
	bool in_text = false;
	bool in_comment = false;
	while (true) {
		const HtmlSourceNode &parent = t.nodes[node];
		int found = -1;
		for (int i = 0; i < parent.children.size(); i++) {
			const HtmlSourceNode &c = t.nodes[parent.children[i]];
			if (!c.span.is_valid()) {
				continue;
			}
			bool inside = false;
			if (c.type == HtmlSourceNode::ELEMENT) {
				inside = (c.span.begin < p_offset && p_offset < c.span.end) || (p_offset == c.span.end && (c.implicit_end || c.start_tag_unterminated) && !c.end_tag_span.is_valid());
			} else if (c.type == HtmlSourceNode::TEXT) {
				inside = c.span.begin <= p_offset && p_offset <= c.span.end;
			} else if (c.type == HtmlSourceNode::COMMENT) {
				inside = (c.span.begin < p_offset && p_offset < c.span.end) || (p_offset == c.span.end && c.unterminated);
			}
			if (inside) {
				found = parent.children[i];
				// A text node that ends where a later one begins: the first holding the caret wins, except an element that holds it.
				if (c.type == HtmlSourceNode::ELEMENT) {
					break;
				}
			}
		}
		if (found < 0) {
			break;
		}
		const HtmlSourceNode &c = t.nodes[found];
		if (c.type == HtmlSourceNode::ELEMENT) {
			element = found;
			chain.push_back(c.tag);
			node = found;
			continue;
		}
		in_text = c.type == HtmlSourceNode::TEXT;
		in_comment = c.type == HtmlSourceNode::COMMENT;
		break;
	}

	for (int i = 0; i + 1 < chain.size(); i++) {
		r_info.ancestors.push_back(chain[i]);
	}
	r_info.context = CONTEXT_HTML_TEXT;
	if (in_comment) {
		r_info.context = CONTEXT_HTML_COMMENT;
	}
	for (const SourceSpan &d : t.directives) {
		if (d.begin < p_offset && p_offset < d.end) {
			r_info.context = CONTEXT_HTML_DIRECTIVE;
		}
	}
	if (element < 0) {
		if (in_text && r_info.context == CONTEXT_HTML_TEXT) {
			// `<` or `</` and a partial name right before the caret: a tag being typed.
			int i = p_offset;
			while (i > 0 && is_name_char(text[i - 1])) {
				i--;
			}
			if (i > 0 && text[i - 1] == '<' && !(i < text.length() && text[i] == '!')) {
				r_info.context = CONTEXT_HTML_TAG_NAME;
				r_info.tag_range = LangRange(i, p_offset);
				r_info.prefix = text.substr(i, p_offset - i);
			} else if (i > 1 && text[i - 1] == '/' && text[i - 2] == '<') {
				r_info.context = CONTEXT_HTML_END_TAG_NAME;
				r_info.tag_range = LangRange(i, p_offset);
				r_info.prefix = text.substr(i, p_offset - i);
			}
		}
		return;
	}

	const HtmlSourceNode &e = t.nodes[element];
	r_info.tag = e.tag;
	r_info.tag_range = LangRange::from_span(e.name_span);
	r_info.element_range = LangRange::from_span(e.span);

	const bool in_start_tag = p_offset > e.start_tag_span.begin && (p_offset < e.start_tag_span.end || e.start_tag_unterminated);
	if (in_start_tag) {
		if (e.name_span.is_valid() && p_offset <= e.name_span.end) {
			r_info.context = CONTEXT_HTML_TAG_NAME;
			return;
		}
		r_info.context = CONTEXT_HTML_TAG_SPACE;
		for (int i = 0; i < e.attributes.size(); i++) {
			const HtmlSourceNode::Attr &a = e.attributes[i];
			if (!a.span.is_valid() || !(a.span.begin <= p_offset && p_offset <= a.span.end + (a.quote && !a.unterminated ? 0 : 0))) {
				continue;
			}
			r_info.attribute = a.name;
			r_info.attribute_range = LangRange::from_span(a.span);
			r_info.attribute_name_range = LangRange::from_span(a.name_span);
			r_info.attribute_value_range = LangRange::from_span(a.value_span);
			const bool in_name = a.name_span.is_valid() && p_offset <= a.name_span.end;
			if (in_name || !a.has_value || !a.value_span.is_valid()) {
				r_info.context = CONTEXT_HTML_ATTRIBUTE_NAME;
			} else {
				r_info.context = CONTEXT_HTML_ATTRIBUTE_VALUE;
				r_info.value_offset = CLAMP(p_offset - a.value_span.begin, 0, a.value_span.end - a.value_span.begin);
			}
			return;
		}
		return;
	}
	if (e.end_tag_span.is_valid() && p_offset > e.end_tag_span.begin && p_offset <= e.end_tag_span.end) {
		r_info.context = CONTEXT_HTML_END_TAG_NAME;
		return;
	}
	// Content of the element.
	if (in_text && r_info.context == CONTEXT_HTML_TEXT) {
		int i = p_offset;
		while (i > 0 && is_name_char(text[i - 1])) {
			i--;
		}
		if (i > 0 && text[i - 1] == '<') {
			r_info.context = CONTEXT_HTML_TAG_NAME;
			r_info.tag_range = LangRange(i, p_offset);
			r_info.prefix = text.substr(i, p_offset - i);
		} else if (i > 1 && text[i - 1] == '/' && text[i - 2] == '<') {
			r_info.context = CONTEXT_HTML_END_TAG_NAME;
			r_info.tag_range = LangRange(i, p_offset);
			r_info.prefix = text.substr(i, p_offset - i);
		}
	}
}

// ---- Expressions ----

void LangDocument::_query_expression(int p_offset, const LangRegion &p_region, LangPositionInfo &r_info) const {
	switch (p_region.kind) {
		case REGION_BINDING:
			r_info.context = CONTEXT_HTML_BINDING;
			break;
		case REGION_HANDLER:
			r_info.context = CONTEXT_HTML_HANDLER;
			break;
		default:
			r_info.context = CONTEXT_HTML_INTERPOLATION;
			break;
	}
	r_info.attribute = p_region.attribute;
	r_info.expression_range = p_region.range;
	r_info.expression = get_text_in(p_region.range);
	r_info.prefix = String();
	Vector<LangExprToken> toks;
	LangExpression::tokenize(r_info.expression, p_region.range.begin, toks);
	// The identifier (or a '.' right after one) at the caret.
	int at = -1;
	for (int i = 0; i < toks.size(); i++) {
		if (toks[i].kind == TOKEN_EXPR_IDENT && toks[i].begin <= p_offset && p_offset <= toks[i].end) {
			at = i;
			break;
		}
	}
	if (at < 0) {
		for (int i = 1; i < toks.size(); i++) {
			if (toks[i].kind == TOKEN_EXPR_PUNCT && toks[i].text == "." && toks[i].end == p_offset) {
				// `a.|`, `a[0].|`, `a.get(1).|`: the path so far, and the member being typed is empty. A group of brackets before the dot is
				// walked back over to the name it hangs on (task 314: the type of `items[0]` is the type of what the path ends in).
				int k = i - 1;
				bool grouped = false;
				while (k >= 0 && toks[k].kind == TOKEN_EXPR_PUNCT && (toks[k].text == "]" || toks[k].text == ")")) {
					const String close = toks[k].text;
					const String open = close == "]" ? "[" : "(";
					int depth = 0;
					for (; k >= 0; k--) {
						if (toks[k].kind == TOKEN_EXPR_PUNCT && toks[k].text == close) {
							depth++;
						} else if (toks[k].kind == TOKEN_EXPR_PUNCT && toks[k].text == open) {
							depth--;
							if (depth == 0) {
								break;
							}
						}
					}
					k--;
					grouped = true;
				}
				if (k < 0 || toks[k].kind != TOKEN_EXPR_IDENT) {
					return;
				}
				LangRange range;
				String expr_path;
				if (LangExpression::path_through(toks, k, text, range, expr_path) >= 0) {
					if (grouped) {
						range.end = toks[i - 1].end;
						expr_path = text.substr(range.begin, range.end - range.begin);
					}
					r_info.expression_path = expr_path;
					r_info.expression_path_range = range;
					r_info.expression_owner = expr_path;
				}
				return;
			}
		}
		return;
	}
	LangRange range;
	String expr_path;
	r_info.prefix = text.substr(toks[at].begin, p_offset - toks[at].begin);
	if (LangExpression::path_through(toks, at, text, range, expr_path) >= 0) {
		r_info.expression_path = expr_path;
		r_info.expression_path_range = range;
		if (at > 0 && toks[at - 1].kind == TOKEN_EXPR_PUNCT && toks[at - 1].text == ".") {
			r_info.expression_owner = text.substr(range.begin, toks[at - 1].begin - range.begin).strip_edges();
		}
	}
}

// ---- CSS ----

namespace {

struct StatementInfo {
	CssTokenType first_type = CSS_TOKEN_EOF;
	bool empty = true; // No token of the statement before the caret.
	int first = -1; // Token index of the first token of the statement.
	int colon = -1;
	bool after_colon = false;
	int function_token = -1; // Innermost enclosing FUNCTION token (index), -1 when the caret is not inside parentheses of a function.
	bool in_paren = false;
};

} // namespace

void LangDocument::_query_sheet(int p_offset, const LangSheet &p_sheet, LangPositionInfo &r_info) const {
	const int base = p_sheet.base;
	const int local = p_offset - base;
	const CssStyleSheetData &data = p_sheet.data;
	const CssToken *T = p_sheet.tokens.ptr();
	const int n = MAX(0, p_sheet.tokens.size() - 1);
	const String &src = data.source;

	auto lower_bound = [&](int p_local) {
		int lo = 0;
		int hi = n;
		while (hi > lo) {
			const int mid = (lo + hi) / 2;
			if (T[mid].span.begin < p_local) {
				lo = mid + 1;
			} else {
				hi = mid;
			}
		}
		return lo;
	};
	auto g = [&](int a, int b) { return LangRange(a + base, b + base); };
	auto slice = [&](int a, int b) { return (a >= 0 && b <= src.length() && b >= a) ? src.substr(a, b - a) : String(); };

	// A comment is a token of its own.
	if (r_info.has_token && r_info.token.kind == TOKEN_CSS_COMMENT && p_offset > r_info.token.begin && p_offset < r_info.token.end) {
		r_info.context = CONTEXT_CSS_COMMENT;
		return;
	}

	// The rules the position is in, outermost first.
	Vector<RuleView> chain;
	for (int i = 0; i < data.rules.size(); i++) {
		const CssRule &r = data.rules[i];
		if (!r.span.is_valid()) {
			continue;
		}
		const bool closed = r.span.end > 0 && r.span.end <= src.length() && (src[r.span.end - 1] == '}' || src[r.span.end - 1] == ';');
		if (r.span.begin <= local && (local < r.span.end || (local == r.span.end && !closed))) {
			RuleView v;
			v.valid = true;
			v.index = i;
			v.type = r.type;
			v.at_rule = r.type != CSS_RULE_STYLE;
			v.at_name = String(r.at_name);
			v.span = r.span;
			v.prelude_span = r.prelude_span;
			v.block_span = r.block_span;
			v.rule = &r;
			chain.push_back(v);
		}
	}
	for (int i = 0; i < data.dropped_rules.size(); i++) {
		const CssDroppedRule &d = data.dropped_rules[i];
		if (!d.span.is_valid()) {
			continue;
		}
		const bool closed = d.span.end > 0 && d.span.end <= src.length() && (src[d.span.end - 1] == '}' || src[d.span.end - 1] == ';');
		if (d.span.begin <= local && (local < d.span.end || (local == d.span.end && !closed))) {
			RuleView v;
			v.valid = true;
			v.dropped = true;
			v.index = i;
			v.at_rule = d.at_rule;
			v.at_name = String(d.at_name);
			v.span = d.span;
			v.prelude_span = d.prelude_span;
			v.block_span = d.block_span;
			chain.push_back(v);
		}
	}
	// Outermost first: larger spans first.
	for (int i = 1; i < chain.size(); i++) {
		for (int j = i; j > 0 && chain[j - 1].span.end - chain[j - 1].span.begin < chain[j].span.end - chain[j].span.begin; j--) {
			SWAP(chain.write[j - 1], chain.write[j]);
		}
	}
	for (const RuleView &v : chain) {
		if (v.at_rule && !v.at_name.is_empty()) {
			r_info.at_rule_path.push_back(v.at_name);
		}
	}

	if (chain.is_empty()) {
		r_info.context = CONTEXT_CSS_TOP_LEVEL;
		if (r_info.has_token && r_info.token.kind == TOKEN_CSS_AT_KEYWORD) {
			r_info.context = CONTEXT_CSS_AT_RULE_NAME;
		} else if (r_info.has_token && r_info.token.kind != TOKEN_CSS_PUNCT && r_info.token.kind != TOKEN_CSS_COMMENT) {
			r_info.context = CONTEXT_CSS_SELECTOR; // A selector being typed.
		}
		return;
	}

	const RuleView &rv = chain[chain.size() - 1];
	r_info.rule_range = g(rv.span.begin, rv.span.end);
	if (rv.at_rule) {
		r_info.at_rule = rv.at_name;
		if (rv.type == CSS_RULE_KEYFRAMES) {
			r_info.at_rule = "keyframes";
		}
	}
	const bool has_prelude = rv.prelude_span.is_valid() && rv.prelude_span.end > rv.prelude_span.begin;
	if (has_prelude) {
		r_info.selector_range = g(rv.prelude_span.begin, rv.prelude_span.end);
		if (!rv.at_rule) {
			r_info.selector = slice(rv.prelude_span.begin, rv.prelude_span.end).strip_edges();
		}
	}
	// The rule's own at-keyword.
	if (rv.at_rule && local >= rv.span.begin && local <= rv.span.begin + 1 + rv.at_name.length() && !rv.dropped) {
		r_info.context = CONTEXT_CSS_AT_RULE_NAME;
		return;
	}
	if (rv.at_rule && rv.dropped && local >= rv.span.begin && local <= rv.span.begin + 1 + rv.at_name.length()) {
		r_info.context = CONTEXT_CSS_AT_RULE_NAME;
		return;
	}
	const bool block_valid = rv.block_span.is_valid();
	const bool block_closed = block_valid && rv.block_span.end > 0 && src[rv.block_span.end - 1] == '}' && rv.block_span.end - rv.block_span.begin >= 2;
	const bool in_block = block_valid && local > rv.block_span.begin && (local < rv.block_span.end || (local == rv.block_span.end && !block_closed));
	if (!in_block) {
		if (rv.at_rule) {
			r_info.context = CONTEXT_CSS_AT_RULE_PRELUDE;
		} else {
			r_info.context = CONTEXT_CSS_SELECTOR;
		}
		return;
	}

	// Inside the block.
	if (rv.type == CSS_RULE_KEYFRAMES && !rv.dropped) {
		const CssKeyframe *inside = nullptr;
		for (const CssKeyframe &k : rv.rule->keyframes) {
			if (k.span.begin <= local && local <= k.span.end) {
				inside = &k;
			}
		}
		bool in_selector = true;
		if (inside) {
			for (int i = lower_bound(inside->span.begin); i < n; i++) {
				if (T[i].type == CSS_TOKEN_OPEN_CURLY) {
					in_selector = local <= T[i].span.begin;
					break;
				}
			}
		}
		if (in_selector) {
			r_info.context = CONTEXT_CSS_KEYFRAME_SELECTOR;
			return;
		}
	} else if (!rv.dropped && !rv.at_rule) {
		// A style rule's block: declarations and nested rules.
	} else if (rv.at_rule && (rv.type == CSS_RULE_MEDIA || rv.type == CSS_RULE_SUPPORTS || rv.type == CSS_RULE_CONTAINER || rv.type == CSS_RULE_LAYER || rv.type == CSS_RULE_SCOPE || rv.type == CSS_RULE_STARTING_STYLE)) {
		// A group at the top level of a sheet holds rules, not declarations.
		r_info.context = CONTEXT_CSS_TOP_LEVEL;
		if (r_info.has_token && r_info.token.kind != TOKEN_CSS_PUNCT) {
			r_info.context = CONTEXT_CSS_SELECTOR;
		}
		return;
	}

	// The statement the caret is in, read from the tokens: it works for what the parser dropped (`color: ;`, `col`).
	const int i0 = lower_bound(local) - 1; // The last token that begins before the caret.
	int depth = 0;
	int boundary = -1;
	int function_token = -1;
	bool in_paren = false;
	for (int j = i0; j >= 0; j--) {
		const CssTokenType type = T[j].type;
		if (type == CSS_TOKEN_CLOSE_PAREN || type == CSS_TOKEN_CLOSE_SQUARE) {
			depth++;
		} else if (type == CSS_TOKEN_OPEN_PAREN || type == CSS_TOKEN_FUNCTION || type == CSS_TOKEN_OPEN_SQUARE) {
			if (depth > 0) {
				depth--;
			} else {
				in_paren = true;
				if (type == CSS_TOKEN_FUNCTION && function_token < 0) {
					function_token = j;
				}
			}
		} else if (depth == 0 && (type == CSS_TOKEN_SEMICOLON || type == CSS_TOKEN_OPEN_CURLY || type == CSS_TOKEN_CLOSE_CURLY)) {
			boundary = j;
			break;
		}
	}
	int first = boundary + 1;
	while (first < n && T[first].type == CSS_TOKEN_WHITESPACE) {
		first++;
	}
	const bool statement_empty = first > i0 || first >= n || T[first].span.begin >= local;
	if (statement_empty) {
		r_info.context = CONTEXT_CSS_BLOCK;
		return;
	}
	if (T[first].type != CSS_TOKEN_IDENT) {
		r_info.context = CONTEXT_CSS_SELECTOR; // A nested rule's selector.
		return;
	}
	int colon = first + 1;
	while (colon < n && T[colon].type == CSS_TOKEN_WHITESPACE) {
		colon++;
	}
	const bool has_colon = colon < n && T[colon].type == CSS_TOKEN_COLON && T[colon].span.begin < local;
	r_info.property_range = g(T[first].span.begin, T[first].span.end);
	r_info.property = T[first].value.begins_with("--") ? T[first].value : T[first].value.to_lower();
	if (!has_colon) {
		r_info.context = CONTEXT_CSS_PROPERTY_NAME;
		return;
	}
	// A nested rule `a:hover { }` also reads ident-colon: when a '{' follows before any ';', it is a selector.
	{
		int depth2 = 0;
		for (int j = colon + 1; j < n; j++) {
			const CssTokenType type = T[j].type;
			if (type == CSS_TOKEN_OPEN_PAREN || type == CSS_TOKEN_FUNCTION || type == CSS_TOKEN_OPEN_SQUARE) {
				depth2++;
			} else if (type == CSS_TOKEN_CLOSE_PAREN || type == CSS_TOKEN_CLOSE_SQUARE) {
				depth2--;
			} else if (depth2 <= 0 && (type == CSS_TOKEN_SEMICOLON || type == CSS_TOKEN_CLOSE_CURLY)) {
				break;
			} else if (depth2 <= 0 && type == CSS_TOKEN_OPEN_CURLY && !T[first].value.begins_with("--")) {
				r_info.property = String();
				r_info.property_range = LangRange();
				r_info.context = CONTEXT_CSS_SELECTOR;
				return;
			}
		}
	}
	// The value runs to the next ';' or '}' outside parentheses.
	int value_end_token = n;
	{
		int depth2 = 0;
		for (int j = colon + 1; j < n; j++) {
			const CssTokenType type = T[j].type;
			if (type == CSS_TOKEN_OPEN_PAREN || type == CSS_TOKEN_FUNCTION || type == CSS_TOKEN_OPEN_SQUARE) {
				depth2++;
			} else if (type == CSS_TOKEN_CLOSE_PAREN || type == CSS_TOKEN_CLOSE_SQUARE) {
				depth2--;
			} else if (depth2 <= 0 && (type == CSS_TOKEN_SEMICOLON || type == CSS_TOKEN_CLOSE_CURLY)) {
				value_end_token = j;
				break;
			}
		}
	}
	int value_begin = T[colon].span.end;
	while (value_begin < src.length() && lang_is_space(src[value_begin])) {
		value_begin++;
	}
	int value_end = value_end_token < n ? T[value_end_token].span.begin : src.length();
	while (value_end > value_begin && lang_is_space(src[value_end - 1])) {
		value_end--;
	}
	r_info.context = CONTEXT_CSS_VALUE;
	r_info.value_range = g(MIN(value_begin, value_end), MAX(value_begin, value_end));
	r_info.value = slice(value_begin, value_end).strip_edges();
	r_info.declaration_range = g(T[first].span.begin, value_end_token < n && T[value_end_token].type == CSS_TOKEN_SEMICOLON ? T[value_end_token].span.end : value_end);
	if (function_token >= 0) {
		r_info.function = T[function_token].value.to_lower();
		r_info.function_range = g(T[function_token].span.begin, T[function_token].span.end);
		if (r_info.function == "var") {
			// First argument: no comma between the '(' and the caret.
			bool comma = false;
			int depth3 = 0;
			for (int j = function_token + 1; j <= i0; j++) {
				if (T[j].type == CSS_TOKEN_OPEN_PAREN || T[j].type == CSS_TOKEN_FUNCTION) {
					depth3++;
				} else if (T[j].type == CSS_TOKEN_CLOSE_PAREN) {
					depth3--;
				} else if (depth3 == 0 && T[j].type == CSS_TOKEN_COMMA) {
					comma = true;
				}
			}
			if (!comma) {
				r_info.in_var_function = true;
				for (int j = function_token + 1; j < n; j++) {
					if (T[j].type == CSS_TOKEN_WHITESPACE) {
						continue;
					}
					if (T[j].type == CSS_TOKEN_IDENT && T[j].value.begins_with("--")) {
						r_info.var_name = T[j].value;
						r_info.var_name_range = g(T[j].span.begin, T[j].span.end);
					}
					break;
				}
			}
		}
	}
	(void)in_paren;
	if (r_info.has_token && r_info.token.kind == TOKEN_CSS_IMPORTANT) {
		r_info.context = CONTEXT_CSS_IMPORTANT;
	}
}

// ---- The query ----

LangPositionInfo LangDocument::query_position(int p_offset) const {
	LangPositionInfo info;
	p_offset = CLAMP(p_offset, 0, text.length());
	info.offset = p_offset;
	info.position = lines.position_at(p_offset);
	info.file_kind = file_kind;

	const int region = _region_at(p_offset);
	info.region = region;
	if (region >= 0) {
		info.region_kind = regions[region].kind;
	}
	const int ti = get_token_index_at(p_offset);
	if (ti >= 0) {
		info.has_token = true;
		info.token = tokens[ti];
		info.token_text = get_text_in(info.token.range());
		info.prefix = text.substr(info.token.begin, CLAMP(p_offset - info.token.begin, 0, info.token.end - info.token.begin));
		// Punctuation, an operator, a quote or an '=' is not the start of a word: nothing to complete from.
		switch (info.token.kind) {
			case TOKEN_CSS_PUNCT:
			case TOKEN_CSS_OPERATOR:
			case TOKEN_CSS_SELECTOR_COMBINATOR:
			case TOKEN_EXPR_PUNCT:
			case TOKEN_EXPR_OPERATOR:
			case TOKEN_EXPR_DELIMITER:
			case TOKEN_HTML_TAG_PUNCT:
			case TOKEN_HTML_ATTRIBUTE_EQ:
				info.prefix = String();
				break;
			case TOKEN_HTML_ATTRIBUTE_VALUE:
				if (info.token.end - info.token.begin == 1 && (info.token_text == "\"" || info.token_text == "'")) {
					info.prefix = String();
				}
				break;
			default:
				break;
		}
	}
	if (const LangSymbol *s = get_symbol_at(p_offset)) {
		info.has_symbol = true;
		info.symbol = *s;
	}

	switch (file_kind) {
		case FILE_HTML:
			_query_html(p_offset, info);
			break;
		case FILE_CSS:
			break;
		default:
			return info;
	}
	if (region >= 0) {
		const LangRegion &r = regions[region];
		switch (r.kind) {
			case REGION_CSS_SHEET:
			case REGION_CSS_DECLARATIONS:
				if (r.sheet >= 0) {
					_query_sheet(p_offset, sheets[r.sheet], info);
				}
				break;
			case REGION_BINDING:
			case REGION_HANDLER:
			case REGION_INTERPOLATION:
				_query_expression(p_offset, r, info);
				break;
			default:
				break;
		}
	}
	return info;
}

} // namespace HtmlUI
