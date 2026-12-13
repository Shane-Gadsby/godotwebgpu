/**************************************************************************/
/*  lang_format.h                                                         */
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

#include "core/error/error_list.h"
#include "core/templates/hash_set.h"

// Reformat Code for .html and .css (task 283): the text laid out as JetBrains Rider's Reformat Code does with its default HTML and
// CSS code style. It works on the language service's own ranges (the tolerant HTML scanner's tree, the CSS tokens of every region),
// never a second parser, and it only ever changes white space (and the case of hex colours when asked): lang_format() checks that
// before it returns, and refuses to hand back text that would not read the same. Pure text in, text out, so the command line, the
// editor and the unit tests share it. Offsets are code points, as everywhere in language/.

namespace HtmlUI {

enum LangHexCase : uint8_t {
	HEX_CASE_KEEP,
	HEX_CASE_LOWER,
	HEX_CASE_UPPER,
};

struct LangFormatOptions {
	String indent = "    "; // One level: "\t" or spaces.
	int tab_width = 4; // Columns a tab counts for when a line's length is measured.
	int max_line_length = 120; // Where text and attributes wrap; 0 never wraps.
	int html_blank_lines_max = 2; // The most blank lines kept between two things in HTML. More are removed.
	int css_blank_lines_max = 2;
	int css_blank_lines_between_rules_min = 1; // Blank lines added after a rule when there are fewer. Rider adds one (BLANK_LINES_BETWEEN_BLOCKS).
	String html_no_indent_children = "html, body, thead, tbody, tfoot"; // Rider's "Do not indent children of".
	// The rest of Rider's HTML code style (Settings, Editor, Code Style, HTML, Other), as comma separated tag lists and flags.
	String html_inline_elements = "a,abbr,acronym,b,basefont,bdo,big,br,cite,code,dfn,em,font,i,img,input,kbd,label,q,s,samp,select,small,span,strike,strong,sub,sup,textarea,tt,u,var"; // "Inline elements".
	String html_dont_break_if_inline_content = "title,h1,h2,h3,h4,h5,h6,p"; // "Don't break if inline content".
	String html_keep_whitespaces_inside = "span,pre,textarea"; // "Keep white spaces inside".
	String html_insert_new_line_before = "body,div,p,form,h1,h2,h3"; // "Insert new line before".
	String html_remove_new_line_before = "br"; // "Remove new line before".
	bool html_keep_line_breaks = true; // "Keep line breaks".
	bool html_keep_line_breaks_in_text = true; // "Keep line breaks in text".
	bool html_align_attributes = true; // "Align attributes".
	// True keeps the page rendering as it did: no white space is added where it would show (between text and an element that may leave
	// the flow, between inline things, in a page that makes elements inline) and none that shows is removed. False lays the page out
	// exactly as Rider does, whatever that does to the page.
	bool html_render_safe = true;
	int embedded_indent_size = 4; // The spaces a <script> or <style> body is indented by, whatever the HTML's indent is (Rider keeps 4); 0 follows the HTML's.
	int continuation_indent = 8; // Columns a wrapped attribute is indented by when no attribute is there to align with.
	LangHexCase hex_case = HEX_CASE_KEEP;
	String eol; // "\n" or "\r\n"; empty keeps the first line break of the text.
	int final_newline = -1; // -1 keeps whether the text ends in a line break, 0 removes it, 1 makes it exactly one.
};

// Where an unchanged piece of text went, so a caret stays on its token: [src, src + length) of the original is [out, out + length)
// of the result.
struct LangFormatAnchor {
	int src = 0;
	int out = 0;
	int length = 0;
};

struct LangFormatPiece {
	int src_begin = 0;
	int src_end = 0;
	int text_begin = 0;
	int text_end = 0;
	String text;
};

struct LangFormatResult {
	Error error = OK;
	String message; // Why it could not format.
	int line = 0; // 1-based line of the problem, 0 for none.
	String text; // The whole text after formatting (the selected lines only when ranges were given).
	bool changed = false;

	Vector<LangFormatAnchor> anchors; // Of the whole formatted text, sorted.
	HashSet<int> gap_breaks; // The anchors that a line break follows in the original, before the next anchor.
	// With line ranges: the pieces of the original that were laid out again, [src_begin, src_end) of the original being
	// [text_begin, text_end) of `text`; the rest of the text is as it was. Empty when the whole text was formatted. The anchors of a
	// ranged result are those inside the pieces, with offsets into `text`.
	Vector<LangFormatPiece> pieces;

	// Where an offset of the text that was formatted is in `text`: inside a token the same place in it, in white space the end of the
	// token before (the start of the next one when a line break lies between).
	int map_offset(int p_offset) const;
};

// Formats the document (an .html or .css file; anything else is ERR_UNAVAILABLE). p_line_ranges are 1-based inclusive line ranges,
// as EditorLanguage::reformat_code() takes them: only those lines are laid out and the rest is left byte for byte; empty formats
// the whole file. A file the scanner cannot read cleanly (an unterminated tag, comment or string, an end tag with no start tag, an
// unclosed CSS block) is refused with the line, never guessed at.
LangFormatResult lang_format(const LangDocument &p_doc, const LangFormatOptions &p_options, const Vector<Vector2i> &p_line_ranges = Vector<Vector2i>());

// Reads `.editorconfig` files from the file's folder upwards (the EditorConfig specification: the nearest section wins, `root = true`
// stops the climb) over `p_defaults`. Keys: indent_style, indent_size, tab_width, end_of_line, insert_final_newline, max_line_length,
// and html_/css_ keys listed in lang_format_editorconfig_keys(). p_path is a file system path ("res://" is globalised).
LangFormatOptions lang_format_options_for_path(const String &p_path, const LangFormatOptions &p_defaults = LangFormatOptions());
String lang_format_editorconfig_keys();

// Sets one option from an .editorconfig key and value; false when the key is not one of ours.
bool lang_format_set_option(LangFormatOptions &r_options, const String &p_key, const String &p_value);

} // namespace HtmlUI
