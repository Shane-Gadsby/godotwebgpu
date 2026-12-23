/**************************************************************************/
/*  html_ui_commands.cpp                                                  */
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

#include "html_ui_commands.h"

#include "html_ui_editor_plugin.h"

#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "editor/editor_interface.h"
#include "editor/settings/editor_command_palette.h"
#include "editor/settings/editor_settings.h"
#include "scene/gui/popup_menu.h"
#include "scene/scene_string_names.h"

namespace HtmlUI {

namespace {

Vector<EditorCommand> *command_list = nullptr;
// The shortcuts made from the defaults when there is no editor settings (the doctests): one per command, kept so they are the same
// object every time.
Vector<Ref<Shortcut>> *detached_shortcuts = nullptr;

Vector<int> keys_of(const EditorCommand &p_command) {
	Vector<int> out;
	for (int i = 0; i < 2; i++) {
		if (p_command.keys[i] != 0) {
			Ref<InputEventKey> key = InputEventKey::create_reference((Key)p_command.keys[i]);
			out.push_back((int)key->get_keycode_with_modifiers());
		}
	}
	return out;
}

bool contexts_overlap(int p_a, int p_b) {
	if (p_a == 0 || p_b == 0) {
		return false;
	}
	return (p_a & p_b) != 0 || ((p_a | p_b) & EditorCommand::GLOBAL) != 0;
}

void palette_run(int p_index) {
	HtmlUIEditor *editor = HtmlUIEditor::get_active();
	if (!editor) {
		return;
	}
	// The command is about the UI screen: show it, so the effect (or the reason it did nothing) is seen.
	if (EditorInterface::get_singleton() && !editor->is_visible_in_tree()) {
		EditorInterface::get_singleton()->set_main_screen_editor("UI");
	}
	HtmlUICommands::run(editor, p_index);
}

} // namespace

const Vector<EditorCommand> &HtmlUICommands::all() {
	if (!command_list) {
		command_list = memnew(Vector<EditorCommand>);
		HtmlUIEditor::build_commands(*command_list);
	}
	return *command_list;
}

void HtmlUICommands::free_list() {
	if (command_list) {
		memdelete(command_list);
		command_list = nullptr;
	}
	if (detached_shortcuts) {
		memdelete(detached_shortcuts);
		detached_shortcuts = nullptr;
	}
}

int HtmlUICommands::find(const String &p_id) {
	const Vector<EditorCommand> &list = all();
	for (int i = 0; i < list.size(); i++) {
		if (list[i].id == p_id) {
			return i;
		}
	}
	return -1;
}

void HtmlUICommands::register_with_editor() {
	const Vector<EditorCommand> &list = all();
	for (int i = 0; i < list.size(); i++) {
		const EditorCommand &command = list[i];
		if (!command.shortcut_path.is_empty() || command.menu_only) {
			continue; // The script editor's own shortcut, or a command only a menu has.
		}
		PackedInt32Array keys;
		for (int k = 0; k < 2; k++) {
			if (command.keys[k] != 0) {
				keys.push_back(command.keys[k]);
			}
		}
		ED_SHORTCUT_ARRAY(command.id, command.name, keys);
	}
	if (EditorCommandPalette::get_singleton()) {
		add_to_palette(EditorCommandPalette::get_singleton());
	}
}

void HtmlUICommands::add_to_palette(EditorCommandPalette *p_palette) {
	ERR_FAIL_NULL(p_palette);
	const Vector<PaletteEntry> entries = palette_entries();
	for (const PaletteEntry &entry : entries) {
		p_palette->add_command(entry.name, entry.key, entry.run, entry.shortcut);
	}
}

Vector<HtmlUICommands::PaletteEntry> HtmlUICommands::palette_entries() {
	Vector<PaletteEntry> entries;
	const Vector<EditorCommand> &list = all();
	for (int i = 0; i < list.size(); i++) {
		if (list[i].menu_only) {
			continue;
		}
		PaletteEntry entry;
		entry.name = list[i].name;
		entry.key = list[i].id;
		entry.run = callable_mp_static(&palette_run).bind(i);
		entry.shortcut = get_shortcut(i);
		entries.push_back(entry);
	}
	return entries;
}

Ref<Shortcut> HtmlUICommands::get_shortcut(int p_index) {
	const Vector<EditorCommand> &list = all();
	ERR_FAIL_INDEX_V(p_index, list.size(), Ref<Shortcut>());
	const EditorCommand &command = list[p_index];
	if (command.menu_only) {
		return Ref<Shortcut>();
	}
	if (EditorSettings::get_singleton()) {
		const String path = command.shortcut_path.is_empty() ? command.id : command.shortcut_path;
		return EditorSettings::get_singleton()->get_shortcut(path);
	}
	if (!detached_shortcuts) {
		detached_shortcuts = memnew(Vector<Ref<Shortcut>>);
	}
	while (detached_shortcuts->size() < list.size()) {
		const EditorCommand &next = list[detached_shortcuts->size()];
		Ref<Shortcut> shortcut;
		shortcut.instantiate();
		shortcut->set_name(next.name);
		Array events;
		for (int k = 0; k < 2; k++) {
			if (next.keys[k] != 0) {
				events.push_back(InputEventKey::create_reference((Key)next.keys[k]));
			}
		}
		shortcut->set_events(events);
		detached_shortcuts->push_back(shortcut);
	}
	return (*detached_shortcuts)[p_index];
}

Vector<int> HtmlUICommands::get_default_keys(int p_index) {
	const Vector<EditorCommand> &list = all();
	ERR_FAIL_INDEX_V(p_index, list.size(), Vector<int>());
	return keys_of(list[p_index]);
}

String HtmlUICommands::with_key(const String &p_text, int p_index) {
	const Ref<Shortcut> shortcut = get_shortcut(p_index);
	if (shortcut.is_null() || !shortcut->has_valid_event()) {
		return p_text;
	}
	return vformat("%s (%s)", p_text, shortcut->get_as_text());
}

String HtmlUICommands::unavailable(const HtmlUIEditor *p_editor, int p_index) {
	const Vector<EditorCommand> &list = all();
	ERR_FAIL_INDEX_V(p_index, list.size(), String());
	const EditorCommand &command = list[p_index];
	return command.unavailable ? command.unavailable(p_editor, command.arg) : String();
}

bool HtmlUICommands::run(HtmlUIEditor *p_editor, int p_index) {
	const Vector<EditorCommand> &list = all();
	ERR_FAIL_INDEX_V(p_index, list.size(), false);
	ERR_FAIL_NULL_V(p_editor, false);
	const String why = unavailable(p_editor, p_index);
	if (!why.is_empty()) {
		p_editor->show_message(why, true);
		return false;
	}
	list[p_index].run(p_editor, list[p_index].arg);
	return true;
}

bool HtmlUICommands::dispatch(HtmlUIEditor *p_editor, const Ref<InputEvent> &p_event, int p_context) {
	const Ref<InputEventKey> key = p_event;
	if (key.is_null() || !key->is_pressed() || key->is_echo()) {
		return false;
	}
	const Vector<EditorCommand> &list = all();
	for (int i = 0; i < list.size(); i++) {
		if ((list[i].contexts & p_context) == 0 || !list[i].run) {
			continue;
		}
		const Ref<Shortcut> shortcut = get_shortcut(i);
		if (shortcut.is_null() || !shortcut->matches_event(p_event)) {
			continue;
		}
		// A key with nothing to do passes on (Escape with nothing selected, an arrow with nothing to move).
		if (!unavailable(p_editor, i).is_empty()) {
			continue;
		}
		list[i].run(p_editor, list[i].arg);
		return true;
	}
	return false;
}

void HtmlUICommands::fill_menu(PopupMenu *p_menu, const HtmlUIEditor *p_editor, int p_menu_flag, const Callable &p_pressed) {
	ERR_FAIL_NULL(p_menu);
	p_menu->clear();
	for (int i = p_menu->get_child_count() - 1; i >= 0; i--) {
		PopupMenu *old = Object::cast_to<PopupMenu>(p_menu->get_child(i));
		if (old) {
			p_menu->remove_child(old);
			old->queue_free();
		}
	}
	const Vector<EditorCommand> &list = all();
	HashMap<String, PopupMenu *> submenus;
	String last_group;
	for (int i = 0; i < list.size(); i++) {
		const EditorCommand &command = list[i];
		if ((command.menus & p_menu_flag) == 0) {
			continue;
		}
		PopupMenu *target = p_menu;
		if (!command.submenu.is_empty() && p_menu_flag != EditorCommand::ADD_MENU) {
			HashMap<String, PopupMenu *>::Iterator found = submenus.find(command.submenu);
			if (!found) {
				if (!last_group.is_empty() && last_group != command.group) {
					p_menu->add_separator();
				}
				last_group = command.group;
				PopupMenu *sub = memnew(PopupMenu);
				sub->set_name(vformat("Submenu%d", submenus.size()));
				if (p_pressed.is_valid()) {
					sub->connect(SceneStringName(id_pressed), p_pressed);
				}
				p_menu->add_child(sub);
				p_menu->add_submenu_node_item(command.submenu, sub);
				found = submenus.insert(command.submenu, sub);
			}
			target = found->value;
		} else {
			if (!last_group.is_empty() && last_group != command.group) {
				p_menu->add_separator();
			}
			last_group = command.group;
		}
		target->add_item(command.menu_label.is_empty() ? command.name : command.menu_label, i);
		const int item = target->get_item_count() - 1;
		const Ref<Shortcut> shortcut = get_shortcut(i);
		if (shortcut.is_valid() && shortcut->has_valid_event()) {
			target->set_item_shortcut(item, shortcut);
		}
		const String why = p_editor ? unavailable(p_editor, i) : String();
		if (!why.is_empty()) {
			target->set_item_disabled(item, true);
			target->set_item_tooltip(item, why);
		}
	}
	p_menu->reset_size();
}

int HtmlUICommands::context_of_path(const String &p_path) {
	const String section = p_path.get_slicec('/', 0);
	if (section == "html_ui") {
		return 0;
	}
	if (section == "editor" || section == "bottom_panels" || section == "docks" || section == "editor_main_screen") {
		return EditorCommand::GLOBAL;
	}
	if (section == "script_text_editor" || section == "script_editor") {
		return EditorCommand::SOURCE;
	}
	return 0;
}

Vector<String> HtmlUICommands::find_conflicts(const Vector<CommandRival> &p_rivals) {
	return find_conflicts(all(), p_rivals);
}

Vector<CommandRival> HtmlUICommands::collect_rivals() {
	Vector<CommandRival> out;
	EditorSettings *settings = EditorSettings::get_singleton();
	if (!settings) {
		return out;
	}
	List<String> paths;
	settings->get_shortcut_list(&paths);
	for (const String &path : paths) {
		const int contexts = context_of_path(path);
		if (contexts == 0) {
			continue;
		}
		CommandRival rival;
		rival.path = path;
		rival.contexts = contexts;
		const Array events = settings->get_shortcut(path)->get_events();
		for (int i = 0; i < events.size(); i++) {
			const Ref<InputEventKey> key = events[i];
			if (key.is_valid()) {
				rival.keys.push_back(int(key->get_keycode() != Key::NONE ? key->get_keycode_with_modifiers() : key->get_physical_keycode_with_modifiers()));
			}
		}
		out.push_back(rival);
	}
	return out;
}

Vector<String> HtmlUICommands::find_conflicts(const Vector<EditorCommand> &list, const Vector<CommandRival> &p_rivals) {
	Vector<String> out;
	for (int a = 0; a < list.size(); a++) {
		if (!list[a].shortcut_path.is_empty()) {
			continue; // Another editor's shortcut, with its own default.
		}
		const Vector<int> keys_a = keys_of(list[a]);
		for (int b = a + 1; b < list.size(); b++) {
			if (!list[b].shortcut_path.is_empty() || !contexts_overlap(list[a].contexts, list[b].contexts)) {
				continue;
			}
			const Vector<int> keys_b = keys_of(list[b]);
			for (int k : keys_a) {
				if (keys_b.has(k)) {
					out.push_back(vformat("%s and %s both default to the same key (%d)", list[a].id, list[b].id, k));
				}
			}
		}
		const Vector<String> shadows = list[a].shadows.split(",", false);
		Vector<String> shadow_used;
		for (const CommandRival &rival : p_rivals) {
			if (!contexts_overlap(list[a].contexts, rival.contexts)) {
				continue;
			}
			for (int k : keys_a) {
				if (rival.keys.has(k)) {
					if (shadows.has(rival.path)) {
						shadow_used.push_back(rival.path);
					} else {
						out.push_back(vformat("%s defaults to a key %s already has (%d)", list[a].id, rival.path, k));
					}
				}
			}
		}
		// A shadow that is not one any more says so, so the list cannot hold a reason that stopped being true.
		// (Only for a shortcut the rivals list holds: a list that does not know it cannot say it changed.)
		for (const String &shadow : shadows) {
			bool known = false;
			for (const CommandRival &rival : p_rivals) {
				known = known || rival.path == shadow;
			}
			if (known) {
				if (!shadow_used.has(shadow)) {
					out.push_back(vformat("%s says it shadows %s, which does not share its key", list[a].id, shadow));
				}
			}
		}
	}
	return out;
}

} // namespace HtmlUI
