/**************************************************************************/
/*  presentational_hints.h                                                */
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

#include "core/math/color.h"

// HTML presentational attributes (bgcolor, align, width, border, ...), mapped to CSS the way the HTML Rendering section and
// Chrome do. The result is a declaration list that the cascade treats as an author-level style of specificity zero, placed
// before every author rule (ORIGIN_PRESENTATIONAL), so any author or inline declaration overrides it. Modules/html_ui
// DESIGN.md "Presentational attributes".

namespace HtmlUI {

// The declarations (`prop: value;` text, in CSS syntax) that the attributes of element p_node ask for, including the ones a
// table passes on to its cells and (as a comment that only keys the style) the body's link colours passed on to its anchors. Empty when there are none.
String css_presentational_hints(const Dom &p_dom, NodeId p_node);

// Tests: ancestors looked at for a table or an <svg> since this thread began.
uint64_t css_presentational_hint_ancestor_steps();

// HTML "rules for parsing a legacy colour value" (bgcolor="ff8800", "#f80", "chucknorris"). False for the cases that give no colour:
// an empty value and `transparent`.
bool css_legacy_color(const String &p_value, Color &r_color);

// The document's link colour of one kind (0 link, 1 visited, 2 active; only 0 and 2 have a keyword, as nothing matches :visited): the body's `link`, `vlink` or `alink` attribute, else
// Chrome's default (#0000ee, #551a8b, #ff0000). What the keywords -webkit-link and -webkit-activelink are.
Color css_document_link_color(const Dom *p_dom, int p_kind);

// Whether changing this attribute on an element can change the hints of elements below it (table border, cellpadding and
// rules reach the cells; body link, vlink and alink reach the anchors).
bool css_presentational_hint_reaches_descendants(const StringName &p_attribute);

} // namespace HtmlUI
