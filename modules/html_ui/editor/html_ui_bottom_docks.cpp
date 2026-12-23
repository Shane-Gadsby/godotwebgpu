/**************************************************************************/
/*  html_ui_bottom_docks.cpp                                              */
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

#include "html_ui_bottom_docks.h"

#include "editor/settings/editor_command_palette.h"
#include "editor/settings/editor_settings.h"
#include "editor/themes/editor_scale.h"

// The bottom panel is where Godot keeps what you read or type in at the foot of a screen (Output, Debugger, Animation). The palette is made on the
// first call of its get_singleton(), so the editor settings say whether there is an editor (a screen made in a test has none).
static void _set_up(EditorDock *p_dock, const StringName &p_title, const String &p_key, const StringName &p_icon, const String &p_shortcut_path, const StringName &p_shortcut_name) {
	p_dock->set_name(p_title);
	p_dock->set_layout_key(p_key);
	p_dock->set_icon_name(p_icon);
	p_dock->set_default_slot(EditorDock::DOCK_SLOT_BOTTOM);
	// Opened for the first time the bottom panel has no remembered height: without a minimum it would be a strip with no room for a rule.
	p_dock->set_custom_minimum_size(Size2(0, 220 * EDSCALE));
	p_dock->set_available_layouts(EditorDock::DOCK_LAYOUT_ALL);
	if (EditorSettings::get_singleton()) {
		p_dock->set_dock_shortcut(ED_SHORTCUT_AND_COMMAND(p_shortcut_path, p_shortcut_name));
	} else {
		p_dock->set_dock_shortcut(ED_SHORTCUT(p_shortcut_path, p_shortcut_name, Key::NONE));
	}
}

HtmlUISourceDock::HtmlUISourceDock() {
	_set_up(this, TTRC("HTML Source"), "HTML Source", "Script", "docks/open_html_source", TTRC("Open HTML Source Dock"));
}

HtmlUIStylesDock::HtmlUIStylesDock() {
	_set_up(this, TTRC("HTML Styles"), "HTML Styles", "StyleBoxFlat", "docks/open_html_styles", TTRC("Open HTML Styles Dock"));
}

#endif // TOOLS_ENABLED
