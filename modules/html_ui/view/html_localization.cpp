/**************************************************************************/
/*  html_localization.cpp                                                 */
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

#include "html_localization.h"

#include "../layout/text_stats.h"
#include "html_view.h"

#include "core/string/translation_server.h"
#include "servers/text/text_server.h"

using namespace HtmlUI;

// ---------------------------------------------------------------------------------------------------------------------
// Messages

static _FORCE_INLINE_ bool _ws(char32_t p_c) {
	return p_c == ' ' || p_c == '\t' || p_c == '\n' || p_c == '\r' || p_c == '\f';
}

// Something worth looking up: a letter of any script. Numbers and punctuation have no translation.
static bool _has_letter(const String &p_s) {
	for (int i = 0; i < p_s.length(); i++) {
		const char32_t c = p_s[i];
		if (c > 0x7F || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z')) {
			return true;
		}
	}
	return false;
}

// White space runs become one space and the ends are trimmed: the text as the page shows it.
String ViewLocalization::message_of(const String &p_text) {
	// Built in a buffer and made a String once: appending a character at a time reallocates for each.
	LocalVector<char32_t> out;
	out.reserve(p_text.length());
	bool pending = false;
	for (int i = 0; i < p_text.length(); i++) {
		const char32_t c = p_text[i];
		if (_ws(c)) {
			pending = !out.is_empty();
			continue;
		}
		if (pending) {
			out.push_back(' ');
			pending = false;
		}
		out.push_back(c);
	}
	return out.is_empty() ? String() : String::utf32(Span<char32_t>(out.ptr(), out.size()));
}

String ViewLocalization::locale_to_language_tag(const String &p_locale) {
	String l = p_locale;
	const int at = l.find_char('@');
	if (at >= 0) {
		l = l.substr(0, at);
	}
	const int dot = l.find_char('.');
	if (dot >= 0) {
		l = l.substr(0, dot);
	}
	return l.replace("_", "-");
}

String ViewLocalization::get_locale() const {
	TranslationServer *ts = TranslationServer::get_singleton();
	if (!ts) {
		return "en";
	}
	if (view) {
		Ref<TranslationDomain> domain = ts->get_or_add_domain(view->get_translation_domain());
		if (domain.is_valid() && !domain->get_locale_override().is_empty()) {
			return domain->get_locale_override();
		}
	}
	return ts->get_locale();
}

String ViewLocalization::get_signature() const {
	String signature = get_locale() + "|" + (is_locale_right_to_left() ? "rtl" : "ltr");
	if (view && TranslationServer::get_singleton()) {
		const String domain_name = view->get_translation_domain();
		Ref<TranslationDomain> domain = TranslationServer::get_singleton()->get_or_add_domain(domain_name);
		signature += "|" + String(domain_name);
		if (domain.is_valid()) {
			signature += vformat("|%d|%d|%d|%s", domain->get_translations().size(), (int)domain->is_enabled(), (int)domain->is_pseudolocalization_enabled(), domain->get_locale_override());
		}
	}
	return signature;
}

bool ViewLocalization::is_locale_right_to_left() const {
	if (view) {
		return view->is_layout_rtl();
	}
	return TS->is_locale_right_to_left(get_locale());
}

// ---------------------------------------------------------------------------------------------------------------------
// What decides whether an element's text is translated

namespace {

struct Settings {
	bool enabled = true;
	bool explicit_yes = false; // `translate="yes"` decided it: the author asks for a bound value to be translated too.
	bool has_context = false;
	String context;
};

Settings _settings_of(const Dom &p_dom, NodeId p_element) {
	static const StringName translate_name("translate"), context_name("data-tr-context");
	Settings s;
	bool decided = false;
	for (NodeId n = p_element; n != INVALID_NODE && p_dom.get(n).type == NODE_ELEMENT; n = p_dom.get(n).parent) {
		if (!decided) {
			if (const String *t = p_dom.get_attribute(n, translate_name)) {
				const String v = t->strip_edges().to_lower();
				if (v == "no") {
					s.enabled = false;
					return s;
				}
				if (v == "yes" || v.is_empty()) {
					s.explicit_yes = true;
					decided = true;
				}
			}
		}
		if (!s.has_context) {
			if (const String *c = p_dom.get_attribute(n, context_name)) {
				s.has_context = true;
				s.context = *c;
			}
		}
		if (decided && s.has_context) {
			break;
		}
	}
	return s;
}

bool _is_preformatted(const Dom &p_dom, NodeId p_element) {
	static const StringName pre("pre"), listing("listing"), xmp("xmp");
	for (NodeId n = p_element; n != INVALID_NODE && p_dom.get(n).type == NODE_ELEMENT; n = p_dom.get(n).parent) {
		const StringName &tag = p_dom.get(n).tag;
		if (tag == pre || tag == listing || tag == xmp) {
			return true;
		}
	}
	return false;
}

// The `%d` of a plural message and `{n}` are the count.
String _fill_count(const String &p_message, int p_n) {
	String out = p_message;
	if (out.find("%d") >= 0) {
		out = out.replace("%d", itos(p_n));
	}
	if (out.find("{n}") >= 0) {
		out = out.replace("{n}", itos(p_n));
	}
	return out;
}

} // namespace

// ---------------------------------------------------------------------------------------------------------------------
// Paragraphs of mixed content

namespace {

// Whether a tag is one of the names. Each name is interned once (a StringName compare is a pointer compare), where this used to
// build a String of the tag and compare it with every name, for every element of every paragraph walked.
template <size_t N>
bool _tag_in_table(const StringName &p_tag, const StringName (&p_names)[N]) {
	for (size_t i = 0; i < N; i++) {
		if (p_tag == p_names[i]) {
			return true;
		}
	}
	return false;
}

// Inline elements whose text is part of the paragraph's message.
bool _is_phrasing_tag(const StringName &p_tag) {
	static const StringName names[] = { StringName("a"), StringName("abbr"), StringName("b"), StringName("bdi"), StringName("bdo"), StringName("big"), StringName("cite"), StringName("code"), StringName("data"), StringName("del"), StringName("dfn"), StringName("em"), StringName("font"), StringName("i"), StringName("ins"), StringName("kbd"), StringName("mark"), StringName("q"), StringName("s"), StringName("samp"), StringName("small"), StringName("span"), StringName("strike"), StringName("strong"), StringName("sub"), StringName("sup"), StringName("time"), StringName("tt"), StringName("u"), StringName("var") };
	return _tag_in_table(p_tag, names);
}

// Elements that sit in a line as one object: a `[3/]` marker in the message, their own text translated on its own.
bool _is_atomic_tag(const StringName &p_tag) {
	static const StringName names[] = { StringName("br"), StringName("wbr"), StringName("img"), StringName("input"), StringName("button"), StringName("select"), StringName("textarea"), StringName("svg"), StringName("canvas"), StringName("video"), StringName("audio"), StringName("iframe"), StringName("object"), StringName("embed"), StringName("picture"), StringName("meter"), StringName("progress"), StringName("math"), StringName("godot-slot"), StringName("godot-input") };
	return _tag_in_table(p_tag, names);
}

// White space runs become one space; the ends keep theirs (a message trims the whole, not each node).
String _collapse_keep_edges(const String &p_text) {
	LocalVector<char32_t> out;
	out.reserve(p_text.length() + 1);
	bool pending = false;
	for (int i = 0; i < p_text.length(); i++) {
		const char32_t c = p_text[i];
		if (_ws(c)) {
			pending = true;
			continue;
		}
		if (pending) {
			out.push_back(' ');
			pending = false;
		}
		out.push_back(c);
	}
	if (pending) {
		out.push_back(' ');
	}
	return out.is_empty() ? String() : String::utf32(Span<char32_t>(out.ptr(), out.size()));
}

String _escape_brackets(const String &p_text) {
	if (p_text.find_char('[') < 0 && p_text.find_char(']') < 0) {
		return p_text; // nearly all text: no two replace() copies
	}
	return p_text.replace("[", "[[").replace("]", "]]");
}

// What an element is in the message of its paragraph.
struct ParagraphSource {
	const Dom &dom;
	String message;
	int counter = 0;
	int inline_elements = 0;
	bool has_text = false;
	bool disqualified = false;
	bool last_is_space = true;
	HashMap<int, NodeId> element_of; // marker number -> element
	HashMap<NodeId, int> index_of;
	HashSet<int> opaque; // markers written `[3/]`

	explicit ParagraphSource(const Dom &p_dom) :
			dom(p_dom) {}

	void add_text(const String &p_text) {
		String t = _collapse_keep_edges(p_text);
		if (t.is_empty()) {
			return;
		}
		if (last_is_space && t[0] == ' ') {
			t = t.substr(1);
			if (t.is_empty()) {
				return;
			}
		}
		last_is_space = t[t.length() - 1] == ' ';
		has_text = has_text || _has_letter(t);
		message += _escape_brackets(t);
	}

	bool is_opaque(NodeId p_element) const {
		static const StringName bind_text("bind:text");
		const Settings s = _settings_of(dom, p_element);
		return !s.enabled || (dom.has_attribute(p_element, bind_text) && !s.explicit_yes);
	}

	void walk(NodeId p_container) {
		static const StringName script_tag("script"), style_tag("style"), template_tag("template");
		for (NodeId c = dom.get(p_container).first_child; c != INVALID_NODE && !disqualified; c = dom.get(c).next_sibling) {
			const HtmlUI::Node &n = dom.get(c);
			if (n.internal) {
				continue;
			}
			if (n.type == NODE_TEXT) {
				add_text(n.text);
				continue;
			}
			if (n.type != NODE_ELEMENT || n.tag == script_tag || n.tag == style_tag || n.tag == template_tag) {
				continue;
			}
			const bool phrasing = _is_phrasing_tag(n.tag);
			const bool atomic = _is_atomic_tag(n.tag);
			if (!phrasing && !atomic && !is_opaque(c)) {
				disqualified = true; // a block in the paragraph: its own paragraphs are separate
				return;
			}
			const int idx = ++counter;
			element_of[idx] = c;
			index_of[c] = idx;
			if (!phrasing || is_opaque(c)) {
				opaque.insert(idx);
				message += "[" + itos(idx) + "/]";
				last_is_space = false;
				continue;
			}
			inline_elements++;
			message += "[" + itos(idx) + "]";
			walk(c);
			message += "[/" + itos(idx) + "]";
		}
	}
};

// The translated message as a tree: text, elements with their own content, and opaque markers.
struct TNode {
	enum Kind { TEXT,
		ELEMENT,
		OPAQUE };
	Kind kind = TEXT;
	String text;
	int index = 0;
	Vector<TNode> kids;
};

bool _read_number(const String &p_s, int &r_pos, int &r_value) {
	int pos = r_pos;
	int v = 0;
	bool any = false;
	while (pos < p_s.length() && p_s[pos] >= '0' && p_s[pos] <= '9' && v < 100000) {
		v = v * 10 + (p_s[pos] - '0');
		pos++;
		any = true;
	}
	if (any) {
		r_pos = pos;
		r_value = v;
	}
	return any;
}

// Reads p_s from r_pos up to the `[/p_close]` that ends the element (or the end of the message for p_close 0). False when the markers
// do not nest.
bool _parse_message(const String &p_s, int &r_pos, int p_close, Vector<TNode> &r_out, int p_depth = 0) {
	if (p_depth > 64) {
		return false;
	}
	String text;
	auto flush = [&]() {
		if (!text.is_empty()) {
			TNode t;
			t.text = text;
			r_out.push_back(t);
			text = String();
		}
	};
	while (r_pos < p_s.length()) {
		const char32_t c = p_s[r_pos];
		if (c == ']') {
			text += ']';
			r_pos += (r_pos + 1 < p_s.length() && p_s[r_pos + 1] == ']') ? 2 : 1;
			continue;
		}
		if (c != '[') {
			text += String::chr(c);
			r_pos++;
			continue;
		}
		if (r_pos + 1 < p_s.length() && p_s[r_pos + 1] == '[') {
			text += '[';
			r_pos += 2;
			continue;
		}
		int pos = r_pos + 1;
		const bool closing = pos < p_s.length() && p_s[pos] == '/';
		if (closing) {
			pos++;
		}
		int n = 0;
		if (!_read_number(p_s, pos, n)) {
			text += '[';
			r_pos++;
			continue;
		}
		if (closing && pos < p_s.length() && p_s[pos] == ']') {
			flush();
			r_pos = pos + 1;
			return n == p_close; // the end of the element being read; any other close is a malformed message
		}
		if (!closing && pos < p_s.length() && p_s[pos] == '/' && pos + 1 < p_s.length() && p_s[pos + 1] == ']') {
			flush();
			TNode t;
			t.kind = TNode::OPAQUE;
			t.index = n;
			r_out.push_back(t);
			r_pos = pos + 2;
			continue;
		}
		if (!closing && pos < p_s.length() && p_s[pos] == ']') {
			flush();
			TNode t;
			t.kind = TNode::ELEMENT;
			t.index = n;
			r_pos = pos + 1;
			if (!_parse_message(p_s, r_pos, n, t.kids, p_depth + 1)) {
				return false;
			}
			r_out.push_back(t);
			continue;
		}
		text += '[';
		r_pos++;
	}
	flush();
	return p_close == 0; // an element that never closed is malformed
}

String _flat_text(const Vector<TNode> &p_nodes) {
	String out;
	for (const TNode &n : p_nodes) {
		out += n.kind == TNode::TEXT ? n.text : _flat_text(n.kids);
	}
	return out;
}

// Gives every text node under p_element (an element the translation left out) the empty text.
void _hide_texts(const Dom &p_dom, NodeId p_element, HashMap<NodeId, String> &r_texts) {
	for (NodeId c = p_dom.get(p_element).first_child; c != INVALID_NODE; c = p_dom.get(c).next_sibling) {
		if (p_dom.get(c).type == NODE_TEXT) {
			r_texts[c] = String();
		} else if (p_dom.get(c).type == NODE_ELEMENT && !p_dom.get(c).internal) {
			_hide_texts(p_dom, c, r_texts);
		}
	}
}

// Puts the translated children of one element (or the paragraph) into the text nodes the source has for it: the text before the first
// element into the first text node, the text after an element into the text node that follows it.
void _assign_texts(const Dom &p_dom, NodeId p_container, const ParagraphSource &p_source, const Vector<TNode> &p_kids, HashMap<NodeId, String> &r_texts, HashMap<NodeId, LocalVector<NodeId>> &r_orders) {
	LocalVector<NodeId> slot_node; // slot i is after the i-th element (slot 0: before the first)
	LocalVector<NodeId> extra; // a second text node in a slot (a comment between them)
	LocalVector<NodeId> elements; // by position, 1-based (element 0 unused)
	HashMap<int, int> position_of; // marker number -> position
	slot_node.push_back(INVALID_NODE);
	elements.push_back(INVALID_NODE);
	for (NodeId c = p_dom.get(p_container).first_child; c != INVALID_NODE; c = p_dom.get(c).next_sibling) {
		const HtmlUI::Node &n = p_dom.get(c);
		if (n.internal) {
			continue;
		}
		if (n.type == NODE_TEXT) {
			if (slot_node[slot_node.size() - 1] == INVALID_NODE) {
				slot_node[slot_node.size() - 1] = c;
			} else {
				extra.push_back(c);
			}
		} else if (n.type == NODE_ELEMENT) {
			if (const int *idx = p_source.index_of.getptr(c)) {
				elements.push_back(c);
				position_of[*idx] = elements.size() - 1;
				slot_node.push_back(INVALID_NODE);
			}
		}
	}
	Vector<String> slot_text;
	slot_text.resize(slot_node.size());
	LocalVector<bool> seen;
	for (uint32_t i = 0; i < elements.size(); i++) {
		seen.push_back(false);
	}
	// The slots are numbered by the order of the translation, which may show the elements in another order than the DOM has them in: the
	// text after the n-th element shown goes in the n-th text node, and the elements are put in that order (r_orders).
	int current = 0;
	LocalVector<NodeId> shown_order;
	for (const TNode &t : p_kids) {
		if (t.kind == TNode::TEXT) {
			slot_text.write[current] += t.text;
			continue;
		}
		const HashMap<int, int>::ConstIterator it = position_of.find(t.index);
		if (!it) {
			slot_text.write[current] += _flat_text(t.kids); // a marker the page has no element for: its words stay in the line
			continue;
		}
		if (seen[it->value]) {
			slot_text.write[current] += _flat_text(t.kids); // an element shown twice is shown once: the second one's words stay in the line
			continue;
		}
		seen[it->value] = true;
		if (t.kind == TNode::ELEMENT && !p_source.opaque.has(t.index)) {
			_assign_texts(p_dom, elements[it->value], p_source, t.kids, r_texts, r_orders);
		}
		shown_order.push_back(elements[it->value]);
		current = (int)shown_order.size();
	}
	{
		bool reordered = false;
		for (uint32_t i = 0; i < shown_order.size(); i++) {
			reordered = reordered || shown_order[i] != elements[i + 1];
		}
		if (reordered) {
			// The elements the translation left out follow (their text is empty), in the order they have.
			for (uint32_t i = 1; i < elements.size(); i++) {
				if (!seen[i]) {
					shown_order.push_back(elements[i]);
				}
			}
			r_orders[p_container] = shown_order;
		}
	}
	for (int i = 1; i < (int)elements.size(); i++) {
		const int *idx = nullptr;
		for (const KeyValue<int, int> &kv : position_of) {
			if (kv.value == i) {
				idx = &kv.key;
			}
		}
		if (!seen[i] && idx && !p_source.opaque.has(*idx)) {
			_hide_texts(p_dom, elements[i], r_texts); // the translation left the element out
		}
	}
	for (int i = 0; i < (int)slot_node.size(); i++) {
		if (slot_node[i] != INVALID_NODE) {
			r_texts[slot_node[i]] = slot_text[i];
			continue;
		}
		if (slot_text[i].is_empty()) {
			continue;
		}
		// No text node where the translation has words: they go in the nearest one, the one before it, else the one after.
		int target = -1;
		for (int j = i - 1; j >= 0 && target < 0; j--) {
			if (slot_node[j] != INVALID_NODE) {
				target = j;
			}
		}
		const bool before = target >= 0;
		for (int j = i + 1; j < (int)slot_node.size() && target < 0; j++) {
			if (slot_node[j] != INVALID_NODE) {
				target = j;
			}
		}
		if (target >= 0) {
			String &dst = r_texts[slot_node[target]];
			dst = before ? dst + slot_text[i] : slot_text[i] + dst;
		}
	}
	for (NodeId e : extra) {
		r_texts[e] = String();
	}
}

} // namespace

String ViewLocalization::paragraph_message_of(const Dom &p_dom, NodeId p_element) {
	if (p_element == INVALID_NODE || p_dom.get(p_element).type != NODE_ELEMENT) {
		return String();
	}
	static const StringName pre("pre"), listing("listing"), xmp("xmp"), script_tag("script"), style_tag("style"), textarea_tag("textarea"), template_tag("template");
	const StringName &tag = p_dom.get(p_element).tag;
	if (tag == pre || tag == listing || tag == xmp || tag == script_tag || tag == style_tag || tag == textarea_tag || tag == template_tag || _is_phrasing_tag(tag) || _is_atomic_tag(tag)) {
		return String();
	}
	ParagraphSource src(p_dom);
	src.walk(p_element);
	if (src.disqualified || src.counter < 1 || !src.has_text) {
		return String();
	}
	String m = src.message;
	while (m.ends_with(" ")) {
		m = m.substr(0, m.length() - 1);
	}
	return m;
}

NodeId ViewLocalization::_paragraph_root(const Dom &p_dom, NodeId p_text_node) const {
	NodeId p = p_dom.get(p_text_node).parent;
	while (p != INVALID_NODE && p_dom.get(p).type == NODE_ELEMENT && _is_phrasing_tag(p_dom.get(p).tag)) {
		p = p_dom.get(p).parent;
	}
	return p != INVALID_NODE && p_dom.get(p).type == NODE_ELEMENT ? p : INVALID_NODE;
}

// Whether the view's domain has anything to translate with. Most projects have no translations, and then no text needs looking up.
static bool _domain_translates(const HtmlView *p_view) {
	const Ref<TranslationDomain> domain = TranslationServer::get_singleton()->get_or_add_domain(p_view->get_translation_domain());
	return domain.is_valid() && domain->can_change_messages();
}

// What the message of a paragraph is made of: its nodes (by id, so that a text replaced by another with the same words is not the text the
// map names), their words, which elements are what the message calls opaque, and the paragraph's own key. A change anywhere else on the page
// is not in it. Settings of the ancestors (translate, data-tr-context) are not either: they move the localisation generation.
static uint64_t _hash_paragraph_node(const Dom &p_dom, NodeId p_container, uint64_t p_hash) {
	static const StringName bind_text("bind:text");
	for (NodeId c = p_dom.get(p_container).first_child; c != INVALID_NODE; c = p_dom.get(c).next_sibling) {
		const HtmlUI::Node &n = p_dom.get(c);
		if (n.internal) {
			continue;
		}
		p_hash = (p_hash ^ (uint64_t)c) * 0x9E3779B97F4A7C15ull;
		p_hash ^= p_hash >> 29;
		if (n.type == NODE_TEXT) {
			p_hash = (p_hash ^ n.text.hash64()) * 0x9E3779B97F4A7C15ull;
		} else if (n.type == NODE_ELEMENT) {
			p_hash = (p_hash ^ (uint64_t)n.tag.hash() ^ (p_dom.has_attribute(c, bind_text) ? 0x100000000ull : 0)) * 0x9E3779B97F4A7C15ull;
			p_hash = _hash_paragraph_node(p_dom, c, p_hash);
			p_hash = (p_hash ^ 0xC10Eull) * 0x9E3779B97F4A7C15ull;
		}
		p_hash ^= p_hash >> 31;
	}
	return p_hash;
}

uint64_t ViewLocalization::_paragraph_signature(const Dom &p_dom, NodeId p_root) {
	static const StringName key_name("data-tr");
	uint64_t h = _hash_paragraph_node(p_dom, p_root, 0xCBF29CE484222325ull);
	if (const String *key = p_dom.get_attribute(p_root, key_name)) {
		h = (h ^ key->hash64()) * 0x9E3779B97F4A7C15ull;
	}
	return h;
}

const ViewLocalization::Paragraph *ViewLocalization::_paragraph(const Dom &p_dom, NodeId p_root) {
	static const StringName key_name("data-tr");
	if (!_domain_translates(view)) {
		return nullptr;
	}
	Paragraph &para = paragraphs[p_root];
	if (para.version == p_dom.get_version() + 1 && para.generation == p_dom.get_localization_generation()) {
		return &para;
	}
	// Something on the page changed: this paragraph is made again only if something in it did.
	const uint64_t signature = _paragraph_signature(p_dom, p_root);
	if (para.version != 0 && para.generation == p_dom.get_localization_generation() && para.signature == signature) {
		para.version = p_dom.get_version() + 1;
		return &para;
	}
	para.signature = signature;
	text_work().paragraph_recomputes++;
	para.version = p_dom.get_version() + 1; // (0 is "never computed")
	para.generation = p_dom.get_localization_generation();
	para.translated = false;
	para.texts.clear();
	const Settings settings = _settings_of(p_dom, p_root);
	if (!settings.enabled) {
		return &para;
	}
	const String message = paragraph_message_of(p_dom, p_root);
	if (message.is_empty()) {
		return &para;
	}
	String msgid = message;
	bool keyed = false;
	if (const String *key = p_dom.get_attribute(p_root, key_name)) {
		const String k = key->strip_edges();
		if (!k.is_empty()) {
			msgid = k;
			keyed = true;
		}
	}
	Ref<TranslationDomain> domain = TranslationServer::get_singleton()->get_or_add_domain(view->get_translation_domain());
	if (domain.is_null()) {
		return &para;
	}
	const StringName context = settings.has_context ? StringName(settings.context) : StringName();
	String translated = String(domain->translate(StringName(msgid), context));
	const bool pseudo = domain->is_pseudolocalization_enabled();
	if (translated == msgid || (keyed && pseudo && translated == String(domain->pseudolocalize(StringName(msgid))))) {
		if (!keyed || !pseudo) {
			return &para; // no translation of the whole: each text node on its own
		}
		translated = String(domain->pseudolocalize(StringName(message)));
	}
	ParagraphSource src(p_dom);
	src.walk(p_root);
	Vector<TNode> tree;
	int pos = 0;
	if (!_parse_message(translated, pos, 0, tree)) {
		WARN_PRINT_ONCE(vformat("html_ui: the translation of the paragraph \"%s\" does not nest its [n]...[/n] markers; each text node is translated on its own.", message.left(60)));
		return &para;
	}
	para.orders.clear();
	_assign_texts(p_dom, p_root, src, tree, para.texts, para.orders);
	para.translated = true;
	return &para;
}

bool ViewLocalization::localize_order(const Dom &p_dom, NodeId p_container, LocalVector<NodeId> &r_elements) {
	if (!view || !TranslationServer::get_singleton() || !view->can_auto_translate() || p_dom.get(p_container).type != NODE_ELEMENT) {
		return false;
	}
	NodeId root = p_container;
	while (root != INVALID_NODE && p_dom.get(root).type == NODE_ELEMENT && _is_phrasing_tag(p_dom.get(root).tag)) {
		root = p_dom.get(root).parent;
	}
	if (root == INVALID_NODE || p_dom.get(root).type != NODE_ELEMENT) {
		return false;
	}
	const Paragraph *para = _paragraph(p_dom, root);
	if (!para || !para->translated) {
		return false;
	}
	const LocalVector<NodeId> *order = para->orders.getptr(p_container);
	if (!order) {
		return false;
	}
	r_elements = *order;
	return true;
}

// ---------------------------------------------------------------------------------------------------------------------
// TextLocalizer

void ViewLocalization::init(HtmlView *p_view) {
	view = p_view;
	paragraphs.clear();
}

bool ViewLocalization::localize_text(const Dom &p_dom, NodeId p_text_node, String &r_out, bool &r_paragraph) {
	static const StringName script_tag("script"), style_tag("style"), textarea_tag("textarea"), template_tag("template");
	static const StringName key_name("data-tr"), plural_name("data-tr-plural"), n_name("data-tr-n"), bind_text("bind:text");
	if (!view || !TranslationServer::get_singleton() || !view->can_auto_translate()) {
		return false;
	}
	const Node &tn = p_dom.get(p_text_node);
	const NodeId parent = tn.parent;
	if (parent == INVALID_NODE || p_dom.get(parent).type != NODE_ELEMENT) {
		return false;
	}
	const Node &pn = p_dom.get(parent);
	if (pn.tag == script_tag || pn.tag == style_tag || pn.tag == textarea_tag || pn.tag == template_tag) {
		return false;
	}
	if (!_domain_translates(view) && !p_dom.has_attribute(parent, plural_name)) {
		return false; // (a plural fills in its count even in the page's own language)
	}
	const Settings settings = _settings_of(p_dom, parent);
	if (!settings.enabled) {
		return false;
	}
	if ((p_dom.has_attribute(parent, bind_text) || p_dom.has_attribute(parent, SNAME("bind:html")) || view->get_bindings().is_interpolated(p_text_node, StringName())) && !settings.explicit_yes) {
		return false; // binding: what a binding writes is not a message
	}

	// A paragraph of mixed content is translated as one message first.
	if (const NodeId root = _paragraph_root(p_dom, p_text_node); root != INVALID_NODE) {
		r_paragraph = p_dom.get(root).first_child != p_dom.get(root).last_child; // (with company, what is shown for this text depends on the paragraph it is in, translated or not)
		if (const Paragraph *para = _paragraph(p_dom, root); para && para->translated) {
			if (const String *t = para->texts.getptr(p_text_node)) {
				r_out = *t;
				r_paragraph = true;
				return true;
			}
		}
	}

	// The text and the white space around it, which is put back as it was.
	const String &source = tn.text;
	int a = 0, b = source.length();
	const bool preformatted = _is_preformatted(p_dom, parent);
	if (!preformatted) {
		while (a < b && _ws(source[a])) {
			a++;
		}
		while (b > a && _ws(source[b - 1])) {
			b--;
		}
	}
	if (a >= b) {
		return false;
	}
	const String lead = source.substr(0, a), trail = source.substr(b);
	const String core = preformatted ? source.substr(a, b - a) : message_of(source.substr(a, b - a));

	// A key names the message when the element's text is this one node.
	String msgid = core;
	bool keyed = false;
	if (const String *key = p_dom.get_attribute(parent, key_name)) {
		const String k = key->strip_edges();
		if (!k.is_empty() && pn.first_child == p_text_node && pn.last_child == p_text_node) {
			msgid = k;
			keyed = true;
		}
	}
	const StringName context = settings.has_context ? StringName(settings.context) : StringName();
	TranslationServer *ts = TranslationServer::get_singleton();
	Ref<TranslationDomain> domain = ts->get_or_add_domain(view->get_translation_domain());
	if (domain.is_null()) {
		return false;
	}
	const bool pseudo = domain->is_pseudolocalization_enabled();

	String result;
	const String *plural = p_dom.get_attribute(parent, plural_name);
	if (plural && !plural->strip_edges().is_empty()) {
		int n = 1;
		if (const String *nv = p_dom.get_attribute(parent, n_name)) {
			n = (int)nv->strip_edges().to_float();
		}
		result = _fill_count(String(domain->translate_plural(StringName(msgid), StringName(plural->strip_edges()), n, context)), n);
	} else {
		if (!keyed && !_has_letter(core)) {
			return false;
		}
		const String translated = String(domain->translate(StringName(msgid), context));
		if (keyed) {
			// A key that has no translation shows the page's own text (which pseudolocalisation still reaches).
			const bool missing = translated == msgid || (pseudo && translated == String(domain->pseudolocalize(StringName(msgid))));
			if (missing) {
				if (!pseudo) {
					return false;
				}
				result = String(domain->pseudolocalize(StringName(core)));
			} else {
				result = translated;
			}
		} else {
			if (translated == core) {
				return false;
			}
			result = translated;
		}
	}
	r_out = lead + result + trail;
	return true;
}

bool ViewLocalization::localize_attribute(const Dom &p_dom, NodeId p_element, const StringName &p_name, const String &p_source, String &r_out) {
	static const StringName placeholder("placeholder"), title("title"), alt("alt"), aria_label("aria-label"), aria_description("aria-description");
	static const StringName aria_placeholder("aria-placeholder"), value("value"), label("label"), type("type");
	static const StringName input_tag("input"), option_tag("option"), optgroup_tag("optgroup");
	if (!view || !TranslationServer::get_singleton() || !view->can_auto_translate()) {
		return false;
	}
	const Node &en = p_dom.get(p_element);
	bool translatable = p_name == placeholder || p_name == title || p_name == alt || p_name == aria_label || p_name == aria_description || p_name == aria_placeholder;
	if (!translatable && p_name == value && en.tag == input_tag) {
		const String *t = p_dom.get_attribute(p_element, type);
		const String ty = t ? t->strip_edges().to_lower() : String();
		translatable = ty == "button" || ty == "submit" || ty == "reset";
	}
	if (!translatable && p_name == label && (en.tag == option_tag || en.tag == optgroup_tag)) {
		translatable = true;
	}
	if (!translatable) {
		return false;
	}
	const Settings settings = _settings_of(p_dom, p_element);
	if (!settings.enabled) {
		return false;
	}
	if ((p_dom.has_attribute(p_element, StringName("bind:attr." + String(p_name))) || view->get_bindings().is_interpolated(p_element, p_name)) && !settings.explicit_yes) {
		return false;
	}
	const String msg = message_of(p_source);
	if (!_has_letter(msg)) {
		return false;
	}
	Ref<TranslationDomain> domain = TranslationServer::get_singleton()->get_or_add_domain(view->get_translation_domain());
	if (domain.is_null()) {
		return false;
	}
	const String translated = String(domain->translate(StringName(msg), settings.has_context ? StringName(settings.context) : StringName()));
	if (translated == msg) {
		return false;
	}
	r_out = translated;
	return true;
}

// ---------------------------------------------------------------------------------------------------------------------
// The root element and a locale change

void ViewLocalization::apply_root_attributes(Dom &p_dom) {
	const NodeId root = p_dom.get_document_element();
	if (root == INVALID_NODE) {
		return;
	}
	if (auto_lang) {
		const String tag = locale_to_language_tag(get_locale());
		if (!tag.is_empty()) {
			p_dom.set_attribute(root, SNAME("lang"), tag);
		}
	}
	if (auto_direction) {
		// The author's own `dir` on <html> (in the page source) stays. What this sets is remembered, so a later locale takes it back.
		static const StringName dir("dir");
		if (!p_dom.has_attribute(root, dir) || applied_dir) {
			if (is_locale_right_to_left()) {
				p_dom.set_attribute(root, dir, "rtl");
				applied_dir = true;
			} else if (applied_dir) {
				p_dom.remove_attribute(root, dir);
				applied_dir = false;
			}
		}
	}
}

void ViewLocalization::invalidate_all(Dom &p_dom) {
	paragraphs.clear();
	p_dom.bump_localization();
	p_dom.mark_all_dirty(DIRTY_LAYOUT | DIRTY_PAINT);
}
