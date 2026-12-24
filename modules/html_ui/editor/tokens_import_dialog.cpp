/**************************************************************************/
/*  tokens_import_dialog.cpp                                              */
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

#include "tokens_import_dialog.h"

#include "html_ui_editor_plugin.h"

#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "editor/editor_node.h"
#include "editor/file_system/editor_file_system.h"
#include "editor/gui/editor_file_dialog.h"
#include "editor/gui/editor_toaster.h"
#include "editor/settings/editor_settings.h"
#include "editor/themes/editor_scale.h"
#include "scene/gui/box_container.h"
#include "scene/gui/button.h"
#include "scene/gui/check_box.h"
#include "scene/gui/label.h"
#include "scene/gui/line_edit.h"
#include "scene/gui/text_edit.h"

using namespace HtmlUI;

static const char *SECTION = "html_ui";
static const int64_t MAX_TOKEN_FILE = 8 * 1024 * 1024;

void HtmlUITokensImportDialog::_bind_methods() {
	ClassDB::bind_method(D_METHOD("test_choose", "files", "sheet"), &HtmlUITokensImportDialog::test_choose);
	ClassDB::bind_method(D_METHOD("test_preview"), &HtmlUITokensImportDialog::test_preview);
	ClassDB::bind_method(D_METHOD("test_import"), &HtmlUITokensImportDialog::test_import);
}

HtmlUITokensImportDialog::HtmlUITokensImportDialog() {
	set_title(TTR("Import Design Tokens"));
	set_ok_button_text(TTR("Import"));
	VBoxContainer *box = memnew(VBoxContainer);
	add_child(box);
	Label *about = memnew(Label);
	about->set_text(TTR("Writes the design tokens of .tokens.json files (Figma, Tokens Studio or any W3C Design Tokens file) into a style sheet\nas CSS custom properties. color.accent becomes --color-accent, and sets --ui-accent when the sheet has that."));
	box->add_child(about);

	const auto row = [&](const String &p_label, LineEdit *p_edit, void (HtmlUITokensImportDialog::*p_browse)()) {
		HBoxContainer *line = memnew(HBoxContainer);
		p_edit->set_h_size_flags(Control::SIZE_EXPAND_FILL);
		p_edit->connect(SceneStringName(text_changed), callable_mp(this, &HtmlUITokensImportDialog::_refresh).unbind(1));
		line->add_child(p_edit);
		if (p_browse) {
			Button *browse = memnew(Button);
			browse->set_text(TTR("Browse..."));
			browse->connect(SceneStringName(pressed), callable_mp(this, p_browse));
			line->add_child(browse);
		}
		box->add_margin_child(p_label, line);
	};
	files = memnew(LineEdit);
	files->set_placeholder(TTR("The exported .tokens.json files, one for each mode you want"));
	row(TTR("Token files"), files, &HtmlUITokensImportDialog::_browse_files);
	sheet = memnew(LineEdit);
	row(TTR("Style sheet"), sheet, &HtmlUITokensImportDialog::_browse_sheet);
	selector = memnew(LineEdit);
	selector->set_tooltip_text(TTR(":root for the page's own values. [data-theme=\"dark\"] for a theme an element switches on."));
	row(TTR("Under the selector"), selector, nullptr);
	selector->connect(SceneStringName(text_changed), callable_mp(this, &HtmlUITokensImportDialog::_selector_edited));
	numbers = memnew(CheckBox);
	numbers->set_text(TTR("Figma's plain numbers are pixels (opacity, weight and ratios stay numbers)"));
	numbers->set_pressed(true);
	numbers->connect(SceneStringName(toggled), callable_mp(this, &HtmlUITokensImportDialog::_refresh).unbind(1));
	box->add_child(numbers);
	preview = memnew(TextEdit);
	preview->set_editable(false);
	preview->set_custom_minimum_size(Size2(0, 260) * EDSCALE);
	preview->set_v_size_flags(Control::SIZE_EXPAND_FILL);
	preview->set_auto_translate_mode(Node::AUTO_TRANSLATE_MODE_DISABLED);
	box->add_margin_child(TTR("What will be written"), preview, true);

	files_dialog = memnew(EditorFileDialog);
	files_dialog->set_access(EditorFileDialog::ACCESS_FILESYSTEM);
	files_dialog->set_file_mode(EditorFileDialog::FILE_MODE_OPEN_FILES);
	files_dialog->add_filter("*.json", TTR("Design tokens"));
	files_dialog->connect("files_selected", callable_mp(this, &HtmlUITokensImportDialog::_files_chosen));
	add_child(files_dialog);
	sheet_dialog = memnew(EditorFileDialog);
	sheet_dialog->set_access(EditorFileDialog::ACCESS_RESOURCES);
	sheet_dialog->set_file_mode(EditorFileDialog::FILE_MODE_SAVE_FILE);
	sheet_dialog->set_disable_overwrite_warning(true); // The sheet is added to, not replaced.
	sheet_dialog->add_filter("*.css", TTR("Style sheets"));
	sheet_dialog->connect("file_selected", callable_mp(this, &HtmlUITokensImportDialog::_sheet_chosen));
	add_child(sheet_dialog);
}

void HtmlUITokensImportDialog::_notification(int p_what) {
	if (p_what == NOTIFICATION_VISIBILITY_CHANGED && !is_visible() && is_inside_tree()) {
		queue_free();
	}
}

void HtmlUITokensImportDialog::show_dialog() {
	HtmlUITokensImportDialog *dialog = memnew(HtmlUITokensImportDialog);
	EditorNode::get_singleton()->get_gui_base()->add_child(dialog);
	EditorSettings *settings = EditorSettings::get_singleton();
	const String kit_sheet = "res://ui_kit/tokens.css";
	dialog->files->set_text(settings->get_project_metadata(SECTION, "token_files", String()));
	dialog->sheet->set_text(settings->get_project_metadata(SECTION, "token_sheet", FileAccess::exists(kit_sheet) ? kit_sheet : String("res://tokens.css")));
	dialog->selector->set_text(settings->get_project_metadata(SECTION, "token_selector", ":root"));
	dialog->numbers->set_pressed_no_signal(settings->get_project_metadata(SECTION, "token_numbers_px", true));
	dialog->selector_typed = !dialog->files->get_text().is_empty();
	dialog->_refresh();
	dialog->popup_centered(Size2(760, 0) * EDSCALE);
}

PackedStringArray HtmlUITokensImportDialog::_file_list() const {
	PackedStringArray out;
	for (const String &part : files->get_text().split(";", false)) {
		if (!part.strip_edges().is_empty()) {
			out.push_back(part.strip_edges());
		}
	}
	return out;
}

Vector<TokenImportSource> HtmlUITokensImportDialog::_read_sources(String *r_error) const {
	Vector<TokenImportSource> out;
	for (const String &path : _file_list()) {
		Ref<FileAccess> f = FileAccess::open(path, FileAccess::READ);
		if (f.is_null()) {
			*r_error = vformat(TTR("Cannot read %s."), path);
			return Vector<TokenImportSource>();
		}
		if (int64_t(f->get_length()) > MAX_TOKEN_FILE) {
			*r_error = vformat(TTR("%s is too large to be a token file."), path);
			return Vector<TokenImportSource>();
		}
		out.push_back({ path.get_file(), f->get_as_utf8_string() });
	}
	return out;
}

// The sheet as it is now: what the UI screen has, unsaved typing included, else what is on disk. Empty for a new file.
String HtmlUITokensImportDialog::_sheet_text() const {
	const String path = sheet->get_text().strip_edges();
	if (HtmlUIEditor *editor = HtmlUIEditor::get_active()) {
		return editor->get_sheet_text(path);
	}
	return FileAccess::exists(path) ? FileAccess::get_file_as_string(path) : String();
}

void HtmlUITokensImportDialog::_files_chosen(const PackedStringArray &p_files) {
	files->set_text(String(";").join(p_files));
	if (!selector_typed) {
		String error;
		selector->set_text(TokensImport::suggest_selector(_read_sources(&error)));
	}
	_refresh();
}

void HtmlUITokensImportDialog::_sheet_chosen(const String &p_file) {
	sheet->set_text(p_file);
	_refresh();
}

void HtmlUITokensImportDialog::_selector_edited(const String &p_text) {
	selector_typed = true;
}

void HtmlUITokensImportDialog::_browse_files() {
	const PackedStringArray now = _file_list();
	if (!now.is_empty() && DirAccess::dir_exists_absolute(now[0].get_base_dir())) {
		files_dialog->set_current_dir(now[0].get_base_dir());
	}
	files_dialog->popup_file_dialog();
}

void HtmlUITokensImportDialog::_browse_sheet() {
	sheet_dialog->set_current_path(sheet->get_text());
	sheet_dialog->popup_file_dialog();
}

void HtmlUITokensImportDialog::_refresh() {
	result = TokenImportResult();
	const String path = sheet->get_text().strip_edges();
	String error;
	const Vector<TokenImportSource> sources = _read_sources(&error);
	if (error.is_empty()) {
		if (!path.begins_with("res://") || path.get_extension().to_lower() != "css") {
			error = TTR("The style sheet is a .css file in the project (res://...).");
		} else {
			TokenImportOptions options;
			options.selector = selector->get_text();
			options.figma_numbers_are_px = numbers->is_pressed();
			result = TokensImport::apply(_sheet_text(), sources, options);
			error = result.error;
		}
	}
	String text = error;
	if (error.is_empty()) {
		text = vformat(TTR("%s: %d new, %d changed, %d the same, %d left out."), path, result.added.size(), result.changed.size(), result.unchanged, result.skipped.size()) + "\n";
		const auto section = [&](const String &p_title, const Vector<String> &p_lines) {
			if (!p_lines.is_empty()) {
				text += "\n" + p_title + "\n";
				for (const String &line : p_lines) {
					text += "  " + line + "\n";
				}
			}
		};
		section(TTR("Left out:"), result.skipped);
		section(TTR("Changed:"), result.changed);
		section(TTR("New:"), result.added);
	}
	preview->set_text(text);
	get_ok_button()->set_disabled(!error.is_empty() || (result.added.is_empty() && result.changed.is_empty()));
	get_ok_button()->set_tooltip_text(!error.is_empty() ? error : (get_ok_button()->is_disabled() ? TTR("The style sheet has these values already.") : String()));
}

void HtmlUITokensImportDialog::ok_pressed() {
	_refresh(); // The files or the sheet may have changed since the list was drawn.
	if (!result.error.is_empty() || result.text.is_empty() || (result.added.is_empty() && result.changed.is_empty())) {
		return;
	}
	const String path = sheet->get_text().strip_edges();
	if (HtmlUIEditor *editor = HtmlUIEditor::get_active()) {
		editor->write_sheet_text(TTR("Import Design Tokens"), path, result.text);
	} else {
		DirAccess::make_dir_recursive_absolute(path.get_base_dir());
		Ref<FileAccess> f = FileAccess::open(path, FileAccess::WRITE);
		if (f.is_null()) {
			EditorToaster::get_singleton()->popup_str(vformat(TTR("Cannot write %s."), path), EditorToaster::SEVERITY_ERROR);
			return;
		}
		f->store_string(result.text);
	}
	EditorSettings *settings = EditorSettings::get_singleton();
	settings->set_project_metadata(SECTION, "token_files", files->get_text());
	settings->set_project_metadata(SECTION, "token_sheet", path);
	settings->set_project_metadata(SECTION, "token_selector", selector->get_text().strip_edges());
	settings->set_project_metadata(SECTION, "token_numbers_px", numbers->is_pressed());
	if (EditorToaster::get_singleton()) {
		EditorToaster::get_singleton()->popup_str(vformat(TTR("Design tokens written to %s: %d new, %d changed."), path, result.added.size(), result.changed.size()), EditorToaster::SEVERITY_INFO);
	}
	if (EditorFileSystem::get_singleton()) {
		EditorFileSystem::get_singleton()->scan();
	}
	hide();
}

void HtmlUITokensImportDialog::test_choose(const PackedStringArray &p_files, const String &p_sheet) {
	sheet->set_text(p_sheet);
	_files_chosen(p_files);
}

String HtmlUITokensImportDialog::test_preview() const {
	return preview->get_text();
}
