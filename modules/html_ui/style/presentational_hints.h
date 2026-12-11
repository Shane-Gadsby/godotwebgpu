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

// HTML presentational attributes (bgcolor, align, width, border, ...), mapped to CSS the way the HTML Rendering section and
// Chrome do. The result is a declaration list that the cascade treats as an author-level style of specificity zero, placed
// before every author rule (ORIGIN_PRESENTATIONAL), so any author or inline declaration overrides it. Modules/html_ui
// DESIGN.md "Presentational attributes".

namespace HtmlUI {

// The declarations (`prop: value;` text, in CSS syntax) that the attributes of element p_node ask for, including the ones a
// table passes on to its cells and the body's link colour passed on to its anchors. Empty when there are none.
String css_presentational_hints(const Dom &p_dom, NodeId p_node);

// Whether changing this attribute on an element can change the hints of elements below it (table border, cellpadding and
// rules reach the cells; body link reaches the anchors).
bool css_presentational_hint_reaches_descendants(const StringName &p_attribute);

} // namespace HtmlUI
