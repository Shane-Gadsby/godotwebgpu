/**************************************************************************/
/*  html_go_to.cpp                                                        */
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

#include "html_go_to.h"

#include "editor_html_language.h"
#include "html_code_editor.h"

#include "core/input/input_event.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "editor/editor_interface.h"
#include "editor/editor_node.h"
#include "editor/editor_string_names.h"
#include "editor/gui/filter_line_edit.h"
#include "editor/script/script_editor_plugin.h"
#include "editor/settings/editor_command_palette.h"
#include "editor/settings/editor_settings.h"
#include "editor/themes/editor_scale.h"
#include "scene/gui/box_container.h"
#include "scene/gui/code_edit.h"
#include "scene/gui/label.h"
#include "scene/gui/tree.h"

using namespace HtmlUI;

static StringName goto_icon(LangGotoKind p_kind) {
	switch (p_kind) {
		case GOTO_CLASS:
			return SNAME("Groups");
		case GOTO_ID:
			return SNAME("Key");
		case GOTO_CUSTOM_PROPERTY:
			return SNAME("Variant");
		case GOTO_KEYFRAMES:
			return SNAME("Animation");
		case GOTO_FONT_FAMILY:
			return SNAME("Font");
		case GOTO_COMPONENT:
			return SNAME("PackedScene");
		case GOTO_HANDLER:
			return SNAME("MemberMethod");
		case GOTO_MEMBER:
			return SNAME("MemberProperty");
		case GOTO_RULE:
			return SNAME("StyleBoxFlat");
		case GOTO_AT_RULE:
			return SNAME("Object");
		default:
			return SNAME("Object");
	}
}

static String short_path(const String &p_path) {
	return p_path.begins_with("res://") ? p_path.trim_prefix("res://") : p_path;
}

// ---- The dialog ----

HtmlGoToDialog::HtmlGoToDialog() {
	set_title(TTR("Go to Symbol"));
	set_ok_button_text(TTR("Go"));
	set_min_size(Size2(640, 420) * EDSCALE);

	VBoxContainer *box = memnew(VBoxContainer);
	add_child(box);

	search = memnew(FilterLineEdit);
	search->set_placeholder(TTR("Class, id, custom property, keyframes, component, handler or rule"));
	search->set_clear_button_enabled(true);
	search->set_accessibility_name(TTRC("Go to Symbol"));
	search->connect(SceneStringName(text_changed), callable_mp(this, &HtmlGoToDialog::_text_changed));
	box->add_child(search);

	tree = memnew(Tree);
	tree->set_auto_translate_mode(AUTO_TRANSLATE_MODE_DISABLED);
	tree->set_columns(2);
	tree->set_hide_root(true);
	tree->set_hide_folding(true);
	tree->set_column_titles_visible(false);
	tree->set_column_expand(0, true);
	tree->set_column_expand_ratio(0, 3);
	tree->set_column_expand(1, true);
	tree->set_column_expand_ratio(1, 2);
	tree->set_column_clip_content(0, true);
	tree->set_column_clip_content(1, true);
	tree->set_select_mode(Tree::SELECT_ROW);
	tree->set_v_size_flags(Control::SIZE_EXPAND_FILL);
	tree->set_custom_minimum_size(Size2(0, 260 * EDSCALE));
	tree->connect("item_activated", callable_mp(this, &HtmlGoToDialog::_item_activated));
	box->add_child(tree);
	search->set_forward_control(tree);

	status = memnew(Label);
	status->set_theme_type_variation("HeaderSmall");
	box->add_child(status);

	connect(SceneStringName(confirmed), callable_mp(this, &HtmlGoToDialog::_confirmed));
	register_text_enter(search);
}

void HtmlGoToDialog::_bind_methods() {}

void HtmlGoToDialog::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_VISIBILITY_CHANGED: {
			if (EditorHtmlLanguage *language = EditorHtmlLanguage::get_singleton()) {
				const Callable changed = callable_mp(this, &HtmlGoToDialog::_index_changed);
				if (is_visible()) {
					if (!language->is_connected(SNAME("index_changed"), changed)) {
						language->connect(SNAME("index_changed"), changed);
					}
				} else if (language->is_connected(SNAME("index_changed"), changed)) {
					language->disconnect(SNAME("index_changed"), changed);
				}
			}
		} break;
	}
}

// What the index holds of the file being edited may be older than its text on screen: the open editor's own analysis is put in.
void HtmlGoToDialog::_sync_active_buffer() {
	EditorHtmlLanguage *language = EditorHtmlLanguage::get_singleton();
	ScriptEditor *script_editor = ScriptEditor::get_singleton();
	if (!language || !script_editor) {
		return;
	}
	ScriptEditorBase *current = script_editor->get_current_editor();
	CodeEdit *code_edit = current ? Object::cast_to<CodeEdit>(current->get_base_editor()) : nullptr;
	HtmlCodeEditor *html = HtmlCodeEditor::get_for(code_edit);
	if (!html || !html->is_active() || !html->get_path().begins_with("res://")) {
		return;
	}
	const Ref<LangDocument> indexed = language->get_snapshot()->get_document(html->get_path());
	if (indexed.is_valid() && indexed->get_text() == code_edit->get_text()) {
		return;
	}
	language->update_buffer(html->get_path(), code_edit->get_text(), code_edit->get_version());
}

void HtmlGoToDialog::_refresh_entries() {
	EditorHtmlLanguage *language = EditorHtmlLanguage::get_singleton();
	if (!language) {
		entries.clear();
		return;
	}
	const Ref<ProjectIndexSnapshot> snapshot = language->get_snapshot();
	if (snapshot->get_generation() == entries_generation) {
		return;
	}
	entries = lang_collect_goto_entries(**snapshot);
	entries_generation = snapshot->get_generation();
}

void HtmlGoToDialog::_index_changed() {
	_refresh_entries();
	_update_list();
}

String HtmlGoToDialog::get_status() const {
	return status ? status->get_text() : String();
}

void HtmlGoToDialog::_update_list() {
	const String query = search->get_text();
	Vector<Vector<int>> positions;
	shown = lang_goto_search(entries, query, MAX_RESULTS, &positions);
	tree->clear();
	TreeItem *root = tree->create_item();
	const Color dim = get_theme_color(SNAME("font_disabled_color"), EditorStringName(Editor));
	for (int index : shown) {
		const LangGotoEntry &entry = entries[index];
		TreeItem *item = tree->create_item(root);
		item->set_text(0, entry.display);
		item->set_icon(0, get_editor_theme_icon(goto_icon(entry.kind)));
		String detail = String(lang_goto_kind_name(entry.kind)) + "  " + short_path(entry.file) + ":" + itos(entry.line);
		if (entry.kind != GOTO_RULE && entry.kind != GOTO_AT_RULE) {
			if (entry.declarations > 1) {
				detail += vformat(TTR("  (%d declarations"), entry.declarations) + (entry.usages ? vformat(TTR(", %d uses)"), entry.usages) : ")");
			} else if (entry.usages) {
				detail += vformat(TTR("  (%d uses)"), entry.usages);
			}
		}
		item->set_text(1, detail);
		item->set_custom_color(1, dim);
		item->set_tooltip_text(0, entry.detail.is_empty() ? short_path(entry.file) : entry.detail);
	}
	if (root->get_first_child()) {
		root->get_first_child()->select(0);
	}
	String text;
	EditorHtmlLanguage *language = EditorHtmlLanguage::get_singleton();
	if (language && !language->has_scanned()) {
		text = TTR("Indexing the project...");
	} else if (entries.is_empty()) {
		text = TTR("No HTML or CSS symbols in the project.");
	} else if (query.strip_edges().is_empty()) {
		text = vformat(TTR("%d symbols. Type to search."), entries.size());
	} else {
		text = vformat(TTR("%d of %d symbols."), shown.size(), entries.size());
	}
	status->set_text(text);
	get_ok_button()->set_disabled(shown.is_empty());
}

void HtmlGoToDialog::_text_changed(const String &p_text) {
	_update_list();
}

void HtmlGoToDialog::_item_activated() {
	_confirmed();
	hide();
}

void HtmlGoToDialog::select_shown(int p_index) {
	TreeItem *item = tree->get_root() ? tree->get_root()->get_child(p_index) : nullptr;
	if (item) {
		item->select(0);
	}
}

void HtmlGoToDialog::confirm() {
	_confirmed();
	hide();
}

void HtmlGoToDialog::_confirmed() {
	TreeItem *item = tree->get_selected();
	if (!item) {
		return;
	}
	const int index = item->get_index();
	if (index < 0 || index >= shown.size()) {
		return;
	}
	const LangGotoEntry entry = entries[shown[index]];
	// After the dialog has gone, so the editor takes the focus it was given.
	callable_mp_static(&HtmlGoTo::open_place).call_deferred(entry.file, entry.line - 1, entry.column - 1, entry.range.is_valid() ? entry.range.length() : 0);
}

void HtmlGoToDialog::set_query(const String &p_query) {
	search->set_text(p_query);
	_update_list();
}

void HtmlGoToDialog::popup_symbols() {
	_sync_active_buffer();
	_refresh_entries();
	search->clear();
	_update_list();
	popup_centered(Size2(640, 420) * EDSCALE);
	search->grab_focus();
}

// ---- The editor's side ----

namespace {

// Listens for the shortcut anywhere in the editor.
class HtmlGoToHost : public ::Node {
	GDCLASS(HtmlGoToHost, ::Node);

	Ref<Shortcut> shortcut;

protected:
	virtual void shortcut_input(const Ref<InputEvent> &p_event) override {
		const Ref<InputEventKey> key = p_event;
		if (key.is_valid() && key->is_pressed() && !key->is_echo() && shortcut.is_valid() && shortcut->matches_event(p_event)) {
			HtmlGoTo::show_symbols();
			get_viewport()->set_input_as_handled();
		}
	}

public:
	void set_shortcut(const Ref<Shortcut> &p_shortcut) { shortcut = p_shortcut; }

	HtmlGoToHost() { set_process_shortcut_input(true); }
};

HtmlGoToDialog *dialog_instance = nullptr;

} // namespace

HtmlGoToDialog *HtmlGoTo::get_dialog(bool p_create) {
	if (!dialog_instance && p_create && EditorNode::get_singleton()) {
		dialog_instance = memnew(HtmlGoToDialog);
		EditorNode::get_singleton()->get_gui_base()->add_child(dialog_instance);
	}
	return dialog_instance;
}

void HtmlGoTo::show_symbols() {
	if (HtmlGoToDialog *dialog = get_dialog(true)) {
		dialog->popup_symbols();
	}
}

void HtmlGoTo::register_with_editor() {
	const Ref<Shortcut> shortcut = ED_SHORTCUT("html_ui/go_to_symbol", TTRC("Go to HTML/CSS Symbol..."), KeyModifierMask::CMD_OR_CTRL | KeyModifierMask::ALT | KeyModifierMask::SHIFT | Key::N);
	if (EditorCommandPalette::get_singleton()) {
		EditorCommandPalette::get_singleton()->add_command(TTR("Go to HTML/CSS Symbol..."), "html_ui/go_to_symbol", callable_mp_static(&HtmlGoTo::show_symbols), shortcut);
	}
	if (EditorNode::get_singleton()) {
		HtmlGoToHost *host = memnew(HtmlGoToHost);
		host->set_shortcut(shortcut);
		EditorNode::get_singleton()->get_gui_base()->add_child(host);
	}
}

void HtmlGoTo::open_place(const String &p_file, int p_line, int p_column, int p_length) {
	ScriptEditor *script_editor = ScriptEditor::get_singleton();
	if (!script_editor || p_file.is_empty()) {
		return;
	}
	if (EditorInterface::get_singleton()) {
		EditorInterface::get_singleton()->set_main_screen_editor("Script");
	}
	const Ref<Resource> resource = script_editor->open_file(p_file);
	if (resource.is_null()) {
		return;
	}
	script_editor->edit(resource, p_line, p_column, true);
	ScriptEditorBase *current = script_editor->get_current_editor();
	CodeEdit *code_edit = current ? Object::cast_to<CodeEdit>(current->get_base_editor()) : nullptr;
	if (code_edit && p_line >= 0 && p_line < code_edit->get_line_count() && p_length > 0 && p_column + p_length <= code_edit->get_line(p_line).length()) {
		code_edit->select(p_line, p_column, p_line, p_column + p_length);
	}
}
