/**************************************************************************/
/*  html_api_check.cpp                                                    */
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

#include "html_api_check.h"

#include "../language/lang_catalog.h"
#include "../language/lang_problems.h"
#include "../style/style_engine.h"

#include "core/error/error_macros.h"
#include "core/templates/hash_set.h"

namespace HtmlUI {

String api_did_you_mean(const String &p_name, const Vector<String> &p_candidates) {
	const Vector<String> nearest = lang_nearest_names(p_name, p_candidates, 1);
	return nearest.is_empty() ? String() : vformat(" Did you mean '%s'?", nearest[0]);
}

static const Vector<String> &_supported_properties() {
	static Vector<String> names;
	if (names.is_empty()) {
		for (const StringName &n : css_get_supported_properties()) {
			names.push_back(String(n));
		}
	}
	return names;
}

String api_css_property_hint(const String &p_name) {
	// backgroundColor and font_size are the spellings of other APIs (the DOM's style object, GDScript).
	String kebab;
	for (int i = 0; i < p_name.length(); i++) {
		const char32_t c = p_name[i];
		if (c == '_') {
			kebab += "-";
		} else if (c >= 'A' && c <= 'Z') {
			kebab += "-";
			kebab += String::chr(c + ('a' - 'A'));
		} else {
			kebab += String::chr(c);
		}
	}
	if (kebab != p_name && css_is_supported_property(StringName(kebab))) {
		return vformat(" Did you mean '%s'? CSS names use dashes.", kebab);
	}
	const String lower = p_name.to_lower();
	if (!lower.begins_with("-") && css_is_supported_property(StringName("-godot-" + lower))) {
		return vformat(" The engine's own property is '-godot-%s'.", lower);
	}
	return api_did_you_mean(lower, _supported_properties());
}

void api_check_option_keys(const char *p_method, const Dictionary &p_options, const Vector<String> &p_known) {
	for (const KeyValue<Variant, Variant> &kv : p_options) {
		const String key = String(kv.key);
		if (kv.key.get_type() != Variant::STRING && kv.key.get_type() != Variant::STRING_NAME) {
			WARN_PRINT(vformat("%s(): the option key %s is not a String. The options are: %s.", p_method, String(Variant(kv.key).get_construct_string()), String(", ").join(p_known)));
		} else if (!p_known.has(key)) {
			WARN_PRINT(vformat("%s(): there is no option \"%s\", so it is ignored. The options are: %s.%s", p_method, key, String(", ").join(p_known), api_did_you_mean(key, p_known)));
		}
	}
}

static const HashSet<String> &_known_event_types() {
	static HashSet<String> known;
	if (known.is_empty()) {
		for (const String &n : LangCatalog::get_event_names()) {
			known.insert(n);
		}
		// What the engine fires beyond the ones an on: attribute lists in the editor.
		for (const char *n : { "auxclick", "pointercancel", "pointerover", "pointerout", "pointerenter", "pointerleave", "gotpointercapture", "lostpointercapture",
					 "keypress", "beforeinput", "reset", "invalid", "select", "selectionchange", "toggle", "beforetoggle", "beforematch", "load", "error", "resize",
					 "animationstart", "animationiteration", "animationcancel", "transitionrun", "transitionstart", "transitioncancel", "drag", "dragenter", "dragleave",
					 "play", "pause", "ended", "timeupdate", "volumechange", "ratechange", "seeked", "fullscreenchange", "enterpictureinpicture", "compositionstart",
					 "compositionupdate", "compositionend", "copy", "cut", "paste", "touchstart", "touchmove", "touchend", "touchcancel" }) {
			known.insert(n);
		}
	}
	return known;
}

bool api_event_type_is_typo(const String &p_type, String &r_nearest) {
	const HashSet<String> &known = _known_event_types();
	if (p_type.is_empty() || known.has(p_type) || p_type.begins_with("-") || p_type.contains_char('-') || p_type.contains_char(':')) {
		return false; // -godot-pan and the like, and custom names with a dash or a colon, are never typos of a plain name
	}
	if (p_type.begins_with("on") && known.has(p_type.substr(2).to_lower())) {
		r_nearest = p_type.substr(2).to_lower(); // onclick: the attribute's name, not the event's
		return true;
	}
	int best = 3;
	for (const String &k : known) {
		const int d = lang_edit_distance(p_type, k);
		const int allowed = k.length() >= 8 ? 2 : 1; // a longer name has room for a second slip; `clicked` is not `click` with a typo
		if (d <= allowed && (d < best || (d == best && k < r_nearest))) {
			best = d;
			r_nearest = k;
		}
	}
	return best < 3;
}

} // namespace HtmlUI
