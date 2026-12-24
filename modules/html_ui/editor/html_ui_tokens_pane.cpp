/**************************************************************************/
/*  html_ui_tokens_pane.cpp                                               */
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

#include "html_ui_tokens_pane.h"

#include "stylesheet_colors.h"

#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "editor/themes/editor_scale.h"
#include "scene/gui/button.h"
#include "scene/gui/color_picker.h"
#include "scene/gui/grid_container.h"
#include "scene/gui/label.h"
#include "scene/gui/line_edit.h"
#include "scene/gui/spin_box.h"

using namespace HtmlUI;

void HtmlUITokensPane::_bind_methods() {
	ClassDB::bind_method(D_METHOD("describe"), &HtmlUITokensPane::describe);
	ClassDB::bind_method(D_METHOD("get_token_count"), &HtmlUITokensPane::get_token_count);
	ClassDB::bind_method(D_METHOD("test_edit", "selector", "name", "value"), &HtmlUITokensPane::test_edit);
	ADD_SIGNAL(MethodInfo("import_requested"));
	ADD_SIGNAL(MethodInfo("token_edited", PropertyInfo(Variant::STRING, "file"), PropertyInfo(Variant::STRING, "selector"), PropertyInfo(Variant::STRING, "name"), PropertyInfo(Variant::STRING, "value")));
}

HtmlUITokensPane::HtmlUITokensPane() {
	set_name(TTR("Tokens"));
	summary = memnew(Label);
	summary->set_autowrap_mode(TextServer::AUTOWRAP_WORD_SMART);
	add_child(summary);
	Button *import = memnew(Button);
	import->set_text(TTR("Import Design Tokens..."));
	import->set_tooltip_text(TTR("Brings the variables of a Figma, Tokens Studio or other W3C Design Tokens export (.tokens.json) into a style sheet."));
	import->set_h_size_flags(Control::SIZE_SHRINK_BEGIN);
	import->connect(SceneStringName(pressed), callable_mp(this, &HtmlUITokensPane::_import_pressed));
	add_child(import);
	list = memnew(VBoxContainer);
	list->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	add_child(list);
}

void HtmlUITokensPane::set_sheets(const Vector<Sheet> &p_sheets) {
	Vector<Vector<DesignToken>> all;
	String signature;
	int count = 0;
	for (const Sheet &s : p_sheets) {
		const Vector<DesignToken> tokens = DesignTokens::read(s.text);
		all.push_back(tokens);
		signature += "@" + s.file + "\n";
		for (const DesignToken &t : tokens) {
			signature += vformat("%s|%s|%d|%d\n", t.selector, t.name, int(t.kind), int(t.alias));
			count++;
		}
	}
	if (signature != structure) {
		structure = signature;
		_build(p_sheets, all);
		return;
	}
	// The same controls: only the values changed. A field the user is in keeps what they typed.
	updating = true;
	for (int s = 0; s < all.size(); s++) {
		for (const DesignToken &t : all[s]) {
			// The rows are grouped by kind, not in the file's order: find the row by what the token is called.
			Row *found = nullptr;
			for (int i = 0; i < rows.size(); i++) {
				if (rows[i].file == p_sheets[s].file && rows[i].token.selector == t.selector && rows[i].token.name == t.name) {
					found = &rows.write[i];
					break;
				}
			}
			if (!found) {
				continue;
			}
			Row &row = *found;
			row.token = t;
			if (ColorPickerButton *c = Object::cast_to<ColorPickerButton>(row.editor)) {
				Color color;
				if (EditorStylesheetColors::value_to_color(t.value, row.file, color) && c->get_pick_color() != color) {
					c->set_pick_color(color);
				}
			} else if (SpinBox *sp = Object::cast_to<SpinBox>(row.editor)) {
				double n = 0;
				String unit;
				if (DesignTokens::parse_number(t.value, n, unit)) {
					sp->set_value_no_signal(n);
				}
			} else if (LineEdit *le = Object::cast_to<LineEdit>(row.editor)) {
				if (!le->has_focus() && le->get_text() != t.value) {
					le->set_text(t.value);
				}
			}
		}
	}
	updating = false;
}

void HtmlUITokensPane::_build(const Vector<Sheet> &p_sheets, const Vector<Vector<DesignToken>> &p_tokens) {
	while (list->get_child_count() > 0) {
		Node *c = list->get_child(0);
		list->remove_child(c);
		memdelete(c);
	}
	rows.clear();
	updating = true;
	int total = 0;
	for (const Vector<DesignToken> &t : p_tokens) {
		total += t.size();
	}
	if (total == 0) {
		summary->set_text(p_sheets.is_empty() ? TTR("The page links no style sheet, so there are no design tokens to edit.") : TTR("The sheets the page links declare no design tokens. Tokens are custom properties (--name: value) in :root, html, body or a theme variant such as [data-theme=\"dark\"]."));
		updating = false;
		return;
	}
	summary->set_text(vformat(TTR("%d design tokens. A change is written to the sheet at once and the page redraws."), total));
	for (int s = 0; s < p_sheets.size(); s++) {
		if (p_tokens[s].is_empty()) {
			continue;
		}
		Label *file = memnew(Label);
		file->set_text(p_sheets[s].file.get_file());
		file->set_tooltip_text(p_sheets[s].file);
		file->set_mouse_filter(Control::MOUSE_FILTER_PASS);
		file->add_theme_color_override(SceneStringName(font_color), Color(0.7, 0.8, 1.0));
		list->add_child(file);
		for (int kind = 0; kind < 4; kind++) {
			GridContainer *grid = nullptr;
			for (const DesignToken &t : p_tokens[s]) {
				if (int(t.kind) != kind) {
					continue;
				}
				if (!grid) {
					Label *title = memnew(Label);
					title->set_text(TTR(DesignTokens::kind_name(DesignToken::Kind(kind))));
					title->set_modulate(Color(1, 1, 1, 0.75));
					list->add_child(title);
					grid = memnew(GridContainer);
					grid->set_columns(3);
					grid->set_h_size_flags(Control::SIZE_EXPAND_FILL);
					list->add_child(grid);
				}
				const int index = rows.size();
				Row row;
				row.file = p_sheets[s].file;
				row.token = t;
				Label *name = memnew(Label);
				name->set_text(t.name);
				name->set_custom_minimum_size(Size2(150, 0) * EDSCALE);
				grid->add_child(name);
				Control *editor = nullptr;
				Color color;
				double number = 0;
				String unit;
				if (t.kind == DesignToken::COLOUR && !t.alias && EditorStylesheetColors::value_to_color(t.value, row.file, color)) {
					ColorPickerButton *b = memnew(ColorPickerButton);
					b->set_edit_alpha(true);
					b->get_picker()->set_deferred_mode(true);
					b->set_custom_minimum_size(Size2(120, 24) * EDSCALE);
					b->set_pick_color(color);
					b->set_text(t.value);
					b->connect("color_changed", callable_mp(this, &HtmlUITokensPane::_color_changed).bind(index));
					editor = b;
				} else if (t.kind == DesignToken::SIZE && !t.alias && DesignTokens::parse_number(t.value, number, unit)) {
					SpinBox *sp = memnew(SpinBox);
					sp->set_min(-100000);
					sp->set_max(100000);
					sp->set_step(unit == "px" || unit == "%" || unit == "ms" || unit == "deg" || unit == "pt" ? 1.0 : 0.05);
					sp->set_suffix(unit);
					sp->set_custom_minimum_size(Size2(120, 0) * EDSCALE);
					sp->set_value_no_signal(number);
					sp->connect(SceneStringName(value_changed), callable_mp(this, &HtmlUITokensPane::_number_changed).bind(index));
					editor = sp;
				} else {
					LineEdit *le = memnew(LineEdit);
					le->set_text(t.value);
					le->set_h_size_flags(Control::SIZE_EXPAND_FILL);
					le->set_custom_minimum_size(Size2(200, 0) * EDSCALE);
					le->connect("text_submitted", callable_mp(this, &HtmlUITokensPane::_text_submitted).bind(index));
					le->connect(SceneStringName(focus_exited), callable_mp(this, &HtmlUITokensPane::_text_focus_exited).bind(index));
					editor = le;
				}
				editor->set_tooltip_text(t.alias ? vformat(TTR("%s is an alias: it follows the token it names. Edit the text to point it elsewhere."), t.name) : t.name + ": " + t.value);
				grid->add_child(editor);
				Label *where = memnew(Label);
				where->set_text(t.selector == ":root" ? String() : t.selector);
				where->set_modulate(Color(1, 1, 1, 0.6));
				where->set_text_overrun_behavior(TextServer::OVERRUN_TRIM_ELLIPSIS);
				where->set_custom_minimum_size(Size2(100, 0) * EDSCALE);
				grid->add_child(where);
				row.editor = editor;
				rows.push_back(row);
			}
		}
	}
	updating = false;
}

void HtmlUITokensPane::_import_pressed() {
	emit_signal(SNAME("import_requested"));
}

void HtmlUITokensPane::_edited(int p_row, const String &p_value) {
	if (updating || p_row < 0 || p_row >= rows.size()) {
		return;
	}
	const Row &row = rows[p_row];
	String value = p_value.strip_edges();
	if (value.is_empty() || value == row.token.value) {
		return;
	}
	emit_signal(SNAME("token_edited"), row.file, row.token.selector, row.token.name, value);
}

void HtmlUITokensPane::_color_changed(const Color &p_color, int p_row) {
	if (updating || p_row < 0 || p_row >= rows.size()) {
		return;
	}
	const String old = rows[p_row].token.value;
	_edited(p_row, EditorStylesheetColors::write_color_in_value(old, 0, old.length(), p_color, String()));
}

void HtmlUITokensPane::_number_changed(double p_value, int p_row) {
	if (updating || p_row < 0 || p_row >= rows.size()) {
		return;
	}
	double n = 0;
	String unit;
	if (DesignTokens::parse_number(rows[p_row].token.value, n, unit)) {
		_edited(p_row, DesignTokens::format_number(p_value) + unit);
	}
}

void HtmlUITokensPane::_text_submitted(const String &p_text, int p_row) {
	_edited(p_row, p_text);
}

void HtmlUITokensPane::_text_focus_exited(int p_row) {
	if (p_row >= 0 && p_row < rows.size()) {
		LineEdit *le = Object::cast_to<LineEdit>(rows[p_row].editor);
		if (le) {
			_edited(p_row, le->get_text());
		}
	}
}

Array HtmlUITokensPane::describe() const {
	Array out;
	for (const Row &r : rows) {
		Dictionary d;
		d["name"] = r.token.name;
		d["kind"] = DesignTokens::kind_name(r.token.kind);
		d["selector"] = r.token.selector;
		d["file"] = r.file;
		d["value"] = r.token.value;
		d["editor"] = r.editor ? r.editor->get_class() : String();
		out.push_back(d);
	}
	return out;
}

bool HtmlUITokensPane::test_edit(const String &p_selector, const String &p_name, const Variant &p_value) {
	for (int i = 0; i < rows.size(); i++) {
		if (rows[i].token.selector != p_selector || rows[i].token.name != p_name) {
			continue;
		}
		if (ColorPickerButton *c = Object::cast_to<ColorPickerButton>(rows[i].editor)) {
			c->set_pick_color(p_value);
			c->emit_signal(SNAME("color_changed"), c->get_pick_color());
		} else if (SpinBox *sp = Object::cast_to<SpinBox>(rows[i].editor)) {
			sp->set_value(p_value);
		} else if (LineEdit *le = Object::cast_to<LineEdit>(rows[i].editor)) {
			le->set_text(p_value);
			le->emit_signal(SNAME("text_submitted"), le->get_text());
		}
		return true;
	}
	return false;
}
