/**************************************************************************/
/*  html_ui_editor_commands.cpp                                           */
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

// The UI screen's list of actions (html_ui_commands.h): each is declared once here, with what it does and why it cannot. The shortcut, the
// palette entry, the keys the canvas and the tree listen for and the right-click menus are made from this table.

#include "../view/html_element.h"
#include "../view/html_view.h"
#include "html_code_editor.h"
#include "html_go_to.h"
#include "html_source_patcher.h"
#include "html_ui_designer.h"
#include "html_ui_editor_plugin.h"
#include "html_ui_tools.h"
#include "tokens_import_dialog.h"

#include "core/input/input_event.h"
#include "core/object/callable_mp.h"
#include "editor/settings/editor_command_palette.h"
#include "editor/settings/editor_settings.h"
#include "scene/gui/check_button.h"
#include "scene/gui/code_edit.h"
#include "scene/gui/item_list.h"
#include "scene/gui/line_edit.h"
#include "scene/gui/option_button.h"
#include "scene/gui/popup_menu.h"
#include "scene/gui/tab_container.h"
#include "scene/gui/tree.h"
#include "scene/main/viewport.h"
#include "scene/scene_string_names.h"
#include "servers/display/display_server.h"

using HtmlUI::EditorCommand;
using HtmlUI::HtmlSourceNode;
using HtmlUI::HtmlSourcePatcher;
using HtmlUI::SourceEdit;
namespace SourceText = HtmlUI::SourceText;

HtmlUIEditor *HtmlUIEditor::active_editor = nullptr;

namespace {

bool _in_palette(const String &p_id) {
	List<String> actions;
	EditorCommandPalette::get_singleton()->get_actions_list(&actions);
	return actions.find(p_id) != nullptr;
}

} // namespace

// ---- Why a command cannot run ----

String HtmlUIEditor::_why_no_page(const HtmlUIEditor *p_editor) {
	return p_editor->document.is_null() ? TTR("Open an HTML page or a style sheet first.") : String();
}

String HtmlUIEditor::_why_no_element(const HtmlUIEditor *p_editor) {
	const String page = _why_no_page(p_editor);
	if (!page.is_empty()) {
		return page;
	}
	return p_editor->selected_node < 0 ? TTR("Select an element first: click it in the page or in the HTML dock.") : String();
}

String HtmlUIEditor::_why_no_source(const HtmlUIEditor *p_editor) {
	const String page = _why_no_page(p_editor);
	if (!page.is_empty()) {
		return page;
	}
	return p_editor->is_source_shown() ? String() : TTR("Show the Source first.");
}

String HtmlUIEditor::_why_no_design(const HtmlUIEditor *p_editor) {
	const String page = _why_no_page(p_editor);
	if (!page.is_empty()) {
		return page;
	}
	if (!p_editor->designer->is_active()) {
		return TTR("Switch Design on first.");
	}
	return p_editor->selection.is_empty() ? TTR("Select an element first: click it on the page.") : String();
}

// ---- What the commands do ----

void HtmlUIEditor::_cmd_wrap_in_box() {
	if (selected_node < 0) {
		return;
	}
	const HtmlSourceNode &n = tree.get(selected_node);
	if (n.parent < 0 || !n.span.is_valid() || n.tag == "html" || n.tag == "body" || n.tag == "head") {
		_show_status(TTR("The page's html, head and body elements cannot be wrapped."), true);
		return;
	}
	const String element = source.substr(n.span.begin, n.span.end - n.span.begin).replace("\r\n", "\n");
	String wrapped;
	if (SourceText::only_space_before_on_line(source, n.span.begin)) {
		const String indent = SourceText::line_indent(source, n.span.begin);
		const String unit = SourceText::detect_indent_unit(source);
		wrapped = "<div>\n" + indent + unit + SourceText::reindent_following_lines(element, indent, indent + unit) + "\n" + indent + "</div>";
	} else {
		wrapped = "<div>" + element + "</div>";
	}
	Vector<SourceEdit> edits;
	edits.push_back(SourceEdit(n.span.begin, n.span.end, wrapped));
	pending_select_offset = n.span.begin;
	_apply_html_edits(TTR("Wrap in a box"), edits, String());
}

void HtmlUIEditor::_cmd_add_class() {
	if (selected_node < 0) {
		return;
	}
	// The class field of the Inspector: the Attributes tab it came from is hidden now (task 731).
	_show_element_in_inspector(true);
	element_properties->focus_property("element/class");
	_show_status(TTR("Type the class name and press Enter."));
}

void HtmlUIEditor::_cmd_show_in_source() {
	if (selected_node < 0) {
		return;
	}
	show_source(true);
	_select_source_location(selected_node);
	code_edit->grab_focus();
}

void HtmlUIEditor::_cmd_select_parent() {
	if (selected_node < 0) {
		return;
	}
	int parent = tree.get(selected_node).parent;
	while (parent >= 0 && tree.get(parent).type != HtmlSourceNode::ELEMENT) {
		parent = tree.get(parent).parent;
	}
	if (parent < 0) {
		_show_status(TTR("This element has no parent to select."), true);
		return;
	}
	_select_node(parent);
}

void HtmlUIEditor::_cmd_step_file(int p_direction) {
	const int count = file_option->get_item_count();
	if (!file_option->is_visible() || count < 2) {
		return;
	}
	const int next = (file_option->get_selected() + p_direction + count) % count;
	file_option->select(next);
	_file_selected(next);
}

void HtmlUIEditor::_cmd_step_zoom(int p_direction) {
	const int count = zoom_option->get_item_count();
	int index = zoom_option->get_selected();
	if (index <= 0) {
		index = 4; // From "Fit", the first step is 100%.
	} else {
		index = CLAMP(index + p_direction, 1, count - 1);
	}
	_cmd_choose_zoom(index);
}

void HtmlUIEditor::_cmd_choose_zoom(int p_index) {
	zoom_option->select(p_index);
	_zoom_selected(p_index);
}

void HtmlUIEditor::_cmd_choose_device(int p_index) {
	device_option->select(p_index);
	_device_selected(p_index);
}

void HtmlUIEditor::_cmd_show_tab(int p_index) {
	if (p_index >= 0 && p_index < tabs->get_tab_count()) {
		if (tabs->is_tab_hidden(p_index)) {
			// The Attributes panel is in the Inspector now.
			_show_element_in_inspector(true);
			return;
		}
		tabs->set_current_tab(p_index);
		show_styles();
	}
}

void HtmlUIEditor::_cmd_insert_element(int p_index, bool p_inside) {
	if (p_index >= 0) {
		palette->select(p_index);
	}
	_palette_insert(p_inside);
}

void HtmlUIEditor::_cmd_audit() {
	show_tab_of(audit_list);
	_audit_run();
}

void HtmlUIEditor::_cmd_escape() {
	designer->escape();
}

// The Source view's own keys are handled by its code editor, so a command from the palette or a menu presses its key there.
void HtmlUIEditor::_cmd_press_source_shortcut(const String &p_path) {
	Ref<InputEventKey> key;
	if (EditorSettings::get_singleton() && EditorSettings::get_singleton()->has_shortcut(p_path)) {
		const Array events = EditorSettings::get_singleton()->get_shortcut(p_path)->get_events();
		for (int i = 0; i < events.size() && key.is_null(); i++) {
			key = events[i];
		}
	}
	if (key.is_null()) {
		_show_status(TTR("This command has no key. Give it one in Editor Settings > Shortcuts, under HTML UI."), true);
		return;
	}
	Ref<InputEventKey> press = key->duplicate();
	press->set_pressed(true);
	code_edit->grab_focus();
	code_edit->get_viewport()->push_input(press);
}

// ---- For the tests ----

bool HtmlUIEditor::run_command(const String &p_id) {
	const int index = HtmlUI::HtmlUICommands::find(p_id);
	return index >= 0 && HtmlUI::HtmlUICommands::run(this, index);
}

String HtmlUIEditor::get_command_unavailable(const String &p_id) const {
	const int index = HtmlUI::HtmlUICommands::find(p_id);
	return index >= 0 ? HtmlUI::HtmlUICommands::unavailable(this, index) : String("no such command");
}

// {count, ids, without_shortcut, without_palette_entry, conflicts, rivals, godot_sections}: what the editor made of the list.
Dictionary HtmlUIEditor::get_command_report() const {
	Dictionary report;
	const Vector<EditorCommand> &list = HtmlUI::HtmlUICommands::all();
	PackedStringArray ids, without_shortcut, without_palette;
	for (int i = 0; i < list.size(); i++) {
		const EditorCommand &c = list[i];
		ids.push_back(c.id);
		if (c.menu_only) {
			continue; // Only a menu has it: no shortcut, no palette entry.
		}
		const String shortcut_id = c.shortcut_path.is_empty() ? c.id : c.shortcut_path;
		if (!EditorSettings::get_singleton() || !EditorSettings::get_singleton()->has_shortcut(shortcut_id)) {
			without_shortcut.push_back(c.id);
		}
		if (!EditorCommandPalette::get_singleton() || !_in_palette(c.id)) {
			without_palette.push_back(c.id);
		}
	}
	report["count"] = list.size();
	report["ids"] = ids;
	report["without_shortcut"] = without_shortcut;
	report["without_palette_entry"] = without_palette;
	const Vector<HtmlUI::CommandRival> rivals = HtmlUI::HtmlUICommands::collect_rivals();
	PackedStringArray conflicts;
	for (const String &line : HtmlUI::HtmlUICommands::find_conflicts(rivals)) {
		conflicts.push_back(line);
	}
	report["conflicts"] = conflicts;
	report["rival_count"] = rivals.size();
	// Every section of Godot's own shortcuts and which context this treats it as, so a new section is seen.
	Dictionary sections;
	if (EditorSettings::get_singleton()) {
		List<String> paths;
		EditorSettings::get_singleton()->get_shortcut_list(&paths);
		for (const String &shortcut_id : paths) {
			sections[shortcut_id.get_slicec('/', 0)] = HtmlUI::HtmlUICommands::context_of_path(shortcut_id);
		}
	}
	report["godot_sections"] = sections;
	return report;
}

// ---- Menus and keys ----

void HtmlUIEditor::open_context_menu(int p_menu, const Point2 &p_screen_position) {
	if (!context_menu) {
		context_menu = memnew(PopupMenu);
		context_menu->set_name("CommandMenu");
		add_child(context_menu);
	}
	HtmlUI::HtmlUICommands::fill_menu(context_menu, this, p_menu, callable_mp(this, &HtmlUIEditor::_command_menu_pressed));
	if (!context_menu->is_connected(SceneStringName(id_pressed), callable_mp(this, &HtmlUIEditor::_command_menu_pressed))) {
		context_menu->connect(SceneStringName(id_pressed), callable_mp(this, &HtmlUIEditor::_command_menu_pressed));
	}
	context_menu->set_position(p_screen_position);
	context_menu->reset_size();
	context_menu->popup();
}

// "Add Element Inside Selection...": the elements of the Elements list as a menu, where the pointer is (the + button of the dock, or the key).
void HtmlUIEditor::_cmd_ask_element() {
	Point2 at;
	if (DisplayServer::get_singleton()) {
		at = DisplayServer::get_singleton()->mouse_get_position();
	}
	open_context_menu(EditorCommand::ADD_MENU, at);
}

void HtmlUIEditor::open_page_context_menu(const Point2 &p_point, Control *p_from) {
	HtmlView *hv = Object::cast_to<HtmlView>(view);
	if (!hv || !p_from || document.is_null() || pick_active) {
		return;
	}
	const Ref<HtmlElement> element = hv->get_element_at_point(p_point);
	const int node = element.is_valid() ? _node_for_element(Variant(element)) : -1;
	if (node >= 0 && !selection.has(node)) {
		_select_node(node);
	}
	open_context_menu(EditorCommand::PAGE_MENU, p_from->get_screen_transform().xform(p_point));
}

void HtmlUIEditor::_command_menu_pressed(int p_index) {
	HtmlUI::HtmlUICommands::run(this, p_index);
}

void HtmlUIEditor::_page_gui_input(const Ref<InputEvent> &p_event) {
	const Ref<InputEventMouseButton> mb = p_event;
	if (mb.is_valid() && mb->is_pressed() && mb->get_button_index() == MouseButton::RIGHT && view) {
		open_page_context_menu(mb->get_position(), view);
	}
}

void HtmlUIEditor::shortcut_input(const Ref<InputEvent> &p_key_event) {
	if (!is_visible_in_tree()) {
		return;
	}
	if (HtmlUI::HtmlUICommands::dispatch(this, p_key_event, EditorCommand::SCREEN)) {
		get_viewport()->set_input_as_handled();
	}
}

// The toolbar's tooltips say the key of their command, which may have been changed in Editor Settings since they were made.
void HtmlUIEditor::_update_command_tooltips() {
	const auto set = [&](Control *p_control, const char *p_id) {
		if (!p_control) {
			return;
		}
		const int index = HtmlUI::HtmlUICommands::find(p_id);
		if (index < 0) {
			return;
		}
		if (!p_control->has_meta("html_ui_base_tooltip")) {
			p_control->set_meta("html_ui_base_tooltip", p_control->get_tooltip_text());
		}
		String base = p_control->get_meta("html_ui_base_tooltip");
		if (base.is_empty()) {
			base = HtmlUI::HtmlUICommands::all()[index].name;
		}
		p_control->set_tooltip_text(HtmlUI::HtmlUICommands::with_key(base, index));
	};
	set(pick_button, "html_ui/pick_element");
	set(matrix_button, "html_ui/preview_matrix");
	set(designer->get_toggle(), "html_ui/design_mode");
	set(tools->get_edit_toggle(), "html_ui/move_and_resize");
	set(tools->get_snap_check(), "html_ui/snap");
}

// ---- The list ----

void HtmlUIEditor::build_commands(Vector<EditorCommand> &r_list) {
	using Run = EditorCommand::Run;
	using Unavailable = EditorCommand::Unavailable;
	const int PAGE = EditorCommand::PAGE_MENU;
	const int TREE_ = EditorCommand::TREE_MENU;
	// Ctrl (Command on a Mac) with Alt: the keys of the screen's own toggles. Godot's own shortcuts use Alt alone for the docks.
	const auto ctrl_alt = [](Key p_key) { return int(KeyModifierMask::CMD_OR_CTRL | KeyModifierMask::ALT | p_key); };
	const auto ctrl_alt_shift = [](Key p_key) { return int(KeyModifierMask::CMD_OR_CTRL | KeyModifierMask::ALT | KeyModifierMask::SHIFT | p_key); };

	const Unavailable page_needed = [](const HtmlUIEditor *e, int) { return _why_no_page(e); };
	const Unavailable element_needed = [](const HtmlUIEditor *e, int) { return _why_no_element(e); };
	const Unavailable source_needed = [](const HtmlUIEditor *e, int) { return _why_no_source(e); };

	const auto add = [&](const String &p_id, const String &p_name, const char *p_group, int p_key, int p_contexts, int p_menus, Run p_run, Unavailable p_unavailable, int p_arg = 0) -> EditorCommand {
		EditorCommand c;
		c.id = "html_ui/" + p_id;
		c.name = p_name;
		c.group = p_group;
		c.keys[0] = p_key;
		c.contexts = p_contexts;
		c.menus = p_menus;
		c.run = p_run;
		c.unavailable = p_unavailable;
		c.arg = p_arg;
		return c;
	};
	const int SCREEN = EditorCommand::SCREEN;
	const int CANVAS = EditorCommand::CANVAS;
	const int TREE_VIEW = EditorCommand::TREE;
	const int SOURCE = EditorCommand::SOURCE;
	const int GLOBAL = EditorCommand::GLOBAL;

	// ---- View: the toolbar ----
	r_list.push_back(add("toggle_source", TTR("Show or Hide Source"), "View", ctrl_alt(Key::S), SCREEN, 0, [](HtmlUIEditor *e, int) { e->show_source(!e->is_source_shown()); }, page_needed));
	r_list.push_back(add("source_beside_preview", TTR("Float Source Beside the Page, or Put It Back"), "View", ctrl_alt(Key::B), SCREEN, 0, [](HtmlUIEditor *e, int) { e->toggle_source_floating(); }, page_needed));
	r_list.push_back(add("next_file", TTR("Next File in Source"), "View", ctrl_alt(Key::PAGEDOWN), SCREEN, 0, [](HtmlUIEditor *e, int) { e->_cmd_step_file(1); }, [](const HtmlUIEditor *e, int) {
		const String page = _why_no_page(e);
		if (!page.is_empty()) {
			return page;
		}
		return e->file_option->is_visible() && e->file_option->get_item_count() > 1 ? String() : TTR("This page links no style sheet to switch to."); }));
	r_list.push_back(add("previous_file", TTR("Previous File in Source"), "View", ctrl_alt(Key::PAGEUP), SCREEN, 0, [](HtmlUIEditor *e, int) { e->_cmd_step_file(-1); }, [](const HtmlUIEditor *e, int) {
		const String page = _why_no_page(e);
		if (!page.is_empty()) {
			return page;
		}
		return e->file_option->is_visible() && e->file_option->get_item_count() > 1 ? String() : TTR("This page links no style sheet to switch to."); }));
	r_list.push_back(add("pick_element", TTR("Pick Element on the Page"), "View", ctrl_alt(Key::I), SCREEN, 0, [](HtmlUIEditor *e, int) { e->pick_button->set_pressed(!e->pick_button->is_pressed()); }, page_needed));
	r_list.push_back(add("preview_matrix", TTR("Preview Matrix: Several Sizes, Themes and Languages at Once"), "View", ctrl_alt(Key::X), SCREEN, 0, [](HtmlUIEditor *e, int) { e->set_matrix_active(!e->is_matrix_active()); }, page_needed));
	r_list.push_back(add("design_mode", TTR("Design on the Canvas"), "View", ctrl_alt(Key::D), SCREEN, 0, [](HtmlUIEditor *e, int) { e->designer->set_active(!e->designer->is_active()); }, page_needed));
	r_list.push_back(add("move_and_resize", TTR("Move and Resize on the Page"), "View", ctrl_alt(Key::M), SCREEN, 0, [](HtmlUIEditor *e, int) { e->tools->set_visual_editing(!e->tools->is_visual_editing()); }, page_needed));
	r_list.push_back(add("snap", TTR("Snap While Moving"), "View", ctrl_alt(Key::N), SCREEN, 0, [](HtmlUIEditor *e, int) { e->tools->set_snap(!e->tools->is_snap()); }, page_needed));
	r_list.push_back(add("write_to_style_attribute", TTR("Write Moves to the Style Attribute"), "View", 0, SCREEN, 0, [](HtmlUIEditor *e, int) { e->tools->set_write_to_rule(false); }, page_needed));
	r_list.push_back(add("write_to_matched_rule", TTR("Write Moves to the Matched Rule"), "View", 0, SCREEN, 0, [](HtmlUIEditor *e, int) { e->tools->set_write_to_rule(true); }, page_needed));
	const Unavailable size_free = [](const HtmlUIEditor *e, int) {
		const String page = _why_no_page(e);
		if (!page.is_empty()) {
			return page;
		}
		return e->size_emulated ? TTR("Chrome DevTools' device toolbar holds the size. Let it go first.") : String();
	};
	r_list.push_back(add("preview_1920", TTR("Preview at 1920 x 1080"), "View", ctrl_alt_shift(Key::KEY_1), SCREEN, 0, [](HtmlUIEditor *e, int p_arg) { e->_cmd_choose_device(p_arg); }, size_free, 0));
	r_list.push_back(add("preview_1280", TTR("Preview at 1280 x 720"), "View", ctrl_alt_shift(Key::KEY_2), SCREEN, 0, [](HtmlUIEditor *e, int p_arg) { e->_cmd_choose_device(p_arg); }, size_free, 1));
	r_list.push_back(add("preview_phone", TTR("Preview at Phone Size (390 x 844)"), "View", ctrl_alt_shift(Key::KEY_3), SCREEN, 0, [](HtmlUIEditor *e, int p_arg) { e->_cmd_choose_device(p_arg); }, size_free, 2));
	r_list.push_back(add("zoom_fit", TTR("Zoom Preview to Fit"), "View", ctrl_alt(Key::KEY_0), SCREEN, 0, [](HtmlUIEditor *e, int p_arg) { e->_cmd_choose_zoom(p_arg); }, page_needed, 0));
	r_list.push_back(add("zoom_100", TTR("Zoom Preview to 100%"), "View", ctrl_alt_shift(Key::KEY_0), SCREEN, 0, [](HtmlUIEditor *e, int p_arg) { e->_cmd_choose_zoom(p_arg); }, page_needed, 4));
	r_list.push_back(add("zoom_in", TTR("Zoom Preview In"), "View", ctrl_alt(Key::EQUAL), SCREEN, 0, [](HtmlUIEditor *e, int) { e->_cmd_step_zoom(1); }, page_needed));
	r_list.push_back(add("zoom_out", TTR("Zoom Preview Out"), "View", ctrl_alt(Key::MINUS), SCREEN, 0, [](HtmlUIEditor *e, int) { e->_cmd_step_zoom(-1); }, page_needed));

	// ---- Panels: the tabs on the right ----
	const char *const PANELS[11][2] = {
		{ "show_styles", "Show Styles Panel" },
		{ "show_computed", "Show Computed Panel" },
		{ "show_layout", "Show Layout Panel" },
		{ "show_changes", "Show Changes Panel" },
		{ "show_attributes", "Show Attributes in the Inspector" },
		{ "show_events", "Show Events Panel" },
		{ "show_warnings", "Show Warnings Panel" },
		{ "show_animations", "Show Animations Panel" },
		{ "show_design", "Show Design Panel" },
		{ "show_accessibility", "Show Accessibility Panel" },
		{ "show_tokens", "Show Tokens Panel" },
	};
	const Key PANEL_KEYS[11] = { Key::KEY_1, Key::KEY_2, Key::KEY_3, Key::KEY_4, Key::KEY_5, Key::KEY_6, Key::KEY_7, Key::KEY_8, Key::KEY_9, Key::NONE, Key::NONE };
	for (int i = 0; i < 11; i++) {
		r_list.push_back(add(PANELS[i][0], TTR(PANELS[i][1]), "Panels", PANEL_KEYS[i] == Key::NONE ? 0 : ctrl_alt(PANEL_KEYS[i]), SCREEN, 0, [](HtmlUIEditor *e, int p_arg) { e->_cmd_show_tab(p_arg); }, page_needed, i));
	}
	r_list.push_back(add("import_design_tokens", TTR("Import Design Tokens (Figma, .tokens.json)..."), "Panels", 0, SCREEN, 0, [](HtmlUIEditor *, int) { HtmlUITokensImportDialog::show_dialog(); }, nullptr));
	r_list.push_back(add("check_accessibility", TTR("Check Accessibility"), "Panels", 0, SCREEN, 0, [](HtmlUIEditor *e, int) { e->_cmd_audit(); }, page_needed));

	// ---- Elements: the element tree (the HTML dock), the page and their right-click menus ----
	r_list.push_back(add("duplicate_element", TTR("Duplicate Element"), "Element", int(KeyModifierMask::CMD_OR_CTRL | Key::D), CANVAS | TREE_VIEW, PAGE | TREE_, [](HtmlUIEditor *e, int) { e->_duplicate_selected(); }, element_needed));
	// Copy, Cut and Paste keep the markup as written and paste it near the selection, as the palette adds an element (task 648).
	r_list.push_back(add("copy_element", TTR("Copy Element"), "Element", int(KeyModifierMask::CMD_OR_CTRL | Key::C), CANVAS | TREE_VIEW, PAGE | TREE_, [](HtmlUIEditor *e, int) { e->_copy_selected(false); }, element_needed));
	r_list.push_back(add("cut_element", TTR("Cut Element"), "Element", int(KeyModifierMask::CMD_OR_CTRL | Key::X), CANVAS | TREE_VIEW, PAGE | TREE_, [](HtmlUIEditor *e, int) { e->_copy_selected(true); }, element_needed));
	r_list.push_back(add("paste_element", TTR("Paste Element"), "Element", int(KeyModifierMask::CMD_OR_CTRL | Key::V), CANVAS | TREE_VIEW, PAGE | TREE_, [](HtmlUIEditor *e, int) { e->_paste_elements(); }, [](const HtmlUIEditor *e, int) { return HtmlUIEditor::_why_nothing_to_paste(e); }));
	{
		EditorCommand c = add("delete_element", TTR("Delete Element"), "Element", int(Key::KEY_DELETE), CANVAS | TREE_VIEW, PAGE | TREE_, [](HtmlUIEditor *e, int) { e->_delete_selected(); }, element_needed);
		c.keys[1] = int(Key::BACKSPACE);
		r_list.push_back(c);
	}
	r_list.push_back(add("move_element_up", TTR("Move Element Up"), "Element", int(KeyModifierMask::ALT | Key::UP), CANVAS | TREE_VIEW, PAGE | TREE_, [](HtmlUIEditor *e, int) { e->_move_selected(-1); }, element_needed));
	r_list.push_back(add("move_element_down", TTR("Move Element Down"), "Element", int(KeyModifierMask::ALT | Key::DOWN), CANVAS | TREE_VIEW, PAGE | TREE_, [](HtmlUIEditor *e, int) { e->_move_selected(1); }, element_needed));
	r_list.push_back(add("wrap_in_box", TTR("Wrap in a Box"), "Element", ctrl_alt(Key::G), SCREEN, PAGE | TREE_, [](HtmlUIEditor *e, int) { e->_cmd_wrap_in_box(); }, [](const HtmlUIEditor *e, int) {
		const String why = _why_no_element(e);
		if (!why.is_empty()) {
			return why;
		}
		return e->selection.size() > 1 ? TTR("Select one element to wrap.") : String(); }));
	r_list.push_back(add("extract_component", TTR("Extract Component..."), "Element", 0, SCREEN, PAGE | TREE_, [](HtmlUIEditor *e, int) { e->_cmd_extract_component(); }, [](const HtmlUIEditor *e, int) {
		const String why = _why_no_element(e);
		if (!why.is_empty()) {
			return why;
		}
		return e->selection.size() > 1 ? TTR("Select one element to make a component of. To take several, wrap them in a box first.") : String(); }));
	r_list.push_back(add("select_parent", TTR("Select Parent Element"), "Element", int(KeyModifierMask::CMD_OR_CTRL | KeyModifierMask::SHIFT | Key::UP), SCREEN, PAGE | TREE_, [](HtmlUIEditor *e, int) { e->_cmd_select_parent(); }, element_needed));
	r_list.push_back(add("add_class", TTR("Add Class..."), "Edit", ctrl_alt(Key::C), SCREEN, PAGE | TREE_, [](HtmlUIEditor *e, int) { e->_cmd_add_class(); }, element_needed));
	r_list.push_back(add("connect_click", TTR("Connect a Click Event"), "Edit", 0, SCREEN, PAGE | TREE_, [](HtmlUIEditor *e, int) { e->_connect_event("click"); }, element_needed));
	r_list.push_back(add("show_in_source", TTR("Show in Source"), "Edit", ctrl_alt(Key::E), SCREEN, PAGE | TREE_, [](HtmlUIEditor *e, int) { e->_cmd_show_in_source(); }, [](const HtmlUIEditor *e, int) {
		const String why = _why_no_element(e);
		if (!why.is_empty()) {
			return why;
		}
		return e->code_role == CODE_PAGE ? String() : TTR("The Source shows a style sheet. Choose the page in the file menu first."); }));
	// Add an element inside the selected one (or into the body when nothing is selected). One command asks which, in a menu at the pointer;
	// the palette entries it offers are menu-only, in the right-click menus' "Add Element Inside" and in that one, so the shortcuts and the command
	// palette have one entry for them and not one per element.
	r_list.push_back(add("add_element", TTR("Add Element Inside Selection..."), "Add", int(KeyModifierMask::CMD_OR_CTRL | KeyModifierMask::SHIFT | Key::A), SCREEN, 0, [](HtmlUIEditor *e, int) { e->_cmd_ask_element(); }, page_needed));
	for (int i = 0; i < get_palette_size(); i++) {
		EditorCommand c = add(vformat("add_element_%d", i), vformat(TTR("Add %s Inside Selection"), get_palette_label(i)), "Add", 0, SCREEN, PAGE | TREE_ | EditorCommand::ADD_MENU, [](HtmlUIEditor *e, int p_arg) { e->_cmd_insert_element(p_arg, true); }, page_needed, i);
		c.submenu = TTR("Add Element Inside");
		c.menu_label = get_palette_label(i);
		c.menu_only = true;
		r_list.push_back(c);
	}
	r_list.push_back(add("insert_chosen_inside", TTR("Insert Chosen Element Inside"), "Add", 0, SCREEN, 0, [](HtmlUIEditor *e, int) { e->_cmd_insert_element(-1, true); }, [](const HtmlUIEditor *e, int) {
		const String page = _why_no_page(e);
		if (!page.is_empty()) {
			return page;
		}
		return e->palette->get_selected_items().is_empty() ? TTR("Choose an element in the Elements list first.") : String(); }));
	r_list.push_back(add("insert_chosen_after", TTR("Insert Chosen Element After"), "Add", 0, SCREEN, 0, [](HtmlUIEditor *e, int) { e->_cmd_insert_element(-1, false); }, [](const HtmlUIEditor *e, int) {
		const String page = _why_no_page(e);
		if (!page.is_empty()) {
			return page;
		}
		return e->palette->get_selected_items().is_empty() ? TTR("Choose an element in the Elements list first.") : String(); }));

	// ---- The designer: the keys of the canvas ----
	{
		const Key ARROWS[4] = { Key::LEFT, Key::RIGHT, Key::UP, Key::DOWN };
		const char *const ARROW_IDS[4] = { "left", "right", "up", "down" };
		const char *const ARROW_NAMES[4] = { "Left", "Right", "Up", "Down" };
		const Unavailable nudgeable = [](const HtmlUIEditor *e, int) {
			const String why = _why_no_design(e);
			if (!why.is_empty()) {
				return why;
			}
			return e->designer->is_gesture_running() ? TTR("Finish the drag first.") : String();
		};
		for (int by_ten = 0; by_ten < 2; by_ten++) {
			for (int i = 0; i < 4; i++) {
				r_list.push_back(add(vformat("nudge_%s%s", ARROW_IDS[i], by_ten ? "_far" : ""), by_ten ? vformat(TTR("Nudge Selection %s by 10"), TTR(ARROW_NAMES[i])) : vformat(TTR("Nudge Selection %s"), TTR(ARROW_NAMES[i])), "Design", by_ten ? int(KeyModifierMask::SHIFT | ARROWS[i]) : int(ARROWS[i]), CANVAS, 0, [](HtmlUIEditor *e, int p_arg) {
							const Vector2 directions[4] = { Vector2(-1, 0), Vector2(1, 0), Vector2(0, -1), Vector2(0, 1) };
							e->designer->nudge_selection(directions[p_arg & 3], (p_arg & 4) != 0); }, nudgeable, i | (by_ten ? 4 : 0)));
			}
		}
		r_list.push_back(add("deselect", TTR("Cancel Drag or Deselect"), "Design", int(Key::ESCAPE), CANVAS, 0, [](HtmlUIEditor *e, int) { e->_cmd_escape(); }, [](const HtmlUIEditor *e, int) {
			const String page = _why_no_page(e);
			if (!page.is_empty()) {
				return page;
			}
			return e->selection.is_empty() && !e->designer->is_gesture_running() ? TTR("Nothing is selected.") : String(); }));
		const char *const ALIGNS[8][2] = {
			{ "align_left", "Align Left Edges" },
			{ "align_centre", "Align Horizontal Centres" },
			{ "align_right", "Align Right Edges" },
			{ "align_top", "Align Top Edges" },
			{ "align_middle", "Align Vertical Middles" },
			{ "align_bottom", "Align Bottom Edges" },
			{ "spread_across", "Spread Evenly Across" },
			{ "spread_down", "Spread Evenly Down" },
		};
		for (int i = 0; i < 8; i++) {
			r_list.push_back(add(ALIGNS[i][0], TTR(ALIGNS[i][1]), "Design", 0, SCREEN, 0, [](HtmlUIEditor *e, int p_arg) {
						if (p_arg < 6) {
							e->designer->align_selection(p_arg);
						} else {
							e->designer->distribute_selection(p_arg - 6);
						} }, [](const HtmlUIEditor *e, int p_arg) {
						const String why = _why_no_element(e);
						if (!why.is_empty()) {
							return why;
						}
						return p_arg >= 6 && e->selection.size() < 3 ? TTR("Select three or more elements to spread them.") : String(); }, i));
		}
		{
			// Layout presets (task 649): like Control's anchor presets, one per place, and the containers. Palette and menu entries; no keys.
			for (int i = 0; i < HtmlUI::LP_COUNT; i++) {
				const String name = HtmlUI::DesignerGeometry::layout_preset_name(i);
				r_list.push_back(add(vformat("layout_preset_%d", i), vformat(TTR("Pin to %s"), TTR(name)), "Design", 0, SCREEN, 0, [](HtmlUIEditor *e, int p_arg) { e->designer->layout_preset(p_arg); }, [](const HtmlUIEditor *e, int) { return _why_no_element(e); }, i));
			}
			const char *const CONTAINERS[6] = { "Make It a Row", "Make It a Column", "Make It a Centred Box", "Make It a Grid of 2 Columns", "Make It a Grid of 3 Columns", "Make It a Grid of 4 Columns" };
			for (int i = 0; i < 6; i++) {
				r_list.push_back(add(vformat("container_preset_%d", i), TTR(CONTAINERS[i]), "Design", 0, SCREEN, 0, [](HtmlUIEditor *e, int p_arg) { e->designer->container_preset(p_arg < 3 ? p_arg : 3, p_arg < 3 ? 0 : p_arg - 1); }, [](const HtmlUIEditor *e, int) { return _why_no_element(e); }, i));
			}
		}
	}

	// ---- Source: the keys of the code editor (it handles them; here for the list and the palette) ----
	struct SourceCommand {
		const char *id;
		const char *name;
		const char *shortcut_path; // Another editor's shortcut, when the command reuses it.
		int key;
		int key2;
		const char *shadows;
	};
	const SourceCommand SOURCE_COMMANDS[] = {
		{ "toggle_comment", "Toggle Comment in Source", "script_text_editor/toggle_comment", 0, 0, "" },
		{ "jump_to_matching", "Jump to Matching Bracket or Tag", nullptr, int(KeyModifierMask::CMD_OR_CTRL | KeyModifierMask::SHIFT | Key::M), int(KeyModifierMask::CMD_OR_CTRL | Key::BRACKETRIGHT), "" },
		{ "fold_line", "Fold or Unfold Line in Source", "script_text_editor/toggle_fold_line", 0, 0, "" },
		{ "fold_all_lines", "Fold All Lines in Source", "script_text_editor/fold_all_lines", 0, 0, "" },
		{ "unfold_all_lines", "Unfold All Lines in Source", "script_text_editor/unfold_all_lines", 0, 0, "" },
		{ "reformat_code", "Reformat Code in Source", "script_text_editor/reformat_code", 0, 0, "" },
		{ "wrap_with_abbreviation", "Wrap with Abbreviation", nullptr, int(KeyModifierMask::CMD_OR_CTRL | KeyModifierMask::ALT | Key::J), 0, "" },
		{ "insert_live_template", "Insert Live Template", nullptr, int(KeyModifierMask::CMD_OR_CTRL | Key::J), 0, "editor/toggle_last_opened_bottom_panel" },
		{ "surround_with_live_template", "Surround with Live Template", nullptr, int(KeyModifierMask::CMD_OR_CTRL | KeyModifierMask::ALT | Key::T), 0, "script_text_editor/trim_trailing_whitespace" },
		{ "go_to_declaration", "Go to Declaration (HTML and CSS)", nullptr, int(KeyModifierMask::CMD_OR_CTRL | Key::B), 0, "script_text_editor/goto_next_bookmark" },
		{ "find_usages", "Find Usages (HTML and CSS)", nullptr, int(KeyModifierMask::ALT | Key::F7), 0, "" },
		{ "rename", "Rename (HTML and CSS)", nullptr, int(KeyModifierMask::SHIFT | Key::F6), 0, "script_text_editor/capitalize" },
		// Ctrl+F1 and not Ctrl+Q (IntelliJ's own key): Ctrl+Q is Quit on Windows and Linux, and a code editor that took it first made Quit stop
		// working while the caret was in an .html or .css file. Ctrl+Q can still be bound in the Editor Settings' shortcuts.
		{ "quick_documentation", "Quick Documentation", nullptr, int(KeyModifierMask::CTRL | Key::F1), 0, "editor/editor_2d" },
		{ "quick_fix", "Quick Fix", nullptr, int(KeyModifierMask::ALT | Key::ENTER), 0, "" },
	};
	for (int i = 0; i < int(sizeof(SOURCE_COMMANDS) / sizeof(SOURCE_COMMANDS[0])); i++) {
		const SourceCommand &s = SOURCE_COMMANDS[i];
		EditorCommand c = add(s.id, TTR(s.name), "Source", s.key, SOURCE, 0, nullptr, source_needed);
		c.keys[1] = s.key2;
		c.shadows = s.shadows;
		if (s.shortcut_path) {
			c.shortcut_path = s.shortcut_path;
		}
		// What each does: the code editor's own methods where it has them, else its key pressed in the code editor.
		const String id = c.id;
		if (id == "html_ui/toggle_comment") {
			c.run = [](HtmlUIEditor *e, int) { e->html_code_editor->toggle_comment(); };
		} else if (id == "html_ui/jump_to_matching") {
			c.run = [](HtmlUIEditor *e, int) { e->html_code_editor->jump_to_match(); };
		} else if (id == "html_ui/fold_line") {
			c.run = [](HtmlUIEditor *e, int) { e->html_code_editor->toggle_fold_line(); };
		} else if (id == "html_ui/fold_all_lines") {
			c.run = [](HtmlUIEditor *e, int) { e->html_code_editor->fold_all_lines(); };
		} else if (id == "html_ui/unfold_all_lines") {
			c.run = [](HtmlUIEditor *e, int) { e->html_code_editor->unfold_all_lines(); };
		} else if (id == "html_ui/reformat_code") {
			c.run = [](HtmlUIEditor *e, int) { e->html_code_editor->reformat_code(true); };
		} else {
			c.run = [](HtmlUIEditor *e, int p_arg) {
				const Vector<EditorCommand> &list = HtmlUI::HtmlUICommands::all();
				e->_cmd_press_source_shortcut(list[p_arg].id);
			};
			c.arg = r_list.size(); // Its own place in the list: the id of the shortcut to press.
		}
		r_list.push_back(c);
	}
	// Go to symbol and file work from anywhere in the editor (HtmlGoTo listens for their keys).
	{
		EditorCommand c = add("go_to_symbol", TTR("Go to HTML/CSS Symbol..."), "Source", int(KeyModifierMask::CMD_OR_CTRL | KeyModifierMask::ALT | KeyModifierMask::SHIFT | Key::N), GLOBAL, 0, [](HtmlUIEditor *, int) { HtmlGoTo::show_symbols(); }, nullptr);
		r_list.push_back(c);
		c = add("go_to_file", TTR("Go to HTML/CSS File..."), "Source", int(KeyModifierMask::CMD_OR_CTRL | KeyModifierMask::ALT | KeyModifierMask::SHIFT | Key::O), GLOBAL, 0, [](HtmlUIEditor *, int) { HtmlGoTo::show_files(); }, nullptr);
		r_list.push_back(c);
	}
}
