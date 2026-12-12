/**************************************************************************/
/*  style_tools.h                                                         */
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

#include "core/string/ustring.h"
#include "core/templates/vector.h"
#include "core/variant/array.h"
#include "core/variant/dictionary.h"

// Small pure helpers of the Styles pane that the browsers' dev tools have and the pane lacked (task 282): stepping a number with the
// arrow keys, why a declaration lost and what its selector weighs, the text of a rule for Copy, and the line diff of the Changes tab.
// Plain strings and dictionaries (the sections of style_model.h), so the unit tests drive them.

namespace HtmlUI {

struct StyleDiffLine {
	char kind = ' '; // ' ' unchanged (context), '+' added, '-' removed.
	String text;
	int old_line = 0; // 1-based, 0 for an added line.
	int new_line = 0;
};

class StyleTools {
public:
	// The number nearest the caret in a declaration's value, changed by p_amount, its unit kept: "10px" +1 is "11px", "0.5" +0.1 is
	// "0.6", "margin: 4px 8px" with the caret in the second number gives 4px 9px. Digits of a colour or a name ("#e3a", "h1") are not
	// numbers. The text is returned as it was when it holds none. r_caret is where the caret goes (the end of the changed number).
	static String step_value(const String &p_text, int p_caret, double p_amount, int *r_caret = nullptr);

	// "a, b" of a packed specificity ((a << 20) | (b << 10) | c).
	static String specificity_text(int64_t p_specificity);
	// What the tooltip of a declaration says: the selector and its specificity, and for a struck declaration what won over it.
	// p_sections: the Styles pane's sections (StyleModel::build_sections()).
	static String declaration_tooltip(const Dictionary &p_rule, const Dictionary &p_decl, const Array &p_sections);

	// The rule as written, for Copy: `selector {\n\tname: value;\n}`; a switched-off declaration is a comment, as in the file.
	static String rule_text(const Dictionary &p_rule);
	// Every declaration of the element's own rules (not the user agent's, not inherited), one per line, the winners only: what "Copy
	// all declarations" puts on the clipboard.
	static String own_declarations_text(const Array &p_sections);

	// The lines that changed between two texts, with p_context unchanged lines around each change. Equal texts give none.
	static Vector<StyleDiffLine> diff_lines(const String &p_old, const String &p_new, int p_context = 2);
};

} // namespace HtmlUI
