/**************************************************************************/
/*  html_code_hover.h                                                     */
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

#include "../language/lang_hover.h"
#include "../style/stylesheet_variables.h"

#include "scene/main/node.h"

class CodeEdit;
class HtmlCodeEditor;
class PopupPanel;
class RichTextLabel;
class Timer;
class VBoxContainer;

// Hover documentation in the code of an .html or .css text (task 280; modules/html_ui/DESIGN.md, "Hover documentation"): the mouse
// resting on a property, value, unit, function, selector, pseudo-class, at-rule, element or attribute opens a card like Rider's quick
// documentation (a few words, the syntax, the initial value, inheritance and animation, what this engine supports of it, and a link to
// the wiki); Ctrl+F1 opens the card of the caret and keeps it until the next key or click. The card is LangHover's: this class only
// finds what is under the pointer, draws the card in a popup that never takes the keyboard from the text, and tells the colour
// swatches' own tooltips (task 276) to go first. A child of the HtmlCodeEditor of a CodeEdit; it reads the editor's document.
class HtmlCodeHover : public Node {
	GDCLASS(HtmlCodeHover, Node);

	HtmlCodeEditor *owner = nullptr;
	CodeEdit *edit = nullptr;
	Timer *timer = nullptr;
	PopupPanel *popup = nullptr;
	RichTextLabel *label = nullptr;
	VBoxContainer *box = nullptr;
	Timer *leave_timer = nullptr;

	double delay = -1.0; // Seconds the pointer rests before the card opens; negative: the project's tooltip delay.
	// Positions in the TextEdit's own order: x is the column and y the line, -1 for none.
	Point2i pending; // The position the timer is for.
	Point2i pointer; // The position of the last motion.
	Point2 pointer_position;
	bool popup_hovered = false;
	Ref<HtmlUI::ProjectIndexSnapshot> snapshot_override; // A test's project; null: the editor's own index.
	Point2i card_caret = Point2i(-1, -1); // Where the caret was when the shortcut opened the card.
	bool sticky = false; // Opened by the shortcut: stays until a key or a click.

	HtmlUI::LangHoverCard card;
	// The card's range as line and columns of the text, to tell when the pointer is still on it.
	int card_line = -1;
	int card_column_begin = 0;
	int card_column_end = 0;

	// What the card's var() and usages read: the project's index with this document's variables, resolved again when either changed.
	HtmlUI::StylesheetVariableIndex variables;
	uint64_t variables_generation = 0;
	uint64_t variables_document = 0;
	bool variables_valid = false;

	void _attach(HtmlCodeEditor *p_owner, CodeEdit *p_edit);
	void _gui_input(const Ref<InputEvent> &p_event);
	void _timer_timeout();
	void _mouse_exited();
	void _leave_timeout();
	void _caret_changed();
	void _text_changed();
	void _focus_exited();
	void _popup_mouse_entered();
	void _popup_mouse_exited();
	void _meta_clicked(const Variant &p_meta);
	void _ensure_popup();
	HtmlUI::LangHoverContext _make_context(const Ref<HtmlUI::LangDocument> &p_document);
	bool _is_wanted() const;
	Point2i _line_column_at(const Point2 &p_position) const;
	bool _show_card(const HtmlUI::LangHoverCard &p_card, const Ref<HtmlUI::LangDocument> &p_document, const Point2 &p_anchor, bool p_sticky);
	void _place_popup(const Point2 &p_anchor);
	bool _inside_card(const Point2i &p_line_column) const;
	double _get_delay() const;

protected:
	static void _bind_methods();
	void _notification(int p_what);

public:
	static HtmlCodeHover *attach(HtmlCodeEditor *p_owner, CodeEdit *p_edit);
	static HtmlCodeHover *get_for(const CodeEdit *p_edit);
	// The shortcut (Editor Settings > Shortcuts > HTML UI > Quick Documentation) and nothing else: once, when the editor starts.
	static void register_shortcut();

	// Opens the card of a position of the text (0-based line and column), as the timer does, with the popup at p_anchor (the CodeEdit's
	// coordinates; none: under the character); false when there is nothing there.
	bool show_at(int p_line, int p_column, const Point2 &p_anchor = Point2(-1, -1));
	// Opens the card of the caret, as the shortcut does.
	bool show_at_caret();
	void hide_card();
	bool is_showing() const;
	bool is_pending() const { return pending.x >= 0; }
	bool is_sticky() const { return sticky; }
	const HtmlUI::LangHoverCard &get_card() const { return card; }
	// What the popup shows, as the label's own text (no markup).
	String get_shown_text() const;
	// Where the popup is, in the CodeEdit's coordinates, and the label that draws the card.
	Rect2 get_popup_rect() const;
	RichTextLabel *get_label() const { return label; }
	// The seconds the pointer must rest on a token (the default is the project's `gui/timers/tooltip_delay_sec`).
	void set_hover_delay(double p_seconds) { delay = p_seconds; }
	// Reads this project instead of the editor's index (a test).
	void set_snapshot_override(const Ref<HtmlUI::ProjectIndexSnapshot> &p_snapshot) { snapshot_override = p_snapshot; }
	Timer *get_timer() const { return timer; }

	HtmlCodeHover();
};
