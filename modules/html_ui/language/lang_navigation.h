/**************************************************************************/
/*  lang_navigation.h                                                     */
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

#include "project_index.h"

namespace HtmlUI {

// Go to declaration, find usages and rename (task 281): the pure part, on the language service's snapshot. The editor side
// (editor/html_code_navigation.*) only turns a caret into a LangTarget, shows what these functions return and writes the edits.

// What the caret is on and can be navigated: a class, id, custom property, keyframes name, font family, component tag, slot, handler,
// model name or path.
struct LangTarget {
	bool valid = false;
	LangSymbol symbol; // The symbol under the caret.
	LangSymbolKind kind = SYMBOL_CLASS; // The kind its declarations are filed under (a model name is a script member).
	String name;
	String path; // The document the caret is in.

	bool is_declaration() const { return valid && symbol.role == ROLE_DECLARATION; }
};

// The target at an offset of a document; invalid (and not an error) when the caret is on nothing that has a declaration or usages.
LangTarget lang_find_target(const LangDocument &p_doc, int p_offset);

// Where something is: a declaration to go to, or a usage to list.
struct LangPlace {
	String file;
	LangRange range; // The name's characters (empty for a whole file, as a component's declaration is).
	int line = 1; // 1-based
	int column = 0; // 0-based, in code points
	int end_column = 0;
	String line_text; // The line it is on, as it is written.
	String detail; // A declaration's rule selector or value, a usage's attribute, property or calling function.
	LangSymbolRole role = ROLE_USAGE;
	LangSymbolSite site = SITE_NONE;
	bool whole_file = false; // The place is the file (a component, a path): open it at the top.
};

// Where the target is declared, the declaration the caret is on left out. Several for a class declared by several rules or a custom
// property set in several places (the editor offers a chooser). A path resolves to its file; a component to its template.
Vector<LangPlace> lang_find_declarations(const ProjectIndexSnapshot &p_snapshot, const LangTarget &p_target);

// Every declaration and use of a name across the project's files (HTML, CSS, scripts' strings, scenes), sorted by file then position.
Vector<LangPlace> lang_find_usages(const ProjectIndexSnapshot &p_snapshot, LangSymbolKind p_kind, const String &p_name);
// The files that name a file by a path (a link, an @import, a url(), an ext_resource), however each spells it.
Vector<LangPlace> lang_find_path_usages(const ProjectIndexSnapshot &p_snapshot, const String &p_resolved_path);
// A path as a document writes it, made absolute against the document's folder (`res://a/b.css`); "" for a URL, a data: URI or a
// fragment.
String lang_resolve_path(const String &p_document_path, const String &p_written);

// ---- Rename ----

// Whether a kind can be renamed here: classes, ids, custom properties, keyframes, font families, slots, components (the file is
// renamed with the tag) and the functions and variables of a script that a page names (the script's own uses of them change too, see
// lang_find_script_name_uses). A path is renamed by moving its file; r_reason says why not.
bool lang_can_rename_kind(LangSymbolKind p_kind, String *r_reason = nullptr);

struct LangRenameSite {
	LangEdit edit;
	int line = 1; // 1-based
	int column = 0;
	String before; // The line as it is.
	String after; // The line with this edit made.
	bool is_declaration = false;
	bool in_script = false; // A use inside the script that declares the name, found by a line scan: the preview shows it for a check.
};

// A file the rename moves: a component's template follows its tag. Its uses by path are among the sites.
struct LangFileRename {
	String from;
	String to;
};

struct LangRenamePlan {
	bool ok = false;
	String error; // Why not: an invalid name, the name it already has, a name that exists.
	LangSymbolKind kind = SYMBOL_CLASS;
	String old_name;
	String new_name;
	Vector<LangRenameSite> sites; // By file, then position.
	Vector<LangFileRename> file_renames;
	Vector<String> files() const;
};

LangRenamePlan lang_plan_rename(const ProjectIndexSnapshot &p_snapshot, LangSymbolKind p_kind, const String &p_old_name, const String &p_new_name);

// The name of an element's start tag and of its end tag, when the offset is in either (a tag without an end tag has no pair). For
// renaming a tag as one: a component's tag is renamed with its file (lang_plan_rename), any other as this pair.
struct LangTagPair {
	bool valid = false;
	String name;
	LangRange start;
	LangRange end;
};
LangTagPair lang_find_tag_pair(const LangDocument &p_doc, int p_offset);
// The two edits that give both tags a new name, as a rename plan of the document (kind SYMBOL_COMPONENT, which only labels it).
LangRenamePlan lang_plan_tag_pair_rename(const LangDocument &p_doc, const LangTagPair &p_pair, const String &p_new_name);

// A file's text with some of its edits made (the edits may be in any order; they must not overlap). An edit whose range is outside the
// text is skipped.
String lang_apply_edits(const String &p_text, const Vector<LangEdit> &p_edits);

} // namespace HtmlUI
