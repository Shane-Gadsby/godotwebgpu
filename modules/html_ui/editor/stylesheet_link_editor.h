/**************************************************************************/
/*  stylesheet_link_editor.h                                              */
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

#include "../theme/stylesheet_links.h"

#include "scene/gui/button.h"
#include "scene/gui/popup.h"

class EditorProperty;
class LineEdit;
class Tree;
class TreeItem;
class Label;

// The inspector side of a property that follows a style sheet variable (theme/stylesheet_links.h).
//
// Every inspector row for an int, a float, a colour or a font gets a small button at its right edge, provided the project has a
// variable that fits it (or the property is linked already). The button opens a list of those variables, searchable, grouped by file,
// with the value each would give; a click links. A linked row shows the variable's name on the button, reads as read-only, and the
// button's list offers Unlink (the property keeps the value it has, to override from there) and Go to Definition. Each change is one
// undo step: the property, its link and, for a Control override, the override link of task 262.
class StylesheetLinkPopup : public PopupPanel {
	GDCLASS(StylesheetLinkPopup, PopupPanel);

	LineEdit *filter = nullptr;
	Tree *tree = nullptr;
	Label *note = nullptr;
	Button *unlink = nullptr;
	Button *open_rule = nullptr;

	HtmlUI::LinkKind kind = HtmlUI::LINK_NONE;
	Vector<HtmlUI::LinkCandidate> candidates;
	String current_expression;
	String current_value_text;

	void _rebuild();
	void _item_clicked(const Vector2 &p_position, int p_button);
	void _item_activated();
	void _tree_button(Object *p_item, int p_column, int p_id, int p_button);
	void _pick(TreeItem *p_item);
	void _unlink_pressed();
	void _open_current();
	void _open(const String &p_file, int p_line, int p_column);

protected:
	static void _bind_methods();

public:
	void setup(HtmlUI::LinkKind p_kind, const Vector<HtmlUI::LinkCandidate> &p_candidates, const String &p_current_expression, const String &p_current_value);
	void focus_filter();

	StylesheetLinkPopup();
};

class StylesheetLinkButton : public Button {
	GDCLASS(StylesheetLinkButton, Button);

	ObjectID object_id;
	ObjectID owner_id; // Set when the link is held by the node that reaches this resource, under owner_key.
	String owner_key;
	PropertyInfo info;
	HtmlUI::LinkKind kind = HtmlUI::LINK_NONE;
	String expression;
	StylesheetLinkPopup *popup = nullptr;
	bool updating = false;
	String shown_value; // What the property's value read when the text was made.
	bool chip = false; // The line under a linked row that names the variable and its value, in place of the icon's text.

	void _update();
	void _open_popup();
	void _picked(const String &p_expression);
	void _unlinked();

protected:
	void _notification(int p_what);
	static void _bind_methods();

public:
	void setup(Object *p_object, const PropertyInfo &p_info, HtmlUI::LinkKind p_kind, const String &p_expression, bool p_chip = false, Object *p_owner = nullptr, const String &p_owner_key = String());
};

class StylesheetLinkEditor {
	static inline bool installed = false;

	static void _decorate_components(EditorProperty *p_editor, Object *p_object, const PropertyInfo &p_info);
	static void _decorate(EditorProperty *p_editor, Object *p_object, const PropertyInfo &p_info);
	static void _connect_index();
	static void _index_changed();
	static bool _fallback_find_variable(const String &p_name, String &r_text);
	static void _fallback_font_faces(Vector<HtmlUI::StylesheetFontFace> &r_faces);

public:
	static void install();
	static void uninstall();

	// What the project's variable index offers a kind of value; cached until the index changes.
	static const Vector<HtmlUI::LinkCandidate> &get_candidates(HtmlUI::LinkKind p_kind);
	// Links (an expression) or unlinks (empty) a property as one undo step in the editor's history.
	static void set_link_with_undo(Object *p_object, const String &p_property, const String &p_expression);
	// Opens the file at a rule in the script editor.
	static void open_at(const String &p_file, int p_line, int p_column);
};
