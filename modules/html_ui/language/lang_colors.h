/**************************************************************************/
/*  lang_colors.h                                                         */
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

// Colours in the code (task 276): every colour value of a .html or .css text, what colour it is, and the notation it was written
// in, so a picker can write a new colour back the same way; and the contrast problems between a rule's text colour and its
// background. Pure: text in, spans and problems out, so the unit tests drive it without a window and the editor
// (editor/html_code_colors.*) only draws and edits. Offsets are code points of the file, as everywhere in language/.

namespace HtmlUI {

enum LangColorNotation : uint8_t {
	COLOR_NOTATION_NAMED, // red, rebeccapurple, transparent
	COLOR_NOTATION_HEX, // #rgb #rgba #rrggbb #rrggbbaa
	COLOR_NOTATION_RGB, // rgb() and rgba()
	COLOR_NOTATION_HSL, // hsl() and hsla()
	COLOR_NOTATION_HWB,
	COLOR_NOTATION_LAB,
	COLOR_NOTATION_LCH,
	COLOR_NOTATION_OKLAB,
	COLOR_NOTATION_OKLCH,
	COLOR_NOTATION_COLOR, // color(srgb ...) and the other colour spaces
	COLOR_NOTATION_COLOR_MIX,
	COLOR_NOTATION_LIGHT_DARK,
	COLOR_NOTATION_VAR, // var(--brand): the colour is the variable's
	COLOR_NOTATION_OTHER, // a colour function with a var() or a relative colour inside
};

struct LangColorSpan {
	LangRange range; // The value as written, in the file.
	String text;
	Color color; // The colour it is: sRGB, straight alpha, var() resolved.
	LangColorNotation notation = COLOR_NOTATION_HEX;
	String variable; // COLOR_NOTATION_VAR: `--brand`.
	String property; // The declaration's property (lower case, custom properties as written), empty for an HTML attribute.
	String attribute; // For an HTML attribute: its name.
	// Which rule it is in, so a text colour finds its background: the style sheet and rule of LangDocument::get_sheets(), -1 for none.
	int sheet = -1;
	int rule = -1;
	// The declaration's own value (or one entry of a comma list) rather than an argument inside a gradient or a shadow.
	bool direct = false;
};

// Every colour value of the document, sorted by position. p_index (null for none) resolves var(): the document's own custom
// properties come from it too, so the caller puts the document's current scan into it (a rule's own custom property wins, then the
// root rules of the file, then the project, as in StylesheetVariableIndex::substitute).
Vector<LangColorSpan> lang_find_colors(const LangDocument &p_doc, const StylesheetVariableIndex *p_index);

// The colours of one declaration's value on its own (`1px solid var(--brand)`, `0 0 4px rgb(0 0 0 / 50%)`), as lang_find_colors() finds
// them in a file: spans measured in p_value, in order. For a swatch beside a value in the Styles pane, which has no document.
Vector<LangColorSpan> lang_find_value_colors(const String &p_property, const String &p_value, const String &p_file, const StylesheetVariableIndex *p_index);

// p_color written in the notation of p_previous_text (a colour value as it was): the same function, the same separators, the same
// kind of numbers, hex of the same length and case. A text that cannot say what is picked (color-mix(), var(), light-dark() ...)
// is replaced by a name when the colour has one and was named, a hex colour otherwise.
String lang_format_color(const Color &p_color, const String &p_previous_text);

// WCAG 2.x: the relative luminance of an sRGB colour (alpha ignored) and the contrast ratio of two colours, 1 to 21.
double lang_relative_luminance(const Color &p_color);
double lang_contrast_ratio(const Color &p_a, const Color &p_b);
// Text of that size is "large" to WCAG: 24px, or 18.66px bold. Large text needs 3, other text 4.5.
double lang_contrast_threshold(bool p_large_text);

// A warning ("css.low-contrast") at the text colour of each rule whose `color` and background colour are both known and too close:
// p_colors are those lang_find_colors() found. A background that is not opaque, a rule that has only one of the two and a colour
// that does not resolve are not known, so they give no warning (the cascade may put them together elsewhere).
Vector<LangDiagnostic> lang_find_contrast_problems(const LangDocument &p_doc, const Vector<LangColorSpan> &p_colors);

// A style sheet an HTML page pulls in: a `<link rel="stylesheet" href="...">`, or an `@import` of one of the page's own <style> sheets
// (the sheets those pull in are not followed).
struct LangSheetLink {
	String path; // Resolved against the page: `res://css/site.css`.
	String href; // As written.
	LangRange range; // In the page: the href's value, or the @import's url.
	int position = 0; // Where the sheet comes in the page's cascade: the page offset of the <link>, or of the sheet that imports it.
	int tie = 0; // Among links at the same position (the @imports of one sheet): the order they are written in.
	bool imported = false; // An @import: it comes before the rules of the sheet that has it.
};

// The links of an HTML page to style sheets of the project (a media attribute other than all or screen, an @import with a condition, a
// layer or a supports() and a link to anything but a .css file are left out), in document order. Empty for a style sheet.
Vector<LangSheetLink> lang_find_sheet_links(const LangDocument &p_doc);

// A sheet the page links, analysed: the caller finds the document in the project index and its colours with lang_find_colors().
struct LangLinkedSheet {
	LangSheetLink link;
	Ref<LangDocument> document;
	Vector<LangColorSpan> colors;
};

// The same warning across the cascade, for an HTML document (task 310, 369): a text colour set by one rule on elements whose background
// comes from another rule or from an ancestor. Each element of the page is given the winning `color` (by specificity, then order,
// inherited) and the nearest opaque background of itself or its ancestors, among the top level rules of the page's <style> sheets and of
// the sheets it links (p_linked, in the order the page pulls them in) and the rules inside their @media rules (to any depth); an element
// that holds text of its own and whose two colours are too close puts a warning on the text colour that wins for it. A rule inside any
// other at-rule (@supports, @container, @layer, @scope) is not looked at, its condition or its weight in the cascade not being known.
//
// An @media condition is asked of three environments: the default (a 1280 by 720 window, light), dark mode, and a narrow screen (390 by
// 844), and a pair that fails only in one of the last two says so ("in dark mode", "on a narrow screen"). A text colour in a linked sheet
// has no place in the page's text: its warning is on the link (the href, or the @import's url), and the message names the file, the line
// and the rule. A pair that is in one rule is the first function's, not repeated; so is a text colour it warned about. Nothing for a
// style sheet, a page with no such rules, or one with more than p_max_elements elements.
Vector<LangDiagnostic> lang_find_cascade_contrast_problems(const LangDocument &p_doc, const Vector<LangColorSpan> &p_colors, const Vector<LangDiagnostic> &p_known, const Vector<LangLinkedSheet> &p_linked = Vector<LangLinkedSheet>(), int p_max_elements = 4000);

} // namespace HtmlUI
