/**************************************************************************/
/*  cdp_css_model.h                                                       */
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

#include "../../css/css_types.h"
#include "../css_source_patcher.h"

#include "core/string/ustring.h"
#include "core/templates/vector.h"
#include "core/variant/dictionary.h"

// The pure half of the CSS domain (DESIGN.md, "Chrome DevTools"): text positions as the protocol counts them, a style sheet's style
// blocks with their ranges, the CSSStyle objects built from them, and the checks an edit's text has to pass before it is written. No
// editor, view or session types, so the unit tests drive it directly.

namespace HtmlUI {

// Positions of a text as the protocol counts them: 0-based lines, columns in UTF-16 code units. A line ends at "\n", "\r\n", a lone "\r"
// or "\f".
class CdpTextIndex {
	String text;
	Vector<int> starts;

public:
	explicit CdpTextIndex(const String &p_text);

	const String &get_text() const { return text; }
	void position(int p_offset, int &r_line, int &r_column) const;
	// The offset of a position, -1 when it is outside the text or inside a surrogate pair.
	int offset_at(int64_t p_line, int64_t p_column) const;
	// The length of the text in UTF-16 code units.
	int utf16_length() const;
	// {startLine, startColumn, endLine, endColumn} of the code points [p_begin, p_end).
	Dictionary range(int p_begin, int p_end) const;
};

// The four numbers of a protocol range; false when one is missing or not a whole number in range.
bool cdp_read_range(const Variant &p_value, int64_t &r_start_line, int64_t &r_start_column, int64_t &r_end_line, int64_t &r_end_column);

// A text that may be written inside a block (p_allow_braces) or as a selector list: comments and strings are closed, brackets nest, and
// without braces allowed there is no `{`, `}` or `;`. A text that closes the block it is written into, or opens one it never closes, is
// refused, so an edit cannot reach outside the rule it was made for.
bool cdp_is_safe_css(const String &p_text, bool p_allow_braces);

// Whether writing p_replacement over [p_begin, p_end) of p_file would run into the text on either side into something neither part was: a
// comment opened by a `/` and a `*` that were not together before (`/` ending the new text before a `*` in the file, a `*` starting it after
// a `/`, or the two neighbours of a deletion), or a backslash at the end of one side escaping the first character of the other when that is a
// brace, a semicolon, a quote, a parenthesis, a slash or a line break.
bool cdp_edit_joins_badly(const String &p_file, int p_begin, int p_end, const String &p_replacement);

// The selectors of a selector list: [begin, end) of each, without the whitespace around it, split at the commas that are not inside
// brackets, parentheses, strings or comments.
void cdp_split_selectors(const String &p_text, int p_begin, int p_end, Vector<SourceSpan> &r_selectors);

// One style rule of a sheet's text.
struct CdpStyleBlock {
	int rule = -1; // The index in CssStyleSheetData::rules.
	int content_begin = 0; // Just after '{'.
	int content_end = 0; // Just before '}'.
	SourceSpan selector; // The selector list, without the whitespace around it.
	Vector<int> media; // The @media rules around it, outermost first.
};

// Scans the text and lists its style rules in source order.
void cdp_scan_blocks(const String &p_css, CssStyleSheetData &r_sheet, Vector<CdpStyleBlock> &r_blocks);

// One keyframe of an @keyframes rule of a sheet's text.
struct CdpKeyframeBlock {
	int rule = -1; // The @keyframes rule's index in CssStyleSheetData::rules.
	int frame = -1; // Its index in that rule's keyframes.
	int content_begin = 0; // Just after '{'.
	int content_end = 0; // Just before '}'.
	SourceSpan key; // The selector list ("0%, 50%", "from"), without the whitespace around it.
};

// Reads the @keyframes rules of the text (r_sheet holds them: the sheet scan of cdp_scan_blocks does not parse keyframes) and lists their
// keyframes in source order.
void cdp_scan_keyframes(const String &p_css, CssStyleSheetData &r_sheet, Vector<CdpKeyframeBlock> &r_blocks);

// The style (CSSStyle) of the text [p_begin, p_end) of p_css, whose declarations are p_declarations and whose switched-off ones are
// p_disabled (spans relative to p_css). p_style_sheet_id empty leaves the id and the ranges out (a style the client cannot edit).
Dictionary cdp_build_style(const String &p_style_sheet_id, const CdpTextIndex &p_index, int p_begin, int p_end, const Vector<CssDeclaration> &p_declarations, const Vector<DisabledDeclaration> &p_disabled);
// The same for a style the page has no text for (the user agent's rules, presentational attributes): {property, value, important}.
Dictionary cdp_build_plain_style(const Array &p_declarations);

} // namespace HtmlUI
