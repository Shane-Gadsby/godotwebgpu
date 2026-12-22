/**************************************************************************/
/*  uid_change_dialog.cpp                                                 */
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

#include "uid_change_dialog.h"

#include "core/config/project_settings.h"
#include "core/io/file_access.h"
#include "core/string/char_utils.h"
#include "editor/file_system/editor_file_system.h"
#include "editor/script/script_editor_plugin.h"
#include "editor/themes/editor_scale.h"
#include "scene/gui/box_container.h"
#include "scene/gui/item_list.h"
#include "scene/gui/label.h"

static const char *PROJECT_FILE = "res://project.godot";

static bool _is_text_file(const String &p_path) {
	static const char *extensions[] = { "gd", "gdb", "cs", "tscn", "tres", "gdshader", "gdshaderinc", "html", "htm", "css", "json", "cfg", "ini", "xml", "txt", nullptr };
	const String extension = p_path.get_extension().to_lower();
	for (int i = 0; extensions[i]; i++) {
		if (extension == extensions[i]) {
			return true;
		}
	}
	return false;
}

String UIDChangeDialog::replace_uids(const String &p_text, const HashMap<String, String> &p_changes) {
	String result;
	int from = 0;
	while (true) {
		const int at = p_text.find("uid://", from);
		if (at < 0) {
			return from == 0 ? p_text : result + p_text.substr(from);
		}
		int end = at + 6;
		while (end < p_text.length() && (is_ascii_lower_case(p_text[end]) || is_digit(p_text[end]))) {
			end++;
		}
		const String uid = p_text.substr(at, end - at);
		const String *changed = p_changes.getptr(uid);
		result += p_text.substr(from, at - from) + (changed ? *changed : uid);
		from = end;
	}
}

static void _find_users(EditorFileSystemDirectory *p_dir, const HashMap<String, String> &p_changes, Vector<String> &r_users) {
	for (int i = 0; i < p_dir->get_subdir_count(); i++) {
		_find_users(p_dir->get_subdir(i), p_changes, r_users);
	}
	for (int i = 0; i < p_dir->get_file_count(); i++) {
		const String path = p_dir->get_file_path(i);
		if (!_is_text_file(path)) {
			continue;
		}
		const String text = FileAccess::get_file_as_string(path);
		if (UIDChangeDialog::replace_uids(text, p_changes) != text) {
			r_users.push_back(path);
		}
	}
}

// The settings that hold one of the old UIDs (an autoload, the main scene, the icon), with their new values.
static HashMap<String, Variant> _find_settings(const HashMap<String, String> &p_changes) {
	HashMap<String, Variant> found;
	List<PropertyInfo> settings;
	ProjectSettings::get_singleton()->get_property_list(&settings);
	for (const PropertyInfo &setting : settings) {
		if (!ProjectSettings::get_singleton()->has_setting(setting.name)) {
			continue;
		}
		const Variant value = ProjectSettings::get_singleton()->get_setting(setting.name);
		if (value.is_string()) {
			const String replaced = UIDChangeDialog::replace_uids(value, p_changes);
			if (replaced != String(value)) {
				found[setting.name] = replaced;
			}
		} else if (value.get_type() == Variant::PACKED_STRING_ARRAY) {
			PackedStringArray list = value;
			bool changed = false;
			for (String &item : list) {
				const String replaced = UIDChangeDialog::replace_uids(item, p_changes);
				changed = changed || replaced != item;
				item = replaced;
			}
			if (changed) {
				found[setting.name] = list;
			}
		}
	}
	return found;
}

Vector<String> UIDChangeDialog::find_users(const HashMap<String, String> &p_changes) {
	Vector<String> found;
	if (!_find_settings(p_changes).is_empty()) {
		found.push_back(PROJECT_FILE);
	}
	_find_users(EditorFileSystem::get_singleton()->get_filesystem(), p_changes, found);
	return found;
}

void UIDChangeDialog::ok_pressed() {
	Vector<String> written;
	for (const String &path : users) {
		if (path == PROJECT_FILE) {
			for (const KeyValue<String, Variant> &E : _find_settings(changes)) {
				ProjectSettings::get_singleton()->set_setting(E.key, E.value);
			}
			ProjectSettings::get_singleton()->save();
			continue;
		}
		const String text = replace_uids(FileAccess::get_file_as_string(path), changes); // Read again: the dialog may have been open for a while.
		Ref<FileAccess> f = FileAccess::open(path, FileAccess::WRITE);
		ERR_CONTINUE_MSG(f.is_null(), vformat("Cannot write \"%s\" to update a UID in it.", path));
		f->store_string(text);
		f.unref();
		written.push_back(path);
	}
	changes.clear();
	users.clear();
	EditorFileSystem::get_singleton()->update_files(written);
	if (ScriptEditor::get_singleton()) {
		ScriptEditor::get_singleton()->reload_scripts();
	}
}

void UIDChangeDialog::ask(const HashMap<String, String> &p_changes, const String &p_list, const Vector<String> &p_users) {
	String text = p_list;
	if (is_visible()) {
		text = message->get_text().get_slice("\n\n", 0) + "\n" + p_list; // Not answered yet: one question for both.
	} else {
		changes.clear();
		users.clear();
	}
	for (const KeyValue<String, String> &E : p_changes) {
		changes[E.key] = E.value;
	}
	for (const String &path : p_users) {
		if (!users.has(path)) {
			users.push_back(path);
		}
	}
	message->set_text(text + "\n\n" + TTR("These files still use the old UID. Update them?"));
	file_list->clear();
	for (const String &path : users) {
		file_list->add_item(path, Ref<Texture2D>(), false);
	}
	popup_centered(Size2(700, 360) * EDSCALE);
}

UIDChangeDialog::UIDChangeDialog() {
	set_name("UIDChangeDialog");
	set_title(TTRC("File UID Changed"));
	set_ok_button_text(TTRC("Update Files"));
	set_cancel_button_text(TTRC("Leave As Is"));
	VBoxContainer *vbox = memnew(VBoxContainer);
	add_child(vbox);
	message = memnew(Label);
	message->set_auto_translate_mode(Node::AUTO_TRANSLATE_MODE_DISABLED);
	message->set_autowrap_mode(TextServer::AUTOWRAP_WORD_SMART);
	message->set_custom_minimum_size(Size2(660, 0) * EDSCALE); // Wrapped text needs a width to have a height.
	vbox->add_child(message);
	file_list = memnew(ItemList);
	file_list->set_custom_minimum_size(Size2(0, 160) * EDSCALE);
	file_list->set_v_size_flags(Control::SIZE_EXPAND_FILL);
	file_list->set_auto_translate_mode(Node::AUTO_TRANSLATE_MODE_DISABLED);
	vbox->add_child(file_list);
}
