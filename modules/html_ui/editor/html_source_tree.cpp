/**************************************************************************/
/*  html_source_tree.cpp                                                  */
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

#include "html_source_tree.h"

#include "source_edit.h"

namespace HtmlUI {

HtmlSourceTree::HtmlSourceTree() {
	HtmlSourceNode doc;
	doc.type = HtmlSourceNode::DOCUMENT;
	nodes.push_back(doc);
}

int HtmlSourceTree::add_node(HtmlSourceNode::Type p_type, int p_parent) {
	HtmlSourceNode n;
	n.type = p_type;
	n.parent = p_parent;
	nodes.push_back(n);
	int id = nodes.size() - 1;
	if (p_parent >= 0) {
		nodes.write[p_parent].children.push_back(id);
	}
	return id;
}

bool HtmlSourceTree::is_void_tag(const String &p_tag) {
	static const char *tags[] = { "area", "base", "br", "col", "embed", "hr", "img", "input", "link", "meta", "param", "source", "track", "wbr", nullptr };
	for (int i = 0; tags[i]; i++) {
		if (p_tag == tags[i]) {
			return true;
		}
	}
	return false;
}

static bool _is_raw_text_tag(const String &p_tag) {
	return p_tag == "script" || p_tag == "style" || p_tag == "textarea" || p_tag == "title";
}

static bool _tag_in(const String &p_tag, const char *const *p_list) {
	for (int i = 0; p_list[i]; i++) {
		if (p_tag == p_list[i]) {
			return true;
		}
	}
	return false;
}

// Start tags that implicitly close an open element (HTML "optional end tags", the common cases).
static bool _start_closes(const String &p_open, const String &p_new) {
	static const char *p_closers[] = { "address", "article", "aside", "blockquote", "details", "div", "dl", "fieldset", "figure", "footer", "form", "h1", "h2", "h3", "h4", "h5", "h6", "header", "hr", "main", "menu", "nav", "ol", "p", "pre", "section", "table", "ul", nullptr };
	if (p_open == "p") {
		return _tag_in(p_new, p_closers);
	}
	if (p_open == "head") {
		return p_new == "body"; // Rider's HTML parser closes a <head> that has no end tag at the <body>.
	}
	if (p_open == "li") {
		return p_new == "li";
	}
	if (p_open == "dt" || p_open == "dd") {
		return p_new == "dt" || p_new == "dd";
	}
	if (p_open == "tr") {
		return p_new == "tr";
	}
	if (p_open == "td" || p_open == "th") {
		return p_new == "td" || p_new == "th" || p_new == "tr";
	}
	if (p_open == "option") {
		return p_new == "option" || p_new == "optgroup";
	}
	return false;
}

static bool _is_alpha(char32_t p_c) {
	return (p_c >= 'a' && p_c <= 'z') || (p_c >= 'A' && p_c <= 'Z');
}

namespace {
struct Scanner {
	const String &src;
	int len = 0;
	HtmlSourceTree &tree;
	Vector<int> stack;

	Scanner(const String &p_src, HtmlSourceTree &p_tree) :
			src(p_src), len(p_src.length()), tree(p_tree) {}

	int current_parent() const { return stack.is_empty() ? 0 : stack[stack.size() - 1]; }

	// Sets the end of an element closed without an end tag: after its last non-blank content.
	void close_implicitly(int p_node) {
		HtmlSourceNode &n = tree.nodes.write[p_node];
		n.implicit_end = true;
		int end = n.start_tag_span.end;
		for (int i = n.children.size() - 1; i >= 0; i--) {
			const HtmlSourceNode &c = tree.nodes[n.children[i]];
			if (!c.span.is_valid()) {
				continue;
			}
			int b = c.span.begin, e = c.span.end;
			if (c.type == HtmlSourceNode::TEXT) {
				SourceText::trim_range(src, b, e);
				if (b == e) {
					continue;
				}
			}
			end = MAX(end, e);
			break;
		}
		n.span.end = end;
	}

	void pop_to(int p_stack_index, int p_end_of_closed, int p_end_tag_begin) {
		// Closes stack[p_stack_index] with an explicit end at p_end_of_closed, the elements above it implicitly.
		while (stack.size() - 1 > p_stack_index) {
			close_implicitly(stack[stack.size() - 1]);
			stack.resize(stack.size() - 1);
		}
		tree.nodes.write[stack[p_stack_index]].span.end = p_end_of_closed;
		tree.nodes.write[stack[p_stack_index]].end_tag_span = { p_end_tag_begin, p_end_of_closed };
		stack.resize(p_stack_index);
	}

	int find_tag_end(int p_from) const {
		// Index of the '>' that ends a tag, skipping quoted attribute values; len when unterminated.
		int i = p_from;
		char32_t quote = 0;
		while (i < len) {
			char32_t c = src[i];
			if (quote) {
				if (c == quote) {
					quote = 0;
				}
			} else if (c == '"' || c == '\'') {
				// Only a quote that starts an attribute value counts.
				int j = i - 1;
				while (j >= p_from && SourceText::is_space(src[j])) {
					j--;
				}
				if (j >= p_from && src[j] == '=') {
					quote = c;
				}
			} else if (c == '>') {
				return i;
			}
			i++;
		}
		return len;
	}

	void parse_start_tag(int p_pos) {
		int i = p_pos + 1;
		int name_begin = i;
		while (i < len && !SourceText::is_space(src[i]) && src[i] != '/' && src[i] != '>') {
			i++;
		}
		String tag = src.substr(name_begin, i - name_begin).to_lower();
		const int name_end = i;
		int gt = find_tag_end(i);
		int tag_end = MIN(gt + 1, len);

		while (!stack.is_empty() && _start_closes(tree.nodes[stack[stack.size() - 1]].tag, tag)) {
			close_implicitly(stack[stack.size() - 1]);
			stack.resize(stack.size() - 1);
		}

		int node = tree.add_node(HtmlSourceNode::ELEMENT, current_parent());
		{
			HtmlSourceNode &n = tree.nodes.write[node];
			n.tag = tag;
			n.start_tag_span = { p_pos, tag_end };
			n.span = { p_pos, tag_end };
			n.name_span = { name_begin, name_end };
			n.start_tag_unterminated = gt >= len;
			n.self_closing = gt < len && gt > p_pos + 1 && src[gt - 1] == '/';
		}

		// Attributes.
		while (i < gt) {
			while (i < gt && (SourceText::is_space(src[i]) || src[i] == '/')) {
				i++;
			}
			if (i >= gt) {
				break;
			}
			HtmlSourceNode::Attr attr;
			int ab = i;
			while (i < gt && !SourceText::is_space(src[i]) && src[i] != '=' && src[i] != '/') {
				i++;
			}
			if (i == ab) {
				i++; // A stray '='.
				continue;
			}
			attr.name_span = { ab, i };
			attr.name = src.substr(ab, i - ab).to_lower();
			int j = i;
			while (j < gt && SourceText::is_space(src[j])) {
				j++;
			}
			int ae = i;
			if (j < gt && src[j] == '=') {
				attr.has_value = true;
				j++;
				while (j < gt && SourceText::is_space(src[j])) {
					j++;
				}
				int vb = 0, ve = 0;
				if (j < gt && (src[j] == '"' || src[j] == '\'')) {
					char32_t q = src[j];
					attr.quote = q;
					vb = j + 1;
					ve = vb;
					while (ve < gt && src[ve] != q) {
						ve++;
					}
					ae = MIN(ve + 1, len);
					if (ve >= gt && !(ve < len && src[ve] == q)) {
						ae = ve;
						attr.unterminated = true;
					}
				} else {
					vb = j;
					ve = j;
					while (ve < gt && !SourceText::is_space(src[ve])) {
						ve++;
					}
					ae = ve;
				}
				attr.value = src.substr(vb, ve - vb).xml_unescape();
				attr.value_span = { vb, ve };
				i = ae;
			}
			attr.span = { ab, ae };
			tree.nodes.write[node].attributes.push_back(attr);
		}

		if (HtmlSourceTree::is_void_tag(tag)) {
			pos = tag_end;
			return;
		}
		if (_is_raw_text_tag(tag)) {
			// Raw text up to the matching end tag.
			int close = -1;
			int k = tag_end;
			while (k < len) {
				int lt = src.find("</", k);
				if (lt < 0) {
					break;
				}
				if (src.substr(lt + 2, tag.length()).to_lower() == tag) {
					close = lt;
					break;
				}
				k = lt + 2;
			}
			int content_end = close < 0 ? len : close;
			if (content_end > tag_end) {
				int t = tree.add_node(HtmlSourceNode::TEXT, node);
				tree.nodes.write[t].span = { tag_end, content_end };
			}
			if (close >= 0) {
				int gt2 = find_tag_end(close + 2);
				tree.nodes.write[node].end_tag_span = { close, MIN(gt2 + 1, len) };
				tree.nodes.write[node].span.end = MIN(gt2 + 1, len);
				pos = MIN(gt2 + 1, len);
			} else {
				tree.nodes.write[node].span.end = len;
				tree.nodes.write[node].implicit_end = true;
				pos = len;
			}
			return;
		}
		stack.push_back(node);
		pos = tag_end;
	}

	int pos = 0;

	void run() {
		while (pos < len) {
			if (src[pos] == '<' && pos + 1 < len) {
				char32_t n = src[pos + 1];
				if (n == '!' && src.substr(pos, 4) == "<!--") {
					int e = src.find("-->", pos + 4);
					int end = e < 0 ? len : e + 3;
					int c = tree.add_node(HtmlSourceNode::COMMENT, current_parent());
					tree.nodes.write[c].span = { pos, end };
					tree.nodes.write[c].unterminated = e < 0;
					pos = end;
					continue;
				}
				if (n == '!' || n == '?') {
					int gt = find_tag_end(pos);
					const int directive_end = MIN(gt + 1, len);
					tree.directives.push_back({ pos, directive_end });
					pos = directive_end;
					continue;
				}
				if (n == '/') {
					int i = pos + 2;
					int nb = i;
					while (i < len && !SourceText::is_space(src[i]) && src[i] != '>') {
						i++;
					}
					String tag = src.substr(nb, i - nb).to_lower();
					int gt = find_tag_end(i);
					int end = MIN(gt + 1, len);
					bool matched = false;
					for (int s = stack.size() - 1; s >= 0; s--) {
						if (tree.nodes[stack[s]].tag == tag) {
							pop_to(s, end, pos);
							matched = true;
							break;
						}
					}
					if (!matched) {
						HtmlStrayEndTag stray;
						stray.span = { pos, end };
						stray.tag = tag;
						tree.stray_end_tags.push_back(stray);
					}
					pos = end;
					continue;
				}
				if (_is_alpha(n)) {
					parse_start_tag(pos);
					continue;
				}
			}
			// Text up to the next tag-like '<'.
			int i = pos + 1;
			while (i < len) {
				if (src[i] == '<' && i + 1 < len && (_is_alpha(src[i + 1]) || src[i + 1] == '/' || src[i + 1] == '!' || src[i + 1] == '?')) {
					break;
				}
				i++;
			}
			int t = tree.add_node(HtmlSourceNode::TEXT, current_parent());
			tree.nodes.write[t].span = { pos, i };
			pos = i;
		}
		while (!stack.is_empty()) {
			close_implicitly(stack[stack.size() - 1]);
			stack.resize(stack.size() - 1);
		}
	}
};
} // namespace

HtmlSourceTree HtmlSourceTree::scan(const String &p_source) {
	HtmlSourceTree tree;
	Scanner scanner(p_source, tree);
	scanner.run();
	return tree;
}

HtmlSourceTree HtmlSourceTree::from_dom(const Dom &p_dom) {
	HtmlSourceTree tree;
	tree.nodes.clear();
	tree.nodes.resize(p_dom.size());
	for (uint32_t i = 0; i < p_dom.size(); i++) {
		const Node &src = p_dom.get(i);
		HtmlSourceNode &dst = tree.nodes.write[i];
		switch (src.type) {
			case NODE_DOCUMENT:
				dst.type = HtmlSourceNode::DOCUMENT;
				break;
			case NODE_ELEMENT:
				dst.type = HtmlSourceNode::ELEMENT;
				break;
			case NODE_TEXT:
				dst.type = HtmlSourceNode::TEXT;
				break;
			case NODE_COMMENT:
				dst.type = HtmlSourceNode::COMMENT;
				break;
			default:
				dst.type = HtmlSourceNode::FREE;
				continue;
		}
		dst.tag = String(src.tag);
		dst.span = p_dom.get_span(i);
		dst.start_tag_span = p_dom.get_start_tag_span(i);
		dst.parent = src.parent == INVALID_NODE ? -1 : (int)src.parent;
		for (uint32_t a = 0; a < src.attributes.size(); a++) {
			HtmlSourceNode::Attr attr;
			attr.name = String(src.attributes[a].name);
			attr.value = src.attributes[a].value;
			attr.span = p_dom.get_attribute_span(i, a);
			attr.value_span = p_dom.get_attribute_value_span(i, a);
			dst.attributes.push_back(attr);
		}
		for (NodeId c = src.first_child; c != INVALID_NODE; c = p_dom.get(c).next_sibling) {
			dst.children.push_back((int)c);
		}
	}
	return tree;
}

void HtmlSourceTree::get_elements(Vector<int> &r_elements) const {
	Vector<int> stack;
	stack.push_back(0);
	while (!stack.is_empty()) {
		int n = stack[stack.size() - 1];
		stack.resize(stack.size() - 1);
		if (nodes[n].type == HtmlSourceNode::ELEMENT) {
			r_elements.push_back(n);
		}
		for (int i = nodes[n].children.size() - 1; i >= 0; i--) {
			stack.push_back(nodes[n].children[i]);
		}
	}
}

int HtmlSourceTree::find_element_by_tag(const String &p_tag) const {
	Vector<int> elements;
	get_elements(elements);
	for (int i = 0; i < elements.size(); i++) {
		if (nodes[elements[i]].tag == p_tag) {
			return elements[i];
		}
	}
	return -1;
}

int HtmlSourceTree::get_body_container() const {
	int body = find_element_by_tag("body");
	if (body >= 0) {
		return body;
	}
	int html = find_element_by_tag("html");
	return html >= 0 ? html : 0;
}

} // namespace HtmlUI
