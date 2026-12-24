/**************************************************************************/
/*  scene_to_html.h                                                       */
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

#include "core/object/object.h"
#include "core/string/ustring.h"
#include "core/templates/list.h"
#include "core/templates/vector.h"

class Node;

// A scene of Controls (.tscn) turned into a page (.html), a style sheet (.css) and a script stub (.gd), by the rules below. The scene is
// instantiated (never added to a tree, so no script runs) and read property by property, so inherited scenes, instanced sub-scenes
// and every default come out as the engine reads them.
//
//   - Anchors and offsets: a Control whose parent is not a Container is `position: absolute` in a `position: relative` parent, with
//     `left`, `top`, `width` and `height` written as calc() of the anchor's share and the offset, so the box follows its parent as
//     it does in Godot (left = anchor_left * parent + offset_left; width = (anchor_right - anchor_left) * parent + the offsets'
//     difference). The scene's root is placed against the view the same way.
//   - Containers: Box (HBox, VBox) is a flex box with `gap` from the separation constant, size flags are `flex-grow` (the stretch
//     ratio) on the main axis and `align-self` on the other; Grid is a CSS grid whose columns that have an expanding child are `auto`
//     and the others `max-content`; Flow is a wrapping flex box; Margin and Panel containers are a one-cell grid with the margins as
//     padding; Center is a grid that centres its children at their own size; Scroll is `overflow: auto`.
//   - Nodes: Label, Button, LinkButton, CheckBox, CheckButton, LineEdit, TextEdit, SpinBox, OptionButton, sliders, ProgressBar,
//     TextureRect, ColorRect, separators, RichTextLabel (BBCode to HTML) and plain Controls. A node with no mapping becomes a
//     commented placeholder box with its children inside, and is listed in Result::unsupported, never dropped silently.
//   - The Theme: the items of the scene's theme (the root's `theme`), the project theme and Godot's default theme that the used node
//     types read are copied into one Theme and written by ThemeToStylesheet; each theme type `T` becomes the class `.T` (so
//     `Button` rules style `<button class="Button">`, and `LineEdit` rules the `<input class="LineEdit">`), a type variation a
//     second class, and the theme overrides of one node a variation of its own.
//   - Signals: a connection in the scene becomes an `on:` handler (pressed to click, toggled and text_changed to change and input,
//     mouse_entered to mouseenter, ...) on the element and a method stub in the script. The ones with no event are listed.
//
// What it does not do yet is in Result::unsupported (per node) and in webgpu_notes/pending/663.md (per feature).

class HtmlSceneConverter : public Object {
	GDCLASS(HtmlSceneConverter, Object);

public:
	struct Options {
		// The files' base name; "" for the scene's own.
		String name;
		// Write the theme sheet (<name>_theme.css) and link it.
		bool include_theme = true;
		// Read Godot's default theme for the types the scene uses, when the scene's own theme and the project's do not have an item.
		bool default_theme = true;
		// Write <name>.gd.
		bool script_stub = true;
	};

	struct Note {
		String node; // The node's path in the scene, "" when the note is about the scene.
		String text;
	};

	struct Result {
		Error error = OK;
		String html_path;
		String css_path;
		String script_path;
		String theme_path;
		// The texts that were written.
		String html;
		String css;
		String script;
		// Every file written, the resources of the theme sheet included.
		Vector<String> files;
		// Nodes, properties, signals and values that have no equivalent yet, each with the reason. The page has a comment at each node.
		Vector<Note> unsupported;
		// What was mapped by a rule that is worth a look (an approximation).
		Vector<Note> notes;
		int node_count = 0; // Nodes in the scene.
		int mapped_count = 0; // Nodes that became an element of their own kind.

		String summary() const;
	};

	// Reads p_scene (a .tscn or .scn) and writes <name>.html, <name>.css, <name>.gd and <name>_theme.css into p_folder.
	static Result convert(const String &p_scene, const String &p_folder, const Options &p_options);
	static Result convert(const String &p_scene, const String &p_folder);

	// BBCode as the HTML a RichTextLabel's text becomes (what `convert` uses). p_unsupported gets the tags it cannot map.
	static String bbcode_to_html(const String &p_bbcode, Vector<String> *r_unsupported = nullptr);

	// The command line: `--scene-to-html <scene.tscn> <output folder>` converts a scene and prints what could not be mapped. Returns the
	// exit code.
	static int run_cli(const List<String> &p_args);
	static const char *get_cli_help();

protected:
	static void _bind_methods();

private:
	static Dictionary _convert_scene_bind(const String &p_scene, const String &p_folder, const Dictionary &p_options);
	static String _bbcode_to_html_bind(const String &p_bbcode);
};
