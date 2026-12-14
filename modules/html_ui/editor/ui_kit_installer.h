/**************************************************************************/
/*  ui_kit_installer.h                                                    */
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

#include "core/string/ustring.h"
#include "core/templates/vector.h"

// Project > Tools > Add UI Kit: copies the UI kit (kits/game_ui/ui_kit, embedded in the editor by ui_kit_gen.py) into a project folder.
// The install itself is a static function with no UI so a test can run it.

namespace HtmlUI {

struct UiKitInstallResult {
	Vector<String> written;
	Vector<String> skipped; // already there and not replaced
	String error;
};

class UiKitInstaller {
public:
	static const char *STYLES[];
	static int get_style_count();

	// Names of the kit's files, relative to its folder ("kit.gd", "styles/clean.css", ...).
	static Vector<String> get_file_list();
	static bool get_file(const String &p_path, Vector<uint8_t> &r_data);

	// Writes the kit into p_folder (a res:// path, created when missing). tokens.css becomes a copy of styles/<p_style>.css (p_style "" or
	// "clean" keeps the default), theme.tres is rewritten to name the folder it landed in. A file that exists stays unless p_overwrite
	// (tokens.css, the one a game edits, is the only one never replaced without it). With p_set_theme the project's gui/theme/custom is
	// set to the kit's theme.tres when the project has none.
	static UiKitInstallResult install(const String &p_folder, const String &p_style, bool p_overwrite, bool p_set_theme);

	// The dialog: Project > Tools > Add UI Kit...
	static void show_dialog();
};

} // namespace HtmlUI
