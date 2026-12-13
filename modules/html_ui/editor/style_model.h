/**************************************************************************/
/*  style_model.h                                                         */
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

#include "style_patch.h"

#include "core/variant/array.h"
#include "core/variant/dictionary.h"

// What the Styles pane shows and what its edits mean, between the page (the matched declarations HtmlView reports) and StylePatch
// (the text patch). Shared by the UI main screen and the debugger tab, which differ only in where the page runs. Plain dictionaries
// and no scene types, so the unit tests drive it.
//
// Sections (build_sections) are what the pane draws:
//   section {title, inherited, node, rules: [rule]}
//   rule    {key, kind ("link" for a .css file, "style" for a <style> element, "inline", "ua"), selector, location (the label: "app.css:12"),
//            file, line, style_index, rule_index, sheet_index, editable, inherited, decls: [decl]; an "inline" rule also
//            element_offset (where its element's start tag begins in file) and owner_node (the page's node id of an ancestor whose
//            style attribute it is, -1 for the selected element)}
//   decl    {property, value, important, overridden, invalid (the cascade drops it: an unknown property or a value that does not parse), invalid_reason, disabled, editable, declaration_index, disabled_begin, disabled_end, line, column}
// An edit the pane emits (see make_request): {kind: "set_value" | "rename" | "add" | "remove" | "disable" | "enable" | "new_rule",
// rule, decl, name, value, selector}.

namespace HtmlUI {

class StyleModel {
public:
	// p_matched: HtmlView.get_matched_declarations() of the element, p_inherited: [{node, tag, id, classes, entries, source, inline_value}]
	// nearest ancestor first (source and inline_value let an ancestor's style attribute be edited from its section). A rule with no
	// declaration is an entry with rule_only set; it stays listed, with its switched-off declarations read from the file. p_context: {html_file: the page's HTML file, inline_value: the element's style attribute text}.
	static Array build_sections(const Array &p_matched, const Array &p_inherited, const Dictionary &p_context, const StyleTextSource &p_text);

	// The sheet and declaration (or the sheet, for a new rule) of an edit the pane emitted. p_context also holds element_offset (where
	// the element's start tag begins in html_file, for its style attribute) and new_rule_sheet ({kind, file, style_index}, see
	// pick_new_rule_sheet).
	static bool make_request(const Dictionary &p_edit, const Dictionary &p_context, StyleSource &r_source, StyleTarget &r_target, StyleOp &r_op, String &r_error);

	// The sheet a new rule goes to: the one the element's most specific author rule is in, else the last author sheet of p_sheets
	// (HtmlView.get_sheet_list()). {} when the page has none.
	static Dictionary pick_new_rule_sheet(const Array &p_matched, const Array &p_sheets, const String &p_html_file);

	// "div#hero.card.big", as the browsers' dev tools name an element.
	static String element_label(const String &p_tag, const String &p_id, const String &p_classes);
};

} // namespace HtmlUI
