/**************************************************************************/
/*  html_view_scroll_keep.h                                               */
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

// What a layout keeps still for a reader (task 638): scroll anchoring (`overflow-anchor`) and following the end of a container
// (`-godot-scroll-follow: end`). The code is HtmlView::_scroll_keep_*() in view/html_view_scroll_keep.cpp; these are the records it keeps.
// See DESIGN.md "Scroll anchoring and following the end".

namespace HtmlUI {

// The box a scroll container keeps still while content is laid out above it: chosen before a layout (the first box that is in view,
// descending into one that is only partly), its place in the container's content noted, and put back where it was by moving the
// scroll offset when the layout is done.
struct ScrollAnchor {
	NodeId node = INVALID_NODE;
	uint32_t generation = 0;
	float y = 0.0f; // where the anchor's border box began in the container's content (not scrolled) before the layout
	bool armed = false; // y was noted for the layout that is under way
};

// A container with `-godot-scroll-follow: end`: pinned to its end until the user scrolls away from it.
struct ScrollFollowState {
	bool seen = false; // false until the first pass sees the container: it starts pinned
	bool pinned = true;
	float last_set = 0.0f; // the offset the last pass left (a different one now was set by the user, a script or a drag of the bar)
	float last_max = 0.0f; // the end then
};

} // namespace HtmlUI
