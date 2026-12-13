/**************************************************************************/
/*  stylesheet_variables.h                                                */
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

#include "../css/css_types.h"
#include "cow_sharded_map.h"

#include "core/math/color.h"
#include "core/string/ustring.h"
#include "core/templates/hash_map.h"
#include "core/templates/hash_set.h"
#include "core/templates/vector.h"

// The custom properties (`--name: value`) of a project's style sheets, and which of them are colours: what the colour picker's
// "Stylesheet variables" section lists (editor/stylesheet_colors) and what a Theme linked to a style sheet reads.
//
// Pure: nothing here touches the disk, the editor or a node, so it runs on any thread. A file is scanned on its own
// (StylesheetVariables::scan_text), and the scans are put into an index, which resolves var() chains across files.
//
//   - A `.css` file is one style sheet, an `.html`/`.htm` file has one per <style> element; lines are those of the file.
//   - Every declaration of a custom property is listed, `.dark { --bg: #111 }` after `:root { --bg: #fff }` included, with the
//     selector of its rule.
//   - A value is a colour when, with var() substituted, it is one <color> (named, hex, rgb(), hsl(), oklch(), color-mix(),
//     relative colours, light-dark() as the light scheme ...: what HtmlView computes) that does not depend on currentcolor.
//     A var() with no value and no fallback, a cycle (every member of it is invalid, as in CSS), and any other value are not.
//   - var(--x) looks --x up in the same rule, then in the root rules (:root, html, *, body) of the same file, then of the other
//     files (the last one in path order wins), then in any rule of the same file, then of any file, and last the `initial-value`
//     of an `@property --x` rule (same file first): a declaration anywhere beats the registered default.

namespace HtmlUI {

struct StylesheetVariable {
	String name; // "--brand", as written.
	String file; // The path the scan was given.
	int line = 1; // 1-based, in the file.
	int column = 1;
	int offset = 0; // Code point offset in the file of the declaration's start.
	int end_offset = 0; // ... and of its end (after the `;` when there is one).
	String selector; // The rule's selector text, "" when unknown.
	bool root_scope = false; // The selector is :root, html, * or body.
	int rule = 0; // Shared by the declarations of one rule of the file.
	String value_text; // As written, without `!important`.
	CssTokenList tokens;
	// The `initial-value` of an `@property --name` rule (selector "@property --name"): what the variable is when nothing declares it, so a
	// lookup takes any other declaration of the name before it.
	bool initial_value = false;

	// Set by StylesheetVariableIndex::resolve():
	bool is_color = false;
	Color color; // sRGB, straight alpha.
	String problem; // Why it is not a colour: "cycle", "unresolved var()", "not a colour", "depends on currentcolor".
};

// An @font-face rule: the family it defines and the first url() of its src, resolved against the file. What a font picker lists
// next to the variables whose value is a list of families.
struct StylesheetFontFace {
	String family;
	String file; // The path the scan was given.
	String url; // "" when the rule names no url (local() only).
	int weight = 400; // The first number of font-weight, 400 without one.
	bool italic = false;
	int line = 1; // 1-based, in the file.
	int column = 1;
};

struct StylesheetFileScan {
	String path;
	Vector<StylesheetVariable> variables; // In file order.
	Vector<StylesheetFontFace> font_faces; // In file order.
};

class StylesheetVariables {
public:
	// `.css`, `.html` and `.htm`.
	static bool is_stylesheet_path(const String &p_path);
	static bool is_html_path(const String &p_path);

	// The custom properties of the style sheet(s) in the text: p_path decides how it is read (an html path scans its <style> elements).
	static StylesheetFileScan scan_text(const String &p_text, const String &p_path);
	// The same from sheets that are parsed already (the language service parses each once): p_file_text is the whole file (its lines are
	// the file's lines), each sheet starts at `base` in it. A sheet's rules are numbered in the order given, as scan_text() does.
	struct ParsedSheet {
		const CssStyleSheetData *sheet = nullptr;
		int base = 0;
	};
	static StylesheetFileScan scan_parsed(const String &p_file_text, const String &p_path, const Vector<ParsedSheet> &p_sheets);
	// The @font-face rules of one parsed sheet (what a Theme's sheet is asked for when a linked font is built). p_path resolves
	// relative urls and is the file recorded in each face; lines count in the sheet's own source.
	static void scan_font_faces(const CssStyleSheetData &p_sheet, const String &p_path, Vector<StylesheetFontFace> &r_faces);

	// Whether tokens (var() already substituted) are one colour.
	static bool parse_color(const CssTokenList &p_tokens, Color &r_color);
	static bool parse_color_text(const String &p_text, Color &r_color);
	// A colour as CSS text (#rrggbb, or #rrggbbaa with alpha): what is written where a variable is not used.
	static String color_to_css(const Color &p_color);
};

class StylesheetVariableIndex {
	Vector<StylesheetFileScan> files; // Sorted by path.
	// What resolve() made: per file and variable, the value with var() substituted (empty when invalid).
	Vector<Vector<CssTokenList>> resolved_tokens;
	Vector<Vector<uint8_t>> resolved_ok;

	int _find_file(const String &p_path) const;
	struct VarRef {
		int file = -1;
		int variable = -1;
	};
	// Every declaration of a name, in file and file order: what a var() reads to find its declarations without reading every variable of
	// the project (a project of thousands of tokens re-resolved for each edit was quadratic). Kept in step with the files by set_file()
	// when a file is replaced in place and made again by resolve() when files come or go; _lookup() reads the files themselves while it
	// is not valid. Sharded and copy on write: a copy of the index (one per change of the project) shares the shards it does not change.
	CowShardedMap<String, Vector<VarRef>> by_name;
	bool by_name_valid = false;
	// The files and the resolved_* tables agree (a full resolve() has been made and no file has come or gone since): what lets a file
	// that is replaced in place be patched instead of every variable resolved again.
	bool resolved_valid = false;
	// Names declared differently by a file replaced in place since the last resolve(); resolve() makes these declarations again, and every
	// variable that reads one of them, and no other.
	HashSet<String> pending_names;
	bool _replace_file(int p_index, const StylesheetFileScan &p_scan);
	void _rewrite_by_name(const String &p_name, int p_file, const Vector<int> &p_new_indices);
	VarRef _lookup(const String &p_name, int p_from_file, int p_from_rule) const;

	friend class IndexResolver;

public:
	void clear();
	// Adds the scan, or replaces the scan of the same path. The index needs resolve() before it is read. Replacing a file that is
	// already in the index keeps the resolved state of every declaration the new scan did not change (see resolve()).
	void set_file(const StylesheetFileScan &p_scan);
	void remove_file(const String &p_path);
	bool has_file(const String &p_path) const { return _find_file(p_path) >= 0; }
	Vector<String> get_paths() const;

	// Fills is_color, color and problem of every variable. After files were replaced in place (the usual edit) only the declarations
	// that changed and the variables that read them, directly or through other variables, are resolved again, and the result is the
	// one a resolve() of every variable would give; after a file was added or removed, every variable is.
	void resolve();

	const Vector<StylesheetFileScan> &get_files() const { return files; }
	int get_variable_count() const;
	// Every variable that is a colour, files in path order and variables in file order.
	Vector<StylesheetVariable> get_color_variables() const;
	// Every @font-face of every file, in path order.
	Vector<StylesheetFontFace> get_font_faces() const;

	// What var(--name) means to a rule of the file (p_from_file "" for none, the root rules first): the colour, or the tokens of
	// any value (a length, a font) with var() substituted. False when there is no such variable or it is invalid.
	bool resolve_color(const String &p_name, const String &p_from_file, Color &r_color) const;
	bool resolve_tokens(const String &p_name, const String &p_from_file, CssTokenList &r_tokens) const;
	// A value written in a file (a declaration of its own, not one the index holds) with its var() references substituted. False
	// when a reference has no value and no fallback.
	// p_from_rule (the rule's number in the file, as the scan numbered it; -1 for none) makes a custom property of the same rule win, as in a
	// cascade where the element's own rule declares it.
	bool substitute(const CssTokenList &p_tokens, const String &p_from_file, CssTokenList &r_tokens, int p_from_rule = -1) const;
	// The declaration var(--name) reads, null when there is none.
	const StylesheetVariable *find_variable(const String &p_name, const String &p_from_file) const;
};

} // namespace HtmlUI
