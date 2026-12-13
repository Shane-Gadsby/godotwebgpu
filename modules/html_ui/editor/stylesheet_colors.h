/**************************************************************************/
/*  stylesheet_colors.h                                                   */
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

#include "../language/project_index.h"

#include "core/object/object.h"
#include "scene/gui/named_color_source.h"

class EditorHtmlLanguage;

// The colour variables of the project's style sheets, as the "Stylesheet variables" section of every ColorPicker in the editor
// (registered as a global NamedColorSource), and the project-wide variable index other editor features read (a Theme linked to a
// style sheet, the Styles pane's colour swatches, the code editor's swatches).
//
// It owns no scan. The variables are the ones EditorHtmlLanguage's project index holds (language/project_index.h,
// ProjectIndexSnapshot::get_variable_index()): that service reads every .css and .html file on a worker thread, once per
// modification time, patches the index file by file, and takes an unsaved script editor buffer as it is typed (update_buffer()),
// so a variable shows up here as soon as it is written. This class listens to the service's `index_changed`, turns the snapshot's
// variables into the picker's groups, and says `changed` only when the groups differ.
class EditorStylesheetColors : public NamedColorSource {
	GDCLASS(EditorStylesheetColors, NamedColorSource);

	static inline EditorStylesheetColors *singleton = nullptr;

	ObjectID language_id;
	Ref<HtmlUI::ProjectIndexSnapshot> snapshot; // Held, so get_index() stays valid until the next change.
	TypedArray<Dictionary> groups;
	uint32_t variables_signature = 0; // Of every variable and @font-face of the index, whatever its kind: `variables_changed` follows it.

	void _index_changed();
	void _rebuild_groups();
	EditorHtmlLanguage *_get_language() const;

protected:
	static void _bind_methods();

public:
	static EditorStylesheetColors *get_singleton() { return singleton; }
	// Registers the source with every ColorPicker (and starts the language service it reads, when it is not running). Safe to call twice.
	static void create();
	static void destroy();

	// Reads from this service instead of the editor's one (the singleton by default): for tests, which run one of their own.
	void set_language(EditorHtmlLanguage *p_language);
	// Asks for a scan of the project's files; the answer arrives with `changed`.
	void refresh();
	// Scans the given files now, on the calling thread, and publishes the result: for tests and tools that know the files.
	void scan_files_now(const Vector<String> &p_paths);
	// The same on the worker thread; the result arrives with `changed`.
	void scan_files_async(const Vector<String> &p_paths);
	// True while a scan is running.
	bool is_scanning() const;

	// The variables as of the last index change, var() chains resolved: what other editor features read.
	const HtmlUI::StylesheetVariableIndex &get_index() const;
	// A CSS value written in a file (`#fff`, `var(--brand)`, `color-mix(in srgb, var(--a), red)`) as a colour, with the project's
	// variables substituted. Works without a singleton (then without variables).
	static bool value_to_color(const String &p_value, const String &p_file, Color &r_color);
	// The text a picker writes where the value was a colour: `var(--name)` for a named pick, else a hex colour.
	static String color_to_text(const Color &p_color);
	// The colour a declaration's value shows a swatch for: the whole value when it is one colour (value_to_color), else the first colour
	// inside it (a shorthand's `1px solid var(--brand)`, a shadow's colour, a gradient's first stop). r_begin and r_end are its range in
	// p_value, in code points.
	static bool find_color_in_value(const String &p_property, const String &p_value, const String &p_file, Color &r_color, int &r_begin, int &r_end);
	// Every colour of a declaration's value, left to right, as DevTools shows one swatch for each (a shadow list, a gradient's stops, a
	// border's colour). One entry for a value that is a colour altogether; none for a value with no colour. At most p_max.
	struct ValueColor {
		Color color;
		int begin = 0;
		int end = 0;
	};
	static Vector<ValueColor> find_colors_in_value(const String &p_property, const String &p_value, const String &p_file, int p_max = 8);
	// p_value with the colour at [p_begin, p_end) replaced by a pick: `var(p_variable)` for a stylesheet variable, otherwise p_color
	// written in the notation the old text had (a name stays a name, rgb() stays rgb(), the hex case and length stay).
	static String write_color_in_value(const String &p_value, int p_begin, int p_end, const Color &p_color, const String &p_variable);

	virtual String get_title() const override;
	virtual TypedArray<Dictionary> get_groups() const override;
	virtual void perform_action(const Dictionary &p_entry, const String &p_action) override;

	EditorStylesheetColors();
	~EditorStylesheetColors();
};
