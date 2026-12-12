/**************************************************************************/
/*  editor_html_ide_files.cpp                                             */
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

#include "editor_html_ide_files.h"

#include "editor_html_language.h"

#include "core/config/project_settings.h"
#include "core/object/callable_mp.h"
#include "editor/editor_node.h"
#include "editor/gui/editor_toaster.h"

using namespace HtmlUI;

static const char *SETTING_AUTO = "html_ui/editor/web_types/update_automatically";
static const char *SETTING_PATH = "html_ui/editor/web_types/path";
static const char *SETTING_CUSTOM = "html_ui/editor/web_types/custom_data";

static const char *MENU_RIDER = "Set Up HTML UI for Rider and WebStorm";
static const char *MENU_VSCODE = "Generate HTML UI Data for VS Code";

void EditorHtmlIdeFiles::create() {
	if (singleton || !EditorHtmlLanguage::get_singleton() || !EditorNode::get_singleton()) {
		return;
	}
	singleton = memnew(EditorHtmlIdeFiles);
	EditorHtmlLanguage::get_singleton()->connect("index_changed", callable_mp(singleton, &EditorHtmlIdeFiles::_index_changed));
	EditorNode::get_singleton()->add_tool_menu_item(MENU_RIDER, callable_mp(singleton, &EditorHtmlIdeFiles::_set_up_rider));
	EditorNode::get_singleton()->add_tool_menu_item(MENU_VSCODE, callable_mp(singleton, &EditorHtmlIdeFiles::_generate_vscode));
	// A project that was changed with the editor closed is current as soon as the first scan has finished (index_changed).
}

void EditorHtmlIdeFiles::destroy() {
	if (singleton) {
		memdelete(singleton);
		singleton = nullptr;
	}
}

EditorHtmlIdeFiles::~EditorHtmlIdeFiles() {
	if (EditorNode::get_singleton()) {
		EditorNode::get_singleton()->remove_tool_menu_item(MENU_RIDER);
		EditorNode::get_singleton()->remove_tool_menu_item(MENU_VSCODE);
	}
}

LangIdeOptions EditorHtmlIdeFiles::get_options() {
	LangIdeOptions options;
	ProjectSettings *settings = ProjectSettings::get_singleton();
	if (settings->has_setting(SETTING_PATH)) {
		const String path = settings->get_setting(SETTING_PATH);
		if (!path.is_empty()) {
			options.web_types_path = settings->localize_path(path);
		}
	}
	options.write_custom_data = settings->has_setting(SETTING_CUSTOM) && bool(settings->get_setting(SETTING_CUSTOM));
	return options;
}

LangIdeResult EditorHtmlIdeFiles::write(bool p_link_package_json, bool p_custom_data) {
	LangIdeOptions options = get_options();
	options.link_package_json = p_link_package_json;
	options.write_custom_data = options.write_custom_data || p_custom_data;
	return LangIdeFiles::generate(EditorHtmlLanguage::get_singleton()->get_snapshot(), options);
}

void EditorHtmlIdeFiles::_index_changed() {
	ProjectSettings *settings = ProjectSettings::get_singleton();
	// Before the first scan the index is empty: a file made from it would lack the components, and the IDE would read it twice.
	if (!EditorHtmlLanguage::get_singleton()->has_scanned()) {
		return;
	}
	if (write_pending || !settings->has_setting(SETTING_AUTO) || !bool(settings->get_setting(SETTING_AUTO))) {
		return;
	}
	// The index can change several times in a frame (a save, then the file system's scan): write once, after them.
	write_pending = true;
	callable_mp(this, &EditorHtmlIdeFiles::_write_now).call_deferred();
}

void EditorHtmlIdeFiles::_write_now() {
	write_pending = false;
	const LangIdeResult result = write();
	if (result.error != OK) {
		WARN_PRINT(vformat("HTML UI: the IDE files were not updated: %s", result.message));
	}
}

void EditorHtmlIdeFiles::_report(const LangIdeResult &p_result, const String &p_extra) {
	String text = p_result.message;
	if (p_result.error == OK) {
		for (const String &path : p_result.written) {
			text += "\n" + path;
		}
		if (!p_extra.is_empty()) {
			text += "\n" + p_extra;
		}
		print_line("HTML UI: " + text);
	}
	if (EditorToaster::get_singleton()) {
		EditorToaster::get_singleton()->popup_str(text, p_result.error == OK ? EditorToaster::SEVERITY_INFO : EditorToaster::SEVERITY_WARNING);
	}
}

void EditorHtmlIdeFiles::_set_up_rider() {
	// The first run: write the file, link it from package.json, and keep it current from now on.
	LangIdeResult result = write(true, false);
	if (result.error == OK) {
		ProjectSettings::get_singleton()->set_setting(SETTING_AUTO, true);
		ProjectSettings::get_singleton()->save();
		result.message += " Rider and WebStorm read it from package.json; it is kept up to date while the editor is open.";
	}
	_report(result);
}

void EditorHtmlIdeFiles::_generate_vscode() {
	const LangIdeResult result = write(false, true);
	_report(result, "Add html-data.json to \"html.customData\" and css-data.json to \"css.customData\" in .vscode/settings.json.");
}
