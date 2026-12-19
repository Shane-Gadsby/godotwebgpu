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

// A node of the page is `NodeId + 1` in the protocol (0 means "no node" there), and the backend id is the same number: ids only live
// as long as the document, and every reload sends DOM.documentUpdated.
_FORCE_INLINE_ int64_t cdp_node_id(NodeId p_node) {
	return (int64_t)p_node + 1;
}

_FORCE_INLINE_ bool cdp_to_node(int64_t p_id, NodeId &r_node) {
	if (p_id < 1 || p_id > (int64_t)INT32_MAX) {
		return false;
	}
	r_node = (NodeId)(p_id - 1);
	return true;
}

// A numeric parameter (CDP numbers arrive as ints or floats); false when it is missing or not a number.
bool cdp_get_number(const Dictionary &p_params, const String &p_key, double &r_value);
bool cdp_get_int(const Dictionary &p_params, const String &p_key, int64_t &r_value);
bool cdp_get_bool(const Dictionary &p_params, const String &p_key, bool p_default = false);
String cdp_get_string(const Dictionary &p_params, const String &p_key);

} // namespace HtmlUI
