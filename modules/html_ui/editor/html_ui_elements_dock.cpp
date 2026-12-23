/**************************************************************************/
/*  html_ui_elements_dock.cpp                                             */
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

#ifdef TOOLS_ENABLED

#include "html_ui_elements_dock.h"

#include "editor/settings/editor_command_palette.h"
#include "editor/settings/editor_settings.h"

HtmlUIElementsDock::HtmlUIElementsDock() {
	set_name(TTRC("HTML"));
	set_layout_key("HTML Elements");
	set_icon_name("Control");
	// Below Scene, with FileSystem (the lower left slot). The editor's layout file keeps the slot, whether it is open or floating, and the
	// order of the tabs, so a slot the user chose wins over this default.
	set_default_slot(EditorDock::DOCK_SLOT_LEFT_BR);
	// The palette is made on the first call of its get_singleton(), so the editor settings say whether there is an editor (a screen made in
	// a test has none, and must not make a palette).
	if (EditorSettings::get_singleton()) {
		set_dock_shortcut(ED_SHORTCUT_AND_COMMAND("docks/open_html_elements", TTRC("Open HTML Elements Dock")));
	} else {
		set_dock_shortcut(ED_SHORTCUT("docks/open_html_elements", TTRC("Open HTML Elements Dock"), Key::NONE));
	}
}

#endif // TOOLS_ENABLED
