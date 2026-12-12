/**************************************************************************/
/*  html_breadcrumbs.h                                                    */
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

#include "../language/lang_document.h"

#include "scene/gui/control.h"
#include "scene/main/node.h"

class CodeEdit;
class HtmlBreadcrumbs;
class HtmlCodeEditor;

// The line under the code that says where the caret is (task 285; modules/html_ui/DESIGN.md, "Structure, breadcrumbs and go to
// symbol"): `html > body > div.card > p` in a page, `.card > &:hover > @media (min-width: 600px)` in a style sheet, the trail of
// LangDocument::get_outline(). A click on a crumb selects that element or rule.
class HtmlBreadcrumbBar : public Control {
	GDCLASS(HtmlBreadcrumbBar, Control);

	struct Crumb {
		String text;
		String tooltip;
		int item = -1; // The outline item, -1 for the ellipsis that stands for crumbs that do not fit.
		Rect2 rect;
	};

	HtmlBreadcrumbs *owner = nullptr;
	Vector<Crumb> crumbs;
	Vector<String> texts; // All the crumbs of the trail, before they were fitted to the width.
	Vector<String> tooltips;
	Vector<int> items;
	int hover = -1;
	bool fitted_once = false;

	void _fit();
	Ref<Font> _get_font() const;
	int _get_font_size() const;
	int _crumb_at(const Point2 &p_position) const;

protected:
	void _notification(int p_what);
	virtual void gui_input(const Ref<InputEvent> &p_event) override;
	virtual String get_tooltip(const Point2 &p_pos) const override;
	static void _bind_methods();

public:
	void set_trail(const Vector<int> &p_items, const Vector<String> &p_texts, const Vector<String> &p_tooltips);
	virtual Size2 get_minimum_size() const override;
	int get_crumb_count() const { return crumbs.size(); }
	String get_crumb_text(int p_index) const { return p_index >= 0 && p_index < crumbs.size() ? crumbs[p_index].text : String(); }
	int get_crumb_item(int p_index) const { return p_index >= 0 && p_index < crumbs.size() ? crumbs[p_index].item : -1; }
	Rect2 get_crumb_rect(int p_index) const { return p_index >= 0 && p_index < crumbs.size() ? crumbs[p_index].rect : Rect2(); }

	HtmlBreadcrumbBar(HtmlBreadcrumbs *p_owner);
};

// Keeps the trail for a CodeEdit and puts the bar under it, in the box that holds the editor (the script editor's text tab and the
// UI screen's Source view both are one). A child of the CodeEdit, like HtmlCodeColors; it reads the HtmlCodeEditor's document.
class HtmlBreadcrumbs : public Node {
	GDCLASS(HtmlBreadcrumbs, Node);

	friend class HtmlBreadcrumbBar;

	HtmlCodeEditor *owner = nullptr;
	CodeEdit *edit = nullptr;
	ObjectID bar_id;
	Vector<int> trail; // Outline items, outermost first.
	Ref<HtmlUI::LangDocument> trail_document;
	bool placed = false;

	void _attach(HtmlCodeEditor *p_owner, CodeEdit *p_edit);
	void _place();
	void _document_changed();
	void _caret_changed();
	void _visibility_changed();
	void _update();
	void _crumb_pressed(int p_item);

protected:
	void _notification(int p_what);
	static void _bind_methods();

public:
	static HtmlBreadcrumbs *attach(HtmlCodeEditor *p_owner, CodeEdit *p_edit);
	static HtmlBreadcrumbs *get_for(const CodeEdit *p_edit);

	HtmlBreadcrumbBar *get_bar() const;
	// The trail as text, `html > body > div.card`, for scripted drives and the tests.
	String get_trail_text() const;
	int get_trail_size() const { return trail.size(); }
	// What a click on the crumb does: selects the element or rule, the caret at its start.
	void select_crumb(int p_trail_index);
	void refresh() { _update(); }

	HtmlBreadcrumbs();
	~HtmlBreadcrumbs();
};
