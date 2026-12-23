/**************************************************************************/
/*  lang_sheet.cpp                                                        */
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

#include "../style/css_lint.h"
#include "../view/html_component.h"
#include "lang_builder.h"

namespace HtmlUI {

namespace {

bool is_selector_function(const String &p_name) {
	static const char *names[] = { "not", "is", "where", "has", "matches", "-webkit-any", "-moz-any", "host", "host-context", "slotted", "global", "local", "current", "past", "future", "-godot-device", nullptr };
	const String n = p_name.to_lower();
	for (int i = 0; names[i]; i++) {
		if (n == names[i]) {
			return true;
		}
	}
	return false;
}

bool is_generic_family(const String &p_name) {
	static const char *names[] = { "serif", "sans-serif", "monospace", "cursive", "fantasy", "system-ui", "ui-serif", "ui-sans-serif", "ui-monospace", "ui-rounded", "emoji", "math", "fangsong", "inherit", "initial", "unset", "revert", "revert-layer", nullptr };
	const String n = p_name.to_lower();
	for (int i = 0; names[i]; i++) {
		if (n == names[i]) {
			return true;
		}
	}
	return false;
}

bool is_animation_keyword(const String &p_name) {
	static const char *names[] = { "none", "infinite", "normal", "reverse", "alternate", "alternate-reverse", "forwards", "backwards", "both", "running", "paused", "linear", "ease", "ease-in", "ease-out", "ease-in-out", "step-start", "step-end", "initial", "inherit", "unset", "revert", "revert-layer", nullptr };
	const String n = p_name.to_lower();
	for (int i = 0; names[i]; i++) {
		if (n == names[i]) {
			return true;
		}
	}
	return false;
}

bool is_hex_color(const String &p_hash) {
	const int len = p_hash.length();
	if (len != 3 && len != 4 && len != 6 && len != 8) {
		return false;
	}
	for (int i = 0; i < len; i++) {
		const char32_t c = p_hash[i];
		if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F'))) {
			return false;
		}
	}
	return true;
}

class SheetPass {
	LangBuilder &b;
	LangSheet &sheet;
	const CssToken *T = nullptr;
	int n = 0; // Tokens, without the final EOF.
	const int base;
	const String &text; // The sheet's text (local offsets).
	Vector<uint8_t> kind;
	Vector<int> last; // Index of the last token a token's kind covers (itself, unless merged).
	LangRange clip; // File offsets that belong to the region.

	LangRange g(int p_begin, int p_end) const { return LangRange(p_begin + base, p_end + base); }
	LangRange g(const SourceSpan &p_span) const { return p_span.is_valid() ? g(p_span.begin, p_span.end) : LangRange(); }

	// First token whose span begins at or after p_offset.
	int lower_bound(int p_offset) const {
		int lo = 0;
		int hi = n;
		while (lo < hi) {
			const int mid = (lo + hi) / 2;
			if (T[mid].span.begin < p_offset) {
				lo = mid + 1;
			} else {
				hi = mid;
			}
		}
		return lo;
	}

	int next_non_space(int i, int p_end) const {
		i++;
		while (i < p_end && T[i].type == CSS_TOKEN_WHITESPACE) {
			i++;
		}
		return i;
	}

	String slice(int p_begin, int p_end) const {
		if (p_begin < 0 || p_end > text.length() || p_end < p_begin) {
			return String();
		}
		return text.substr(p_begin, p_end - p_begin);
	}

	void symbol(LangSymbolKind p_kind, LangSymbolRole p_role, LangSymbolSite p_site, const String &p_name, int p_begin, int p_end, const LangRange &p_context, const String &p_detail = String()) {
		const LangRange r = g(p_begin, p_end);
		if (!clip.contains_range(r)) {
			return;
		}
		b.add_symbol(p_kind, p_role, p_site, p_name, r, p_context, p_detail);
	}

	void init_kinds();
	void mark_selector(int p_tb, int p_te, const LangRange &p_context, const String &p_selector_text);
	void mark_value(int p_tb, int p_te, const String &p_property, const LangRange &p_context, bool p_font_face);
	void mark_condition(int p_tb, int p_te);
	void mark_declaration(const CssDeclaration &p_decl, int p_shift, bool p_font_face);
	void mark_path_use(int p_token, const LangRange &p_context, const String &p_detail);
	void mark_rule(const CssRule &p_rule);
	void mark_dropped(const CssDroppedRule &p_dropped);
	void emit_tokens();
	void scan_comments(int p_begin, int p_end);
	void diagnostics();
	void outline_rule(int p_rule, int p_parent);

public:
	SheetPass(LangBuilder &p_builder, LangSheet &p_sheet, const String &p_text) :
			b(p_builder), sheet(p_sheet), base(p_sheet.base), text(p_text) {
		T = sheet.tokens.ptr();
		n = MAX(0, sheet.tokens.size() - 1);
		clip = sheet.declarations_only ? b.doc.get_regions()[sheet.region].range : LangRange(base, base + text.length());
	}

	void run(int p_outline_parent) {
		init_kinds();
		for (int i = 0; i < sheet.data.rules.size(); i++) {
			mark_rule(sheet.data.rules[i]);
		}
		for (const CssDroppedRule &d : sheet.data.dropped_rules) {
			mark_dropped(d);
		}
		emit_tokens();
		diagnostics();
		if (!sheet.declarations_only) {
			for (int top : sheet.data.top_level) {
				outline_rule(top, p_outline_parent);
			}
		}
	}
};

void SheetPass::init_kinds() {
	kind.resize(n);
	last.resize(n);
	for (int i = 0; i < n; i++) {
		last.write[i] = i;
		LangTokenKind k = TOKEN_NONE;
		switch (T[i].type) {
			case CSS_TOKEN_IDENT:
			case CSS_TOKEN_HASH:
				k = TOKEN_CSS_VALUE_KEYWORD;
				break;
			case CSS_TOKEN_FUNCTION:
				k = TOKEN_CSS_VALUE_FUNCTION;
				break;
			case CSS_TOKEN_AT_KEYWORD:
				k = TOKEN_CSS_AT_KEYWORD;
				break;
			case CSS_TOKEN_STRING:
				k = TOKEN_CSS_VALUE_STRING;
				break;
			case CSS_TOKEN_BAD_STRING:
			case CSS_TOKEN_BAD_URL:
				k = TOKEN_CSS_INVALID;
				break;
			case CSS_TOKEN_URL:
				k = TOKEN_CSS_VALUE_URL;
				break;
			case CSS_TOKEN_DELIM:
				k = TOKEN_CSS_OPERATOR;
				break;
			case CSS_TOKEN_NUMBER:
			case CSS_TOKEN_PERCENTAGE:
			case CSS_TOKEN_DIMENSION:
				k = TOKEN_CSS_VALUE_NUMBER;
				break;
			case CSS_TOKEN_WHITESPACE:
			case CSS_TOKEN_EOF:
				k = TOKEN_NONE;
				break;
			default:
				k = TOKEN_CSS_PUNCT;
				break;
		}
		kind.write[i] = k;
	}
}

void SheetPass::mark_selector(int p_tb, int p_te, const LangRange &p_context, const String &p_selector_text) {
	Vector<bool> parens; // Per open parenthesis: is its content a selector?
	auto in_selector = [&]() { return parens.is_empty() || parens[parens.size() - 1]; };
	for (int i = p_tb; i < p_te && i < n; i++) {
		const CssToken &t = T[i];
		switch (t.type) {
			case CSS_TOKEN_IDENT: {
				if (!in_selector()) {
					break; // A value (nth-child(odd)): keyword.
				}
				if (parens.is_empty() && t.value.to_lower() == "to") {
					break; // @scope (a) to (b)
				}
				kind.write[i] = TOKEN_CSS_SELECTOR_TAG;
				if (ComponentRegistry::is_valid_tag(t.value.to_lower())) {
					symbol(SYMBOL_COMPONENT, ROLE_USAGE, SITE_CSS_SELECTOR, t.value.to_lower(), t.span.begin, t.span.end, p_context, p_selector_text);
				}
			} break;
			case CSS_TOKEN_HASH: {
				if (!in_selector()) {
					break;
				}
				kind.write[i] = TOKEN_CSS_SELECTOR_ID;
				symbol(SYMBOL_ID, ROLE_USAGE, SITE_CSS_SELECTOR, t.value, t.span.begin + 1, t.span.end, p_context, p_selector_text);
			} break;
			case CSS_TOKEN_DELIM: {
				const String v = t.value;
				if (v == "." && in_selector() && i + 1 < p_te && T[i + 1].type == CSS_TOKEN_IDENT && T[i + 1].span.begin == t.span.end) {
					kind.write[i] = TOKEN_CSS_SELECTOR_CLASS;
					last.write[i] = i + 1;
					symbol(SYMBOL_CLASS, ROLE_DECLARATION, SITE_CSS_SELECTOR, T[i + 1].value, T[i + 1].span.begin, T[i + 1].span.end, p_context, p_selector_text);
					i++;
				} else if (v == "*" && in_selector()) {
					kind.write[i] = TOKEN_CSS_SELECTOR_TAG;
				} else if (v == "&" && in_selector()) {
					kind.write[i] = TOKEN_CSS_SELECTOR_NESTING;
				} else if ((v == ">" || v == "+" || v == "~") && in_selector()) {
					kind.write[i] = TOKEN_CSS_SELECTOR_COMBINATOR;
				}
			} break;
			case CSS_TOKEN_COLON: {
				if (!in_selector()) {
					kind.write[i] = TOKEN_CSS_PUNCT;
					break;
				}
				int j = i + 1;
				if (j < p_te && T[j].type == CSS_TOKEN_COLON && T[j].span.begin == t.span.end) {
					j++;
				}
				if (j < p_te && (T[j].type == CSS_TOKEN_IDENT || T[j].type == CSS_TOKEN_FUNCTION) && T[j].span.begin == T[j - 1].span.end) {
					kind.write[i] = TOKEN_CSS_SELECTOR_PSEUDO;
					last.write[i] = j;
					if (T[j].type == CSS_TOKEN_FUNCTION) {
						parens.push_back(is_selector_function(T[j].value));
					}
					i = j;
				}
			} break;
			case CSS_TOKEN_FUNCTION: {
				parens.push_back(false);
			} break;
			case CSS_TOKEN_OPEN_PAREN: {
				parens.push_back(in_selector());
			} break;
			case CSS_TOKEN_CLOSE_PAREN: {
				if (!parens.is_empty()) {
					parens.resize(parens.size() - 1);
				}
			} break;
			case CSS_TOKEN_OPEN_SQUARE: {
				int j = i + 1;
				bool seen_name = false;
				bool seen_op = false;
				for (; j < p_te && T[j].type != CSS_TOKEN_CLOSE_SQUARE; j++) {
					if (T[j].type == CSS_TOKEN_WHITESPACE) {
						continue;
					}
					if (T[j].type == CSS_TOKEN_IDENT) {
						if (!seen_name) {
							kind.write[j] = TOKEN_CSS_SELECTOR_ATTRIBUTE;
							seen_name = true;
						} else {
							kind.write[j] = TOKEN_CSS_VALUE_KEYWORD;
						}
					} else if (T[j].type == CSS_TOKEN_DELIM) {
						seen_op = true;
						kind.write[j] = TOKEN_CSS_OPERATOR;
					}
				}
				(void)seen_op;
				i = j;
			} break;
			default:
				break;
		}
	}
}

void SheetPass::mark_path_use(int p_token, const LangRange &p_context, const String &p_detail) {
	const CssToken &t = T[p_token];
	if (t.type == CSS_TOKEN_STRING) {
		symbol(SYMBOL_PATH, ROLE_USAGE, SITE_CSS_VALUE, t.value, t.span.begin + 1, MAX(t.span.begin + 1, t.span.end - 1), p_context, p_detail);
	} else if (t.type == CSS_TOKEN_URL) {
		// url( path ) : find the value's text inside the token.
		const int at = text.find(t.value, t.span.begin);
		if (at >= 0 && at + t.value.length() <= t.span.end) {
			symbol(SYMBOL_PATH, ROLE_USAGE, SITE_CSS_VALUE, t.value, at, at + t.value.length(), p_context, p_detail);
		}
	}
}

void SheetPass::mark_condition(int p_tb, int p_te) {
	int depth = 0;
	for (int i = p_tb; i < p_te && i < n; i++) {
		const CssTokenType type = T[i].type;
		if (type == CSS_TOKEN_OPEN_PAREN || type == CSS_TOKEN_FUNCTION) {
			depth++;
		} else if (type == CSS_TOKEN_CLOSE_PAREN) {
			depth--;
		} else if (type == CSS_TOKEN_IDENT && depth > 0) {
			const int next = next_non_space(i, p_te);
			if (next < p_te && T[next].type == CSS_TOKEN_COLON) {
				kind.write[i] = TOKEN_CSS_PROPERTY;
			}
		}
	}
}

void SheetPass::mark_value(int p_tb, int p_te, const String &p_property, const LangRange &p_context, bool p_font_face) {
	Vector<String> functions;
	const bool animation_name = p_property == "animation-name";
	const bool animation = p_property == "animation";
	const bool font_family = p_property == "font-family";
	int part_begin = -1; // font-family: the current comma separated part
	int part_end = -1;
	String part_name;
	int part_tokens = 0;
	auto flush_family = [&]() {
		if (part_begin >= 0 && part_tokens > 0 && !part_name.is_empty() && !is_generic_family(part_name)) {
			symbol(SYMBOL_FONT_FAMILY, p_font_face ? ROLE_DECLARATION : ROLE_USAGE, SITE_CSS_VALUE, part_name, part_begin, part_end, p_context, p_property);
		}
		part_begin = -1;
		part_end = -1;
		part_name = String();
		part_tokens = 0;
	};
	for (int i = p_tb; i < p_te && i < n; i++) {
		const CssToken &t = T[i];
		const bool top = functions.is_empty();
		switch (t.type) {
			case CSS_TOKEN_FUNCTION: {
				const String name = t.value.to_lower();
				functions.push_back(name);
				if (name == "var") {
					const int next = next_non_space(i, p_te);
					if (next < p_te && T[next].type == CSS_TOKEN_IDENT && T[next].value.begins_with("--")) {
						kind.write[next] = TOKEN_CSS_VAR_NAME;
						symbol(SYMBOL_CUSTOM_PROPERTY, ROLE_USAGE, SITE_CSS_VALUE, T[next].value, T[next].span.begin, T[next].span.end, p_context, p_property);
					}
				}
			} break;
			case CSS_TOKEN_OPEN_PAREN:
				functions.push_back(String());
				break;
			case CSS_TOKEN_CLOSE_PAREN:
				if (!functions.is_empty()) {
					functions.resize(functions.size() - 1);
				}
				break;
			case CSS_TOKEN_HASH:
				if (is_hex_color(t.value)) {
					kind.write[i] = TOKEN_CSS_VALUE_COLOR;
				}
				break;
			case CSS_TOKEN_URL:
				mark_path_use(i, p_context, "url()");
				break;
			case CSS_TOKEN_STRING:
				if (!functions.is_empty() && (functions[functions.size() - 1] == "url" || functions[functions.size() - 1] == "src")) {
					mark_path_use(i, p_context, "url()");
				}
				break;
			case CSS_TOKEN_IDENT:
				if (top && (animation_name || animation) && !is_animation_keyword(t.value)) {
					symbol(SYMBOL_KEYFRAMES, ROLE_USAGE, SITE_CSS_VALUE, t.value, t.span.begin, t.span.end, p_context, p_property);
				}
				break;
			default:
				break;
		}
		if (font_family && top) {
			if (t.type == CSS_TOKEN_COMMA) {
				flush_family();
			} else if (t.type == CSS_TOKEN_STRING) {
				flush_family();
				part_begin = t.span.begin + 1;
				part_end = MAX(part_begin, t.span.end - 1);
				part_name = t.value;
				part_tokens = 1;
			} else if (t.type == CSS_TOKEN_IDENT) {
				if (part_begin < 0) {
					part_begin = t.span.begin;
				}
				part_end = t.span.end;
				part_name += (part_tokens > 0 ? " " : "") + t.value;
				part_tokens++;
			}
		}
	}
	if (font_family) {
		flush_family();
	}
}

void SheetPass::mark_declaration(const CssDeclaration &p_decl, int p_shift, bool p_font_face) {
	const int name_index = lower_bound(p_decl.span.begin + p_shift);
	if (name_index >= n || T[name_index].type != CSS_TOKEN_IDENT) {
		return;
	}
	const CssToken &name_token = T[name_index];
	const String name = String(p_decl.name);
	const bool custom = name.begins_with("--");
	kind.write[name_index] = custom ? TOKEN_CSS_CUSTOM_PROPERTY : TOKEN_CSS_PROPERTY;
	const LangRange decl_ctx = g(p_decl.span.begin + p_shift, p_decl.span.end + p_shift);
	String value_text;
	if (p_decl.value_span.is_valid() && p_decl.value_span.end > p_decl.value_span.begin) {
		value_text = slice(p_decl.value_span.begin + p_shift, p_decl.value_span.end + p_shift).strip_edges();
	}
	if (custom) {
		symbol(SYMBOL_CUSTOM_PROPERTY, ROLE_DECLARATION, SITE_CSS_DECLARATION_NAME, name, name_token.span.begin, name_token.span.end, decl_ctx, value_text);
	}
	if (p_decl.value_span.is_valid() && p_decl.value_span.end > p_decl.value_span.begin) {
		const int tb = lower_bound(p_decl.value_span.begin + p_shift);
		const int te = lower_bound(p_decl.value_span.end + p_shift);
		mark_value(tb, te, name, decl_ctx, p_font_face);
	}
	if (p_decl.important) {
		// `!important` after the value: the '!' and the identifier (white space may sit between).
		int bang = lower_bound(p_decl.value_span.end + p_shift);
		if (!p_decl.value_span.is_valid()) {
			bang = n;
		}
		for (; bang < n && T[bang].span.begin < p_decl.span.end + p_shift; bang++) {
			if (T[bang].type == CSS_TOKEN_DELIM && T[bang].value == "!") {
				const int word = next_non_space(bang, n);
				if (word < n && T[word].type == CSS_TOKEN_IDENT) {
					kind.write[bang] = TOKEN_CSS_IMPORTANT;
					last.write[bang] = word;
				}
				break;
			}
		}
	}
}

void SheetPass::mark_rule(const CssRule &p_rule) {
	const LangRange ctx = g(p_rule.span);
	int prelude_tb = 0;
	int prelude_te = 0;
	String prelude_text;
	if (p_rule.prelude_span.is_valid() && p_rule.prelude_span.end > p_rule.prelude_span.begin) {
		prelude_tb = lower_bound(p_rule.prelude_span.begin);
		prelude_te = lower_bound(p_rule.prelude_span.end);
		prelude_text = slice(p_rule.prelude_span.begin, p_rule.prelude_span.end).strip_edges();
	}
	bool font_face = false;
	switch (p_rule.type) {
		case CSS_RULE_STYLE:
			mark_selector(prelude_tb, prelude_te, ctx, prelude_text);
			break;
		case CSS_RULE_KEYFRAMES: {
			if (prelude_tb < prelude_te && prelude_te - prelude_tb >= 1) {
				const CssToken &t = T[prelude_tb];
				kind.write[prelude_tb] = TOKEN_CSS_AT_NAME;
				if (t.type == CSS_TOKEN_STRING) {
					symbol(SYMBOL_KEYFRAMES, ROLE_DECLARATION, SITE_CSS_AT_RULE, p_rule.at().name, t.span.begin + 1, MAX(t.span.begin + 1, t.span.end - 1), ctx, "@keyframes");
				} else {
					symbol(SYMBOL_KEYFRAMES, ROLE_DECLARATION, SITE_CSS_AT_RULE, p_rule.at().name, t.span.begin, t.span.end, ctx, "@keyframes");
				}
			}
			for (const CssKeyframe &k : p_rule.at().keyframes) {
				// The selector part: up to the '{'.
				for (int i = lower_bound(k.span.begin); i < n && T[i].type != CSS_TOKEN_OPEN_CURLY; i++) {
					if (T[i].type == CSS_TOKEN_IDENT || T[i].type == CSS_TOKEN_PERCENTAGE) {
						kind.write[i] = TOKEN_CSS_KEYFRAME_SELECTOR;
					}
				}
				for (const CssDeclaration &d : k.declarations) {
					mark_declaration(d, 0, false);
				}
			}
		} break;
		case CSS_RULE_FONT_FACE:
			font_face = true;
			break;
		case CSS_RULE_PROPERTY: {
			if (prelude_tb < prelude_te) {
				const CssToken &t = T[prelude_tb];
				kind.write[prelude_tb] = TOKEN_CSS_AT_NAME;
				symbol(SYMBOL_CUSTOM_PROPERTY, ROLE_DECLARATION, SITE_CSS_AT_RULE, p_rule.at().name, t.span.begin, t.span.end, ctx, "@property");
			}
		} break;
		case CSS_RULE_COUNTER_STYLE:
		case CSS_RULE_POSITION_TRY: {
			if (prelude_tb < prelude_te) {
				kind.write[prelude_tb] = TOKEN_CSS_AT_NAME;
			}
		} break;
		case CSS_RULE_LAYER: {
			for (int i = prelude_tb; i < prelude_te; i++) {
				if (T[i].type == CSS_TOKEN_IDENT) {
					kind.write[i] = TOKEN_CSS_AT_NAME;
				}
			}
		} break;
		case CSS_RULE_CONTAINER: {
			if (!p_rule.at().name.is_empty() && prelude_tb < prelude_te) {
				kind.write[prelude_tb] = TOKEN_CSS_AT_NAME;
			}
			mark_condition(prelude_tb, prelude_te);
		} break;
		case CSS_RULE_MEDIA:
		case CSS_RULE_SUPPORTS:
		case CSS_RULE_STARTING_STYLE:
			mark_condition(prelude_tb, prelude_te);
			break;
		case CSS_RULE_IMPORT: {
			for (int i = prelude_tb; i < prelude_te; i++) {
				if (T[i].type == CSS_TOKEN_STRING || T[i].type == CSS_TOKEN_URL) {
					mark_path_use(i, ctx, "@import");
					break;
				}
				if (T[i].type == CSS_TOKEN_FUNCTION) {
					for (int j = i + 1; j < prelude_te; j++) {
						if (T[j].type == CSS_TOKEN_STRING) {
							mark_path_use(j, ctx, "@import");
							break;
						}
					}
					break;
				}
			}
		} break;
		case CSS_RULE_SCOPE:
			mark_selector(prelude_tb, prelude_te, ctx, prelude_text);
			break;
		default:
			break;
	}
	for (const CssDeclaration &d : p_rule.declarations) {
		mark_declaration(d, 0, font_face);
	}
}

void SheetPass::mark_dropped(const CssDroppedRule &p_dropped) {
	const LangRange ctx = g(p_dropped.span);
	if (p_dropped.at_rule && p_dropped.at_name == StringName("import") && p_dropped.prelude_span.is_valid() && p_dropped.prelude_span.end > p_dropped.prelude_span.begin) {
		// An @import the parser dropped (it came after another rule, or names an invalid layer) still names a file: go to it, link it, and
		// count it as a use of the file, as when it is read. The problem list says why the browser ignores it.
		const int tb = lower_bound(p_dropped.prelude_span.begin);
		const int te = lower_bound(p_dropped.prelude_span.end);
		for (int i = tb; i < te && i < n; i++) {
			if (T[i].type == CSS_TOKEN_STRING || T[i].type == CSS_TOKEN_URL) {
				mark_path_use(i, ctx, "@import");
				break;
			}
			if (T[i].type == CSS_TOKEN_FUNCTION) {
				for (int j = i + 1; j < te; j++) {
					if (T[j].type == CSS_TOKEN_STRING) {
						mark_path_use(j, ctx, "@import");
						break;
					}
				}
				break;
			}
		}
	}
	if (!p_dropped.at_rule && p_dropped.prelude_span.is_valid() && p_dropped.prelude_span.end > p_dropped.prelude_span.begin) {
		mark_selector(lower_bound(p_dropped.prelude_span.begin), lower_bound(p_dropped.prelude_span.end), ctx, slice(p_dropped.prelude_span.begin, p_dropped.prelude_span.end).strip_edges());
	}
	// The declarations inside a dropped rule are still written code: colour them, and count their var() uses.
	if (!p_dropped.at_rule && p_dropped.block_span.is_valid() && p_dropped.block_span.end - p_dropped.block_span.begin >= 2) {
		const int inner_begin = p_dropped.block_span.begin + 1;
		int inner_end = p_dropped.block_span.end;
		if (inner_end > inner_begin && text[inner_end - 1] == '}') {
			inner_end--;
		}
		Vector<CssDeclaration> decls;
		css_parse_declaration_list(slice(inner_begin, inner_end), decls);
		for (const CssDeclaration &d : decls) {
			mark_declaration(d, inner_begin, false);
		}
	}
}

void SheetPass::scan_comments(int p_begin, int p_end) {
	int i = p_begin;
	while (i < p_end) {
		if (text[i] == '/' && i + 1 < text.length() && text[i + 1] == '*') {
			const int close = text.find("*/", i + 2);
			const int end = close < 0 ? text.length() : close + 2;
			b.emit(i + base, end + base, TOKEN_CSS_COMMENT, sheet.region);
			if (close < 0 && clip.contains(i + base)) {
				b.add_diagnostic(SEVERITY_ERROR, LangRange(i + base, MIN(i + 2, end) + base), "css.unclosed-comment", "This comment is never closed by `*/`.");
			}
			i = end;
		} else {
			i++;
		}
	}
}

void SheetPass::emit_tokens() {
	const int before = b.tokens.size();
	int prev_end = 0;
	for (int i = 0; i < n;) {
		const CssToken &t = T[i];
		if (t.span.begin > prev_end) {
			scan_comments(prev_end, t.span.begin);
		}
		if (t.type == CSS_TOKEN_WHITESPACE) {
			prev_end = MAX(prev_end, t.span.end);
			i++;
			continue;
		}
		const int j = last[i];
		b.emit(t.span.begin + base, T[j].span.end + base, (LangTokenKind)kind[i], sheet.region);
		prev_end = T[j].span.end;
		i = j + 1;
	}
	if (prev_end < text.length()) {
		scan_comments(prev_end, text.length());
	}
	if (sheet.declarations_only) {
		// Keep what sits inside the attribute's value; the wrapper `*{` and `}` are not in the file.
		// Only this sheet's tokens (from `before` on) are looked at, and compacted in place: a file with a style attribute on every
		// element used to copy all the tokens so far once per attribute, which made analysing it quadratic (task 286).
		int out = before;
		for (int i = before; i < b.tokens.size(); i++) {
			if (b.tokens[i].begin >= clip.begin && b.tokens[i].end <= clip.end) {
				b.tokens.write[out++] = b.tokens[i];
			}
		}
		b.tokens.resize(out);
	}
}

// True when every selector of the list starts with `:host` or `:host(...)` (not `:host-context()`).
static bool _is_host_selector(const String &p_selector) {
	const Vector<String> parts = p_selector.split(",");
	if (parts.is_empty()) {
		return false;
	}
	for (const String &part : parts) {
		const String sel = part.strip_edges();
		if (!sel.begins_with(":host") || sel.begins_with(":host-")) {
			return false;
		}
	}
	return true;
}

void SheetPass::diagnostics() {
	Vector<CssWarning> warnings;
	css_lint_sheet(sheet.data, warnings);
	// A component's template may style its host with `:host` and `:host(<compound>)`: the engine rewrites those when the component is made
	// (html_ui_scope_component_css), so this plain parse of the file would call them invalid selectors. A file named like a component
	// (<tag>.html) gets them let through; :host-context() and the rest are still reported.
	const String own_path = b.doc.get_path();
	const bool is_component_file = own_path.get_extension().to_lower() == "html" && ComponentRegistry::is_valid_tag(own_path.get_file().get_basename());
	for (const CssWarning &w : warnings) {
		if (is_component_file && w.kind == CssWarning::INVALID_SELECTOR) {
			bool host_rule = false;
			for (const CssDroppedRule &dropped : sheet.data.dropped_rules) {
				if (!dropped.at_rule && dropped.prelude_span.is_valid() && dropped.prelude_span.begin == (w.range_begin >= 0 ? w.range_begin : w.offset)) {
					host_rule = _is_host_selector(slice(dropped.prelude_span.begin, dropped.prelude_span.end));
					break;
				}
			}
			if (host_rule) {
				continue;
			}
		}
		int begin = w.range_begin;
		int end = w.range_end;
		if (begin < 0) {
			begin = w.offset;
			end = begin;
			if (w.kind == CssWarning::INVALID_SELECTOR) {
				for (const CssDroppedRule &d : sheet.data.dropped_rules) {
					if (!d.at_rule && d.prelude_span.is_valid() && d.prelude_span.begin == w.offset) {
						end = d.prelude_span.end;
						break;
					}
				}
			}
			if (end <= begin) {
				const int idx = lower_bound(begin);
				if (idx < n && T[idx].span.begin == begin) {
					end = T[idx].span.end;
				} else if (begin >= text.length()) {
					begin = MAX(0, text.length() - 1);
					end = text.length();
				} else {
					end = begin + 1;
				}
			}
		}
		const LangRange r = g(begin, end);
		if (!clip.contains_range(r)) {
			continue;
		}
		LangDiagnostic d;
		d.range = r;
		d.message = w.message;
		d.property = w.property;
		d.value = w.value;
		d.selector = sheet.declarations_only ? String() : w.selector;
		switch (w.kind) {
			case CssWarning::SYNTAX:
				d.severity = SEVERITY_ERROR;
				d.code = "css.syntax";
				break;
			case CssWarning::INVALID_SELECTOR:
				d.severity = SEVERITY_ERROR;
				d.code = "css.invalid-selector";
				break;
			case CssWarning::UNKNOWN_PROPERTY:
				d.severity = SEVERITY_WARNING;
				d.code = "css.unknown-property";
				break;
			case CssWarning::INVALID_VALUE:
				d.severity = SEVERITY_WARNING;
				d.code = "css.invalid-value";
				break;
			case CssWarning::UNSUPPORTED_AT_RULE:
				d.severity = SEVERITY_WARNING;
				d.code = "css.unsupported-at-rule";
				break;
			case CssWarning::UNKNOWN_MEDIA_FEATURE:
				d.severity = SEVERITY_WARNING;
				d.code = "css.unknown-media-feature";
				break;
		}
		b.diagnostics.push_back(d);
	}
}

void SheetPass::outline_rule(int p_rule, int p_parent) {
	const CssRule &r = sheet.data.rules[p_rule];
	LangOutlineKind kind_of = OUTLINE_STYLE_RULE;
	String name;
	LangRange selection = g(r.prelude_span);
	const bool synthetic = r.type == CSS_RULE_STYLE && !r.prelude_span.is_valid();
	switch (r.type) {
		case CSS_RULE_STYLE:
			name = slice(r.prelude_span.begin, r.prelude_span.end).strip_edges();
			break;
		case CSS_RULE_KEYFRAMES:
			kind_of = OUTLINE_KEYFRAMES;
			name = "@keyframes " + r.at().name;
			break;
		case CSS_RULE_FONT_FACE:
			kind_of = OUTLINE_FONT_FACE;
			name = "@font-face";
			for (const CssDeclaration &d : r.declarations) {
				if (String(d.name) == "font-family") {
					name += " " + slice(d.value_span.begin, d.value_span.end).strip_edges();
				}
			}
			break;
		case CSS_RULE_PROPERTY:
			kind_of = OUTLINE_PROPERTY;
			name = "@property " + r.at().name;
			break;
		default:
			kind_of = OUTLINE_AT_RULE;
			name = "@" + String(r.at().at_name);
			if (r.prelude_span.is_valid() && r.prelude_span.end > r.prelude_span.begin) {
				name += " " + slice(r.prelude_span.begin, r.prelude_span.end).strip_edges();
			}
			break;
	}
	name = name.replace("\n", " ").replace("\t", " ").replace("\r", " ");
	if (!selection.is_valid()) {
		selection = g(r.span.begin, MIN(r.span.begin + 1 + String(r.at().at_name).length(), r.span.end));
	}
	int self = p_parent;
	if (!synthetic) {
		self = b.add_outline(kind_of, name, String(), g(r.span), selection, p_parent);
	}
	for (const CssDeclaration &d : r.declarations) {
		const String dn = String(d.name);
		if (dn.begins_with("--")) {
			b.add_outline(OUTLINE_CUSTOM_PROPERTY, dn, slice(d.value_span.begin, d.value_span.end).strip_edges(), g(d.span), g(d.span.begin, d.span.begin + dn.length()), self);
		}
	}
	for (int c : r.at().child_rules) {
		outline_rule(c, self);
	}
	for (int c : r.nested_rules) {
		outline_rule(c, self);
	}
}

} // namespace

int LangBuilder::add_sheet(int p_region, int p_base, const String &p_local_text, bool p_declarations_only, int p_outline_parent) {
	doc.sheets.push_back(LangSheet());
	const int index = doc.sheets.size() - 1;
	LangSheet &sheet = doc.sheets.write[index];
	sheet.region = p_region;
	sheet.base = p_base;
	sheet.declarations_only = p_declarations_only;
	css_parse_stylesheet(p_local_text, sheet.data);
	css_tokenize(p_local_text, sheet.tokens);
	doc.regions.write[p_region].sheet = index;
	SheetPass pass(*this, sheet, p_local_text);
	pass.run(p_outline_parent);
	return index;
}

} // namespace HtmlUI
