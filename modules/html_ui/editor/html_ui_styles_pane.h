/**************************************************************************/
/*  html_ui_styles_pane.h                                                 */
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

#include "style_complete.h"
#include "value_editors.h"

#include "scene/gui/box_container.h"
#include "scene/gui/line_edit.h"
#include "scene/gui/named_color_source.h"

class Button;
class MenuButton;
class CodeEdit;
class ColorPicker;
class ColorPresetButton;
class HtmlUIValueEditorPopup;
class PanelContainer;
class PopupPanel;
class Label;
class Tree;
class ScrollContainer;

// A declaration's name or value, edited in place as in the browsers' dev tools: no frame until it has focus, struck through when the
// cascade overrides it, Esc puts back what was there.
class HtmlUIStyleField : public LineEdit {
	GDCLASS(HtmlUIStyleField, LineEdit);

	bool strike = false;
	bool styled = false;
	bool steppable = false;
	bool completion_open = false;
	String committed;

protected:
	void _notification(int p_what);
	static void _bind_methods();

public:
	// While the pane's suggestion list is open, the keys that drive it (Up, Down, Page Up, Page Down, Tab, Enter, Esc) go to the pane as
	// `completion_key(keycode, shift)` and not to the text. Tab and Shift+Tab otherwise are `tabbed(backwards)` (the next or the previous
	// name and value, as in the dev tools), and Ctrl+Space asks for the list (`completion_requested`).
	void set_completion_open(bool p_open) { completion_open = p_open; }
	bool is_completion_open() const { return completion_open; }
	virtual void gui_input(const Ref<InputEvent> &p_event) override;
	// A field is as wide as its text, but never wider than a quarter of a screen: a long value (a transition list) is clipped in the row and
	// scrolls inside the field when it is edited, so it does not push the rule's file:line link and its brace out of the pane.
	virtual Size2 get_minimum_size() const override;
	void set_strike(bool p_strike);
	// A value field steps the number at the caret with Up and Down (1; Shift 10, Alt 0.1, Ctrl 100) and says so with `stepped`.
	void set_steppable(bool p_steppable) { steppable = p_steppable; }
	bool step(double p_amount); // What a key press does; false when the text has no number.
	// The text the page has: what Esc brings back, and what a blur compares with.
	void set_committed(const String &p_text);
	const String &get_committed() const { return committed; }
	bool is_dirty() const { return get_text() != committed; }
	HtmlUIStyleField();
};

// The Styles pane of the UI main screen and of the debugger's HTML UI tab: the rules that match the selected element, strongest
// first, then what its ancestors pass down. Rows edit in place; every change is a `style_op` signal the host turns into a text patch
// of the source file (style_patch.h) and the same text for the running page. The pane holds no document state of its own: the host
// hands it new sections (style_model.h) after every change.
//
//   style_op(edit: Dictionary)           {kind, rule, decl, name, value, selector}, see HtmlUI::StyleModel::make_request()
//   source_requested(file, line)         the user clicked a rule's file:line
class HtmlUIStylesPane : public VBoxContainer {
	GDCLASS(HtmlUIStylesPane, VBoxContainer);

	struct Row {
		Dictionary rule;
		Dictionary decl;
		Control *line = nullptr;
		class CheckBox *check = nullptr;
		// A swatch for each colour of the value (a var() that resolves to one counts): click to pick another. `swatch` is the first.
		struct Swatch {
			ColorPresetButton *button = nullptr;
			int begin = 0; // Where that colour is in the value: all of it, or one part of a shorthand.
			int end = 0;
		};
		Vector<Swatch> swatches;
		ColorPresetButton *swatch = nullptr;
		Vector<Button *> value_buttons; // One per part of the value an editor applies to (an angle, a shadow, an easing, a gradient).
		HtmlUIStyleField *name = nullptr;
		HtmlUIStyleField *value = nullptr;
		bool is_new = false;
		bool committed = false;
	};
	struct Block {
		Dictionary rule;
		Control *box = nullptr;
		Control *rows_parent = nullptr;
		Control *closing = nullptr;
		String selector;
		bool is_new_rule = false;
		HtmlUIStyleField *selector_field = nullptr;
	};

	LineEdit *filter = nullptr;
	Button *new_rule_button = nullptr;
	Button *source_toggle = nullptr;
	Button *copy_all_button = nullptr;
	MenuButton *force_menu = nullptr;
	ScrollContainer *scroll = nullptr;
	Control *content = nullptr;
	Label *status = nullptr;
	Label *source_label = nullptr;
	CodeEdit *source_view = nullptr;
	Control *source_box = nullptr;

	// The colour picker of the swatches: one popup for the pane, so it survives the rows being rebuilt after every edit. It targets a
	// declaration by its rule's key and property. Choosing a stylesheet variable writes var(--name), any other colour a hex value.
	PopupPanel *color_popup = nullptr;
	ColorPicker *color_picker = nullptr;
	String color_rule_key;
	String color_property;
	int color_swatch = 0; // Which of the row's swatches the picker edits.
	String color_named_variable; // Set by named_color_picked, used (and cleared) by the color_changed that follows it.

	// The editor popup of those buttons (angle dial, shadow, easing curve, gradient bar): one for the pane, like the colour picker. It
	// targets a declaration by its rule's key and property, and the part by its place among the value's editable parts.
	HtmlUIValueEditorPopup *value_popup = nullptr;
	String value_rule_key;
	String value_property;
	int value_span = 0;
	String value_text; // The whole value as the pane last wrote it: the base of the next change.

	Array sections;
	String revealed_key; // The last rule reveal_rule() went to.
	Array deferred_sections;
	bool has_deferred = false;
	String new_rule_selector;
	bool rebuilding = false;
	Vector<Row *> rows;
	Vector<Block *> blocks;
	Vector<int> highlighted_lines;

	// After the next rebuild: put the caret back, or open a blank row.
	String pending_rule_key;
	String pending_property;
	int pending_column = 0; // 1 name, 2 value.
	int pending_caret = -1; // With a column: put the caret here instead of selecting the text (an arrow key stepped the number).
	bool pending_new_row = false;

	// The suggestion list of a field being typed in (task 732): property names for a name, keywords, functions and var(--name) for a
	// value, from the same tables as the Source view's completion. One list for the pane; it hangs under the field being edited.
	PanelContainer *complete_panel = nullptr;
	Tree *complete_tree = nullptr;
	HtmlUI::StyleSuggestions suggestions;
	int complete_row = -1;
	bool complete_name = false;
	int complete_selected = 0;
	String complete_typed; // The text up to the caret the list was made for.

	void _field_typed(const String &p_text, int p_row, bool p_name);
	void _complete_open(int p_row, bool p_name);
	void _complete_close();
	void _complete_fit();
	void _complete_select(int p_index);
	bool _complete_accept();
	void _complete_key(int p_keycode, bool p_shift, int p_row, bool p_name);
	void _complete_clicked();
	void _complete_requested(int p_row, bool p_name);
	bool _complete_mouse_inside() const;
	HtmlUIStyleField *_complete_field() const;
	// Tab and Shift+Tab: accept what the list offers, write the field, and move to the next (or previous) name and value; after the last
	// value of a rule a blank declaration opens.
	void _field_tabbed(bool p_back, int p_row, bool p_name);
	void _apply_pending();
	int _neighbour_row(int p_row, int p_step) const;

	void _clear();
	void _rebuild();
	void _add_section_title(const String &p_title);
	int _add_rule_block(const Dictionary &p_rule, bool p_new_rule = false);
	int _add_row(Block *p_block, const Dictionary &p_decl, bool p_new);
	Block *_block_for_key(const String &p_key) const;
	void _apply_filter();
	void _emit_edit(const String &p_kind, const Dictionary &p_rule, const Dictionary &p_decl, const String &p_name = String(), const String &p_value = String(), const String &p_selector = String());

	// Row and block arguments are indices: the signals carry them (a widget struct is no Variant).
	void _commit_name(int p_row, bool p_enter);
	void _commit_value(int p_row, bool p_enter);
	void _commit_new(int p_row, bool p_from_blur);
	void _cancel_new(int p_row);
	void _remove_row(int p_row);
	void _toggled(bool p_on, int p_row);
	void _name_submitted(const String &p_text, int p_row);
	void _value_submitted(const String &p_text, int p_row);
	void _value_stepped(int p_row);
	void _copy_rule(int p_block);
	void _copy_all();
	void _force_menu_pressed(int p_id);
	void _name_blur(int p_row);
	void _value_blur(int p_row);
	void _add_pressed(int p_block);
	void _location_pressed(const String &p_file, int p_line);
	void _new_rule_pressed();
	void _new_rule_commit(int p_block, bool p_from_blur);
	void _field_focus_exited();
	void _flush_deferred();
	void _source_toggled(bool p_on);
	void _color_swatch_pressed(int p_row, int p_swatch);
	void _color_named_picked(const String &p_name, const Ref<NamedColorSource> &p_source, const Dictionary &p_entry);
	void _color_changed(const Color &p_color);
	Row *_find_color_row() const;
	void _ensure_color_popup();
	void _value_editor_pressed(int p_row, int p_span);
	void _value_editor_changed(const String &p_text);
	Row *_find_value_row() const;
	void _refresh_value_popup();
	Row *_find_row(const String &p_selector, const String &p_property, bool p_disabled = false, bool p_inherited = false) const;

protected:
	static void _bind_methods();
	void _notification(int p_what);

public:
	void set_sections(const Array &p_sections);
	Array get_sections() const { return sections; }
	// Scrolls to the rule with this key (Block rule["key"]) and flashes it: where the Computed pane's "show this declaration's rule" goes.
	// False when no such rule is shown.
	bool reveal_rule(const String &p_key);
	const String &get_revealed_rule() const { return revealed_key; }
	// The selector "New style rule" starts from (#id, .class or the tag of the selected element).
	void set_new_rule_selector(const String &p_selector) { new_rule_selector = p_selector; }
	// Whether the user is in the middle of typing in a field: a new set of sections waits until they leave it.
	bool is_editing() const;
	void set_status(const String &p_text, bool p_error = false);
	// The file the last edit went to, with the lines it touched (1-based, inclusive), in the file view under the rules.
	void show_source(const String &p_file, const String &p_text, int p_from_line, int p_to_line);
	void show_source_at(const String &p_file, const String &p_text, int p_line);
	void clear_source();
	CodeEdit *get_source_view() const { return source_view; }

	// What the pane shows, one line per row, for the tests: `selector | property: value | flags` (flags: struck, off, ua).
	Vector<String> describe_rows() const;
	// The rules shown, one line each, for the tests: `selector | location | declarations (switched-off ones included)`, then ` inherited`
	// for a rule under an "Inherited from" title. A rule with nothing in it is a line with 0.
	Vector<String> describe_rules() const;
	String get_status_text() const;
	// The tests make the edits a user makes in a row; each returns false when no such row is shown.
	// p_inherited: the row of an "Inherited from" section (the same selector can be in both).
	bool test_set_value(const String &p_selector, const String &p_property, const String &p_value, bool p_inherited = false);
	bool test_set_name(const String &p_selector, const String &p_property, const String &p_name, bool p_inherited = false);
	bool test_toggle(const String &p_selector, const String &p_property, bool p_inherited = false);
	bool test_remove(const String &p_selector, const String &p_property, bool p_inherited = false);
	// The arrow key on a value: steps the number at the caret by p_amount and commits it, like Up (+1) or Shift+Down (-10).
	bool test_step(const String &p_selector, const String &p_property, double p_amount, bool p_inherited = false);
	// What the tooltip of a declaration's name says (why it lost, or what its selector weighs), "" when there is no such row.
	String test_get_tooltip(const String &p_selector, const String &p_property, bool p_inherited = false) const;
	// The text Copy puts on the clipboard for a rule, and for all of the element's declarations.
	String test_copy_rule(const String &p_selector, bool p_inherited = false);
	String test_copy_all();
	bool test_add(const String &p_selector, const String &p_name, const String &p_value, bool p_inherited = false);
	// Typing in a field (p_name: the name, else the value) of an existing declaration: the text is put in the field and the suggestion
	// list opens as it does for a person typing; returns the labels it offers, best first (empty: no list).
	Vector<String> test_type(const String &p_selector, const String &p_property, bool p_name, const String &p_text, bool p_inherited = false);
	// The list's selected item moves by p_step (Down is +1), and Enter or Tab accepts it; false when no list is open.
	bool test_complete_move(int p_step);
	bool test_complete_accept();
	bool test_complete_open() const;
	// Tab or Shift+Tab pressed in a field of an existing declaration.
	bool test_tab(const String &p_selector, const String &p_property, bool p_name, bool p_back, bool p_inherited = false);
	// A key pressed in a field (it takes the focus first): what a person's keyboard does, Tab, Enter, Esc and the arrows included.
	bool test_key(const String &p_selector, const String &p_property, bool p_name, Key p_key, bool p_shift = false, bool p_inherited = false);
	// Puts text in a field as typing would have left it, without writing it.
	bool test_set_field(const String &p_selector, const String &p_property, bool p_name, const String &p_text, bool p_inherited = false);
	// The text of a field, and which field has focus: `selector | property | name` or `value` (empty when none has).
	String test_get_field(const String &p_selector, const String &p_property, bool p_name, bool p_inherited = false) const;
	String test_get_focus() const;
	// The at-rules shown above a rule, outermost first (`@media (min-width: 640px)`).
	Vector<String> test_get_conditions(const String &p_selector, bool p_inherited = false) const;
	bool test_new_rule(const String &p_selector, const String &p_name, const String &p_value);
	// The pick a user makes in the swatch's colour picker: a free colour, or (p_variable not empty) a stylesheet variable, which
	// the picker offers with the colour it has. False when no such row has a swatch.
	// p_swatch is which colour of the value (0 the first).
	bool test_pick_color(const String &p_selector, const String &p_property, const Color &p_color, const String &p_variable = String(), int p_swatch = 0);
	// Whether the row shows a colour swatch, and its colour.
	bool test_get_swatch(const String &p_selector, const String &p_property, Color &r_color, int p_swatch = 0) const;
	int test_get_swatch_count(const String &p_selector, const String &p_property) const;
	ColorPicker *get_color_picker() const { return color_picker; }
	// The value editors (angle, shadow, easing, gradient): how many buttons a declaration's row has, and a click on one, which
	// opens the popup for the test to drive (null when there is no such row or part).
	int test_value_editor_count(const String &p_selector, const String &p_property, bool p_inherited = false) const;
	HtmlUIValueEditorPopup *test_open_value_editor(const String &p_selector, const String &p_property, int p_index = 0, bool p_inherited = false);
	HtmlUIValueEditorPopup *get_value_popup() const { return value_popup; }

	// The ":hov" menu: hold :hover, :active or :focus on the selected element of the page (the host asks the view). The checks go back to
	// off, without a signal, when another element is selected.
	void clear_forced_state();
	void test_set_forced_state(bool p_hover, bool p_active, bool p_focus);
	HtmlUIStylesPane();
	~HtmlUIStylesPane();
};
