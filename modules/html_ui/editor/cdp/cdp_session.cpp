/**************************************************************************/
/*  cdp_session.cpp                                                       */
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

#include "cdp_session.h"

#include "cdp_page.h"
#include "cdp_server.h"

#include "core/io/json.h"

namespace HtmlUI {

bool cdp_get_number(const Dictionary &p_params, const String &p_key, double &r_value) {
	const Variant *v = p_params.getptr(p_key);
	if (!v || (v->get_type() != Variant::INT && v->get_type() != Variant::FLOAT)) {
		return false;
	}
	r_value = *v;
	return true;
}

bool cdp_get_int(const Dictionary &p_params, const String &p_key, int64_t &r_value) {
	double d = 0;
	if (!cdp_get_number(p_params, p_key, d) || !Math::is_finite(d) || Math::abs(d) >= 9007199254740992.0) {
		return false;
	}
	r_value = (int64_t)d;
	return true;
}

bool cdp_get_bool(const Dictionary &p_params, const String &p_key, bool p_default) {
	const Variant *v = p_params.getptr(p_key);
	return v && v->get_type() == Variant::BOOL ? bool(*v) : p_default;
}

String cdp_get_string(const Dictionary &p_params, const String &p_key) {
	const Variant *v = p_params.getptr(p_key);
	return v && v->get_type() == Variant::STRING ? String(*v) : String();
}

// Whether the text nests arrays and objects deeper than the limit, ignoring what is inside strings. Counted before parsing, so a
// message made of a million brackets costs a scan and not a parser's recursion.
static bool _nests_too_deep(const String &p_text, int p_limit) {
	int depth = 0;
	bool in_string = false;
	bool escaped = false;
	for (int i = 0; i < p_text.length(); i++) {
		const char32_t c = p_text[i];
		if (in_string) {
			if (escaped) {
				escaped = false;
			} else if (c == '\\') {
				escaped = true;
			} else if (c == '"') {
				in_string = false;
			}
		} else if (c == '"') {
			in_string = true;
		} else if (c == '{' || c == '[') {
			if (++depth > p_limit) {
				return true;
			}
		} else if (c == '}' || c == ']') {
			depth--;
		}
	}
	return false;
}

CdpSession::CdpSession(CdpServer *p_server, CdpPage *p_page, const CdpMethodTable *p_methods, uint32_t p_connection_id) {
	server = p_server;
	page = p_page;
	methods = p_methods;
	connection_id = p_connection_id;
	document_epoch = p_page->get_document_epoch();
}

void CdpSession::_send(const Dictionary &p_message) {
	server->send_text(connection_id, JSON::stringify(p_message, String(), false));
}

void CdpSession::set_domain_enabled(const String &p_domain, bool p_enabled) {
	if (p_enabled) {
		enabled_domains.insert(p_domain);
	} else {
		enabled_domains.erase(p_domain);
	}
}

void CdpSession::reset_document_state() {
	children_sent.clear();
}

void CdpSession::send_event(const String &p_method, const Dictionary &p_params) {
	const int dot = p_method.find_char('.');
	if (dot < 0 || !enabled_domains.has(p_method.substr(0, dot))) {
		return;
	}
	Dictionary message;
	message["method"] = p_method;
	message["params"] = p_params;
	_send(message);
}

void CdpSession::send_event_always(const String &p_method, const Dictionary &p_params) {
	Dictionary message;
	message["method"] = p_method;
	message["params"] = p_params;
	_send(message);
}

bool CdpSession::handle_message(const String &p_text) {
	Dictionary reply;
	Dictionary error;
	// What Chrome answers to a message it cannot read: an error with no id.
	if (_nests_too_deep(p_text, MAX_PARAMS_DEPTH)) {
		error["code"] = CDP_ERROR_PARSE;
		error["message"] = "Message is nested too deeply";
		reply["error"] = error;
		_send(reply);
		return ++bad_messages < 10;
	}
	const Variant parsed = JSON::parse_string(p_text);
	if (parsed.get_type() != Variant::DICTIONARY) {
		error["code"] = CDP_ERROR_PARSE;
		error["message"] = "Message must be a valid JSON object";
		reply["error"] = error;
		_send(reply);
		return ++bad_messages < 10;
	}
	const Dictionary message = parsed;
	int64_t id = 0;
	if (!cdp_get_int(message, "id", id)) {
		error["code"] = CDP_ERROR_INVALID_REQUEST;
		error["message"] = "Message must have integer 'id' property";
		reply["error"] = error;
		_send(reply);
		return ++bad_messages < 10;
	}
	reply["id"] = id;
	current_id = id;
	const Variant *method_value = message.getptr("method");
	if (!method_value || method_value->get_type() != Variant::STRING) {
		error["code"] = CDP_ERROR_INVALID_REQUEST;
		error["message"] = "Message must have string 'method' property";
		reply["error"] = error;
		_send(reply);
		return ++bad_messages < 10;
	}
	const String method = *method_value;
	// This listener has no child targets: a command addressed to a session of one finds none.
	if (message.has("sessionId") && !(message["sessionId"].get_type() == Variant::STRING && String(message["sessionId"]).is_empty())) {
		error["code"] = CDP_ERROR_SERVER;
		error["message"] = "Session with given id not found.";
		reply["error"] = error;
		_send(reply);
		return true;
	}
	Dictionary params;
	const Variant *params_value = message.getptr("params");
	if (params_value) {
		if (params_value->get_type() != Variant::DICTIONARY) {
			error["code"] = CDP_ERROR_INVALID_PARAMS;
			error["message"] = "Invalid parameters";
			reply["error"] = error;
			_send(reply);
			return true;
		}
		params = *params_value;
	}
	bad_messages = 0;
	CdpMethodTable::ConstIterator handler = methods->find(method);
	if (!handler) {
		error["code"] = CDP_ERROR_METHOD_NOT_FOUND;
		server->note_unknown_method(method);
		error["message"] = vformat("'%s' wasn't found", method.left(200));
		reply["error"] = error;
		_send(reply);
		return true;
	}
	// Godot's JSON reader turns a NUL (raw or as \\u0000) into U+FFFD and logs an error: a command would then act on a character nobody sent.
	if (p_text.contains("\\u0000") || p_text.contains_char(0)) {
		error["code"] = CDP_ERROR_INVALID_PARAMS;
		error["message"] = "A message cannot hold a NUL character";
		reply["error"] = error;
		_send(reply);
		return true;
	}
	CdpResponse response;
	handler->value(*this, params, response);
	if (response.deferred && !response.is_error()) {
		return true; // The command sends its answer itself, later.
	}
	if (response.is_error()) {
		error["code"] = response.error_code;
		error["message"] = response.error_message;
		reply["error"] = error;
	} else {
		reply["result"] = response.result;
	}
	_send(reply);
	return true;
}

void CdpSession::send_response(int64_t p_id, const CdpResponse &p_response) {
	Dictionary reply;
	reply["id"] = p_id;
	if (p_response.is_error()) {
		Dictionary error;
		error["code"] = p_response.error_code;
		error["message"] = p_response.error_message;
		reply["error"] = error;
	} else {
		reply["result"] = p_response.result;
	}
	_send(reply);
}

} // namespace HtmlUI
