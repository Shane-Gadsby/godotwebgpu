/**************************************************************************/
/*  lang_document.h                                                       */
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

#include "../editor/html_source_tree.h"
#include "../style/stylesheet_variables.h"
#include "lang_embedded.h"
#include "lang_script.h"
#include "lang_text.h"
#include "lang_types.h"

#include "core/object/ref_counted.h"

namespace HtmlUI {

// One style sheet of a document: the whole text of a .css file, the text of a <style> element, or a style="" attribute (parsed as
// the body of a rule `*{...}`, so `base` is 2 less than where the value starts). `data` and `tokens` use offsets local to the
// sheet's text; add `base` for the file's.
struct LangSheet {
	int region = -1;
	int base = 0;
	bool declarations_only = false; // A style attribute.
	CssStyleSheetData data;
	CssTokenList tokens; // css_tokenize() of data.source, with the comments left out and the white space kept.
};

// The analysis of one file: an immutable snapshot, built by analyse() from the text alone (so on any thread), then read by
// any number of threads. Everything in it is derived from the engine's own parsers: the CSS tokenizer and parser
// (css/css_parser.cpp) and the tolerant HTML scanner (editor/html_source_tree.cpp), with css_lint for what the cascade drops.
class LangDocument : public RefCounted {
	GDCLASS(LangDocument, RefCounted);

	friend class LangBuilder;

	String path;
	String text;
	LangFileKind file_kind = FILE_UNKNOWN;
	LineIndex lines;
	uint64_t version = 0;

	Vector<LangRegion> regions;
	Vector<LangSheet> sheets;
	Vector<LangToken> tokens;
	Vector<LangSymbol> symbols; // Sorted by range.begin.
	Vector<LangDiagnostic> diagnostics; // Sorted by range.begin.
	Vector<LangOutlineItem> outline;
	HtmlSourceTree tree; // FILE_HTML only (the root only otherwise).
	StylesheetFileScan variables; // The custom properties, as 261's index reads them.
	LangScriptInfo script; // FILE_SCRIPT only.
	Vector<LangSceneScreen> screens; // FILE_SCENE only: the pages its nodes show, with the scripts around them.

	// The region that holds an offset: the innermost one touching it.
	int _region_at(int p_offset) const;
	void _query_html(int p_offset, LangPositionInfo &r_info) const;
	void _query_sheet(int p_offset, const LangSheet &p_sheet, LangPositionInfo &r_info) const;
	void _query_expression(int p_offset, const LangRegion &p_region, LangPositionInfo &r_info) const;

protected:
	static void _bind_methods() {}

public:
	// path decides the language (.html/.htm, .css, .gd/.gdb); anything else gives an empty document. p_version is carried along for
	// the caller (an editor buffer's change counter, a file's modification time): the service never reads it.
	static Ref<LangDocument> analyse(const String &p_path, const String &p_text, uint64_t p_version = 0);
	static LangFileKind file_kind_for_path(const String &p_path);

	const String &get_path() const { return path; }
	const String &get_text() const { return text; }
	LangFileKind get_file_kind() const { return file_kind; }
	uint64_t get_version() const { return version; }
	const LineIndex &get_lines() const { return lines; }

	const Vector<LangRegion> &get_regions() const { return regions; }
	const Vector<LangSheet> &get_sheets() const { return sheets; }
	const Vector<LangToken> &get_tokens() const { return tokens; }
	const Vector<LangSymbol> &get_symbols() const { return symbols; }
	const Vector<LangDiagnostic> &get_diagnostics() const { return diagnostics; }
	const Vector<LangOutlineItem> &get_outline() const { return outline; }
	const HtmlSourceTree &get_tree() const { return tree; }
	const StylesheetFileScan &get_variables() const { return variables; }
	const LangScriptInfo &get_script_info() const { return script; }
	const Vector<LangSceneScreen> &get_screens() const { return screens; }

	String get_text_in(const LangRange &p_range) const;

	// ---- Position queries (language/lang_query.cpp) ----

	// Index of the token the position is in or touches (the one `col|` and `|col` both name), -1 for none; with p_prefer_before the
	// token that ends at the position wins over the one that starts there.
	int get_token_index_at(int p_offset, bool p_prefer_before = true) const;
	// Everything known about a position: see LangPositionInfo.
	LangPositionInfo query_position(int p_offset) const;
	LangPositionInfo query_position(const LangPosition &p_position) const { return query_position(lines.offset_at(p_position, text)); }
	// The symbol whose range holds the position (or ends at it), null for none.
	const LangSymbol *get_symbol_at(int p_offset) const;
	Vector<LangDiagnostic> get_diagnostics_in(const LangRange &p_range) const;
	// The tokens that intersect a range (for painting a visible window).
	void get_tokens_in(const LangRange &p_range, Vector<LangToken> &r_tokens) const;

	LangDocument() {}
};

} // namespace HtmlUI
