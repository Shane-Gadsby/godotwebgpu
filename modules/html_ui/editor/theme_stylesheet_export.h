/**************************************************************************/
/*  theme_stylesheet_export.h                                             */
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
#include "scene/resources/theme.h"

class AcceptDialog;
class EditorFileDialog;

// The editor side of ThemeToStylesheet: asks where the sheet goes, writes it and the resources beside it, and says what could not
// come back. It is a node of its own under the editor that frees itself when the person is done with it, so any button or menu
// can start one with a static call.
class HtmlUIThemeStylesheetExport : public Node {
	GDCLASS(HtmlUIThemeStylesheetExport, Node);

	Ref<Theme> theme;
	EditorFileDialog *file_dialog = nullptr;
	AcceptDialog *result_dialog = nullptr;
	String written_path;

	void _file_selected(const String &p_path);
	void _dialog_closed();
	void _result_action(const String &p_action);
	void _finish();

	void _start(const Ref<Theme> &p_theme, const String &p_suggested_path, const String &p_title);

protected:
	static void _bind_methods() {}

public:
	// Asks for a .css file and writes the theme as one.
	static void start(const Ref<Theme> &p_theme, const String &p_suggested_path = String());
	// The same for Godot's default theme: a starter to edit.
	static void start_default(const String &p_folder = "res://");

	// The text the result dialog shows (also what a test reads).
	static String describe(const String &p_path, int p_files, const String &p_summary, int p_notes);
};

// "HTML Page..." and "Stylesheet..." in the FileSystem dock's Create menu: asks for a name, writes a starter file and opens it. A file
// made as a TextFile with the extension typed by hand is the same resource, but this says what to make and starts it well formed.
class HtmlUINewFile : public Node {
	GDCLASS(HtmlUINewFile, Node);

	EditorFileDialog *file_dialog = nullptr;
	String extension;

	void _file_selected(const String &p_path);
	void _dialog_closed();

protected:
	static void _bind_methods() {}

public:
	// The text a new file starts with ("html" or "css"); p_name is the file's name without its extension.
	static String starter_text(const String &p_extension, const String &p_name);
	// Asks where a new p_extension file goes in p_folder, writes the starter and opens it.
	static void start(const String &p_extension, const String &p_folder);
};

// "Export as Stylesheet..." on a Theme file in the FileSystem dock, "Stylesheet from the Default Theme..." in its Create menu.
class HtmlUIThemeStylesheetContextMenu : public EditorContextMenuPlugin {
	GDCLASS(HtmlUIThemeStylesheetContextMenu, EditorContextMenuPlugin);

	void _export_selected(const Variant &p_data);
	void _from_default(const Variant &p_data);
	void _new_page(const Variant &p_data);
	void _new_stylesheet(const Variant &p_data);

public:
	virtual void get_options(const OptionsData &p_data) override;
};

class HtmlUIThemeStylesheetEditorPlugin : public EditorPlugin {
	GDCLASS(HtmlUIThemeStylesheetEditorPlugin, EditorPlugin);

public:
	virtual String get_plugin_name() const override { return "ThemeStylesheet"; }

	HtmlUIThemeStylesheetEditorPlugin();
};
