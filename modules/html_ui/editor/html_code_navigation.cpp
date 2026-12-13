/**************************************************************************/
/*  html_code_navigation.cpp                                              */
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

#include "html_code_navigation.h"

#include "editor_html_language.h"
#include "html_code_editor.h"
#include "html_navigation.h"

#include "core/input/input_event.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "editor/editor_string_names.h"
#include "editor/script/script_editor_base.h"
#include "editor/script/script_editor_plugin.h"
#include "editor/settings/editor_settings.h"
#include "editor/themes/editor_scale.h"
#include "scene/gui/code_edit.h"
#include "scene/gui/popup_menu.h"

using namespace HtmlUI;

HtmlCodeNavigation::HtmlCodeNavigation() {
	set_name("HtmlCodeNavigation");
}

void HtmlCodeNavigation::_bind_methods() {
	ClassDB::bind_method(D_METHOD("go_to_declaration", "line", "column"), &HtmlCodeNavigation::go_to_declaration, DEFVAL(-1), DEFVAL(-1));
	ClassDB::bind_method(D_METHOD("find_usages", "line", "column"), &HtmlCodeNavigation::find_usages, DEFVAL(-1), DEFVAL(-1));
	ClassDB::bind_method(D_METHOD("rename", "line", "column"), &HtmlCodeNavigation::rename, DEFVAL(-1), DEFVAL(-1));
	ClassDB::bind_method(D_METHOD("get_file_path"), &HtmlCodeNavigation::get_file_path);
	ClassDB::bind_method(D_METHOD("is_hover_active"), &HtmlCodeNavigation::is_hover_active);
	ClassDB::bind_method(D_METHOD("get_hover_text"), &HtmlCodeNavigation::get_hover_text);
	ClassDB::bind_method(D_METHOD("get_hover_rect"), &HtmlCodeNavigation::get_hover_rect);
	ClassDB::bind_method(D_METHOD("update_hover_at", "position"), &HtmlCodeNavigation::update_hover_at);
	ClassDB::bind_method(D_METHOD("get_chooser"), &HtmlCodeNavigation::get_chooser);
	ClassDB::bind_method(D_METHOD("is_choosing"), &HtmlCodeNavigation::is_choosing);
	ClassDB::bind_method(D_METHOD("get_chooser_count"), &HtmlCodeNavigation::get_chooser_count);
	ClassDB::bind_method(D_METHOD("choose", "index"), &HtmlCodeNavigation::choose);
}

void HtmlCodeNavigation::register_shortcuts() {
	ED_SHORTCUT_ARRAY("html_ui/go_to_declaration", TTRC("Go to Declaration (HTML and CSS)"), { int32_t(KeyModifierMask::CMD_OR_CTRL | Key::B) });
	ED_SHORTCUT_ARRAY("html_ui/find_usages", TTRC("Find Usages (HTML and CSS)"), { int32_t(KeyModifierMask::ALT | Key::F7) });
	ED_SHORTCUT_ARRAY("html_ui/rename", TTRC("Rename (HTML and CSS)"), { int32_t(KeyModifierMask::SHIFT | Key::F6) });
}

HtmlCodeNavigation *HtmlCodeNavigation::get_for(const CodeEdit *p_edit) {
	if (!p_edit) {
		return nullptr;
	}
	for (int i = 0; i < p_edit->get_child_count(true); i++) {
		HtmlCodeNavigation *navigation = Object::cast_to<HtmlCodeNavigation>(p_edit->get_child(i, true));
		if (navigation) {
			return navigation;
		}
	}
	return nullptr;
}

HtmlCodeNavigation *HtmlCodeNavigation::attach(HtmlCodeEditor *p_owner, CodeEdit *p_edit) {
	if (HtmlCodeNavigation *existing = get_for(p_edit)) {
		return existing;
	}
	HtmlCodeNavigation *navigation = memnew(HtmlCodeNavigation);
	p_edit->add_child(navigation, false, Node::INTERNAL_MODE_FRONT);
	navigation->_attach(p_owner, p_edit);
	return navigation;
}

void HtmlCodeNavigation::_attach(HtmlCodeEditor *p_owner, CodeEdit *p_edit) {
	owner = p_owner;
	edit = p_edit;
	edit->connect(SceneStringName(gui_input), callable_mp(this, &HtmlCodeNavigation::_gui_input));
	edit->connect(SceneStringName(draw), callable_mp(this, &HtmlCodeNavigation::_draw_overlay));
	edit->connect(SceneStringName(mouse_exited), callable_mp(this, &HtmlCodeNavigation::_set_hover).bind(false, -1, 0, 0));
	chooser = memnew(PopupMenu);
	chooser->set_hide_on_item_selection(true);
	chooser->connect(SceneStringName(id_pressed), callable_mp(this, &HtmlCodeNavigation::_chooser_pressed));
	add_child(chooser);
	_set_commands(true);
}

// The script editor's Go To, Edit and context menus show these when the text edit has them (TextEditorBase::has_text_command()).
void HtmlCodeNavigation::_set_commands(bool p_on) {
	if (p_on) {
		edit->set_meta(SNAME("go_to_declaration"), callable_mp(this, &HtmlCodeNavigation::_menu_go_to_declaration));
		edit->set_meta(SNAME("find_usages"), callable_mp(this, &HtmlCodeNavigation::_menu_find_usages));
		edit->set_meta(SNAME("rename"), callable_mp(this, &HtmlCodeNavigation::_menu_rename));
	} else {
		edit->remove_meta(SNAME("go_to_declaration"));
		edit->remove_meta(SNAME("find_usages"));
		edit->remove_meta(SNAME("rename"));
	}
}

HtmlCodeNavigation *HtmlCodeNavigation::attach_script(CodeEdit *p_edit, const String &p_path) {
	ERR_FAIL_NULL_V(p_edit, nullptr);
	HtmlCodeNavigation *navigation = get_for(p_edit);
	if (!navigation) {
		navigation = memnew(HtmlCodeNavigation);
		p_edit->add_child(navigation, false, Node::INTERNAL_MODE_FRONT);
		navigation->_attach(nullptr, p_edit);
	}
	navigation->script_path = p_path;
	// A project with no page or style sheet has nothing for these entries to find: the menus of its scripts stay as they were.
	bool has_pages = false;
	if (EditorHtmlLanguage *language = EditorHtmlLanguage::get_singleton()) {
		for (const String &path : language->get_snapshot()->get_paths()) {
			const String ext = path.get_extension().to_lower();
			if (ext == "html" || ext == "htm" || ext == "css") {
				has_pages = true;
				break;
			}
		}
	}
	navigation->_set_commands(has_pages);
	return navigation;
}

void HtmlCodeNavigation::watch_script_editors() {
	if (ScriptEditor::get_singleton()) {
		ScriptEditor::get_singleton()->connect("editor_script_changed", callable_mp_static(&HtmlCodeNavigation::_script_editor_changed));
	}
}

void HtmlCodeNavigation::_script_editor_changed(const Variant &) {
	ScriptEditor *script_editor = ScriptEditor::get_singleton();
	TextEditorBase *editor = script_editor ? Object::cast_to<TextEditorBase>(script_editor->get_current_editor()) : nullptr;
	if (!editor || editor->get_edited_resource().is_null() || !editor->get_code_editor()) {
		return;
	}
	CodeEdit *code_edit = editor->get_code_editor()->get_text_editor();
	if (!code_edit || HtmlCodeEditor::get_for(code_edit)) {
		return; // An .html or .css text has its own.
	}
	const String path = editor->get_edited_resource()->get_path();
	const String ext = path.get_extension().to_lower();
	if (ext == "gd" || ext == "gdb" || ext == "tscn" || ext == "tres") {
		attach_script(code_edit, path);
	}
}

bool HtmlCodeNavigation::_is_ready() const {
	return owner ? owner->is_active() : !script_path.is_empty();
}

String HtmlCodeNavigation::_path() const {
	return owner ? owner->get_path() : script_path;
}

Ref<LangDocument> HtmlCodeNavigation::_get_script_document() {
	const String text = edit->get_text();
	if (script_document.is_null() || script_text != text || script_document->get_path() != script_path) {
		script_text = text;
		script_document = LangDocument::analyse(script_path, text);
	}
	return script_document;
}

void HtmlCodeNavigation::_no_name_here() {
	HtmlNavigation::notify(TTR("There is no name to navigate at the caret."));
}

void HtmlCodeNavigation::_menu_go_to_declaration() {
	if (!go_to_declaration()) {
		_no_name_here();
	}
}

void HtmlCodeNavigation::_menu_find_usages() {
	if (!find_usages()) {
		_no_name_here();
	}
}

void HtmlCodeNavigation::_menu_rename() {
	if (!rename()) {
		_no_name_here();
	}
}

// ---- What is at a position ----

bool HtmlCodeNavigation::_resolve_target(int p_line, int p_column, LangTarget &r_target, bool p_current) {
	if (!_is_ready()) {
		return false;
	}
	Ref<LangDocument> doc;
	if (owner) {
		doc = p_current ? owner->get_current_document() : owner->get_document();
		if (doc.is_null() || (!p_current && !owner->is_document_current())) {
			return false;
		}
	} else {
		doc = _get_script_document();
	}
	const int line = p_line < 0 ? edit->get_caret_line() : p_line;
	const int column = p_line < 0 ? edit->get_caret_column() : p_column;
	if (line >= edit->get_line_count()) {
		return false;
	}
	const int offset = doc->get_lines().offset_at(line, column, doc->get_text());
	r_target = lang_find_target(**doc, offset);
	if (!r_target.valid) {
		return false;
	}
	if (!owner && r_target.symbol.site == SITE_SCRIPT && r_target.symbol.role == ROLE_DECLARATION) {
		// A function or variable of a script is the script editor's own, unless a page names it.
		bool named = false;
		for (const LangPlace &p : HtmlNavigation::collect_usages(**HtmlNavigation::get_snapshot(), r_target)) {
			named = named || (p.role == ROLE_USAGE && p.file != script_path);
		}
		if (!named) {
			r_target = LangTarget();
			return false;
		}
	}
	return true;
}

void HtmlCodeNavigation::_publish_buffer() {
	// The index reads files; this text may not be saved yet.
	EditorHtmlLanguage *language = EditorHtmlLanguage::get_singleton();
	if (!language || !_is_ready()) {
		return;
	}
	const String path = _path();
	if (path.is_empty() || path.contains("::") || path == "res://source.html") {
		return;
	}
	const Ref<ProjectIndexSnapshot> snapshot = language->get_snapshot();
	const Ref<LangDocument> doc = snapshot->get_document(path);
	const String text = edit->get_text();
	if (doc.is_null() || doc->get_text() != text) {
		language->update_buffer(path, text);
	}
}

// ---- The commands ----

void HtmlCodeNavigation::_open(const LangPlace &p_place) {
	if (p_place.file == _path() && !p_place.whole_file) {
		const int line = CLAMP(p_place.line - 1, 0, edit->get_line_count() - 1);
		edit->unfold_line(line);
		edit->deselect();
		edit->set_caret_line(line);
		edit->set_caret_column(p_place.column);
		edit->select(line, p_place.column, line, MAX(p_place.end_column, p_place.column));
		edit->center_viewport_to_caret();
		edit->grab_focus();
		return;
	}
	HtmlNavigation::open_place(p_place);
}

bool HtmlCodeNavigation::go_to_declaration(int p_line, int p_column) {
	LangTarget target;
	if (!_resolve_target(p_line, p_column, target, true)) {
		return false;
	}
	_publish_buffer();
	HtmlNavigation::sync_buffers();
	const Ref<ProjectIndexSnapshot> snapshot = HtmlNavigation::get_snapshot();
	const int line = p_line < 0 ? edit->get_caret_line() : p_line;
	const int column = p_line < 0 ? edit->get_caret_column() : p_column;
	if (target.is_declaration()) {
		// On a declaration the way on is to what uses it, as in Rider.
		Vector<LangPlace> uses;
		for (const LangPlace &p : HtmlNavigation::collect_usages(**snapshot, target)) {
			if (p.file == target.path && p.range == target.symbol.range) {
				continue;
			}
			uses.push_back(p);
		}
		if (uses.is_empty()) {
			HtmlNavigation::notify(vformat(TTR("Nothing else uses %s."), HtmlNavigation::describe_target(target)));
		} else if (uses.size() == 1) {
			_open(uses[0]);
		} else {
			HtmlNavigation::show_usages(target);
		}
		return true;
	}
	const Vector<LangPlace> decls = lang_find_declarations(**snapshot, target);
	if (decls.is_empty()) {
		HtmlNavigation::notify(vformat(TTR("No declaration of %s found in the project."), HtmlNavigation::describe_target(target)));
	} else if (decls.size() == 1) {
		_open(decls[0]);
	} else {
		_show_chooser(decls, line, column);
	}
	return true;
}

bool HtmlCodeNavigation::find_usages(int p_line, int p_column) {
	LangTarget target;
	if (!_resolve_target(p_line, p_column, target, true)) {
		return false;
	}
	_publish_buffer();
	HtmlNavigation::show_usages(target);
	return true;
}

bool HtmlCodeNavigation::rename(int p_line, int p_column) {
	LangTarget target;
	if (!_resolve_target(p_line, p_column, target, true)) {
		return _rename_tag_pair(p_line, p_column);
	}
	_publish_buffer();
	HtmlNavigation::start_rename(target);
	return true;
}

// A tag that is not a component has no declaration, but its start tag and its end tag are one name.
bool HtmlCodeNavigation::_rename_tag_pair(int p_line, int p_column) {
	if (!owner || !owner->is_active()) {
		return false;
	}
	const Ref<LangDocument> doc = owner->get_current_document();
	if (doc.is_null()) {
		return false;
	}
	const int line = p_line < 0 ? edit->get_caret_line() : p_line;
	const int column = p_line < 0 ? edit->get_caret_column() : p_column;
	if (line >= edit->get_line_count()) {
		return false;
	}
	const LangTagPair pair = lang_find_tag_pair(**doc, doc->get_lines().offset_at(line, column, doc->get_text()));
	if (!pair.valid) {
		return false;
	}
	_publish_buffer();
	HtmlNavigation::start_tag_pair_rename(_path(), pair);
	return true;
}

// ---- The chooser ----

Rect2 HtmlCodeNavigation::_char_rect(int p_line, int p_column) const {
	// TextEdit::get_rect_at_line_column() answers the glyph before it once the column is past the first (see
	// HtmlCodeEditor::_draw_overlay()), so the rectangle of column c is that of c + 1 until the engine is fixed.
	const int line_length = edit->get_line(p_line).length();
	if (p_column < 0 || p_column >= line_length) {
		return Rect2(-1, -1, 0, 0);
	}
	const bool shifted = line_length < 2 || edit->get_rect_at_line_column(p_line, 0).position.x == edit->get_rect_at_line_column(p_line, 1).position.x;
	return Rect2(edit->get_rect_at_line_column(p_line, p_column + (shifted ? 1 : 0)));
}

void HtmlCodeNavigation::_show_chooser(const Vector<LangPlace> &p_places, int p_line, int p_column) {
	chooser_places = p_places;
	chooser->clear();
	for (int i = 0; i < p_places.size(); i++) {
		const LangPlace &p = p_places[i];
		String what = p.detail.is_empty() ? p.line_text.strip_edges() : p.detail;
		if (what.length() > 80) {
			what = what.substr(0, 80) + String::utf8("…");
		}
		chooser->add_item(p.whole_file ? p.file.get_file() : vformat("%s:%d    %s", p.file.get_file(), p.line, what), i);
		chooser->set_item_tooltip(i, p.file);
	}
	const Rect2 at = _char_rect(MAX(p_line, 0), MAX(p_column, 0));
	const Point2 local = at.position.x >= 0 ? at.position + Point2(0, at.size.y) : edit->get_local_mouse_position();
	chooser->set_position(edit->get_screen_position() + local);
	chooser->reset_size();
	chooser->popup();
}

void HtmlCodeNavigation::_chooser_pressed(int p_index) {
	if (p_index >= 0 && p_index < chooser_places.size()) {
		_open(chooser_places[p_index]);
	}
}

bool HtmlCodeNavigation::is_choosing() const {
	return chooser && chooser->is_visible();
}

// ---- Input ----

bool HtmlCodeNavigation::_handle_key(const Ref<InputEventKey> &p_key) {
	if (!_is_ready()) {
		return false;
	}
	EditorSettings *settings = EditorSettings::get_singleton();
	if (!settings) {
		return false;
	}
	const auto is = [&](const char *p_name) {
		return settings->has_shortcut(p_name) && settings->is_shortcut(p_name, p_key);
	};
	// The script editor's own go to and rename keys stay its own in a script.
	if (is("html_ui/go_to_declaration") || (owner && is("script_text_editor/goto_symbol"))) {
		return go_to_declaration();
	}
	if (is("html_ui/find_usages")) {
		return find_usages();
	}
	if (is("html_ui/rename") || (owner && is("script_text_editor/rename_symbol"))) {
		return rename();
	}
	return false;
}

void HtmlCodeNavigation::_gui_input(const Ref<InputEvent> &p_event) {
	const Ref<InputEventKey> key = p_event;
	if (key.is_valid()) {
		if (key->is_pressed() && _handle_key(key)) {
			edit->accept_event();
		} else if (hover_active && !key->is_command_or_control_pressed()) {
			_set_hover(false);
		}
		return;
	}
	const Ref<InputEventMouseButton> button = p_event;
	if (button.is_valid() && button->is_pressed() && button->get_button_index() == MouseButton::LEFT && button->is_command_or_control_pressed() && _is_ready()) {
		const Point2i at = edit->get_line_column_at_pos(Point2i(button->get_position()), false, false);
		if (at.x >= 0 && at.y >= 0 && go_to_declaration(at.y, at.x)) {
			_set_hover(false);
			edit->accept_event();
		}
		return;
	}
	const Ref<InputEventMouseMotion> motion = p_event;
	if (motion.is_valid()) {
		if (motion->is_command_or_control_pressed() && motion->get_button_mask().is_empty()) {
			_update_hover(motion->get_position());
		} else if (hover_active) {
			_set_hover(false);
		}
	}
}

void HtmlCodeNavigation::_update_hover(const Point2 &p_position) {
	const Point2i at = edit->get_line_column_at_pos(Point2i(p_position), false, false);
	LangTarget target;
	if (at.x < 0 || at.y < 0 || !_resolve_target(at.y, at.x, target, false)) {
		_set_hover(false);
		return;
	}
	// Only a name that has somewhere to go is underlined: a declaration with uses, or a use with a declaration.
	const Ref<ProjectIndexSnapshot> snapshot = HtmlNavigation::get_snapshot();
	bool goes = false;
	if (target.is_declaration()) {
		goes = HtmlNavigation::collect_usages(**snapshot, target).size() > 1;
	} else {
		goes = !lang_find_declarations(**snapshot, target).is_empty();
	}
	const Ref<LangDocument> doc = owner ? owner->get_document() : _get_script_document();
	const LangPosition from = doc->get_lines().position_at(target.symbol.range.begin);
	const LangPosition to = doc->get_lines().position_at(MAX(target.symbol.range.end - 1, target.symbol.range.begin));
	if (!goes || from.line != to.line || target.symbol.range.length() == 0) {
		_set_hover(false);
		return;
	}
	const int line = (!owner || owner->get_document_line(from.line) >= 0) ? from.line : -1;
	_set_hover(line >= 0, line, from.column, to.column + 1);
}

void HtmlCodeNavigation::_set_hover(bool p_active, int p_line, int p_begin, int p_end) {
	if (hover_active == p_active && hover_line == p_line && hover_begin == p_begin && hover_end == p_end) {
		return;
	}
	hover_active = p_active;
	hover_line = p_line;
	hover_begin = p_begin;
	hover_end = p_end;
	edit->queue_redraw();
}

String HtmlCodeNavigation::get_file_path() const {
	return _path();
}

String HtmlCodeNavigation::get_hover_text() const {
	return hover_active ? edit->get_line(hover_line).substr(hover_begin, hover_end - hover_begin) : String();
}

Rect2 HtmlCodeNavigation::get_hover_rect() const {
	if (!hover_active) {
		return Rect2();
	}
	const Rect2 a = _char_rect(hover_line, hover_begin);
	const Rect2 b = _char_rect(hover_line, hover_end - 1);
	return a.position.x < 0 || b.position.x < 0 ? Rect2() : a.merge(b);
}

void HtmlCodeNavigation::_draw_overlay() {
	if (!hover_active || hover_line < 0 || hover_line >= edit->get_line_count()) {
		return;
	}
	const Rect2 rect = get_hover_rect();
	if (rect.size.x <= 0) {
		return;
	}
	const Color accent = edit->get_theme_color(SNAME("accent_color"), EditorStringName(Editor));
	const float y = rect.position.y + rect.size.y - 2 * EDSCALE;
	edit->draw_line(Vector2(rect.position.x, y), Vector2(rect.get_end().x, y), accent, MAX(1.0, EDSCALE));
}
