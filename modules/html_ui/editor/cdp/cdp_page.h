/**************************************************************************/
/*  cdp_page.h                                                            */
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

#include "../../dom/html_dom.h"

#include "core/string/ustring.h"

class HtmlView;

// The page a DevTools client is attached to, as the protocol's domains see it. The UI main screen implements it (html_ui_cdp.h); the
// domains know nothing else about the editor. Every method runs on the main thread, from the screen's own poll.

namespace HtmlUI {

class CdpPage {
public:
	virtual ~CdpPage() {}

	// The preview's view, or nullptr when no page is open.
	virtual HtmlView *get_view() = 0;
	// How many times the document has been replaced; a node id from another document is no node.
	virtual uint32_t get_document_epoch() const = 0;
	virtual String get_page_url() const = 0;
	virtual String get_page_title() const = 0;

	// The text of the element as written in the page's source file (its whole span), or empty when it is not in the file (an element
	// the parser made, a text node).
	virtual String get_source_outer_html(NodeId p_node) = 0;

	// The element the main screen has selected, or INVALID_NODE.
	virtual NodeId get_selected_node() = 0;
	// Selects the element on the main screen as a click on it does: the Source view, the Styles pane and the overlay follow.
	virtual void select_node(NodeId p_node) = 0;
	// The overlay's highlight (the lighter hover one); INVALID_NODE or hide_highlight() takes it away.
	virtual void highlight_node(NodeId p_node) = 0;
	virtual void hide_highlight() = 0;
	// The preview's pick mode: the next click on the page selects the element under it.
	virtual void set_inspect_mode(bool p_on) = 0;

	// A client left (or was dropped): the page may undo what that client asked for.
	virtual void session_closed(int p_sessions_left) = 0;
};

} // namespace HtmlUI
