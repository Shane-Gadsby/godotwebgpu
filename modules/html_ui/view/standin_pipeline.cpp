// STAND-IN until parse, style, flow and flexgrid land. THE WHOLE FILE IS DELETED AT MERGE.
//
// It exists so the view package links and its tests run: a trivial Dom, a tag-only HTML parser, a handful of CSS properties
// read from the `style` attribute, a layout that stacks blocks vertically, and the tiny part of selector matching the script
// API needs. Nothing outside this file may depend on how any of it behaves; the real packages replace every symbol here.

#include "../layout/layout_tree.h"
#include "../style/style_engine.h"
#include "html_parser_decl.h"

namespace HtmlUI {

// =====================================================================================================================
// Dom (parse package: dom/*.cpp)

Dom::Dom() {
	clear();
}

void Dom::clear() {
	nodes.clear();
	free_list.clear();
	id_index.clear();
	id_index_dirty = true;
	Node doc;
	doc.type = NODE_DOCUMENT;
	doc.generation = 1;
	nodes.push_back(doc);
	version++;
}

void Dom::_mark_dirty_up(NodeId p_node, uint8_t p_flags) {
	if (!is_alive(p_node)) {
		return;
	}
	nodes[p_node].dirty |= p_flags;
	for (NodeId n = nodes[p_node].parent; n != INVALID_NODE; n = nodes[n].parent) {
		if (p_flags & DIRTY_STYLE) {
			nodes[n].dirty |= DIRTY_CHILD_STYLE;
		}
		nodes[n].dirty |= (p_flags & ~DIRTY_STYLE);
	}
	version++;
}

void Dom::mark_all_dirty(uint8_t p_flags) {
	for (uint32_t i = 0; i < nodes.size(); i++) {
		if (nodes[i].type != NODE_FREE) {
			nodes[i].dirty |= p_flags;
		}
	}
	version++;
}

NodeId Dom::get_document_element() const {
	for (NodeId c = nodes[0].first_child; c != INVALID_NODE; c = nodes[c].next_sibling) {
		if (nodes[c].type == NODE_ELEMENT) {
			return c;
		}
	}
	return INVALID_NODE;
}

NodeId Dom::get_head() const {
	const NodeId html = get_document_element();
	for (NodeId c = html == INVALID_NODE ? INVALID_NODE : nodes[html].first_child; c != INVALID_NODE; c = nodes[c].next_sibling) {
		if (nodes[c].tag == StringName("head")) {
			return c;
		}
	}
	return INVALID_NODE;
}

NodeId Dom::get_body() const {
	const NodeId html = get_document_element();
	for (NodeId c = html == INVALID_NODE ? INVALID_NODE : nodes[html].first_child; c != INVALID_NODE; c = nodes[c].next_sibling) {
		if (nodes[c].tag == StringName("body")) {
			return c;
		}
	}
	return INVALID_NODE;
}

static NodeId alloc_node(LocalVector<Node> &p_nodes, LocalVector<NodeId> &p_free, NodeType p_type) {
	NodeId id;
	uint32_t gen = 1;
	if (!p_free.is_empty()) {
		id = p_free[p_free.size() - 1];
		p_free.resize(p_free.size() - 1);
		gen = p_nodes[id].generation;
		p_nodes[id] = Node();
	} else {
		id = p_nodes.size();
		p_nodes.push_back(Node());
	}
	p_nodes[id].type = p_type;
	p_nodes[id].generation = gen;
	return id;
}

NodeId Dom::create_element(const StringName &p_tag) {
	const NodeId id = alloc_node(nodes, free_list, NODE_ELEMENT);
	nodes[id].tag = p_tag;
	version++;
	return id;
}

NodeId Dom::create_text(const String &p_text) {
	const NodeId id = alloc_node(nodes, free_list, NODE_TEXT);
	nodes[id].text = p_text;
	version++;
	return id;
}

NodeId Dom::create_comment(const String &p_text) {
	const NodeId id = alloc_node(nodes, free_list, NODE_COMMENT);
	nodes[id].text = p_text;
	version++;
	return id;
}

void Dom::append_child(NodeId p_parent, NodeId p_child) {
	insert_before(p_parent, p_child, INVALID_NODE);
}

void Dom::insert_before(NodeId p_parent, NodeId p_child, NodeId p_reference) {
	if (nodes[p_child].parent != INVALID_NODE) {
		remove_child(p_child);
	}
	Node &c = nodes[p_child];
	c.parent = p_parent;
	if (p_reference == INVALID_NODE) {
		c.prev_sibling = nodes[p_parent].last_child;
		c.next_sibling = INVALID_NODE;
		if (c.prev_sibling != INVALID_NODE) {
			nodes[c.prev_sibling].next_sibling = p_child;
		} else {
			nodes[p_parent].first_child = p_child;
		}
		nodes[p_parent].last_child = p_child;
	} else {
		c.next_sibling = p_reference;
		c.prev_sibling = nodes[p_reference].prev_sibling;
		if (c.prev_sibling != INVALID_NODE) {
			nodes[c.prev_sibling].next_sibling = p_child;
		} else {
			nodes[p_parent].first_child = p_child;
		}
		nodes[p_reference].prev_sibling = p_child;
	}
	id_index_dirty = true;
	_mark_dirty_up(p_child, DIRTY_STYLE | DIRTY_LAYOUT | DIRTY_PAINT);
}

void Dom::remove_child(NodeId p_child) {
	Node &c = nodes[p_child];
	const NodeId parent = c.parent;
	if (parent == INVALID_NODE) {
		return;
	}
	if (c.prev_sibling != INVALID_NODE) {
		nodes[c.prev_sibling].next_sibling = c.next_sibling;
	} else {
		nodes[parent].first_child = c.next_sibling;
	}
	if (c.next_sibling != INVALID_NODE) {
		nodes[c.next_sibling].prev_sibling = c.prev_sibling;
	} else {
		nodes[parent].last_child = c.prev_sibling;
	}
	c.parent = c.prev_sibling = c.next_sibling = INVALID_NODE;
	id_index_dirty = true;
	_mark_dirty_up(parent, DIRTY_LAYOUT | DIRTY_PAINT);
}

void Dom::destroy_subtree(NodeId p_node) {
	if (!is_alive(p_node)) {
		return;
	}
	remove_child(p_node);
	LocalVector<NodeId> stack;
	stack.push_back(p_node);
	while (!stack.is_empty()) {
		const NodeId n = stack[stack.size() - 1];
		stack.resize(stack.size() - 1);
		for (NodeId c = nodes[n].first_child; c != INVALID_NODE; c = nodes[c].next_sibling) {
			stack.push_back(c);
		}
		const uint32_t gen = nodes[n].generation + 1;
		nodes[n] = Node();
		nodes[n].generation = gen;
		free_list.push_back(n);
	}
	version++;
}

const String *Dom::get_attribute(NodeId p_node, const StringName &p_name) const {
	for (const Attribute &a : nodes[p_node].attributes) {
		if (a.name == p_name) {
			return &a.value;
		}
	}
	return nullptr;
}

bool Dom::has_attribute(NodeId p_node, const StringName &p_name) const {
	return get_attribute(p_node, p_name) != nullptr;
}

static void refresh_cached_attributes(Node &p_node) {
	p_node.id = StringName();
	p_node.classes.clear();
	for (const Attribute &a : p_node.attributes) {
		if (a.name == StringName("id")) {
			p_node.id = StringName(a.value);
		} else if (a.name == StringName("class")) {
			for (const String &c : a.value.split_spaces()) {
				p_node.classes.push_back(StringName(c));
			}
		}
	}
}

void Dom::set_attribute(NodeId p_node, const StringName &p_name, const String &p_value) {
	Node &n = nodes[p_node];
	bool found = false;
	for (Attribute &a : n.attributes) {
		if (a.name == p_name) {
			a.value = p_value;
			found = true;
			break;
		}
	}
	if (!found) {
		Attribute a;
		a.name = p_name;
		a.value = p_value;
		n.attributes.push_back(a);
	}
	refresh_cached_attributes(n);
	id_index_dirty = true;
	_mark_dirty_up(p_node, DIRTY_STYLE | DIRTY_LAYOUT | DIRTY_PAINT);
}

void Dom::remove_attribute(NodeId p_node, const StringName &p_name) {
	Node &n = nodes[p_node];
	for (uint32_t i = 0; i < n.attributes.size(); i++) {
		if (n.attributes[i].name == p_name) {
			n.attributes.remove_at(i);
			break;
		}
	}
	refresh_cached_attributes(n);
	id_index_dirty = true;
	_mark_dirty_up(p_node, DIRTY_STYLE | DIRTY_LAYOUT | DIRTY_PAINT);
}

bool Dom::has_class(NodeId p_node, const StringName &p_class) const {
	for (const StringName &c : nodes[p_node].classes) {
		if (c == p_class) {
			return true;
		}
	}
	return false;
}

void Dom::set_text(NodeId p_node, const String &p_text) {
	nodes[p_node].text = p_text;
	_mark_dirty_up(p_node, DIRTY_LAYOUT | DIRTY_PAINT);
}

String Dom::get_text_content(NodeId p_node) const {
	if (nodes[p_node].type == NODE_TEXT) {
		return nodes[p_node].text;
	}
	String s;
	for (NodeId n = next_in_tree_order(p_node, p_node); n != INVALID_NODE; n = next_in_tree_order(n, p_node)) {
		if (nodes[n].type == NODE_TEXT) {
			s += nodes[n].text;
		}
	}
	return s;
}

void Dom::set_text_content(NodeId p_node, const String &p_text) {
	NodeId c = nodes[p_node].first_child;
	while (c != INVALID_NODE) {
		const NodeId next = nodes[c].next_sibling;
		destroy_subtree(c);
		c = next;
	}
	if (!p_text.is_empty()) {
		append_child(p_node, create_text(p_text));
	}
	_mark_dirty_up(p_node, DIRTY_LAYOUT | DIRTY_PAINT);
}

void Dom::set_state(NodeId p_node, uint16_t p_state_bits, bool p_on) {
	const uint16_t before = nodes[p_node].state;
	const uint16_t after = p_on ? (before | p_state_bits) : (before & ~p_state_bits);
	if (after != before) {
		nodes[p_node].state = after;
		_mark_dirty_up(p_node, DIRTY_STYLE | DIRTY_PAINT);
	}
}

NodeId Dom::get_element_by_id(const StringName &p_id) {
	for (NodeId n = next_in_tree_order(0, 0); n != INVALID_NODE; n = next_in_tree_order(n, 0)) {
		if (nodes[n].type == NODE_ELEMENT && nodes[n].id == p_id) {
			return n;
		}
	}
	return INVALID_NODE;
}

NodeId Dom::next_in_tree_order(NodeId p_node, NodeId p_root) const {
	if (nodes[p_node].first_child != INVALID_NODE) {
		return nodes[p_node].first_child;
	}
	return next_skipping_children(p_node, p_root);
}

NodeId Dom::next_skipping_children(NodeId p_node, NodeId p_root) const {
	for (NodeId n = p_node; n != INVALID_NODE && n != p_root; n = nodes[n].parent) {
		if (nodes[n].next_sibling != INVALID_NODE) {
			return nodes[n].next_sibling;
		}
	}
	return INVALID_NODE;
}

bool Dom::is_inclusive_ancestor(NodeId p_ancestor, NodeId p_node) const {
	for (NodeId n = p_node; n != INVALID_NODE; n = nodes[n].parent) {
		if (n == p_ancestor) {
			return true;
		}
	}
	return false;
}

static bool is_void_tag(const StringName &p_tag) {
	return p_tag == StringName("br") || p_tag == StringName("hr") || p_tag == StringName("img") || p_tag == StringName("input") || p_tag == StringName("meta") || p_tag == StringName("link") || p_tag == StringName("source");
}

static String escape_html(const String &p_text, bool p_attribute) {
	String s = p_text.replace("&", "&amp;").replace("<", "&lt;").replace(">", "&gt;");
	if (p_attribute) {
		s = s.replace("\"", "&quot;");
	}
	return s;
}

String Dom::serialize(NodeId p_node) const {
	const Node &n = nodes[p_node];
	switch (n.type) {
		case NODE_TEXT:
			return escape_html(n.text, false);
		case NODE_COMMENT:
			return "<!--" + n.text + "-->";
		case NODE_ELEMENT: {
			String s = "<" + String(n.tag);
			for (const Attribute &a : n.attributes) {
				s += " " + String(a.name) + "=\"" + escape_html(a.value, true) + "\"";
			}
			s += ">";
			if (!is_void_tag(n.tag)) {
				s += serialize_children(p_node) + "</" + String(n.tag) + ">";
			}
			return s;
		}
		default:
			return serialize_children(p_node);
	}
}

String Dom::serialize_children(NodeId p_node) const {
	String s;
	for (NodeId c = nodes[p_node].first_child; c != INVALID_NODE; c = nodes[c].next_sibling) {
		s += serialize(c);
	}
	return s;
}

// =====================================================================================================================
// HTML parser (parse package: dom/html_parser.cpp). Tags, attributes, text and comments; no tree construction rules.

static String decode_entities(const String &p_text) {
	return p_text.replace("&lt;", "<").replace("&gt;", ">").replace("&quot;", "\"").replace("&#39;", "'").replace("&nbsp;", String::chr(0xA0)).replace("&amp;", "&");
}

static void parse_into(const String &p_source, Dom &r_dom, NodeId p_container) {
	LocalVector<NodeId> stack;
	stack.push_back(p_container);
	const int len = p_source.length();
	int i = 0;
	auto top = [&]() { return stack[stack.size() - 1]; };
	while (i < len) {
		if (p_source[i] != '<') {
			int j = p_source.find_char('<', i);
			if (j < 0) {
				j = len;
			}
			const String text = decode_entities(p_source.substr(i, j - i));
			r_dom.append_child(top(), r_dom.create_text(text));
			i = j;
			continue;
		}
		if (p_source.substr(i, 4) == "<!--") {
			int j = p_source.find("-->", i + 4);
			if (j < 0) {
				j = len;
			}
			r_dom.append_child(top(), r_dom.create_comment(p_source.substr(i + 4, j - i - 4)));
			i = MIN(len, j + 3);
			continue;
		}
		if (i + 1 < len && p_source[i + 1] == '!') {
			const int j = p_source.find_char('>', i);
			i = j < 0 ? len : j + 1;
			continue;
		}
		if (i + 1 < len && p_source[i + 1] == '/') {
			int j = p_source.find_char('>', i);
			if (j < 0) {
				j = len;
			}
			const StringName tag(p_source.substr(i + 2, j - i - 2).strip_edges().to_lower());
			for (int k = (int)stack.size() - 1; k >= 1; k--) {
				if (r_dom.get(stack[k]).tag == tag) {
					stack.resize(k);
					break;
				}
			}
			i = MIN(len, j + 1);
			continue;
		}
		// Start tag.
		int j = i + 1;
		while (j < len && p_source[j] != '>' && p_source[j] != ' ' && p_source[j] != '\n' && p_source[j] != '\t' && p_source[j] != '/') {
			j++;
		}
		const StringName tag(p_source.substr(i + 1, j - i - 1).to_lower());
		const NodeId el = r_dom.create_element(tag);
		bool self_closing = false;
		while (j < len && p_source[j] != '>') {
			if (p_source[j] == ' ' || p_source[j] == '\n' || p_source[j] == '\t') {
				j++;
				continue;
			}
			if (p_source[j] == '/') {
				self_closing = true;
				j++;
				continue;
			}
			int k = j;
			while (k < len && p_source[k] != '=' && p_source[k] != ' ' && p_source[k] != '>' && p_source[k] != '/' && p_source[k] != '\n') {
				k++;
			}
			const String name = p_source.substr(j, k - j).to_lower();
			String value;
			j = k;
			if (j < len && p_source[j] == '=') {
				j++;
				if (j < len && (p_source[j] == '"' || p_source[j] == '\'')) {
					const char32_t q = p_source[j];
					const int e = p_source.find_char(q, j + 1);
					const int end = e < 0 ? len : e;
					value = decode_entities(p_source.substr(j + 1, end - j - 1));
					j = MIN(len, end + 1);
				} else {
					int e = j;
					while (e < len && p_source[e] != ' ' && p_source[e] != '>' && p_source[e] != '\n') {
						e++;
					}
					value = decode_entities(p_source.substr(j, e - j));
					j = e;
				}
			}
			if (!name.is_empty()) {
				r_dom.set_attribute(el, StringName(name), value);
			}
		}
		i = MIN(len, j + 1);
		r_dom.append_child(top(), el);
		if (tag == StringName("style") || tag == StringName("script") || tag == StringName("textarea")) {
			const String close = "</" + String(tag);
			int e = p_source.findn(close, i);
			if (e < 0) {
				e = len;
			}
			if (e > i) {
				r_dom.append_child(el, r_dom.create_text(p_source.substr(i, e - i)));
			}
			const int gt = p_source.find_char('>', e);
			i = gt < 0 ? len : gt + 1;
			continue;
		}
		if (!self_closing && !is_void_tag(tag)) {
			stack.push_back(el);
		}
	}
}

Error html_parse_document(const String &p_source, Dom &r_dom, Vector<String> *r_errors) {
	const NodeId holder = r_dom.create_element(StringName("#holder"));
	parse_into(p_source, r_dom, holder);
	NodeId html = INVALID_NODE;
	for (NodeId c = r_dom.get(holder).first_child; c != INVALID_NODE; c = r_dom.get(c).next_sibling) {
		if (r_dom.get(c).type == NODE_ELEMENT && r_dom.get(c).tag == StringName("html")) {
			html = c;
			break;
		}
	}
	if (html == INVALID_NODE) {
		html = r_dom.create_element(StringName("html"));
		const NodeId head = r_dom.create_element(StringName("head"));
		const NodeId body = r_dom.create_element(StringName("body"));
		r_dom.append_child(html, head);
		r_dom.append_child(html, body);
		bool in_head = true;
		NodeId c = r_dom.get(holder).first_child;
		while (c != INVALID_NODE) {
			const NodeId next = r_dom.get(c).next_sibling;
			const StringName tag = r_dom.get(c).tag;
			const bool head_tag = tag == StringName("title") || tag == StringName("meta") || tag == StringName("link") || tag == StringName("style") || tag == StringName("script") || tag == StringName("base");
			if (r_dom.get(c).type == NODE_COMMENT) {
				r_dom.remove_child(c);
				r_dom.destroy_subtree(c);
			} else if (r_dom.get(c).type == NODE_TEXT && r_dom.get(c).text.strip_edges().is_empty() && in_head) {
				r_dom.remove_child(c);
				r_dom.destroy_subtree(c);
			} else if (in_head && head_tag) {
				r_dom.append_child(head, c);
			} else {
				in_head = false;
				r_dom.append_child(body, c);
			}
			c = next;
		}
	} else {
		r_dom.remove_child(html);
		// Make sure <head> and <body> exist.
		bool has_head = false, has_body = false;
		for (NodeId c = r_dom.get(html).first_child; c != INVALID_NODE; c = r_dom.get(c).next_sibling) {
			has_head = has_head || r_dom.get(c).tag == StringName("head");
			has_body = has_body || r_dom.get(c).tag == StringName("body");
		}
		if (!has_head) {
			r_dom.insert_before(html, r_dom.create_element(StringName("head")), r_dom.get(html).first_child);
		}
		if (!has_body) {
			r_dom.append_child(html, r_dom.create_element(StringName("body")));
		}
	}
	r_dom.append_child(r_dom.get_document(), html);
	r_dom.destroy_subtree(holder);
	return OK;
}

Error html_parse_fragment(const String &p_source, Dom &r_dom, NodeId p_context_element, Vector<NodeId> &r_new_children) {
	const NodeId holder = r_dom.create_element(StringName("#holder"));
	parse_into(p_source, r_dom, holder);
	NodeId c = r_dom.get(holder).first_child;
	while (c != INVALID_NODE) {
		const NodeId next = r_dom.get(c).next_sibling;
		r_dom.remove_child(c);
		r_new_children.push_back(c);
		c = next;
	}
	r_dom.destroy_subtree(holder);
	return OK;
}

// =====================================================================================================================
// CSS parsing and selectors (parse package: css/css_parser.cpp, css/selectors.cpp)

void css_parse_stylesheet(const String &p_source, CssStyleSheetData &r_sheet) {
	r_sheet.source = p_source; // No rules: the stand-in style engine reads only `style` attributes.
}

void css_parse_declaration_list(const String &p_source, Vector<CssDeclaration> &r_declarations) {
	for (const String &part : p_source.split(";", false)) {
		const int colon = part.find_char(':');
		if (colon < 0) {
			continue;
		}
		CssDeclaration d;
		d.name = StringName(part.substr(0, colon).strip_edges().to_lower());
		CssToken t;
		t.type = CSS_TOKEN_IDENT;
		t.value = part.substr(colon + 1).strip_edges();
		d.value.push_back(t);
		r_declarations.push_back(d);
	}
}

bool css_parse_selector_list(const String &p_text, SelectorList &r_list) {
	for (const String &sel_text : p_text.split(",", false)) {
		Selector sel;
		const String s = sel_text.strip_edges();
		if (s.is_empty()) {
			return false;
		}
		int i = 0;
		Combinator pending = COMBINATOR_NONE;
		while (i < s.length()) {
			while (i < s.length() && (s[i] == ' ' || s[i] == '\t')) {
				i++;
				if (!sel.compounds.is_empty() && pending == COMBINATOR_NONE) {
					pending = COMBINATOR_DESCENDANT;
				}
			}
			if (i >= s.length()) {
				break;
			}
			if (s[i] == '>' || s[i] == '+' || s[i] == '~') {
				pending = s[i] == '>' ? COMBINATOR_CHILD : (s[i] == '+' ? COMBINATOR_NEXT_SIBLING : COMBINATOR_SUBSEQUENT_SIBLING);
				i++;
				continue;
			}
			CompoundSelector comp;
			comp.combinator = sel.compounds.is_empty() ? COMBINATOR_NONE : (pending == COMBINATOR_NONE ? COMBINATOR_DESCENDANT : pending);
			pending = COMBINATOR_NONE;
			while (i < s.length() && s[i] != ' ' && s[i] != '>' && s[i] != '+' && s[i] != '~') {
				SimpleSelector ss;
				const char32_t c = s[i];
				if (c == '#' || c == '.') {
					int j = i + 1;
					while (j < s.length() && (is_ascii_alphanumeric_char(s[j]) || s[j] == '-' || s[j] == '_')) {
						j++;
					}
					if (j == i + 1) {
						return false;
					}
					ss.type = c == '#' ? SEL_ID : SEL_CLASS;
					ss.name = StringName(s.substr(i + 1, j - i - 1));
					i = j;
				} else if (c == '[') {
					const int j = s.find_char(']', i);
					if (j < 0) {
						return false;
					}
					const String inner = s.substr(i + 1, j - i - 1);
					const int eq = inner.find_char('=');
					ss.type = SEL_ATTRIBUTE;
					if (eq < 0) {
						ss.name = StringName(inner.strip_edges().to_lower());
					} else {
						ss.name = StringName(inner.substr(0, eq).strip_edges().to_lower());
						ss.attr_op = ATTR_EQUALS;
						ss.value = inner.substr(eq + 1).strip_edges().trim_prefix("\"").trim_suffix("\"");
					}
					i = j + 1;
				} else if (c == '*') {
					ss.type = SEL_UNIVERSAL;
					i++;
				} else if (is_ascii_alphanumeric_char(c) || c == '-') {
					int j = i;
					while (j < s.length() && (is_ascii_alphanumeric_char(s[j]) || s[j] == '-' || s[j] == '_')) {
						j++;
					}
					ss.type = SEL_TYPE;
					ss.name = StringName(s.substr(i, j - i).to_lower());
					i = j;
				} else {
					return false;
				}
				comp.simple.push_back(ss);
			}
			sel.compounds.push_back(comp);
		}
		if (sel.compounds.is_empty()) {
			return false;
		}
		r_list.selectors.push_back(sel);
	}
	return !r_list.selectors.is_empty();
}

static bool compound_matches(const CompoundSelector &p_compound, const Dom &p_dom, NodeId p_element) {
	const Node &n = p_dom.get(p_element);
	for (const SimpleSelector &s : p_compound.simple) {
		switch (s.type) {
			case SEL_UNIVERSAL:
				break;
			case SEL_TYPE:
				if (n.tag != s.name) {
					return false;
				}
				break;
			case SEL_ID:
				if (n.id != s.name) {
					return false;
				}
				break;
			case SEL_CLASS:
				if (!p_dom.has_class(p_element, s.name)) {
					return false;
				}
				break;
			case SEL_ATTRIBUTE: {
				const String *v = p_dom.get_attribute(p_element, s.name);
				if (!v || (s.attr_op == ATTR_EQUALS && *v != s.value)) {
					return false;
				}
			} break;
			default:
				return false;
		}
	}
	return true;
}

static NodeId prev_element_sibling(const Dom &p_dom, NodeId p_node) {
	NodeId n = p_dom.get(p_node).prev_sibling;
	while (n != INVALID_NODE && p_dom.get(n).type != NODE_ELEMENT) {
		n = p_dom.get(n).prev_sibling;
	}
	return n;
}

static bool match_from(const Selector &p_sel, int p_index, const Dom &p_dom, NodeId p_element) {
	if (p_element == INVALID_NODE || p_dom.get(p_element).type != NODE_ELEMENT || !compound_matches(p_sel.compounds[p_index], p_dom, p_element)) {
		return false;
	}
	if (p_index == 0) {
		return true;
	}
	switch (p_sel.compounds[p_index].combinator) {
		case COMBINATOR_CHILD:
			return match_from(p_sel, p_index - 1, p_dom, p_dom.get(p_element).parent);
		case COMBINATOR_NEXT_SIBLING:
			return match_from(p_sel, p_index - 1, p_dom, prev_element_sibling(p_dom, p_element));
		case COMBINATOR_SUBSEQUENT_SIBLING:
			for (NodeId s = prev_element_sibling(p_dom, p_element); s != INVALID_NODE; s = prev_element_sibling(p_dom, s)) {
				if (match_from(p_sel, p_index - 1, p_dom, s)) {
					return true;
				}
			}
			return false;
		default:
			for (NodeId a = p_dom.get(p_element).parent; a != INVALID_NODE; a = p_dom.get(a).parent) {
				if (match_from(p_sel, p_index - 1, p_dom, a)) {
					return true;
				}
			}
			return false;
	}
}

bool css_selector_matches(const Selector &p_selector, const Dom &p_dom, NodeId p_element, NodeId p_scope) {
	return match_from(p_selector, p_selector.compounds.size() - 1, p_dom, p_element);
}

bool css_selector_list_matches(const SelectorList &p_list, const Dom &p_dom, NodeId p_element, NodeId p_scope) {
	for (const Selector &s : p_list.selectors) {
		if (css_selector_matches(s, p_dom, p_element, p_scope)) {
			return true;
		}
	}
	return false;
}

// =====================================================================================================================
// Computed style helpers and the style engine (style package)

float Length::resolve(float p_basis) const {
	return px + (p_basis < 0.0f ? 0.0f : percent * 0.01f * p_basis);
}

bool Length::operator==(const Length &p_other) const {
	return kind == p_other.kind && px == p_other.px && percent == p_other.percent;
}

float ComputedStyle::computed_line_height() const {
	return line_height.kind == LineHeight::LENGTH ? line_height.value : font_size * (line_height.kind == LineHeight::NUMBER ? line_height.value : 1.2f);
}

const ComputedStyle *StyleResult::get(const Dom &p_dom, NodeId p_node) const {
	while (p_node != INVALID_NODE && p_dom.get(p_node).type != NODE_ELEMENT) {
		p_node = p_dom.get(p_node).parent;
	}
	if (p_node == INVALID_NODE) {
		return nullptr;
	}
	const int32_t idx = p_dom.get(p_node).style_index;
	return idx >= 0 && idx < styles.size() ? &styles[idx] : nullptr;
}

const ComputedStyle *StyleResult::get_pseudo(NodeId p_element, PseudoElement p_which) const {
	return nullptr;
}

struct StyleEngine::Impl {
	bool ua = true;
	MediaEnvironment env;
};

StyleEngine::StyleEngine() {
	impl = memnew(Impl);
}

StyleEngine::~StyleEngine() {
	memdelete(impl);
}

void StyleEngine::set_user_agent_sheet_enabled(bool p_enabled) {
	impl->ua = p_enabled;
}

void StyleEngine::set_sheets(const Vector<StyleSheetEntry> &p_sheets) {}

void StyleEngine::set_environment(const MediaEnvironment &p_env) {
	impl->env = p_env;
}

static Length parse_length(const String &p_text) {
	const String t = p_text.strip_edges();
	if (t == "auto") {
		return Length::make(Length::AUTO);
	}
	if (t.ends_with("%")) {
		return Length::make_percent(t.to_float());
	}
	return Length::make_px(t.to_float());
}

static void apply_declaration(ComputedStyle &r_style, const String &p_name, const String &p_value) {
	const String v = p_value.strip_edges();
	if (p_name == "display") {
		r_style.display = v == "none" ? DISPLAY_NONE : (v == "inline" ? DISPLAY_INLINE : (v == "flex" ? DISPLAY_FLEX : (v == "inline-block" ? DISPLAY_INLINE_BLOCK : DISPLAY_BLOCK)));
	} else if (p_name == "color") {
		r_style.color = Color::from_string(v, r_style.color);
	} else if (p_name == "background-color" || p_name == "background") {
		r_style.background_color = Color::from_string(v, r_style.background_color);
	} else if (p_name == "width") {
		r_style.width = parse_length(v);
	} else if (p_name == "height") {
		r_style.height = parse_length(v);
	} else if (p_name == "margin") {
		for (int i = 0; i < 4; i++) {
			r_style.margin[i] = parse_length(v);
		}
	} else if (p_name == "padding") {
		for (int i = 0; i < 4; i++) {
			r_style.padding[i] = parse_length(v);
		}
	} else if (p_name == "overflow" || p_name == "overflow-y" || p_name == "overflow-x") {
		const Overflow o = v == "hidden" ? OVERFLOW_HIDDEN : (v == "scroll" ? OVERFLOW_SCROLL : (v == "auto" ? OVERFLOW_AUTO : OVERFLOW_VISIBLE));
		if (p_name != "overflow-y") {
			r_style.overflow_x = o;
		}
		if (p_name != "overflow-x") {
			r_style.overflow_y = o;
		}
	} else if (p_name == "position") {
		r_style.position = v == "absolute" ? POSITION_ABSOLUTE : (v == "relative" ? POSITION_RELATIVE : (v == "fixed" ? POSITION_FIXED : POSITION_STATIC));
	} else if (p_name == "z-index") {
		r_style.z_index = v.to_int();
		r_style.z_index_auto = v == "auto";
	} else if (p_name == "opacity") {
		r_style.opacity = v.to_float();
	} else if (p_name == "visibility") {
		r_style.visibility = v == "hidden" ? VISIBILITY_HIDDEN : VISIBILITY_VISIBLE;
	} else if (p_name == "cursor") {
		r_style.cursor = v == "pointer" ? 5 : (v == "text" ? 10 : (v == "wait" ? 7 : (v == "default" ? 1 : 0)));
	} else if (p_name == "font-size") {
		r_style.font_size = v.to_float();
	} else if (p_name == "border") {
		const Vector<String> parts = v.split(" ", false);
		for (int i = 0; i < 4; i++) {
			r_style.border_width[i] = parts.size() > 0 ? parts[0].to_float() : 0.0f;
			r_style.border_style[i] = BORDER_SOLID;
			if (parts.size() > 2) {
				r_style.border_color[i] = Color::from_string(parts[2], Color());
			}
		}
	}
}

bool StyleEngine::update(Dom &p_dom, StyleResult &r_result, bool p_full) {
	// Recompute everything every time: this is a stand-in.
	r_result.styles.clear();
	r_result.pseudo_styles.clear();
	int count = 0;
	for (uint32_t i = 0; i < p_dom.size(); i++) {
		if (p_dom.is_alive(i) && p_dom.get(i).type == NODE_ELEMENT) {
			count++;
		}
	}
	r_result.styles.resize(count);
	int next = 0;
	for (NodeId n = p_dom.next_in_tree_order(0, 0); n != INVALID_NODE; n = p_dom.next_in_tree_order(n, 0)) {
		Node &node = p_dom.get_mut(n);
		if (node.type != NODE_ELEMENT) {
			continue;
		}
		node.style_index = next;
		ComputedStyle &st = r_result.styles.write[next++];
		const ComputedStyle *parent = node.parent != INVALID_NODE && p_dom.get(node.parent).type == NODE_ELEMENT ? &r_result.styles[p_dom.get(node.parent).style_index] : nullptr;
		if (parent) {
			st.color = parent->color;
			st.font_size = parent->font_size;
			st.cursor = parent->cursor;
			st.visibility = parent->visibility;
			st.font_family = parent->font_family;
		}
		const String tag = String(node.tag);
		if (tag == "head" || tag == "style" || tag == "script" || tag == "title" || tag == "meta" || tag == "link") {
			st.display = DISPLAY_NONE;
		} else if (tag == "span" || tag == "a" || tag == "b" || tag == "i" || tag == "em" || tag == "strong") {
			st.display = DISPLAY_INLINE;
		} else {
			st.display = DISPLAY_BLOCK;
		}
		if (tag == "a") {
			st.color = Color(0, 0, 0.93f);
		}
		if (tag == "body") {
			for (int i = 0; i < 4; i++) {
				st.margin[i] = Length::make_px(8);
			}
		}
		const String *style_attr = p_dom.get_attribute(n, StringName("style"));
		if (style_attr) {
			Vector<CssDeclaration> decls;
			css_parse_declaration_list(*style_attr, decls);
			for (const CssDeclaration &d : decls) {
				apply_declaration(st, String(d.name), d.value.is_empty() ? String() : d.value[0].value);
			}
		}
		if (node.dirty & (DIRTY_STYLE | DIRTY_CHILD_STYLE) || p_full) {
			node.dirty |= DIRTY_LAYOUT | DIRTY_PAINT;
		}
		node.dirty &= ~(DIRTY_STYLE | DIRTY_CHILD_STYLE);
	}
	p_dom.get_mut(0).dirty &= ~(DIRTY_STYLE | DIRTY_CHILD_STYLE);
	return true;
}

bool StyleEngine::animate(Dom &p_dom, StyleResult &r_result, double p_time) {
	return false;
}

void StyleEngine::set_inline_property(Dom &p_dom, NodeId p_node, const StringName &p_property, const String &p_value) {
	Vector<CssDeclaration> decls;
	const String *cur = p_dom.get_attribute(p_node, StringName("style"));
	if (cur) {
		css_parse_declaration_list(*cur, decls);
	}
	String out;
	bool done = false;
	for (const CssDeclaration &d : decls) {
		if (d.name == p_property) {
			if (!p_value.is_empty()) {
				out += String(d.name) + ": " + p_value + "; ";
			}
			done = true;
		} else {
			out += String(d.name) + ": " + d.value[0].value + "; ";
		}
	}
	if (!done && !p_value.is_empty()) {
		out += String(p_property) + ": " + p_value + "; ";
	}
	p_dom.set_attribute(p_node, StringName("style"), out.strip_edges());
}

String StyleEngine::get_inline_property(const Dom &p_dom, NodeId p_node, const StringName &p_property) const {
	const String *cur = p_dom.get_attribute(p_node, StringName("style"));
	if (cur) {
		Vector<CssDeclaration> decls;
		css_parse_declaration_list(*cur, decls);
		for (const CssDeclaration &d : decls) {
			if (d.name == p_property) {
				return d.value[0].value;
			}
		}
	}
	return String();
}

String StyleEngine::get_computed_value_text(const Dom &p_dom, const StyleResult &p_result, NodeId p_node, const StringName &p_property) const {
	const ComputedStyle *st = p_result.get(p_dom, p_node);
	if (!st) {
		return String();
	}
	const String p = String(p_property);
	if (p == "display") {
		return st->display == DISPLAY_NONE ? "none" : (st->display == DISPLAY_INLINE ? "inline" : "block");
	}
	if (p == "color") {
		return vformat("rgb(%d, %d, %d)", st->color.get_r8(), st->color.get_g8(), st->color.get_b8());
	}
	if (p == "opacity") {
		return rtos(st->opacity);
	}
	return String();
}

// =====================================================================================================================
// Layout (flow package): blocks stacked vertically, text as a guess

Rect2 Box::content_rect() const {
	return Rect2(border_rect.position + Vector2(border.left + padding.left, border.top + padding.top), border_rect.size - Vector2(border.left + border.right + padding.left + padding.right, border.top + border.bottom + padding.top + padding.bottom));
}

Rect2 Box::padding_rect() const {
	return Rect2(border_rect.position + Vector2(border.left, border.top), border_rect.size - Vector2(border.left + border.right, border.top + border.bottom));
}

Rect2 Box::margin_rect() const {
	return Rect2(border_rect.position - Vector2(margin.left, margin.top), border_rect.size + Vector2(margin.left + margin.right, margin.top + margin.bottom));
}

void LayoutTree::clear() {
	for (ComputedStyle *s : anonymous_styles) {
		memdelete(s);
	}
	anonymous_styles.clear();
	boxes.clear();
	node_to_box.clear();
	document_scroll_size = Vector2();
}

BoxId LayoutTree::hit_test(const Vector2 &p_point) const {
	for (int i = (int)boxes.size() - 1; i >= 1; i--) {
		const Box &b = boxes[i];
		if (b.node == INVALID_NODE || b.type == BOX_TEXT) {
			continue;
		}
		Vector2 p = p_point;
		for (BoxId a = b.parent; a != INVALID_BOX; a = boxes[a].parent) {
			p += boxes[a].scroll_offset;
		}
		if (b.style && !b.style->pointer_events) {
			continue;
		}
		if (b.border_rect.has_point(p)) {
			return i;
		}
	}
	return boxes.size() > 1 ? 1 : INVALID_BOX;
}

Dictionary LayoutTree::dump(const Dom &p_dom) const {
	Dictionary d;
	d["viewport"] = Vector2(viewport_width, viewport_height);
	Array arr;
	for (const Box &b : boxes) {
		if (b.node == INVALID_NODE || b.type == BOX_TEXT) {
			continue;
		}
		Dictionary e;
		e["tag"] = String(p_dom.get(b.node).tag);
		e["x"] = b.border_rect.position.x;
		e["y"] = b.border_rect.position.y;
		e["w"] = b.border_rect.size.x;
		e["h"] = b.border_rect.size.y;
		arr.push_back(e);
	}
	d["boxes"] = arr;
	return d;
}

static float px_of(const Length &p_len, float p_basis) {
	return p_len.kind == Length::FIXED ? p_len.resolve(p_basis) : 0.0f;
}

struct StandinLayout {
	const Dom &dom;
	const StyleResult &styles;
	LayoutTree &tree;

	BoxId make_box(NodeId p_node, BoxType p_type, BoxId p_parent) {
		const BoxId id = tree.boxes.size();
		Box b;
		b.type = p_type;
		b.node = p_node;
		b.parent = p_parent;
		b.style = styles.get(dom, p_node);
		tree.boxes.push_back(b);
		if (p_parent != INVALID_BOX) {
			Box &par = tree.boxes[p_parent];
			if (par.last_child == INVALID_BOX) {
				par.first_child = id;
			} else {
				tree.boxes[par.last_child].next_sibling = id;
			}
			par.last_child = id;
		}
		if (p_node != INVALID_NODE) {
			tree.node_to_box[p_node] = id;
		}
		return id;
	}

	// Returns the border-box height; the box is placed at (x, y) with border-box width w.
	float layout(NodeId p_node, BoxId p_parent, float p_x, float p_y, float p_avail_w) {
		const Node &n = dom.get(p_node);
		if (n.type == NODE_TEXT) {
			const String t = n.text.strip_edges();
			if (t.is_empty()) {
				return 0.0f;
			}
			const ComputedStyle *st = styles.get(dom, p_node);
			const float fs = st ? st->font_size : 16.0f;
			const int lines = MAX(1, (int)Math::ceil(t.length() * fs * 0.5f / MAX(p_avail_w, 1.0f)));
			const BoxId id = make_box(p_node, BOX_TEXT, p_parent);
			Box &b = tree.boxes[id];
			b.text = t;
			b.border_rect = Rect2(p_x, p_y, p_avail_w, lines * fs * 1.25f);
			return b.border_rect.size.y;
		}
		if (n.type != NODE_ELEMENT) {
			return 0.0f;
		}
		const ComputedStyle *st = styles.get(dom, p_node);
		if (!st || st->display == DISPLAY_NONE) {
			return 0.0f;
		}
		static const StringName img("img"), input("input"), slot("godot-slot");
		const bool replaced = n.tag == img || n.tag == input || n.tag == slot;
		const BoxId id = make_box(p_node, replaced ? BOX_REPLACED : BOX_BLOCK_CONTAINER, p_parent);
		const float ml = px_of(st->margin[3], p_avail_w), mr = px_of(st->margin[1], p_avail_w), mt = px_of(st->margin[0], p_avail_w), mb = px_of(st->margin[2], p_avail_w);
		const float pl = px_of(st->padding[3], p_avail_w), pr = px_of(st->padding[1], p_avail_w), pt = px_of(st->padding[0], p_avail_w), pb = px_of(st->padding[2], p_avail_w);
		const float bw = st->border_width[0];
		float w = p_avail_w - ml - mr;
		if (st->width.kind == Length::FIXED) {
			w = st->width.resolve(p_avail_w);
		} else if (replaced) {
			w = 100.0f;
		}
		const float x = p_x + ml, y = p_y + mt;
		float content_h = 0.0f;
		if (!replaced) {
			float cy = y + bw + pt;
			for (NodeId c = n.first_child; c != INVALID_NODE; c = dom.get(c).next_sibling) {
				cy += layout(c, id, x + bw + pl, cy, MAX(0.0f, w - 2 * bw - pl - pr));
			}
			content_h = cy - (y + bw + pt);
		} else {
			content_h = 20.0f;
		}
		float h = content_h + 2 * bw + pt + pb;
		if (st->height.kind == Length::FIXED) {
			h = st->height.resolve(-1.0f);
		}
		Box &b = tree.boxes[id];
		b.border_rect = Rect2(x, y, w, h);
		b.border = EdgeSizes{ bw, bw, bw, bw };
		b.padding = EdgeSizes{ pt, pr, pb, pl };
		b.margin = EdgeSizes{ mt, mr, mb, ml };
		b.scroll_size = Vector2(w, content_h + 2 * bw + pt + pb);
		return h + mt + mb;
	}
};

void LayoutEngine::layout(const Dom &p_dom, const StyleResult &p_styles, const Vector2 &p_viewport, LayoutTree &r_tree) {
	tree = &r_tree;
	dom = &p_dom;
	styles = &p_styles;
	r_tree.clear();
	r_tree.viewport_width = p_viewport.x;
	r_tree.viewport_height = p_viewport.y;
	Box icb;
	icb.border_rect = Rect2(Vector2(), p_viewport);
	r_tree.boxes.push_back(icb);
	const NodeId root = p_dom.get_document_element();
	if (root == INVALID_NODE) {
		return;
	}
	StandinLayout sl{ p_dom, p_styles, r_tree };
	const float h = sl.layout(root, 0, 0, 0, p_viewport.x);
	r_tree.document_scroll_size = Vector2(p_viewport.x, h);
}

float LayoutEngine::min_content_width(BoxId p_box) {
	float w = 20.0f;
	for (const Box &b : tree->boxes) {
		if (b.style && b.style->width.kind == Length::FIXED && b.type != BOX_TEXT) {
			w = MAX(w, b.border_rect.size.x);
		}
	}
	return w;
}

} // namespace HtmlUI
