/**************************************************************************/
/*  lang_types.h                                                          */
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

#include "../css/css_types.h"

#include "core/string/ustring.h"
#include "core/templates/vector.h"

// The HTML/CSS language service's vocabulary (modules/html_ui/DESIGN.md, "Language service"): ranges, token kinds, regions, symbols,
// diagnostics and what a position query answers. Nothing here depends on the editor, a node or the main thread.
//
// Every offset is a code point index into the text of the file, as SourceSpan and the CSS tokens count them (not UTF-8 bytes, not
// UTF-16 units: LineIndex converts), and every range is half open: [begin, end).

namespace HtmlUI {

struct LangRange {
	int begin = -1;
	int end = -1;

	LangRange() {}
	LangRange(int p_begin, int p_end) :
			begin(p_begin), end(p_end) {}
	static LangRange from_span(const SourceSpan &p_span) { return p_span.is_valid() ? LangRange(p_span.begin, p_span.end) : LangRange(); }

	bool is_valid() const { return begin >= 0 && end >= begin; }
	int length() const { return is_valid() ? end - begin : 0; }
	// A character position is inside; a caret position (between characters) touches, the end included.
	bool contains(int p_offset) const { return is_valid() && p_offset >= begin && p_offset < end; }
	bool touches(int p_offset) const { return is_valid() && p_offset >= begin && p_offset <= end; }
	bool contains_range(const LangRange &p_other) const { return is_valid() && p_other.is_valid() && p_other.begin >= begin && p_other.end <= end; }
	bool operator==(const LangRange &p_other) const { return begin == p_other.begin && end == p_other.end; }
	bool operator!=(const LangRange &p_other) const { return !(*this == p_other); }
};

// 0-based line and column (in code points) of an offset; the lines of a text are those a lone "\n", "\r\n" or "\r" end.
struct LangPosition {
	int line = 0;
	int column = 0;
	bool operator==(const LangPosition &p_other) const { return line == p_other.line && column == p_other.column; }
};

enum LangFileKind : uint8_t {
	FILE_UNKNOWN, // Not a file the service reads (the document is empty).
	FILE_HTML, // .html, .htm
	FILE_CSS, // .css
	FILE_SCRIPT, // .gd, .gdb: only the declarations the index needs (handlers, members, signals) are read
	FILE_SCENE, // .tscn, .tres: only the HTML and CSS a scene names or holds (style sheet paths, inline sources, variable links)
};

// An embedded language: where one file's text changes language. Region 0 is the whole file.
enum LangRegionKind : uint8_t {
	REGION_HTML, // A .html file (region 0).
	REGION_CSS_SHEET, // A .css file (region 0), or the text of a <style> element.
	REGION_CSS_DECLARATIONS, // A style="..." attribute: a declaration list.
	REGION_SCRIPT, // The text of a <script> element: not read further.
	REGION_BINDING, // A bind:* attribute value: a model expression.
	REGION_HANDLER, // An on:<event> attribute value: a method name, with arguments perhaps.
	REGION_INTERPOLATION, // The inside of one {{ }} in text or in an attribute value.
};

struct LangRegion {
	LangRegionKind kind = REGION_HTML;
	LangRange range; // The content (without the quotes of an attribute, without the {{ }}).
	int sheet = -1; // Index into LangDocument::get_sheets() for the two CSS kinds.
	int node = -1; // The HtmlSourceTree node that holds it (an element for <style>, <script> and attributes; a text node for {{ }}), -1 none.
	String attribute; // Attribute regions: the attribute's name, lower-case ("bind:text", "on:click", "style", "title" for {{ }} in it).
};

enum LangTokenKind : uint8_t {
	TOKEN_NONE,

	// HTML
	TOKEN_HTML_TEXT,
	TOKEN_HTML_COMMENT,
	TOKEN_HTML_DIRECTIVE, // <!DOCTYPE html>, <?xml ?>
	TOKEN_HTML_TAG_PUNCT, // "<", "</", ">", "/>"
	TOKEN_HTML_TAG_NAME, // Of a start tag and of an end tag; a component's too (the index tells which are)
	TOKEN_HTML_ATTRIBUTE_NAME,
	TOKEN_HTML_BIND_NAME, // bind:text, bind:class.active, ...
	TOKEN_HTML_ON_NAME, // on:click, ...
	TOKEN_HTML_ATTRIBUTE_EQ,
	TOKEN_HTML_ATTRIBUTE_VALUE, // The quotes, and what is inside when it has no finer kind
	TOKEN_HTML_CLASS_NAME, // One class of class="a b"
	TOKEN_SCRIPT_TEXT, // The words of a <script> element between the kinds below (all of it, for a type nothing is known of)
	TOKEN_SCRIPT_COMMENT,
	TOKEN_SCRIPT_KEYWORD, // function, return, true, null ...
	TOKEN_SCRIPT_STRING,
	TOKEN_SCRIPT_NUMBER,
	TOKEN_SCRIPT_PUNCT, // brackets, separators and runs of operators

	// CSS
	TOKEN_CSS_COMMENT,
	TOKEN_CSS_AT_KEYWORD, // @media
	TOKEN_CSS_AT_NAME, // The name an at-rule defines: @keyframes <name>, @property <--name>, @layer <name>, @container <name>
	TOKEN_CSS_SELECTOR_TAG, // div, *, a component's tag
	TOKEN_CSS_SELECTOR_CLASS, // ".card" (the dot included)
	TOKEN_CSS_SELECTOR_ID, // "#main"
	TOKEN_CSS_SELECTOR_PSEUDO, // ":hover", "::before", ":not(" (the opening parenthesis included)
	TOKEN_CSS_SELECTOR_ATTRIBUTE, // The attribute name inside [ ]
	TOKEN_CSS_SELECTOR_COMBINATOR, // > + ~
	TOKEN_CSS_SELECTOR_NESTING, // &
	TOKEN_CSS_KEYFRAME_SELECTOR, // from, to, 50%
	TOKEN_CSS_PROPERTY, // color; also the feature in (min-width: 600px)
	TOKEN_CSS_CUSTOM_PROPERTY, // --brand in declaration position
	TOKEN_CSS_VAR_NAME, // --brand inside var()
	TOKEN_CSS_VALUE_KEYWORD, // identifiers in a value
	TOKEN_CSS_VALUE_NUMBER, // numbers, percentages and dimensions (the unit included)
	TOKEN_CSS_VALUE_STRING,
	TOKEN_CSS_VALUE_COLOR, // #rgb, #rrggbb (named colours and rgb() are keywords and functions)
	TOKEN_CSS_VALUE_URL, // url(...) with an unquoted argument
	TOKEN_CSS_VALUE_FUNCTION, // "calc(", "var(" ... (the opening parenthesis included)
	TOKEN_CSS_OPERATOR, // + - * / and other single characters in values
	TOKEN_CSS_IMPORTANT, // "!important"
	TOKEN_CSS_PUNCT, // { } ; : , ( ) [ ]
	TOKEN_CSS_INVALID, // a bad string or url

	// bind:, on: and {{ }} expressions
	TOKEN_EXPR_IDENT,
	TOKEN_EXPR_KEYWORD, // true, false, null, in, and, or, not, self
	TOKEN_EXPR_NUMBER,
	TOKEN_EXPR_STRING,
	TOKEN_EXPR_OPERATOR,
	TOKEN_EXPR_PUNCT, // ( ) [ ] , . : ? { }
	TOKEN_EXPR_DELIMITER, // {{ and }}

	TOKEN_KIND_COUNT,
};

// Stable text for a kind ("css.selector.class", "html.tag.name", ...): for tests, dumps and an LSP's semantic token legend.
const char *lang_token_kind_name(LangTokenKind p_kind);

// Tokens are sorted by position and never overlap. They cover everything except white space between tokens (and a comment is a
// token), so the gaps are exactly the spaces; text with spaces inside it (HTML text, a comment, a string) is one token.
struct LangToken {
	int begin = 0;
	int end = 0;
	LangTokenKind kind = TOKEN_NONE;
	int region = 0; // Index into LangDocument::get_regions().

	LangRange range() const { return LangRange(begin, end); }
};

// ---- Symbols: what the index records, and what find usages and rename work on ----

enum LangSymbolKind : uint8_t {
	SYMBOL_CLASS, // declared by a `.name` in a selector, used by class="..." and bind:class.name
	SYMBOL_ID, // declared by id="...", used by `#name` and by for=, href="#", aria-labelledby ...
	SYMBOL_CUSTOM_PROPERTY, // declared by `--name:` and `@property --name`, used by var(--name)
	SYMBOL_KEYFRAMES, // declared by @keyframes name, used by animation-name and animation
	SYMBOL_FONT_FAMILY, // declared by font-family in @font-face, used by font-family
	SYMBOL_COMPONENT, // declared by components/<tag>.html (the index adds it), used by the tag in HTML and in selectors
	SYMBOL_HANDLER, // declared by `func name(` in a script, used by on:<event>="name"
	SYMBOL_MODEL, // the root name of a bind: / {{ }} path (`items` of `items[0].name`): a usage; declared by SYMBOL_MEMBER
	SYMBOL_MEMBER, // a variable, constant, signal or setter of a script: what a model path can start with
	SYMBOL_SLOT, // declared by <slot name="x">, used by slot="x"
	SYMBOL_PATH, // a file the text names (href, src, url(), @import): always a usage, name = the path as written
	SYMBOL_KIND_COUNT,
};

enum LangSymbolRole : uint8_t {
	ROLE_DECLARATION,
	ROLE_USAGE,
};

// Where a symbol sits, for completion and for the kind of rename edit (a class in a selector and in an attribute are both just
// the name's range, but a quick fix may differ).
enum LangSymbolSite : uint8_t {
	SITE_NONE,
	SITE_CSS_SELECTOR,
	SITE_CSS_DECLARATION_NAME, // --name: in declaration position
	SITE_CSS_VALUE, // var(--x), animation-name, font-family, url()
	SITE_CSS_AT_RULE, // @keyframes name, @property --name, @import
	SITE_HTML_TAG,
	SITE_HTML_ATTRIBUTE_NAME, // bind:class.active
	SITE_HTML_ATTRIBUTE_VALUE, // class="...", id="...", for="...", slot="..."
	SITE_EXPRESSION, // bind:, on: and {{ }}
	SITE_SCRIPT,
	SITE_FILE, // the file itself (a component's declaration)
	SITE_STRING, // inside a string literal of a script or scene: querySelector(".card"), a sub-resource's source, a variable link
};

struct LangSymbol {
	LangSymbolKind kind = SYMBOL_CLASS;
	LangSymbolRole role = ROLE_USAGE;
	LangSymbolSite site = SITE_NONE;
	String name; // Without the dot of a class, the hash of an id; a custom property keeps its "--".
	LangRange range; // Exactly the characters of the name, so a rename edit replaces this range.
	LangRange context; // What it sits in: the rule of a selector, the declaration of a value, the start tag of an attribute.
	String detail; // Declarations: a rule's selector, a custom property's value, a handler's parameters; usages: the attribute or property name.
};

// ---- Diagnostics ----

enum LangSeverity : uint8_t {
	SEVERITY_ERROR,
	SEVERITY_WARNING,
	SEVERITY_INFORMATION,
	SEVERITY_HINT,
};

struct LangDiagnostic {
	LangSeverity severity = SEVERITY_WARNING;
	LangRange range; // Never empty for a diagnostic that has a place (a zero length one is the end of the text).
	String code; // "css.unknown-property", "html.unclosed-tag", ...: stable, what a quick fix keys on.
	String message;
	// For the quick fixes of the problems feature: what the finding is about (css_lint's own fields; empty for the others).
	String property;
	String value;
	String selector;
	// The larger thing the finding is about, for a fix that removes it: the whole declaration of a property finding (through its ';'),
	// the rule of an unused rule, the attribute of an attribute finding, the end tag of a stray one. Invalid for the others.
	LangRange scope;
};

// ---- Structure ----

enum LangOutlineKind : uint8_t {
	OUTLINE_ELEMENT, // an HTML element
	OUTLINE_COMPONENT, // an element whose tag is a valid component name
	OUTLINE_STYLE_RULE,
	OUTLINE_AT_RULE, // @media, @supports, @layer ...
	OUTLINE_KEYFRAMES,
	OUTLINE_FONT_FACE,
	OUTLINE_PROPERTY, // @property
	OUTLINE_CUSTOM_PROPERTY,
	OUTLINE_SCRIPT_FUNCTION,
	OUTLINE_SCRIPT_MEMBER,
};

struct LangOutlineItem {
	LangOutlineKind kind = OUTLINE_ELEMENT;
	String name; // "div#main.card", ".card:hover", "@media (min-width: 600px)", "func _on_pick"
	String detail;
	LangRange range; // The whole thing.
	LangRange selection; // What to select when the item is picked: the tag name, the selector, the keyframes name.
	int parent = -1; // Index into the same vector, -1 for a root.
};

// ---- Position queries ----

enum LangContext : uint8_t {
	CONTEXT_NONE, // Outside anything the service knows (a script's text, a position past the end).
	// HTML
	CONTEXT_HTML_TEXT,
	CONTEXT_HTML_COMMENT,
	CONTEXT_HTML_DIRECTIVE,
	CONTEXT_HTML_TAG_NAME, // in `<di|v`, also right after `<`
	CONTEXT_HTML_END_TAG_NAME, // in `</di|v>`, also right after `</`
	CONTEXT_HTML_TAG_SPACE, // inside a start tag where an attribute name would go: `<div |class="x">`
	CONTEXT_HTML_ATTRIBUTE_NAME,
	CONTEXT_HTML_ATTRIBUTE_VALUE, // a plain value, or the class list of class="a| b"
	CONTEXT_HTML_BINDING, // inside a bind:* value: a model expression
	CONTEXT_HTML_HANDLER, // inside an on:<event> value
	CONTEXT_HTML_INTERPOLATION, // inside {{ }}
	// CSS
	CONTEXT_CSS_COMMENT,
	CONTEXT_CSS_TOP_LEVEL, // between rules: a selector or an at-rule would go here
	CONTEXT_CSS_SELECTOR,
	CONTEXT_CSS_AT_RULE_NAME, // `@med|ia`
	CONTEXT_CSS_AT_RULE_PRELUDE, // `@media (min-wi|dth: 600px)`
	CONTEXT_CSS_KEYFRAME_SELECTOR,
	CONTEXT_CSS_BLOCK, // inside { } where a property name or a nested rule would go
	CONTEXT_CSS_PROPERTY_NAME,
	CONTEXT_CSS_VALUE, // after the colon, before the ';' or '}'
	CONTEXT_CSS_IMPORTANT,
};

// What is at one position, for completion, hover, go to definition and quick fixes. Fields that do not apply stay empty/invalid.
struct LangPositionInfo {
	int offset = 0;
	LangPosition position;
	LangFileKind file_kind = FILE_UNKNOWN;
	LangContext context = CONTEXT_NONE;
	int region = -1; // Index into get_regions().
	LangRegionKind region_kind = REGION_HTML;

	// The token the position is in or right after ("touching", the way completion needs it: `col|` and `|col` both give `col`).
	bool has_token = false;
	LangToken token;
	String token_text;
	String prefix; // The token's text from its start to the position.

	// The symbol under the position: a class in a selector or an attribute, a var(--x), an on: handler ...
	bool has_symbol = false;
	LangSymbol symbol;

	// HTML.
	String tag; // The element the position is in (a start tag, an end tag, or the text inside it); "" at the top level.
	LangRange tag_range; // The element's tag name in its start tag.
	LangRange element_range; // The element, start tag through end tag.
	Vector<String> ancestors; // Tags from the outermost to the element's parent.
	String attribute; // The attribute the position is in (name or value), lower-case.
	LangRange attribute_range; // name="value" as a whole.
	LangRange attribute_name_range;
	LangRange attribute_value_range; // Without the quotes.
	int value_offset = -1; // Characters of the value before the position.
	// bind:/on:/{{ }}: the dotted path the position is in, `a.b[0].c` (up to and including the part under the position) and the
	// text of the whole expression.
	String expression;
	LangRange expression_range;
	String expression_path; // `a.b[0].c`: the whole path the caret is in, through the identifier at the caret (the path to the left of it after a dot).
	LangRange expression_path_range;
	String expression_owner; // The object whose members are being named: `a.b[0]` for the path above, "" for a name with nothing before it (the model).

	// CSS.
	LangRange rule_range; // The innermost rule the position is in (including its block).
	String selector; // The selector text of the rule ("" for at-rules), and the at-rule's name without '@' for an at-rule.
	String at_rule;
	LangRange selector_range;
	Vector<String> at_rule_path; // Names of the enclosing at-rules from the outside in ("media", "supports", "layer").
	String property; // The declaration the position is in, lower-case except custom properties.
	LangRange property_range;
	LangRange declaration_range;
	LangRange value_range;
	String value; // The declaration's value text.
	String function; // The innermost function the position is inside ("var", "calc", "rgb", "" for none).
	LangRange function_range;
	bool in_var_function = false; // In the first argument of var().
	String var_name; // ... and the custom property name written there.
	LangRange var_name_range;
};

} // namespace HtmlUI
