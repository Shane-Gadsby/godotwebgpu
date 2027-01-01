/**************************************************************************/
/*  html_view_tooltip.h                                                   */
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

#include "core/string/ustring.h"

class HtmlView;

// The tooltip of the `title` attribute (HTML Standard 3.2.6.2): hover an element that has one for a moment and its text appears
// beside the element, in a box in the top layer that points at it. The box is an internal element of the root, `::-godot-tooltip`
// in a style sheet (a page restyles it like any other element, and the UA style sheet's default reads the custom properties
// `--godot-tooltip-fill`, `--godot-tooltip-line`, `--godot-tooltip-ink` and `--godot-tooltip-radius`); the element is its implicit
// anchor, so it sits where anchor positioning puts it (above the element, flipping below and to the sides when it does not fit) and
// its tail follows `data-side`, set here from where layout placed it. It goes when the pointer leaves the element, a button or key is
// pressed, or the wheel turns.
//
// HtmlView owns one Tooltips, calls hover_changed() from _set_hover(), tick() from _frame(), dismiss() from its input handlers,
// and sync_side() after layout. Setting: HtmlView.title_tooltips, HtmlView.tooltip_delay.

namespace HtmlUI {

class Tooltips {
	friend class ::HtmlView;

	NodeId owner = INVALID_NODE; // the element whose title shows or is about to
	uint32_t owner_generation = 0;
	NodeId part = INVALID_NODE; // the tooltip's element while it shows
	uint32_t part_generation = 0;
	double waited = 0.0;
	bool waiting = false;
	bool suppressed = false; // dismissed by a press or a key: not again until the pointer goes to another element
	String shown_title;
	uint64_t checked_version = UINT64_MAX; // the page and the language when the title was last read while showing: nothing read again until they change
	uint32_t checked_language = 0;
	uint8_t side = 255; // what data-side says

	NodeId _title_owner(const HtmlView &p_view, NodeId p_node) const;
	void _show(HtmlView &p_view);
	void _hide(HtmlView &p_view);

public:
	// The pointer is over p_node now (INVALID_NODE: left the view).
	void hover_changed(HtmlView &p_view, NodeId p_node);
	void tick(HtmlView &p_view, double p_delta);
	// A press, a key or the wheel: the tooltip goes, and stays away until the pointer moves to another element.
	void dismiss(HtmlView &p_view);
	// After layout: data-side follows the side of the element the box ended up on. True when it changed (restyle and lay out again).
	bool sync_side(HtmlView &p_view);
	bool needs_tick() const { return waiting || part != INVALID_NODE; }
	bool is_showing() const { return part != INVALID_NODE; }
	NodeId get_owner() const { return owner; }
	void clear() {
		owner = part = INVALID_NODE;
		waiting = suppressed = false;
		waited = 0.0;
		shown_title = String();
		checked_version = UINT64_MAX;
		side = 255;
	}
};

} // namespace HtmlUI
