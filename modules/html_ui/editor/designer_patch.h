/**************************************************************************/
/*  designer_patch.h                                                      */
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

#include "html_source_patcher.h"
#include "style_model.h"
#include "style_patch.h"
#include "visual_edit.h"

#include "core/templates/hash_map.h"
#include "core/variant/array.h"

// The patch engine of the visual page designer (DESIGN.md, "The visual page designer"): turns what a gesture means as CSS (the
// properties each element gets) into the minimal text patches of the page and its style sheets, and structure changes (insert, move,
// remove) into patches of the page. Pure (no scene or editor types): the unit tests drive it directly, and the designer commits what
// it returns as one undo step.
//
// Where a property goes is decided per element and per property, as the browsers' dev tools do:
//   1. the rule that wins the cascade for the element, when it is in a project file (a .css file, a <style> element, the style
//      attribute): its declaration changes, or the property is added to the rule (a longhand of a shorthand that rule declares is
//      added after the shorthand);
//   2. else a new rule for the element's id or classes in the sheet the page links (a <style> element when it links none);
//      an element with neither (a bare tag selector would restyle every such tag) goes to 3;
//   3. else the element's style attribute.
// When a gesture on several elements would write different values of a property into one shared rule (three cards with one class
// moved by different amounts), those elements get the property in their style attributes instead.

namespace HtmlUI {

struct DesignerElement {
	int ordinal = -1; // Index among the page's elements (HtmlSourceTree::get_elements() order): stays valid when only declarations change.
	String tag;
	String id;
	Vector<String> classes;
	Array matched; // HtmlView.get_matched_declarations() of the element.
};

struct DesignerEdit {
	DesignerElement element;
	Vector<StyleProperty> properties; // A value "" removes the declaration the cascade takes the property from.
};

struct DesignerPage {
	String html_file; // The page's path (the made-up one beside the scene for a built-in document).
	Array sheets; // HtmlView.get_sheet_list().
};

// What is written where, for the status line and the Design tab ("Writes to #hero in style.css").
struct DesignerPlacement {
	enum Where {
		WHERE_RULE, // A declaration of a rule the element already has.
		WHERE_NEW_RULE, // A new rule (or a property added to an existing rule of that selector) in a sheet.
		WHERE_INLINE,
	};
	Where where = WHERE_INLINE;
	String file;
	String selector; // "" for the style attribute.
	String label; // "#hero in style.css", "style attribute".
};

struct DesignerWrite {
	String file;
	String old_text;
	String new_text;
};

struct DesignerPlan {
	String error; // Empty when it worked.
	Vector<DesignerWrite> writes; // The files that change, in the order they were first touched.
	Vector<DesignerPlacement> placements; // Distinct, in the order they were chosen.
	bool changed() const { return !writes.is_empty(); }
	// "Writes to #hero in style.css, style attribute".
	String describe() const;
	// The text the plan makes of a file; the original when it is not touched.
	String text_after(const String &p_file, const String &p_original) const;
};

// What a file dragged from the FileSystem dock onto the page becomes: an <img>, a component's element, or a <link> to a style sheet.
struct DesignerFileDrop {
	enum Kind {
		NONE, // Nothing the page can use.
		IMAGE,
		COMPONENT,
		STYLESHEET,
	};
	Kind kind = NONE;
	String markup; // The element to insert.
	String label; // For the undo step and the status line: "image icon.svg".
	String href; // A style sheet: the path its <link> writes, relative to the page.
};

class DesignerPatch {
public:
	// The patches for the properties of each element. p_text reads the files (an open unsaved buffer, else the disk) and holds the
	// page's own text under p_page.html_file.
	static DesignerPlan plan(const DesignerPage &p_page, const Vector<DesignerEdit> &p_edits, const StyleTextSource &p_text);

	// Like plan, but an element with no id and no class whose properties would land in its style attribute is given a class first, and the
	// rule goes into the page's sheet: a layout preset is a few properties, and a pile of inline styles is what people avoid writing. The class
	// is "<tag>-<n>", the lowest n no class of the page or its sheets uses. r_classes gets (ordinal, class) for each one added. The class
	// attributes are part of the page's write. When the page has no sheet nothing is named and the style attribute is used, as plan does.
	static DesignerPlan plan_named(const DesignerPage &p_page, const Vector<DesignerEdit> &p_edits, const StyleTextSource &p_text, Vector<String> *r_classes = nullptr);

	// Where one property of one element would go, without writing anything: the Design tab shows it before a drag ends.
	static DesignerPlacement preview_placement(const DesignerPage &p_page, const DesignerElement &p_element, const String &p_property, const StyleTextSource &p_text);

	// The shorthands whose value a longhand is part of, strongest first ("padding-left" -> ["padding"], "column-gap" -> ["gap"]).
	static Vector<String> shorthands_of(const String &p_property);

	// Structure: the patch of the page that inserts p_html as a child of p_parent before p_before (-1 appends), then returns the
	// offset of the inserted element's start tag in the result (-1 when none).
	static Vector<SourceEdit> insert(const String &p_html, const HtmlSourceTree &p_tree, int p_parent, int p_before, const String &p_markup, int &r_new_offset, String *r_error = nullptr);
	// Moves each of p_nodes (in document order) to be a child of p_parent before p_before (-1 appends), as one patch; p_before must
	// not be one of p_nodes. Fails (and writes nothing) when a node is the parent or its ancestor.
	static Vector<SourceEdit> move(const String &p_html, const HtmlSourceTree &p_tree, const Vector<int> &p_nodes, int p_parent, int p_before, String *r_error = nullptr);
	// Inserts a copy of each of p_nodes (their markup as written) as a child of p_parent before p_before, in document order, as one patch.
	static Vector<SourceEdit> copy(const String &p_html, const HtmlSourceTree &p_tree, const Vector<int> &p_nodes, int p_parent, int p_before, String *r_error = nullptr);
	// The markup of each of p_nodes as written (outermost ones only, in document order, the first line's indent taken off the rest): what Copy
	// and Cut put on the clipboard. The text is cut out of the page, never rebuilt from the tree.
	static Vector<String> extract(const String &p_html, const HtmlSourceTree &p_tree, const Vector<int> &p_nodes, String *r_error = nullptr);
	// Inserts each of p_markups (as extract gives them, or as typed) as a child of p_parent before p_before, in order, as one patch.
	static Vector<SourceEdit> paste(const String &p_html, const HtmlSourceTree &p_tree, const Vector<String> &p_markups, int p_parent, int p_before, String *r_error = nullptr);
	// Copies p_nodes in place (each copy right after the last of them, in document order, so they all share a parent) and writes each
	// copy's properties into its own style attribute: the original stays as it is. p_properties holds each node's (a node without an
	// entry is copied as it is). Returns the page's text after the copy, and the offsets of the copies' start tags in it. Empty text and
	// r_error set when the nodes do not share a parent or cannot be copied.
	static String copy_with_style(const String &p_html, const HtmlSourceTree &p_tree, const Vector<int> &p_nodes, const HashMap<int, Vector<StyleProperty>> &p_properties, Vector<int> &r_offsets, String *r_error = nullptr);
	// Where the start tags of the elements a patch inserts begin in the text the patch makes, in the order the elements appear in it.
	static Vector<int> inserted_offsets(const Vector<SourceEdit> &p_edits);
	// Removes each of p_nodes, as one patch.
	static Vector<SourceEdit> remove(const String &p_html, const HtmlSourceTree &p_tree, const Vector<int> &p_nodes, String *r_error = nullptr);
	// What p_file (a res:// path) becomes on the page at p_page. p_component_tag and p_component_props say which component the file is
	// (the project index knows), empty for a file that is none. Kind NONE for a file the page cannot use.
	static DesignerFileDrop file_drop(const String &p_file, const String &p_page, const String &p_component_tag = String(), const Vector<String> &p_component_props = Vector<String>());
	// Whether an element can have children dropped into it (not a void or a text-only one).
	static bool can_contain(const String &p_tag);
};

} // namespace HtmlUI
