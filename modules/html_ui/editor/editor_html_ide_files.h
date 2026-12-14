/**************************************************************************/
/*  editor_html_ide_files.h                                               */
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

#include "../language/lang_ide_files.h"

#include "core/object/object.h"

// Keeps the files other IDEs read about the HTML UI dialect (language/lang_ide_files.h) up to date, and offers them in the Project >
// Tools menu: "Set Up HTML UI for Rider and WebStorm" and "Generate HTML UI Data for VS Code".
//
// With the project setting html_ui/editor/web_types/update_automatically on, the Web-Types file (and the VS Code data, with
// html_ui/editor/web_types/custom_data) is written again every time the project index changes, only when its text differs, so
// an IDE that watches the file reads it when something in the project's components changed and not otherwise.
class EditorHtmlIdeFiles : public Object {
	GDCLASS(EditorHtmlIdeFiles, Object);

	static inline EditorHtmlIdeFiles *singleton = nullptr;
	bool write_pending = false;

	void _index_changed();
	void _write_now();
	void _set_up_rider();
	void _generate_vscode();
	static void _report(const HtmlUI::LangIdeResult &p_result, const String &p_extra = String());

protected:
	static void _bind_methods() {}

public:
	static EditorHtmlIdeFiles *get_singleton() { return singleton; }
	static void create();
	static void destroy();

	// The options the project settings describe.
	static HtmlUI::LangIdeOptions get_options();
	// Writes what get_options() says, from the project index as it is now.
	static HtmlUI::LangIdeResult write(bool p_link_package_json = false, bool p_custom_data = false);

	~EditorHtmlIdeFiles();
};
