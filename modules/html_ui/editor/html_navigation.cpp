/**************************************************************************/
/*  html_navigation.cpp                                                   */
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

#include "html_navigation.h"

#include "editor_html_language.h"
#include "style_files.h"

#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/resource_loader.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "editor/docks/editor_dock_manager.h"
#include "editor/docks/filesystem_dock.h"
#include "editor/editor_node.h"
#include "editor/editor_string_names.h"
#include "editor/file_system/editor_file_system.h"
#include "editor/gui/editor_toaster.h"
#include "editor/script/find_in_files.h"
#include "editor/script/script_editor_base.h"
#include "editor/script/script_editor_plugin.h"
#include "editor/themes/editor_scale.h"
#include "scene/gui/box_container.h"
#include "scene/gui/button.h"
#include "scene/gui/code_edit.h"
#include "scene/gui/label.h"
#include "scene/gui/line_edit.h"
#include "scene/gui/tree.h"
#include "scene/main/scene_tree.h"
#include "scene/main/timer.h"
#include "scene/resources/text_paragraph.h"
#include "servers/rendering/rendering_server.h"

using namespace HtmlUI;

// ---- HtmlNavigation ----

Ref<ProjectIndexSnapshot> HtmlNavigation::get_snapshot() {
	EditorHtmlLanguage *language = EditorHtmlLanguage::get_singleton();
	if (!language) {
		Ref<ProjectIndexSnapshot> empty;
		empty.instantiate();
		return empty;
	}
	return language->get_snapshot();
}

void HtmlNavigation::sync_buffers() {
	EditorHtmlLanguage *language = EditorHtmlLanguage::get_singleton();
	ScriptEditor *script_editor = ScriptEditor::get_singleton();
	if (!language || !script_editor) {
		return;
	}
	const Ref<ProjectIndexSnapshot> snapshot = language->get_snapshot();
	const TypedArray<ScriptEditorBase> editors = script_editor->call("get_open_script_editors");
	for (int i = 0; i < editors.size(); i++) {
		ScriptEditorBase *seb = Object::cast_to<ScriptEditorBase>(editors[i]);
		if (!seb || !seb->is_unsaved()) {
			continue;
		}
		const Ref<Resource> res = seb->get_edited_resource();
		CodeEdit *edit = Object::cast_to<CodeEdit>(seb->get_base_editor());
		if (res.is_null() || !edit || !ProjectIndex::is_indexed_path(res->get_path())) {
			continue;
		}
		const Ref<LangDocument> doc = snapshot->get_document(res->get_path());
		const String text = edit->get_text();
		if (doc.is_null() || doc->get_text() != text) {
			language->update_buffer(res->get_path(), text);
		}
	}
}

void HtmlNavigation::notify(const String &p_message, bool p_warning) {
	if (EditorToaster::get_singleton()) {
		EditorToaster::get_singleton()->popup_str(p_message, p_warning ? EditorToaster::SEVERITY_WARNING : EditorToaster::SEVERITY_INFO);
	}
}

// A style sheet or page written inline in a scene (a sub-resource with its `source = "..."`): the scene is opened and that resource's
// source is what the inspector shows, at the place, rather than the scene alone. The id of the resource is read from the scene's text:
// the nearest [sub_resource] header above the line. Returns whether it did.
// The scene takes the inspector for its root a moment after it opens, so the resource waits for that.
static void inspect_inline_source(const Ref<Resource> &p_resource) {
	if (p_resource.is_valid() && EditorNode::get_singleton()) {
		EditorNode::get_singleton()->push_item(p_resource.ptr(), "source");
	}
}

static bool open_inline_source(const LangPlace &p_place) {
	const PackedStringArray lines = FileAccess::get_file_as_string(p_place.file).split("\n");
	for (int i = MIN(p_place.line - 1, lines.size() - 1); i >= 0; i--) {
		const String &line = lines[i];
		if (!line.begins_with("[")) {
			continue;
		}
		if (!line.begins_with("[sub_resource ")) {
			return false; // The place is not in a sub-resource.
		}
		const int type_at = line.find("type=\"");
		const int id_at = line.find("id=\"");
		if (type_at < 0 || id_at < 0) {
			return false;
		}
		const String type = line.substr(type_at + 6).get_slicec('"', 0);
		const String id = line.substr(id_at + 4).get_slicec('"', 0);
		if (type != "HtmlDocument" && type != "CssStyleSheet") {
			return false;
		}
		EditorNode::get_singleton()->load_scene_or_resource(p_place.file);
		Ref<Resource> res = ResourceLoader::load(p_place.file + "::" + id);
		if (res.is_null()) {
			return false;
		}
		EditorNode::get_singleton()->get_tree()->create_timer(0.5)->connect("timeout", callable_mp_static(&inspect_inline_source).bind(res));
		// The line of the text of the source: the first line after `source = "` is line 1.
		int first = i + 1;
		while (first < lines.size() && !lines[first].begins_with("source = ")) {
			first++;
		}
		HtmlNavigation::notify(vformat(TTR("The inline source of %s, line %d."), type, MAX(p_place.line - first, 1)));
		return true;
	}
	return false;
}

void HtmlNavigation::open_place(const LangPlace &p_place) {
	const String ext = p_place.file.get_extension().to_lower();
	if ((ext == "tscn" || ext == "tres") && p_place.site == SITE_STRING && open_inline_source(p_place)) {
		return;
	}
	const bool text = ext == "html" || ext == "htm" || ext == "css" || ext == "gd" || ext == "gdb";
	const bool scene = ext == "tscn" || ext == "tres";
	if (!text && !scene) {
		// A font, a picture: shown where the editor shows it (the file system dock and the inspector).
		if (FileSystemDock::get_singleton()) {
			FileSystemDock::get_singleton()->navigate_to_path(p_place.file);
		}
		EditorNode::get_singleton()->load_scene_or_resource(p_place.file);
		return;
	}
	if (text && ScriptEditor::get_singleton()) {
		EditorDockManager::get_singleton()->force_focus_dock(ScriptEditor::get_singleton());
	}
	// The one way Find in Files opens a result: it knows a script, a scene and a plain text file, and keeps the editor's history.
	FindInFiles *find = FindInFiles::get_singleton();
	ERR_FAIL_NULL(find);
	find->get_container()->emit_signal(SNAME("result_selected"), p_place.file, p_place.line, p_place.column, p_place.end_column);
}

String HtmlNavigation::describe_name(LangSymbolKind p_kind, const String &p_name) {
	switch (p_kind) {
		case SYMBOL_CLASS:
			return "." + p_name;
		case SYMBOL_ID:
			return "#" + p_name;
		case SYMBOL_KEYFRAMES:
			return "@keyframes " + p_name;
		case SYMBOL_FONT_FAMILY:
			return "font " + p_name;
		case SYMBOL_COMPONENT:
			return "<" + p_name + ">";
		case SYMBOL_SLOT:
			return "slot " + p_name;
		case SYMBOL_HANDLER:
			return p_name + "()";
		default:
			return p_name;
	}
}

String HtmlNavigation::describe_target(const LangTarget &p_target) {
	if (p_target.kind == SYMBOL_PATH) {
		const String resolved = lang_resolve_path(p_target.path, p_target.name);
		return resolved.is_empty() ? p_target.name : resolved.get_file();
	}
	return describe_name(p_target.kind, p_target.name);
}

Vector<LangPlace> HtmlNavigation::collect_usages(const ProjectIndexSnapshot &p_snapshot, const LangTarget &p_target) {
	if (p_target.kind == SYMBOL_PATH) {
		const String resolved = lang_resolve_path(p_target.path, p_target.name);
		return resolved.is_empty() ? Vector<LangPlace>() : lang_find_path_usages(p_snapshot, resolved);
	}
	Vector<LangPlace> places = lang_find_usages(p_snapshot, p_target.kind, p_target.name);
	if (p_target.kind == SYMBOL_MEMBER) {
		// A model name in bind: and {{ }} is a use of the script's variable.
		places.append_array(lang_find_usages(p_snapshot, SYMBOL_MODEL, p_target.name));
	}
	return places;
}

HtmlUsagesPanel *HtmlNavigation::get_usages_panel(bool p_create) {
	static ObjectID panel_id;
	HtmlUsagesPanel *panel = Object::cast_to<HtmlUsagesPanel>(ObjectDB::get_instance(panel_id));
	if (!panel && p_create && EditorDockManager::get_singleton()) {
		panel = memnew(HtmlUsagesPanel);
		panel_id = panel->get_instance_id();
		EditorDockManager::get_singleton()->add_dock(panel);
		panel->close();
	}
	return panel;
}

HtmlRenameDialog *HtmlNavigation::get_rename_dialog(bool p_create) {
	static ObjectID dialog_id;
	HtmlRenameDialog *dialog = Object::cast_to<HtmlRenameDialog>(ObjectDB::get_instance(dialog_id));
	if (!dialog && p_create && EditorNode::get_singleton()) {
		dialog = memnew(HtmlRenameDialog);
		dialog_id = dialog->get_instance_id();
		EditorNode::get_singleton()->get_gui_base()->add_child(dialog);
	}
	return dialog;
}

void HtmlNavigation::show_usages(const LangTarget &p_target) {
	sync_buffers();
	const Ref<ProjectIndexSnapshot> snapshot = get_snapshot();
	const Vector<LangPlace> places = collect_usages(**snapshot, p_target);
	if (places.is_empty()) {
		notify(vformat(TTR("No usages of %s found."), describe_target(p_target)));
		return;
	}
	HtmlUsagesPanel *panel = get_usages_panel(true);
	ERR_FAIL_NULL(panel);
	panel->show_target(p_target, places);
	EditorDockManager::get_singleton()->focus_dock(panel);
}

void HtmlNavigation::start_rename(const LangTarget &p_target) {
	String reason;
	if (!lang_can_rename_kind(p_target.kind, &reason)) {
		notify(TTR(reason), true);
		return;
	}
	sync_buffers();
	HtmlRenameDialog *dialog = get_rename_dialog(true);
	ERR_FAIL_NULL(dialog);
	dialog->popup_for(p_target.kind, p_target.name);
}

void HtmlNavigation::start_tag_pair_rename(const String &p_path, const LangTagPair &p_pair) {
	sync_buffers();
	HtmlRenameDialog *dialog = get_rename_dialog(true);
	ERR_FAIL_NULL(dialog);
	dialog->popup_for_tag_pair(p_path, p_pair);
}

bool HtmlNavigation::apply_file_edits(const Vector<LangFileEdit> &p_edits, String &r_report) {
	if (p_edits.is_empty()) {
		return false;
	}
	sync_buffers();
	const Ref<ProjectIndexSnapshot> snapshot = get_snapshot();
	HtmlUIStyleFiles::TextSource source;
	Vector<String> results;
	for (const LangFileEdit &fe : p_edits) {
		const String text = source.get_text(fe.file);
		const Ref<LangDocument> doc = snapshot->get_document(fe.file);
		if (doc.is_null() || doc->get_text() != text || fe.edit.begin > text.length() || fe.edit.end > text.length()) {
			r_report = vformat(TTR("%s changed after the fix was offered: try again."), fe.file);
			return false;
		}
		results.push_back(text.substr(0, fe.edit.begin) + fe.edit.replacement + text.substr(fe.edit.end));
	}
	for (int i = 0; i < p_edits.size(); i++) {
		bool buffer_only = false;
		String error;
		if (!HtmlUIStyleFiles::write_text(p_edits[i].file, results[i], buffer_only, error)) {
			r_report = error;
			return false;
		}
		if (EditorHtmlLanguage *language = EditorHtmlLanguage::get_singleton()) {
			language->update_buffer(p_edits[i].file, results[i]);
		}
		r_report = vformat(buffer_only ? TTR("Changed %s (open, not saved).") : TTR("Changed %s."), p_edits[i].file.get_file());
	}
	// Open the first file where its new text starts (past the blank line the fix put before it).
	const LangFileEdit &first = p_edits[0];
	int line = 1;
	for (int i = 0; i < first.edit.begin && i < results[0].length(); i++) {
		line += results[0][i] == '\n' ? 1 : 0;
	}
	int skip = 0;
	while (skip < first.edit.replacement.length() && first.edit.replacement[skip] == '\n') {
		skip++;
	}
	LangPlace place;
	place.file = first.file;
	place.line = line + skip;
	open_place(place);
	return true;
}

bool HtmlNavigation::apply_rename(const LangRenamePlan &p_plan, const Vector<bool> &p_included, String &r_report) {
	ERR_FAIL_COND_V(p_included.size() != p_plan.sites.size(), false);
	// A component's file moves with its tag: not while it holds text that is not saved, which the move would leave behind.
	for (const LangFileRename &move : p_plan.file_renames) {
		String unsaved;
		if (HtmlUIStyleFiles::get_unsaved_buffer(move.from, unsaved)) {
			r_report = vformat(TTR("%s has unsaved changes: save it first, then rename."), move.from);
			return false;
		}
	}
	HashMap<String, Vector<LangEdit>> by_file;
	Vector<String> order;
	for (int i = 0; i < p_plan.sites.size(); i++) {
		if (!p_included[i]) {
			continue;
		}
		const String &file = p_plan.sites[i].edit.file;
		if (!by_file.has(file)) {
			order.push_back(file);
		}
		by_file[file].push_back(p_plan.sites[i].edit);
	}
	if (order.is_empty() && p_plan.file_renames.is_empty()) {
		r_report = TTR("Nothing is checked.");
		return false;
	}
	sync_buffers();
	const Ref<ProjectIndexSnapshot> snapshot = get_snapshot();
	// Every file is checked first: the plan's offsets are only right for the text it was made from.
	HtmlUIStyleFiles::TextSource source;
	HashMap<String, String> texts;
	for (const String &file : order) {
		const String text = source.get_text(file);
		const Ref<LangDocument> doc = snapshot->get_document(file);
		if (doc.is_null() || doc->get_text() != text) {
			r_report = vformat(TTR("%s changed after the preview was made. Nothing was renamed: try again."), file);
			return false;
		}
		texts[file] = text;
	}
	int buffers = 0;
	int written = 0;
	for (const String &file : order) {
		const String result = lang_apply_edits(texts[file], by_file[file]);
		bool buffer_only = false;
		String error;
		if (!HtmlUIStyleFiles::write_text(file, result, buffer_only, error)) {
			r_report = error;
			return false;
		}
		if (EditorHtmlLanguage *language = EditorHtmlLanguage::get_singleton()) {
			language->update_buffer(file, result);
		}
		buffers += buffer_only ? 1 : 0;
		written++;
	}
	// The files that move last: the edits above were made at their old paths.
	int moved = 0;
	for (const LangFileRename &move : p_plan.file_renames) {
		if (ScriptEditor::get_singleton()) {
			ScriptEditor::get_singleton()->close_file(move.from);
		}
		Ref<DirAccess> dir = DirAccess::create(DirAccess::ACCESS_RESOURCES);
		if (dir->rename(move.from, move.to) != OK) {
			r_report = vformat(TTR("The names were changed, but %s could not be moved to %s."), move.from, move.to);
			return false;
		}
		if (FileAccess::exists(move.from + ".uid")) {
			dir->rename(move.from + ".uid", move.to + ".uid"); // The file keeps its identity.
		}
		moved++;
	}
	if (moved > 0 && EditorFileSystem::get_singleton()) {
		EditorFileSystem::get_singleton()->scan_changes();
	}
	r_report = vformat(TTR("Renamed %s to %s in %d files."), describe_name(p_plan.kind, p_plan.old_name), describe_name(p_plan.kind, p_plan.new_name), written);
	if (moved > 0) {
		r_report += " " + vformat(TTR("%d file moved with it."), moved);
	}
	if (buffers > 0) {
		r_report += " " + vformat(TTR("%d of them are open with unsaved changes: save them to keep the rename."), buffers);
	}
	return true;
}

// ---- Rows drawn the way Find in Files draws its results ----

static Ref<Texture2D> file_icon(const String &p_file) {
	const String ext = p_file.get_extension().to_lower();
	const char *name = "TextFile";
	if (ext == "gd" || ext == "gdb") {
		name = "GDScript";
	} else if (ext == "tscn" || ext == "tres") {
		name = "PackedScene";
	}
	return EditorNode::get_singleton()->get_editor_theme()->get_icon(StringName(name), EditorStringName(EditorIcons));
}

static String row_text(const String &p_line, int p_line_number, int p_match_begin, int p_match_end, int &r_text_begin) {
	// The line without its indent, and a window of it when it is very long (minified CSS).
	const String trimmed = p_line.strip_edges(true, false);
	const int removed = p_line.length() - trimmed.length();
	int from = 0;
	String text = trimmed;
	int begin = MAX(p_match_begin - removed, 0);
	(void)p_match_end;
	if (text.length() > 240) {
		from = MAX(begin - 60, 0);
		text = (from > 0 ? String::utf8("…") : String()) + text.substr(from, 240);
		begin = begin - from + (from > 0 ? 1 : 0);
	}
	const String start = vformat("%3d: ", p_line_number);
	r_text_begin = start.length() + begin;
	return start + text;
}

static void draw_span(Tree *p_tree, TreeItem *p_item, int p_column, const Rect2 &p_rect, int p_begin, int p_end, const Color &p_color, bool p_strike, const Color &p_strike_color) {
	Ref<TextParagraph> buffer = p_item->_get_text_buf(p_column);
	if (buffer.is_null()) {
		return;
	}
	RID ci = p_tree->get_custom_drawing_canvas_item();
	const Vector<Vector2> selection = TS->shaped_text_get_selection(buffer->get_rid(), p_begin, p_end);
	for (const Vector2 &range : selection) {
		const Rect2 rect = Rect2(p_rect.position.x + range.x - 1, p_rect.position.y + 1 * EDSCALE, range.y - range.x + 2, p_rect.size.y - 2 * EDSCALE);
		RenderingServer::get_singleton()->canvas_item_add_rect(ci, rect, Color(p_color, 0.22));
		if (p_strike) {
			RenderingServer::get_singleton()->canvas_item_add_line(ci, Vector2(rect.position.x, rect.get_center().y), Vector2(rect.get_end().x, rect.get_center().y), p_strike_color);
		}
	}
}

// ---- HtmlUsagesPanel ----

HtmlUsagesPanel::HtmlUsagesPanel() {
	set_name(TTRC("HTML Usages"));
	set_icon_name("Search");
	set_default_slot(DOCK_SLOT_BOTTOM);
	set_available_layouts(DOCK_LAYOUT_HORIZONTAL | DOCK_LAYOUT_FLOATING);
	set_global(false);
	set_transient(true);
	set_closable(true);
	set_custom_minimum_size(Size2(0, 200 * EDSCALE));

	VBoxContainer *box = memnew(VBoxContainer);
	add_child(box);

	HBoxContainer *header = memnew(HBoxContainer);
	box->add_child(header);
	heading_label = memnew(Label);
	heading_label->set_auto_translate_mode(AUTO_TRANSLATE_MODE_DISABLED);
	header->add_child(heading_label);
	count_label = memnew(Label);
	count_label->set_h_size_flags(SIZE_EXPAND_FILL);
	count_label->set_modulate(Color(1, 1, 1, 0.65));
	count_label->set_auto_translate_mode(AUTO_TRANSLATE_MODE_DISABLED);
	header->add_child(count_label);
	rename_button = memnew(Button);
	rename_button->set_text(TTRC("Rename..."));
	rename_button->connect(SceneStringName(pressed), callable_mp(this, &HtmlUsagesPanel::_rename_pressed));
	header->add_child(rename_button);
	refresh_button = memnew(Button);
	refresh_button->set_text(TTRC("Refresh"));
	refresh_button->connect(SceneStringName(pressed), callable_mp(this, &HtmlUsagesPanel::_refresh_pressed));
	header->add_child(refresh_button);

	tree = memnew(Tree);
	tree->set_v_size_flags(SIZE_EXPAND_FILL);
	tree->set_hide_root(true);
	tree->set_auto_translate_mode(AUTO_TRANSLATE_MODE_DISABLED);
	tree->set_accessibility_name(TTRC("HTML Usages"));
	tree->connect(SceneStringName(item_selected), callable_mp(this, &HtmlUsagesPanel::_selected));
	box->add_child(tree);
}

void HtmlUsagesPanel::_bind_methods() {
	// For the scripts that drive the editor (the windowed test and the looks of the task).
	ClassDB::bind_method(D_METHOD("get_place_count"), &HtmlUsagesPanel::get_place_count);
	ClassDB::bind_method(D_METHOD("get_tree_control"), &HtmlUsagesPanel::get_tree_control);
	ClassDB::bind_method(D_METHOD("get_heading"), &HtmlUsagesPanel::get_heading);
	ClassDB::bind_method(D_METHOD("get_count_text"), &HtmlUsagesPanel::get_count_text);
	ClassDB::bind_method(D_METHOD("select_place", "index"), &HtmlUsagesPanel::select_place);
}

void HtmlUsagesPanel::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_THEME_CHANGED: {
			accent_color = get_theme_color(SNAME("accent_color"), EditorStringName(Editor));
			declaration_color = get_theme_color(SNAME("success_color"), EditorStringName(Editor));
			font_color = get_theme_color(SceneStringName(font_color), Tree::get_class_static());
			rename_button->set_button_icon(get_editor_theme_icon(SNAME("Edit")));
			refresh_button->set_button_icon(get_editor_theme_icon(SNAME("Reload")));
		} break;
	}
}

String HtmlUsagesPanel::get_heading() const {
	return heading_label->get_text();
}

String HtmlUsagesPanel::get_count_text() const {
	return count_label->get_text();
}

void HtmlUsagesPanel::show_target(const LangTarget &p_target, const Vector<LangPlace> &p_places) {
	target = p_target;
	places = p_places;
	_fill();
}

void HtmlUsagesPanel::_fill() {
	tree->clear();
	TreeItem *root = tree->create_item();
	heading_label->set_text(vformat(TTR("Usages of %s"), HtmlNavigation::describe_target(target)));
	HashSet<String> files;
	int declarations = 0;
	for (const LangPlace &p : places) {
		files.insert(p.file);
		declarations += p.role == ROLE_DECLARATION ? 1 : 0;
	}
	count_label->set_text(vformat(TTR("   %d in %d files (%d declarations)"), places.size(), files.size(), declarations));
	String reason;
	rename_button->set_disabled(!lang_can_rename_kind(target.kind, &reason));
	rename_button->set_tooltip_text(reason);

	TreeItem *file_item = nullptr;
	String current;
	int in_file = 0;
	for (int i = 0; i < places.size(); i++) {
		const LangPlace &p = places[i];
		if (!file_item || p.file != current) {
			if (file_item) {
				file_item->set_text(0, vformat("%s  (%d)", current, in_file));
			}
			current = p.file;
			in_file = 0;
			file_item = tree->create_item(root);
			file_item->set_icon(0, file_icon(p.file));
			file_item->set_selectable(0, false);
			file_item->set_custom_color(0, font_color * Color(1, 1, 1, 0.8));
			file_item->set_metadata(0, p.file);
		}
		in_file++;
		TreeItem *item = tree->create_item(file_item);
		item->set_cell_mode(0, TreeItem::CELL_MODE_CUSTOM);
		int text_begin = 0;
		String text;
		if (p.whole_file) {
			text = vformat("  %s", p.role == ROLE_DECLARATION ? TTR("the file") : p.detail);
		} else {
			text = row_text(p.line_text, p.line, p.column, p.end_column, text_begin);
		}
		item->set_text(0, text);
		item->set_custom_draw_callback(0, callable_mp(this, &HtmlUsagesPanel::_draw_row));
		Dictionary meta;
		meta["index"] = i;
		meta["begin"] = text_begin;
		meta["length"] = p.whole_file ? 0 : p.end_column - p.column;
		item->set_metadata(0, meta);
		if (p.role == ROLE_DECLARATION) {
			item->set_custom_color(0, declaration_color);
			item->set_tooltip_text(0, TTR("Declaration") + (p.detail.is_empty() ? String() : ": " + p.detail));
		} else if (!p.detail.is_empty()) {
			item->set_tooltip_text(0, p.detail);
		}
	}
	if (file_item) {
		file_item->set_text(0, vformat("%s  (%d)", current, in_file));
	}
}

void HtmlUsagesPanel::_draw_row(Object *p_item, const Rect2 &p_rect) {
	TreeItem *item = Object::cast_to<TreeItem>(p_item);
	if (!item) {
		return;
	}
	const Dictionary meta = item->get_metadata(0);
	const int length = meta.get("length", 0);
	if (length <= 0) {
		return;
	}
	const int begin = meta.get("begin", 0);
	draw_span(tree, item, 0, p_rect, begin, begin + length, accent_color, false, font_color);
}

void HtmlUsagesPanel::select_place(int p_index) {
	ERR_FAIL_INDEX(p_index, places.size());
	HtmlNavigation::open_place(places[p_index]);
}

void HtmlUsagesPanel::_selected() {
	TreeItem *item = tree->get_selected();
	if (!item || item->get_metadata(0).get_type() != Variant::DICTIONARY) {
		return;
	}
	const Dictionary meta = item->get_metadata(0);
	select_place(meta.get("index", 0));
}

void HtmlUsagesPanel::_rename_pressed() {
	HtmlNavigation::start_rename(target);
}

void HtmlUsagesPanel::_refresh_pressed() {
	HtmlNavigation::show_usages(target);
}

// ---- HtmlRenameDialog ----

HtmlRenameDialog::HtmlRenameDialog() {
	set_title(TTRC("Rename"));
	set_ok_button_text(TTRC("Rename"));
	VBoxContainer *box = memnew(VBoxContainer);
	add_child(box);

	summary_label = memnew(Label);
	summary_label->set_auto_translate_mode(AUTO_TRANSLATE_MODE_DISABLED);
	box->add_child(summary_label);
	name_edit = memnew(LineEdit);
	name_edit->set_accessibility_name(TTRC("New name"));
	name_edit->connect(SceneStringName(text_changed), callable_mp(this, &HtmlRenameDialog::_name_changed));
	name_edit->connect(SceneStringName(text_submitted), callable_mp(this, &HtmlRenameDialog::_name_changed).unbind(0).bind(String()));
	box->add_child(name_edit);
	error_label = memnew(Label);
	error_label->set_auto_translate_mode(AUTO_TRANSLATE_MODE_DISABLED);
	error_label->set_autowrap_mode(TextServer::AUTOWRAP_WORD_SMART);
	error_label->set_custom_minimum_size(Size2(560 * EDSCALE, 0)); // An autowrapping label with no width asks for a very tall dialog.
	box->add_child(error_label);

	tree = memnew(Tree);
	tree->set_v_size_flags(Control::SIZE_EXPAND_FILL);
	tree->set_custom_minimum_size(Size2(0, 240 * EDSCALE));
	tree->set_hide_root(true);
	tree->set_columns(2);
	tree->set_column_expand(0, false);
	tree->set_column_custom_minimum_width(0, 28 * EDSCALE);
	tree->set_column_expand(1, true);
	tree->set_auto_translate_mode(AUTO_TRANSLATE_MODE_DISABLED);
	tree->set_accessibility_name(TTRC("Changes"));
	tree->connect("item_edited", callable_mp(this, &HtmlRenameDialog::_item_edited));
	box->add_child(tree);

	connect(SceneStringName(confirmed), callable_mp(this, &HtmlRenameDialog::_confirmed));
}

void HtmlRenameDialog::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_new_name", "name"), &HtmlRenameDialog::set_new_name);
	ClassDB::bind_method(D_METHOD("get_new_name"), &HtmlRenameDialog::get_new_name);
	ClassDB::bind_method(D_METHOD("get_error"), &HtmlRenameDialog::get_error);
	ClassDB::bind_method(D_METHOD("get_site_count"), &HtmlRenameDialog::get_site_count);
	ClassDB::bind_method(D_METHOD("get_checked_count"), &HtmlRenameDialog::get_checked_count);
	ClassDB::bind_method(D_METHOD("get_tree_control"), &HtmlRenameDialog::get_tree_control);
	ClassDB::bind_method(D_METHOD("get_summary"), &HtmlRenameDialog::get_summary);
	ClassDB::bind_method(D_METHOD("confirm"), &HtmlRenameDialog::confirm);
}

void HtmlRenameDialog::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_THEME_CHANGED: {
			removed_color = get_theme_color(SNAME("error_color"), EditorStringName(Editor));
			added_color = get_theme_color(SNAME("success_color"), EditorStringName(Editor));
			font_color = get_theme_color(SceneStringName(font_color), Tree::get_class_static());
			error_label->add_theme_color_override(SceneStringName(font_color), removed_color);
		} break;
	}
}

void HtmlRenameDialog::popup_for_tag_pair(const String &p_path, const LangTagPair &p_pair) {
	pair_mode = true;
	pair_path = p_path;
	pair = p_pair;
	kind = SYMBOL_COMPONENT;
	old_name = p_pair.name;
	set_title(vformat(TTR("Rename tag %s"), p_pair.name));
	filling = true;
	name_edit->set_text(p_pair.name);
	filling = false;
	_replan();
	popup_centered(Size2(760, 440) * EDSCALE);
	name_edit->grab_focus();
	name_edit->select_all();
}

void HtmlRenameDialog::popup_for(LangSymbolKind p_kind, const String &p_name) {
	pair_mode = false;
	kind = p_kind == SYMBOL_MODEL ? SYMBOL_MEMBER : p_kind;
	old_name = p_name;
	set_title(vformat(TTR("Rename %s"), HtmlNavigation::describe_name(p_kind, p_name)));
	filling = true;
	name_edit->set_text(p_name);
	filling = false;
	_replan();
	popup_centered(Size2(760, 440) * EDSCALE);
	name_edit->grab_focus();
	name_edit->select_all();
}

void HtmlRenameDialog::set_new_name(const String &p_name) {
	name_edit->set_text(p_name);
	_replan();
}

String HtmlRenameDialog::get_new_name() const {
	return name_edit->get_text();
}

String HtmlRenameDialog::get_error() const {
	return error_label->get_text();
}

String HtmlRenameDialog::get_summary() const {
	return summary_label->get_text();
}

void HtmlRenameDialog::_name_changed(const String &p_text) {
	if (!filling) {
		_replan();
	}
}

void HtmlRenameDialog::_replan() {
	const Ref<ProjectIndexSnapshot> snapshot = HtmlNavigation::get_snapshot();
	if (pair_mode) {
		const Ref<LangDocument> doc = snapshot->get_document(pair_path);
		plan = doc.is_valid() ? lang_plan_tag_pair_rename(**doc, pair, name_edit->get_text()) : LangRenamePlan();
	} else {
		plan = lang_plan_rename(**snapshot, kind, old_name, name_edit->get_text());
	}
	error_label->set_text(plan.error);
	error_label->set_visible(!plan.error.is_empty() && name_edit->get_text() != old_name);
	if (name_edit->get_text() == old_name) {
		error_label->set_text(String());
	}
	filling = true;
	tree->clear();
	site_items.clear();
	TreeItem *root = tree->create_item();
	TreeItem *file_item = nullptr;
	String current;
	for (int i = 0; i < plan.sites.size(); i++) {
		const LangRenameSite &site = plan.sites[i];
		if (!file_item || site.edit.file != current) {
			current = site.edit.file;
			file_item = tree->create_item(root);
			file_item->set_cell_mode(0, TreeItem::CELL_MODE_CHECK);
			file_item->set_editable(0, true);
			file_item->set_checked(0, true);
			file_item->set_text(1, current);
			file_item->set_icon(1, file_icon(current));
			file_item->set_metadata(0, -1);
			file_item->set_selectable(1, false);
		}
		TreeItem *item = tree->create_item(file_item);
		item->set_cell_mode(0, TreeItem::CELL_MODE_CHECK);
		item->set_editable(0, true);
		item->set_checked(0, true);
		item->set_cell_mode(1, TreeItem::CELL_MODE_CUSTOM);
		// The line as it is, the old name struck through and the new one after it: the way Replace in Files shows it.
		const String trimmed = site.before.strip_edges(true, false);
		const int removed = site.before.length() - trimmed.length();
		const int old_length = site.edit.range.length();
		const int at = MAX(site.column - removed, 0);
		const String merged = trimmed.substr(0, at + old_length) + site.edit.new_text + trimmed.substr(MIN(at + old_length, trimmed.length()));
		const String start = vformat("%3d: ", site.line);
		item->set_text(1, start + merged);
		item->set_custom_draw_callback(1, callable_mp(this, &HtmlRenameDialog::_draw_row));
		Dictionary meta;
		meta["old_begin"] = start.length() + at;
		meta["old_length"] = old_length;
		meta["new_length"] = site.edit.new_text.length();
		item->set_metadata(1, meta);
		item->set_metadata(0, i);
		if (site.is_declaration) {
			item->set_tooltip_text(1, TTR("Declaration"));
		}
		if (site.in_script) {
			item->set_tooltip_text(1, TTR("Found in the script by reading its text: check that it is this name and not a local one."));
		}
		site_items.push_back(item);
	}
	filling = false;
	_update_buttons();
}

Vector<bool> HtmlRenameDialog::_included() const {
	Vector<bool> included;
	for (TreeItem *item : site_items) {
		included.push_back(item->is_checked(0));
	}
	return included;
}

int HtmlRenameDialog::get_checked_count() const {
	int n = 0;
	for (TreeItem *item : site_items) {
		n += item->is_checked(0) ? 1 : 0;
	}
	return n;
}

void HtmlRenameDialog::_update_buttons() {
	const int checked = get_checked_count();
	HashSet<String> files;
	for (int i = 0; i < site_items.size(); i++) {
		if (site_items[i]->is_checked(0)) {
			files.insert(plan.sites[i].edit.file);
		}
	}
	if (plan.ok) {
		String text = vformat(TTR("%d changes in %d files. Uncheck what should stay as it is."), checked, files.size());
		for (const LangFileRename &move : plan.file_renames) {
			text += " " + vformat(TTR("%s moves to %s."), move.from.get_file(), move.to.get_file());
		}
		summary_label->set_text(text);
	} else {
		summary_label->set_text(vformat(TTR("Rename %s to:"), HtmlNavigation::describe_name(kind, old_name)));
	}
	get_ok_button()->set_disabled(!plan.ok || checked == 0);
}

void HtmlRenameDialog::_item_edited() {
	if (filling) {
		return;
	}
	TreeItem *edited = tree->get_edited();
	if (!edited) {
		return;
	}
	filling = true;
	// A file's box sets all of its changes.
	if (edited->get_metadata(0).get_type() == Variant::INT && int(edited->get_metadata(0)) == -1) {
		for (TreeItem *child = edited->get_first_child(); child; child = child->get_next()) {
			child->set_checked(0, edited->is_checked(0));
		}
	} else if (TreeItem *file_parent = edited->get_parent()) {
		bool any = false;
		for (TreeItem *child = file_parent->get_first_child(); child; child = child->get_next()) {
			any = any || child->is_checked(0);
		}
		file_parent->set_checked(0, any);
	}
	filling = false;
	_update_buttons();
}

void HtmlRenameDialog::_draw_row(Object *p_item, const Rect2 &p_rect) {
	TreeItem *item = Object::cast_to<TreeItem>(p_item);
	if (!item) {
		return;
	}
	const Dictionary meta = item->get_metadata(1);
	const int old_begin = meta.get("old_begin", 0);
	const int old_length = meta.get("old_length", 0);
	const int new_length = meta.get("new_length", 0);
	draw_span(tree, item, 1, p_rect, old_begin, old_begin + old_length, removed_color, true, font_color);
	draw_span(tree, item, 1, p_rect, old_begin + old_length, old_begin + old_length + new_length, added_color, false, font_color);
}

void HtmlRenameDialog::confirm() {
	_confirmed();
	hide();
}

void HtmlRenameDialog::_confirmed() {
	if (!plan.ok) {
		return;
	}
	String report;
	const bool ok = HtmlNavigation::apply_rename(plan, _included(), report);
	HtmlNavigation::notify(report, !ok);
	if (ok) {
		if (HtmlUsagesPanel *panel = HtmlNavigation::get_usages_panel(false)) {
			if (panel->is_dock_open()) {
				LangTarget target = panel->get_target();
				if (target.kind == kind && target.name == old_name) {
					target.name = plan.new_name;
					target.symbol.name = plan.new_name;
					HtmlNavigation::show_usages(target);
				}
			}
		}
	}
}
