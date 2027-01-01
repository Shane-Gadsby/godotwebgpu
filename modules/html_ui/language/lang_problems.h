/**************************************************************************/
/*  lang_problems.h                                                       */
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

#include "../editor/source_edit.h"
#include "lang_document.h"
#include "project_index.h"

// Problems while you type (task 278; modules/html_ui/DESIGN.md, "Problems and quick fixes"): everything the editor underlines in an
// .html or .css text, and the Alt+Enter fixes for each. Pure: a document (and the project index's snapshot, when there is one) in,
// diagnostics and edits out, so the unit tests drive it without a window and editor/html_code_problems.* only paints and applies.
// Offsets are code points of the file, as everywhere in language/.
//
// The kinds, by code (a quick fix keys on the code, so the codes are stable):
//   error        css.syntax, css.invalid-selector, css.unclosed-comment, html.unterminated-tag, html.unterminated-attribute,
//                html.unterminated-comment, html.interpolation-unclosed, html.interpolation-empty
//   warning      css.unknown-property, css.unsupported-property, css.invalid-value, css.unsupported-at-rule, css.unknown-media-feature, css.unknown-variable,
//                css.unknown-keyframes, css.duplicate-property (the same value twice), html.unknown-binding, html.unknown-handler,
//                html.unknown-component, html.unknown-id, html.unclosed-tag, html.duplicate-attribute, html.unexpected-end-tag,
//                html.empty-handler, html.empty-binding, css.low-contrast (task 276)
//   information  html.unknown-class (a class no rule styles and no script names), html.unknown-slot
//   hint         css.unused-rule, css.duplicate-property (a later declaration overrides it)

namespace HtmlUI {

struct LangProblemOptions {
	// The checks that read the project's index (they are skipped without a snapshot): a name used but declared nowhere.
	bool unknown_names = true;
	// A rule whose class or id nothing in the project uses.
	bool unused_rules = true;
	// The same property twice in one rule.
	bool duplicate_properties = true;
	// A url(), @import, src or href that names a file of the project that is not there (`css.missing-file`, `html.missing-file`).
	bool missing_files = true;
};

// What the document has wrong, sorted by position. p_snapshot is the project's index (null while it has not been scanned: the
// project checks are then left out, so a half-read project never reports every name unknown). A file comment
// `/* html-ui-ignore: css.unused-rule */` (`<!-- ... -->` in HTML; `all` for every warning, information and hint) turns codes off for
// the whole file. A name is never reported unknown, nor a rule unused, when it appears in a string of a script of the project
// (`add_class("active")`, `query_selector(".card")`, `set_custom_property("--accent", ...)`): that is how a class set from
// script is told from a typo.
Vector<LangDiagnostic> lang_find_problems(const LangDocument &p_doc, const ProjectIndexSnapshot *p_snapshot, const LangProblemOptions &p_options = LangProblemOptions());

// The codes a file's ignore comments turn off (empty for none; "all" is one of them).
Vector<String> lang_get_ignored_codes(const LangDocument &p_doc);

// One Alt+Enter action: edits against the text the document was made from, and where the caret goes afterwards.
// An edit of another file of the project (a fix that writes a rule into a linked style sheet, or a method into the page's script). The
// offsets are of the text the index holds for that file; the editor checks it is still that text before writing.
struct LangFileEdit {
	String file;
	SourceEdit edit;
};

struct LangQuickFix {
	String title;
	Vector<SourceEdit> edits;
	Vector<LangFileEdit> file_edits; // Instead of `edits`, or with them.
	int caret = -1; // Offset in the text after the edits; -1 leaves the caret where it was (moved by the edits).
	bool is_suppress = false; // The "ignore in this file" action: listed last.
};

// The actions for one problem (a diagnostic of lang_find_problems()), the likeliest first. p_snapshot gives the names a typo
// can be changed to (null: the document's own); p_indent_unit is one level ("\t" or spaces) for the text a fix writes.
Vector<LangQuickFix> lang_quick_fixes(const LangDocument &p_doc, const ProjectIndexSnapshot *p_snapshot, const LangDiagnostic &p_problem, const String &p_indent_unit = "\t");

// The names of the list closest to p_name, nearest first, at most p_max (spelling distance with swapped neighbours counting one;
// nothing further than a third of the name's length, at least one).
Vector<String> lang_nearest_names(const String &p_name, const Vector<String> &p_candidates, int p_max = 3);

// The spelling distance lang_nearest_names() ranks by: an insert, a delete, a substitution or two neighbours swapped count one each.
int lang_edit_distance(const String &p_a, const String &p_b);

// The text of a severity ("error", "warning", "information", "hint").
const char *lang_severity_name(LangSeverity p_severity);

} // namespace HtmlUI
