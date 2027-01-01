/**************************************************************************/
/*  html_devtools_codec.cpp                                               */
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

#include "html_devtools_codec.h"

#include "core/io/json.h"

namespace HtmlUI {

bool DevToolsCodec::is_allowed(const String &p_message) {
	if (p_message.length() > 40) {
		return false;
	}
	return p_message == "views" || p_message.begins_with("cdp_");
}

String DevToolsCodec::encode(const String &p_message, const Array &p_args) {
	Dictionary d;
	d["m"] = p_message;
	d["a"] = p_args;
	return JSON::stringify(d, String(), false);
}

// Only the kinds of value a JSON text holds are let in; a whole number becomes an integer.
static bool _clean(Variant &r_value, int p_depth) {
	if (p_depth > DevToolsCodec::MAX_DEPTH) {
		return false;
	}
	switch (r_value.get_type()) {
		case Variant::NIL:
		case Variant::BOOL:
		case Variant::INT:
		case Variant::STRING:
			return true;
		case Variant::FLOAT: {
			const double f = r_value;
			if (f == Math::floor(f) && Math::abs(f) < 9007199254740992.0) {
				r_value = (int64_t)f;
			}
			return true;
		}
		case Variant::ARRAY: {
			Array a = r_value;
			for (int i = 0; i < a.size(); i++) {
				Variant v = a[i];
				if (!_clean(v, p_depth + 1)) {
					return false;
				}
				a[i] = v;
			}
			return true;
		}
		case Variant::DICTIONARY: {
			Dictionary d = r_value;
			for (const Variant &key : d.get_key_list()) {
				if (key.get_type() != Variant::STRING) {
					return false;
				}
				Variant v = d[key];
				if (!_clean(v, p_depth + 1)) {
					return false;
				}
				d[key] = v;
			}
			return true;
		}
		default:
			return false;
	}
}

bool DevToolsCodec::decode(const String &p_text, String &r_message, Array &r_args) {
	r_message = String();
	r_args = Array();
	Variant parsed = JSON::parse_string(p_text);
	if (parsed.get_type() != Variant::DICTIONARY) {
		return false;
	}
	const Dictionary d = parsed;
	if (d.size() != 2 || d.get("m", Variant()).get_type() != Variant::STRING || d.get("a", Variant()).get_type() != Variant::ARRAY) {
		return false;
	}
	const String message = d["m"];
	Array args = d["a"];
	if (!is_allowed(message) || args.size() > MAX_ARGUMENTS) {
		return false;
	}
	Variant as_variant = args;
	if (!_clean(as_variant, 0)) {
		return false;
	}
	r_message = message;
	r_args = args;
	return true;
}

} // namespace HtmlUI
