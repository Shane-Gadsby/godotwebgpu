/**************************************************************************/
/*  ui_kit_installer.cpp                                                  */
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

#include "ui_kit_installer.h"

#include "ui_kit_data.gen.h"

#include "core/config/project_settings.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/object/callable_mp.h"
#include "core/string/translation_server.h"
#include "editor/editor_node.h"
#include "editor/gui/editor_toaster.h"
#include "editor/file_system/editor_file_system.h"
#include "scene/gui/box_container.h"
#include "scene/gui/check_box.h"
#include "scene/gui/dialogs.h"
#include "scene/gui/label.h"
#include "scene/gui/line_edit.h"
#include "scene/gui/option_button.h"

namespace HtmlUI {

const char *UiKitInstaller::STYLES[] = { "clean", "scifi", "fantasy" };

int UiKitInstaller::get_style_count() {
	return 3;
}

Vector<String> UiKitInstaller::get_file_list() {
	Vector<String> out;
	for (int i = 0; i < ui_kit_file_count; i++) {
		out.push_back(String::utf8(ui_kit_files[i].path));
	}
	return out;
}

bool UiKitInstaller::get_file(const String &p_path, Vector<uint8_t> &r_data) {
	for (int i = 0; i < ui_kit_file_count; i++) {
		if (p_path == String::utf8(ui_kit_files[i].path)) {
			r_data.resize(ui_kit_files[i].size);
			memcpy(r_data.ptrw(), ui_kit_files[i].data, ui_kit_files[i].size);
			return true;
		}
	}
	return false;
}

UiKitInstallResult UiKitInstaller::install(const String &p_folder, const String &p_style, bool p_overwrite, bool p_set_theme) {
	UiKitInstallResult result;
	String folder = p_folder.strip_edges();
	while (folder.length() > 6 && folder.ends_with("/")) {
		folder = folder.substr(0, folder.length() - 1);
	}
	if (!(folder.begins_with("res://") || folder.begins_with("user://")) || folder == "res://" || folder.contains("..")) {
		result.error = "The folder must be a path inside the project, such as res://ui_kit.";
		return result;
	}
	String style = p_style;
	if (style == "clean") {
		style = "";
	}
	Vector<uint8_t> chosen;
	if (!style.is_empty() && !get_file("styles/" + style + ".css", chosen)) {
		result.error = vformat("The UI kit has no style named '%s'.", style);
		return result;
	}
	for (int i = 0; i < ui_kit_file_count; i++) {
		const String rel = String::utf8(ui_kit_files[i].path);
		const String target = folder.path_join(rel);
		Vector<uint8_t> data;
		data.resize(ui_kit_files[i].size);
		memcpy(data.ptrw(), ui_kit_files[i].data, ui_kit_files[i].size);
		if (rel == "tokens.css" && !style.is_empty()) {
			data = chosen;
		}
		if (rel == "theme.tres") {
			String text = String::utf8((const char *)data.ptr(), data.size());
			text = text.replace("res://ui_kit/", folder + "/");
			data = text.to_utf8_buffer();
		}
		if (FileAccess::exists(target) && !p_overwrite) {
			result.skipped.push_back(rel);
			continue;
		}
		Error err = DirAccess::make_dir_recursive_absolute(ProjectSettings::get_singleton()->globalize_path(target.get_base_dir()));
		if (err != OK) {
			result.error = vformat("Could not create %s.", target.get_base_dir());
			return result;
		}
		Ref<FileAccess> f = FileAccess::open(target, FileAccess::WRITE);
		if (f.is_null()) {
			result.error = vformat("Could not write %s.", target);
			return result;
		}
		f->store_buffer(data.ptr(), data.size());
		result.written.push_back(rel);
	}
	if (p_set_theme && ProjectSettings::get_singleton()->get_setting("gui/theme/custom", String()).operator String().is_empty()) {
		ProjectSettings::get_singleton()->set_setting("gui/theme/custom", folder.path_join("theme.tres"));
		ProjectSettings::get_singleton()->save();
	}
	return result;
}

namespace {

class UiKitDialog : public ConfirmationDialog {
	GDCLASS(UiKitDialog, ConfirmationDialog);

	LineEdit *folder = nullptr;
	OptionButton *style = nullptr;
	CheckBox *theme_box = nullptr;
	CheckBox *overwrite_box = nullptr;

protected:
	void _notification(int p_what) {
		if (p_what == NOTIFICATION_VISIBILITY_CHANGED && !is_visible() && is_inside_tree()) {
			queue_free();
		}
	}

	void _confirmed() {
		UiKitInstallResult r = UiKitInstaller::install(folder->get_text(), UiKitInstaller::STYLES[style->get_selected()], overwrite_box->is_pressed(), theme_box->is_pressed());
		if (!r.error.is_empty()) {
			EditorToaster::get_singleton()->popup_str(r.error, EditorToaster::SEVERITY_ERROR);
			return;
		}
		String message = vformat(TTR("UI kit added to %s: %d files."), folder->get_text(), r.written.size());
		if (!r.skipped.is_empty()) {
			message += " " + vformat(TTR("%d files were already there and were kept."), r.skipped.size());
		}
		EditorToaster::get_singleton()->popup_str(message, EditorToaster::SEVERITY_INFO);
		if (EditorFileSystem::get_singleton()) {
			EditorFileSystem::get_singleton()->scan();
		}
	}

public:
	UiKitDialog() {
		set_title(TTR("Add UI Kit"));
		set_ok_button_text(TTR("Add"));
		VBoxContainer *box = memnew(VBoxContainer);
		add_child(box);
		Label *about = memnew(Label);
		about->set_text(TTR("Copies the game UI kit (main menu, settings with remapping, pause menu, HUD, inventory, dialogue and shop)\ninto the project. Its look is one sheet of tokens, tokens.css: edit it to restyle every screen."));
		box->add_child(about);
		folder = memnew(LineEdit);
		folder->set_text("res://ui_kit");
		box->add_margin_child(TTR("Folder"), folder);
		style = memnew(OptionButton);
		style->add_item(TTR("Clean"));
		style->add_item(TTR("Sci-fi"));
		style->add_item(TTR("Fantasy"));
		box->add_margin_child(TTR("Look (the starting tokens.css)"), style);
		theme_box = memnew(CheckBox);
		theme_box->set_text(TTR("Use the kit's theme as the project theme (when the project has none)"));
		theme_box->set_pressed(true);
		box->add_child(theme_box);
		overwrite_box = memnew(CheckBox);
		overwrite_box->set_text(TTR("Replace files that are already there"));
		box->add_child(overwrite_box);
		connect(SceneStringName(confirmed), callable_mp(this, &UiKitDialog::_confirmed));
	}
};

} // namespace

void UiKitInstaller::show_dialog() {
	UiKitDialog *dialog = memnew(UiKitDialog);
	EditorNode::get_singleton()->get_gui_base()->add_child(dialog);
	dialog->popup_centered(Size2(560, 0));
}

} // namespace HtmlUI
