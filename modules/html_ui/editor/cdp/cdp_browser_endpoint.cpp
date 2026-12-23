/**************************************************************************/
/*  cdp_browser_endpoint.cpp                                              */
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

#include "cdp_page.h"
#include "cdp_server.h"
#include "cdp_session.h"

#include "core/crypto/crypto_core.h"
#include "core/io/json.h"
#include "core/version.h"

// The browser endpoint of the DevTools listener (/devtools/browser/<id>, the `webSocketDebuggerUrl` of /json/version). A tool that attaches to a
// browser rather than to one page (chrome-devtools-mcp --browserUrl, Puppeteer's connect()) opens this one WebSocket, asks the Target domain
// which pages there are and attaches to each with `flatten`: from then on every message carries a `sessionId` and each session is a page's
// own session, the same CdpSession the per-page endpoint makes. What a session says is sent here tagged with its id.
//
// Nothing here runs JavaScript: a page of this listener has none, and Runtime.evaluate and callFunctionOn say so as a CDP error.

namespace HtmlUI {

void CdpServer::_list_targets(Vector<CdpRelay::Target> &r_targets) const {
	// The game that runs is what was started last: its pages come first, as in /json/list.
	if (relay) {
		relay->get_relay_targets(r_targets);
	}
	if (page) {
		CdpRelay::Target t;
		t.id = target_id;
		t.title = page->get_page_title();
		t.url = page->get_page_url();
		r_targets.push_back(t);
	}
}

Dictionary CdpServer::_browser_target_info(const CdpRelay::Target &p_target) const {
	bool attached = false;
	for (const Connection *c : connections) {
		if (c->parent != 0 && !c->dead && c->target == p_target.id) {
			attached = true;
			break;
		}
	}
	Dictionary info;
	info["targetId"] = p_target.id;
	info["type"] = "page";
	info["title"] = p_target.title;
	info["url"] = p_target.url;
	info["attached"] = attached;
	info["canAccessOpener"] = false;
	return info;
}

CdpServer::Connection *CdpServer::_find_session(Connection *p_browser, const String &p_session_id) {
	for (Connection *c : connections) {
		if (c->parent == p_browser->id && !c->dead && c->session_id == p_session_id) {
			return c;
		}
	}
	return nullptr;
}

// ---- Sending ----

void CdpServer::_browser_send(Connection *p_browser, const Dictionary &p_message) {
	if (p_browser->dead || p_browser->state != Connection::STATE_WEBSOCKET) {
		return;
	}
	const CharString utf8 = JSON::stringify(p_message, String(), false).utf8();
	_send_frame(p_browser, 1, (const uint8_t *)utf8.get_data(), utf8.length());
}

void CdpServer::_browser_reply(Connection *p_browser, int64_t p_id, const Dictionary &p_result) {
	Dictionary message;
	message["id"] = p_id;
	message["result"] = p_result;
	_browser_send(p_browser, message);
}

void CdpServer::_browser_error(Connection *p_browser, int64_t p_id, int p_code, const String &p_message) {
	Dictionary error;
	error["code"] = p_code;
	error["message"] = p_message;
	Dictionary message;
	if (p_id >= 0) {
		message["id"] = p_id;
	}
	message["error"] = error;
	_browser_send(p_browser, message);
}

void CdpServer::_browser_event(Connection *p_browser, const String &p_method, const Dictionary &p_params) {
	Dictionary message;
	message["method"] = p_method;
	message["params"] = p_params;
	_browser_send(p_browser, message);
}

// ---- Sessions ----

CdpServer::Connection *CdpServer::_attach(Connection *p_browser, const CdpRelay::Target &p_target, String &r_error) {
	const bool own = p_target.id == target_id;
	if (own ? sessions >= MAX_SESSIONS : relayed >= MAX_RELAYED) {
		r_error = "Too many DevTools sessions";
		return nullptr;
	}
	uint8_t random[16];
	if (CryptoCore::generate_random(random, sizeof(random)) != OK) {
		r_error = "No random numbers for a session id";
		return nullptr;
	}
	Connection *c = memnew(Connection);
	c->id = next_connection_id++;
	c->state = Connection::STATE_WEBSOCKET;
	c->parent = p_browser->id;
	c->session_id = String::hex_encode_buffer(random, sizeof(random)).to_upper();
	c->target = p_target.id;
	if (own) {
		c->session = memnew(CdpSession(this, page, &methods, c->id));
		sessions++;
		connections.push_back(c);
	} else {
		// The relay answers later through relay_text() with this connection's id, so the connection is there first.
		connections.push_back(c);
		c->relayed = true;
		relayed++;
		if (!relay || !relay->relay_open(c->id, p_target.id)) {
			c->relayed = false;
			relayed--;
			connections.erase(c);
			memdelete(c);
			r_error = "The page went away";
			return nullptr;
		}
	}
	Dictionary params;
	params["sessionId"] = c->session_id;
	params["targetInfo"] = _browser_target_info(p_target);
	params["waitingForDebugger"] = false;
	_browser_event(p_browser, "Target.attachedToTarget", params);
	return c;
}

void CdpServer::_detach(Connection *p_session, bool p_tell) {
	if (p_session->dead) {
		return;
	}
	_end_session(p_session);
	p_session->dead = true;
	Connection *browser = _find(p_session->parent);
	if (p_tell && browser && !browser->dead) {
		Dictionary params;
		params["sessionId"] = p_session->session_id;
		params["targetId"] = p_session->target;
		_browser_event(browser, "Target.detachedFromTarget", params);
	}
}

// Targets that came, changed or went since the client was told (setDiscoverTargets), and the ones to attach to (setAutoAttach).
void CdpServer::_browser_sync(Connection *p_browser) {
	Connection *b = p_browser;
	if (!b->discover && !b->auto_attach) {
		return;
	}
	Vector<CdpRelay::Target> targets;
	_list_targets(targets);
	if (b->discover) {
		HashMap<String, String> now;
		for (const CdpRelay::Target &t : targets) {
			const String signature = t.title + "\n" + t.url;
			now[t.id] = signature;
			const String *old = b->known.getptr(t.id);
			Dictionary params;
			if (!old) {
				params["targetInfo"] = _browser_target_info(t);
				_browser_event(b, "Target.targetCreated", params);
			} else if (*old != signature) {
				params["targetInfo"] = _browser_target_info(t);
				_browser_event(b, "Target.targetInfoChanged", params);
			}
		}
		for (const KeyValue<String, String> &kv : b->known) {
			if (!now.has(kv.key)) {
				Dictionary params;
				params["targetId"] = kv.key;
				_browser_event(b, "Target.targetDestroyed", params);
			}
		}
		b->known = now;
	}
	if (b->auto_attach) {
		HashSet<String> present;
		for (const CdpRelay::Target &t : targets) {
			present.insert(t.id);
			if (!b->auto_attached.has(t.id)) {
				String error;
				if (_attach(b, t, error)) {
					b->auto_attached.insert(t.id);
				}
			}
		}
		// A target that is gone may come again with its id (a page loaded again): it is attached again then.
		Vector<String> gone;
		for (const String &id : b->auto_attached) {
			if (!present.has(id)) {
				gone.push_back(id);
			}
		}
		for (const String &id : gone) {
			b->auto_attached.erase(id);
		}
	}
}

// ---- Commands ----

bool CdpServer::_browser_command(Connection *p_browser, int64_t p_id, const String &p_method, const Dictionary &p_params) {
	Connection *b = p_browser;
	Dictionary result;
	if (p_method == "Browser.getVersion") {
		result["protocolVersion"] = "1.3";
		result["product"] = "Godot/" + String(GODOT_VERSION_FULL_BUILD);
		result["revision"] = "";
		result["userAgent"] = "Godot UI main screen";
		result["jsVersion"] = "";
	} else if (p_method == "Browser.close") {
		_browser_error(b, p_id, CDP_ERROR_SERVER, "The editor is not closed from DevTools.");
		return true;
	} else if (p_method == "Browser.setDownloadBehavior" || p_method == "Target.activateTarget" || p_method == "Target.setRemoteLocations" || p_method == "Target.autoAttachRelated") {
		// Nothing to switch: a page has no downloads, and there is one window.
	} else if (p_method == "Target.getBrowserContexts") {
		result["browserContextIds"] = Array(); // Only the default context.
	} else if (p_method == "Target.getTargets") {
		Vector<CdpRelay::Target> targets;
		_list_targets(targets);
		Array infos;
		for (const CdpRelay::Target &t : targets) {
			infos.push_back(_browser_target_info(t));
		}
		result["targetInfos"] = infos;
	} else if (p_method == "Target.getTargetInfo") {
		const String id = cdp_get_string(p_params, "targetId");
		Vector<CdpRelay::Target> targets;
		_list_targets(targets);
		for (const CdpRelay::Target &t : targets) {
			if (t.id == id) {
				result["targetInfo"] = _browser_target_info(t);
			}
		}
		if (!result.has("targetInfo")) {
			_browser_error(b, p_id, CDP_ERROR_SERVER, "No target with given id found");
			return true;
		}
	} else if (p_method == "Target.setDiscoverTargets") {
		b->discover = cdp_get_bool(p_params, "discover");
		b->known.clear();
		_browser_sync(b); // The targets there are come first, as events, before the answer.
	} else if (p_method == "Target.setAutoAttach") {
		if (cdp_get_bool(p_params, "autoAttach") && !cdp_get_bool(p_params, "flatten", false)) {
			_browser_error(b, p_id, CDP_ERROR_SERVER, "Only flat sessions are supported: set flatten to true.");
			return true;
		}
		b->auto_attach = cdp_get_bool(p_params, "autoAttach");
		if (!b->auto_attach) {
			b->auto_attached.clear();
		}
		_browser_sync(b);
	} else if (p_method == "Target.attachToTarget") {
		if (!cdp_get_bool(p_params, "flatten", false)) {
			_browser_error(b, p_id, CDP_ERROR_SERVER, "Only flat sessions are supported: set flatten to true.");
			return true;
		}
		const String id = cdp_get_string(p_params, "targetId");
		Vector<CdpRelay::Target> targets;
		_list_targets(targets);
		for (const CdpRelay::Target &t : targets) {
			if (t.id != id) {
				continue;
			}
			String error;
			Connection *session = _attach(b, t, error);
			if (!session) {
				_browser_error(b, p_id, CDP_ERROR_SERVER, error);
				return true;
			}
			result["sessionId"] = session->session_id;
		}
		if (!result.has("sessionId")) {
			_browser_error(b, p_id, CDP_ERROR_SERVER, "No target with given id found");
			return true;
		}
	} else if (p_method == "Target.detachFromTarget") {
		Connection *session = _find_session(b, cdp_get_string(p_params, "sessionId"));
		if (!session) {
			_browser_error(b, p_id, CDP_ERROR_SERVER, "Session with given id not found.");
			return true;
		}
		_detach(session, true);
	} else if (p_method == "Target.closeTarget") {
		result["success"] = false; // A page of a game or of the UI screen is not closed from outside.
	} else if (p_method == "Target.createTarget" || p_method == "Target.createBrowserContext" || p_method == "Target.disposeBrowserContext") {
		_browser_error(b, p_id, CDP_ERROR_SERVER, "This listener serves the pages that are open in the editor and in the game that runs; it opens no new ones.");
		return true;
	} else {
		return false;
	}
	_browser_reply(b, p_id, result);
	return true;
}

// The text of a message without its sessionId. A client writes the id as one more member of the object, so the member is cut out of the text
// itself (the parameters, some of them large, are not parsed and written again); a message that has it another way is written again.
static String _without_session_id(const String &p_text, const Dictionary &p_message, const String &p_session_id) {
	const String member = "\"sessionId\":\"" + p_session_id + "\"";
	const int at = p_text.find(member);
	if (at >= 0 && p_text.find(member, at + 1) < 0) {
		if (at > 0 && p_text[at - 1] == ',') {
			return p_text.left(at - 1) + p_text.substr(at + member.length());
		}
		if (at + member.length() < p_text.length() && p_text[at + member.length()] == ',') {
			return p_text.left(at) + p_text.substr(at + member.length() + 1);
		}
	}
	Dictionary copy = p_message.duplicate();
	copy.erase("sessionId");
	return JSON::stringify(copy, String(), false);
}

bool CdpServer::_browser_message(Connection *p_browser, const String &p_text) {
	Connection *b = p_browser;
	if (cdp_nests_too_deep(p_text, CdpSession::MAX_PARAMS_DEPTH)) {
		_browser_error(b, -1, CDP_ERROR_PARSE, "Message is nested too deeply");
		return ++b->bad_messages < 10;
	}
	const Variant parsed = JSON::parse_string(p_text);
	if (parsed.get_type() != Variant::DICTIONARY) {
		_browser_error(b, -1, CDP_ERROR_PARSE, "Message must be a valid JSON object");
		return ++b->bad_messages < 10;
	}
	const Dictionary message = parsed;
	int64_t id = 0;
	if (!cdp_get_int(message, "id", id)) {
		_browser_error(b, -1, CDP_ERROR_INVALID_REQUEST, "Message must have integer 'id' property");
		return ++b->bad_messages < 10;
	}
	const Variant *method_value = message.getptr("method");
	if (!method_value || method_value->get_type() != Variant::STRING) {
		_browser_error(b, id, CDP_ERROR_INVALID_REQUEST, "Message must have string 'method' property");
		return ++b->bad_messages < 10;
	}
	const String method = *method_value;
	const Variant *session_value = message.getptr("sessionId");
	if (session_value && !(session_value->get_type() == Variant::STRING && String(*session_value).is_empty())) {
		const String session_id = session_value->get_type() == Variant::STRING ? String(*session_value) : String();
		Connection *session = _find_session(b, session_id);
		if (!session) {
			// What Chrome answers (and with the session id, so the client finds who asked).
			Dictionary error;
			error["code"] = -32001;
			error["message"] = "Session with given id not found.";
			Dictionary reply;
			reply["id"] = id;
			reply["sessionId"] = session_id;
			reply["error"] = error;
			_browser_send(b, reply);
			return true;
		}
		b->bad_messages = 0;
		const String text = _without_session_id(p_text, message, session_id);
		if (session->relayed) {
			relay->relay_receive(session->id, text);
		} else if (session->session && !session->session->handle_message(text)) {
			_detach(session, true);
		}
		return true;
	}
	Dictionary params;
	const Variant *params_value = message.getptr("params");
	if (params_value) {
		if (params_value->get_type() != Variant::DICTIONARY) {
			_browser_error(b, id, CDP_ERROR_INVALID_PARAMS, "Invalid parameters");
			return true;
		}
		params = *params_value;
	}
	b->bad_messages = 0;
	if (!_browser_command(b, id, method, params)) {
		note_unknown_method(method);
		_browser_error(b, id, CDP_ERROR_METHOD_NOT_FOUND, vformat("'%s' wasn't found", method.left(200)));
	}
	return true;
}

} // namespace HtmlUI
