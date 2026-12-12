/**************************************************************************/
/*  lang_builder.h                                                        */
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

#include "lang_document.h"
#include "lang_embedded.h"
#include "lang_expression.h"

namespace HtmlUI {

// The analysis pass behind LangDocument::analyse() (internal: nothing outside language/ includes this).
class LangBuilder {
public:
	LangDocument &doc;
	const String &src;

	Vector<LangToken> tokens;
	Vector<LangSymbol> symbols;
	Vector<LangDiagnostic> diagnostics;
	Vector<LangOutlineItem> outline;
	Vector<StylesheetVariables::ParsedSheet> parsed_sheets;

	LangBuilder(LangDocument &p_doc) :
			doc(p_doc), src(p_doc.text) {}

	// ---- Collecting ----
	void emit(int p_begin, int p_end, LangTokenKind p_kind, int p_region);
	void emit_range(const SourceSpan &p_span, LangTokenKind p_kind, int p_region) { emit(p_span.begin, p_span.end, p_kind, p_region); }
	int add_region(LangRegionKind p_kind, const LangRange &p_range, int p_node, const String &p_attribute);
	void add_symbol(LangSymbolKind p_kind, LangSymbolRole p_role, LangSymbolSite p_site, const String &p_name, const LangRange &p_range, const LangRange &p_context = LangRange(), const String &p_detail = String());
	void add_diagnostic(LangSeverity p_severity, const LangRange &p_range, const String &p_code, const String &p_message);
	int add_outline(LangOutlineKind p_kind, const String &p_name, const String &p_detail, const LangRange &p_range, const LangRange &p_selection, int p_parent);

	// ---- Files ----
	void run();
	void run_css_file();
	void run_html_file();
	void run_script_file();
	void run_scene_file();
	void add_string_uses(const Vector<LangStringUse> &p_uses);
	void finish();

	// ---- CSS (language/lang_sheet.cpp) ----
	// Parses p_local_text (whose first character is at p_base in the file) as the sheet of region p_region and adds its tokens,
	// symbols, diagnostics and outline. p_declarations_only: a style attribute's text, wrapped as `*{` ... `}` by the caller.
	int add_sheet(int p_region, int p_base, const String &p_local_text, bool p_declarations_only, int p_outline_parent);

	// ---- HTML (language/lang_document.cpp) ----
	Vector<String> row_variables; // The bind:for variables in scope while the tree is walked.
	void walk_children(int p_node, int p_outline_parent);
	void element(int p_node, int p_outline_parent);
	void attribute(int p_node, const HtmlSourceNode &p_element, const HtmlSourceNode::Attr &p_attr);
	void text_node(int p_node, const HtmlSourceNode &p_parent);
	void text_with_interpolations(int p_begin, int p_end, int p_node, const String &p_attribute, LangTokenKind p_literal_kind, int p_parent_region);
	void class_words(int p_begin, int p_end, int p_region);
	void expression_region(LangRegionKind p_kind, const LangRange &p_range, int p_node, const String &p_attribute, const String &p_event);
	void end_tag(const HtmlSourceNode &p_element, int p_region);
	void html_diagnostics();
};

} // namespace HtmlUI
