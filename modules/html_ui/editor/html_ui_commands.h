/**************************************************************************/
/*  html_ui_commands.h                                                    */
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

#ifdef TOOLS_ENABLED

#include "core/input/input_event.h"
#include "core/input/shortcut.h"
#include "core/string/ustring.h"
#include "core/templates/vector.h"
#include "core/variant/callable.h"

class EditorCommandPalette;
class HtmlUIEditor;
class PopupMenu;

namespace HtmlUI {

// One action of the UI screen (task 729, part A1 of the editor redesign). Every button, tool, tab, outline action and Source command of
// the screen is one of these, declared once in HtmlUIEditor::build_commands(). The shortcut (Editor Settings > Shortcuts, under "HTML
// UI"), the command palette entry, the key the screen listens for, the right-click menus and the tooltips are all made from it, so none
// of them can be forgotten and the key shown is the key that works. A later part of the redesign (a dock, the inspector, the styles
// pane) adds its actions to that one function and reads them from here.
struct EditorCommand {
	// Where the key works. Two commands with the same default key must not share a context, and neither may a command and one of Godot's
	// own shortcuts that works in the same place (HtmlUICommands::find_conflicts()).
	enum Context {
		SCREEN = 1, // Anywhere on the UI screen, unless a text field takes the key.
		CANVAS = 2, // The page, while the designer has it.
		TREE = 4, // The element tree.
		SOURCE = 8, // The Source view (and the script editor's text of an .html or .css file): the code editor handles the key.
		GLOBAL = 16, // Anywhere in the editor: another listener handles the key.
	};
	// The right-click menus a command is in.
	enum Menu {
		PAGE_MENU = 1,
		TREE_MENU = 2,
		ADD_MENU = 4, // The one list "Add Element Inside Selection..." asks the tag from (flat, not under a submenu).
	};
	typedef void (*Run)(HtmlUIEditor *p_editor, int p_arg);
	// The reason the command cannot run now (a sentence that says what to do), or an empty string.
	typedef String (*Unavailable)(const HtmlUIEditor *p_editor, int p_arg);

	String id; // "html_ui/delete_element": the shortcut's path in Editor Settings and the palette entry's key.
	String name; // Plain words, as the palette, the menus and the shortcuts list show them.
	String group; // Menu section, in the order commands are declared.
	String submenu; // A right-click menu puts the command under this entry, when set.
	String menu_label; // What a right-click menu says, when it is shorter than the name (a menu has the submenu's name around it).
	String shortcut_path; // Another editor's shortcut this command reuses (the script editor's), when set: nothing is registered for it.
	// Shortcuts of Godot (comma separated paths) whose key this command deliberately takes in .html and .css text, which the Source view
	// handles before them (the keys follow JetBrains). Not reported as clashes; reported when one no longer shares the key.
	String shadows;
	int keys[2] = { 0, 0 }; // Default keys (Key with modifier masks), 0 for none.
	int contexts = SCREEN;
	int menus = 0;
	int arg = 0; // Handed to run and unavailable: which tab, device, element or direction.
	// Only in a menu: no shortcut in Editor Settings and no command palette entry, so twelve near-identical rows ("Add div Inside
	// Selection", ...) do not fill those lists. One command that asks (add_element) is their way in.
	bool menu_only = false;
	Run run = nullptr;
	Unavailable unavailable = nullptr;
};

// One of Godot's own shortcuts, or any other listener, as find_conflicts() compares it.
struct CommandRival {
	String path;
	int contexts = EditorCommand::GLOBAL;
	Vector<int> keys; // Key with modifiers, as InputEventKey::get_keycode_with_modifiers().
};

class HtmlUICommands {
public:
	// The list. Built once, by HtmlUIEditor::build_commands().
	static const Vector<EditorCommand> &all();
	static int find(const String &p_id);
	static void free_list();

	// The shortcuts and the palette entries, once, when the editor starts.
	static void register_with_editor();
	// The palette entries alone (a palette of the caller's, for the tests).
	static void add_to_palette(EditorCommandPalette *p_palette);
	// What goes into the palette for each command (the palette itself is built by the editor, so a test reads the entries here).
	struct PaletteEntry {
		String name;
		String key;
		Callable run;
		Ref<Shortcut> shortcut;
	};
	static Vector<PaletteEntry> palette_entries();

	// The shortcut of a command: the editor's (so a key the user rebinds counts), or one made from the defaults when there is no
	// editor settings (the doctests).
	static Ref<Shortcut> get_shortcut(int p_index);
	// The keys of a command's default as InputEventKey::get_keycode_with_modifiers() values.
	static Vector<int> get_default_keys(int p_index);
	// The shortcut's key as text for a tooltip: "Show or hide the Source (Ctrl+Alt+S)".
	static String with_key(const String &p_text, int p_index);

	// The reason a command cannot run now, an empty string when it can.
	static String unavailable(const HtmlUIEditor *p_editor, int p_index);
	// Runs a command. When it cannot run the reason goes to the screen's status line and false comes back.
	static bool run(HtmlUIEditor *p_editor, int p_index);
	// A key pressed where p_context is true: runs the first available command of that context whose shortcut matches. True when one ran.
	static bool dispatch(HtmlUIEditor *p_editor, const Ref<InputEvent> &p_event, int p_context);
	// The items of a right-click menu, from the same list: unavailable ones are shown grey with the reason as their tooltip.
	// p_pressed is called with the command's index when an item is chosen.
	static void fill_menu(PopupMenu *p_menu, const HtmlUIEditor *p_editor, int p_menu_flag, const Callable &p_pressed);

	// Pairs of commands with the same default key in the same context, and commands that take a key one of p_rivals takes in the same
	// context. One line each, empty when there are none. The second form checks the list it is given.
	static Vector<String> find_conflicts(const Vector<CommandRival> &p_rivals);
	static Vector<String> find_conflicts(const Vector<EditorCommand> &p_commands, const Vector<CommandRival> &p_rivals);
	// Godot's own shortcuts (and the other listeners the editor settings know), for find_conflicts(). Empty without editor settings.
	static Vector<CommandRival> collect_rivals();
	// The contexts a Godot shortcut path works in: editor/ and the docks everywhere, script_text_editor/ in the Source view, the rest
	// (scene tree, 2D editor, ...) in places the UI screen does not share, which is 0.
	static int context_of_path(const String &p_path);
};

} // namespace HtmlUI

#endif // TOOLS_ENABLED
