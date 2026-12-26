/**************************************************************************/
/*  scene_to_html_editor.cpp                                              */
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

#include "scene_to_html_editor.h"

#include "scene_to_html.h"

#include "core/io/resource_loader.h"
#include "core/object/callable_mp.h"
#include "editor/editor_node.h"
#include "editor/file_system/editor_file_system.h"
#include "editor/gui/editor_file_dialog.h"
#include "editor/themes/editor_scale.h"
#include "scene/gui/dialogs.h"

void HtmlUISceneToHtmlJob::start(const String &p_scene) {
	HtmlUISceneToHtmlJob *job = memnew(HtmlUISceneToHtmlJob);
	job->scene = p_scene;
	EditorNode::get_singleton()->add_child(job);
	job->file_dialog = memnew(EditorFileDialog);
	job->file_dialog->set_file_mode(EditorFileDialog::FILE_MODE_OPEN_DIR);
	job->file_dialog->set_access(EditorFileDialog::ACCESS_RESOURCES);
	job->file_dialog->set_title(vformat(TTR("Convert %s to HTML UI: choose the folder"), p_scene.get_file()));
	job->add_child(job->file_dialog);
	job->file_dialog->connect("dir_selected", callable_mp(job, &HtmlUISceneToHtmlJob::_folder_selected));
	job->file_dialog->connect("canceled", callable_mp(job, &HtmlUISceneToHtmlJob::_dialog_closed));
	job->file_dialog->set_current_dir(p_scene.get_base_dir());
	job->file_dialog->popup_file_dialog();
}

void HtmlUISceneToHtmlJob::_folder_selected(const String &p_folder) {
	const HtmlSceneConverter::Result result = HtmlSceneConverter::convert(scene, p_folder);
	if (result.error != OK) {
		EditorNode::get_singleton()->show_warning(vformat(TTR("Could not convert %s (error %d)."), scene, (int)result.error), TTR("Convert to HTML UI"));
		_dialog_closed();
		return;
	}
	if (EditorFileSystem::get_singleton()) {
		EditorFileSystem::get_singleton()->scan_changes();
	}
	html_path = result.html_path;
	result_dialog = memnew(AcceptDialog);
	result_dialog->set_title(TTR("Convert to HTML UI"));
	result_dialog->set_text(vformat(TTR("Wrote %d files into %s."), result.files.size(), p_folder) + "\n\n" + result.summary());
	result_dialog->set_ok_button_text(TTR("Close"));
	result_dialog->add_button(TTR("Open the Page"), false, "open");
	add_child(result_dialog);
	result_dialog->connect("custom_action", callable_mp(this, &HtmlUISceneToHtmlJob::_result_action));
	result_dialog->connect("confirmed", callable_mp(this, &HtmlUISceneToHtmlJob::_finish));
	result_dialog->connect("canceled", callable_mp(this, &HtmlUISceneToHtmlJob::_finish));
	result_dialog->popup_centered(Size2(640, 320) * EDSCALE);
}

void HtmlUISceneToHtmlJob::_result_action(const String &p_action) {
	if (p_action == "open") {
		const Ref<Resource> res = ResourceLoader::load(html_path, "", ResourceLoader::CACHE_MODE_REPLACE);
		if (res.is_valid()) {
			EditorNode::get_singleton()->edit_resource(res);
		}
	}
	_finish();
}

void HtmlUISceneToHtmlJob::_dialog_closed() {
	callable_mp((Node *)this, &Node::queue_free).call_deferred();
}

void HtmlUISceneToHtmlJob::_finish() {
	_dialog_closed();
}

void HtmlUISceneToHtmlContextMenu::get_options(const OptionsData &p_data) {
	EditorContextMenuPlugin::get_options(p_data);
	if (!p_data.has("selected_files")) {
		return;
	}
	const PackedStringArray selected = p_data["selected_files"];
	if (selected.size() == 1 && !selected[0].ends_with("/") && ResourceLoader::get_resource_type(selected[0]) == "PackedScene") {
		const Ref<Texture2D> icon = EditorNode::get_singleton()->get_editor_theme()->get_icon(SNAME("TextFile"), SNAME("EditorIcons"));
		add_context_menu_item(TTR("Convert to HTML UI..."), callable_mp(this, &HtmlUISceneToHtmlContextMenu::_convert_selected), icon);
	}
}

void HtmlUISceneToHtmlContextMenu::_convert_selected(const Variant &p_data) {
	const Dictionary data = p_data;
	if (!data.has("selected_files")) {
		return;
	}
	const PackedStringArray selected = data["selected_files"];
	ERR_FAIL_COND(selected.size() != 1);
	HtmlUISceneToHtmlJob::start(selected[0]);
}

HtmlUISceneToHtmlEditorPlugin::HtmlUISceneToHtmlEditorPlugin() {
	Ref<HtmlUISceneToHtmlContextMenu> file;
	file.instantiate();
	add_context_menu_plugin(EditorContextMenuPlugin::CONTEXT_SLOT_FILESYSTEM, file);
}
