/**************************************************************************/
/*  cdp_css.h                                                             */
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

#include "cdp_page.h"

#include "core/templates/hash_map.h"
#include "core/variant/dictionary.h"

// What the CSS domain tells its clients about the page's style sheets, and what it needs to remember to say it once (DESIGN.md, "Chrome
// DevTools"): a sheet's protocol id is the same for as long as it is the same sheet (a file, or the nth <style> of the page), and a
// client hears styleSheetAdded, styleSheetChanged and styleSheetRemoved as the page's sheets come, change their text and go.

namespace HtmlUI {

class CdpServer;
class CdpSession;

class CdpCssState {
	HashMap<String, String> id_by_key;
	HashMap<String, String> key_by_id;
	HashMap<String, String> told; // key -> what the clients with CSS enabled were told of the sheet (its text and where it is).
	int next_id = 1;

	static String _signature(CdpPage &p_page, const CdpSheet &p_sheet);

public:
	// The id of a sheet, made when it is first asked for.
	String get_id(const String &p_key);
	bool find_key(const String &p_id, String &r_key) const;
	void reset();

	// The sheet's header (CSSStyleSheetHeader).
	Dictionary make_header(CdpPage &p_page, const CdpServer &p_server, const CdpSheet &p_sheet);
	// A client enabled the domain: it is told every sheet there is.
	void announce(CdpSession &p_session);
	// The page's sheets changed (it was reloaded): the clients are told what is new, changed or gone. p_skip_connection is the one that
	// made the change itself and has the answer.
	void sync(CdpServer &p_server, CdpPage &p_page, uint32_t p_skip_connection);
};

} // namespace HtmlUI
