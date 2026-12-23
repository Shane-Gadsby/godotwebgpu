/**************************************************************************/
/*  dialogue_import.h                                                     */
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

#include "dialogue_resource.h"

#include "core/object/ref_counted.h"
#include "core/templates/list.h"

// Importers for other dialogue tools (task 766): Dialogic timelines (.dtl), Yarn Spinner scripts (.yarn), Ink stories (.ink) and an
// articy:draft JSON export. Each one reads the other tool's text and builds a `.talk` conversation through DialogueResource's edit
// methods, so the file it writes is whatever the writer writes (and reads back the same). Line IDs the source has are kept (Yarn `#line:`,
// a Dialogic `#id:`, an articy object ID); conditions and variables become Godot Expressions.
//
// What cannot be converted is never dropped quietly. Every importer returns a report: one Item for each thing it changed, guessed or left
// for a person, with the file and line it came from, what it was, and what to do about it. Items are `error` (the result is not a valid
// file), `warning` (the meaning may differ, or the game must provide something) or `info` (converted, and worth knowing).
//
// Entry points: Project > Dialogue screen > Node > Import dialogue..., `godot --headless --dialogue-import <format> <in> <out>`, and the
// static methods below (which the script API has too).
class DialogueImporter : public RefCounted {
	GDCLASS(DialogueImporter, RefCounted);

protected:
	static void _bind_methods();

public:
	struct Item {
		String file; // the source file (or its name)
		int line = 0; // 1-based line in the source; 0 when it is not at a place
		String severity; // "error", "warning" or "info"
		String code; // for example `dialogic.unknown_event`
		String what; // what it was and what became of it
		String todo; // what a person should do about it

		Dictionary to_dictionary() const;
		String to_string() const; // `file:line: severity: what. What to do: todo [code]`
	};

	// The formats: `dialogic`, `yarn`, `ink`, `articy`.
	static Vector<String> get_format_names();
	// The format a file's extension says (`.dtl`, `.yarn`, `.ink`, `.json`), or an empty string.
	static String format_for_path(const String &p_path);
	// Converts p_source. r_resource is a resource with the converted file (its source is the `.talk` text). Returns ERR_PARSE_ERROR when the
	// source could not be read at all or the result has an `error` item, ERR_INVALID_PARAMETER for an unknown format, OK otherwise. The
	// report is filled either way.
	static Error convert_text(const String &p_format, const String &p_source, const Dictionary &p_options, Ref<DialogueResource> &r_resource, Vector<Item> &r_items);
	// Reads p_in, converts and writes p_out (when it is not empty and the result is not an error). A folder as p_in converts every file of
	// the format in it (and below) into the folder p_out, named after each one.
	static Error convert_path(const String &p_format, const String &p_in, const String &p_out, const Dictionary &p_options, Vector<Item> &r_items, PackedStringArray *r_written = nullptr);
	static String format_items(const Vector<Item> &p_items, bool p_with_info = true);
	static int count_severity(const Vector<Item> &p_items, const String &p_severity);

	// The script API.
	static PackedStringArray get_formats();
	static String get_format_for_path(const String &p_path);
	static Dictionary convert(const String &p_format, const String &p_source, const Dictionary &p_options = Dictionary());
	static Dictionary convert_file(const String &p_format, const String &p_in, const String &p_out = String(), const Dictionary &p_options = Dictionary());
	static String format_report(const Array &p_report, bool p_with_info = true);

	// --dialogue-import <format> <in> <out>: returns the process exit code.
	static int run(const List<String> &p_args);
	static const char *get_help();
};
