/**************************************************************************/
/*  html_source_patcher.h                                                 */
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

#include "html_source_tree.h"
#include "source_edit.h"

// Minimal, lossless edits to HTML source text. Every function returns the edits that turn the source into the
// requested state and touches only bytes inside the span it changes: comments, blank lines, odd indentation, the
// file's quoting style and its line endings survive. An empty result with no error means "already so" (a no-op edit
// leaves the text byte-identical). On failure the result is empty and r_error says why.
//
// Nodes are indices into the HtmlSourceTree the spans came from; the tree must describe `p_source` exactly.

namespace HtmlUI {

class HtmlSourcePatcher {
public:
	// Sets an attribute's value. An existing attribute keeps its quote style (an unquoted value stays unquoted when
	// the new one allows it); a new attribute goes after the last one with the tag's quote style, or on a new line
	// with the same indentation when the tag's attributes are one per line.
	static Vector<SourceEdit> set_attribute(const String &p_source, const HtmlSourceTree &p_tree, int p_node, const String &p_name, const String &p_value, String *r_error = nullptr);
	static Vector<SourceEdit> remove_attribute(const String &p_source, const HtmlSourceTree &p_tree, int p_node, const String &p_name, String *r_error = nullptr);

	// Replaces an element's content with text (escaped, except in script and style). Whitespace around a lone text
	// child is kept.
	static Vector<SourceEdit> set_element_text(const String &p_source, const HtmlSourceTree &p_tree, int p_node, const String &p_text, String *r_error = nullptr);

	// Inserts the element p_html (complete markup, e.g. `<li class="a"></li>`) as a child of p_parent before p_before
	// (-1 appends). Block layout (own line, siblings' indentation) when the siblings are on their own lines, else
	// inline. p_parent may be the document node, or an implied element with no span (then the insertion happens at the
	// level of its children, or at the end of the file when it has none).
	static Vector<SourceEdit> insert_element(const String &p_source, const HtmlSourceTree &p_tree, int p_parent, int p_before, const String &p_html, String *r_error = nullptr);
	// Removes an element, with its line when it was alone on it.
	static Vector<SourceEdit> remove_element(const String &p_source, const HtmlSourceTree &p_tree, int p_node, String *r_error = nullptr);
	// Moves an element (its text re-indented) to be a child of p_new_parent before p_before (-1 appends).
	static Vector<SourceEdit> move_element(const String &p_source, const HtmlSourceTree &p_tree, int p_node, int p_new_parent, int p_before, String *r_error = nullptr);

	// Where the tag name of a start tag ends, i.e. where a new first attribute would go.
	static int get_start_tag_name_end(const String &p_source, const HtmlSourceNode &p_node);

	static String apply_edits(const String &p_source, const Vector<SourceEdit> &p_edits) { return SourceText::apply_edits(p_source, p_edits); }

	// Escaping used for attribute values (p_quote '"' or '\'') and for text content.
	static String escape_attribute_value(const String &p_value, char32_t p_quote);
	static String escape_text(const String &p_text);
};

} // namespace HtmlUI
