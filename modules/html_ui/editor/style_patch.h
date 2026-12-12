/**************************************************************************/
/*  style_patch.h                                                         */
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

#include "css_source_patcher.h"
#include "html_source_tree.h"
#include "source_edit.h"

#include "core/string/ustring.h"
#include "core/templates/hash_map.h"
#include "core/templates/vector.h"

// What the Styles pane (the UI main screen's and the debugger tab's) writes to the source when a declaration is edited. One pure
// function from (the file's text, which declaration, what to do) to the minimal text patch, and the new text of the sheet or
// attribute the running page takes over live. Both Styles panes call it, so the live page and the file are always given the same
// text; it needs no scene or editor types, so the unit tests drive it directly.
//
// A declaration is found by the identity the live page reports (selector, rule and declaration index) and checked against the text:
// the property must be the one the pane showed. When the file no longer says what the page was loaded with the patch fails with an
// error instead of editing something else.

namespace HtmlUI {

// Which declaration an edit is about (what the pane shows in its row).
struct StyleTarget {
	enum Where {
		WHERE_SHEET, // A rule of a stylesheet (a .css file or a <style> element).
		WHERE_INLINE, // The style attribute of an element.
	};
	Where where = WHERE_SHEET;
	String selector; // The rule's selector text as written (WHERE_SHEET).
	int rule_index = -1; // The page's index of the rule in its sheet; -1 when unknown.
	int declaration_index = -1; // The page's index of the declaration in its rule (or in the attribute's list); -1 for ADD and NEW_RULE.
	String property; // The declaration's name as the pane shows it.
	String value; // Its value as shown, without !important.
};

struct StyleOp {
	enum Kind {
		SET_VALUE, // value (a trailing !important is the flag).
		RENAME, // name.
		ADD, // name, value: a new declaration at the end of the rule.
		REMOVE,
		DISABLE, // Comment the declaration out in place.
		ENABLE, // disabled: the comment to bring back.
		NEW_RULE, // selector, and name + value when not empty: a new rule at the end of the sheet.
	};
	Kind kind = SET_VALUE;
	String name;
	String value;
	String selector;
	DisabledDeclaration disabled;

	static StyleOp set_value(const String &p_value);
	static StyleOp rename(const String &p_name);
	static StyleOp add(const String &p_name, const String &p_value);
	static StyleOp remove();
	static StyleOp disable();
	static StyleOp enable(const DisabledDeclaration &p_disabled);
	static StyleOp new_rule(const String &p_selector, const String &p_name = String(), const String &p_value = String());
};

// Where the rule lives.
struct StyleSource {
	enum Kind {
		SOURCE_FILE, // A .css file (WHERE_SHEET): `file` is its path.
		SOURCE_STYLE_ELEMENT, // The p_style_index-th <style> of the HTML file `file` (WHERE_SHEET).
		SOURCE_ATTRIBUTE, // The style attribute of the element whose start tag begins at `element_offset` of the HTML file `file` (WHERE_INLINE).
	};
	Kind kind = SOURCE_FILE;
	String file;
	int style_index = 0;
	int element_offset = -1;
};

// Reads the text of a file by path: the disk, or whatever buffer the caller holds that is newer.
class StyleTextSource {
public:
	virtual String get_text(const String &p_file) const;
	virtual ~StyleTextSource() {}
};

struct StylePatchResult {
	String error; // Empty when it worked.
	bool changed = false; // False for "already so".
	String file; // The file to write.
	String old_text; // Its text now.
	String new_text; // Its text after the edit.
	Vector<SourceEdit> edits; // The patch, against old_text.
	// What the running page takes over: the new text of the whole sheet (WHERE_SHEET), or the new value of the style attribute
	// (WHERE_INLINE; `attribute_removed` when the last declaration went).
	String old_sheet_text; // The same before the edit (for undo).
	String sheet_text;
	String old_attribute_value;
	bool had_attribute = false; // The element had a style attribute before.
	String attribute_value;
	bool attribute_removed = false;
};

class StylePatch {
public:
	// The patch for one edit. p_text gives the file's text.
	static StylePatchResult compute(const StyleSource &p_source, const StyleTarget &p_target, const StyleOp &p_op, const StyleTextSource &p_text);

	// The same on a sheet's text alone (the file, or a <style> element's content): edits against p_css.
	static bool css_edits(const String &p_css, const StyleTarget &p_target, const StyleOp &p_op, Vector<SourceEdit> &r_edits, String &r_error);
	// And on a style attribute's value.
	static bool list_edits(const String &p_list, const StyleTarget &p_target, const StyleOp &p_op, Vector<SourceEdit> &r_edits, String &r_error);

	// The rule and declaration of the sheet text that a target names; false when the text no longer has them.
	static bool locate_declaration(const String &p_css, const CssStyleSheetData &p_sheet, const StyleTarget &p_target, int &r_rule, int &r_declaration);
	static int locate_rule(const String &p_css, const CssStyleSheetData &p_sheet, const StyleTarget &p_target);

	// The switched-off declarations of the rule a target names (the sheet text), or of a style attribute's value, in source order.
	static void disabled_in_sheet(const String &p_css, const StyleTarget &p_target, Vector<DisabledDeclaration> &r_out);
	static void disabled_in_list(const String &p_list, Vector<DisabledDeclaration> &r_out);

	// "value" and its flag out of the text the pane shows (`red !important`).
	static void split_important(const String &p_text, String &r_value, bool &r_important);
	// The selector Chrome's "new style rule" button writes for an element: #id, else .class.class, else the tag.
	static String selector_for_element(const String &p_tag, const String &p_id, const Vector<String> &p_classes);
	static String simplify_selector(const String &p_selector);

	// 1-based line and column (code points) to an offset of the text, -1 when outside it. The inverse of css_offset_to_line_column().
	static int offset_of_line_column(const String &p_text, int p_line, int p_column);
	// The lines (1-based, inclusive) of new_text an edit wrote, for the file view that shows what was saved.
	static void changed_lines(const StylePatchResult &p_result, int &r_from, int &r_to);
	// The element of an HTML file whose start tag begins at the offset (the node index of a scanned tree), -1 when none.
	static int element_at_offset(const HtmlSourceTree &p_tree, int p_offset);
};

} // namespace HtmlUI
