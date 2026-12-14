/**************************************************************************/
/*  html_source_tree.h                                                    */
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

#include "../dom/html_dom.h"

#include "core/string/ustring.h"
#include "core/templates/vector.h"

// A flat, index-addressed snapshot of an HTML document's elements with the source spans the patcher needs. It is
// either copied out of a Dom (from_dom: node ids map to the same indices) or built by a small tolerant scanner over
// the text (scan: used by the editor, which keeps the file text as the truth, and by the unit tests). The scanner
// follows the HTML tokenizer's handling of attributes, comments, void elements, raw text elements and the common
// optional end tags; it does not build implied <html>/<head>/<body> elements.

namespace HtmlUI {

struct HtmlSourceNode {
	enum Type : uint8_t {
		FREE,
		DOCUMENT,
		ELEMENT,
		TEXT,
		COMMENT,
	};
	struct Attr {
		String name; // Lower-case.
		String value; // Decoded.
		SourceSpan span; // `name="value"`.
		SourceSpan value_span; // Inside the quotes; invalid for a bare attribute.
		// The language service's ranges (scan() only; from_dom() leaves them unset).
		SourceSpan name_span; // The name as written (its case kept in the text), without the value.
		char32_t quote = 0; // '"' or '\'' when the value is quoted, 0 when it is unquoted or there is no value.
		bool has_value = false; // There is an '='.
		bool unterminated = false; // The closing quote is missing.
	};

	Type type = FREE;
	String tag; // Lower-case, elements only.
	SourceSpan span; // Start tag through end tag, or the text/comment.
	SourceSpan start_tag_span;
	// The language service's ranges (scan() only).
	SourceSpan name_span; // The tag name in the start tag.
	SourceSpan end_tag_span; // `</name>`; invalid for a void element, an element closed implicitly, and one never closed.
	bool start_tag_unterminated = false; // The start tag's '>' is missing (the text ended first).
	bool self_closing = false; // The start tag ends in "/>".
	bool implicit_end = false; // No end tag, and the element is not void: closed by a sibling, a parent's end tag or the end of the text.
	bool unterminated = false; // A comment with no "-->".
	Vector<Attr> attributes;
	int parent = -1;
	Vector<int> children;

	const Attr *find_attribute(const String &p_name) const {
		for (int i = 0; i < attributes.size(); i++) {
			if (attributes[i].name == p_name) {
				return &attributes[i];
			}
		}
		return nullptr;
	}
};

// An end tag that closed nothing (scan() only).
struct HtmlStrayEndTag {
	SourceSpan span; // `</name>`
	String tag; // Lower-case.
};

class HtmlSourceTree {
public:
	Vector<HtmlSourceNode> nodes; // Index 0 is the document.
	// scan() only: `<!DOCTYPE html>`, `<?xml ... ?>` and other `<!...>` that are not comments, and the end tags that closed nothing.
	Vector<SourceSpan> directives;
	Vector<HtmlStrayEndTag> stray_end_tags;

	HtmlSourceTree();

	static HtmlSourceTree scan(const String &p_source);
	static HtmlSourceTree from_dom(const Dom &p_dom);

	bool is_valid_node(int p_node) const { return p_node >= 0 && p_node < nodes.size() && nodes[p_node].type != HtmlSourceNode::FREE; }
	const HtmlSourceNode &get(int p_node) const { return nodes[p_node]; }
	int add_node(HtmlSourceNode::Type p_type, int p_parent);

	// Elements in tree order (document order), for the DOM tree dock and for matching live elements to source.
	void get_elements(Vector<int> &r_elements) const;
	// First element with this tag in tree order, -1 when none.
	int find_element_by_tag(const String &p_tag) const;
	// The node whose children are what the preview shows at the top level: <body> when explicit, else the document
	// (or <html> when only that is explicit).
	int get_body_container() const;

	static bool is_void_tag(const String &p_tag);
};

} // namespace HtmlUI
