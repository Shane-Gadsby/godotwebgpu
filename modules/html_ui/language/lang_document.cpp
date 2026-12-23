/**************************************************************************/
/*  lang_document.cpp                                                     */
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

#include "../view/html_component.h"
#include "lang_builder.h"
#include "lang_catalog.h"
#include "lang_script_tokens.h"

#include "core/templates/hash_set.h"
#include "core/templates/sort_array.h"

namespace HtmlUI {

// `Menu` in `%Menu.open()`: a `%` that is not a modulo (nothing before it that ends an operand).
static bool is_unique_node_root(const Vector<LangExprToken> &p_tokens, int p_index) {
	if (p_index < 1 || p_tokens[p_index - 1].kind != TOKEN_EXPR_OPERATOR || p_tokens[p_index - 1].text != "%") {
		return false;
	}
	if (p_index < 2) {
		return true;
	}
	const LangExprToken &before = p_tokens[p_index - 2];
	const bool ends_operand = before.kind == TOKEN_EXPR_IDENT || before.kind == TOKEN_EXPR_NUMBER || before.kind == TOKEN_EXPR_STRING || (before.kind == TOKEN_EXPR_PUNCT && (before.text == ")" || before.text == "]" || before.text == "}"));
	return !ends_operand;
}

bool lang_is_space(char32_t p_c) {
	return p_c == ' ' || p_c == '\t' || p_c == '\n' || p_c == '\r' || p_c == '\f';
}

LangRange lang_trim_range(const String &p_text, int p_begin, int p_end) {
	while (p_begin < p_end && lang_is_space(p_text[p_begin])) {
		p_begin++;
	}
	while (p_end > p_begin && lang_is_space(p_text[p_end - 1])) {
		p_end--;
	}
	return LangRange(p_begin, p_end);
}

const char *lang_token_kind_name(LangTokenKind p_kind) {
	switch (p_kind) {
		case TOKEN_NONE:
			return "none";
		case TOKEN_HTML_TEXT:
			return "html.text";
		case TOKEN_HTML_COMMENT:
			return "html.comment";
		case TOKEN_HTML_DIRECTIVE:
			return "html.directive";
		case TOKEN_HTML_TAG_PUNCT:
			return "html.tag.punct";
		case TOKEN_HTML_TAG_NAME:
			return "html.tag.name";
		case TOKEN_HTML_ATTRIBUTE_NAME:
			return "html.attribute.name";
		case TOKEN_HTML_BIND_NAME:
			return "html.attribute.bind";
		case TOKEN_HTML_ON_NAME:
			return "html.attribute.on";
		case TOKEN_HTML_ATTRIBUTE_EQ:
			return "html.attribute.eq";
		case TOKEN_HTML_ATTRIBUTE_VALUE:
			return "html.attribute.value";
		case TOKEN_HTML_CLASS_NAME:
			return "html.class";
		case TOKEN_SCRIPT_TEXT:
			return "script.text";
		case TOKEN_SCRIPT_COMMENT:
			return "script.comment";
		case TOKEN_SCRIPT_KEYWORD:
			return "script.keyword";
		case TOKEN_SCRIPT_STRING:
			return "script.string";
		case TOKEN_SCRIPT_NUMBER:
			return "script.number";
		case TOKEN_SCRIPT_PUNCT:
			return "script.punct";
		case TOKEN_CSS_COMMENT:
			return "css.comment";
		case TOKEN_CSS_AT_KEYWORD:
			return "css.at.keyword";
		case TOKEN_CSS_AT_NAME:
			return "css.at.name";
		case TOKEN_CSS_SELECTOR_TAG:
			return "css.selector.tag";
		case TOKEN_CSS_SELECTOR_CLASS:
			return "css.selector.class";
		case TOKEN_CSS_SELECTOR_ID:
			return "css.selector.id";
		case TOKEN_CSS_SELECTOR_PSEUDO:
			return "css.selector.pseudo";
		case TOKEN_CSS_SELECTOR_ATTRIBUTE:
			return "css.selector.attribute";
		case TOKEN_CSS_SELECTOR_COMBINATOR:
			return "css.selector.combinator";
		case TOKEN_CSS_SELECTOR_NESTING:
			return "css.selector.nesting";
		case TOKEN_CSS_KEYFRAME_SELECTOR:
			return "css.keyframe.selector";
		case TOKEN_CSS_PROPERTY:
			return "css.property";
		case TOKEN_CSS_CUSTOM_PROPERTY:
			return "css.property.custom";
		case TOKEN_CSS_VAR_NAME:
			return "css.var.name";
		case TOKEN_CSS_VALUE_KEYWORD:
			return "css.value.keyword";
		case TOKEN_CSS_VALUE_NUMBER:
			return "css.value.number";
		case TOKEN_CSS_VALUE_STRING:
			return "css.value.string";
		case TOKEN_CSS_VALUE_COLOR:
			return "css.value.color";
		case TOKEN_CSS_VALUE_URL:
			return "css.value.url";
		case TOKEN_CSS_VALUE_FUNCTION:
			return "css.value.function";
		case TOKEN_CSS_OPERATOR:
			return "css.operator";
		case TOKEN_CSS_IMPORTANT:
			return "css.important";
		case TOKEN_CSS_PUNCT:
			return "css.punct";
		case TOKEN_CSS_INVALID:
			return "css.invalid";
		case TOKEN_EXPR_IDENT:
			return "expr.ident";
		case TOKEN_EXPR_KEYWORD:
			return "expr.keyword";
		case TOKEN_EXPR_NUMBER:
			return "expr.number";
		case TOKEN_EXPR_STRING:
			return "expr.string";
		case TOKEN_EXPR_OPERATOR:
			return "expr.operator";
		case TOKEN_EXPR_PUNCT:
			return "expr.punct";
		case TOKEN_EXPR_DELIMITER:
			return "expr.delimiter";
		case TOKEN_KIND_COUNT:
			break;
	}
	return "none";
}

// ---- LangDocument ----

LangFileKind LangDocument::file_kind_for_path(const String &p_path) {
	const String ext = p_path.get_extension().to_lower();
	if (ext == "html" || ext == "htm") {
		return FILE_HTML;
	}
	if (ext == "css") {
		return FILE_CSS;
	}
	if (ext == "gd" || ext == "gdb") {
		return FILE_SCRIPT;
	}
	if (ext == "tscn" || ext == "tres") {
		return FILE_SCENE;
	}
	return FILE_UNKNOWN;
}

String LangDocument::get_text_in(const LangRange &p_range) const {
	if (!p_range.is_valid() || p_range.end > text.length()) {
		return String();
	}
	return text.substr(p_range.begin, p_range.end - p_range.begin);
}

Ref<LangDocument> LangDocument::analyse(const String &p_path, const String &p_text, uint64_t p_version) {
	Ref<LangDocument> doc;
	doc.instantiate();
	doc->path = p_path;
	doc->text = p_text;
	doc->version = p_version;
	doc->file_kind = file_kind_for_path(p_path);
	doc->lines = LineIndex(p_text);
	LangBuilder builder(*doc.ptr());
	builder.run();
	return doc;
}

// ---- LangBuilder: collecting ----

void LangBuilder::emit(int p_begin, int p_end, LangTokenKind p_kind, int p_region) {
	if (p_end <= p_begin || p_begin < 0) {
		return;
	}
	LangToken t;
	t.begin = p_begin;
	t.end = MIN(p_end, src.length());
	t.kind = p_kind;
	t.region = p_region;
	if (t.end > t.begin) {
		tokens.push_back(t);
	}
}

int LangBuilder::add_region(LangRegionKind p_kind, const LangRange &p_range, int p_node, const String &p_attribute) {
	LangRegion r;
	r.kind = p_kind;
	r.range = p_range;
	r.node = p_node;
	r.attribute = p_attribute;
	doc.regions.push_back(r);
	return doc.regions.size() - 1;
}

void LangBuilder::add_symbol(LangSymbolKind p_kind, LangSymbolRole p_role, LangSymbolSite p_site, const String &p_name, const LangRange &p_range, const LangRange &p_context, const String &p_detail) {
	if (p_name.is_empty() || !p_range.is_valid()) {
		return;
	}
	LangSymbol s;
	s.kind = p_kind;
	s.role = p_role;
	s.site = p_site;
	s.name = p_name;
	s.range = p_range;
	s.context = p_context;
	s.detail = p_detail;
	symbols.push_back(s);
}

void LangBuilder::add_diagnostic(LangSeverity p_severity, const LangRange &p_range, const String &p_code, const String &p_message) {
	LangDiagnostic d;
	d.severity = p_severity;
	d.range = p_range;
	d.code = p_code;
	d.message = p_message;
	diagnostics.push_back(d);
}

int LangBuilder::add_outline(LangOutlineKind p_kind, const String &p_name, const String &p_detail, const LangRange &p_range, const LangRange &p_selection, int p_parent) {
	LangOutlineItem item;
	item.kind = p_kind;
	item.name = p_name;
	item.detail = p_detail;
	item.range = p_range;
	item.selection = p_selection;
	item.parent = p_parent;
	outline.push_back(item);
	return outline.size() - 1;
}

namespace {

struct TokenLess {
	bool operator()(const LangToken &a, const LangToken &b) const {
		return a.begin != b.begin ? a.begin < b.begin : a.end < b.end;
	}
};
struct SymbolLess {
	bool operator()(const LangSymbol &a, const LangSymbol &b) const {
		if (a.range.begin != b.range.begin) {
			return a.range.begin < b.range.begin;
		}
		if (a.range.end != b.range.end) {
			return a.range.end < b.range.end;
		}
		if (a.kind != b.kind) {
			return a.kind < b.kind;
		}
		return a.role < b.role;
	}
};
struct DiagnosticLess {
	bool operator()(const LangDiagnostic &a, const LangDiagnostic &b) const {
		if (a.range.begin != b.range.begin) {
			return a.range.begin < b.range.begin;
		}
		if (a.range.end != b.range.end) {
			return a.range.end < b.range.end;
		}
		return a.code < b.code;
	}
};

} // namespace

void LangBuilder::run() {
	switch (doc.file_kind) {
		case FILE_HTML:
			run_html_file();
			break;
		case FILE_CSS:
			run_css_file();
			break;
		case FILE_SCRIPT:
			run_script_file();
			break;
		case FILE_SCENE:
			run_scene_file();
			break;
		case FILE_UNKNOWN:
			break;
	}
	finish();
}

void LangBuilder::finish() {
	tokens.sort_custom<TokenLess>();
	symbols.sort_custom<SymbolLess>();
	diagnostics.sort_custom<DiagnosticLess>();
	doc.tokens = tokens;
	doc.symbols = symbols;
	doc.diagnostics = diagnostics;
	doc.outline = outline;
	if (doc.file_kind == FILE_HTML || doc.file_kind == FILE_CSS) {
		Vector<StylesheetVariables::ParsedSheet> parsed;
		for (int i = 0; i < doc.sheets.size(); i++) {
			if (doc.sheets[i].declarations_only) {
				continue; // style="--x: 1": a declaration of its own element, not a sheet's variable.
			}
			StylesheetVariables::ParsedSheet p;
			p.sheet = &doc.sheets[i].data;
			p.base = doc.sheets[i].base;
			parsed.push_back(p);
		}
		doc.variables = StylesheetVariables::scan_parsed(doc.text, doc.path, parsed);
	}
	doc.variables.path = doc.path;
}

void LangBuilder::run_css_file() {
	const int region = add_region(REGION_CSS_SHEET, LangRange(0, src.length()), -1, String());
	add_sheet(region, 0, src, false, -1);
}

void LangBuilder::run_script_file() {
	add_region(REGION_HTML, LangRange(0, src.length()), -1, String());
	lang_scan_script(src, doc.script);
	for (const LangScriptItem &item : doc.script.items) {
		const LangSymbolKind kind = item.kind == LangScriptItem::FUNC ? SYMBOL_HANDLER : SYMBOL_MEMBER;
		add_symbol(kind, ROLE_DECLARATION, SITE_SCRIPT, item.name, item.name_range, item.range, item.detail);
		add_outline(item.kind == LangScriptItem::FUNC ? OUTLINE_SCRIPT_FUNCTION : OUTLINE_SCRIPT_MEMBER, item.name, item.detail, item.range, item.name_range, -1);
	}
	// The strings the script hands to HtmlView and HtmlElement (query_selector(".card")): uses of classes, ids and custom properties.
	Vector<LangStringUse> uses;
	lang_scan_script_strings(src, uses);
	add_string_uses(uses);
}

void LangBuilder::run_scene_file() {
	add_region(REGION_HTML, LangRange(0, src.length()), -1, String());
	lang_scan_scene_screens(src, doc.screens);
	if (!lang_scene_has_html_content(src)) {
		return;
	}
	Vector<LangStringUse> uses;
	lang_scan_scene_strings(src, uses);
	add_string_uses(uses);
}

void LangBuilder::add_string_uses(const Vector<LangStringUse> &p_uses) {
	for (const LangStringUse &use : p_uses) {
		Vector<LangSymbol> found;
		lang_embedded_symbols(use, found);
		for (const LangSymbol &s : found) {
			add_symbol(s.kind, s.role, s.site, s.name, s.range, s.context, s.detail);
		}
	}
}

// ---- HTML ----

namespace {

bool is_void_or_optional_end(const String &p_tag) {
	if (HtmlSourceTree::is_void_tag(p_tag)) {
		return true;
	}
	static const char *optional[] = { "p", "li", "dt", "dd", "tr", "td", "th", "option", "optgroup", "thead", "tbody", "tfoot", "colgroup", "html", "head", "body", "rb", "rt", "rp", "rtc", nullptr };
	for (int i = 0; optional[i]; i++) {
		if (p_tag == optional[i]) {
			return true;
		}
	}
	return false;
}

bool interpolation_excluded_tag(const String &p_tag) {
	return p_tag == "script" || p_tag == "style" || p_tag == "textarea" || p_tag == "title" || p_tag == "code" || p_tag == "kbd" || p_tag == "samp";
}

// The end (token index, inclusive) of the path that starts at the identifier p_root: `.name` and `[...]` parts.
int forward_path_end(const Vector<LangExprToken> &p_tokens, int p_root) {
	int i = p_root;
	while (i + 1 < p_tokens.size()) {
		const LangExprToken &next = p_tokens[i + 1];
		if (next.kind == TOKEN_EXPR_PUNCT && next.text == "." && i + 2 < p_tokens.size() && p_tokens[i + 2].kind == TOKEN_EXPR_IDENT) {
			i += 2;
		} else if (next.kind == TOKEN_EXPR_PUNCT && next.text == "[") {
			int depth = 0;
			int k = i + 1;
			for (; k < p_tokens.size(); k++) {
				if (p_tokens[k].kind == TOKEN_EXPR_PUNCT && p_tokens[k].text == "[") {
					depth++;
				} else if (p_tokens[k].kind == TOKEN_EXPR_PUNCT && p_tokens[k].text == "]") {
					depth--;
					if (depth == 0) {
						break;
					}
				}
			}
			if (k >= p_tokens.size()) {
				break;
			}
			i = k;
		} else {
			break;
		}
	}
	return i;
}

} // namespace

void LangBuilder::run_html_file() {
	doc.tree = HtmlSourceTree::scan(src);
	add_region(REGION_HTML, LangRange(0, src.length()), 0, String());
	for (const SourceSpan &d : doc.tree.directives) {
		emit_range(d, TOKEN_HTML_DIRECTIVE, 0);
	}
	for (const HtmlStrayEndTag &s : doc.tree.stray_end_tags) {
		emit(s.span.begin, s.span.begin + 2, TOKEN_HTML_TAG_PUNCT, 0);
		int nb = s.span.begin + 2;
		while (nb < s.span.end && lang_is_space(src[nb])) {
			nb++;
		}
		int ne = nb;
		while (ne < s.span.end && !lang_is_space(src[ne]) && src[ne] != '>') {
			ne++;
		}
		emit(nb, ne, TOKEN_HTML_TAG_NAME, 0);
		if (s.span.end > 0 && src[s.span.end - 1] == '>') {
			emit(s.span.end - 1, s.span.end, TOKEN_HTML_TAG_PUNCT, 0);
		}
	}
	walk_children(0, -1);
	html_diagnostics();
}

void LangBuilder::walk_children(int p_node, int p_outline_parent) {
	const HtmlSourceNode &parent = doc.tree.nodes[p_node];
	for (int i = 0; i < parent.children.size(); i++) {
		const int child = parent.children[i];
		const HtmlSourceNode &n = doc.tree.nodes[child];
		switch (n.type) {
			case HtmlSourceNode::ELEMENT:
				element(child, p_outline_parent);
				break;
			case HtmlSourceNode::TEXT:
				text_node(child, parent);
				break;
			case HtmlSourceNode::COMMENT:
				emit_range(n.span, TOKEN_HTML_COMMENT, 0);
				break;
			default:
				break;
		}
	}
}

void LangBuilder::text_node(int p_node, const HtmlSourceNode &p_parent) {
	const HtmlSourceNode &n = doc.tree.nodes[p_node];
	if (!n.span.is_valid()) {
		return;
	}
	if (interpolation_excluded_tag(p_parent.tag)) {
		const LangRange r = lang_trim_range(src, n.span.begin, n.span.end);
		emit(r.begin, r.end, TOKEN_HTML_TEXT, 0);
		return;
	}
	text_with_interpolations(n.span.begin, n.span.end, p_node, String(), TOKEN_HTML_TEXT, 0);
}

void LangBuilder::class_words(int p_begin, int p_end, int p_region) {
	int i = p_begin;
	while (i < p_end) {
		while (i < p_end && lang_is_space(src[i])) {
			i++;
		}
		const int wb = i;
		while (i < p_end && !lang_is_space(src[i])) {
			i++;
		}
		if (i > wb) {
			emit(wb, i, TOKEN_HTML_CLASS_NAME, p_region);
			add_symbol(SYMBOL_CLASS, ROLE_USAGE, SITE_HTML_ATTRIBUTE_VALUE, src.substr(wb, i - wb), LangRange(wb, i), LangRange(), "class");
		}
	}
}

void LangBuilder::text_with_interpolations(int p_begin, int p_end, int p_node, const String &p_attribute, LangTokenKind p_literal_kind, int p_parent_region) {
	auto literal = [&](int b, int e) {
		if (b >= e) {
			return;
		}
		if (p_literal_kind == TOKEN_HTML_CLASS_NAME) {
			class_words(b, e, p_parent_region);
			return;
		}
		const LangRange r = lang_trim_range(src, b, e);
		emit(r.begin, r.end, p_literal_kind, p_parent_region);
	};
	Vector<LangInterpolation> found;
	LangExpression::find_interpolations(src, p_begin, p_end, found);
	int pos = p_begin;
	for (const LangInterpolation &in : found) {
		literal(pos, in.open.begin);
		const int region = add_region(REGION_INTERPOLATION, in.inner, p_node, p_attribute);
		emit(in.open.begin, in.open.end, TOKEN_EXPR_DELIMITER, region);
		Vector<LangExprToken> toks;
		LangExpression::tokenize(src.substr(in.inner.begin, in.inner.length()), in.inner.begin, toks);
		for (const LangExprToken &t : toks) {
			emit(t.begin, t.end, t.kind, region);
		}
		Vector<int> roots;
		LangExpression::find_roots(toks, roots);
		for (int r : roots) {
			const String &name = toks[r].text;
			// An autoload or engine singleton (`gm.scenes`), or a scene-unique node (`%Menu`), is not a model member.
			if (name.begins_with("$") || row_variables.has(name) || LangExpression::is_global_name(name) || is_unique_node_root(toks, r)) {
				continue;
			}
			const int end_tok = forward_path_end(toks, r);
			add_symbol(SYMBOL_MODEL, ROLE_USAGE, SITE_EXPRESSION, name, LangRange(toks[r].begin, toks[r].end), LangRange(in.open.begin, in.close.is_valid() ? in.close.end : in.inner.end), src.substr(toks[r].begin, toks[end_tok].end - toks[r].begin));
		}
		if (!in.close.is_valid()) {
			add_diagnostic(SEVERITY_ERROR, in.open, "html.interpolation-unclosed", "`{{` is never closed by `}}`.");
			pos = p_end;
			continue;
		}
		emit(in.close.begin, in.close.end, TOKEN_EXPR_DELIMITER, region);
		if (in.is_empty) {
			add_diagnostic(SEVERITY_ERROR, LangRange(in.open.begin, in.close.end), "html.interpolation-empty", "`{{ }}` holds no expression.");
		}
		pos = in.close.end;
	}
	literal(pos, p_end);
}

void LangBuilder::expression_region(LangRegionKind p_kind, const LangRange &p_range, int p_node, const String &p_attribute, const String &p_event) {
	const int region = add_region(p_kind, p_range, p_node, p_attribute);
	Vector<LangExprToken> toks;
	LangExpression::tokenize(src.substr(p_range.begin, p_range.length()), p_range.begin, toks);
	for (const LangExprToken &t : toks) {
		emit(t.begin, t.end, t.kind, region);
	}
	int first_root_allowed = 0;
	int skip_until = -1; // bind:for: the part before `in` declares the row variables
	if (p_kind == REGION_HANDLER) {
		// `go(1)`, or called on something: `gm.go(1)` (an autoload), `%Menu.open()`, `get_tree().quit()`. The method is the handler;
		// what it is called on is an expression like the arguments.
		const int method = LangExpression::handler_method_token(toks);
		if (method >= 0) {
			add_symbol(SYMBOL_HANDLER, ROLE_USAGE, SITE_EXPRESSION, toks[method].text, LangRange(toks[method].begin, toks[method].end), p_range, p_event);
			if (method == 0) {
				first_root_allowed = 1;
			}
		}
	} else if (p_attribute == "bind:for") {
		for (int i = 0; i < toks.size(); i++) {
			if (toks[i].kind == TOKEN_EXPR_KEYWORD && toks[i].text == "in") {
				skip_until = i;
				break;
			}
		}
	}
	Vector<int> roots;
	LangExpression::find_roots(toks, roots);
	for (int r : roots) {
		if (r < first_root_allowed || r < skip_until) {
			continue;
		}
		const String &name = toks[r].text;
		// An autoload or engine singleton (`gm.scenes`), or a scene-unique node (`%Menu`), is not a model member.
		if (name.begins_with("$") || row_variables.has(name) || LangExpression::is_global_name(name) || is_unique_node_root(toks, r)) {
			continue;
		}
		const int end_tok = forward_path_end(toks, r);
		add_symbol(SYMBOL_MODEL, ROLE_USAGE, SITE_EXPRESSION, name, LangRange(toks[r].begin, toks[r].end), p_range, src.substr(toks[r].begin, toks[end_tok].end - toks[r].begin));
	}
}

void LangBuilder::attribute(int p_node, const HtmlSourceNode &p_element, const HtmlSourceNode::Attr &p_attr) {
	const String &name = p_attr.name;
	LangTokenKind kind = TOKEN_HTML_ATTRIBUTE_NAME;
	if (name.begins_with("bind:")) {
		kind = TOKEN_HTML_BIND_NAME;
	} else if (name.begins_with("on:")) {
		kind = TOKEN_HTML_ON_NAME;
	}
	emit_range(p_attr.name_span, kind, 0);

	// bind:class.active names a class.
	if (name.begins_with("bind:class.") && name.length() > 11) {
		const int nb = p_attr.name_span.begin + 11;
		add_symbol(SYMBOL_CLASS, ROLE_USAGE, SITE_HTML_ATTRIBUTE_NAME, src.substr(nb, p_attr.name_span.end - nb), LangRange(nb, p_attr.name_span.end), LangRange::from_span(p_element.start_tag_span), "bind:class");
	}
	if (!p_attr.has_value) {
		return;
	}
	int eq = p_attr.name_span.end;
	while (eq < src.length() && src[eq] != '=' && eq < p_attr.span.end + 1) {
		eq++;
	}
	if (eq < src.length() && src[eq] == '=') {
		emit(eq, eq + 1, TOKEN_HTML_ATTRIBUTE_EQ, 0);
	}
	if (!p_attr.value_span.is_valid()) {
		return;
	}
	const int vb = p_attr.value_span.begin;
	const int ve = p_attr.value_span.end;
	if (p_attr.quote) {
		emit(vb - 1, vb, TOKEN_HTML_ATTRIBUTE_VALUE, 0);
		if (!p_attr.unterminated) {
			emit(ve, ve + 1, TOKEN_HTML_ATTRIBUTE_VALUE, 0);
		}
	}
	if (vb >= ve) {
		return;
	}
	const LangRange start_tag = LangRange::from_span(p_element.start_tag_span);

	if (name.begins_with("bind:")) {
		expression_region(REGION_BINDING, LangRange(vb, ve), p_node, name, String());
		return;
	}
	if (name.begins_with("on:")) {
		expression_region(REGION_HANDLER, LangRange(vb, ve), p_node, name, name);
		return;
	}
	if (name == "style") {
		const int region = add_region(REGION_CSS_DECLARATIONS, LangRange(vb, ve), p_node, name);
		// Parsed as the body of `*{ }`, two characters before the value.
		add_sheet(region, vb - 2, String("*{") + src.substr(vb, ve - vb) + "}", true, -1);
		return;
	}
	if (name == "class") {
		text_with_interpolations(vb, ve, p_node, name, TOKEN_HTML_CLASS_NAME, 0);
		return;
	}
	text_with_interpolations(vb, ve, p_node, name, TOKEN_HTML_ATTRIBUTE_VALUE, 0);

	// Symbols of plain attribute values (not where the value is interpolated).
	if (src.substr(vb, ve - vb).contains("{{")) {
		return;
	}
	const String tag = p_element.tag;
	const LangRange value = lang_trim_range(src, vb, ve);
	const String text = src.substr(value.begin, value.length());
	if (value.length() == 0) {
		return;
	}
	auto each_word = [&](LangSymbolKind k, LangSymbolRole role) {
		int i = value.begin;
		while (i < value.end) {
			while (i < value.end && lang_is_space(src[i])) {
				i++;
			}
			const int wb = i;
			while (i < value.end && !lang_is_space(src[i])) {
				i++;
			}
			if (i > wb) {
				add_symbol(k, role, SITE_HTML_ATTRIBUTE_VALUE, src.substr(wb, i - wb), LangRange(wb, i), start_tag, name);
			}
		}
	};
	if (name == "id") {
		add_symbol(SYMBOL_ID, ROLE_DECLARATION, SITE_HTML_ATTRIBUTE_VALUE, text, value, start_tag, tag);
	} else if (name == "for" || name == "popovertarget" || name == "commandfor" || name == "list" || name == "form") {
		add_symbol(SYMBOL_ID, ROLE_USAGE, SITE_HTML_ATTRIBUTE_VALUE, text, value, start_tag, name);
	} else if (name == "aria-labelledby" || name == "aria-describedby" || name == "aria-controls" || name == "aria-owns" || name == "headers") {
		each_word(SYMBOL_ID, ROLE_USAGE);
	} else if (name == "slot") {
		add_symbol(SYMBOL_SLOT, ROLE_USAGE, SITE_HTML_ATTRIBUTE_VALUE, text, value, start_tag, name);
	} else if (name == "name" && (tag == "slot" || tag == "godot-slot")) {
		add_symbol(SYMBOL_SLOT, ROLE_DECLARATION, SITE_HTML_ATTRIBUTE_VALUE, text, value, start_tag, tag);
	} else if (name == "href" || name == "src" || name == "poster") {
		if (text.begins_with("#")) {
			if (text.length() > 1 && name == "href") {
				add_symbol(SYMBOL_ID, ROLE_USAGE, SITE_HTML_ATTRIBUTE_VALUE, text.substr(1), LangRange(value.begin + 1, value.end), start_tag, name);
			}
		} else if (!text.begins_with("http:") && !text.begins_with("https:") && !text.begins_with("data:") && !text.begins_with("mailto:") && !text.begins_with("javascript:") && !text.begins_with("tel:") && !text.begins_with("//") && !text.begins_with("blob:")) {
			add_symbol(SYMBOL_PATH, ROLE_USAGE, SITE_HTML_ATTRIBUTE_VALUE, text, value, start_tag, tag + " " + name);
		}
	}
}

void LangBuilder::end_tag(const HtmlSourceNode &p_element, int p_region) {
	const SourceSpan &s = p_element.end_tag_span;
	if (!s.is_valid()) {
		return;
	}
	emit(s.begin, s.begin + 2, TOKEN_HTML_TAG_PUNCT, p_region);
	int nb = s.begin + 2;
	while (nb < s.end && lang_is_space(src[nb])) {
		nb++;
	}
	int ne = nb;
	while (ne < s.end && !lang_is_space(src[ne]) && src[ne] != '>') {
		ne++;
	}
	emit(nb, ne, TOKEN_HTML_TAG_NAME, p_region);
	if (ComponentRegistry::is_valid_tag(p_element.tag)) {
		add_symbol(SYMBOL_COMPONENT, ROLE_USAGE, SITE_HTML_TAG, p_element.tag, LangRange(nb, ne), LangRange::from_span(s), "end tag");
	}
	if (s.end > s.begin && src[s.end - 1] == '>' && s.end - 1 >= ne) {
		emit(s.end - 1, s.end, TOKEN_HTML_TAG_PUNCT, p_region);
	}
}

void LangBuilder::element(int p_node, int p_outline_parent) {
	const HtmlSourceNode &e = doc.tree.nodes[p_node];
	const int row_mark = row_variables.size();

	// Row variables of a bind:for on this element are in scope for its attributes and everything inside it.
	const HtmlSourceNode::Attr *for_attr = e.find_attribute("bind:for");
	if (for_attr && for_attr->value_span.is_valid()) {
		Vector<LangExprToken> toks;
		LangExpression::tokenize(src.substr(for_attr->value_span.begin, for_attr->value_span.end - for_attr->value_span.begin), for_attr->value_span.begin, toks);
		for (const LangExprToken &t : toks) {
			if (t.kind == TOKEN_EXPR_KEYWORD && t.text == "in") {
				break;
			}
			if (t.kind == TOKEN_EXPR_IDENT) {
				row_variables.push_back(t.text);
			}
		}
	}

	// Outline label: tag#id.class
	String label = e.tag;
	if (const HtmlSourceNode::Attr *id = e.find_attribute("id")) {
		if (!id->value.is_empty()) {
			label += "#" + id->value;
		}
	}
	if (const HtmlSourceNode::Attr *cls = e.find_attribute("class")) {
		for (const String &c : cls->value.split(" ", false)) {
			label += "." + c;
		}
	}
	const bool is_component = ComponentRegistry::is_valid_tag(e.tag);
	const int outline_index = add_outline(is_component ? OUTLINE_COMPONENT : OUTLINE_ELEMENT, label, String(), LangRange::from_span(e.span), LangRange::from_span(e.name_span), p_outline_parent);

	// The start tag.
	const int tag_end = e.start_tag_span.end;
	emit(e.start_tag_span.begin, e.start_tag_span.begin + 1, TOKEN_HTML_TAG_PUNCT, 0);
	emit_range(e.name_span, TOKEN_HTML_TAG_NAME, 0);
	if (is_component) {
		add_symbol(SYMBOL_COMPONENT, ROLE_USAGE, SITE_HTML_TAG, e.tag, LangRange::from_span(e.name_span), LangRange::from_span(e.start_tag_span), "start tag");
	}
	for (int i = 0; i < e.attributes.size(); i++) {
		attribute(p_node, e, e.attributes[i]);
	}
	if (!e.start_tag_unterminated) {
		int punct_begin = e.self_closing ? tag_end - 2 : tag_end - 1;
		// An unquoted value that runs up to the '>' (`href=a/>`) keeps its '/'.
		if (e.self_closing && !e.attributes.is_empty() && e.attributes[e.attributes.size() - 1].span.end > punct_begin) {
			punct_begin = tag_end - 1;
		}
		emit(punct_begin, tag_end, TOKEN_HTML_TAG_PUNCT, 0);
	}

	// The content.
	if (e.tag == "style" || e.tag == "script") {
		for (int i = 0; i < e.children.size(); i++) {
			const HtmlSourceNode &c = doc.tree.nodes[e.children[i]];
			if (c.type != HtmlSourceNode::TEXT || !c.span.is_valid() || c.span.end <= c.span.begin) {
				continue;
			}
			if (e.tag == "style") {
				const int region = add_region(REGION_CSS_SHEET, LangRange::from_span(c.span), e.children[i], String());
				add_sheet(region, c.span.begin, src.substr(c.span.begin, c.span.end - c.span.begin), false, outline_index);
			} else {
				const int region = add_region(REGION_SCRIPT, LangRange::from_span(c.span), e.children[i], String());
				String type;
				for (const HtmlSourceNode::Attr &a : e.attributes) {
					if (a.name == "type") {
						type = a.value;
					}
				}
				for (const LangScriptToken &t : lang_tokenize_script(src, c.span.begin, c.span.end, lang_script_dialect_for_type(type))) {
					emit(t.begin, t.end, t.kind, region);
				}
			}
		}
	} else {
		walk_children(p_node, outline_index);
	}
	end_tag(e, 0);
	row_variables.resize(row_mark);
}

void LangBuilder::html_diagnostics() {
	const HtmlSourceTree &tree = doc.tree;
	for (int n = 1; n < tree.nodes.size(); n++) {
		const HtmlSourceNode &e = tree.nodes[n];
		if (e.type == HtmlSourceNode::COMMENT) {
			if (e.unterminated) {
				add_diagnostic(SEVERITY_ERROR, LangRange(e.span.begin, MIN(e.span.begin + 4, e.span.end)), "html.unterminated-comment", "This comment is never closed by `-->`.");
			}
			continue;
		}
		if (e.type != HtmlSourceNode::ELEMENT) {
			continue;
		}
		if (e.start_tag_unterminated) {
			add_diagnostic(SEVERITY_ERROR, LangRange::from_span(e.name_span), "html.unterminated-tag", vformat("The start tag <%s> is missing its `>`.", e.tag));
		} else if (e.implicit_end && !is_void_or_optional_end(e.tag)) {
			add_diagnostic(SEVERITY_WARNING, LangRange::from_span(e.name_span), "html.unclosed-tag", vformat("<%s> is never closed.", e.tag));
		}
		HashSet<String> seen;
		for (int a = 0; a < e.attributes.size(); a++) {
			const HtmlSourceNode::Attr &attr = e.attributes[a];
			if (seen.has(attr.name)) {
				add_diagnostic(SEVERITY_WARNING, LangRange::from_span(attr.name_span), "html.duplicate-attribute", vformat("The attribute '%s' is already on this element, the later one is ignored.", attr.name));
			}
			seen.insert(attr.name);
			if (attr.unterminated) {
				add_diagnostic(SEVERITY_ERROR, LangRange(attr.span.begin, attr.span.end), "html.unterminated-attribute", vformat("The value of '%s' has no closing quote.", attr.name));
			}
			if (attr.name.begins_with("bind:") && !LangCatalog::is_known_binding(attr.name.substr(5))) {
				add_diagnostic(SEVERITY_WARNING, LangRange::from_span(attr.name_span), "html.unknown-binding", "Unknown binding; the kinds are bind:text, bind:html, bind:attr.<name>, bind:class[.<name>], bind:style.<property>[.<unit>], bind:if, bind:show, bind:for, bind:key, bind:move, bind:leave, bind:virtual, bind:overscan, bind:roll, bind:value and bind:checked.");
			}
			if ((attr.name.begins_with("bind:") || attr.name.begins_with("on:")) && attr.name.find_char(':') + 1 < attr.name.length()) {
				if (!attr.value_span.is_valid() || attr.value_span.end <= attr.value_span.begin || src.substr(attr.value_span.begin, attr.value_span.end - attr.value_span.begin).strip_edges().is_empty()) {
					add_diagnostic(SEVERITY_WARNING, LangRange::from_span(attr.span), attr.name.begins_with("on:") ? "html.empty-handler" : "html.empty-binding", vformat("'%s' has no value.", attr.name));
				}
			}
		}
	}
	for (const HtmlStrayEndTag &s : tree.stray_end_tags) {
		add_diagnostic(SEVERITY_WARNING, LangRange::from_span(s.span), "html.unexpected-end-tag", vformat("</%s> closes nothing.", s.tag));
	}
}

} // namespace HtmlUI
