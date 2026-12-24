/**************************************************************************/
/*  html_data_transfer.h                                                  */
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

#include "../dom/html_dom.h"

#include "core/object/ref_counted.h"
#include "core/templates/hash_map.h"
#include "core/variant/variant.h"

class HtmlElement;

// The data of one drag and drop (HTML Standard section 6.11, the DataTransfer interface), shared by every event of the
// drag: dragstart fills it, the others read it. Unlike a browser's it holds any Variant (Objects and Resources too) and
// stays readable in every drag event, so a target can look at the item to decide whether it takes it. A drag that crosses
// into or out of a normal Control hands the Control this object as the `data` of `_can_drop_data` / `_drop_data`.
class HtmlDataTransfer : public RefCounted {
	GDCLASS(HtmlDataTransfer, RefCounted);

	struct Entry {
		String type;
		Variant data;
	};
	Vector<Entry> entries; // in the order they were set

	String effect_allowed = "uninitialized";
	String drop_effect = "none";

	ObjectID view_id;
	HtmlUI::NodeId source = HtmlUI::INVALID_NODE;
	uint32_t source_generation = 0;
	HtmlUI::NodeId image_node = HtmlUI::INVALID_NODE;
	uint32_t image_generation = 0;
	Vector2 image_offset;
	bool image_set = false;
	// How this drag's picture moves; below 0 is what the view says.
	double glide = -1; // seconds
	float weight = -1;
	float pull = -1;

protected:
	static void _bind_methods();

public:
	// The format a type name is stored under: lower case, with the two legacy names mapped as the spec does.
	static String normalize_type(const String &p_type);
	static bool is_valid_effect_allowed(const String &p_value);
	static bool is_valid_drop_effect(const String &p_value);
	// Whether an operation (copy, move, link) is permitted by an effectAllowed value.
	static bool effect_permits(const String &p_effect_allowed, const String &p_drop_effect);
	// The operation a dragover starts with: effectAllowed narrowed by the modifier keys (ctrl copies, shift moves,
	// alt links), the way browsers choose it.
	static String default_drop_effect(const String &p_effect_allowed, bool p_ctrl, bool p_shift, bool p_alt);

	void set_data(const String &p_type, const Variant &p_data);
	Variant get_data(const String &p_type) const;
	bool has_data(const String &p_type) const;
	void clear_data(const String &p_type = String());
	PackedStringArray get_types() const;

	void set_effect_allowed(const String &p_value);
	String get_effect_allowed() const { return effect_allowed; }
	void set_drop_effect(const String &p_value);
	String get_drop_effect() const { return drop_effect; }

	void set_drag_image(const Ref<HtmlElement> &p_element, const Vector2 &p_offset = Vector2());
	bool has_drag_image() const { return image_set; }
	HtmlUI::NodeId get_image_node() const { return image_node; }
	uint32_t get_image_generation() const { return image_generation; }
	Vector2 get_image_offset() const { return image_offset; }

	void set_glide(double p_seconds) { glide = p_seconds; }
	double get_glide() const { return glide; }
	// Script times are milliseconds; below 0 the view decides.
	void set_glide_msec(double p_msec) { glide = p_msec < 0 ? -1.0 : p_msec / 1000.0; }
	double get_glide_msec() const { return glide < 0 ? -1.0 : glide * 1000.0; }
	void set_weight(float p_weight) { weight = p_weight; }
	float get_weight() const { return weight; }
	void set_pull(float p_pull) { pull = p_pull; }
	float get_pull() const { return pull; }

	// The element being dragged; null for a drag that started outside the page.
	Ref<HtmlElement> get_source() const;
	void set_source(ObjectID p_view, HtmlUI::NodeId p_node, uint32_t p_generation);
	HtmlUI::NodeId get_source_node() const { return source; }
	uint32_t get_source_generation() const { return source_generation; }
	ObjectID get_view_id() const { return view_id; }

	// Wraps what a Control dragged: an HtmlDataTransfer passes through; any other value becomes
	// "application/x-godot-variant", plus "text/plain" for a String and one entry per String key of a Dictionary.
	static Ref<HtmlDataTransfer> from_variant(const Variant &p_data);
};
