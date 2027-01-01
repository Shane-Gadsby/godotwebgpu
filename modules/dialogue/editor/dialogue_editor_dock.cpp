/**************************************************************************/
/*  dialogue_editor_dock.cpp                                              */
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

#include "dialogue_editor_dock.h"

#include "../dialogue_check.h"
#include "../dialogue_diff.h"
#include "../dialogue_fuzz.h"
#include "../dialogue_import.h"
#include "../dialogue_localisation.h"
#include "dialogue_editor.h"
#include "dialogue_graph_view.h"
#include "dialogue_preview.h"

#include "core/input/input.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/resource_saver.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "core/os/time.h"
#include "editor/docks/editor_dock_manager.h"
#include "editor/editor_interface.h"
#include "editor/editor_node.h"
#include "editor/editor_string_names.h"
#include "editor/editor_undo_redo_manager.h"
#include "editor/file_system/editor_file_system.h"
#include "editor/gui/editor_file_dialog.h"
#include "editor/script/script_editor_plugin.h"
#include "editor/script/syntax_highlighters.h"
#include "editor/settings/editor_command_palette.h"
#include "editor/settings/editor_settings.h"
#include "scene/gui/box_container.h"
#include "scene/gui/button.h"
#include "scene/gui/code_edit.h"
#include "scene/gui/dialogs.h"
#include "scene/gui/label.h"
#include "scene/gui/line_edit.h"
#include "scene/gui/menu_button.h"
#include "scene/gui/popup_menu.h"
#include "scene/gui/separator.h"
#include "scene/gui/spin_box.h"
#include "scene/gui/split_container.h"
#include "scene/gui/tab_container.h"
#include "scene/gui/text_edit.h"
#include "scene/gui/tree.h"
#include "scene/main/timer.h"
#include "scene/scene_string_names.h"

using namespace DialogueTalk;

HashSet<String> DialogueEditorDock::unsaved_paths;

namespace {

enum NodeMenu {
	NM_NEW,
	NM_RENAME,
	NM_EXTRACT,
	NM_DELETE,
	NM_TIDY,
	NM_IDS,
	NM_PLAY,
	NM_SCRIPT,
	NM_IMPORT,
};

enum LocMenu {
	LM_IDS_ALL,
	LM_POT,
	LM_CSV,
	LM_SCRIPTS_CSV,
	LM_SCRIPTS_HTML,
	LM_SNAPSHOT,
	LM_PICKUP,
};

enum ReviewMenu {
	RM_FUZZ,
	RM_CLEAR_COVERAGE,
	RM_DIFF_GIT,
	RM_DIFF_FILE,
	RM_DIFF_HTML,
};

const char *const TRANSLATIONS_FOLDER = "res://dialogue/translations";
const char *const RECORDINGS_FOLDER = "res://dialogue/recordings";
const char *const DIFFS_FOLDER = "res://dialogue/diffs";

} // namespace

// ---------------------------------------------------------------------------------------------------------------------------
// Building

DialogueEditorDock::DialogueEditorDock() {
	set_name(TTRC("Dialogue"));
	set_icon_name("GraphEdit");
	set_available_layouts(EditorDock::DOCK_LAYOUT_MAIN_SCREEN | EditorDock::DOCK_LAYOUT_FLOATING);
	set_default_slot(EditorDock::DOCK_SLOT_MAIN_SCREEN);
	set_process_shortcut_input(true);
	_build_ui();
}

void DialogueEditorDock::_build_ui() {
	VBoxContainer *outer = memnew(VBoxContainer);
	add_child(outer);

	// What shows before a file is open.
	start_page = memnew(VBoxContainer);
	start_page->set_v_size_flags(SIZE_EXPAND_FILL);
	start_page->set_alignment(BoxContainer::ALIGNMENT_CENTER);
	outer->add_child(start_page);
	Label *hello = memnew(Label);
	hello->set_text(TTR("Dialogue"));
	hello->set_horizontal_alignment(HORIZONTAL_ALIGNMENT_CENTER);
	hello->add_theme_font_size_override(SceneStringName(font_size), 28);
	start_page->add_child(hello);
	Label *how = memnew(Label);
	how->set_text(TTR("Double-click a .talk file in the FileSystem dock to open it here,\nas text and as a graph at the same time.\nOr start a conversation that already plays."));
	how->set_horizontal_alignment(HORIZONTAL_ALIGNMENT_CENTER);
	start_page->add_child(how);
	HBoxContainer *center = memnew(HBoxContainer);
	center->set_alignment(BoxContainer::ALIGNMENT_CENTER);
	start_page->add_child(center);
	Button *new_button = memnew(Button);
	new_button->set_text(TTR("New conversation..."));
	new_button->connect(SceneStringName(pressed), callable_mp(this, &DialogueEditorDock::_new_conversation_pressed));
	center->add_child(new_button);
	Button *import_button = memnew(Button);
	import_button->set_text(TTR("Import dialogue..."));
	import_button->set_tooltip_text(TTR("Convert Dialogic (.dtl), Yarn (.yarn), Ink (.ink) or articy:draft (.json) files to conversations"));
	import_button->connect(SceneStringName(pressed), callable_mp(this, &DialogueEditorDock::_import_pressed));
	center->add_child(import_button);

	main_box = memnew(VBoxContainer);
	main_box->set_v_size_flags(SIZE_EXPAND_FILL);
	outer->add_child(main_box);

	// The toolbar.
	HBoxContainer *bar = memnew(HBoxContainer);
	main_box->add_child(bar);
	file_label = memnew(Label);
	bar->add_child(file_label);
	save_button = memnew(Button);
	save_button->set_text(TTR("Save"));
	save_button->set_tooltip_text(TTR("Save the file (Ctrl+S saves it too)"));
	save_button->connect(SceneStringName(pressed), callable_mp(this, &DialogueEditorDock::_save));
	bar->add_child(save_button);
	bar->add_child(memnew(VSeparator));
	Button *play = memnew(Button);
	play->set_text(TTR("Play"));
	play->set_tooltip_text(TTR("Play the conversation from the node under the text cursor (or `start`)"));
	play->connect(SceneStringName(pressed), callable_mp(this, &DialogueEditorDock::_play_from_cursor));
	bar->add_child(play);
	node_menu = memnew(MenuButton);
	node_menu->set_text(TTR("Node"));
	node_menu->set_flat(false);
	node_menu->set_tooltip_text(TTR("New, rename, extract and delete nodes; tidy the graph; add line IDs"));
	PopupMenu *pm = node_menu->get_popup();
	pm->add_item(TTR("New node..."), NM_NEW);
	pm->add_item(TTR("Rename the node at the cursor..."), NM_RENAME);
	pm->add_item(TTR("Move the selected lines into a new node..."), NM_EXTRACT);
	pm->add_item(TTR("Delete the node at the cursor"), NM_DELETE);
	pm->add_separator();
	pm->add_item(TTR("Tidy the graph"), NM_TIDY);
	pm->add_item(TTR("Add line IDs"), NM_IDS);
	pm->add_separator();
	pm->add_item(TTR("Open in the script editor"), NM_SCRIPT);
	pm->add_separator();
	pm->add_item(TTR("Import dialogue..."), NM_IMPORT);
	pm->connect(SceneStringName(id_pressed), callable_mp(this, &DialogueEditorDock::_node_menu_pressed));
	bar->add_child(node_menu);
	loc_menu = memnew(MenuButton);
	loc_menu->set_text(TTR("Translate"));
	loc_menu->set_flat(false);
	loc_menu->set_tooltip_text(TTR("Line IDs for every conversation, translation files, recording scripts and pickups"));
	PopupMenu *lm = loc_menu->get_popup();
	lm->add_item(TTR("Add line IDs to every conversation"), LM_IDS_ALL);
	lm->add_separator();
	lm->add_item(TTR("Export translations (POT) to dialogue/translations"), LM_POT);
	lm->add_item(TTR("Export translations (CSV, keeps what is translated)"), LM_CSV);
	lm->add_separator();
	lm->add_item(TTR("Export recording scripts per actor (CSV)"), LM_SCRIPTS_CSV);
	lm->add_item(TTR("Export recording scripts per actor (HTML)"), LM_SCRIPTS_HTML);
	lm->add_item(TTR("Take a recording snapshot"), LM_SNAPSHOT);
	lm->add_item(TTR("Export pickup scripts since a snapshot..."), LM_PICKUP);
	lm->connect(SceneStringName(id_pressed), callable_mp(this, &DialogueEditorDock::_loc_menu_pressed));
	bar->add_child(loc_menu);
	review_menu = memnew(MenuButton);
	review_menu->set_text(TTR("Review"));
	review_menu->set_flat(false);
	review_menu->set_tooltip_text(TTR("Play the conversation many times to see what is never reached, and compare it with an earlier version"));
	PopupMenu *rm = review_menu->get_popup();
	rm->add_item(TTR("Play it many times (coverage)"), RM_FUZZ);
	rm->add_item(TTR("Clear the coverage"), RM_CLEAR_COVERAGE);
	rm->add_separator();
	rm->add_item(TTR("Compare with the git version (HEAD)"), RM_DIFF_GIT);
	rm->add_item(TTR("Compare with another file..."), RM_DIFF_FILE);
	rm->add_item(TTR("Save the changes as an HTML page"), RM_DIFF_HTML);
	rm->connect(SceneStringName(id_pressed), callable_mp(this, &DialogueEditorDock::_review_menu_pressed));
	bar->add_child(review_menu);
	bar->add_child(memnew(VSeparator));
	text_toggle = memnew(Button);
	text_toggle->set_text(TTR("Text"));
	text_toggle->set_toggle_mode(true);
	text_toggle->set_pressed(true);
	text_toggle->set_tooltip_text(TTR("Show or hide the text. Writers can hide the graph; designers can hide the text."));
	text_toggle->connect(SceneStringName(toggled), callable_mp(this, &DialogueEditorDock::_toggle_text));
	bar->add_child(text_toggle);
	graph_toggle = memnew(Button);
	graph_toggle->set_text(TTR("Graph"));
	graph_toggle->set_toggle_mode(true);
	graph_toggle->set_pressed(true);
	graph_toggle->connect(SceneStringName(toggled), callable_mp(this, &DialogueEditorDock::_toggle_graph));
	bar->add_child(graph_toggle);
	bottom_toggle = memnew(Button);
	bottom_toggle->set_text(TTR("Panel"));
	bottom_toggle->set_toggle_mode(true);
	bottom_toggle->set_pressed(true);
	bottom_toggle->set_tooltip_text(TTR("Show or hide the problems, the preview and the search"));
	bottom_toggle->connect(SceneStringName(toggled), callable_mp(this, &DialogueEditorDock::_toggle_bottom));
	bar->add_child(bottom_toggle);
	Control *fill = memnew(Control);
	fill->set_h_size_flags(SIZE_EXPAND_FILL);
	bar->add_child(fill);
	toast = memnew(Label);
	toast->add_theme_color_override(SceneStringName(font_color), Color(1.0, 0.82, 0.45));
	bar->add_child(toast);
	problems_button = memnew(Button);
	problems_button->set_flat(true);
	problems_button->set_tooltip_text(TTR("Open the list of problems"));
	problems_button->connect(SceneStringName(pressed), callable_mp(this, &DialogueEditorDock::_toggle_bottom).bind(true));
	bar->add_child(problems_button);
	find_edit = memnew(LineEdit);
	find_edit->set_placeholder(TTR("Find in all .talk files"));
	find_edit->set_custom_minimum_size(Size2(180, 0));
	find_edit->set_clear_button_enabled(true);
	find_edit->connect(SceneStringName(text_submitted), callable_mp(this, &DialogueEditorDock::_find_submitted));
	bar->add_child(find_edit);

	// Text and graph, and under them the panel.
	vsplit = memnew(VSplitContainer);
	vsplit->set_v_size_flags(SIZE_EXPAND_FILL);
	main_box->add_child(vsplit);
	hsplit = memnew(HSplitContainer);
	hsplit->set_v_size_flags(SIZE_EXPAND_FILL);
	vsplit->add_child(hsplit);

	code = memnew(CodeEdit);
	code->set_h_size_flags(SIZE_EXPAND_FILL);
	code->set_custom_minimum_size(Size2(260, 0));
	code->set_draw_line_numbers(true);
	code->set_highlight_current_line(true);
	code->set_indent_size(4);
	code->set_auto_indent_enabled(true);
	code->set_draw_tabs(true);
	hsplit->add_child(code);
	code->connect(SceneStringName(text_changed), callable_mp(this, &DialogueEditorDock::_text_changed));
	code->connect("caret_changed", callable_mp(this, &DialogueEditorDock::_caret_changed));
	code->connect(SceneStringName(gui_input), callable_mp(this, &DialogueEditorDock::_code_input));

	graph = memnew(DialogueGraphView);
	graph->set_custom_minimum_size(Size2(300, 0));
	hsplit->add_child(graph);
	graph->connect("before_edit", callable_mp(this, &DialogueEditorDock::_graph_before_edit));
	graph->connect("edited", callable_mp(this, &DialogueEditorDock::_graph_edited));
	graph->connect("entry_picked", callable_mp(this, &DialogueEditorDock::_entry_picked));
	graph->connect("play_requested", callable_mp(this, &DialogueEditorDock::_play_requested));
	graph->connect("open_file_requested", callable_mp(this, &DialogueEditorDock::_open_file_requested));
	graph->connect("toast", callable_mp(this, &DialogueEditorDock::_show_toast));

	bottom = memnew(TabContainer);
	bottom->set_custom_minimum_size(Size2(0, 190));
	vsplit->add_child(bottom);

	VBoxContainer *pbox = memnew(VBoxContainer);
	pbox->set_name(TTR("Problems"));
	bottom->add_child(pbox);
	problem_tree = memnew(::Tree);
	problem_tree->set_columns(3);
	problem_tree->set_hide_root(true);
	problem_tree->set_column_titles_visible(true);
	problem_tree->set_column_title(0, TTR("Where"));
	problem_tree->set_column_title(1, TTR("Problem"));
	problem_tree->set_column_expand(0, false);
	problem_tree->set_column_custom_minimum_width(0, 80);
	problem_tree->set_column_expand(2, false);
	problem_tree->set_column_custom_minimum_width(2, 1);
	problem_tree->set_v_size_flags(SIZE_EXPAND_FILL);
	problem_tree->connect("item_selected", callable_mp(this, &DialogueEditorDock::_problem_selected));
	problem_tree->connect("item_activated", callable_mp(this, &DialogueEditorDock::_problem_activated));
	pbox->add_child(problem_tree);
	fix_button = memnew(Button);
	fix_button->set_text(TTR("Fix"));
	fix_button->set_disabled(true);
	fix_button->connect(SceneStringName(pressed), callable_mp(this, &DialogueEditorDock::_fix_pressed));
	pbox->add_child(fix_button);

	preview = memnew(DialoguePreview);
	preview->set_name(TTR("Play"));
	bottom->add_child(preview);

	VBoxContainer *fbox = memnew(VBoxContainer);
	fbox->set_name(TTR("Find"));
	bottom->add_child(fbox);
	find_status = memnew(Label);
	fbox->add_child(find_status);
	find_tree = memnew(::Tree);
	find_tree->set_hide_root(true);
	find_tree->set_columns(2);
	find_tree->set_column_expand(0, false);
	find_tree->set_column_custom_minimum_width(0, 260);
	find_tree->set_v_size_flags(SIZE_EXPAND_FILL);
	find_tree->connect("item_activated", callable_mp(this, &DialogueEditorDock::_find_activated));
	fbox->add_child(find_tree);

	VBoxContainer *cbox = memnew(VBoxContainer);
	cbox->set_name(TTR("Coverage"));
	bottom->add_child(cbox);
	HBoxContainer *crow = memnew(HBoxContainer);
	cbox->add_child(crow);
	Label *runs_label = memnew(Label);
	runs_label->set_text(TTR("Runs from each entry point"));
	crow->add_child(runs_label);
	fuzz_runs_box = memnew(SpinBox);
	fuzz_runs_box->set_min(1);
	fuzz_runs_box->set_max(5000);
	fuzz_runs_box->set_step(1);
	fuzz_runs_box->set_value(200);
	crow->add_child(fuzz_runs_box);
	Button *fuzz_button = memnew(Button);
	fuzz_button->set_text(TTR("Play many times"));
	fuzz_button->set_tooltip_text(TTR("Plays the conversation headless with made-up variable values and random choices, and says what is never reached. `do` commands are not run."));
	fuzz_button->connect(SceneStringName(pressed), callable_mp(this, &DialogueEditorDock::_fuzz_pressed));
	crow->add_child(fuzz_button);
	Button *clear_button = memnew(Button);
	clear_button->set_text(TTR("Clear"));
	clear_button->connect(SceneStringName(pressed), callable_mp(this, &DialogueEditorDock::_clear_coverage).bind(String()));
	crow->add_child(clear_button);
	coverage_status = memnew(Label);
	coverage_status->set_text(TTR("Not played yet."));
	cbox->add_child(coverage_status);
	coverage_tree = memnew(::Tree);
	coverage_tree->set_columns(2);
	coverage_tree->set_hide_root(true);
	coverage_tree->set_column_expand(0, false);
	coverage_tree->set_column_custom_minimum_width(0, 80);
	coverage_tree->set_v_size_flags(SIZE_EXPAND_FILL);
	coverage_tree->connect("item_activated", callable_mp(this, &DialogueEditorDock::_coverage_activated));
	cbox->add_child(coverage_tree);

	VBoxContainer *dbox = memnew(VBoxContainer);
	dbox->set_name(TTR("Changes"));
	bottom->add_child(dbox);
	diff_status = memnew(Label);
	diff_status->set_text(TTR("Use Review > Compare with the git version, or with another file."));
	dbox->add_child(diff_status);
	diff_tree = memnew(::Tree);
	diff_tree->set_columns(1);
	diff_tree->set_hide_root(true);
	diff_tree->set_v_size_flags(SIZE_EXPAND_FILL);
	diff_tree->connect("item_activated", callable_mp(this, &DialogueEditorDock::_diff_activated));
	dbox->add_child(diff_tree);
	diff_html_button = memnew(Button);
	diff_html_button->set_text(TTR("Save as an HTML page"));
	diff_html_button->set_disabled(true);
	diff_html_button->connect(SceneStringName(pressed), callable_mp(this, &DialogueEditorDock::_save_diff_html));
	dbox->add_child(diff_html_button);

	sync_timer = memnew(Timer);
	sync_timer->set_one_shot(true);
	sync_timer->connect("timeout", callable_mp(this, &DialogueEditorDock::_sync_text));
	add_child(sync_timer);
	undo_timer = memnew(Timer);
	undo_timer->set_one_shot(true);
	undo_timer->connect("timeout", callable_mp(this, &DialogueEditorDock::_commit_undo));
	add_child(undo_timer);
	problems_timer = memnew(Timer);
	problems_timer->set_one_shot(true);
	problems_timer->connect("timeout", callable_mp(this, &DialogueEditorDock::_update_problems));
	add_child(problems_timer);
	caret_timer = memnew(Timer);
	caret_timer->set_one_shot(true);
	caret_timer->connect("timeout", callable_mp(this, &DialogueEditorDock::_caret_timeout));
	add_child(caret_timer);
	toast_timer = memnew(Timer);
	toast_timer->set_one_shot(true);
	toast_timer->connect("timeout", callable_mp(this, &DialogueEditorDock::_show_toast).bind(String()));
	add_child(toast_timer);

	new_dialog = memnew(EditorFileDialog);
	new_dialog->set_file_mode(EditorFileDialog::FILE_MODE_SAVE_FILE);
	new_dialog->set_access(EditorFileDialog::ACCESS_RESOURCES);
	new_dialog->add_filter("*.talk", TTR("Conversation"));
	new_dialog->set_title(TTR("New conversation"));
	new_dialog->connect("file_selected", callable_mp(this, &DialogueEditorDock::_new_conversation_chosen));
	add_child(new_dialog);
	since_dialog = memnew(EditorFileDialog);
	since_dialog->set_file_mode(EditorFileDialog::FILE_MODE_OPEN_FILE);
	since_dialog->set_access(EditorFileDialog::ACCESS_RESOURCES);
	since_dialog->add_filter("*.json", TTR("Recording snapshot"));
	since_dialog->set_title(TTR("Lines changed since which snapshot?"));
	since_dialog->connect("file_selected", callable_mp(this, &DialogueEditorDock::_pickup_chosen));
	add_child(since_dialog);
	compare_dialog = memnew(EditorFileDialog);
	compare_dialog->set_file_mode(EditorFileDialog::FILE_MODE_OPEN_FILE);
	compare_dialog->set_access(EditorFileDialog::ACCESS_RESOURCES);
	compare_dialog->add_filter("*.talk", TTR("Conversation"));
	compare_dialog->set_title(TTR("Compare with which file?"));
	compare_dialog->connect("file_selected", callable_mp(this, &DialogueEditorDock::_compare_file_chosen));
	add_child(compare_dialog);
	import_dialog = memnew(EditorFileDialog);
	import_dialog->set_file_mode(EditorFileDialog::FILE_MODE_OPEN_FILES);
	import_dialog->set_access(EditorFileDialog::ACCESS_FILESYSTEM);
	import_dialog->add_filter("*.dtl,*.yarn,*.ink,*.json", TTR("Dialogic, Yarn, Ink or articy:draft"));
	import_dialog->set_title(TTR("Import dialogue: choose the files"));
	import_dialog->connect("files_selected", callable_mp(this, &DialogueEditorDock::_import_chosen));
	add_child(import_dialog);
	import_report = memnew(AcceptDialog);
	import_report->set_title(TTR("Import dialogue: what could not be converted"));
	import_report->set_ok_button_text(TTR("Close"));
	import_report->set_min_size(Size2(760, 420));
	import_text = memnew(TextEdit);
	import_text->set_editable(false);
	import_text->set_custom_minimum_size(Size2(720, 340));
	import_report->add_child(import_text);
	add_child(import_report);

	_show_page();
}

void DialogueEditorDock::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_THEME_CHANGED: {
			if (code && EditorSettings::get_singleton()) {
				code->add_theme_font_override("font", get_theme_font(SNAME("source"), EditorStringName(EditorFonts)));
				code->add_theme_font_size_override(SceneStringName(font_size), get_theme_font_size(SNAME("source_size"), EditorStringName(EditorFonts)));
			}
		} break;
	}
}

void DialogueEditorDock::_bind_methods() {
	ClassDB::bind_method(D_METHOD("_apply_text", "text"), &DialogueEditorDock::_apply_text);
}

void DialogueEditorDock::_show_page() {
	const bool open = res.is_valid();
	start_page->set_visible(!open);
	main_box->set_visible(open);
}

void DialogueEditorDock::_update_title() {
	const bool dirty = has_unsaved();
	file_label->set_text(path.get_file() + (dirty ? " *" : ""));
	save_button->set_disabled(!dirty);
	if (dirty) {
		unsaved_paths.insert(path);
	} else {
		unsaved_paths.erase(path);
	}
}

bool DialogueEditorDock::has_unsaved() const {
	if (res.is_null()) {
		return false;
	}
	const String now = text_pending ? code->get_text() : const_cast<DialogueResource *>(res.ptr())->get_source();
	return now != saved_text;
}

int DialogueEditorDock::_history_id() const {
	return EditorUndoRedoManager::get_singleton()->get_history_id_for_object(res.ptr());
}

// ---------------------------------------------------------------------------------------------------------------------------
// Opening

void DialogueEditorDock::open_resource(const Ref<DialogueResource> &p_resource) {
	if (p_resource.is_null() || p_resource == res) {
		return;
	}
	_flush();
	res = p_resource;
	path = res->get_path();
	const String disk = path.is_empty() || !FileAccess::exists(path) ? res->get_source() : FileAccess::get_file_as_string(path);
	if (!unsaved_paths.has(path) && res->get_source() != disk) {
		res->set_source(disk); // the file changed under the cache
	}
	saved_text = disk;
	const String text = res->get_source();
	last_text = text;
	code->set_text(text);
	code->clear_undo_history();
	Ref<EditorSyntaxHighlighter> hl = DialogueEditor::create_highlighter();
	hl->_set_edited_resource(res);
	code->set_syntax_highlighter(hl);
	graph->set_resource(res);
	preview->set_resource(res);
	text_pending = false;
	last_key = String();
	_clear_coverage();
	last_diff.clear();
	diff_tree->clear();
	diff_status->set_text(TTR("Use Review > Compare with the git version, or with another file."));
	diff_html_button->set_disabled(true);
	_show_page();
	_update_title();
	_update_problems();
}

void DialogueEditorDock::open_path(const String &p_path, int p_line) {
	if (p_path != path || res.is_null()) {
		Ref<DialogueResource> r = ResourceLoader::load(p_path, "DialogueResource");
		if (r.is_null()) {
			_show_toast(vformat(TTR("Could not open %s."), p_path));
			return;
		}
		open_resource(r);
	}
	if (p_line > 0) {
		_goto_line(p_line);
	}
}

void DialogueEditorDock::_goto_line(int p_line) {
	if (!code) {
		return;
	}
	code->set_caret_line(MAX(p_line - 1, 0));
	code->set_caret_column(0);
	code->center_viewport_to_caret();
	code->grab_focus();
}

// ---------------------------------------------------------------------------------------------------------------------------
// Text and tree: one file

void DialogueEditorDock::_text_changed() {
	if (res.is_null()) {
		return;
	}
	text_pending = true;
	sync_timer->start(0.3);
	undo_timer->start(1.2);
	_update_title();
	if (graph->has_coverage()) {
		_clear_coverage(TTR("The file changed, so the coverage no longer fits it: play it again."));
	}
}

void DialogueEditorDock::_sync_text() {
	if (res.is_null() || !text_pending) {
		return;
	}
	text_pending = false;
	preview->stop(TTR("The conversation was stopped because the file changed."));
	res->set_source(code->get_text());
	graph->refresh();
	problems_timer->start(0.35);
	_update_title();
}

void DialogueEditorDock::_commit_undo() {
	if (res.is_null()) {
		return;
	}
	_sync_text();
	const String text = res->get_source();
	if (text != last_text) {
		_push_undo(TTR("Edit dialogue text"), last_text, text);
		last_text = text;
	}
}

void DialogueEditorDock::_flush() {
	if (res.is_null()) {
		return;
	}
	sync_timer->stop();
	undo_timer->stop();
	_commit_undo();
}

void DialogueEditorDock::_push_undo(const String &p_label, const String &p_before, const String &p_after) {
	EditorUndoRedoManager *um = EditorUndoRedoManager::get_singleton();
	um->create_action_for_history(p_label, _history_id(), UndoRedo::MERGE_DISABLE, false, false);
	um->add_do_method(this, "_apply_text", p_after);
	um->add_undo_method(this, "_apply_text", p_before);
	um->commit_action(false);
}

// Makes the text pane read as p_text by changing only the part that differs, so the cursor, the scroll and the selection stay where they are.
void DialogueEditorDock::_patch_text(const String &p_text) {
	const String cur = code->get_text();
	if (cur == p_text) {
		return;
	}
	int prefix = 0;
	const int max_prefix = MIN(cur.length(), p_text.length());
	while (prefix < max_prefix && cur[prefix] == p_text[prefix]) {
		prefix++;
	}
	int suffix = 0;
	while (suffix < max_prefix - prefix && cur[cur.length() - 1 - suffix] == p_text[p_text.length() - 1 - suffix]) {
		suffix++;
	}
	auto place = [&](int p_offset, int &r_line, int &r_col) {
		r_line = 0;
		int last_break = -1;
		for (int i = 0; i < p_offset; i++) {
			if (cur[i] == '\n') {
				r_line++;
				last_break = i;
			}
		}
		r_col = p_offset - last_break - 1;
	};
	int l0, c0, l1, c1;
	place(prefix, l0, c0);
	place(cur.length() - suffix, l1, c1);
	code->begin_complex_operation();
	if (l0 != l1 || c0 != c1) {
		code->remove_text(l0, c0, l1, c1);
	}
	const String added = p_text.substr(prefix, p_text.length() - prefix - suffix);
	if (!added.is_empty()) {
		code->insert_text(added, l0, c0);
	}
	code->end_complex_operation();
	if (code->get_text() != p_text) {
		code->set_text(p_text); // the patch missed: say it whole
	}
}

void DialogueEditorDock::_graph_before_edit() {
	_flush();
}

void DialogueEditorDock::_graph_edited(const String &p_label, const String &p_before, const String &p_after, int p_kind) {
	if (res.is_null()) {
		return;
	}
	preview->stop(TTR("The conversation was stopped because the file changed."));
	_patch_text(p_after);
	text_pending = false;
	sync_timer->stop();
	undo_timer->stop();
	_push_undo(p_label, p_before, p_after);
	last_text = p_after;
	problems_timer->start(0.35);
	_update_title();
	if (graph->has_coverage()) {
		_clear_coverage(TTR("The file changed, so the coverage no longer fits it: play it again."));
	}
}

void DialogueEditorDock::_apply_text(const String &p_text) {
	if (res.is_null()) {
		return;
	}
	preview->stop(TTR("The conversation was stopped because the file changed."));
	sync_timer->stop();
	undo_timer->stop();
	text_pending = false;
	_patch_text(p_text);
	res->set_source(p_text);
	graph->refresh();
	last_text = p_text;
	problems_timer->start(0.2);
	_update_title();
}

void DialogueEditorDock::_undo() {
	if (res.is_null()) {
		return;
	}
	_flush();
	EditorUndoRedoManager::get_singleton()->undo_history(_history_id());
}

void DialogueEditorDock::_redo() {
	if (res.is_null()) {
		return;
	}
	_flush();
	EditorUndoRedoManager::get_singleton()->redo_history(_history_id());
}

void DialogueEditorDock::_code_input(const Ref<InputEvent> &p_event) {
	if (p_event.is_null() || !p_event->is_pressed()) {
		return;
	}
	if (p_event->is_action_pressed("ui_undo", true)) {
		code->accept_event();
		_undo();
	} else if (p_event->is_action_pressed("ui_redo", true)) {
		code->accept_event();
		_redo();
	}
}

void DialogueEditorDock::shortcut_input(const Ref<InputEvent> &p_event) {
	if (res.is_null() || !is_visible_in_tree() || p_event.is_null() || !p_event->is_pressed()) {
		return;
	}
	Viewport *vp = get_viewport();
	Control *focus = vp ? vp->gui_get_focus_owner() : nullptr;
	if (!focus || !is_ancestor_of(focus) || focus == code || Object::cast_to<LineEdit>(focus) || Object::cast_to<TextEdit>(focus)) {
		return; // the text pane and the fields have their own undo
	}
	if (p_event->is_action_pressed("ui_undo", true)) {
		accept_event();
		_undo();
	} else if (p_event->is_action_pressed("ui_redo", true)) {
		accept_event();
		_redo();
	}
}

// ---------------------------------------------------------------------------------------------------------------------------
// The cursor and the graph follow each other

void DialogueEditorDock::_caret_changed() {
	if (res.is_null() || text_pending) {
		return;
	}
	caret_timer->start(0.15);
}

void DialogueEditorDock::_caret_timeout() {
	if (res.is_null() || text_pending || !code->has_focus()) {
		return;
	}
	const int line = code->get_caret_line() + 1;
	if (line == last_caret_line) {
		return;
	}
	last_caret_line = line;
	const String key = graph->entry_key_at_line(line);
	if (!key.is_empty() && key != last_key) {
		last_key = key;
		graph->select_entry(key, true);
	}
}

void DialogueEditorDock::_entry_picked(const String &p_key, int p_line) {
	last_key = p_key;
	if (text_toggle->is_pressed() && p_line > 0) {
		code->set_caret_line(p_line - 1, false);
		code->set_caret_column(0);
		code->center_viewport_to_caret();
		last_caret_line = p_line;
	}
}

// ---------------------------------------------------------------------------------------------------------------------------
// Problems

String DialogueEditorDock::_fix_label(const Dictionary &p_problem, String *r_name) const {
	const String code_name = p_problem.get("code", "");
	const String message = p_problem.get("message", "");
	String name;
	const int a = message.find_char('`');
	if (a >= 0) {
		const int b = message.find_char('`', a + 1);
		if (b > a) {
			name = message.substr(a + 1, b - a - 1);
		}
	}
	if (r_name) {
		*r_name = name;
	}
	if (code_name == "target.unknown" && !name.is_empty() && message.begins_with("There is no node")) {
		return vformat(TTR("Create the node `%s`"), name);
	}
	if (code_name == "speaker.undeclared" && !name.is_empty()) {
		return vformat(TTR("Declare the speaker `%s`"), name);
	}
	if (code_name == "line.no_id") {
		return TTR("Add line IDs");
	}
	if (code_name == "line.id_duplicate" || code_name == "line.id_duplicate_file") {
		return TTR("Give this one a new ID");
	}
	return String();
}

void DialogueEditorDock::_update_problems() {
	if (res.is_null()) {
		return;
	}
	problems = res->get_problems(true);
	if (!path.is_empty() && path.get_extension().to_lower() == "talk") {
		// Task 759: an ID another conversation has, and (only when the project has translations or a voice folder) what lacks one.
		problems.append_array(DialogueLocalisation::get_id_clashes(res, path));
		problems.append_array(DialogueLocalisation::get_file_problems(res, path, "info"));
	}
	problem_tree->clear();
	TreeItem *root = problem_tree->create_item();
	int errors = 0;
	int warnings = 0;
	for (int i = 0; i < problems.size(); i++) {
		const Dictionary d = problems[i];
		const String sev = d["severity"];
		errors += sev == "error";
		warnings += sev == "warning";
		TreeItem *item = problem_tree->create_item(root);
		item->set_text(0, vformat("%d:%d", int(d["line"]), int(d["column"])));
		item->set_text(1, String(d["message"]));
		item->set_tooltip_text(1, String(d["code"]));
		item->set_metadata(0, d);
		const Color c = sev == "error" ? Color(1.0, 0.5, 0.5) : (sev == "warning" ? Color(1.0, 0.88, 0.5) : Color(0.6, 0.78, 1.0));
		item->set_custom_color(0, c);
		item->set_custom_color(1, c);
	}
	graph->set_problems(problems);
	problems_button->set_text(errors + warnings == 0 ? TTR("No problems") : vformat(TTR("%d errors, %d warnings"), errors, warnings));
	fix_button->set_disabled(true);
	fix_button->set_text(TTR("Fix"));
}

void DialogueEditorDock::_problem_selected() {
	TreeItem *item = problem_tree->get_selected();
	if (!item) {
		return;
	}
	const Dictionary d = item->get_metadata(0);
	const String label = _fix_label(d);
	fix_button->set_text(label.is_empty() ? TTR("Fix") : label);
	fix_button->set_disabled(label.is_empty());
	fix_button->set_tooltip_text(label.is_empty() ? TTR("This one has no automatic fix: the message says what to change.") : String());
	const int line = d.get("line", 0);
	if (line > 0) {
		_goto_line(line);
		const String key = graph->entry_key_at_line(line);
		if (!key.is_empty()) {
			last_key = key;
			graph->select_entry(key, true);
		}
	}
}

void DialogueEditorDock::_problem_activated() {
	_problem_selected();
}

void DialogueEditorDock::_fix_pressed() {
	TreeItem *item = problem_tree->get_selected();
	if (!item || res.is_null()) {
		return;
	}
	_flush();
	const Dictionary d = item->get_metadata(0);
	String name;
	const String label = _fix_label(d, &name);
	const String c = d["code"];
	if (label.is_empty()) {
		return;
	}
	if (c == "target.unknown") {
		graph->op_add_node(name, graph->get_view_center());
	} else if (c == "speaker.undeclared") {
		graph->op_add_speaker(name, name.capitalize());
	} else if (c == "line.no_id") {
		graph->op_add_line_ids();
	} else if (c == "line.id_duplicate") {
		const int sid = graph->stmt_at_line(int(d["line"]));
		if (sid > 0) {
			Dictionary st = res->get_statement(sid);
			Dictionary tags = st["tags"];
			tags.erase("id");
			Dictionary spec;
			spec["tags"] = tags;
			graph->op_update(sid, spec);
			graph->op_add_line_ids();
		}
	}
}

void DialogueEditorDock::_show_toast(const String &p_message) {
	if (!toast) {
		return;
	}
	toast->set_text(p_message);
	if (!p_message.is_empty()) {
		toast_timer->start(6.0);
	}
}

// ---------------------------------------------------------------------------------------------------------------------------
// Commands

void DialogueEditorDock::save_now() {
	_save();
}

void DialogueEditorDock::_save() {
	if (res.is_null() || path.is_empty()) {
		return;
	}
	_flush();
	const Error err = ResourceSaver::save(res, path);
	if (err != OK) {
		_show_toast(vformat(TTR("Could not save %s."), path));
		return;
	}
	saved_text = res->get_source();
	if (EditorFileSystem::get_singleton()) {
		EditorFileSystem::get_singleton()->update_file(path);
	}
	_update_title();
}

void DialogueEditorDock::_toggle_text(bool p_on) {
	code->set_visible(p_on);
	if (!p_on && !graph->is_visible()) {
		graph_toggle->set_pressed(true);
	}
}

void DialogueEditorDock::_toggle_graph(bool p_on) {
	graph->set_visible(p_on);
	if (!p_on && !code->is_visible()) {
		text_toggle->set_pressed(true);
	}
}

void DialogueEditorDock::_toggle_bottom(bool p_on) {
	bottom->set_visible(p_on);
	if (bottom_toggle->is_pressed() != p_on) {
		bottom_toggle->set_pressed(p_on);
	}
	if (p_on) {
		bottom->set_current_tab(0);
	}
}

void DialogueEditorDock::_play_from_cursor() {
	if (res.is_null()) {
		return;
	}
	_flush();
	String key = graph->entry_key_at_line(code->get_caret_line() + 1);
	if (key.is_empty() || !code->has_focus()) {
		key = last_key.is_empty() ? String("start") : last_key;
	}
	_play_requested(key);
}

void DialogueEditorDock::_play_requested(const String &p_key) {
	_flush();
	_toggle_bottom(true);
	bottom->set_current_tab(bottom->get_tab_idx_from_control(preview));
	preview->play(p_key);
}

void DialogueEditorDock::_extract_selection() {
	if (res.is_null()) {
		return;
	}
	_flush();
	int from = code->get_caret_line() + 1;
	int to = from;
	if (code->has_selection()) {
		from = code->get_selection_from_line() + 1;
		to = code->get_selection_to_line() + 1;
		if (code->get_selection_to_column() == 0 && to > from) {
			to--;
		}
	}
	const int sid = graph->stmt_at_line(from);
	if (sid <= 0) {
		_show_toast(TTR("Select lines inside a node first."));
		return;
	}
	graph->ask_extract(sid, graph->count_siblings_in_lines(sid, to));
}

void DialogueEditorDock::_node_menu_pressed(int p_id) {
	if (p_id == NM_IMPORT) {
		_import_pressed();
		return;
	}
	if (res.is_null()) {
		return;
	}
	_flush();
	const String key = graph->entry_key_at_line(code->get_caret_line() + 1);
	switch (p_id) {
		case NM_NEW:
			graph->ask_new_node(graph->get_view_center());
			break;
		case NM_RENAME:
			if (key.is_empty()) {
				_show_toast(TTR("Put the cursor in a node first."));
			} else {
				graph->ask_rename(key);
			}
			break;
		case NM_EXTRACT:
			_extract_selection();
			break;
		case NM_DELETE: {
			GraphNode *gn = key.is_empty() ? nullptr : graph->get_graph_node(key);
			const int sid = graph->stmt_at_line(code->get_caret_line() + 1);
			if (gn && sid > 0) {
				const Stmt *s = res->get_tree().get(sid);
				while (s && s->parent) {
					s = s->parent;
				}
				if (s) {
					graph->op_delete_node(s->id);
				}
			} else {
				_show_toast(TTR("Put the cursor in a node first."));
			}
		} break;
		case NM_TIDY:
			graph->op_arrange();
			break;
		case NM_IDS: {
			const int n = graph->op_add_line_ids();
			_show_toast(n > 0 ? vformat(TTR("%d line IDs added."), n) : TTR("Every line already has an ID."));
		} break;
		case NM_PLAY:
			_play_from_cursor();
			break;
		case NM_SCRIPT:
			_open_in_script_editor();
			break;
		default:
			break;
	}
}

void DialogueEditorDock::run_command(const String &p_command) {
	if (p_command == "new_node") {
		_node_menu_pressed(NM_NEW);
	} else if (p_command == "rename") {
		_node_menu_pressed(NM_RENAME);
	} else if (p_command == "extract") {
		_node_menu_pressed(NM_EXTRACT);
	} else if (p_command == "tidy") {
		_node_menu_pressed(NM_TIDY);
	} else if (p_command == "ids") {
		_node_menu_pressed(NM_IDS);
	} else if (p_command == "play") {
		_play_from_cursor();
	} else if (p_command == "find") {
		make_visible();
		find_edit->grab_focus();
	} else if (p_command == "new_conversation") {
		_new_conversation_pressed();
	} else if (p_command == "ids_all") {
		_loc_menu_pressed(LM_IDS_ALL);
	} else if (p_command == "export_pot") {
		_loc_menu_pressed(LM_POT);
	} else if (p_command == "export_csv") {
		_loc_menu_pressed(LM_CSV);
	} else if (p_command == "export_scripts") {
		_loc_menu_pressed(LM_SCRIPTS_CSV);
	} else if (p_command == "fuzz") {
		_review_menu_pressed(RM_FUZZ);
	} else if (p_command == "diff_git") {
		_review_menu_pressed(RM_DIFF_GIT);
	}
}

// ---------------------------------------------------------------------------------------------------------------------------
// Coverage from the fuzzer (task 762) and the story diff (task 767)

void DialogueEditorDock::_review_menu_pressed(int p_id) {
	switch (p_id) {
		case RM_FUZZ:
			_fuzz_pressed();
			break;
		case RM_CLEAR_COVERAGE:
			_clear_coverage();
			break;
		case RM_DIFF_GIT:
			_compare_git();
			break;
		case RM_DIFF_FILE:
			compare_dialog->popup_file_dialog();
			break;
		case RM_DIFF_HTML:
			_save_diff_html();
			break;
		default:
			break;
	}
}

void DialogueEditorDock::_fuzz_pressed() {
	if (res.is_null()) {
		return;
	}
	_flush();
	Ref<DialogueFuzzer> fuzzer;
	fuzzer.instantiate();
	fuzzer->set_runs(int(fuzz_runs_box->get_value()));
	Array list;
	list.push_back(res);
	const Dictionary report = fuzzer->fuzz(list);
	coverage_tree->clear();
	TreeItem *root = coverage_tree->create_item();
	int errors = 0;
	int warnings = 0;
	for (const DialogueFuzzer::Finding &f : fuzzer->get_finding_list()) {
		errors += f.severity == "error";
		warnings += f.severity == "warning";
		TreeItem *item = coverage_tree->create_item(root);
		item->set_text(0, f.line > 0 ? vformat("%d:%d", f.line, MAX(f.column, 1)) : String());
		item->set_text(1, f.message + (f.count > 1 ? vformat(" (%d times)", f.count) : String()));
		item->set_tooltip_text(1, f.code);
		item->set_metadata(0, f.line);
		const Color c = f.severity == "error" ? Color(1.0, 0.45, 0.45) : (f.severity == "warning" ? Color(1.0, 0.85, 0.45) : Color(0.7, 0.7, 0.7));
		item->set_custom_color(0, c);
		item->set_custom_color(1, c);
	}
	const Dictionary cov = fuzzer->get_coverage();
	const String key = path.is_empty() ? String("(unsaved)") : path;
	graph->set_coverage(cov.get(key, Dictionary()));
	const Array files = report.get("files", Array());
	String summary;
	if (!files.is_empty()) {
		const Dictionary f = files[0];
		summary = vformat(TTR("%d lines of %d said, %d choices of %d taken."), int(f["lines_reached"]), int(f["lines_total"]), int(f["choices_taken"]), int(f["choices_total"])) + " ";
	}
	coverage_status->set_text(vformat(TTR("%d runs from each of %d entry point(s). %s%d errors, %d warnings. Red in the graph was never reached."), int(report.get("runs_per_entry", 0)), int(report.get("entry_points", 0)), summary, errors, warnings));
	bottom_toggle->set_pressed(true);
	bottom->set_visible(true);
	bottom->set_current_tab(bottom->get_tab_idx_from_control(Object::cast_to<Control>(coverage_tree->get_parent())));
}

void DialogueEditorDock::_clear_coverage(const String &p_status) {
	if (graph && graph->has_coverage()) {
		graph->set_coverage(Dictionary());
	}
	if (coverage_tree) {
		coverage_tree->clear();
		coverage_status->set_text(p_status.is_empty() ? TTR("Not played yet.") : p_status);
	}
}

void DialogueEditorDock::_coverage_activated() {
	TreeItem *item = coverage_tree->get_selected();
	if (!item) {
		return;
	}
	const int line = item->get_metadata(0);
	if (line > 0) {
		_goto_line(line);
	}
}

void DialogueEditorDock::_compare_git() {
	if (res.is_null()) {
		return;
	}
	if (path.is_empty()) {
		_show_toast(TTR("Save the file first: the git version is found by its path."));
		return;
	}
	_flush();
	_show_diff(DialogueDiff::compare_with_git(path, "HEAD", code->get_text()));
}

void DialogueEditorDock::_compare_file_chosen(const String &p_path) {
	if (res.is_null()) {
		return;
	}
	_flush();
	if (!FileAccess::exists(p_path)) {
		_show_toast(vformat(TTR("Could not read %s."), p_path));
		return;
	}
	_show_diff(DialogueDiff::compare(FileAccess::get_file_as_string(p_path), code->get_text(), p_path.get_file(), (path.is_empty() ? String("this file") : path.get_file()) + " (now)"));
}

void DialogueEditorDock::_show_diff(const Dictionary &p_diff) {
	last_diff = p_diff;
	diff_tree->clear();
	TreeItem *root = diff_tree->create_item();
	diff_html_button->set_disabled(p_diff.has("error"));
	bottom_toggle->set_pressed(true);
	bottom->set_visible(true);
	bottom->set_current_tab(bottom->get_tab_idx_from_control(Object::cast_to<Control>(diff_tree->get_parent())));
	if (p_diff.has("error")) {
		diff_status->set_text(String(p_diff["error"]));
		return;
	}
	if (bool(p_diff.get("empty", true))) {
		diff_status->set_text(vformat(TTR("%s against %s: no changes to the story."), String(p_diff.get("old_name", "")), String(p_diff.get("new_name", ""))));
		return;
	}
	const Dictionary sum = p_diff.get("summary", Dictionary());
	diff_status->set_text(vformat(TTR("%s against %s: %d added, %d removed, %d changed, %d moved."), String(p_diff.get("old_name", "")), String(p_diff.get("new_name", "")), int(sum.get("added", 0)), int(sum.get("removed", 0)), int(sum.get("changed", 0)), int(sum.get("moved", 0))));
	TreeItem *group = nullptr;
	String current;
	bool first = true;
	const Array changes = p_diff.get("changes", Array());
	for (int i = 0; i < changes.size(); i++) {
		const Dictionary c = changes[i];
		const String node = c.get("node", "");
		if (first || node != current) {
			first = false;
			current = node;
			group = diff_tree->create_item(root);
			group->set_text(0, node.is_empty() ? TTR("Cast and speakers") : (String(c["what"]) == "pool" ? TTR("Pool ") : TTR("Node ")) + node);
			group->set_selectable(0, false);
		}
		TreeItem *item = diff_tree->create_item(group);
		item->set_text(0, DialogueDiff::change_title(c));
		const String kind = c["kind"];
		item->set_custom_color(0, kind == "added" ? Color(0.55, 0.9, 0.6) : (kind == "removed" ? Color(1.0, 0.55, 0.5) : (kind == "moved" ? Color(0.55, 0.78, 1.0) : Color(1.0, 0.85, 0.5))));
		const int new_line = c.get("new_line", 0);
		item->set_metadata(0, new_line > 0 ? new_line : int(c.get("old_line", 0)));
		const String shown = kind == "removed" ? String(c.get("old_text", "")) : String(c.get("new_text", ""));
		if (!shown.is_empty() && kind != "changed") {
			TreeItem *t = diff_tree->create_item(item);
			t->set_text(0, shown);
		}
		const Array details = c.get("details", Array());
		for (int k = 0; k < details.size(); k++) {
			TreeItem *d = diff_tree->create_item(item);
			d->set_text(0, String(details[k]));
		}
	}
}

void DialogueEditorDock::_diff_activated() {
	TreeItem *item = diff_tree->get_selected();
	if (!item) {
		return;
	}
	const int line = item->get_metadata(0);
	if (line > 0) {
		_goto_line(line);
	}
}

void DialogueEditorDock::_save_diff_html() {
	if (last_diff.is_empty() || last_diff.has("error")) {
		return;
	}
	const String name = path.is_empty() ? String("conversation") : path.get_file().get_basename();
	const String target = String(DIFFS_FOLDER).path_join(name + ".changes.html");
	if (_write_project_file(target, DialogueDiff::to_html(last_diff, "Story changes: " + name))) {
		_scan_after_export();
		_show_toast(vformat(TTR("Wrote %s."), target));
	}
}

// ---------------------------------------------------------------------------------------------------------------------------
// Line IDs, translations and recordings for the whole project (task 759)

bool DialogueEditorDock::_write_project_file(const String &p_path, const String &p_text) {
	DirAccess::make_dir_recursive_absolute(p_path.get_base_dir());
	Ref<FileAccess> f = FileAccess::open(p_path, FileAccess::WRITE);
	if (f.is_null()) {
		_show_toast(vformat(TTR("Could not write %s."), p_path));
		return false;
	}
	f->store_string(p_text);
	return true;
}

void DialogueEditorDock::_scan_after_export() {
	if (EditorFileSystem::get_singleton()) {
		EditorFileSystem::get_singleton()->scan();
	}
}

void DialogueEditorDock::_loc_menu_pressed(int p_id) {
	PackedStringArray all;
	{
		Vector<String> found;
		DialogueLocalisation::collect_project_files("res://", found);
		for (const String &f : found) {
			all.push_back(f);
		}
	}
	if (all.is_empty() && p_id != LM_IDS_ALL) {
		_show_toast(TTR("The project has no .talk files."));
		return;
	}
	switch (p_id) {
		case LM_IDS_ALL: {
			int n = 0;
			PackedStringArray others;
			for (const String &f : all) {
				if (f != path) {
					others.push_back(f);
				}
			}
			if (res.is_valid() && !path.is_empty()) {
				_flush();
				n += graph->op_add_line_ids();
				_save();
			}
			if (!others.is_empty()) {
				n += DialogueLocalisation::fill_line_ids(others);
				_scan_after_export();
			}
			_show_toast(n > 0 ? vformat(TTR("%d line IDs added."), n) : TTR("Every line already has an ID."));
		} break;
		case LM_POT: {
			const String target = String(TRANSLATIONS_FOLDER).path_join("dialogue.pot");
			if (_write_project_file(target, DialogueLocalisation::make_pot(all))) {
				_scan_after_export();
				_show_toast(vformat(TTR("Wrote %s. Open it in a translation tool, or add it to Project Settings > Localization."), target));
			}
		} break;
		case LM_CSV: {
			const String target = String(TRANSLATIONS_FOLDER).path_join("dialogue.csv");
			Dictionary options;
			if (FileAccess::exists(target)) {
				options["existing"] = target;
			}
			PackedStringArray locales = DialogueLocalisation::get_translation_locales();
			if (_write_project_file(target, DialogueLocalisation::make_csv(all, locales, options))) {
				_scan_after_export();
				_show_toast(vformat(TTR("Wrote %s. Add a column named after a locale (de, fr...) for each language, and translate."), target));
			}
		} break;
		case LM_SCRIPTS_CSV:
		case LM_SCRIPTS_HTML: {
			Dictionary options;
			options["format"] = p_id == LM_SCRIPTS_HTML ? "html" : "csv";
			options["voice_bank"] = Ref<DialogueVoiceBank>(memnew(DialogueVoiceBank));
			const PackedStringArray written = DialogueLocalisation::save_recording_scripts(all, RECORDINGS_FOLDER, options);
			_scan_after_export();
			_show_toast(vformat(TTR("Wrote %d recording scripts to %s."), written.size(), String(RECORDINGS_FOLDER)));
		} break;
		case LM_SNAPSHOT: {
			const String date = Time::get_singleton()->get_date_string_from_system();
			String target = String(RECORDINGS_FOLDER).path_join("snapshots").path_join(date + ".json");
			int n = 2;
			while (FileAccess::exists(target)) {
				target = String(RECORDINGS_FOLDER).path_join("snapshots").path_join(date + "-" + itos(n++) + ".json");
			}
			if (_write_project_file(target, DialogueLocalisation::make_snapshot(all, target.get_file().get_basename(), date))) {
				_scan_after_export();
				_show_toast(vformat(TTR("Wrote %s. Export pickup scripts against it after the lines change."), target));
			}
		} break;
		case LM_PICKUP: {
			since_dialog->set_current_dir(String(RECORDINGS_FOLDER).path_join("snapshots"));
			since_dialog->popup_file_dialog();
		} break;
		default:
			break;
	}
}

void DialogueEditorDock::_pickup_chosen(const String &p_snapshot) {
	Vector<String> found;
	DialogueLocalisation::collect_project_files("res://", found);
	PackedStringArray all;
	for (const String &f : found) {
		all.push_back(f);
	}
	if (res.is_valid() && !path.is_empty()) {
		_flush();
		_save(); // what is on disk is what is exported
	}
	Dictionary options;
	options["since"] = p_snapshot;
	options["voice_bank"] = Ref<DialogueVoiceBank>(memnew(DialogueVoiceBank));
	int total = 0;
	const String folder = String(RECORDINGS_FOLDER).path_join("pickups");
	for (const char *format : { "csv", "html" }) {
		options["format"] = format;
		total += DialogueLocalisation::save_recording_scripts(all, folder, options).size();
	}
	_scan_after_export();
	_show_toast(total > 0 ? vformat(TTR("Wrote %d pickup scripts to %s."), total, folder) : TTR("Nothing changed since that snapshot."));
}

void DialogueEditorDock::_open_in_script_editor() {
	if (res.is_null() || path.is_empty()) {
		return;
	}
	_save();
	ScriptEditor *se = EditorInterface::get_singleton()->get_script_editor();
	if (se) {
		se->open_file(path);
		EditorInterface::get_singleton()->set_main_screen_editor("Script");
	}
}

void DialogueEditorDock::_open_file_requested(const String &p_target) {
	String file, node;
	split_target(p_target, file, node);
	const String target = DialogueResource::resolve_path(path, file);
	if (target.is_empty()) {
		_show_toast(vformat(TTR("There is no file called %s."), file));
		return;
	}
	_flush();
	open_path(target);
	if (!node.is_empty()) {
		const String key = node;
		graph->select_entry(key, true);
	}
}

void DialogueEditorDock::_import_pressed() {
	import_dialog->popup_file_dialog();
}

// Each chosen file becomes res://dialogue/<name>.talk (a name already taken gets _2, _3...: nothing is overwritten); what could not be
// converted is listed in a window, and the first conversation opens.
void DialogueEditorDock::_import_chosen(const PackedStringArray &p_files) {
	Vector<DialogueImporter::Item> items;
	PackedStringArray written;
	for (const String &f : p_files) {
		const String format = DialogueImporter::format_for_path(f);
		if (format.is_empty()) {
			continue;
		}
		String target = String("res://dialogue").path_join(f.get_file().get_basename() + ".talk");
		int n = 2;
		while (FileAccess::exists(target)) {
			target = String("res://dialogue").path_join(f.get_file().get_basename() + "_" + itos(n++) + ".talk");
		}
		DialogueImporter::convert_path(format, f, target, Dictionary(), items, &written);
	}
	_scan_after_export();
	String report = vformat(TTR("%d conversation(s) written to res://dialogue:"), written.size()) + "\n";
	for (const String &w : written) {
		report += "  " + w + "\n";
	}
	report += "\n" + (items.is_empty() ? TTR("Everything was converted.") : DialogueImporter::format_items(items));
	import_text->set_text(report);
	import_report->popup_centered();
	if (!written.is_empty()) {
		_flush();
		open_path(written[0]);
	}
}

void DialogueEditorDock::_new_conversation_pressed() {
	new_dialog->set_current_path("res://dialogue/new_conversation.talk");
	new_dialog->popup_file_dialog();
}

void DialogueEditorDock::_new_conversation_chosen(const String &p_path) {
	String target = p_path;
	if (target.get_extension().to_lower() != "talk") {
		target += ".talk";
	}
	Ref<DialogueResource> r;
	r.instantiate();
	r->set_source(
			"speaker narrator \"Narrator\"\n"
			"speaker friend \"Friend\"\n"
			"\n"
			"node start {\n"
			"    friend: Hello! Have you got a minute?\n"
			"    - Of course.  {\n"
			"        friend: Lovely. Follow me.\n"
			"    }\n"
			"    - Not now.  {\n"
			"        -> END\n"
			"    }\n"
			"}\n");
	r->assign_line_ids(DialogueResource::default_prefix(target));
	DirAccess::make_dir_recursive_absolute(target.get_base_dir());
	{
		Ref<FileAccess> f = FileAccess::open(target, FileAccess::WRITE);
		if (f.is_null()) {
			_show_toast(vformat(TTR("Could not create %s."), target));
			return;
		}
		f->store_string(r->get_source());
	}
	if (EditorFileSystem::get_singleton()) {
		EditorFileSystem::get_singleton()->update_file(target);
	}
	open_path(target);
	make_visible();
}

// ---------------------------------------------------------------------------------------------------------------------------
// Find in every conversation

void DialogueEditorDock::_find_submitted(const String &p_text) {
	const String needle = p_text.strip_edges();
	find_tree->clear();
	TreeItem *root = find_tree->create_item();
	if (needle.is_empty()) {
		find_status->set_text(String());
		return;
	}
	_toggle_bottom(true);
	bottom->set_current_tab(bottom->get_tab_idx_from_control(Object::cast_to<Control>(find_tree->get_parent())));
	Vector<String> files;
	DialogueCheck::collect_files("res://", files);
	const String low = needle.to_lower();
	int hits = 0;
	int searched = 0;
	for (const String &f : files) {
		// The open file is searched as it is in the editor, not as it was saved.
		const String text = f == path && res.is_valid() ? code->get_text() : FileAccess::get_file_as_string(f);
		searched++;
		const Vector<String> lines = text.split("\n");
		for (int i = 0; i < lines.size() && hits < 500; i++) {
			if (lines[i].to_lower().contains(low)) {
				TreeItem *item = find_tree->create_item(root);
				item->set_text(0, vformat("%s:%d", f.trim_prefix("res://"), i + 1));
				item->set_text(1, lines[i].strip_edges());
				Dictionary d;
				d["path"] = f;
				d["line"] = i + 1;
				item->set_metadata(0, d);
				hits++;
			}
		}
	}
	find_status->set_text(vformat(TTR("%d matches in %d files%s"), hits, searched, hits >= 500 ? TTR(" (the first 500)") : String()));
}

void DialogueEditorDock::_find_activated() {
	TreeItem *item = find_tree->get_selected();
	if (!item) {
		return;
	}
	const Dictionary d = item->get_metadata(0);
	_flush();
	open_path(d["path"], d["line"]);
}

// ---------------------------------------------------------------------------------------------------------------------------
// The plugin

bool DialogueEditorPlugin::handles(Object *p_object) const {
	return p_object && p_object->is_class("DialogueResource");
}

void DialogueEditorPlugin::edit(Object *p_object) {
	DialogueResource *r = Object::cast_to<DialogueResource>(p_object);
	if (r) {
		dock->open_resource(Ref<DialogueResource>(r));
	}
}

void DialogueEditorPlugin::make_visible(bool p_visible) {
	if (p_visible) {
		dock->open();
	}
}

void DialogueEditorPlugin::set_current() {
	dock->make_visible();
}

void DialogueEditorPlugin::clear() {
}

String DialogueEditorPlugin::get_unsaved_status(const String &p_for_scene) const {
	if (!p_for_scene.is_empty() || !dock->has_unsaved()) {
		return String();
	}
	PackedStringArray message;
	message.push_back(TTR("Save changes to the following file(s) before quitting?"));
	message.push_back(dock->get_path());
	return String("\n").join(message);
}

void DialogueEditorPlugin::save_external_data() {
	if (dock->has_unsaved()) {
		dock->save_now();
	}
}

void DialogueEditorPlugin::apply_changes() {
	// Settles typing into the tree before a scene is saved or run; the file itself is saved by Save.
	if (dock->get_resource().is_valid()) {
		dock->save_now();
	}
}

DialogueEditorPlugin::DialogueEditorPlugin() {
	dock = memnew(DialogueEditorDock);
	EditorDockManager::get_singleton()->add_dock(dock);
	EditorCommandPalette *palette = EditorCommandPalette::get_singleton();
	if (palette) {
		struct Cmd {
			const char *name;
			const char *key;
			const char *run;
		};
		static const Cmd CMDS[] = {
			{ "Dialogue: New conversation (talk, speech, cutscene)", "dialogue/new_conversation", "new_conversation" },
			{ "Dialogue: New node", "dialogue/new_node", "new_node" },
			{ "Dialogue: Rename the node at the cursor", "dialogue/rename", "rename" },
			{ "Dialogue: Move the selected lines into a new node", "dialogue/extract", "extract" },
			{ "Dialogue: Tidy the graph", "dialogue/tidy", "tidy" },
			{ "Dialogue: Add line IDs", "dialogue/ids", "ids" },
			{ "Dialogue: Add line IDs to every conversation", "dialogue/ids_all", "ids_all" },
			{ "Dialogue: Export translations (POT)", "dialogue/export_pot", "export_pot" },
			{ "Dialogue: Export translations (CSV)", "dialogue/export_csv", "export_csv" },
			{ "Dialogue: Export recording scripts", "dialogue/export_scripts", "export_scripts" },
			{ "Dialogue: Play from the cursor (conversation, talk)", "dialogue/play", "play" },
			{ "Dialogue: Find in all conversations", "dialogue/find", "find" },
			{ "Dialogue: Play it many times (coverage)", "dialogue/fuzz", "fuzz" },
			{ "Dialogue: Compare with the git version", "dialogue/diff_git", "diff_git" },
		};
		for (const Cmd &c : CMDS) {
			palette->add_command(c.name, c.key, callable_mp(dock, &DialogueEditorDock::run_command).bind(String(c.run)));
		}
	}
}
