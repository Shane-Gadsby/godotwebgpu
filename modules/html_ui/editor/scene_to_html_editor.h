/**************************************************************************/
/*  scene_to_html_editor.h                                                */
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

#pragma once

#include "editor/inspector/editor_context_menu_plugin.h"
#include "editor/plugins/editor_plugin.h"
#include "scene/main/node.h"

class AcceptDialog;
class EditorFileDialog;

// "Convert to HTML UI..." on a scene in the FileSystem dock: asks for a folder, runs HtmlSceneConverter and says what it made and what it
// could not convert. A node of its own under the editor that frees itself when the person is done, as HtmlUIThemeStylesheetExport does.
class HtmlUISceneToHtmlJob : public Node {
	GDCLASS(HtmlUISceneToHtmlJob, Node);

	String scene;
	EditorFileDialog *file_dialog = nullptr;
	AcceptDialog *result_dialog = nullptr;
	String html_path;

	void _folder_selected(const String &p_folder);
	void _dialog_closed();
	void _result_action(const String &p_action);
	void _finish();

protected:
	static void _bind_methods() {}

public:
	// Asks for the folder (the scene's own folder plus the scene's name as the suggestion) and converts p_scene into it.
	static void start(const String &p_scene);
};

class HtmlUISceneToHtmlContextMenu : public EditorContextMenuPlugin {
	GDCLASS(HtmlUISceneToHtmlContextMenu, EditorContextMenuPlugin);

	void _convert_selected(const Variant &p_data);

public:
	virtual void get_options(const OptionsData &p_data) override;
};

class HtmlUISceneToHtmlEditorPlugin : public EditorPlugin {
	GDCLASS(HtmlUISceneToHtmlEditorPlugin, EditorPlugin);

public:
	virtual String get_plugin_name() const override { return "SceneToHtml"; }

	HtmlUISceneToHtmlEditorPlugin();
};
