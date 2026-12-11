/**************************************************************************/
/*  html_source_patcher.cpp                                               */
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

#include "html_source_patcher.h"

#include "core/error/error_macros.h"

namespace HtmlUI {

using namespace SourceText;

static Vector<SourceEdit> _fail(String *r_error, const String &p_message) {
	if (r_error) {
		*r_error = p_message;
	}
	return Vector<SourceEdit>();
}

String HtmlSourcePatcher::escape_attribute_value(const String &p_value, char32_t p_quote) {
	String out = p_value.replace("&", "&amp;");
	if (p_quote == '"') {
		out = out.replace("\"", "&quot;");
	} else if (p_quote == '\'') {
		out = out.replace("'", "&#39;");
	}
	return out;
}

String HtmlSourcePatcher::escape_text(const String &p_text) {
	return p_text.replace("&", "&amp;").replace("<", "&lt;").replace(">", "&gt;");
}

namespace {

struct AttrText {
	bool has_value = false;
	int value_begin = 0; // Inside the quotes.
	int value_end = 0;
	char32_t quote = 0; // 0 when unquoted.
};

AttrText _parse_attr(const String &p_source, const SourceSpan &p_span) {
	AttrText a;
	int i = p_span.begin;
	int end = p_span.end;
	while (i < end && !is_space(p_source[i]) && p_source[i] != '=') {
		i++;
	}
	while (i < end && is_space(p_source[i])) {
		i++;
	}
	a.value_begin = a.value_end = p_span.end;
	if (i < end && p_source[i] == '=') {
		a.has_value = true;
		i++;
		while (i < end && is_space(p_source[i])) {
			i++;
		}
		if (i < end && (p_source[i] == '"' || p_source[i] == '\'')) {
			a.quote = p_source[i];
			a.value_begin = i + 1;
			a.value_end = (end - 1 >= i + 1 && p_source[end - 1] == a.quote) ? end - 1 : end;
		} else {
			a.value_begin = i;
			a.value_end = end;
		}
	}
	return a;
}

bool _attr_span_ok(const String &p_source, const SourceSpan &p_span) {
	return p_span.is_valid() && p_span.end >= p_span.begin && p_span.end <= p_source.length();
}

// The quote style of the tag's last quoted attribute, else the majority in the file, else '"'.
char32_t _preferred_quote(const String &p_source, const HtmlSourceTree &p_tree, int p_node) {
	const HtmlSourceNode &n = p_tree.get(p_node);
	for (int i = n.attributes.size() - 1; i >= 0; i--) {
		if (_attr_span_ok(p_source, n.attributes[i].span)) {
			AttrText a = _parse_attr(p_source, n.attributes[i].span);
			if (a.quote) {
				return a.quote;
			}
		}
	}
	int dq = 0, sq = 0;
	for (int k = 0; k < p_tree.nodes.size(); k++) {
		const HtmlSourceNode &o = p_tree.get(k);
		for (int i = 0; i < o.attributes.size(); i++) {
			if (!_attr_span_ok(p_source, o.attributes[i].span)) {
				continue;
			}
			AttrText a = _parse_attr(p_source, o.attributes[i].span);
			if (a.quote == '"') {
				dq++;
			} else if (a.quote == '\'') {
				sq++;
			}
		}
	}
	return sq > dq ? '\'' : '"';
}

// `"value"` in the preferred quote, switching to the other when the value holds the preferred one and not the other.
String _quoted(const String &p_value, char32_t p_preferred) {
	char32_t q = p_preferred;
	char32_t other = q == '"' ? '\'' : '"';
	if (p_value.find_char(q) >= 0 && p_value.find_char(other) < 0) {
		q = other;
	}
	String qs;
	qs += q;
	return qs + HtmlSourcePatcher::escape_attribute_value(p_value, q) + qs;
}

bool _unquoted_safe(const String &p_value) {
	if (p_value.is_empty()) {
		return false;
	}
	for (int i = 0; i < p_value.length(); i++) {
		char32_t c = p_value[i];
		if (is_space(c) || c == '"' || c == '\'' || c == '=' || c == '<' || c == '>' || c == '`' || c == '&') {
			return false;
		}
	}
	return true;
}

int _tag_name_end(const String &p_source, const SourceSpan &p_start_tag) {
	int i = p_start_tag.begin + 1;
	while (i < p_start_tag.end && !is_space(p_source[i]) && p_source[i] != '/' && p_source[i] != '>') {
		i++;
	}
	return i;
}

// Where the end tag of an element begins, or its span end when it has none.
int _end_tag_begin(const String &p_source, const HtmlSourceNode &p_node) {
	if (p_node.span.end <= p_node.start_tag_span.end) {
		return p_node.span.end;
	}
	int lt = p_source.rfind("</", p_node.span.end - 1);
	if (lt < p_node.start_tag_span.end) {
		return p_node.span.end;
	}
	// It must be this element's end tag: `</tag` + optional space + '>' reaching the span end.
	if (p_source.substr(lt + 2, p_node.tag.length()).to_lower() != p_node.tag) {
		return p_node.span.end;
	}
	int i = lt + 2 + p_node.tag.length();
	while (i < p_node.span.end && is_space(p_source[i])) {
		i++;
	}
	if (i < p_node.span.end && p_source[i] == '>' && i + 1 == p_node.span.end) {
		return lt;
	}
	return p_node.span.end;
}

bool _is_blank_text(const String &p_source, const HtmlSourceNode &p_node) {
	if (p_node.type != HtmlSourceNode::TEXT || !p_node.span.is_valid()) {
		return false;
	}
	for (int i = p_node.span.begin; i < p_node.span.end; i++) {
		if (!is_space(p_source[i])) {
			return false;
		}
	}
	return true;
}

// The span a child is positioned by: text nodes without their surrounding whitespace.
SourceSpan _child_span(const String &p_source, const HtmlSourceNode &p_node) {
	SourceSpan s = p_node.span;
	if (p_node.type == HtmlSourceNode::TEXT && s.is_valid()) {
		int b = s.begin, e = s.end;
		trim_range(p_source, b, e);
		s = { b, e };
	}
	return s;
}

// Children that count as siblings: elements and comments with a span, and text with something in it.
Vector<int> _significant_children(const String &p_source, const HtmlSourceTree &p_tree, int p_parent) {
	Vector<int> out;
	const HtmlSourceNode &p = p_tree.get(p_parent);
	for (int i = 0; i < p.children.size(); i++) {
		const HtmlSourceNode &c = p_tree.get(p.children[i]);
		if (c.type == HtmlSourceNode::FREE || !c.span.is_valid() || _is_blank_text(p_source, c)) {
			continue;
		}
		out.push_back(p.children[i]);
	}
	return out;
}

bool _is_inline_content_tag(const String &p_tag) {
	static const char *tags[] = { "a", "abbr", "b", "button", "code", "em", "h1", "h2", "h3", "h4", "h5", "h6", "i", "label", "li", "option", "p", "pre", "small", "span", "strong", "td", "th", "textarea", "title", "u", "dt", "dd", "legend", "summary", nullptr };
	for (int i = 0; tags[i]; i++) {
		if (p_tag == tags[i]) {
			return true;
		}
	}
	return false;
}

} // namespace

int HtmlSourcePatcher::get_start_tag_name_end(const String &p_source, const HtmlSourceNode &p_node) {
	return _tag_name_end(p_source, p_node.start_tag_span);
}

Vector<SourceEdit> HtmlSourcePatcher::set_attribute(const String &p_source, const HtmlSourceTree &p_tree, int p_node, const String &p_name, const String &p_value, String *r_error) {
	if (!p_tree.is_valid_node(p_node) || p_tree.get(p_node).type != HtmlSourceNode::ELEMENT) {
		return _fail(r_error, "Not an element.");
	}
	const HtmlSourceNode &n = p_tree.get(p_node);
	if (!n.start_tag_span.is_valid() || n.start_tag_span.end > p_source.length()) {
		return _fail(r_error, "The element has no start tag in the source.");
	}
	String name = p_name.to_lower();
	char32_t pref = _preferred_quote(p_source, p_tree, p_node);
	Vector<SourceEdit> edits;

	const HtmlSourceNode::Attr *attr = n.find_attribute(name);
	if (attr) {
		if (attr->value == p_value && attr->value_span.is_valid()) {
			return edits;
		}
		ERR_FAIL_COND_V(!_attr_span_ok(p_source, attr->span), edits);
		AttrText a = _parse_attr(p_source, attr->span);
		if (!a.has_value) {
			if (p_value.is_empty()) {
				return edits; // `disabled` and `disabled=""` mean the same.
			}
			edits.push_back(SourceEdit(attr->span.end, attr->span.end, "=" + _quoted(p_value, pref)));
		} else if (a.quote) {
			String q;
			q += a.quote;
			if (p_value.find_char(a.quote) >= 0 && p_value.find_char(a.quote == '"' ? '\'' : '"') < 0) {
				// The value holds the file's quote: switching quotes beats escaping, but only on the quotes themselves.
				edits.push_back(SourceEdit(a.value_begin - 1, a.value_end + (a.value_end < attr->span.end ? 1 : 0), _quoted(p_value, a.quote)));
			} else {
				edits.push_back(SourceEdit(a.value_begin, a.value_end, escape_attribute_value(p_value, a.quote)));
			}
		} else if (_unquoted_safe(p_value)) {
			edits.push_back(SourceEdit(a.value_begin, a.value_end, p_value));
		} else {
			edits.push_back(SourceEdit(a.value_begin, a.value_end, _quoted(p_value, pref)));
		}
		return edits;
	}

	// A new attribute.
	String text = name + "=" + _quoted(p_value, pref);
	if (n.attributes.is_empty()) {
		int at = _tag_name_end(p_source, n.start_tag_span);
		edits.push_back(SourceEdit(at, at, " " + text));
		return edits;
	}
	const HtmlSourceNode::Attr &last = n.attributes[n.attributes.size() - 1];
	ERR_FAIL_COND_V(!_attr_span_ok(p_source, last.span), edits);
	String sep = " ";
	if (n.attributes.size() > 1 && only_space_before_on_line(p_source, last.span.begin)) {
		sep = detect_eol(p_source) + line_indent(p_source, last.span.begin);
	}
	edits.push_back(SourceEdit(last.span.end, last.span.end, sep + text));
	return edits;
}

Vector<SourceEdit> HtmlSourcePatcher::remove_attribute(const String &p_source, const HtmlSourceTree &p_tree, int p_node, const String &p_name, String *r_error) {
	if (!p_tree.is_valid_node(p_node) || p_tree.get(p_node).type != HtmlSourceNode::ELEMENT) {
		return _fail(r_error, "Not an element.");
	}
	const HtmlSourceNode::Attr *attr = p_tree.get(p_node).find_attribute(p_name.to_lower());
	Vector<SourceEdit> edits;
	if (!attr) {
		return edits;
	}
	ERR_FAIL_COND_V(!_attr_span_ok(p_source, attr->span), edits);
	int b = attr->span.begin;
	while (b > 0 && is_space(p_source[b - 1])) {
		b--;
	}
	edits.push_back(SourceEdit(b, attr->span.end, String()));
	return edits;
}

Vector<SourceEdit> HtmlSourcePatcher::set_element_text(const String &p_source, const HtmlSourceTree &p_tree, int p_node, const String &p_text, String *r_error) {
	if (!p_tree.is_valid_node(p_node) || p_tree.get(p_node).type != HtmlSourceNode::ELEMENT) {
		return _fail(r_error, "Not an element.");
	}
	const HtmlSourceNode &n = p_tree.get(p_node);
	if (!n.span.is_valid() || !n.start_tag_span.is_valid()) {
		return _fail(r_error, "The element has no source span.");
	}
	if (HtmlSourceTree::is_void_tag(n.tag)) {
		return _fail(r_error, "A void element has no content.");
	}
	int cs = n.start_tag_span.end;
	int ce = _end_tag_begin(p_source, n);
	bool raw = n.tag == "script" || n.tag == "style";
	String text = raw ? p_text : escape_text(p_text);
	text = text.replace("\r\n", "\n");
	if (detect_eol(p_source) == "\r\n") {
		text = text.replace("\n", "\r\n");
	}

	// A lone text child keeps the whitespace around it.
	bool only_text = true;
	for (int i = 0; i < n.children.size(); i++) {
		if (p_tree.get(n.children[i]).type != HtmlSourceNode::TEXT) {
			only_text = false;
		}
	}
	int rb = cs, re = ce;
	if (only_text) {
		trim_range(p_source, rb, re);
		if (rb == re) {
			// Empty or whitespace only: write inside it, on its own line when it holds a line break.
			int brk = p_source.substr(cs, ce - cs).find_char('\n');
			if (brk >= 0) {
				Vector<SourceEdit> edits;
				String indent = line_indent(p_source, n.span.begin) + detect_indent_unit(p_source);
				edits.push_back(SourceEdit(cs + brk + 1, cs + brk + 1, indent + text + detect_eol(p_source)));
				return edits;
			}
			rb = cs;
			re = ce;
		}
	}
	if (p_source.substr(rb, re - rb) == text) {
		return Vector<SourceEdit>();
	}
	Vector<SourceEdit> edits;
	edits.push_back(SourceEdit(rb, re, text));
	return edits;
}

Vector<SourceEdit> HtmlSourcePatcher::insert_element(const String &p_source, const HtmlSourceTree &p_tree, int p_parent, int p_before, const String &p_html, String *r_error) {
	if (!p_tree.is_valid_node(p_parent)) {
		return _fail(r_error, "Invalid parent.");
	}
	const HtmlSourceNode &parent = p_tree.get(p_parent);
	if (parent.type == HtmlSourceNode::TEXT || parent.type == HtmlSourceNode::COMMENT) {
		return _fail(r_error, "A text node cannot have children.");
	}
	if (parent.type == HtmlSourceNode::ELEMENT && parent.span.is_valid() && HtmlSourceTree::is_void_tag(parent.tag)) {
		return _fail(r_error, "A void element cannot have children.");
	}
	int len = p_source.length();
	String eol = detect_eol(p_source);
	String unit = detect_indent_unit(p_source);
	String html = p_html.replace("\r\n", "\n");

	bool has_span = parent.type == HtmlSourceNode::ELEMENT && parent.span.is_valid() && parent.start_tag_span.is_valid();
	int cs = 0, ce = len;
	String parent_indent;
	if (has_span) {
		cs = parent.start_tag_span.end;
		ce = _end_tag_begin(p_source, parent);
		parent_indent = line_indent(p_source, parent.span.begin);
	}

	Vector<int> sig = _significant_children(p_source, p_tree, p_parent);
	// The reference sibling: the first significant child at or after p_before.
	int ref = -1;
	if (p_before >= 0) {
		int idx = parent.children.find(p_before);
		if (idx < 0) {
			return _fail(r_error, "The reference node is not a child of the parent.");
		}
		for (int i = idx; i < parent.children.size() && ref < 0; i++) {
			if (sig.find(parent.children[i]) >= 0) {
				ref = parent.children[i];
			}
		}
	}

	auto block = [&](const String &p_indent) {
		String t = reindent_following_lines(html, String(), p_indent);
		return p_indent + t.replace("\n", eol);
	};

	Vector<SourceEdit> edits;
	if (ref >= 0) {
		SourceSpan rs = _child_span(p_source, p_tree.get(ref));
		if (only_space_before_on_line(p_source, rs.begin)) {
			String indent = line_indent(p_source, rs.begin);
			int pos = line_start(p_source, rs.begin);
			edits.push_back(SourceEdit(pos, pos, block(indent) + eol));
		} else {
			edits.push_back(SourceEdit(rs.begin, rs.begin, html.replace("\n", eol)));
		}
		return edits;
	}
	if (!sig.is_empty()) {
		SourceSpan ls = _child_span(p_source, p_tree.get(sig[sig.size() - 1]));
		if (only_space_before_on_line(p_source, ls.begin) && only_space_after_on_line(p_source, ls.end)) {
			String indent = line_indent(p_source, ls.begin);
			int pos = next_line_start(p_source, ls.end);
			if (pos == len && (len == 0 || p_source[len - 1] != '\n')) {
				edits.push_back(SourceEdit(len, len, eol + block(indent)));
			} else {
				edits.push_back(SourceEdit(pos, pos, block(indent) + eol));
			}
		} else {
			edits.push_back(SourceEdit(ls.end, ls.end, html.replace("\n", eol)));
		}
		return edits;
	}

	// No siblings.
	if (!has_span) {
		// The document (or an implied element): at the end of the file, on its own line.
		if (len == 0) {
			edits.push_back(SourceEdit(0, 0, block(String()) + eol));
		} else if (p_source[len - 1] == '\n') {
			edits.push_back(SourceEdit(len, len, block(String()) + eol));
		} else {
			edits.push_back(SourceEdit(len, len, eol + block(String())));
		}
		return edits;
	}
	// Whitespace only (or empty) content.
	int brk = -1;
	for (int i = cs; i < ce; i++) {
		if (p_source[i] == '\n') {
			brk = i;
			break;
		}
	}
	if (brk >= 0) {
		int pos = brk + 1;
		edits.push_back(SourceEdit(pos, pos, block(parent_indent + unit) + eol));
	} else if (_is_inline_content_tag(parent.tag) || ce > cs) {
		edits.push_back(SourceEdit(cs, cs, html.replace("\n", eol)));
	} else {
		edits.push_back(SourceEdit(cs, ce, eol + block(parent_indent + unit) + eol + parent_indent));
	}
	return edits;
}

Vector<SourceEdit> HtmlSourcePatcher::remove_element(const String &p_source, const HtmlSourceTree &p_tree, int p_node, String *r_error) {
	if (!p_tree.is_valid_node(p_node) || p_tree.get(p_node).type == HtmlSourceNode::DOCUMENT) {
		return _fail(r_error, "Invalid node.");
	}
	const HtmlSourceNode &n = p_tree.get(p_node);
	if (!n.span.is_valid() || n.span.end > p_source.length()) {
		return _fail(r_error, "The node has no source span.");
	}
	SourceSpan s = _child_span(p_source, n);
	int b = s.begin, e = s.end;
	Vector<SourceEdit> edits;
	if (only_space_before_on_line(p_source, b) && only_space_after_on_line(p_source, e)) {
		b = line_start(p_source, b);
		e = next_line_start(p_source, e);
	}
	edits.push_back(SourceEdit(b, e, String()));
	return edits;
}

Vector<SourceEdit> HtmlSourcePatcher::move_element(const String &p_source, const HtmlSourceTree &p_tree, int p_node, int p_new_parent, int p_before, String *r_error) {
	if (!p_tree.is_valid_node(p_node) || p_tree.get(p_node).type == HtmlSourceNode::DOCUMENT || !p_tree.is_valid_node(p_new_parent)) {
		return _fail(r_error, "Invalid node.");
	}
	const HtmlSourceNode &n = p_tree.get(p_node);
	if (!n.span.is_valid() || n.span.end > p_source.length()) {
		return _fail(r_error, "The node has no source span.");
	}
	for (int a = p_new_parent; a >= 0; a = p_tree.get(a).parent) {
		if (a == p_node) {
			return _fail(r_error, "An element cannot move into itself.");
		}
	}
	if (p_before == p_node) {
		return Vector<SourceEdit>();
	}
	// A move to where it already is changes nothing.
	if (p_tree.get(p_node).parent == p_new_parent) {
		Vector<int> sig = _significant_children(p_source, p_tree, p_new_parent);
		int at = sig.find(p_node);
		int ref = -1;
		if (p_before >= 0) {
			const HtmlSourceNode &par = p_tree.get(p_new_parent);
			int idx = par.children.find(p_before);
			for (int i = MAX(idx, 0); idx >= 0 && i < par.children.size() && ref < 0; i++) {
				if (sig.find(par.children[i]) >= 0) {
					ref = par.children[i];
				}
			}
		}
		if (at >= 0 && ((ref < 0 && at == sig.size() - 1 && p_before < 0) || (ref >= 0 && at + 1 < sig.size() && sig[at + 1] == ref))) {
			return Vector<SourceEdit>();
		}
	}

	String r;
	Vector<SourceEdit> edits = remove_element(p_source, p_tree, p_node, &r);
	if (edits.is_empty()) {
		return _fail(r_error, r);
	}
	SourceSpan s = _child_span(p_source, n);
	String old_indent = only_space_before_on_line(p_source, s.begin) ? line_indent(p_source, s.begin) : String();
	String html = reindent_following_lines(p_source.substr(s.begin, s.end - s.begin).replace("\r\n", "\n"), old_indent, String());
	Vector<SourceEdit> ins = insert_element(p_source, p_tree, p_new_parent, p_before, html, &r);
	if (ins.is_empty()) {
		return _fail(r_error, r);
	}
	for (int i = 0; i < ins.size(); i++) {
		if (ins[i].begin > edits[0].begin && ins[i].begin < edits[0].end) {
			return _fail(r_error, "The destination lies inside the moved element.");
		}
	}
	append_edits(edits, ins);
	return edits;
}

} // namespace HtmlUI
