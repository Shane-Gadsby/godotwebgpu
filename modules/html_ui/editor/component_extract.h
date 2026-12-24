/**************************************************************************/
/*  component_extract.h                                                   */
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

#include "designer_patch.h"
#include "html_source_tree.h"
#include "source_edit.h"

// "Extract a component from the selection" of the UI screen (task 649): the selected element's markup becomes a component, the way a
// branch of nodes becomes a scene. Pure text work (no scene or editor types), so the unit tests drive it: it returns the text of the new
// files and the patches of the files that exist; the editor writes them as one undo step.
//
//   <tag>.html  a <link> to <tag>.css, then the selection's markup as it was written (its own indentation kept)
//   <tag>.css   the rules of the linked style sheets that only the selection uses, moved as written (the component's styles are scoped
//               to it, as a component's <style> is)
//   <tag>.gd    a script stub: `extends HtmlComponent`, `_ready`, and one empty method for each on: handler the markup names
//   the page    the selection is replaced by <tag></tag>; the moved rules are taken out of their sheets
//
// A rule moves when every selector of it names (by class or id) only things the selection uses: a class or id of the selection that no
// element outside it carries. A rule with a tag-only selector, one inside an at-rule or one with nested rules stays where it is, and a
// rule the selection shares with the rest of the page stays: the component's markup still gets those from the page, as it did.

namespace HtmlUI {

struct ComponentSheet {
	String file; // res:// path of a style sheet the page links.
	String text;
	// Another page links the sheet too: the rules are copied into the component's sheet and stay where they are, so that page loses nothing.
	bool shared = false;
};

struct ComponentExtractResult {
	String error; // Empty when it worked.
	String tag;
	String html_file, css_file, script_file;
	String html_text, css_text, script_text;
	String page_text; // The page after: the selection replaced by <tag></tag>.
	int page_offset = -1; // Where <tag> starts in page_text.
	Vector<DesignerWrite> sheet_writes; // The linked sheets that lost rules (file, old text, new text).
	int moved_rules = 0; // Rules in the component's sheet (moved, or copied from a shared sheet: see copied_rules).
	int copied_rules = 0; // Of those, the ones taken from a sheet other pages link, which still has them.
	Vector<String> moved_selectors;
	Vector<String> handlers; // The methods the script stub has.
	int bindings = 0; // bind: attributes and {{ }} texts in the markup: they read the page's model, not the component's script.
};

class ComponentExtract {
public:
	// "" when p_tag is a name a component can have (lower case, digits and hyphens, starting with a letter, with a hyphen in it, not one
	// the standard reserves), else what is wrong with it, as a sentence.
	static String check_tag(const String &p_tag);
	// A name to offer: "my-" and the root's first class, else its id, else its tag.
	static String suggest_tag(const HtmlSourceTree &p_tree, int p_node);
	// p_folder is the project's component folder ("res://components/"). p_page_file is only for the stub's comment.
	static ComponentExtractResult make(const String &p_page_text, const HtmlSourceTree &p_tree, int p_node, const String &p_tag, const String &p_folder, const String &p_page_file, const Vector<ComponentSheet> &p_sheets);
};

} // namespace HtmlUI
