/**************************************************************************/
/*  html_devtools_pairing.cpp                                             */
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

#include "html_devtools_pairing.h"

#if defined(DEBUG_ENABLED) || defined(HTML_UI_RELEASE_DEVTOOLS)

#include "core/config/project_settings.h"
#include "core/crypto/crypto_core.h"
#include "core/io/file_access.h"
#include "core/io/json.h"
#include "core/os/os.h"

namespace HtmlUI {

static String _random_hex(int p_bytes) {
	Vector<uint8_t> bytes;
	bytes.resize(p_bytes);
	if (CryptoCore::generate_random(bytes.ptrw(), p_bytes) != OK) {
		// The system has no random generator: a pairing that cannot be trusted is no pairing, so make one nobody can answer.
		return String();
	}
	return String::hex_encode_buffer(bytes.ptr(), p_bytes);
}

String DevToolsPairing::new_token() {
	return _random_hex(16);
}

String DevToolsPairing::new_nonce() {
	return _random_hex(16);
}

String DevToolsPairing::key_id(const String &p_token) {
	return p_token.sha256_text().left(16);
}

String DevToolsPairing::proof(const String &p_token, const String &p_nonce, bool p_from_game) {
	return (p_token + "|" + p_nonce + "|" + (p_from_game ? "game" : "editor")).sha256_text();
}

bool DevToolsPairing::equal(const String &p_a, const String &p_b) {
	if (p_a.length() != p_b.length()) {
		return false;
	}
	int difference = 0;
	for (int i = 0; i < p_a.length(); i++) {
		difference |= int(p_a[i]) ^ int(p_b[i]);
	}
	return difference == 0;
}

String DevToolsPairing::make_config(const String &p_token, bool p_debug, bool p_release_opt_in, const String &p_address) {
	Dictionary d;
	d["version"] = 1;
	d["debug"] = p_debug;
	if (!p_debug && p_release_opt_in) {
		d["release_opt_in"] = true;
	}
	if (!p_debug && p_release_opt_in && !p_address.is_empty()) {
		d["address"] = p_address;
	}
	d["token"] = p_token;
	return JSON::stringify(d, "\t", true);
}

String DevToolsPairing::parse_config(const String &p_text, String &r_problem, String *r_address) {
	Variant parsed = JSON::parse_string(p_text);
	if (parsed.get_type() != Variant::DICTIONARY) {
		r_problem = "the configuration is not JSON";
		return String();
	}
	const Dictionary d = parsed;
	if (!bool(d.get("debug", false)) && !bool(d.get("release_opt_in", false))) {
		r_problem = "the configuration is not for a debug export";
		return String();
	}
	const String token = d.get("token", String());
	if (token.length() < 32) {
		r_problem = "the configuration has no usable token";
		return String();
	}
	if (r_address) {
		*r_address = String();
		if (!bool(d.get("debug", false))) {
			const String address = d.get("address", String());
			if (!is_valid_address(address)) {
				r_problem = "a release export's configuration has no usable editor address";
				return String();
			}
			*r_address = address;
		}
	}
	return token;
}

bool DevToolsPairing::is_valid_address(const String &p_address) {
	const int colon = p_address.rfind_char(':');
	if (colon < 1 || p_address.length() > 255) {
		return false;
	}
	const String host = p_address.left(colon);
	const String port = p_address.substr(colon + 1);
	if (port.is_empty() || port.length() > 5 || !port.is_valid_int()) {
		return false;
	}
	for (int i = 0; i < port.length(); i++) {
		if (port[i] < '0' || port[i] > '9') {
			return false;
		}
	}
	if (port.to_int() < 1 || port.to_int() > 65535) {
		return false;
	}
	// A name or an IPv4 address: letters, digits, dots and hyphens. No IPv6 literal, no user, path or scheme: whatever goes in the file is a
	// place to connect to and nothing else.
	for (int i = 0; i < host.length(); i++) {
		const char32_t c = host[i];
		const bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '.' || c == '-';
		if (!ok) {
			return false;
		}
	}
	return true;
}

String DevToolsPairing::export_config(bool p_enabled, bool p_enabled_in_release, bool p_debug, String &r_token, String &r_message, const String &p_release_address) {
	r_token = String();
	r_message = String();
	if (!(p_debug ? p_enabled : p_enabled_in_release)) {
		return String();
	}
	if (!p_debug && !is_valid_address(p_release_address)) {
		r_message = vformat("DevTools was left out of this release export: \"%s\" is not an address (host:port) of the editor to connect to.", p_release_address);
		return String();
	}
	r_token = new_token();
	if (r_token.is_empty()) {
		r_message = "DevTools on the device was left out: the system gave no random numbers for its token.";
		return String();
	}
	if (p_debug) {
		r_message = "This export lets the editor of this project open Chrome DevTools on the game (elements, console and Godot expressions, and the project's HTML and CSS files patched from what is changed there). It connects to the editor's remote debugger, and only an editor that holds this export's token is answered.";
	} else {
		r_message = vformat("THIS RELEASE EXPORT CARRIES A DEVTOOLS TOKEN AND CONNECTS TO %s: the editor of this project can open Chrome DevTools on the game, read it, run expressions in it and have the project's files changed. Do not ship it to players.", p_release_address);
	}
	return make_config(r_token, p_debug, !p_debug, p_release_address);
}

void DevToolsPairing::set_token(const String &p_token, Source p_source) {
	token = p_token;
	source = p_token.is_empty() ? SOURCE_NONE : p_source;
	nonce = String();
	answered_nonce = String();
	paired = false;
	failures = 0;
}

void DevToolsPairing::load() {
	const String from_environment = OS::get_singleton()->get_environment(ENVIRONMENT_VARIABLE).strip_edges();
	if (from_environment.length() >= 32) {
		set_token(from_environment, SOURCE_ENVIRONMENT);
		return;
	}
	if (FileAccess::exists(PACK_FILE)) {
		String problem;
		const String from_pack = parse_config(FileAccess::get_file_as_string(PACK_FILE), problem);
		if (!from_pack.is_empty()) {
			set_token(from_pack, SOURCE_PACK);
		} else {
			WARN_PRINT(vformat("HtmlUI DevTools: %s, so it stays off.", problem));
		}
	}
}

void DevToolsPairing::load_release() {
	link_address = String();
	if (!FileAccess::exists(PACK_FILE)) {
		return; // The normal case: DevTools was not turned on for this export, and nothing more is read or done.
	}
	String problem, address;
	const String from_pack = parse_config(FileAccess::get_file_as_string(PACK_FILE), problem, &address);
	if (from_pack.is_empty() || address.is_empty()) {
		WARN_PRINT(vformat("HtmlUI DevTools: %s, so it stays off.", problem.is_empty() ? String("the configuration is not a release export's") : problem));
		return;
	}
	set_token(from_pack, SOURCE_PACK);
	link_address = address;
}

String DevToolsPairing::begin_challenge() {
	nonce = is_enabled() && !is_locked() ? new_nonce() : String();
	paired = false; // Whoever was paired is asked again.
	return nonce;
}

DevToolsPairing::Result DevToolsPairing::answer(const String &p_proof) {
	if (!is_enabled()) {
		return RESULT_NOT_ENABLED;
	}
	if (is_locked()) {
		return RESULT_LOCKED;
	}
	if (nonce.is_empty()) {
		return RESULT_NO_CHALLENGE;
	}
	const String asked = nonce;
	nonce = String(); // A challenge is answered once.
	if (!equal(p_proof, proof(token, asked, false))) {
		failures++;
		return is_locked() ? RESULT_LOCKED : RESULT_WRONG_PROOF;
	}
	failures = 0;
	paired = true;
	answered_nonce = asked;
	return RESULT_PAIRED;
}

String DevToolsPairing::get_game_proof() const {
	return paired ? proof(token, answered_nonce, true) : String();
}

void DevToolsPairing::unpair() {
	paired = false;
	nonce = String();
}

DevToolsPairing &DevToolsPairing::get_singleton() {
	static DevToolsPairing singleton;
	return singleton;
}

} // namespace HtmlUI

#endif // DEBUG_ENABLED || HTML_UI_RELEASE_DEVTOOLS
