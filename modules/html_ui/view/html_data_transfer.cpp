/**************************************************************************/
/*  html_data_transfer.cpp                                                */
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

#include "html_data_transfer.h"

#include "html_element.h"
#include "html_view.h"

#include "core/object/class_db.h"

String HtmlDataTransfer::normalize_type(const String &p_type) {
	const String t = p_type.strip_edges().to_lower();
	if (t == "text") {
		return "text/plain";
	}
	if (t == "url") {
		return "text/uri-list";
	}
	return t;
}

bool HtmlDataTransfer::is_valid_effect_allowed(const String &p_value) {
	static const char *ok[] = { "none", "copy", "copyLink", "copyMove", "link", "linkMove", "move", "all", "uninitialized" };
	for (const char *w : ok) {
		if (p_value == w) {
			return true;
		}
	}
	return false;
}

bool HtmlDataTransfer::is_valid_drop_effect(const String &p_value) {
	return p_value == "none" || p_value == "copy" || p_value == "link" || p_value == "move";
}

bool HtmlDataTransfer::effect_permits(const String &p_effect_allowed, const String &p_drop_effect) {
	if (p_drop_effect == "none") {
		return false;
	}
	if (p_effect_allowed == "uninitialized" || p_effect_allowed == "all") {
		return true;
	}
	if (p_effect_allowed == "none") {
		return false;
	}
	// copy, link, move and the pairs: the allowed value names the operations.
	return p_effect_allowed.to_lower().contains(p_drop_effect);
}

// The operation a drag starts from, as Chrome's DefaultOperationForDrag and the platform's key rules give it: Control asks for a
// copy, Shift for a move, Alt (or both) for a link, when the allowed effects permit it. Otherwise, with every effect allowed
// (`all`, or `uninitialized`, which allows all of them) a copy; else a move, then a copy, then a link.
String HtmlDataTransfer::default_drop_effect(const String &p_effect_allowed, bool p_ctrl, bool p_shift, bool p_alt) {
	if (p_effect_allowed == "none") {
		return "none";
	}
	const char *wanted = (p_ctrl && p_shift) || p_alt ? "link" : (p_ctrl ? "copy" : (p_shift ? "move" : nullptr));
	if (wanted && effect_permits(p_effect_allowed, wanted)) {
		return wanted;
	}
	if (p_effect_allowed == "all" || p_effect_allowed == "uninitialized") {
		return "copy";
	}
	static const char *order[] = { "move", "copy", "link" };
	for (const char *w : order) {
		if (effect_permits(p_effect_allowed, w)) {
			return w;
		}
	}
	return "none";
}

void HtmlDataTransfer::set_data(const String &p_type, const Variant &p_data) {
	const String t = normalize_type(p_type);
	ERR_FAIL_COND_MSG(t.is_empty(), "A data type must not be empty.");
	for (Entry &e : entries) {
		if (e.type == t) {
			e.data = p_data;
			return;
		}
	}
	Entry e;
	e.type = t;
	e.data = p_data;
	entries.push_back(e);
}

Variant HtmlDataTransfer::get_data(const String &p_type) const {
	const String t = normalize_type(p_type);
	for (const Entry &e : entries) {
		if (e.type == t) {
			return e.data;
		}
	}
	return Variant();
}

bool HtmlDataTransfer::has_data(const String &p_type) const {
	const String t = normalize_type(p_type);
	for (const Entry &e : entries) {
		if (e.type == t) {
			return true;
		}
	}
	return false;
}

void HtmlDataTransfer::clear_data(const String &p_type) {
	if (p_type.is_empty()) {
		entries.clear();
		return;
	}
	const String t = normalize_type(p_type);
	for (int i = 0; i < entries.size(); i++) {
		if (entries[i].type == t) {
			entries.remove_at(i);
			return;
		}
	}
}

PackedStringArray HtmlDataTransfer::get_types() const {
	PackedStringArray out;
	for (const Entry &e : entries) {
		out.push_back(e.type);
	}
	return out;
}

void HtmlDataTransfer::set_effect_allowed(const String &p_value) {
	ERR_FAIL_COND_MSG(!is_valid_effect_allowed(p_value), vformat("'%s' is not an effect_allowed value (none, copy, copyLink, copyMove, link, linkMove, move, all, uninitialized).", p_value));
	effect_allowed = p_value;
}

void HtmlDataTransfer::set_drop_effect(const String &p_value) {
	ERR_FAIL_COND_MSG(!is_valid_drop_effect(p_value), vformat("'%s' is not a drop_effect value (none, copy, link, move).", p_value));
	drop_effect = p_value;
}

void HtmlDataTransfer::set_drag_image(const Ref<HtmlElement> &p_element, const Vector2 &p_offset) {
	if (p_element.is_null() || !p_element->is_valid()) {
		image_set = false;
		image_node = HtmlUI::INVALID_NODE;
		return;
	}
	image_set = true;
	image_node = p_element->get_node();
	image_generation = p_element->get_generation();
	image_offset = p_offset;
}

Ref<HtmlElement> HtmlDataTransfer::get_source() const {
	HtmlView *view = ObjectDB::get_instance<HtmlView>(view_id);
	if (!view || source == HtmlUI::INVALID_NODE) {
		return Ref<HtmlElement>();
	}
	return view->get_element_handle(source, source_generation);
}

void HtmlDataTransfer::set_source(ObjectID p_view, HtmlUI::NodeId p_node, uint32_t p_generation) {
	view_id = p_view;
	source = p_node;
	source_generation = p_generation;
}

Ref<HtmlDataTransfer> HtmlDataTransfer::from_variant(const Variant &p_data) {
	Ref<HtmlDataTransfer> existing = p_data;
	if (existing.is_valid()) {
		return existing;
	}
	Ref<HtmlDataTransfer> dt;
	dt.instantiate();
	dt->set_data("application/x-godot-variant", p_data);
	if (p_data.get_type() == Variant::STRING || p_data.get_type() == Variant::STRING_NAME) {
		dt->set_data("text/plain", p_data);
	} else if (p_data.get_type() == Variant::DICTIONARY) {
		const Dictionary d = p_data;
		for (const Variant &k : d.get_key_list()) {
			if (k.get_type() == Variant::STRING || k.get_type() == Variant::STRING_NAME) {
				const String key = String(k);
				if (!key.is_empty() && key != "application/x-godot-variant") {
					dt->set_data(key, d[k]);
				}
			}
		}
	}
	return dt;
}

void HtmlDataTransfer::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_data", "type", "data"), &HtmlDataTransfer::set_data);
	ClassDB::bind_method(D_METHOD("get_data", "type"), &HtmlDataTransfer::get_data);
	ClassDB::bind_method(D_METHOD("has_data", "type"), &HtmlDataTransfer::has_data);
	ClassDB::bind_method(D_METHOD("clear_data", "type"), &HtmlDataTransfer::clear_data, DEFVAL(String()));
	ClassDB::bind_method(D_METHOD("get_types"), &HtmlDataTransfer::get_types);
	ClassDB::bind_method(D_METHOD("set_effect_allowed", "value"), &HtmlDataTransfer::set_effect_allowed);
	ClassDB::bind_method(D_METHOD("get_effect_allowed"), &HtmlDataTransfer::get_effect_allowed);
	ClassDB::bind_method(D_METHOD("set_drop_effect", "value"), &HtmlDataTransfer::set_drop_effect);
	ClassDB::bind_method(D_METHOD("get_drop_effect"), &HtmlDataTransfer::get_drop_effect);
	ClassDB::bind_method(D_METHOD("set_drag_image", "element", "offset"), &HtmlDataTransfer::set_drag_image, DEFVAL(Vector2()));
	ClassDB::bind_method(D_METHOD("get_source"), &HtmlDataTransfer::get_source);

	ClassDB::bind_method(D_METHOD("set_glide", "glide"), &HtmlDataTransfer::set_glide_msec);
	ClassDB::bind_method(D_METHOD("get_glide"), &HtmlDataTransfer::get_glide_msec);
	ClassDB::bind_method(D_METHOD("set_weight", "weight"), &HtmlDataTransfer::set_weight);
	ClassDB::bind_method(D_METHOD("get_weight"), &HtmlDataTransfer::get_weight);
	ClassDB::bind_method(D_METHOD("set_pull", "pull"), &HtmlDataTransfer::set_pull);
	ClassDB::bind_method(D_METHOD("get_pull"), &HtmlDataTransfer::get_pull);
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "glide", PROPERTY_HINT_RANGE, "-1,1000,1,or_greater,suffix:ms"), "set_glide", "get_glide");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "weight", PROPERTY_HINT_RANGE, "-1,1,0.01"), "set_weight", "get_weight");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "pull", PROPERTY_HINT_RANGE, "-1,1,0.01"), "set_pull", "get_pull");
	ADD_PROPERTY(PropertyInfo(Variant::PACKED_STRING_ARRAY, "types"), "", "get_types");
	ADD_PROPERTY(PropertyInfo(Variant::STRING, "effect_allowed", PROPERTY_HINT_ENUM, "none,copy,copyLink,copyMove,link,linkMove,move,all,uninitialized"), "set_effect_allowed", "get_effect_allowed");
	ADD_PROPERTY(PropertyInfo(Variant::STRING, "drop_effect", PROPERTY_HINT_ENUM, "none,copy,link,move"), "set_drop_effect", "get_drop_effect");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "source", PROPERTY_HINT_RESOURCE_TYPE, "HtmlElement"), "", "get_source");
}
