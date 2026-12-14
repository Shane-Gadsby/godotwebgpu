/**************************************************************************/
/*  theme_stylesheet_export.cpp                                           */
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

#include "theme_stylesheet_export.h"

#include "theme_to_stylesheet.h"

#include "core/io/file_access.h"
#include "core/io/resource_loader.h"
#include "core/object/callable_mp.h"
#include "editor/editor_node.h"
#include "editor/file_system/editor_file_system.h"
#include "editor/gui/editor_file_dialog.h"
#include "editor/gui/editor_toaster.h"
#include "editor/themes/editor_scale.h"
#include "scene/gui/dialogs.h"
#include "scene/theme/theme_db.h"

String HtmlUIThemeStylesheetExport::describe(const String &p_path, int p_files, const String &p_summary, int p_notes) {
	String text = vformat(TTR("Wrote %s."), p_path);
	if (p_files > 0) {
		text += " " + vformat(TTRN("%d resource file beside it holds what a style sheet cannot spell (an icon, a font, a StyleBox).", "%d resource files beside it hold what a style sheet cannot spell (icons, fonts, StyleBoxes).", p_files), p_files);
	}
	text += "\n\n" + p_summary;
	if (p_notes > 0) {
		text += "\n\n" + vformat(TTR("%d items were saved or left out in a different way: the sheet says which in its comments."), p_notes);
	}
	return text;
}

void HtmlUIThemeStylesheetExport::_start(const Ref<Theme> &p_theme, const String &p_suggested_path, const String &p_title) {
	theme = p_theme;
	file_dialog = memnew(EditorFileDialog);
	file_dialog->set_file_mode(EditorFileDialog::FILE_MODE_SAVE_FILE);
	file_dialog->set_access(EditorFileDialog::ACCESS_RESOURCES);
	file_dialog->set_title(p_title);
	file_dialog->add_filter("*.css", TTR("Style Sheet"));
	add_child(file_dialog);
	file_dialog->connect("file_selected", callable_mp(this, &HtmlUIThemeStylesheetExport::_file_selected));
	file_dialog->connect("canceled", callable_mp(this, &HtmlUIThemeStylesheetExport::_dialog_closed));
	file_dialog->set_current_path(p_suggested_path);
	file_dialog->popup_file_dialog();
}

void HtmlUIThemeStylesheetExport::_file_selected(const String &p_path) {
	String path = p_path;
	if (!path.has_extension("css")) {
		path += ".css";
	}
	const HtmlUI::ThemeToStylesheet::Result result = HtmlUI::ThemeToStylesheet::convert(theme, path);
	if (result.error != OK) {
		EditorNode::get_singleton()->show_warning(vformat(TTR("Could not write %s (error %d)."), path, (int)result.error), TTR("Export as Stylesheet"));
		_finish();
		return;
	}
	written_path = path;
	if (EditorFileSystem::get_singleton()) {
		EditorFileSystem::get_singleton()->scan();
	}

	String summary = result.summary();
	// A long list is cut: the sheet itself carries the rest as comments.
	const Vector<String> lines = summary.split("\n");
	if (lines.size() > 14) {
		summary = String("\n").join(lines.slice(0, 14)) + "\n" + vformat(TTR("... and %d more lines."), lines.size() - 14);
	}
	result_dialog = memnew(AcceptDialog);
	result_dialog->set_title(TTR("Export as Stylesheet"));
	result_dialog->set_text(describe(path, result.files.size(), summary, result.notes.size()));
	result_dialog->set_ok_button_text(TTR("Close"));
	result_dialog->add_button(TTR("Open Style Sheet"), false, "open");
	add_child(result_dialog);
	result_dialog->connect("custom_action", callable_mp(this, &HtmlUIThemeStylesheetExport::_result_action));
	result_dialog->connect("confirmed", callable_mp(this, &HtmlUIThemeStylesheetExport::_dialog_closed));
	result_dialog->connect("canceled", callable_mp(this, &HtmlUIThemeStylesheetExport::_dialog_closed));
	result_dialog->popup_centered(Size2(640, 0) * EDSCALE);
}

void HtmlUIThemeStylesheetExport::_result_action(const String &p_action) {
	if (p_action == "open") {
		const Ref<Resource> sheet = ResourceLoader::load(written_path, "", ResourceLoader::CACHE_MODE_REPLACE);
		if (sheet.is_valid()) {
			EditorNode::get_singleton()->edit_resource(sheet);
		}
	}
	result_dialog->hide();
	_finish();
}

void HtmlUIThemeStylesheetExport::_dialog_closed() {
	callable_mp(this, &HtmlUIThemeStylesheetExport::_finish).call_deferred();
}

void HtmlUIThemeStylesheetExport::_finish() {
	queue_free();
}

void HtmlUIThemeStylesheetExport::start(const Ref<Theme> &p_theme, const String &p_suggested_path) {
	ERR_FAIL_COND(p_theme.is_null());
	String suggested = p_suggested_path;
	if (suggested.is_empty()) {
		const String path = p_theme->get_path();
		suggested = (path.is_empty() || path.contains("::")) ? String("res://theme.css") : path.get_basename() + ".css";
	}
	HtmlUIThemeStylesheetExport *job = memnew(HtmlUIThemeStylesheetExport);
	EditorNode::get_singleton()->add_child(job);
	job->_start(p_theme, suggested, TTR("Export Theme as Stylesheet"));
}

void HtmlUIThemeStylesheetExport::start_default(const String &p_folder) {
	Ref<Theme> theme = ThemeDB::get_singleton()->get_default_theme();
	ERR_FAIL_COND(theme.is_null());
	HtmlUIThemeStylesheetExport *job = memnew(HtmlUIThemeStylesheetExport);
	EditorNode::get_singleton()->add_child(job);
	job->_start(theme, p_folder.path_join("default_theme.css"), TTR("Stylesheet from the Default Theme"));
}

// ---- New files ----

String HtmlUINewFile::starter_text(const String &p_extension, const String &p_name) {
	if (p_extension == "css") {
		return "/* " + p_name + ".css: link it from a page with <link rel=\"stylesheet\" href=\"" + p_name + ".css\">, or add it to an HtmlView's stylesheets. */\n\nbody {\n}\n";
	}
	return "<!DOCTYPE html>\n<html>\n<head>\n\t<meta charset=\"utf-8\">\n\t<title>" + p_name.xml_escape() + "</title>\n</head>\n<body>\n</body>\n</html>\n";
}

void HtmlUINewFile::start(const String &p_extension, const String &p_folder) {
	HtmlUINewFile *job = memnew(HtmlUINewFile);
	job->extension = p_extension;
	EditorNode::get_singleton()->add_child(job);
	job->file_dialog = memnew(EditorFileDialog);
	job->file_dialog->set_file_mode(EditorFileDialog::FILE_MODE_SAVE_FILE);
	job->file_dialog->set_access(EditorFileDialog::ACCESS_RESOURCES);
	if (p_extension == "css") {
		job->file_dialog->set_title(TTR("New Stylesheet"));
		job->file_dialog->add_filter("*.css", TTR("Style Sheet"));
	} else {
		job->file_dialog->set_title(TTR("New HTML Page"));
		job->file_dialog->add_filter("*.html", TTR("HTML Page"));
	}
	job->add_child(job->file_dialog);
	job->file_dialog->connect("file_selected", callable_mp(job, &HtmlUINewFile::_file_selected));
	job->file_dialog->connect("canceled", callable_mp(job, &HtmlUINewFile::_dialog_closed));
	job->file_dialog->set_current_path(p_folder.path_join(p_extension == "css" ? "style.css" : "page.html"));
	job->file_dialog->popup_file_dialog();
}

void HtmlUINewFile::_file_selected(const String &p_path) {
	String path = p_path;
	if (!path.has_extension(extension)) {
		path += "." + extension;
	}
	Error err = OK;
	{
		Ref<FileAccess> file = FileAccess::open(path, FileAccess::WRITE, &err);
		if (file.is_valid()) {
			file->store_string(starter_text(extension, path.get_file().get_basename()));
		}
	}
	if (err != OK) {
		EditorNode::get_singleton()->show_warning(vformat(TTR("Could not write %s (error %d)."), path, (int)err));
		_dialog_closed();
		return;
	}
	if (EditorFileSystem::get_singleton()) {
		EditorFileSystem::get_singleton()->update_file(path);
	}
	// Loaded as what it is (an HtmlDocument or a CssStyleSheet), so it opens in the UI screen and the pickers take it.
	const Ref<Resource> res = ResourceLoader::load(path, "", ResourceLoader::CACHE_MODE_REPLACE);
	if (res.is_valid()) {
		EditorNode::get_singleton()->edit_resource(res);
	}
	_dialog_closed();
}

void HtmlUINewFile::_dialog_closed() {
	callable_mp((Node *)this, &Node::queue_free).call_deferred();
}

// ---- Menus ----

void HtmlUIThemeStylesheetContextMenu::get_options(const OptionsData &p_data) {
	EditorContextMenuPlugin::get_options(p_data);
	const Ref<Texture2D> icon = EditorNode::get_singleton()->get_editor_theme()->get_icon(SNAME("Theme"), SNAME("EditorIcons"));
	if (p_data.has("selected_files")) {
		const PackedStringArray selected = p_data["selected_files"];
		if (selected.size() == 1 && !selected[0].ends_with("/") && ResourceLoader::get_resource_type(selected[0]) == "Theme") {
			add_context_menu_item(TTR("Export as Stylesheet..."), callable_mp(this, &HtmlUIThemeStylesheetContextMenu::_export_selected), icon);
		}
	}
	if (p_data.has("base_directory")) {
		const Ref<Texture2D> page_icon = EditorNode::get_singleton()->get_editor_theme()->get_icon(SNAME("TextFile"), SNAME("EditorIcons"));
		add_context_menu_item(TTR("HTML Page..."), callable_mp(this, &HtmlUIThemeStylesheetContextMenu::_new_page), page_icon);
		add_context_menu_item(TTR("Stylesheet..."), callable_mp(this, &HtmlUIThemeStylesheetContextMenu::_new_stylesheet), page_icon);
		add_context_menu_item(TTR("Stylesheet from the Default Theme..."), callable_mp(this, &HtmlUIThemeStylesheetContextMenu::_from_default), icon);
	}
}

static String _create_folder(const Variant &p_data) {
	const Dictionary data = p_data;
	const String folder = data.has("base_directory") ? String(data["base_directory"]) : String();
	return folder.is_empty() ? String("res://") : folder;
}

void HtmlUIThemeStylesheetContextMenu::_new_page(const Variant &p_data) {
	HtmlUINewFile::start("html", _create_folder(p_data));
}

void HtmlUIThemeStylesheetContextMenu::_new_stylesheet(const Variant &p_data) {
	HtmlUINewFile::start("css", _create_folder(p_data));
}

void HtmlUIThemeStylesheetContextMenu::_export_selected(const Variant &p_data) {
	const Dictionary data = p_data;
	if (!data.has("selected_files")) {
		return;
	}
	const PackedStringArray selected = data["selected_files"];
	ERR_FAIL_COND(selected.size() != 1);
	Ref<Theme> theme = ResourceLoader::load(selected[0]);
	if (theme.is_null()) {
		EditorNode::get_singleton()->show_warning(vformat(TTR("%s is not a Theme that loads."), selected[0]), TTR("Export as Stylesheet"));
		return;
	}
	HtmlUIThemeStylesheetExport::start(theme);
}

void HtmlUIThemeStylesheetContextMenu::_from_default(const Variant &p_data) {
	const Dictionary data = p_data;
	String folder = data.has("base_directory") ? String(data["base_directory"]) : String("res://");
	if (folder.is_empty()) {
		folder = "res://";
	}
	HtmlUIThemeStylesheetExport::start_default(folder);
}

HtmlUIThemeStylesheetEditorPlugin::HtmlUIThemeStylesheetEditorPlugin() {
	Ref<HtmlUIThemeStylesheetContextMenu> file;
	file.instantiate();
	add_context_menu_plugin(EditorContextMenuPlugin::CONTEXT_SLOT_FILESYSTEM, file);
	Ref<HtmlUIThemeStylesheetContextMenu> create;
	create.instantiate();
	add_context_menu_plugin(EditorContextMenuPlugin::CONTEXT_SLOT_FILESYSTEM_CREATE, create);
}
