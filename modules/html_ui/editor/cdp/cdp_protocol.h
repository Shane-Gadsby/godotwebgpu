/**************************************************************************/
/*  cdp_protocol.h                                                        */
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
#include "core/templates/hash_map.h"
#include "core/variant/dictionary.h"

// The Chrome DevTools Protocol (CDP) as the UI main screen speaks it (DESIGN.md, "Chrome DevTools"): the types every domain shares.
//
// A command is a function from the session and the command's parameters to a CdpResponse. Each domain has one file that registers
// its commands in a CdpMethodTable (cdp_dom.cpp, cdp_overlay.cpp, cdp_browser.cpp, cdp_css.cpp), so a stage that adds a domain adds a
// file and one line in CdpServer::_build_methods().

namespace HtmlUI {

class CdpSession;

// The error codes CDP clients know (the JSON-RPC ones, and -32000 for "the command failed").
enum CdpErrorCode {
	CDP_ERROR_PARSE = -32700,
	CDP_ERROR_INVALID_REQUEST = -32600,
	CDP_ERROR_METHOD_NOT_FOUND = -32601,
	CDP_ERROR_INVALID_PARAMS = -32602,
	CDP_ERROR_SERVER = -32000,
};

struct CdpResponse {
	Dictionary result;
	int error_code = 0;
	String error_message;
	// The command answers later (an `await` in the console): nothing is sent when the handler returns, and CdpSession::send_response()
	// sends the answer to the message with CdpSession::get_current_id() when it is there.
	bool deferred = false;

	bool is_error() const { return error_code != 0; }
	void fail(int p_code, const String &p_message) {
		error_code = p_code;
		error_message = p_message;
		result = Dictionary();
	}
	void fail_params(const String &p_message) { fail(CDP_ERROR_INVALID_PARAMS, p_message); }
};

typedef void (*CdpHandler)(CdpSession &p_session, const Dictionary &p_params, CdpResponse &r_response);
typedef HashMap<String, CdpHandler> CdpMethodTable;

// What the protocol calls a node (nodeId and backendNodeId are the same number here) is not the page's NodeId: the page's DOM is parsed again
// from the source on every change, and its ids start over, while a client's open nodes and selection must survive an edit. The page keeps the
// numbers (CdpPage::node_to_id() and id_to_node()): one a client has been told keeps naming the same node through every change the page can
// match (cdp_tree_diff.h), and is never given to another one.

// A numeric parameter (CDP numbers arrive as ints or floats); false when it is missing or not a number.
bool cdp_get_number(const Dictionary &p_params, const String &p_key, double &r_value);
bool cdp_get_int(const Dictionary &p_params, const String &p_key, int64_t &r_value);
bool cdp_get_bool(const Dictionary &p_params, const String &p_key, bool p_default = false);
String cdp_get_string(const Dictionary &p_params, const String &p_key);
// Whether a message nests arrays and objects deeper than the limit (checked before it is parsed).
bool cdp_nests_too_deep(const String &p_text, int p_limit);

} // namespace HtmlUI
