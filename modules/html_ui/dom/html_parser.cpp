/**************************************************************************/
/*  html_parser.cpp                                                       */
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

#include "html_parser.h"

#include "core/error/error_macros.h"
#include "core/templates/hash_map.h"
#include "core/templates/local_vector.h"
#include "core/variant/variant.h"

// lexbor's headers carry their own extern "C"; LEXBOR_STATIC is defined for the module (lexbor.SCsub).
// lexbor's C headers name a function and a struct alike (lexbor_hash_insert), which -Wshadow reports in C++.
#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wshadow"
#endif
#include "lexbor/dom/interfaces/attr.h"
#include "lexbor/dom/interfaces/character_data.h"
#include "lexbor/dom/interfaces/element.h"
#include "lexbor/html/html.h"
#include "lexbor/html/interfaces/template_element.h"
#include "lexbor/html/source_spans.h"
#include "lexbor/html/tokenizer/error.h"
#include "lexbor/html/tree/error.h"
#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC diagnostic pop
#endif

namespace HtmlUI {

namespace {

// ---- The token callback: what the tree builder cannot tell us ----
//
// lexbor's tree builder (patched, thirdparty/lexbor/patches) records the input pointers a node came from. It does not
// know which end tag closed which element, nor, for text it inserts later (table text), which tokens made it. This
// wrapper sits between the tokenizer and the tree builder for that.

struct ParseState {
	lxb_html_source_spans_t spans; // Must stay first: lxb_dom_document_t::user points here.
	lxb_html_tokenizer_token_f original_callback = nullptr;
	void *original_ctx = nullptr;
	lxb_html_tree_t *tree = nullptr;

	// The run of consecutive text tokens seen last: text inserted while a later, non-text token is processed (the
	// "in table text" flush) came from it.
	const lxb_char_t *run_begin = nullptr;
	const lxb_char_t *run_end = nullptr;
	bool previous_was_text = false;

	LocalVector<lxb_dom_node_t *> stack_snapshot;
};

static bool _node_in_open_elements(lxb_html_tree_t *p_tree, const lxb_dom_node_t *p_node) {
	lexbor_array_t *open = p_tree->open_elements;
	for (size_t i = 0; i < open->length; i++) {
		if (open->list[i] == p_node) {
			return true;
		}
	}
	return false;
}

static lxb_html_token_t *_token_callback(lxb_html_tokenizer_t *p_tokenizer, lxb_html_token_t *p_token, void *p_ctx) {
	ParseState *s = static_cast<ParseState *>(p_ctx);

	// The token is recycled by the tree builder: read what is needed first.
	const lxb_tag_id_t tag_id = p_token->tag_id;
	const lxb_char_t *begin = p_token->begin;
	const lxb_char_t *end = p_token->end;
	const bool is_text = tag_id == LXB_TAG__TEXT;
	const bool is_end_tag = tag_id > LXB_TAG__EM_DOCTYPE && (p_token->type & LXB_HTML_TOKEN_TYPE_CLOSE);

	if (is_text) {
		if (!s->previous_was_text) {
			s->run_begin = begin;
		}
		s->run_end = end;
		s->previous_was_text = true;
		s->spans.text_begin = begin;
		s->spans.text_end = end;
	} else {
		s->previous_was_text = false;
		s->spans.text_begin = s->run_begin;
		s->spans.text_end = s->run_end;
	}

	if (is_end_tag) {
		lexbor_array_t *open = s->tree->open_elements;
		s->stack_snapshot.clear();
		for (size_t i = 0; i < open->length; i++) {
			s->stack_snapshot.push_back(static_cast<lxb_dom_node_t *>(open->list[i]));
		}
	}

	lxb_html_token_t *result = s->original_callback(p_tokenizer, p_token, s->original_ctx);

	if (is_end_tag && begin) {
		lexbor_array_t *open = s->tree->open_elements;
		const size_t before = s->stack_snapshot.size();
		size_t first_difference = 0;
		while (first_difference < before && first_difference < open->length && s->stack_snapshot[first_difference] == open->list[first_difference]) {
			first_difference++;
		}
		// The element this end tag closed is the first popped (or removed, by the adoption agency) one of that name.
		lxb_dom_node_t *closed = nullptr;
		for (size_t i = first_difference; i < before; i++) {
			lxb_dom_node_t *candidate = s->stack_snapshot[i];
			if (candidate->local_name == tag_id && candidate->ns == LXB_NS_HTML && !_node_in_open_elements(s->tree, candidate)) {
				closed = candidate;
				break;
			}
		}
		// </body> and </html> close nothing on the stack, but they end those elements' source text.
		if (!closed && (tag_id == LXB_TAG_BODY || tag_id == LXB_TAG_HTML)) {
			for (size_t i = before; i > 0; i--) {
				lxb_dom_node_t *candidate = s->stack_snapshot[i - 1];
				if (candidate->local_name == tag_id && candidate->ns == LXB_NS_HTML && !candidate->src_aux_begin) {
					closed = candidate;
					break;
				}
			}
		}
		if (closed && !closed->src_aux_begin) {
			closed->src_aux_begin = begin;
			closed->src_aux_end = end;
		}
	}
	return result;
}

// ---- Source scanning (positions are UTF-8 byte offsets until the very end) ----

static _FORCE_INLINE_ bool _is_html_space(lxb_char_t p_c) {
	return p_c == ' ' || p_c == '\t' || p_c == '\n' || p_c == '\f' || p_c == '\r';
}

// Offset just past the '>' that closes the tag whose name ends at p_from, walking its attributes the way the tokenizer does.
static size_t _scan_tag_end(const lxb_char_t *p_src, size_t p_len, size_t p_from) {
	size_t i = p_from;
	while (i < p_len) {
		while (i < p_len && (_is_html_space(p_src[i]) || p_src[i] == '/')) {
			i++;
		}
		if (i >= p_len) {
			break;
		}
		if (p_src[i] == '>') {
			return i + 1;
		}
		// Attribute name (a leading '=' belongs to it).
		i++;
		while (i < p_len && !_is_html_space(p_src[i]) && p_src[i] != '/' && p_src[i] != '>' && p_src[i] != '=') {
			i++;
		}
		while (i < p_len && _is_html_space(p_src[i])) {
			i++;
		}
		if (i < p_len && p_src[i] == '=') {
			i++;
			while (i < p_len && _is_html_space(p_src[i])) {
				i++;
			}
			if (i < p_len && (p_src[i] == '"' || p_src[i] == '\'')) {
				const lxb_char_t quote = p_src[i++];
				while (i < p_len && p_src[i] != quote) {
					i++;
				}
				if (i < p_len) {
					i++;
				}
			} else {
				while (i < p_len && !_is_html_space(p_src[i]) && p_src[i] != '>') {
					i++;
				}
			}
		}
	}
	return p_len;
}

// Offset just past the end of the comment that starts at p_start ("<!--" or a bogus comment "<!x>" / "<?x>").
static size_t _scan_comment_end(const lxb_char_t *p_src, size_t p_len, size_t p_start) {
	if (p_start + 4 <= p_len && p_src[p_start] == '<' && p_src[p_start + 1] == '!' && p_src[p_start + 2] == '-' && p_src[p_start + 3] == '-') {
		size_t i = p_start + 4;
		// <!--> and <!---> are complete comments.
		if (i < p_len && p_src[i] == '>') {
			return i + 1;
		}
		if (i + 1 < p_len && p_src[i] == '-' && p_src[i + 1] == '>') {
			return i + 2;
		}
		for (; i + 2 < p_len; i++) {
			if (p_src[i] == '-' && p_src[i + 1] == '-') {
				if (p_src[i + 2] == '>') {
					return i + 3;
				}
				if (p_src[i + 2] == '!' && i + 3 < p_len && p_src[i + 3] == '>') {
					return i + 4;
				}
			}
		}
		return p_len;
	}
	for (size_t i = p_start; i < p_len; i++) {
		if (p_src[i] == '>') {
			return i + 1;
		}
	}
	return p_len;
}

// ---- lexbor tree to Dom ----

struct Converter {
	Dom &dom;
	const lxb_char_t *base;
	size_t length;
	bool ascii = true;
	Vector<int32_t> byte_to_cp; // Only when the source is not plain ASCII.
	// Limits (Dom::set_limits): nodes past them are left out, and the caller says so once.
	int32_t base_depth = 0; // Levels above the first node converted.
	int32_t skipped_too_many = 0;
	int32_t skipped_too_deep = 0;
	// What lexbor's ids stand for, made once per parse: an element's tag and an attribute's name are interned (a String, a lock, a look-up) on
	// their first sight in the page and by a table look-up after that.
	HashMap<uint64_t, StringName> tag_names;
	HashMap<uint64_t, StringName> attribute_names;

	Converter(Dom &p_dom, const lxb_char_t *p_base, size_t p_length) :
			dom(p_dom), base(p_base), length(p_length) {
		for (size_t i = 0; i < length; i++) {
			if (base[i] >= 0x80) {
				ascii = false;
				break;
			}
		}
		if (!ascii) {
			byte_to_cp.resize(length + 1);
			int32_t *w = byte_to_cp.ptrw();
			int32_t count = 0;
			for (size_t i = 0; i < length; i++) {
				w[i] = count;
				if ((base[i] & 0xC0) != 0x80) {
					count++;
				}
			}
			w[length] = count;
		}
	}

	_FORCE_INLINE_ bool in_buffer(const lxb_char_t *p_ptr) const { return p_ptr && p_ptr >= base && p_ptr <= base + length; }
	_FORCE_INLINE_ size_t offset_of(const lxb_char_t *p_ptr) const { return p_ptr - base; }
	_FORCE_INLINE_ int32_t cp(size_t p_byte) const { return ascii ? (int32_t)p_byte : byte_to_cp[p_byte]; }
	SourceSpan span_of(size_t p_begin, size_t p_end) const {
		SourceSpan s;
		s.begin = cp(p_begin);
		s.end = cp(p_end);
		return s;
	}

	static String to_string(const lxb_char_t *p_data, size_t p_length) {
		return p_data ? String::utf8(reinterpret_cast<const char *>(p_data), p_length) : String();
	}

	// The text of the white space between tags, which is one of a handful of strings in a page indented by hand ("\n\t\t"): the nodes
	// of equal white space share one buffer (a String copy shares), where each held a block of its own (task 693).
	LocalVector<String> blank_texts;

	String text_string(const lxb_char_t *p_data, size_t p_length) {
		if (!p_data || p_length == 0 || p_length > 64) {
			return to_string(p_data, p_length);
		}
		for (size_t i = 0; i < p_length; i++) {
			const lxb_char_t c = p_data[i];
			if (c != ' ' && c != '\t' && c != '\n' && c != '\r' && c != '\f') {
				return to_string(p_data, p_length);
			}
		}
		for (const String &known : blank_texts) {
			if ((size_t)known.length() != p_length) {
				continue;
			}
			const char32_t *k = known.ptr();
			size_t i = 0;
			while (i < p_length && k[i] == (char32_t)p_data[i]) {
				i++;
			}
			if (i == p_length) {
				return known;
			}
		}
		String made = to_string(p_data, p_length);
		if (blank_texts.size() < 32) {
			blank_texts.push_back(made);
		}
		return made;
	}

	struct Frame {
		lxb_dom_node_t *iterator = nullptr; // The next lexbor child to convert.
		lxb_dom_node_t *lexbor_node = nullptr; // The element the frame is the children of; null for the base frame.
		NodeId dom_node = INVALID_NODE;
		int32_t extent = -1; // End of the last source text any descendant covers.
		SourceSpan start_tag;
		size_t end_tag_end = 0; // Byte offset just past the end tag, 0 for none.
	};

	NodeId make_element(lxb_dom_node_t *p_node, SourceSpan &r_start_tag, size_t &r_end_tag_end) {
		lxb_dom_element_t *element = lxb_dom_interface_element(p_node);
		size_t name_length = 0;
		const lxb_char_t *name = lxb_dom_element_local_name(element, &name_length);
		const StringName *known_tag = tag_names.getptr((uint64_t)p_node->local_name);
		if (!known_tag) {
			known_tag = &tag_names.insert((uint64_t)p_node->local_name, StringName(to_string(name, name_length)))->value;
		}
		const NodeId id = dom.create_element(*known_tag);

		// Attributes: the tree builder dropped duplicates and left them in source order.
		uint32_t attribute_count = 0;
		for (lxb_dom_attr_t *a = element->first_attr; a; a = a->next) {
			attribute_count++;
		}
		if (attribute_count > 0) {
			dom.get_mut(id).attributes.reserve(attribute_count);
		}
		for (lxb_dom_attr_t *a = element->first_attr; a; a = a->next) {
			size_t attr_name_length = 0;
			const lxb_char_t *attr_name = lxb_dom_attr_qualified_name(a, &attr_name_length);
			size_t value_length = 0;
			const lxb_char_t *value = lxb_dom_attr_value(a, &value_length);

			Attribute attribute;
			if (attr_name_length >= 5 && memcmp(attr_name, "bind:", 5) == 0) {
				String name_text = to_string(attr_name, attr_name_length);
				if ((name_text.begins_with("bind:class.") || name_text.begins_with("bind:style.--")) && in_buffer(a->node.src_begin) && offset_of(a->node.src_begin) + attr_name_length <= length) {
					name_text = to_string(a->node.src_begin, attr_name_length); // the tokenizer lower-cased it; a class name and a custom property name keep their case
				}
				attribute.name = StringName(normalize_attribute_name(name_text));
			} else {
				// (The id of the name lexbor wrote it by: the qualified one, or the local one when the attribute has no prefix.)
				const uint64_t name_id = a->qualified_name != 0 ? (uint64_t)a->qualified_name : (uint64_t)a->node.local_name;
				const StringName *known = attribute_names.getptr(name_id);
				if (!known) {
					known = &attribute_names.insert(name_id, StringName(normalize_attribute_name(to_string(attr_name, attr_name_length))))->value;
				}
				attribute.name = *known;
			}
			attribute.value = to_string(value, value_length);
			SourceSpan attribute_span;
			SourceSpan attribute_value_span;
			if (in_buffer(a->node.src_begin) && in_buffer(a->node.src_end)) {
				const size_t name_begin = offset_of(a->node.src_begin);
				size_t attr_end = offset_of(a->node.src_end);
				if (in_buffer(a->node.src_aux_begin) && in_buffer(a->node.src_aux_end)) {
					const size_t value_begin = offset_of(a->node.src_aux_begin);
					const size_t value_end = offset_of(a->node.src_aux_end);
					attribute_value_span = span_of(value_begin, value_end);
					attr_end = value_end;
					// The closing quote is part of `name="value"` but not of the value.
					if (value_begin > 0 && (base[value_begin - 1] == '"' || base[value_begin - 1] == '\'') && value_end < length && base[value_end] == base[value_begin - 1]) {
						attr_end = value_end + 1;
					}
				}
				attribute_span = span_of(name_begin, attr_end);
			}
			dom.get_mut(id).attributes.push_back(std::move(attribute));
			if (attribute_span.is_valid() || attribute_value_span.is_valid()) {
				dom.set_attribute_spans(id, dom.get(id).attributes.size() - 1, attribute_span, attribute_value_span);
			}
		}
		dom.refresh_attribute_caches(id);

		r_start_tag = SourceSpan();
		r_end_tag_end = 0;
		if (in_buffer(p_node->src_begin) && in_buffer(p_node->src_end)) {
			size_t tag_begin = offset_of(p_node->src_begin);
			// '<' (and for the </br> turned into <br>, '</').
			tag_begin = tag_begin > 0 ? tag_begin - 1 : 0;
			if (tag_begin > 0 && base[tag_begin] == '/') {
				tag_begin--;
			}
			const size_t tag_end = _scan_tag_end(base, length, offset_of(p_node->src_end));
			r_start_tag = span_of(tag_begin, tag_end);
		}
		if (in_buffer(p_node->src_aux_begin) && in_buffer(p_node->src_aux_end)) {
			r_end_tag_end = _scan_tag_end(base, length, offset_of(p_node->src_aux_end));
		}

		dom.set_start_tag_span(id, r_start_tag);
		return id;
	}

	NodeId make_text(lxb_dom_node_t *p_node, int32_t &r_end) {
		lxb_dom_character_data_t *data = lxb_dom_interface_character_data(p_node);
		const NodeId id = dom.create_text(text_string(data->data.data, data->data.length));
		r_end = -1;
		if (in_buffer(p_node->src_begin) && in_buffer(p_node->src_end)) {
			const SourceSpan s = span_of(offset_of(p_node->src_begin), offset_of(p_node->src_end));
			dom.set_span(id, s);
			r_end = s.end;
		}
		return id;
	}

	NodeId make_comment(lxb_dom_node_t *p_node, int32_t &r_end) {
		lxb_dom_character_data_t *data = lxb_dom_interface_character_data(p_node);
		const NodeId id = dom.create_comment(to_string(data->data.data, data->data.length));
		r_end = -1;
		if (in_buffer(p_node->src_begin) && in_buffer(p_node->src_end)) {
			// The token covers the comment's data (and for a bogus comment, from its first character). Find the markup around it.
			size_t begin = offset_of(p_node->src_begin);
			size_t start = begin;
			if (begin >= 4 && base[begin - 4] == '<' && base[begin - 3] == '!' && base[begin - 2] == '-' && base[begin - 1] == '-') {
				start = begin - 4;
			} else {
				while (start > 0 && base[start] != '<') {
					start--;
				}
			}
			const size_t end = _scan_comment_end(base, length, start);
			const SourceSpan s = span_of(start, end);
			dom.set_span(id, s);
			r_end = s.end;
		}
		return id;
	}

	void finish_element(const Frame &p_frame, int32_t &r_extent) {
		SourceSpan span;
		int32_t end = p_frame.extent;
		if (p_frame.end_tag_end) {
			end = cp(p_frame.end_tag_end);
		}
		if (p_frame.start_tag.is_valid()) {
			if (end < p_frame.start_tag.end) {
				end = p_frame.start_tag.end;
			}
			span.begin = p_frame.start_tag.begin;
			span.end = end;
			dom.set_span(p_frame.dom_node, span);
		}
		r_extent = end;
	}

	// Converts the siblings from p_first on and everything below them; they become children of p_dom_parent, or are
	// collected in r_top (detached) when it is INVALID_NODE.
	void convert(lxb_dom_node_t *p_first, NodeId p_dom_parent, Vector<NodeId> *r_top) {
		LocalVector<Frame> stack;
		Frame base_frame;
		base_frame.iterator = p_first;
		base_frame.dom_node = p_dom_parent;
		stack.push_back(base_frame);

		while (!stack.is_empty()) {
			const uint32_t top = stack.size() - 1;
			if (!stack[top].iterator) {
				const Frame done = stack[top];
				stack.resize(top);
				if (done.lexbor_node) {
					int32_t extent = -1;
					finish_element(done, extent);
					if (!stack.is_empty() && extent > stack[stack.size() - 1].extent) {
						stack[stack.size() - 1].extent = extent;
					}
				}
				continue;
			}

			lxb_dom_node_t *node = stack[top].iterator;
			stack[top].iterator = node->next;
			const NodeId parent = stack[top].dom_node;
			if (dom.is_full()) {
				skipped_too_many++;
				continue; // Nothing below it either: the node is not made, so the frame is never pushed.
			}
			if ((int64_t)base_depth + (int64_t)stack.size() > dom.get_max_depth()) {
				skipped_too_deep++;
				continue;
			}

			NodeId id = INVALID_NODE;
			int32_t leaf_end = -1;
			Frame child;
			switch (node->type) {
				case LXB_DOM_NODE_TYPE_ELEMENT: {
					id = make_element(node, child.start_tag, child.end_tag_end);
					child.dom_node = id;
					child.lexbor_node = node;
					if (node->local_name == LXB_TAG_TEMPLATE && node->ns == LXB_NS_HTML) {
						lxb_dom_document_fragment_t *content = lxb_html_interface_template(node)->content;
						child.iterator = content ? lxb_dom_interface_node(content)->first_child : nullptr;
					} else {
						child.iterator = node->first_child;
					}
				} break;
				case LXB_DOM_NODE_TYPE_TEXT:
				case LXB_DOM_NODE_TYPE_CDATA_SECTION: {
					id = make_text(node, leaf_end);
				} break;
				case LXB_DOM_NODE_TYPE_COMMENT: {
					id = make_comment(node, leaf_end);
				} break;
				default:
					break; // Doctype, processing instruction: no Dom node.
			}
			if (id == INVALID_NODE) {
				continue;
			}
			if (parent != INVALID_NODE) {
				dom.append_child(parent, id);
			} else if (stack.size() == 1) {
				r_top->push_back(id);
			} else {
				// A frame below the base one always has an element as dom_node.
				dom.append_child(stack[top].dom_node, id);
			}
			if (child.lexbor_node) {
				stack.push_back(child);
			} else if (leaf_end > stack[top].extent) {
				stack[top].extent = leaf_end;
			}
		}
	}
};

static void _report_skipped(const Converter &p_converter, Vector<String> *r_errors) {
	if (p_converter.skipped_too_many > 0) {
		const String message = vformat("The page has more than %d nodes (html_ui/limits/max_dom_nodes); %d more were left out. Raise the limit, or show less at once (a list that shows a page of rows at a time).", p_converter.dom.get_max_nodes(), p_converter.skipped_too_many);
		if (r_errors) {
			r_errors->push_back("1:1: " + message); // HtmlView::load_html_string() tells it, with the page's file
		} else {
			WARN_PRINT(message);
		}
	}
	if (p_converter.skipped_too_deep > 0) {
		const String message = vformat("The page nests deeper than %d levels (html_ui/limits/max_dom_depth); %d nodes below that were left out. Raise the limit, or flatten the markup.", p_converter.dom.get_max_depth(), p_converter.skipped_too_deep);
		if (r_errors) {
			r_errors->push_back("1:1: " + message);
		} else {
			WARN_PRINT(message);
		}
	}
}

// ---- Errors ----

struct LineIndex {
	Vector<int32_t> starts; // Code point offset of each line's first character.
	const String &source;

	LineIndex(const String &p_source) :
			source(p_source) {
		starts.push_back(0);
		const int length = p_source.length();
		for (int i = 0; i < length; i++) {
			const char32_t c = p_source[i];
			if (c == '\n' || (c == '\r' && (i + 1 >= length || p_source[i + 1] != '\n'))) {
				starts.push_back(i + 1);
			}
		}
	}

	String position(int32_t p_cp) const {
		int lo = 0, hi = starts.size() - 1;
		while (lo < hi) {
			const int mid = (lo + hi + 1) / 2;
			if (starts[mid] <= p_cp) {
				lo = mid;
			} else {
				hi = mid - 1;
			}
		}
		return vformat("%d:%d", lo + 1, p_cp - starts[lo] + 1);
	}
};

static void _collect_errors(lxb_html_parser_t *p_parser, const Converter &p_converter, const String &p_source, Vector<String> &r_errors) {
	LineIndex lines(p_source);
	const int max_errors = 500;

	lexbor_array_obj_t *tokenizer_errors = p_parser->tkz->parse_errors;
	if (tokenizer_errors) {
		for (size_t i = 0; i < lexbor_array_obj_length(tokenizer_errors) && r_errors.size() < max_errors; i++) {
			const lxb_html_tokenizer_error_t *e = static_cast<const lxb_html_tokenizer_error_t *>(lexbor_array_obj_get(tokenizer_errors, i));
			size_t message_length = 0;
			const lxb_char_t *message = lxb_html_tokenizer_error_to_string(e->id, &message_length);
			const int32_t at = p_converter.in_buffer(e->pos) ? p_converter.cp(p_converter.offset_of(e->pos)) : 0;
			r_errors.push_back(lines.position(at) + ": " + Converter::to_string(message, message_length));
		}
	}
	lexbor_array_obj_t *tree_errors = p_parser->tree->parse_errors;
	if (tree_errors) {
		for (size_t i = 0; i < lexbor_array_obj_length(tree_errors) && r_errors.size() < max_errors; i++) {
			const lxb_html_tree_error_t *e = static_cast<const lxb_html_tree_error_t *>(lexbor_array_obj_get(tree_errors, i));
			size_t message_length = 0;
			const lxb_char_t *message = lxb_html_tree_error_to_string(e->id, &message_length);
			const int32_t at = p_converter.in_buffer(e->begin) ? p_converter.cp(p_converter.offset_of(e->begin)) : 0;
			r_errors.push_back(lines.position(at) + ": " + Converter::to_string(message, message_length));
		}
	}
}

static void _install_hooks(lxb_html_parser_t *p_parser, lxb_html_document_t *p_tree_document, ParseState &r_state) {
	r_state.tree = p_parser->tree;
	r_state.original_callback = p_parser->tkz->callback_token_done;
	r_state.original_ctx = p_parser->tkz->callback_token_ctx;
	p_tree_document->dom_document.user = &r_state.spans;
	lxb_html_tokenizer_callback_token_done_set(p_parser->tkz, _token_callback, &r_state);
}

} // namespace

Error html_parse_document(const String &p_source, Dom &r_dom, Vector<String> *r_errors) {
	r_dom.clear();
	if (r_errors) {
		r_errors->clear();
	}

	const CharString utf8 = p_source.utf8();
	const lxb_char_t *buffer = reinterpret_cast<const lxb_char_t *>(utf8.get_data());
	const size_t length = utf8.length();

	lxb_html_parser_t *parser = lxb_html_parser_create();
	ERR_FAIL_NULL_V(parser, ERR_OUT_OF_MEMORY);
	if (lxb_html_parser_init(parser) != LXB_STATUS_OK) {
		lxb_html_parser_destroy(parser);
		ERR_FAIL_V(ERR_CANT_CREATE);
	}
	lxb_html_document_t *document = lxb_html_parse_chunk_begin(parser);
	if (!document) {
		lxb_html_parser_destroy(parser);
		ERR_FAIL_V(ERR_CANT_CREATE);
	}

	ParseState state;
	_install_hooks(parser, document, state);

	Error result = OK;
	if (lxb_html_parse_chunk_process(parser, buffer, length) != LXB_STATUS_OK || lxb_html_parse_chunk_end(parser) != LXB_STATUS_OK) {
		result = ERR_PARSE_ERROR;
	}

	if (result == OK) {
		switch (document->dom_document.compat_mode) {
			case LXB_DOM_DOCUMENT_CMODE_QUIRKS:
				r_dom.set_compat_mode(Dom::COMPAT_QUIRKS);
				break;
			case LXB_DOM_DOCUMENT_CMODE_LIMITED_QUIRKS:
				r_dom.set_compat_mode(Dom::COMPAT_LIMITED_QUIRKS);
				break;
			default:
				r_dom.set_compat_mode(Dom::COMPAT_NO_QUIRKS);
				break;
		}
		Converter converter(r_dom, buffer, length);
		converter.convert(document->dom_document.node.first_child, r_dom.get_document(), nullptr);
		if (r_errors) {
			_collect_errors(parser, converter, p_source, *r_errors);
		}
		_report_skipped(converter, r_errors);
		r_dom.trim_source();
	}

	lxb_html_document_destroy(document);
	lxb_html_parser_destroy(parser);
	return result;
}

Error html_parse_fragment(const String &p_source, Dom &r_dom, NodeId p_context_element, Vector<NodeId> &r_new_children) {
	r_new_children.clear();
	ERR_FAIL_COND_V(!r_dom.is_alive(p_context_element) || r_dom.get(p_context_element).type != NODE_ELEMENT, ERR_INVALID_PARAMETER);

	const CharString utf8 = p_source.utf8();
	const lxb_char_t *buffer = reinterpret_cast<const lxb_char_t *>(utf8.get_data());
	const size_t length = utf8.length();

	lxb_html_parser_t *parser = lxb_html_parser_create();
	ERR_FAIL_NULL_V(parser, ERR_OUT_OF_MEMORY);
	if (lxb_html_parser_init(parser) != LXB_STATUS_OK) {
		lxb_html_parser_destroy(parser);
		ERR_FAIL_V(ERR_CANT_CREATE);
	}
	lxb_html_document_t *document = lxb_html_document_create();
	if (!document) {
		lxb_html_parser_destroy(parser);
		ERR_FAIL_V(ERR_CANT_CREATE);
	}

	// The context element's tag picks the tokenizer state and insertion mode; a tag lexbor does not know (custom
	// elements) parses like a <div>.
	const CharString tag = String(r_dom.get(p_context_element).tag).utf8();
	lxb_tag_id_t tag_id = lxb_tag_id_by_name(document->dom_document.tags, reinterpret_cast<const lxb_char_t *>(tag.get_data()), tag.length());
	if (tag_id == LXB_TAG__UNDEF) {
		tag_id = LXB_TAG_DIV;
	}

	Error result = OK;
	ParseState state;
	if (lxb_html_parse_fragment_chunk_begin(parser, document, tag_id, LXB_NS_HTML) != LXB_STATUS_OK) {
		lxb_html_document_destroy(document);
		lxb_html_parser_destroy(parser);
		ERR_FAIL_V(ERR_CANT_CREATE);
	}
	_install_hooks(parser, parser->tree->document, state);

	lxb_dom_node_t *root = nullptr;
	if (lxb_html_parse_fragment_chunk_process(parser, buffer, length) != LXB_STATUS_OK) {
		result = ERR_PARSE_ERROR;
	} else {
		root = lxb_html_parse_fragment_chunk_end(parser);
		if (!root) {
			result = ERR_PARSE_ERROR;
		}
	}

	if (result == OK) {
		Converter converter(r_dom, buffer, length);
		converter.base_depth = r_dom.get_depth(p_context_element);
		converter.convert(root->first_child, INVALID_NODE, &r_new_children);
		_report_skipped(converter, nullptr);
	}

	lxb_html_document_destroy(document);
	lxb_html_parser_destroy(parser);
	return result;
}

} // namespace HtmlUI
