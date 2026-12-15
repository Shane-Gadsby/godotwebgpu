/**************************************************************************/
/*  lang_format_html.cpp                                                  */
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

#include "core/string/char_utils.h"
#include "core/templates/hash_map.h"
#include "core/templates/hash_set.h"

// HTML Reformat Code laid out as JetBrains Rider's HTML formatter does (task 373).
//
// Rider's HTML layout is not a set of rules about elements but the result of a small formatting engine run over a tree of blocks:
// every pair of neighbouring pieces of text (a "leaf": a tag's `<`, its name, an attribute, a word, a comment, ...) has a spacing
// (how many spaces or line breaks may, must or must not stand between them, whether the white space is left alone, whether line
// breaks that are there are kept), a leaf may carry a wrap (always break before it, or break before it when the line would pass the
// right margin), and the engine walks the leaves in order, arranging the white space before each, going back to the last place it
// could break when a line runs over. This file does the same walk. The spacing rules are those of the IntelliJ platform's
// XmlTagBlock, SyntheticBlock and HtmlPolicy (recorded in webgpu_tests/html_rider_format, which holds the formatter to Rider's own
// output); the engine is a port of the platform's WhiteSpace, WrapProcessor and the alignment of attributes, in the parts HTML uses.
// <script> contents are laid out as one block moved to the indentation of its tag (Rider formats JavaScript, the engine does not);
// <style> contents go through the CSS formatter.

namespace HtmlUI {

using namespace LangFormatInternal;

namespace {

constexpr int HF_ANY = 0x7fffffff;
constexpr int HF_MAX_COLUMN = 1000; // CodeStyleConstraints.MAX_RIGHT_MARGIN: how far back a column or a dependency is followed.

// ---- Spacing, wraps, leaves ----

struct HfSpacing {
	int min_spaces = 0;
	int max_spaces = 0;
	int min_lf = 0;
	bool read_only = false;
	bool safe = false;
	bool keep_lb = false;
	int keep_blank = 0;
	// A spacing that adds a line break only when the pieces from dep_first to dep_last (leaves, the range being the text from the
	// start of the first to the end of the last) already hold one.
	bool dependent = false;
	bool dep_flag = false;
	int dep_first = -1;
	int dep_last = -1;
	bool none = false; // No spacing at all.

	int min_lines() const { return (dependent && dep_flag) ? MAX(min_lf, 1) : min_lf; }
};

enum HfWrapType : uint8_t {
	HW_NORMAL,
	HW_ALWAYS,
};

struct HfWrap {
	HfWrapType type = HW_NORMAL;
	bool first = true; // Wrap the first element too.
	bool candidate_only = false; // A place to go back to when a later leaf runs over, not one to break at when this leaf does.
	int offset = -1; // Index of the first leaf this wrap was met at.
};

enum HfLeafKind : uint8_t {
	HL_TEXT, // Printed as it is in the source (or as `literal`).
	HL_FOREIGN, // The body of a <script>: lines moved as a block.
	HL_SCRIPT, // The body of a <script> that holds JavaScript or JSON, laid out by lang_format_js.cpp.
	HL_CSS, // The body of a <style>.
};

struct HfLeaf {
	HfLeafKind kind = HL_TEXT;
	int begin = 0;
	int end = 0;
	String literal;
	bool has_literal = false;
	int css_region = -1;
	bool reindent = false; // HL_FOREIGN: the lines are moved with the first.
	bool json = false; // HL_SCRIPT: JSON, not JavaScript.
	bool template_html = false; // HL_SCRIPT: an HTML template.

	int length = 0; // Characters (the whole text: HF_ANY of them are not needed to measure a line).
	int last_line_symbols = 0; // The columns the leaf takes on its last line.
	bool multiline = false; // The leaf's own text has a line break.

	// The white space before it, as the source has it.
	int ws_begin = 0;
	int ws_end = 0;
	int o_lf = 0;
	int o_cols = 0; // Columns after the last line break (all of them without one).

	HfSpacing sp;
	int wrap = -1;
	int align = -1;
	int own_indent = 0; // Columns it is indented by, from the line its base tag starts on.
	int base_tag = -1;
	bool first = false;

	// State, as the engine arranges it.
	int lf = 0;
	int cols = 0;
	bool f_ro = false;
	bool f_safe = false;
	bool lf_initially = false;
	int line_indent = 0; // The indentation of the line the leaf is on.
	bool guard = false; // White space here shows on the page: none is added, and what there is is not removed.
};

struct HfTag {
	int node = -1;
	int parent = -1; // The index of the element it is in.
	int item_index = 0; // Where it is among what that element holds.
	Vector<int> items_first; // The first leaf of each thing the element holds.
	int first_leaf = -1;
	int last_leaf = -1;
	bool indent_children = true;
};

struct HfAlign {
	Vector<int> resp; // The leaves already placed that later ones line up with.
};

// ---- The tree, as the platform's formatter sees it ----

struct CItem {
	enum Kind : uint8_t {
		WORD,
		ENTITY,
		COMMENT,
		TAG,
		DIRECTIVE,
		FOREIGN,
	};
	Kind kind = WORD;
	int node = -1;
	int begin = 0;
	int end = 0;
	bool is_text() const { return kind == WORD || kind == ENTITY; }
};

enum SbKind : uint8_t {
	SB_DESC_START,
	SB_CONTENT,
	SB_DESC_END,
};

// What the platform asks of a run of a tag's leaves (its SyntheticBlock).
struct SBlock {
	SbKind kind = SB_CONTENT;
	int begin = 0;
	int end = 0;
	bool starts_with_text = false;
	bool ends_with_text = false;
	bool starts_with_tag = false;
	bool ends_with_tag = false;
	bool starts_with_text_element = false;
	bool ends_with_text_element = false;
	bool insert_lf_after = false;
	int start_tag = -1; // The node of the first child when it is a tag.
	bool is_desc() const { return kind != SB_CONTENT; }
};

class HtmlLayout {
	const LangDocument &doc;
	const String &src;
	const HtmlSourceTree &tree;
	const LangFormatOptions &opt;
	FormatWriter &w;

	HashSet<String> inline_set;
	HashSet<String> dont_break_set;
	HashSet<String> keep_ws_set;
	HashSet<String> insert_lb_set;
	HashSet<String> remove_lb_set;
	HashSet<String> no_indent_set;

	int unit = 4; // Columns of one indentation level.
	int margin = 120;
	bool keep_lb = true;
	bool keep_lb_text = true;
	int keep_blank = 2;

	bool inline_risk = false; // A script or a rule this reads only roughly may make anything inline: no white space is added where there was none.
	// What the page's own style sheets and style attributes say about one element: bit 0 it may be inline-level (or leave the flow of
	// its parent), bit 1 it is a flex or grid container. Only elements a rule can reach are marked.
	struct DisplayRule {
		String tag;
		String id;
		Vector<String> classes;
		int kind = 0;
	};
	Vector<DisplayRule> display_rules;
	mutable Vector<int8_t> node_display; // Per node, -1 until asked.
	bool flow_risk = false; // The page takes blocks out of the flow (position: absolute or fixed, float): a block between two pieces of text is no line break.
	bool text_risk = false; // The page keeps white space somewhere (white-space: pre, pre-wrap, ...): text is left as written.

	Vector<HfLeaf> L;
	Vector<HfWrap> W;
	Vector<HfTag> T;
	Vector<HfAlign> A;
	HashMap<int, Vector<CItem>> items_cache;

	int prev_end = 0; // End, in the source, of the leaf added last.

public:
	String error;
	int error_offset = -1;

	HtmlLayout(const LangDocument &p_doc, const LangFormatOptions &p_opt, FormatWriter &p_writer) :
			doc(p_doc), src(p_doc.get_text()), tree(p_doc.get_tree()), opt(p_opt), w(p_writer) {
		_fill(inline_set, opt.html_inline_elements);
		_fill(dont_break_set, opt.html_dont_break_if_inline_content);
		_fill(keep_ws_set, opt.html_keep_whitespaces_inside);
		_fill(insert_lb_set, opt.html_insert_new_line_before);
		_fill(remove_lb_set, opt.html_remove_new_line_before);
		_fill(no_indent_set, opt.html_no_indent_children);
		unit = MAX(w.indent_width(1), 1);
		margin = opt.max_line_length;
		keep_lb = opt.html_keep_line_breaks;
		keep_lb_text = opt.html_keep_line_breaks_in_text;
		keep_blank = opt.html_blank_lines_max;
		const String lower = src.to_lower();
		int from = 0;
		if (opt.html_render_safe) {
			_read_display_rules();
		}
		for (const char *property : { "position", "float" }) {
			from = 0;
			const bool is_float = String(property) == "float";
			while (opt.html_render_safe && !flow_risk) {
				const int at = lower.find(property, from);
				if (at < 0) {
					break;
				}
				from = at + String(property).length();
				int i = from;
				while (i < lower.length() && (is_ws(lower[i]) || lower[i] == ':')) {
					i++;
				}
				const String rest = lower.substr(i, 8);
				if (i == from) {
					continue; // Not a declaration: a word that starts with it.
				}
				if (is_float ? (!rest.begins_with("none") && !rest.is_empty() && is_ascii_alphabet_char(rest[0])) : (rest.begins_with("absolute") || rest.begins_with("fixed"))) {
					flow_risk = true;
				}
			}
		}
		from = 0;
		while (opt.html_render_safe) {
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

	// ---- What the page's CSS does to the display of an element ----

	static int _display_kind(const String &p_value) {
		String v = p_value.to_lower().strip_edges();
		const int bang = v.find_char('!');
		if (bang >= 0) {
			v = v.substr(0, bang).strip_edges();
		}
		if (v.begins_with("inline-flex") || v.begins_with("inline-grid")) {
			return 3;
		}
		if (v.begins_with("inline") || v.begins_with("contents") || v.begins_with("table-cell") || v.begins_with("table-row") || v.begins_with("flow")) {
			return 1;
		}
		if (v == "flex" || v == "grid" || v.begins_with("flex ") || v.begins_with("grid ")) {
			return 2;
		}
		return 0;
	}

	// The kind of display the declarations of p_body (the inside of a rule, or a style attribute) give: 0 when they leave it alone.
	static int _declarations_kind(const String &p_body) {
		int kind = 0;
		for (const String &decl : p_body.split(";", false)) {
			const int colon = decl.find_char(':');
			if (colon < 0) {
				continue;
			}
			if (decl.substr(0, colon).strip_edges().to_lower() == "display") {
				kind = _display_kind(decl.substr(colon + 1));
			}
		}
		return kind;
	}

	static int _matching_brace(const String &p_text, int p_open, int p_end) {
		int depth = 0;
		char32_t quote = 0;
		for (int i = p_open; i < p_end; i++) {
			const char32_t c = p_text[i];
			if (quote != 0) {
				if (c == '\\') {
					i++;
				} else if (c == quote) {
					quote = 0;
				}
			} else if (c == '"' || c == '\'') {
				quote = c;
			} else if (c == '{') {
				depth++;
			} else if (c == '}') {
				depth--;
				if (depth == 0) {
					return i;
				}
			}
		}
		return -1;
	}

	static String _without_css_comments(const String &p_css) {
		String out;
		int i = 0;
		while (i < p_css.length()) {
			if (p_css[i] == '/' && i + 1 < p_css.length() && p_css[i + 1] == '*') {
				const int close = p_css.find("*/", i + 2);
				i = close < 0 ? p_css.length() : close + 2;
				out += " ";
				continue;
			}
			out += String::chr(p_css[i]);
			i++;
		}
		return out;
	}

	// The compound selector the rule's last one ends in (what the element has to be), or false when it has a pseudo-element.
	static bool _subject_of(const String &p_selector, DisplayRule &r_rule) {
		int depth = 0;
		int start = 0;
		bool in_combinator = false;
		char32_t quote = 0;
		for (int i = 0; i < p_selector.length(); i++) {
			const char32_t c = p_selector[i];
			if (quote != 0) {
				if (c == quote) {
					quote = 0;
				}
				continue;
			}
			if (c == '"' || c == '\'') {
				quote = c;
			} else if (c == '(' || c == '[') {
				depth++;
			} else if (c == ')' || c == ']') {
				depth--;
			} else if (depth == 0 && (is_ws(c) || c == '>' || c == '+' || c == '~')) {
				in_combinator = true;
				continue;
			}
			if (in_combinator && depth == 0) {
				start = i;
				in_combinator = false;
			}
		}
		const String compound = p_selector.substr(start).strip_edges();
		int i = 0;
		const int n = compound.length();
		auto ident = [&]() {
			const int from = i;
			while (i < n && (is_ascii_alphanumeric_char(compound[i]) || compound[i] == '-' || compound[i] == '_' || compound[i] > 127)) {
				i++;
			}
			return compound.substr(from, i - from);
		};
		if (i < n && compound[i] == '*') {
			i++;
		} else if (i < n && (is_ascii_alphabet_char(compound[i]) || compound[i] == '_' || compound[i] > 127)) {
			r_rule.tag = ident().to_lower();
		}
		while (i < n) {
			const char32_t c = compound[i];
			if (c == '.') {
				i++;
				r_rule.classes.push_back(ident());
			} else if (c == '#') {
				i++;
				r_rule.id = ident();
			} else if (c == '[' || c == '(') {
				int d = 0;
				while (i < n) {
					if (compound[i] == '[' || compound[i] == '(') {
						d++;
					} else if (compound[i] == ']' || compound[i] == ')') {
						d--;
						if (d == 0) {
							i++;
							break;
						}
					}
					i++;
				}
			} else if (c == ':') {
				i++;
				if (i < n && compound[i] == ':') {
					return false;
				}
				(void)ident(); // Only to advance past the name.
				if (i < n && compound[i] == '(') {
					int d = 0;
					while (i < n) {
						if (compound[i] == '(') {
							d++;
						} else if (compound[i] == ')') {
							d--;
							if (d == 0) {
								i++;
								break;
							}
						}
						i++;
					}
				}
			} else {
				i++;
			}
		}
		return true;
	}

	void _scan_css(const String &p_css, int p_begin, int p_end) {
		int i = p_begin;
		while (i < p_end) {
			while (i < p_end && is_ws(p_css[i])) {
				i++;
			}
			if (i >= p_end) {
				break;
			}
			int j = i;
			char32_t quote = 0;
			while (j < p_end) {
				const char32_t c = p_css[j];
				if (quote != 0) {
					if (c == quote) {
						quote = 0;
					}
				} else if (c == '"' || c == '\'') {
					quote = c;
				} else if (c == '{' || c == ';') {
					break;
				}
				j++;
			}
			if (j >= p_end) {
				break;
			}
			if (p_css[j] == ';') {
				i = j + 1;
				continue;
			}
			int close = _matching_brace(p_css, j, p_end);
			if (close < 0) {
				close = p_end;
			}
			const String prelude = p_css.substr(i, j - i).strip_edges();
			const String body = p_css.substr(j + 1, close - j - 1);
			if (prelude.begins_with("@")) {
				const String at = prelude.substr(1, 12).to_lower();
				if (at.begins_with("media") || at.begins_with("supports") || at.begins_with("layer") || at.begins_with("container") || at.begins_with("scope") || at.begins_with("document")) {
					_scan_css(p_css, j + 1, close);
				}
			} else if (body.contains_char('{')) {
				// A rule with rules inside it: where they apply cannot be read here.
				if (body.to_lower().contains("display")) {
					inline_risk = true;
				}
			} else {
				const int kind = _declarations_kind(body);
				if (kind != 0) {
					int sel_start = 0;
					int depth = 0;
					for (int k = 0; k <= prelude.length(); k++) {
						const char32_t c = k < prelude.length() ? prelude[k] : char32_t(',');
						if (c == '(' || c == '[') {
							depth++;
						} else if (c == ')' || c == ']') {
							depth--;
						} else if (c == ',' && depth == 0) {
							DisplayRule rule;
							rule.kind = kind;
							if (_subject_of(prelude.substr(sel_start, k - sel_start), rule)) {
								display_rules.push_back(rule);
							}
							sel_start = k + 1;
						}
					}
				}
			}
			i = close + 1;
		}
	}

	// Reads the page's style sheets (`<style>`) and the display of its script text; the rest is read per element by _node_display().
	void _read_display_rules() {
		for (int i = 0; i < tree.nodes.size(); i++) {
			const HtmlSourceNode &n = tree.nodes[i];
			if (n.type != HtmlSourceNode::ELEMENT || (n.tag != "style" && n.tag != "script")) {
				continue;
			}
			const int begin = n.start_tag_span.end;
			const int end = n.end_tag_span.is_valid() ? n.end_tag_span.begin : n.span.end;
			if (end <= begin) {
				continue;
			}
			if (n.tag == "style") {
				const String css = _without_css_comments(src.substr(begin, end - begin));
				_scan_css(css, 0, css.length());
			} else {
				const String text = src.substr(begin, end - begin).to_lower();
				int from = 0;
				while (true) {
					const int at = text.find("display", from);
					if (at < 0) {
						break;
					}
					from = at + 7;
					int k = from;
					while (k < text.length() && (is_ws(text[k]) || text[k] == ':' || text[k] == '=' || text[k] == '"' || text[k] == '\'')) {
						k++;
					}
					if ((_display_kind(text.substr(k, 14)) & 1) != 0) {
						inline_risk = true;
						break;
					}
				}
			}
		}
		node_display.resize(tree.nodes.size());
		for (int i = 0; i < node_display.size(); i++) {
			node_display.write[i] = -1;
		}
	}

	int _node_display(int p_node) const {
		if (!opt.html_render_safe || p_node <= 0 || p_node >= node_display.size()) {
			return 0;
		}
		if (node_display[p_node] >= 0) {
			return node_display[p_node];
		}
		const HtmlSourceNode &n = tree.nodes[p_node];
		int kind = 0;
		if (const HtmlSourceNode::Attr *style = n.find_attribute("style")) {
			kind |= _declarations_kind(style->value);
		}
		const HtmlSourceNode::Attr *cls = n.find_attribute("class");
		const HtmlSourceNode::Attr *id = n.find_attribute("id");
		Vector<String> classes;
		if (cls) {
			classes = cls->value.split_spaces();
		}
		for (const DisplayRule &r : display_rules) {
			if (!r.tag.is_empty() && r.tag != n.tag) {
				continue;
			}
			if (!r.id.is_empty() && (!id || id->value != r.id)) {
				continue;
			}
			bool all = true;
			for (const String &c : r.classes) {
				if (!classes.has(c)) {
					all = false;
					break;
				}
			}
			if (all) {
				kind |= r.kind;
			}
		}
		node_display.write[p_node] = kind;
		return kind;
	}

	// The element may be inline-level (or leave the flow of its parent): white space around it can show.
	bool _may_be_inline(int p_node) const { return (_node_display(p_node) & 1) != 0; }
	bool _is_flex_container(int p_node) const { return (_node_display(p_node) & 2) != 0; }

	bool run() {
		if (!tree.stray_end_tags.is_empty()) {
			return _fail(tree.stray_end_tags[0].span.begin, "an end tag with no start tag: </" + tree.stray_end_tags[0].tag + ">");
		}
		if (!_build()) {
			return false;
		}
		_arrange();
		return _write();
	}

private:
	static void _fill(HashSet<String> &r_set, const String &p_list) {
		for (const String &t : p_list.split(",", false)) {
			r_set.insert(t.strip_edges().to_lower());
		}
	}

	bool _fail(int p_offset, const String &p_message) {
		if (error.is_empty()) {
			error = p_message;
			error_offset = p_offset;
		}
		return false;
	}

	// ---- The platform's HtmlPolicy ----

	bool _is_inline(int p_node) const { return inline_set.has(tree.nodes[p_node].tag); }

	// Elements that are blocks by the user agent style sheet (and the ones that show nothing): white space around one changes nothing
	// on the page. Everything else, a component's tag included, is part of the line it stands in.
	static bool _is_ua_block(const String &p_tag) {
		static const char *const tags[] = { "address", "article", "aside", "base", "blockquote", "body", "caption", "colgroup", "dd", "details", "dialog", "div", "dl", "dt", "fieldset", "figcaption", "figure", "footer", "form", "h1", "h2", "h3", "h4", "h5", "h6", "head", "header", "hgroup", "hr", "html", "legend", "li", "link", "main", "menu", "meta", "nav", "noscript", "ol", "optgroup", "option", "p", "param", "pre", "script", "search", "section", "source", "summary", "style", "table", "tbody", "td", "template", "tfoot", "th", "thead", "title", "tr", "track", "ul", nullptr };
		for (int i = 0; tags[i]; i++) {
			if (p_tag == tags[i]) {
				return true;
			}
		}
		return false;
	}

	bool _is_block_item(const CItem &p_item) const {
		return p_item.kind == CItem::DIRECTIVE || (p_item.kind == CItem::TAG && _is_ua_block(tree.nodes[p_item.node].tag) && !_may_be_inline(p_item.node));
	}

	// Does white space between p_a and p_b (the start or the end of the container when null) show on the page? Between two siblings
	// it does unless they are elements and one is a block; a text next to an element never gets any it had not (an out-of-flow block
	// would put it between the two halves of a line).
	bool _sensitive(const CItem *p_a, const CItem *p_b, int p_container) const {
		if (!opt.html_render_safe) {
			return false;
		}
		if (!p_a || !p_b) {
			if ((p_a && _is_block_item(*p_a)) || (p_b && _is_block_item(*p_b))) {
				return false;
			}
			// The edges of a block (or of a button, whose content is a block of its own) collapse their white space.
			const String &tag = p_container > 0 ? tree.nodes[p_container].tag : String();
			if (p_container > 0 && _is_flex_container(p_container)) {
				return false;
			}
			return !(p_container == 0 || (_is_ua_block(tag) && !_may_be_inline(p_container)) || _is_structural(tag) || tag == "button");
		}
		if (p_a->is_text() || p_b->is_text()) {
			// Text and a block that stays in the flow: the block ends the line, and white space at the end of a line is not shown.
			const CItem *other = p_a->is_text() ? p_b : p_a;
			return !(!flow_risk && other->kind == CItem::TAG && _is_block_item(*other));
		}
		if (_is_block_item(*p_a) || _is_block_item(*p_b)) {
			return false;
		}
		if (p_container > 0 && _is_flex_container(p_container)) {
			return false; // The children of a flex or grid container are blocks of their own: nothing between them shows.
		}
		const bool a_inline = p_a->kind == CItem::TAG && _may_be_inline(p_a->node);
		const bool b_inline = p_b->kind == CItem::TAG && _may_be_inline(p_b->node);
		return !(p_container > 0 && _is_structural(tree.nodes[p_container].tag) && !a_inline && !b_inline);
	}

	// The elements an element holds (`getSubTags()`).
	Vector<int> _sub_tags(int p_node) {
		Vector<int> result;
		const Vector<CItem> &items = _items(p_node);
		for (const CItem &item : items) {
			if (item.kind == CItem::TAG) {
				result.push_back(item.node);
			}
		}
		return result;
	}

	bool _inline_content_only(int p_node) {
		for (int sub : _sub_tags(p_node)) {
			if (!_is_inline(sub) || !_inline_content_only(sub)) {
				return false;
			}
		}
		return true;
	}

	// getWrappingTypeForTagBegin(): always breaks before the tag (WrapType.ALWAYS), or only when the line is full.
	bool _always_begin(int p_node) {
		if (_is_inline(p_node)) {
			return false;
		}
		if (dont_break_set.has(tree.nodes[p_node].tag) && _inline_content_only(p_node)) {
			return false;
		}
		return true;
	}

	// Elements whose children are all elements: the white space between them says nothing.
	static bool _is_structural(const String &p_tag) {
		static const char *const tags[] = { "html", "head", "ul", "ol", "menu", "table", "thead", "tbody", "tfoot", "tr", "colgroup", "select", "optgroup", "datalist", "dl", nullptr };
		for (int i = 0; tags[i]; i++) {
			if (p_tag == tags[i]) {
				return true;
			}
		}
		return false;
	}

	bool _has_text_child(int p_node) const {
		for (int c : tree.nodes[p_node].children) {
			if (tree.nodes[c].type == HtmlSourceNode::TEXT) {
				return true;
			}
		}
		return false;
	}

	// Rider's "keep white spaces inside", and (so the page reads the same) the elements whose white space the page itself keeps.
	bool _keep_ws_here(int p_node) const {
		const String &tag = tree.nodes[p_node].tag;
		if (keep_ws_set.has(tag) || (opt.html_render_safe && (tag == "listing" || tag == "xmp" || tag == "plaintext"))) {
			return true;
		}
		return text_risk && !_is_structural(tag) && tag != "body" && _has_text_child(p_node);
	}

	bool _keep_ws_inside(int p_node) const {
		int n = p_node;
		while (n > 0) {
			if (_keep_ws_here(n)) {
				return true;
			}
			n = tree.nodes[n].parent;
		}
		return false;
	}

	bool _indent_children(int p_node) const { return !no_indent_set.has(tree.nodes[p_node].tag); }

	bool _has_sub_tags(int p_node) {
		return !_sub_tags(p_node).is_empty();
	}

	// ---- Items ----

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

	static bool _entity_at(const String &p_text, int p_i, int p_end, int &r_end) {
		if (p_text[p_i] != '&') {
			return false;
		}
		int i = p_i + 1;
		if (i < p_end && p_text[i] == '#') {
			i++;
			const bool hex = i < p_end && (p_text[i] == 'x' || p_text[i] == 'X');
			if (hex) {
				i++;
			}
			const int digits = i;
			while (i < p_end && (is_digit(p_text[i]) || (hex && ((p_text[i] >= 'a' && p_text[i] <= 'f') || (p_text[i] >= 'A' && p_text[i] <= 'F'))))) {
				i++;
			}
			if (i == digits || i >= p_end || p_text[i] != ';') {
				return false;
			}
			r_end = i + 1;
			return true;
		}
		if (i >= p_end || !is_ascii_alphabet_char(p_text[i])) {
			return false;
		}
		while (i < p_end && is_ascii_alphanumeric_char(p_text[i])) {
			i++;
		}
		if (i >= p_end || p_text[i] != ';') {
			return false;
		}
		r_end = i + 1;
		return true;
	}

	void _split_text(int p_begin, int p_end, Vector<CItem> &r_items) {
		int i = p_begin;
		while (i < p_end) {
			while (i < p_end && is_ws(src[i])) {
				i++;
			}
			if (i >= p_end) {
				break;
			}
			// A word, and inside it the entities.
			int piece = i;
			while (i < p_end && !is_ws(src[i])) {
				if (src[i] == '{' && i + 1 < p_end && src[i + 1] == '{') {
					const int close = src.find("}}", i + 2);
					if (close >= 0 && close + 2 <= p_end) {
						// `{{ a  +  b }}` is text to Rider: words, a space apart. Spaces inside a string stay.
						if (piece < i) {
							CItem d;
							d.kind = CItem::WORD;
							d.begin = piece;
							d.end = i;
							r_items.push_back(d);
						}
						int j = i;
						const int braces_end = close + 2;
						while (j < braces_end) {
							while (j < braces_end && is_ws(src[j])) {
								j++;
							}
							if (j >= braces_end) {
								break;
							}
							const int word_begin = j;
							char32_t quote = 0;
							while (j < braces_end && (quote != 0 || !is_ws(src[j]))) {
								if (quote != 0) {
									if (src[j] == '\\' && j + 1 < braces_end) {
										j++;
									} else if (src[j] == quote) {
										quote = 0;
									}
								} else if (src[j] == '"' || src[j] == '\'' || src[j] == '`') {
									quote = src[j];
								}
								j++;
							}
							CItem word;
							word.kind = CItem::WORD;
							word.begin = word_begin;
							word.end = j;
							r_items.push_back(word);
						}
						i = braces_end;
						piece = i;
						continue;
					}
				}
				int entity_end = 0;
				if (_entity_at(src, i, p_end, entity_end)) {
					if (piece < i) {
						CItem d;
						d.kind = CItem::WORD;
						d.begin = piece;
						d.end = i;
						r_items.push_back(d);
					}
					CItem e;
					e.kind = CItem::ENTITY;
					e.begin = i;
					e.end = entity_end;
					r_items.push_back(e);
					i = entity_end;
					piece = i;
					continue;
				}
				i++;
			}
			if (piece < i) {
				CItem d;
				d.kind = CItem::WORD;
				d.begin = piece;
				d.end = i;
				r_items.push_back(d);
			}
		}
	}

	bool _collect_items(int p_owner, Vector<CItem> &r_items) {
		const HtmlSourceNode &n = tree.nodes[p_owner];
		for (int i = 0; i < n.children.size(); i++) {
			const HtmlSourceNode &c = tree.nodes[n.children[i]];
			switch (c.type) {
				case HtmlSourceNode::TEXT:
					_split_text(c.span.begin, c.span.end, r_items);
					break;
				case HtmlSourceNode::COMMENT: {
					if (c.unterminated) {
						return _fail(c.span.begin, "a comment that is never closed");
					}
					CItem item;
					item.kind = CItem::COMMENT;
					item.node = n.children[i];
					item.begin = c.span.begin;
					item.end = c.span.end;
					r_items.push_back(item);
				} break;
				case HtmlSourceNode::ELEMENT: {
					CItem item;
					item.kind = CItem::TAG;
					item.node = n.children[i];
					item.begin = c.span.begin;
					item.end = c.span.end;
					if (_is_self_closed(n.children[i])) {
						item.end = c.start_tag_span.end;
						r_items.push_back(item);
						if (!_collect_items(n.children[i], r_items)) {
							return false;
						}
						continue;
					}
					r_items.push_back(item);
				} break;
				default:
					break;
			}
		}
		return true;
	}

	// The things a container holds, in order. Directives are not nodes of the tree: they are found by position.
	bool _build_items(int p_node, int p_inner_begin, int p_inner_end, bool p_check_end, Vector<CItem> &r_items) {
		if (!_collect_items(p_node, r_items)) {
			return false;
		}
		for (const SourceSpan &d : tree.directives) {
			if (d.begin < p_inner_begin || d.begin >= p_inner_end) {
				continue;
			}
			bool inside = false;
			for (const CItem &item : r_items) {
				if (d.begin >= item.begin && d.begin < item.end) {
					inside = true;
					break;
				}
			}
			if (inside) {
				continue;
			}
			CItem item;
			item.kind = CItem::DIRECTIVE;
			item.begin = d.begin;
			item.end = d.end;
			r_items.push_back(item);
		}
		for (int i = 1; i < r_items.size(); i++) {
			for (int j = i; j > 0 && r_items[j].begin < r_items[j - 1].begin; j--) {
				SWAP(r_items.write[j], r_items.write[j - 1]);
			}
		}
		int last_end = p_inner_begin;
		for (const CItem &item : r_items) {
			if (item.begin < last_end || !measure_gap(src, last_end, item.begin).clean) {
				return _fail(item.begin, "text the scanner did not read");
			}
			last_end = item.end;
		}
		if (p_check_end && !measure_gap(src, last_end, p_inner_end).clean) {
			return _fail(last_end, "text the scanner did not read");
		}
		return true;
	}

	// What an element holds between its tags (cached: the policy asks about it more than once).
	const Vector<CItem> &_items(int p_node) {
		if (items_cache.has(p_node)) {
			return items_cache[p_node];
		}
		Vector<CItem> items;
		const HtmlSourceNode &n = tree.nodes[p_node];
		if (!n.start_tag_unterminated && !HtmlSourceTree::is_void_tag(n.tag) && !_is_self_closed(p_node)) {
			const bool has_end = n.end_tag_span.is_valid();
			const int inner_begin = n.start_tag_span.end;
			const int inner_end = has_end ? n.end_tag_span.begin : n.span.end;
			String saved_error = error;
			int saved_offset = error_offset;
			error = String();
			_build_items(p_node, inner_begin, inner_end, has_end, items);
			error = saved_error;
			error_offset = saved_offset;
		}
		items_cache[p_node] = items;
		return items_cache[p_node];
	}

	int _tag_end(int p_node) {
		const HtmlSourceNode &n = tree.nodes[p_node];
		if (n.end_tag_span.is_valid()) {
			return n.end_tag_span.end;
		}
		const Vector<CItem> &items = _items(p_node);
		if (items.is_empty()) {
			return n.start_tag_span.end;
		}
		const CItem &last = items[items.size() - 1];
		return last.kind == CItem::TAG ? _tag_end(last.node) : last.end;
	}

	int _item_end(const CItem &p_item) {
		return p_item.kind == CItem::TAG ? _tag_end(p_item.node) : p_item.end;
	}

	bool _tag_has_lf(int p_node) {
		const int end = _tag_end(p_node);
		for (int i = tree.nodes[p_node].start_tag_span.begin; i < end; i++) {
			if (src[i] == '\n') {
				return true;
			}
		}
		return false;
	}

	// ---- Spacings ----

	HfSpacing _spacing(int p_min, int p_max, int p_lf, bool p_keep_lb) const {
		HfSpacing s;
		s.min_spaces = p_min;
		s.max_spaces = MAX(p_min, p_max);
		s.min_lf = p_lf;
		s.keep_lb = p_keep_lb;
		s.keep_blank = keep_blank;
		if (p_lf > 1 && p_lf - 1 > s.keep_blank) {
			s.keep_blank = p_lf - 1;
		}
		return s;
	}

	HfSpacing _safe(bool p_keep_lb) const {
		HfSpacing s = _spacing(0, 0, 0, p_keep_lb);
		s.safe = true;
		return s;
	}

	HfSpacing _read_only() const {
		HfSpacing s;
		s.read_only = true;
		s.keep_lb = true;
		return s;
	}

	HfSpacing _dependent(int p_first, int p_last, bool p_keep_lb) const {
		HfSpacing s = _spacing(0, 0, 0, p_keep_lb);
		s.dependent = true;
		s.dep_first = p_first;
		s.dep_last = p_last;
		return s;
	}

	// SyntheticBlock.getSpacing() for two neighbours in the content of a tag (p_tag_node is 0 at the top of the document).
	HfSpacing _content_spacing(const Vector<CItem> &p_items, int p_a, int p_b, int p_tag_node) {
		const CItem &a = p_items[p_a];
		const CItem &b = p_items[p_b];
		const bool keep_ws = p_tag_node > 0 && _keep_ws_inside(p_tag_node);
		const int a_end = _item_end(a);
		const bool ws_between = a_end < b.begin;

		if (b.kind == CItem::COMMENT) {
			return _spacing(0, HF_ANY, 0, true);
		}
		// After a comment the platform looks at the thing before the comment.
		bool first_is_text = a.is_text();
		bool first_is_tag = a.kind == CItem::TAG;
		bool first_is_data = a.kind == CItem::WORD;
		bool first_is_entity = a.kind == CItem::ENTITY;
		bool first_is_inline_text_el = a.is_text() || (a.kind == CItem::TAG && _is_inline(a.node));
		const CItem *first_tag_item = a.kind == CItem::TAG ? &a : nullptr;
		if (a.kind == CItem::COMMENT) {
			first_is_text = first_is_tag = first_is_data = first_is_entity = false;
			first_is_inline_text_el = false;
			first_tag_item = nullptr;
			if (p_a > 0) {
				const CItem &p = p_items[p_a - 1];
				const bool ws_before = _item_end(p) < a.begin;
				if (p.is_text()) {
					if (ws_before) {
						first_is_text = true; // White space inside the run of text.
					} else if (p.kind == CItem::ENTITY) {
						first_is_text = true;
						first_is_entity = true;
					} else {
						first_is_text = true;
						first_is_data = true;
					}
				} else if (p.kind == CItem::TAG && !ws_before) {
					first_is_tag = true;
					first_tag_item = &p;
				}
			}
		}
		const bool second_is_text = b.is_text();
		const bool second_is_tag = b.kind == CItem::TAG;
		const bool second_is_data = b.kind == CItem::WORD;
		const bool second_is_entity = b.kind == CItem::ENTITY;
		const bool second_inline_text_el = b.is_text() || (b.kind == CItem::TAG && _is_inline(b.node));

		if (((first_is_text && second_is_text) || (first_is_tag && second_is_tag) || (first_is_tag && second_is_text) || (first_is_text && second_is_tag)) && keep_ws) {
			return _read_only();
		}
		if (first_is_entity || second_is_entity) {
			return _safe(keep_lb);
		}
		if (first_is_data && second_is_data) {
			// Pieces of one word (`(x{{ a }})`) stay together.
			return ws_between ? _spacing(1, 1, 0, keep_lb_text) : _safe(keep_lb_text);
		}
		// child1.isTextElement() && child2.isTextElement(): a comment is none; a tag is when it is inline.
		const bool first_text_element = a.kind == CItem::COMMENT ? false : first_is_inline_text_el;
		if (first_text_element && second_inline_text_el) {
			return _safe(keep_lb_text);
		}
		if (first_is_tag && first_tag_item && _always_begin(first_tag_item->node)) {
			return _spacing(0, 0, 1, true);
		}
		if ((first_is_text || first_is_tag) && second_is_tag) {
			const HtmlSourceNode &bn = tree.nodes[b.node];
			// insertLineBreakBeforeTag: the tag before is a tag too, and this one is in the list.
			bool prev_is_tag = p_b > 0 && p_items[p_b - 1].kind == CItem::TAG;
			if (prev_is_tag && insert_lb_set.has(bn.tag)) {
				return _spacing(0, HF_ANY, 1, keep_lb);
			}
			if (remove_lb_set.has(bn.tag)) {
				return _spacing(0, HF_ANY, 0, keep_lb);
			}
		}
		if (first_is_tag && second_is_text) {
			if (first_text_element || ws_between) {
				return _safe(true);
			}
			return _spacing(0, 0, 0, true);
		}
		if (first_is_text && second_is_tag) {
			if (second_inline_text_el || ws_between) {
				return _safe(true);
			}
			return _spacing(0, 0, 0, true);
		}
		if (first_is_tag && second_is_tag) {
			return _spacing(0, HF_ANY, 0, true);
		}
		return _spacing(0, HF_ANY, 0, keep_lb_text);
	}

	// Facts about the content block of a tag, and about its two tags, for XmlTagBlock.getSpacing().
	SBlock _content_block(const Vector<CItem> &p_items, int p_tag_node) {
		SBlock b;
		b.kind = SB_CONTENT;
		const CItem &first = p_items[0];
		const CItem &last = p_items[p_items.size() - 1];
		b.begin = first.begin;
		b.end = _item_end(last);
		b.starts_with_text = first.is_text();
		b.ends_with_text = last.is_text();
		b.starts_with_tag = first.kind == CItem::TAG;
		b.ends_with_tag = last.kind == CItem::TAG;
		b.start_tag = b.starts_with_tag ? first.node : -1;
		b.starts_with_text_element = b.starts_with_text || (b.starts_with_tag && _is_inline(first.node));
		b.ends_with_text_element = b.ends_with_text || (b.ends_with_tag && _is_inline(last.node));
		if (b.ends_with_tag) {
			b.insert_lf_after = _always_begin(last.node);
		} else if (b.ends_with_text) {
			b.insert_lf_after = p_tag_node > 0 && _always_begin(p_tag_node);
		}
		return b;
	}

	SBlock _desc_block(SbKind p_kind, int p_tag_node, int p_begin, int p_end, bool p_ends_with_gt) {
		SBlock b;
		b.kind = p_kind;
		b.begin = p_begin;
		b.end = p_end;
		const bool inl = _is_inline(p_tag_node);
		b.starts_with_text_element = inl;
		b.ends_with_text_element = p_ends_with_gt && inl;
		return b;
	}

	// XmlTagBlock.getSpacing(): between the start tag, the content and the end tag.
	HfSpacing _block_spacing(int p_tag_node, const SBlock &p_a, const SBlock &p_b, int p_first_leaf_of_tag) {
		if (_keep_ws_inside(p_tag_node)) {
			return _read_only();
		}
		if (p_b.starts_with_tag) {
			const int child = p_b.start_tag;
			if (_keep_ws_inside(child) && _tag_has_lf(child)) {
				if (_indent_children(p_tag_node)) {
					return _read_only();
				}
				return _spacing(0, 0, 0, true);
			}
		}
		const bool save_spaces = p_a.end < p_b.begin;
		if (p_a.ends_with_text_element && p_b.starts_with_text_element) {
			return _safe(keep_lb_text);
		}
		if (!p_a.is_desc() && p_a.ends_with_text) {
			if (p_a.insert_lf_after) {
				return _dependent(p_first_leaf_of_tag, -1, keep_lb);
			}
			if (save_spaces) {
				return _safe(keep_lb);
			}
			return _spacing(0, 0, 0, keep_lb);
		}
		if (p_a.is_desc() && p_b.is_desc()) {
			return _spacing(0, 0, 0, keep_lb);
		}
		if (p_b.starts_with_text) {
			if (save_spaces) {
				return _safe(true);
			}
			return _spacing(0, 0, 0, true);
		}
		if (p_a.is_desc() && p_b.starts_with_tag) {
			return _spacing(0, 0, 0, true);
		}
		if (p_a.insert_lf_after) {
			return _spacing(0, 0, 1, true);
		}
		if (p_a.ends_with_tag && p_b.is_desc()) {
			return _spacing(0, 0, 0, true);
		}
		return _spacing(0, HF_ANY, 0, true);
	}

	// ---- Leaves ----

	// The columns the text takes, as IntelliJ's formatter counts them: a tab is a tab stop's worth, a character of the Hiragana, Katakana
	// and CJK ideograph blocks two, any other one.
	int _width_of(const String &p_text, int p_from, int p_to) const {
		int width = 0;
		for (int i = p_from; i < p_to; i++) {
			const char32_t c = p_text[i];
			width += c == '\t' ? opt.tab_width : (_is_wide(c) ? 2 : 1);
		}
		return width;
	}

	static bool _is_wide(char32_t p_c) {
		return (p_c >= 0x3040 && p_c <= 0x30FF) || (p_c >= 0x3400 && p_c <= 0x4DBF) || (p_c >= 0x4E00 && p_c <= 0x9FFF) || (p_c >= 0xF900 && p_c <= 0xFAFF);
	}

	// The length of the text in UTF-16 code units, which is what a leaf's length is to Java.
	static int _utf16_length(const String &p_text, int p_from, int p_to) {
		int length = p_to - p_from;
		for (int i = p_from; i < p_to; i++) {
			if (p_text[i] > 0xFFFF) {
				length++;
			}
		}
		return length;
	}

	int _new_wrap(HfWrapType p_type, bool p_first) {
		HfWrap wrap;
		wrap.type = p_type;
		wrap.first = p_first;
		W.push_back(wrap);
		return W.size() - 1;
	}

	// Adds a leaf over [p_begin, p_end) of the source with the given spacing.
	int _add(int p_begin, int p_end, const HfSpacing &p_sp, int p_wrap, int p_own, int p_base, const String &p_literal = String(), bool p_has_literal = false) {
		HfLeaf leaf;
		leaf.begin = p_begin;
		leaf.end = p_end;
		leaf.literal = p_literal;
		leaf.has_literal = p_has_literal;
		leaf.sp = p_sp;
		leaf.wrap = p_wrap;
		leaf.own_indent = p_own;
		leaf.base_tag = p_base;
		leaf.first = L.is_empty();
		if (p_has_literal) {
			leaf.length = _utf16_length(p_literal, 0, p_literal.length());
			leaf.last_line_symbols = _width_of(p_literal, 0, p_literal.length());
		} else {
			const int nl = src.find_char('\n', p_begin);
			if (nl >= 0 && nl < p_end) {
				leaf.multiline = true;
				leaf.length = _utf16_length(src, p_begin, p_end);
				const int last_nl = src.rfind_char('\n', p_end - 1);
				leaf.last_line_symbols = _width_of(src, last_nl + 1, p_end);
			} else {
				leaf.length = _utf16_length(src, p_begin, p_end);
				leaf.last_line_symbols = _width_of(src, p_begin, p_end);
			}
		}
		const int ws_from = L.is_empty() ? p_begin : prev_end;
		leaf.ws_begin = ws_from;
		leaf.ws_end = p_begin;
		if (!L.is_empty()) {
			int lf = 0;
			int cols = 0;
			for (int i = ws_from; i < p_begin; i++) {
				const char32_t c = src[i];
				if (c == '\n') {
					lf++;
					cols = 0;
				} else if (c == '\r') {
					if (!(i + 1 < p_begin && src[i + 1] == '\n')) {
						lf++;
						cols = 0;
					}
				} else if (c == '\t') {
					cols += opt.tab_width - (cols % opt.tab_width);
				} else {
					cols++;
				}
			}
			leaf.o_lf = lf;
			leaf.o_cols = cols;
		}
		prev_end = p_end;
		L.push_back(leaf);
		return L.size() - 1;
	}

	// ---- Building the leaves ----

	bool _build() {
		Vector<CItem> items;
		if (!_build_items(0, 0, src.length(), true, items)) {
			return false;
		}
		for (int i = 0; i < items.size(); i++) {
			HfSpacing sp = _spacing(0, HF_ANY, 0, keep_lb);
			if (i > 0) {
				// A line break after a comment or a declaration is always kept; between other things the code style decides.
				if (items[i - 1].kind == CItem::COMMENT || items[i - 1].kind == CItem::DIRECTIVE) {
					sp = _spacing(0, HF_ANY, 0, true);
				}
				// Words of one run of text stand a space apart, as in any XmlText.
				const CItem &a = items[i - 1];
				const CItem &b = items[i];
				if (a.kind == CItem::WORD && b.kind == CItem::WORD) {
					sp = _item_end(a) < b.begin ? _spacing(1, 1, 0, keep_lb_text) : _safe(keep_lb_text);
				} else if ((a.kind == CItem::ENTITY || b.kind == CItem::ENTITY) && a.is_text() && b.is_text()) {
					sp = _safe(keep_lb);
				}
			}
			const int before = L.size();
			if (!_build_item(items[i], items, i, sp, 0, -1, -1)) {
				return false;
			}
			if (before < L.size()) {
				L.write[before].guard = _sensitive(i > 0 ? &items[i - 1] : nullptr, &items[i], 0);
			}
		}
		return error.is_empty();
	}

	// One thing of a container's content. p_own is the indentation of its line from p_base's line.
	bool _build_item(const CItem &p_item, const Vector<CItem> &p_items, int p_index, const HfSpacing &p_sp, int p_own, int p_base, int p_text_wrap) {
		switch (p_item.kind) {
			case CItem::DIRECTIVE:
				if (_build_doctype(p_item, p_sp, p_own, p_base)) {
					return true;
				}
				_add(p_item.begin, p_item.end, p_sp, -1, p_own, p_base);
				return true;
			case CItem::WORD:
			case CItem::ENTITY:
				_add(p_item.begin, p_item.end, p_sp, p_text_wrap, p_own, p_base);
				return true;
			case CItem::COMMENT: {
				// A comment next to text is part of the run of text, and wraps as it does.
				bool in_text = false;
				if (p_index > 0 && p_items[p_index - 1].is_text()) {
					in_text = true;
				}
				if (p_index + 1 < p_items.size() && p_items[p_index + 1].is_text()) {
					in_text = true;
				}
				_add(p_item.begin, p_item.end, p_sp, in_text ? p_text_wrap : -1, p_own, p_base);
				return true;
			}
			case CItem::TAG:
				return _build_element(p_item.node, p_sp, p_own, p_base);
			default:
				return true;
		}
	}

	// `<!DOCTYPE html PUBLIC "..." "...">` as Rider lays it out: its words stand as far apart as they were written, a line break in it
	// stays (and is indented as a wrapped attribute is), and a line that runs over breaks before the word that does. False when the
	// directive is not a doctype of more than one word.
	bool _build_doctype(const CItem &p_item, const HfSpacing &p_sp, int p_own, int p_base) {
		if (p_item.end - p_item.begin < 10 || src.substr(p_item.begin, 9).to_lower() != "<!doctype") {
			return false;
		}
		Vector<Vector2i> words;
		int i = p_item.begin;
		while (i < p_item.end) {
			while (i < p_item.end && is_ws(src[i])) {
				i++;
			}
			if (i >= p_item.end) {
				break;
			}
			const int word_begin = i;
			char32_t quote = 0;
			while (i < p_item.end && (quote != 0 || !is_ws(src[i]))) {
				if (quote != 0) {
					if (src[i] == quote) {
						quote = 0;
					}
				} else if (src[i] == '"' || src[i] == '\'') {
					quote = src[i];
				}
				i++;
			}
			words.push_back(Vector2i(word_begin, i));
		}
		if (words.size() < 2) {
			return false;
		}
		_add(words[0].x, words[0].y, p_sp, -1, p_own, p_base);
		const int wrap = _new_wrap(HW_NORMAL, false);
		for (int k = 1; k < words.size(); k++) {
			const Gap g = measure_gap(src, words[k - 1].y, words[k].x);
			const int spaces = g.newlines > 0 ? 1 : words[k].x - words[k - 1].y;
			_add(words[k].x, words[k].y, _spacing(spaces, spaces, 0, true), wrap, opt.continuation_indent, p_base);
		}
		return true;
	}

	// What a <script> holds: 1 JavaScript, 2 JSON, 0 anything else (a template, a data block: left as it is).
	// The body of a script that holds an HTML template, laid out as the children of a block element would be (the way Rider lays it out):
	// the text formatted inside a <section> of a document of its own, with the margin that is left, and handed back as operations on
	// lines, relative to the level the lines start at. r_first_break: the first child goes on a line of its own. False when it cannot be.
	bool _format_template(int p_begin, int p_end, int p_base_level, Vector<JsOp> &r_ops, bool &r_first_break) const {
		const String body = src.substr(p_begin, p_end - p_begin);
		const String lower = body.to_lower();
		if (lower.contains("<pre") || lower.contains("<textarea") || lower.contains("<listing") || lower.contains("<plaintext") || lower.contains("<xmp")) {
			return false; // White space that shows would change with the indentation; <section> is the wrapper.
		}
		LangFormatOptions nested = opt;
		nested.eol = "\n";
		nested.final_newline = 0;
		if (nested.max_line_length > 0) {
			nested.max_line_length = MAX(nested.max_line_length - MAX(p_base_level - 1, 0) * unit, 20);
		}
		const Ref<LangDocument> fragment = LangDocument::analyse("template.html", "<section>" + body + "</section>");
		const LangFormatResult result = lang_format(**fragment, nested, Vector<Vector2i>());
		if (result.error != OK) {
			return false;
		}
		Vector<String> lines = result.text.split("\n", true);
		if (lines.size() < 1 || !lines[0].begins_with("<section>") || !lines[lines.size() - 1].ends_with("</section>")) {
			return false;
		}
		lines.write[lines.size() - 1] = lines[lines.size() - 1].substr(0, lines[lines.size() - 1].length() - 10);
		r_first_break = lines[0] == "<section>";
		if (r_first_break) {
			lines.remove_at(0);
		} else {
			lines.write[0] = lines[0].substr(9);
		}
		int blank = 0;
		bool first = true;
		for (int i = 0; i < lines.size(); i++) {
			const String &line = lines[i];
			if (line.strip_edges().is_empty()) {
				blank++;
				continue;
			}
			int cols = 0;
			int k = 0;
			while (k < line.length() && (line[k] == ' ' || line[k] == '\t')) {
				cols += line[k] == '\t' ? opt.tab_width : 1;
				k++;
			}
			if (!first) {
				cols = MAX(cols - unit, 0);
				JsOp brk;
				brk.type = JsOp::BRK;
				brk.a = cols / unit;
				brk.b = blank;
				brk.c = cols % unit;
				r_ops.push_back(brk);
			}
			JsOp lit;
			lit.type = JsOp::LIT;
			lit.text = line.substr(k);
			r_ops.push_back(lit);
			first = false;
			blank = 0;
		}
		return !first;
	}

	// What a <script> or <style> body is indented by: the indent of its own language (Rider: 4 spaces) rather than the HTML's.
	int _embedded_own(int p_child_own) const {
		return p_child_own > 0 && opt.embedded_indent_size > 0 ? opt.embedded_indent_size : p_child_own;
	}

	LangFormatOptions _embedded_options() const {
		LangFormatOptions o = opt;
		o.indent = String(" ").repeat(opt.embedded_indent_size);
		o.tab_width = opt.embedded_indent_size;
		return o;
	}

	// Does the leaf write its lines with the indent of its own language?
	bool _fixed_indent(const HfLeaf &p_leaf) const {
		return opt.embedded_indent_size > 0 && ((p_leaf.kind == HL_SCRIPT && !p_leaf.json && !p_leaf.template_html) || p_leaf.kind == HL_CSS);
	}

	int _script_kind(int p_node) const {
		const HtmlSourceNode &n = tree.nodes[p_node];
		String type;
		bool has_type = false;
		String language;
		for (const HtmlSourceNode::Attr &a : n.attributes) {
			if (a.name == "type") {
				type = a.value.strip_edges().to_lower();
				has_type = true;
			} else if (a.name == "language") {
				language = a.value.strip_edges().to_lower();
			}
		}
		if (has_type) {
			if (type == "application/json" || type == "application/ld+json") {
				return 2;
			}
			if (type == "text/html" || type.contains("template")) {
				return 3; // A template Rider lays out as HTML (text/template, text/x-template, text/ng-template, ...).
			}
			if (type == "text/javascript" || type == "application/javascript" || type == "module" || type == "text/ecmascript" || type == "application/ecmascript") {
				return 1;
			}
			return 0;
		}
		return language.is_empty() || language == "javascript" || language == "js" ? 1 : 0;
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

	bool _build_element(int p_node, const HfSpacing &p_sp, int p_own, int p_base) {
		const HtmlSourceNode &n = tree.nodes[p_node];
		if (n.start_tag_unterminated) {
			return _fail(n.start_tag_span.begin, "a tag that is never closed");
		}
		const int tag_index = T.size();
		HfTag tag;
		tag.node = p_node;
		tag.parent = p_base;
		tag.indent_children = _indent_children(p_node);
		T.push_back(tag);
		const bool always_begin = _always_begin(p_node);

		// `<` and the name.
		const int lt = _add(n.start_tag_span.begin, n.start_tag_span.begin + 1, p_sp, _new_wrap(always_begin ? HW_ALWAYS : HW_NORMAL, true), p_own, p_base);
		T.write[tag_index].first_leaf = lt;
		_add(n.name_span.begin - 0, n.name_span.end, _spacing(0, HF_ANY, 0, keep_lb_text), -1, 0, tag_index);

		// Attributes: aligned with the first one when they wrap.
		const int gt = n.start_tag_span.end - 1;
		bool slash = n.self_closing;
		int attr_wrap = -1;
		int align = -1;
		if (!n.attributes.is_empty()) {
			attr_wrap = _new_wrap(HW_NORMAL, false);
			if (opt.html_align_attributes) {
				HfAlign a;
				A.push_back(a);
				align = A.size() - 1;
			}
		}
		for (int i = 0; i < n.attributes.size(); i++) {
			const HtmlSourceNode::Attr &a = n.attributes[i];
			if (a.unterminated) {
				return _fail(a.span.begin, "an attribute value that is never closed");
			}
			if (a.span.end > gt - 1) {
				slash = false; // The slash is part of an unquoted value.
			}
			const int name_leaf = _add(a.name_span.begin, a.name_span.end, _spacing(1, 1, 0, keep_lb), attr_wrap, opt.continuation_indent, tag_index);
			L.write[name_leaf].align = align;
			if (a.has_value) {
				// The `=` is the first character after the name that is not white space.
				int eq = a.name_span.end;
				while (eq < a.span.end && is_ws(src[eq])) {
					eq++;
				}
				if (eq >= a.span.end || src[eq] != '=') {
					return _fail(a.name_span.end, "an attribute with no `=`");
				}
				_add(eq, eq + 1, _spacing(0, 0, 0, keep_lb), -1, opt.continuation_indent, tag_index);
				const int value_begin = a.value_span.begin - (a.quote ? 1 : 0);
				const int value_end = a.value_span.end + (a.quote ? 1 : 0);
				if (!measure_gap(src, eq + 1, value_begin).clean) {
					return _fail(eq + 1, "unexpected text in a tag");
				}
				_add(value_begin, value_end, _spacing(0, 0, 0, keep_lb), -1, opt.continuation_indent, tag_index);
			}
		}
		// What is left between the last attribute and the `>` is white space and the slash.
		const int after_attrs = prev_end;
		for (int i = after_attrs; i < gt; i++) {
			if (!is_ws(src[i]) && src[i] != '/') {
				return _fail(i, "unexpected text in a tag");
			}
		}
		if (!slash && src[gt] != '>') {
			return _fail(gt, "a tag that is never closed");
		}
		const HfSpacing end_sp = _spacing(0, 0, 0, keep_lb);
		int desc_start_last = 0;
		if (slash) {
			desc_start_last = _add(gt - 1, gt + 1, end_sp, -1, 0, tag_index, "/>", true);
		} else {
			desc_start_last = _add(gt, gt + 1, end_sp, -1, 0, tag_index);
		}
		const int desc_end = n.start_tag_span.end;

		if (HtmlSourceTree::is_void_tag(n.tag) || _is_self_closed(p_node) || slash) {
			T.write[tag_index].last_leaf = desc_start_last;
			return true;
		}

		const bool has_end = n.end_tag_span.is_valid();
		const int inner_begin = n.start_tag_span.end;
		const int inner_end = has_end ? n.end_tag_span.begin : n.span.end;
		const int text_wrap = _new_wrap(HW_NORMAL, true);
		const int child_own = T[tag_index].indent_children ? unit : 0;

		Vector<CItem> items;
		if (!_build_items(p_node, inner_begin, inner_end, has_end, items)) {
			return false;
		}

		const SBlock desc_start = _desc_block(SB_DESC_START, p_node, n.start_tag_span.begin, desc_end, true);
		int last_leaf = desc_start_last;
		int content_end_offset = desc_end;

		if (n.tag == "script" || n.tag == "style") {
			// The body is not read as HTML: one block, as the formatter of its language lays it out.
			int first = inner_begin;
			while (first < inner_end && is_ws(src[first])) {
				first++;
			}
			int last = inner_end;
			while (last > first && is_ws(src[last - 1])) {
				last--;
			}
			if (first < last) {
				const HfSpacing dflt = _spacing(0, HF_ANY, 0, true);
				int leaf_index = -1;
				if (n.tag == "style") {
					int region = -1;
					if (_find_style_region(p_node, region)) {
						leaf_index = _add(first, last, dflt, -1, _embedded_own(child_own), tag_index);
						L.write[leaf_index].kind = HL_CSS;
						L.write[leaf_index].css_region = region;
						L.write[leaf_index].multiline = true;
					}
				}
				if (leaf_index < 0 && n.tag == "script") {
					const int script_kind = _script_kind(p_node);
					Vector<JsOp> ops;
					bool first_break = false;
					const bool own_indent = script_kind == 1 && opt.embedded_indent_size > 0;
					if (script_kind != 0 && (script_kind == 3 ? _format_template(first, last, 0, ops, first_break) : format_script(src, first, last, script_kind == 2, own_indent ? _embedded_options() : opt, 0, 0, true, ops))) {
						leaf_index = _add(first, last, first_break ? _spacing(0, HF_ANY, 1, true) : dflt, -1, script_kind == 1 ? _embedded_own(child_own) : child_own, tag_index);
						HfLeaf &sl = L.write[leaf_index];
						sl.kind = HL_SCRIPT;
						sl.json = script_kind == 2;
						sl.template_html = script_kind == 3;
						sl.multiline = script_ops_multiline(ops);
						int width = 0;
						for (const JsOp &o : ops) {
							if (o.type == JsOp::BRK) {
								width = o.a * (own_indent ? opt.embedded_indent_size : unit) + o.c;
							} else if (o.type == JsOp::SPACE) {
								width++;
							} else if (o.type == JsOp::EMIT) {
								width += _width_of(src, o.a, o.b);
							} else if (o.type == JsOp::LIT) {
								width += _width_of(o.text, 0, o.text.length());
							}
						}
						sl.last_line_symbols = width;
					}
				}
				if (leaf_index < 0) {
					leaf_index = _add(first, last, dflt, -1, child_own, tag_index);
					L.write[leaf_index].kind = HL_FOREIGN;
					const String code = src.substr(first, last - first);
					// Text that holds a template literal or a line continued with a backslash is meaningful in its white space.
					L.write[leaf_index].reindent = !(code.contains_char('`') || code.contains("\\\n"));
					L.write[leaf_index].multiline = true;
				}
				last_leaf = leaf_index;
				content_end_offset = last;
			}
		} else if (!items.is_empty()) {
			const SBlock content = _content_block(items, p_node);
			const HfSpacing first_sp = _block_spacing(p_node, desc_start, content, lt);
			for (int i = 0; i < items.size(); i++) {
				HfSpacing sp = first_sp;
				if (i > 0) {
					sp = _content_spacing(items, i - 1, i, p_node);
				}
				const int before = L.size();
				const int tag_before = T.size();
				if (!_build_item(items[i], items, i, sp, child_own, tag_index, text_wrap)) {
					return false;
				}
				if (items[i].kind == CItem::TAG) {
					T.write[tag_before].item_index = i;
				}
				T.write[tag_index].items_first.push_back(before);
				if (before < L.size()) {
					L.write[before].guard = _sensitive(i > 0 ? &items[i - 1] : nullptr, &items[i], p_node);
				}
			}
			last_leaf = L.size() - 1;
			content_end_offset = content.end;
		}

		if (has_end) {
			const SBlock end_block = _desc_block(SB_DESC_END, p_node, n.end_tag_span.begin, n.end_tag_span.end, true);
			SBlock prev_block = desc_start;
			if (last_leaf != desc_start_last) {
				if (n.tag == "script" || n.tag == "style") {
					prev_block = SBlock();
					prev_block.kind = SB_CONTENT;
					prev_block.begin = L[last_leaf].begin;
					prev_block.end = content_end_offset;
				} else {
					prev_block = _content_block(items, p_node);
				}
			}
			HfSpacing sp;
			if (n.tag == "script" || n.tag == "style") {
				sp = (last_leaf != desc_start_last) ? _spacing(0, HF_ANY, 0, true) : _block_spacing(p_node, desc_start, end_block, lt);
			} else {
				sp = _block_spacing(p_node, prev_block, end_block, lt);
			}
			// The end tag: `</`, the name, `>`.
			int i = n.end_tag_span.begin + 2;
			const int name_begin = i;
			while (i < n.end_tag_span.end && !is_ws(src[i]) && src[i] != '>') {
				i++;
			}
			// The end tag of an element with elements in it breaks where the line is full. One after text in a block (white space that is
			// dependent) is only a place to go back to when its name or `>` runs over, as Rider does whatever the platform's source says.
			int wrap = -1;
			if (_has_sub_tags(p_node)) {
				wrap = _new_wrap(HW_NORMAL, true);
			} else if (sp.dependent) {
				wrap = _new_wrap(HW_NORMAL, true);
				W.write[wrap].candidate_only = true;
			}
			const int end_lt = _add(n.end_tag_span.begin, n.end_tag_span.begin + 2, sp, wrap, 0, tag_index);
			const bool has_content = last_leaf != desc_start_last;
			if (n.tag != "script" && n.tag != "style") {
				L.write[end_lt].guard = _sensitive(has_content ? &items[items.size() - 1] : nullptr, nullptr, p_node);
			}
			if (sp.dependent) {
				L.write[end_lt].sp.dep_first = lt;
			}
			_add(name_begin, i, _spacing(0, HF_ANY, 0, keep_lb_text), -1, 0, tag_index);
			const int end_gt = _add(i, n.end_tag_span.end, _spacing(0, 0, 0, keep_lb), -1, 0, tag_index);
			// The white space between the name and `>` goes: the `>` leaf covers it.
			L.write[end_gt].begin = n.end_tag_span.end - 1;
			L.write[end_gt].length = 1;
			L.write[end_gt].last_line_symbols = 1;
			last_leaf = end_gt;
		}
		T.write[tag_index].last_leaf = last_leaf;
		// Dependent spacings name the leaf the range ends with.
		for (int i = T[tag_index].first_leaf; i <= last_leaf; i++) {
			if (L[i].sp.dependent && L[i].sp.dep_last < 0 && L[i].sp.dep_first == lt) {
				L.write[i].sp.dep_last = last_leaf;
			}
		}
		return true;
	}

	// ---- The engine: WhiteSpace ----

	bool _contains_lf(int p_i) const { return L[p_i].first || L[p_i].lf > 0; }
	bool _is_read_only(int p_i) const { return L[p_i].f_ro || (L[p_i].f_safe && L[p_i].cols == 0 && L[p_i].lf == 0); }

	template <typename F>
	void _modify(int p_i, F p_action) {
		HfLeaf &b = L.write[p_i];
		if (b.f_ro) {
			return;
		}
		const bool before = b.cols == 0 && b.lf == 0;
		p_action(b);
		if (b.f_safe) {
			const bool after = b.cols == 0 && b.lf == 0;
			if (before && !after) {
				b.cols = 0;
				b.lf = 0;
			} else if (!before && after) {
				b.cols = 1;
			}
		}
	}

	bool _refresh(int p_i) {
		HfSpacing &s = L.write[p_i].sp;
		if (!s.dependent) {
			return false;
		}
		// containsLineFeedsOrTooLong(): any of the leaves of the range has a line break in itself, or the white space before the next.
		bool contains = false;
		if (s.dep_first >= 0 && s.dep_last >= s.dep_first) {
			const int start = L[s.dep_first].begin;
			int child = s.dep_first;
			while (child < s.dep_last) {
				if (L[child].multiline || L[child].begin - start > HF_MAX_COLUMN) {
					contains = true;
					break;
				}
				child++;
				if (_contains_lf(child) && child <= s.dep_last) {
					contains = true;
					break;
				}
			}
		}
		s.dep_flag = contains;
		return contains;
	}

	void _arrange_spaces(int p_i) {
		const HfSpacing sp = L[p_i].sp;
		if (sp.none) {
			return;
		}
		_modify(p_i, [&](HfLeaf &b) {
			if (b.lf == 0) {
				if (sp.min_spaces >= 0 && b.cols < sp.min_spaces) {
					b.cols = sp.min_spaces;
				}
				if (sp.max_spaces >= 0 && b.cols > sp.max_spaces) {
					b.cols = sp.max_spaces;
				}
			}
		});
	}

	void _arrange_line_feeds(int p_i) {
		if (L[p_i].sp.none) {
			_modify(p_i, [&](HfLeaf &b) {
				if (b.first) {
					b.lf = 0;
					b.cols = 0;
				}
			});
			return;
		}
		_refresh(p_i);
		const HfSpacing sp = L[p_i].sp;
		_modify(p_i, [&](HfLeaf &b) {
			const int min_lf = sp.min_lines();
			if (min_lf >= 0 && b.lf < min_lf) {
				b.lf = min_lf;
			}
			if (b.lf > 0) {
				if (sp.keep_blank > 0) {
					if (b.lf >= sp.keep_blank + 1) {
						b.lf = sp.keep_blank + 1;
					}
				} else if (b.lf > min_lf) {
					if (sp.keep_lb) {
						b.lf = MAX(min_lf, 1);
					} else {
						b.lf = min_lf;
						if (b.lf == 0) {
							b.cols = 0;
						}
					}
				}
				if (b.lf == 1 && min_lf == 0) {
					if (!sp.keep_lb) {
						b.lf = 0;
						b.cols = 0;
					}
				}
			}
		});
	}

	void _ensure_line_feed(int p_i) {
		_modify(p_i, [&](HfLeaf &b) {
			if (!(b.first || b.lf > 0)) {
				b.lf = 1;
				b.cols = 0;
			}
		});
	}

	void _remove_line_feeds(int p_i) {
		_modify(p_i, [&](HfLeaf &b) {
			b.lf = 0;
			b.cols = 0;
		});
		_arrange_line_feeds(p_i);
		_arrange_spaces(p_i);
	}

	// The column the leaf starts at (CoreFormatterUtil.getStartColumn()).
	int _start_column(int p_i) const {
		int result = 0;
		int i = p_i;
		while (true) {
			result += L[i].cols;
			if (L[i].first || L[i].lf > 0) {
				return result;
			}
			i--;
			if (result > HF_MAX_COLUMN || i < 0) {
				return result;
			}
			result += L[i].last_line_symbols;
			if (L[i].multiline) {
				return result;
			}
		}
	}

	bool _line_over(int p_i) const {
		if (margin <= 0 || L[p_i].multiline) {
			return false;
		}
		return _start_column(p_i) + L[p_i].length > margin;
	}

	// ---- The engine: indentation ----

	// What a tag's lines are indented from: where the nearest element (it or the ones it is in) that starts a line starts. A tag in
	// the middle of a line, such as an inline element or one that follows an attribute, is indented from the element around it.
	// A tag in the middle of a line that follows something that went to a new line in the same element is indented once more, for what
	// goes on a line of its own inside it (the platform's indentAlreadyUsedBefore()).
	int _tag_extra_indent(int p_tag) const {
		const int parent = T[p_tag].parent;
		if (parent < 0 || T[parent].items_first.is_empty() || _contains_lf(T[parent].items_first[0])) {
			return 0;
		}
		for (int j = 0; j < T[p_tag].item_index && j < T[parent].items_first.size(); j++) {
			if (_contains_lf(T[parent].items_first[j])) {
				return L[T[p_tag].first_leaf].own_indent;
			}
		}
		return 0;
	}

	int _tag_line_indent(int p_tag) const {
		int tag = p_tag;
		int extra = 0;
		while (tag >= 0) {
			const HfLeaf &first = L[T[tag].first_leaf];
			if (first.first || first.lf > 0) {
				return first.cols + extra;
			}
			extra += _tag_extra_indent(tag);
			tag = T[tag].parent;
		}
		return extra;
	}

	// The columns a leaf takes when it starts a line: what it is indented by, from the line its base tag starts on; an attribute that
	// wraps lines up with the first one.
	int _indent_for(int p_i) const {
		const HfLeaf &b = L[p_i];
		if (b.align >= 0) {
			const Vector<int> &resp = A[b.align].resp;
			for (int k = 0; k < resp.size(); k++) {
				if (resp[k] < p_i) {
					const HfLeaf &r = L[resp[k]];
					if (r.first || r.lf > 0) {
						return r.cols;
					}
					return _start_column(resp[k]);
				}
			}
		}
		return _tag_line_indent(b.base_tag) + b.own_indent;
	}

	void _adjust_indent(int p_i) {
		if (_contains_lf(p_i)) {
			const int cols = _indent_for(p_i);
			_modify(p_i, [&](HfLeaf &b) { b.cols = cols; });
		} else {
			_arrange_spaces(p_i);
		}
	}

	// ---- The engine: WrapProcessor ----

	bool _position_after_wrapping_is_suitable(int p_i) {
		if (_contains_lf(p_i)) {
			return true;
		}
		const int now = _start_column(p_i);
		const HfLeaf &b = L[p_i];
		if (b.f_ro || (b.f_safe && b.cols == 0 && b.lf == 0)) {
			return false; // A line break could not be put there.
		}
		const int after = _indent_for(p_i);
		return now > after;
	}

	bool _wrap_is_suitable(int p_wrap, int p_i) {
		const HfWrap &wrap = W[p_wrap];
		if (wrap.offset < p_i) {
			return true;
		}
		if (wrap.first) {
			return true;
		}
		return _position_after_wrapping_is_suitable(p_i);
	}

	int candidate = -1;

	// Arranges the line break before leaf p_i when a wrap asks for one; returns the leaf to go back to, or -1.
	int _process_wrap(int p_i) {
		const bool wrap_was_present = _contains_lf(p_i);
		if (wrap_was_present) {
			if (!L[p_i].lf_initially) {
				_remove_line_feeds(p_i);
			}
		}
		const bool wrap_is_present = _contains_lf(p_i);
		const int wrap_id = L[p_i].wrap;
		int wrap = -1;
		if (wrap_id >= 0) {
			if (W[wrap_id].offset < 0) {
				W.write[wrap_id].offset = p_i;
			}
			// getWrapToBeUsed()
			if (candidate == p_i) {
				wrap = wrap_id;
			} else if (!W[wrap_id].candidate_only && _wrap_is_suitable(wrap_id, p_i)) {
				if (W[wrap_id].type == HW_ALWAYS) {
					wrap = wrap_id;
				} else if (_line_over(p_i)) {
					wrap = wrap_id;
				}
			}
		}
		if (wrap >= 0 || wrap_is_present) {
			if (!wrap_is_present) {
				_ensure_line_feed(p_i);
			}
			candidate = -1;
		} else if (wrap_id >= 0) {
			// isCandidateToBeWrapped()
			if (_wrap_is_suitable(wrap_id, p_i) && W[wrap_id].type == HW_NORMAL && !_is_read_only(p_i) && !(W[wrap_id].candidate_only && _line_over(p_i))) {
				candidate = p_i;
			}
		}
		if (!_contains_lf(p_i) && candidate >= 0 && !_is_read_only(p_i) && _line_over(p_i)) {
			return candidate;
		}
		return -1;
	}

	int _process_token(int p_i) {
		_arrange_line_feeds(p_i);
		if (!_contains_lf(p_i)) {
			_arrange_spaces(p_i);
		}
		const int back = _process_wrap(p_i);
		if (_contains_lf(p_i)) {
			candidate = -1;
		}
		if (back >= 0) {
			return back;
		}
		_adjust_indent(p_i);
		// The leaf's line, for the leaves that are indented from it.
		HfLeaf &b = L.write[p_i];
		b.line_indent = _contains_lf(p_i) ? b.cols : (p_i > 0 ? L[p_i - 1].line_indent : 0);
		if (b.first) {
			b.line_indent = 0;
		}
		if (b.align >= 0) {
			A.write[b.align].resp.push_back(p_i);
		}
		if (b.multiline) {
			candidate = -1;
		}
		return p_i + 1;
	}

	void _arrange() {
		for (int i = 0; i < L.size(); i++) {
			HfLeaf &b = L.write[i];
			b.lf = b.o_lf;
			b.cols = b.o_cols;
			b.lf_initially = b.o_lf > 0;
			b.f_ro = b.sp.read_only;
			// A page that makes something inline must not get white space where it has none (and keeps what it has).
			b.f_safe = b.sp.safe || ((inline_risk || b.guard) && !b.first && !b.sp.read_only);
		}
		int cur = 0;
		int guard = 0;
		const int limit = L.size() * 40 + 1000;
		while (cur >= 0 && cur < L.size() && guard++ < limit) {
			// A wrap that sent the walk back leaves the leaves after it to be arranged again from their own state.
			cur = _process_token(cur);
		}
	}

	// ---- The result ----

	String _gap_text(int p_i) const {
		const HfLeaf &b = L[p_i];
		if (b.f_ro) {
			String text;
			const String raw = src.substr(b.ws_begin, b.ws_end - b.ws_begin);
			int i = 0;
			while (i < raw.length()) {
				if (raw[i] == '\r') {
					text += w_eol();
					if (i + 1 < raw.length() && raw[i + 1] == '\n') {
						i++;
					}
				} else if (raw[i] == '\n') {
					text += w_eol();
				} else {
					text += raw[i];
				}
				i++;
			}
			return text;
		}
		if (b.lf > 0) {
			String text;
			for (int i = 0; i < b.lf; i++) {
				text += w_eol();
			}
			const int cols = MAX(b.cols, 0);
			if (opt.indent.contains("\t") && opt.tab_width > 0 && !_fixed_indent(b)) {
				text += String("\t").repeat(cols / opt.tab_width) + String(" ").repeat(cols % opt.tab_width);
			} else {
				text += String(" ").repeat(cols);
			}
			return text;
		}
		return String(" ").repeat(MAX(b.cols, 0));
	}

	String w_eol() const { return w.eol; }

	bool _write() {
		for (int i = 0; i < L.size(); i++) {
			const HfLeaf &b = L[i];
			if (i > 0) {
				const String gap = _gap_text(i);
				if (!gap.is_empty()) {
					w.gap(gap);
				}
			}
			switch (b.kind) {
				case HL_TEXT:
					if (b.has_literal) {
						w.lit(b.literal);
					} else if (b.multiline) {
						w.emit_verbatim(b.begin, b.end);
					} else {
						w.emit(b.begin, b.end);
					}
					break;
				case HL_FOREIGN:
					if (b.reindent) {
						w.emit_comment(b.begin, b.end);
					} else {
						w.emit_verbatim(b.begin, b.end);
					}
					break;
				case HL_SCRIPT: {
					const int base_cols = _contains_lf(i) ? b.cols : _tag_line_indent(b.base_tag);
					const int base = base_cols / unit;
					const bool fixed = _fixed_indent(b);
					Vector<JsOp> ops;
					bool first_break = false;
					bool laid_out = false;
					if (b.template_html) {
						laid_out = _format_template(b.begin, b.end, base, ops, first_break);
					} else if (fixed) {
						laid_out = format_script(src, b.begin, b.end, false, _embedded_options(), 0, b.cols, false, ops, base_cols);
					} else {
						laid_out = format_script(src, b.begin, b.end, b.json, opt, base, b.cols, false, ops);
					}
					if (!laid_out) {
						w.emit_verbatim(b.begin, b.end);
						break;
					}
					if (fixed) {
						w.fixed_cols = base_cols;
						w.fixed_unit = opt.embedded_indent_size;
					}
					replay_script(w, src, ops, fixed ? 0 : base);
					w.cancel_break();
					w.fixed_cols = -1;
				} break;
				case HL_CSS: {
					Vector<LangToken> tokens;
					for (const LangToken &t : doc.get_tokens()) {
						if (t.region == b.css_region) {
							tokens.push_back(t);
						}
					}
					if (tokens.is_empty()) {
						w.emit_verbatim(b.begin, b.end);
						break;
					}
					CssFormatter css(src, opt, w, tokens, doc.get_regions()[b.css_region].range.begin);
					// The sheet starts a line of its own one level in; started on the tag's line it is laid out from the tag's level.
					const int base_cols = _contains_lf(i) ? b.cols : _tag_line_indent(b.base_tag);
					int base = base_cols / unit;
					w.wrap_level = 0;
					css.inline_start = true;
					css.verbatim_comments = true;
					if (_fixed_indent(b)) {
						w.fixed_cols = base_cols;
						w.fixed_unit = opt.embedded_indent_size;
						base = 0;
					}
					if (!css.run(base)) {
						w.fixed_cols = -1;
						return _fail(css.error_offset, css.error);
					}
					w.cancel_break();
					w.fixed_cols = -1;
				} break;
			}
		}
		return error.is_empty();
	}
};

} // namespace

namespace LangFormatInternal {

bool format_html(const LangDocument &p_doc, const LangFormatOptions &p_options, FormatWriter &p_writer, String &r_error, int &r_error_offset) {
	HtmlLayout layout(p_doc, p_options, p_writer);
	if (!layout.run()) {
		r_error = layout.error;
		r_error_offset = layout.error_offset;
		return false;
	}
	return true;
}

} // namespace LangFormatInternal

} // namespace HtmlUI
