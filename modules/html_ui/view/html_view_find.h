/**************************************************************************/
/*  html_view_find.h                                                      */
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

#include "../dom/html_dom.h"
#include "../paint/display_list_builder.h"

#include "core/string/ustring.h"
#include "core/templates/vector.h"

namespace HtmlUI {

// Find in page (HtmlView::find_text(), view/html_view_find.cpp). A match is a run of the page's text, found over the text of each inline
// formatting context joined across its inline elements: the processed text of the laid out text boxes (what is on screen), and for text
// that has no layout (what content-visibility: auto skipped, hidden=until-found, a closed <details>) the document's text with its white
// space collapsed. A match is cut into one piece for each text node it touches.
struct FindPiece {
	NodeId node = INVALID_NODE;
	BoxId box = INVALID_BOX; // the text node's box when it is laid out, else INVALID_BOX
	int32_t start = 0; // in the box's processed text (laid out) or the node's collapsed text
	int32_t end = 0;
};

struct FindMatch {
	Vector<FindPiece> pieces;
	bool laid_out() const {
		for (const FindPiece &p : pieces) {
			if (p.box == INVALID_BOX) {
				return false;
			}
		}
		return !pieces.is_empty();
	}
};

struct FindState {
	bool active = false;
	String query;
	bool case_sensitive = false;
	Vector<FindMatch> matches;
	int current = -1;
	int reported_current = -1; // what find_changed last said
	int reported_count = 0;
	FindHighlights highlights; // what the painter draws, rebuilt after every layout
};

} // namespace HtmlUI
