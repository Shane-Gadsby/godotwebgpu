/**************************************************************************/
/*  html_ui_changes_pane.cpp                                              */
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

#include "html_ui_changes_pane.h"

#include "core/object/callable_mp.h"
#include "editor/editor_string_names.h"
#include "editor/themes/editor_scale.h"
#include "scene/gui/button.h"
#include "scene/gui/label.h"
#include "scene/gui/rich_text_label.h"

void HtmlUIChangesPane::_bind_methods() {
	ADD_SIGNAL(MethodInfo("revert_requested"));
}

void HtmlUIChangesPane::_notification(int p_what) {
	if (p_what == NOTIFICATION_THEME_CHANGED || p_what == NOTIFICATION_ENTER_TREE) {
		if (view) {
			view->add_theme_font_override("normal_font", get_theme_font(SNAME("source"), EditorStringName(EditorFonts)));
		}
	}
}

void HtmlUIChangesPane::set_changes(const Vector<FileChange> &p_changes) {
	changes = p_changes;
	int added = 0, removed = 0;
	for (const FileChange &c : changes) {
		for (const HtmlUI::StyleDiffLine &l : c.lines) {
			added += l.kind == '+' ? 1 : 0;
			removed += l.kind == '-' ? 1 : 0;
		}
	}
	summary->set_text(changes.is_empty() ? TTR("No changes yet.") : vformat(TTR("Changed: %d added, %d removed"), added, removed));
	revert_button->set_disabled(changes.is_empty());
	view->clear();
	const Color add_color = Color(0.5, 0.85, 0.55);
	const Color remove_color = Color(0.95, 0.5, 0.5);
	const Color dim = Color(0.65, 0.65, 0.7);
	for (const FileChange &c : changes) {
		view->push_bold();
		view->add_text(c.file.get_file());
		view->pop();
		view->push_color(dim);
		view->add_text("  " + c.file);
		view->pop();
		view->add_newline();
		int last = -1;
		for (const HtmlUI::StyleDiffLine &l : c.lines) {
			const int at = l.new_line > 0 ? l.new_line : l.old_line;
			if (last >= 0 && at > last + 1 && l.kind != '-') {
				view->push_color(dim);
				view->add_text(vformat("@@ line %d", at));
				view->pop();
				view->add_newline();
			}
			last = at;
			view->push_color(l.kind == '+' ? add_color : (l.kind == '-' ? remove_color : dim));
			view->add_text(String::chr(l.kind) + " " + l.text.replace("\t", "    "));
			view->pop();
			view->add_newline();
		}
		view->add_newline();
	}
}

Vector<String> HtmlUIChangesPane::describe() const {
	Vector<String> out;
	for (const FileChange &c : changes) {
		out.push_back("file " + c.file);
		for (const HtmlUI::StyleDiffLine &l : c.lines) {
			out.push_back(String::chr(l.kind) + l.text);
		}
	}
	return out;
}

HtmlUIChangesPane::HtmlUIChangesPane() {
	HBoxContainer *bar = memnew(HBoxContainer);
	add_child(bar);
	summary = memnew(Label);
	summary->set_h_size_flags(SIZE_EXPAND_FILL);
	summary->set_text_overrun_behavior(TextServer::OVERRUN_TRIM_ELLIPSIS);
	bar->add_child(summary);
	revert_button = memnew(Button);
	revert_button->set_text(TTR("Revert all"));
	revert_button->set_tooltip_text(TTR("Put every file back as it was when this session first touched it."));
	revert_button->connect(SceneStringName(pressed), callable_mp(this, &HtmlUIChangesPane::test_revert));
	bar->add_child(revert_button);
	view = memnew(RichTextLabel);
	view->set_v_size_flags(SIZE_EXPAND_FILL);
	view->set_selection_enabled(true);
	view->set_use_bbcode(false);
	add_child(view);
	set_changes(Vector<FileChange>());
}
