/**************************************************************************/
/*  lang_structure.h                                                      */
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

#include "lang_types.h"

#include "core/templates/vector.h"

// The structure of a file for the editor (task 285): the outline panel, the breadcrumbs under the code, and go to symbol. All of it
// reads what the language service already made (LangDocument::get_outline(), the project index's symbols), so none of it parses
// again, and it is pure so the unit tests drive it without a window. Offsets are code points, as everywhere in language/.

namespace HtmlUI {

class LangDocument;
class ProjectIndexSnapshot;

// ---- The outline of one file ----

// The deepest outline item whose range holds the offset (a caret between two characters belongs to the item it follows when no item
// holds the character after it), -1 for none. p_skip_declarations leaves out the custom properties of a rule and the members of a
// script: they are what you step over to a rule, not a place to be "in". A linear scan: cheaper than building an index for one caret.
int lang_outline_innermost(const Vector<LangOutlineItem> &p_outline, int p_offset, bool p_skip_declarations = false);

// The item and its ancestors, outermost first.
Vector<int> lang_outline_chain(const Vector<LangOutlineItem> &p_outline, int p_item);

// The breadcrumb trail at an offset: the chain of the innermost item, declarations left out (`html > body > div.card > p`, or
// `.card > &:hover > @media (min-width: 600px)`). Empty outside every item.
Vector<int> lang_breadcrumb_items(const Vector<LangOutlineItem> &p_outline, int p_offset);

// One crumb's text: white space collapsed, and cut to p_max_chars with an ellipsis (a long class list or media query).
String lang_crumb_text(const LangOutlineItem &p_item, int p_max_chars = 28);

// ---- The outline panel ----

struct LangOutlineRow {
	int item = 0; // Index into the outline.
	int depth = 0; // 0 for a root; a row's parent is the nearest earlier row with a smaller depth.
	bool matched = true; // false: shown only because a descendant matched the filter.
};

// The rows to show, in outline order. An empty filter is every item; otherwise the items the filter matches (lang_fuzzy_match on the
// item's name) and their ancestors, which are marked as not matched.
Vector<LangOutlineRow> lang_outline_rows(const Vector<LangOutlineItem> &p_outline, const String &p_filter);

// A hash of what the outline panel shows (kind, name and nesting of every item, not where they are): equal for two outlines means
// the panel needs no rebuild, only that its entries point at the new document.
uint32_t lang_outline_signature(const Vector<LangOutlineItem> &p_outline);

// ---- Fuzzy matching, shared by the filter and go to symbol ----

// Whether every character of p_query (white space ignored) occurs in p_text in order, case-insensitively. r_score: higher is better
// (a prefix, a start of a word and runs of characters score; a long text scores less); r_positions: the matched character indices
// of the best match.
bool lang_fuzzy_match(const String &p_query, const String &p_text, int *r_score = nullptr, Vector<int> *r_positions = nullptr);

// ---- Go to symbol ----

enum LangGotoKind : uint8_t {
	GOTO_CLASS,
	GOTO_ID,
	GOTO_CUSTOM_PROPERTY,
	GOTO_KEYFRAMES,
	GOTO_FONT_FAMILY,
	GOTO_COMPONENT,
	GOTO_HANDLER,
	GOTO_MEMBER,
	GOTO_RULE, // a style rule: its selector
	GOTO_AT_RULE, // @media, @layer, @supports ...
	GOTO_FILE, // an .html, .htm or .css file (go to file)
	GOTO_KIND_COUNT,
};

const char *lang_goto_kind_name(LangGotoKind p_kind); // "class", "id", "custom property", ...

struct LangGotoEntry {
	LangGotoKind kind = GOTO_CLASS;
	String display; // What is listed and matched: ".card", "#hero", "--brand", "spin", "inventory-slot", ".card:hover".
	String name; // The symbol's own name (no dot or hash); the rule's selector for a rule.
	String file;
	int line = 1; // 1-based.
	int column = 1;
	LangRange range; // What to select there (the name; the selector of a rule).
	int declarations = 0;
	int usages = 0;
	String detail; // A rule's selector, a custom property's value, a handler's parameters.
};

// Every place a project's names are declared: one entry per class, id, custom property, keyframes, font family, component, handler
// and script member (its first declaration), and one per style rule and at-rule of every .html and .css file. Sorted by kind, then name.
Vector<LangGotoEntry> lang_collect_goto_entries(const ProjectIndexSnapshot &p_snapshot);

// Every .html, .htm and .css file the index holds, by path without `res://` (the editor's Quick Open lists a file only when it has a
// UID, which these text files do not), sorted by path.
Vector<LangGotoEntry> lang_collect_file_entries(const ProjectIndexSnapshot &p_snapshot);

// The entries the query matches, best first (score, then kind, then the shorter name), at most p_max_results. An empty query is the
// first p_max_results entries in their own order.
Vector<int> lang_goto_search(const Vector<LangGotoEntry> &p_entries, const String &p_query, int p_max_results, Vector<Vector<int>> *r_positions = nullptr);

} // namespace HtmlUI
