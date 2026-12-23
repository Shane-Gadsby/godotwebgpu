/**************************************************************************/
/*  text_merge.h                                                          */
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

// A three-way merge of text by lines, for the UI editor's writes: the text a step was made from (base), the text the step wants (ours)
// and the text the file has now (theirs), which differs from base when the user typed in the Source view, the script editor holds
// unsaved changes, or another program wrote the file. Engine-independent, so the unit tests drive it directly.

namespace HtmlUI {

namespace TextMerge {

// Merges the changes base -> ours and base -> theirs. Changes in different places are both kept; the same change made on both sides is
// kept once. Returns false (r_result untouched) when the two changed the same lines in different ways.
bool merge3(const String &p_base, const String &p_ours, const String &p_theirs, String &r_result);

// The lines of two texts side by side, for showing what differs. A row is a line both have (SAME), a line of the left changed into a
// line of the right (CHANGED), or a line only one side has (LEFT_ONLY, RIGHT_ONLY; the other column is empty there). Both texts can be
// rebuilt from the rows, so a view that pads the empty cells keeps the two columns level.
struct DiffRow {
	enum Kind {
		SAME,
		CHANGED,
		LEFT_ONLY,
		RIGHT_ONLY,
	};
	Kind kind = SAME;
	String left;
	String right;
};

Vector<DiffRow> diff_rows(const String &p_left, const String &p_right);

} // namespace TextMerge

} // namespace HtmlUI
