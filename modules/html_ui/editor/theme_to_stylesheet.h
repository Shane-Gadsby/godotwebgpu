/**************************************************************************/
/*  theme_to_stylesheet.h                                                 */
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
#include "core/templates/list.h"
#include "core/templates/vector.h"
#include "scene/resources/theme.h"

// The inverse of theme_stylesheet.h: a Theme written out as a style sheet that Theme.stylesheet reads back into the same items.
//
// The sheet is made in three steps. Every item is turned into declarations with the rules theme_stylesheet.h documents
// (a colour is `color`, a StyleBoxFlat is background, border, radius, padding and shadow, a constant, icon or sound is a custom
// property, a font is `font-family` and the rest), written the way a person would: one rule per type and state, grouped by type,
// repeated colours as variables in :root, a declaration left out where the cascade already gives it. Then the real importer reads
// the sheet back and the result is compared with the theme item for item. A type whose items do not come back the same is written
// again, in a plainer form that cannot go wrong (every state in full, then one `Type[item="name"]` rule per item, then every
// StyleBox as a resource beside the sheet), until it does or until nothing plainer is left. What still differs is listed in the
// result with the reason, never dropped silently.
//
// Resources that are not files of their own (a StyleBox of another class, an embedded font, a built-in icon) are saved beside the
// sheet in `<name>_assets/` and named by url(); a resource that already is a file is named by its path.

namespace HtmlUI {

class ThemeToStylesheet {
public:
	struct Note {
		String theme_type;
		String item; // "" for something that is not an item (the default font, a variation).
		String text;
	};

	struct Options {
		// Repeated colours become variables in :root.
		bool pull_variables = true;
		// The first comment of the sheet; "" for the default one.
		String title;
		// The sheet laid out by the language service's formatter (the editor's Reformat Code, under the project's .editorconfig).
		bool format = true;
	};

	struct Result {
		Error error = OK;
		String css;
		// The files written beside the sheet (resources, not the sheet itself).
		Vector<String> files;
		// Items that do not come back as they went in, each with the reason. Empty when the round trip is exact.
		Vector<Note> unsupported;
		// What was done differently from the plain mapping and still comes back equal (a StyleBox saved as a resource, ...).
		Vector<Note> notes;
		int item_count = 0; // Items in the theme.
		int exact_count = 0; // Items the importer gave back equal.
		int rule_count = 0;
		// Why each type was written in a plainer form than the first, one line per step.
		Vector<String> log;

		String summary() const;
	};

	// Writes `p_css_path` (a .css file) and the resources it needs beside it, and checks the round trip with the importer. The
	// folder of the sheet must exist or be makeable.
	static Result convert(const Ref<Theme> &p_theme, const String &p_css_path, const Options &p_options);
	static Result convert(const Ref<Theme> &p_theme, const String &p_css_path);

	// The theme made of the sheet: what the round trip compares with.
	static Ref<Theme> import_sheet(const String &p_css_path);

	// Equality the round trip is held to. Colours within 1e-5, StyleBoxes by their effective margins and properties, resources
	// that are files by path and the others by their properties, textures by their pixels.
	static bool items_equal(Theme::DataType p_kind, const Variant &p_a, const Variant &p_b, String &r_why);
	// The command line: `--theme-to-css <theme.tres | default> <out.css>` writes the sheet of a Theme resource (or of Godot's
	// default theme, as a starter) and its resources beside it, and prints what could not come back. Returns the exit code.
	static int run_cli(const List<String> &p_args);
	static const char *get_cli_help();

	// Every difference between two themes' own items, variations and defaults, one line each; empty when they are the same.
	static Vector<String> compare_themes(const Ref<Theme> &p_a, const Ref<Theme> &p_b);
};

} // namespace HtmlUI
