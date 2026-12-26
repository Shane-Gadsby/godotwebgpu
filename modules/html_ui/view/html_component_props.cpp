/**************************************************************************/
/*  html_component_props.cpp                                              */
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

#include "html_component_props.h"

#include "../style/stylesheet_variables.h"

#include "core/io/json.h"
#include "core/io/resource_loader.h"
#include "core/object/class_db.h"

using namespace HtmlUI;

String ComponentProps::normalise_attribute(const String &p_attribute) {
	return p_attribute.to_lower().replace_char('_', '-');
}

String ComponentProps::attribute_for(const String &p_variable) {
	return p_variable.to_snake_case().replace_char('_', '-');
}

void ComponentProps::collect(const Ref<Script> &p_script, Vector<ComponentExport> &r_exports, bool p_with_defaults) {
	r_exports.clear();
	if (p_script.is_null()) {
		return;
	}
	if (p_with_defaults) {
		p_script->update_exports(); // The editor's reading of the initial values (a no-op for a script that has none to give).
	}
	List<PropertyInfo> list;
	p_script->get_script_property_list(&list);
	for (const PropertyInfo &p : list) {
		if (!(p.usage & PROPERTY_USAGE_SCRIPT_VARIABLE) || !(p.usage & PROPERTY_USAGE_EDITOR) || (p.usage & (PROPERTY_USAGE_CATEGORY | PROPERTY_USAGE_GROUP | PROPERTY_USAGE_SUBGROUP))) {
			continue;
		}
		if (p.name.is_empty() || p.name.contains_char('/') || p.name == "host") {
			continue;
		}
		ComponentExport e;
		e.name = p.name;
		e.attribute = attribute_for(p.name);
		e.type = p.type;
		e.is_variant = p.type == Variant::NIL;
		e.hint = p.hint;
		e.hint_string = p.hint_string;
		e.class_name = p.class_name;
		e.usage = p.usage;
		e.has_default = p_with_defaults && p_script->get_property_default_value(p.name, e.default_value);
		bool replaced = false;
		for (int i = 0; i < r_exports.size(); i++) {
			if (r_exports[i].attribute == e.attribute) {
				r_exports.write[i] = e;
				replaced = true;
			}
		}
		if (!replaced) {
			r_exports.push_back(e);
		}
	}
}

const ComponentExport *ComponentProps::find(const Vector<ComponentExport> &p_exports, const String &p_attribute) {
	if (p_exports.is_empty()) {
		return nullptr;
	}
	const String want = normalise_attribute(p_attribute);
	for (const ComponentExport &e : p_exports) {
		if (e.attribute == want) {
			return &e;
		}
	}
	return nullptr;
}

// ---------------------------------------------------------------------------------------------------------------------
// Types

static String type_noun(Variant::Type p_type) {
	switch (p_type) {
		case Variant::BOOL:
			return "a bool";
		case Variant::INT:
			return "an int";
		case Variant::FLOAT:
			return "a float";
		case Variant::STRING:
			return "a String";
		case Variant::COLOR:
			return "a Color";
		case Variant::ARRAY:
			return "an Array";
		case Variant::OBJECT:
			return "an Object";
		default: {
			const String n = Variant::get_type_name(p_type);
			return (n.is_empty() || !String("AEIOU").contains_char(n[0]) ? "a " : "an ") + n;
		}
	}
}

String ComponentProps::describe_type(const ComponentExport &p_export) {
	if (p_export.is_variant) {
		return "a Variant";
	}
	if (p_export.type == Variant::OBJECT && !p_export.class_name.is_empty()) {
		return "a " + String(p_export.class_name);
	}
	return type_noun(p_export.type);
}

bool ComponentProps::get_enum(const ComponentExport &p_export, Vector<String> &r_names, Vector<int64_t> &r_values) {
	r_names.clear();
	r_values.clear();
	if (p_export.hint != PROPERTY_HINT_ENUM || (p_export.type != Variant::INT && p_export.type != Variant::STRING)) {
		return false;
	}
	int64_t next = 0;
	for (const String &part : p_export.hint_string.split(",", false)) {
		const int colon = part.rfind_char(':');
		String name = part;
		if (colon >= 0) {
			name = part.left(colon);
			next = part.substr(colon + 1).to_int();
		}
		r_names.push_back(name.strip_edges());
		r_values.push_back(next);
		next++;
	}
	return !r_names.is_empty();
}

static String enum_key(const String &p_name) {
	return p_name.strip_edges().to_lower().replace_char('-', '_').replace_char(' ', '_');
}

bool ComponentProps::is_text_type(const ComponentExport &p_export) {
	if (p_export.is_variant) {
		return true;
	}
	switch (p_export.type) {
		case Variant::BOOL:
		case Variant::INT:
		case Variant::FLOAT:
		case Variant::STRING:
		case Variant::STRING_NAME:
		case Variant::NODE_PATH:
		case Variant::COLOR:
		case Variant::VECTOR2:
		case Variant::VECTOR2I:
		case Variant::VECTOR3:
		case Variant::VECTOR3I:
		case Variant::VECTOR4:
		case Variant::VECTOR4I:
		case Variant::RECT2:
		case Variant::RECT2I:
		case Variant::ARRAY:
		case Variant::DICTIONARY:
		case Variant::PACKED_STRING_ARRAY:
		case Variant::PACKED_INT32_ARRAY:
		case Variant::PACKED_INT64_ARRAY:
		case Variant::PACKED_FLOAT32_ARRAY:
		case Variant::PACKED_FLOAT64_ARRAY:
			return true;
		default:
			return false;
	}
}

// ---------------------------------------------------------------------------------------------------------------------
// Text to value

static int vector_size(Variant::Type p_type) {
	switch (p_type) {
		case Variant::VECTOR2:
		case Variant::VECTOR2I:
			return 2;
		case Variant::VECTOR3:
		case Variant::VECTOR3I:
			return 3;
		case Variant::VECTOR4:
		case Variant::VECTOR4I:
		case Variant::RECT2:
		case Variant::RECT2I:
			return 4;
		default:
			return 0;
	}
}

static bool is_integer_vector(Variant::Type p_type) {
	return p_type == Variant::VECTOR2I || p_type == Variant::VECTOR3I || p_type == Variant::VECTOR4I || p_type == Variant::RECT2I;
}

static String quote(const String &p_text) {
	return "\"" + p_text + "\"";
}

bool ComponentProps::from_text(const ComponentExport &p_export, const String &p_text, Variant &r_value, String &r_what, String &r_fix, bool p_sandbox) {
	const String t = p_text.strip_edges();
	const String noun = describe_type(p_export);
	if (p_export.is_variant) {
		r_value = p_text;
		return true;
	}
	switch (p_export.type) {
		case Variant::BOOL: {
			const String l = t.to_lower();
			if (l.is_empty() || l == "true" || l == "1" || l == "yes" || l == "on" || l == p_export.attribute) {
				r_value = true;
				return true;
			}
			if (l == "false" || l == "0" || l == "no" || l == "off") {
				r_value = false;
				return true;
			}
			r_what = vformat("%s is not a bool, which '%s' is.", quote(p_text), String(p_export.name));
			r_fix = vformat("Write %s, %s, or the attribute with no value.", quote("true"), quote("false"));
			return false;
		}
		case Variant::INT: {
			Vector<String> names;
			Vector<int64_t> values;
			if (get_enum(p_export, names, values)) {
				const String key = enum_key(t);
				for (int i = 0; i < names.size(); i++) {
					if (enum_key(names[i]) == key) {
						r_value = values[i];
						return true;
					}
				}
				if (t.is_valid_int()) {
					r_value = t.to_int();
					return true;
				}
				r_what = vformat("%s is not one of the values of '%s'.", quote(p_text), String(p_export.name));
				r_fix = "Write one of: " + String(", ").join(names) + ".";
				return false;
			}
			if (t.is_valid_int()) {
				r_value = t.to_int();
				return true;
			}
			r_what = vformat("%s is not %s, which '%s' is.", quote(p_text), "an int", String(p_export.name));
			r_fix = "Write a whole number, such as 3 or -2.";
			return false;
		}
		case Variant::FLOAT: {
			if (t.is_valid_float()) {
				r_value = t.to_float();
				return true;
			}
			r_what = vformat("%s is not %s, which '%s' is.", quote(p_text), "a float", String(p_export.name));
			r_fix = "Write a number, such as 0.5 or 12.";
			return false;
		}
		case Variant::STRING: {
			r_value = p_text;
			return true;
		}
		case Variant::STRING_NAME: {
			r_value = StringName(p_text);
			return true;
		}
		case Variant::NODE_PATH: {
			r_value = NodePath(p_text);
			return true;
		}
		case Variant::COLOR: {
			Color c;
			if (StylesheetVariables::parse_color_text(t, c)) {
				r_value = c;
				return true;
			}
			r_what = vformat("%s is not a color, which '%s' is.", quote(p_text), String(p_export.name));
			r_fix = "Write a CSS color: #rrggbb, #rrggbbaa, rgb(...) or a name such as tomato.";
			return false;
		}
		case Variant::VECTOR2:
		case Variant::VECTOR2I:
		case Variant::VECTOR3:
		case Variant::VECTOR3I:
		case Variant::VECTOR4:
		case Variant::VECTOR4I:
		case Variant::RECT2:
		case Variant::RECT2I: {
			const int n = vector_size(p_export.type);
			const bool whole = is_integer_vector(p_export.type);
			Vector<String> parts = t.replace_char(',', ' ').split_spaces();
			bool ok = parts.size() == n;
			double v[4] = { 0, 0, 0, 0 };
			for (int i = 0; ok && i < n; i++) {
				ok = whole ? parts[i].is_valid_int() : parts[i].is_valid_float();
				v[i] = parts[i].to_float();
			}
			if (!ok) {
				r_what = vformat("%s is not %s, which '%s' is.", quote(p_text), noun, String(p_export.name));
				String example;
				for (int i = 0; i < n; i++) {
					example += (i ? " " : "") + String(whole ? "1" : "1.5");
				}
				r_fix = vformat("Write %d numbers separated by spaces, such as %s.", n, quote(example));
				return false;
			}
			switch (p_export.type) {
				case Variant::VECTOR2:
					r_value = Vector2(v[0], v[1]);
					break;
				case Variant::VECTOR2I:
					r_value = Vector2i(v[0], v[1]);
					break;
				case Variant::VECTOR3:
					r_value = Vector3(v[0], v[1], v[2]);
					break;
				case Variant::VECTOR3I:
					r_value = Vector3i(v[0], v[1], v[2]);
					break;
				case Variant::VECTOR4:
					r_value = Vector4(v[0], v[1], v[2], v[3]);
					break;
				case Variant::VECTOR4I:
					r_value = Vector4i(v[0], v[1], v[2], v[3]);
					break;
				case Variant::RECT2:
					r_value = Rect2(v[0], v[1], v[2], v[3]);
					break;
				default:
					r_value = Rect2i(v[0], v[1], v[2], v[3]);
					break;
			}
			return true;
		}
		case Variant::ARRAY:
		case Variant::DICTIONARY:
		case Variant::PACKED_STRING_ARRAY:
		case Variant::PACKED_INT32_ARRAY:
		case Variant::PACKED_INT64_ARRAY:
		case Variant::PACKED_FLOAT32_ARRAY:
		case Variant::PACKED_FLOAT64_ARRAY: {
			Ref<JSON> json;
			json.instantiate();
			const bool want_dictionary = p_export.type == Variant::DICTIONARY;
			if (json->parse(t) != OK || json->get_data().get_type() != (want_dictionary ? Variant::DICTIONARY : Variant::ARRAY)) {
				r_what = vformat("%s is not %s, which '%s' is.", quote(p_text), noun, String(p_export.name));
				r_fix = want_dictionary ? "Write JSON, such as {\"a\": 1}, or pass a real Dictionary with bind:attr.<name>." : "Write JSON, such as [1, 2, 3], or pass a real Array with bind:attr.<name>.";
				return false;
			}
			return from_value(p_export, json->get_data(), r_value, r_what, r_fix, p_sandbox);
		}
		case Variant::OBJECT: {
			if (p_sandbox) {
				// Not through ResourceLoader and not gated: a .tres or .tscn carries a script that runs on load, and a path the page writes
				// would skip the view's allowed_roots and file types (task 778). The game hands the object over with bind:attr.<name>.
				r_what = vformat("%s cannot be %s from text in a sandboxed page, which may not load a resource by path.", quote(p_text), noun);
				r_fix = "Pass the object from the model with bind:attr.<name>, or load it in the game's own script.";
				return false;
			}
			if ((t.begins_with("res://") || t.begins_with("uid://")) && ResourceLoader::exists(t)) {
				Ref<Resource> res = ResourceLoader::load(t);
				if (res.is_valid()) {
					return from_value(p_export, res, r_value, r_what, r_fix);
				}
			}
			r_what = vformat("%s cannot be %s from text.", quote(p_text), noun);
			r_fix = "Write the path of a resource file (res://...), or pass the object with bind:attr.<name>.";
			return false;
		}
		default:
			break;
	}
	r_what = vformat("'%s' is %s, which an attribute cannot carry.", String(p_export.name), noun);
	r_fix = "Pass it with bind:attr.<name> (a real value), or set it from the script.";
	return false;
}

// ---------------------------------------------------------------------------------------------------------------------
// Value to value

static bool class_fits(const StringName &p_class, Object *p_object) {
	if (!p_object || p_class.is_empty() || !ClassDB::class_exists(p_class)) {
		return true;
	}
	return p_object->is_class(p_class);
}

// An Array of the element type a typed export wants, or false when the elements do not fit it.
static bool typed_array_for(const ComponentExport &p_export, const Array &p_source, Variant &r_value, String &r_why) {
	r_value = p_source;
	if (p_export.hint != PROPERTY_HINT_ARRAY_TYPE) {
		return true;
	}
	String element = p_export.hint_string;
	const int slash = element.find_char('/');
	if (slash >= 0) {
		const int colon = element.find_char(':');
		const int type_id = element.left(slash).to_int();
		element = type_id == Variant::OBJECT && colon >= 0 ? element.substr(colon + 1) : String(Variant::get_type_name(Variant::Type(type_id)));
	}
	Variant::Type type = Variant::NIL;
	for (int i = 1; i < Variant::VARIANT_MAX; i++) {
		if (Variant::get_type_name(Variant::Type(i)) == element) {
			type = Variant::Type(i);
			break;
		}
	}
	StringName class_name;
	if (type == Variant::NIL) {
		if (element.is_empty()) {
			return true;
		}
		type = Variant::OBJECT;
		class_name = element;
	}
	if (p_source.is_typed() && p_source.get_typed_builtin() == uint32_t(type)) {
		return true;
	}
	for (int i = 0; i < p_source.size(); i++) {
		const Variant &v = p_source[i];
		const bool fits = type == Variant::OBJECT ? (v.get_type() == Variant::NIL || (v.get_type() == Variant::OBJECT && class_fits(class_name, v.get_validated_object()))) : (v.get_type() == type || Variant::can_convert_strict(v.get_type(), type));
		if (!fits) {
			r_why = vformat("element %d is %s, but the Array holds %s.", i, Variant::get_type_name(v.get_type()), element);
			return false;
		}
	}
	r_value = Array(p_source, type, class_name, Variant());
	return true;
}

bool ComponentProps::from_value(const ComponentExport &p_export, const Variant &p_value, Variant &r_value, String &r_what, String &r_fix, bool p_sandbox) {
	const Variant::Type have = p_value.get_type();
	if (p_export.is_variant) {
		r_value = p_value;
		return true;
	}
	const Variant::Type want = p_export.type;
	if (have == Variant::NIL) {
		if (want == Variant::OBJECT) {
			r_value = Variant();
			return true;
		}
		r_what = vformat("null cannot be %s, which '%s' is.", describe_type(p_export), String(p_export.name));
		r_fix = "Pass a value of that type, or leave the attribute out for the variable's default.";
		return false;
	}
	if (want == Variant::OBJECT) {
		Object *o = have == Variant::OBJECT ? p_value.get_validated_object() : nullptr;
		if (!o || !class_fits(p_export.class_name, o)) {
			r_what = vformat("%s is not %s, which '%s' is.", have == Variant::OBJECT ? String("that object (" + (o ? o->get_class() : String("freed")) + ")") : String("a ") + Variant::get_type_name(have), describe_type(p_export), String(p_export.name));
			r_fix = "Pass an object of that class.";
			return false;
		}
		r_value = p_value;
		return true;
	}
	if (have == want) {
		if (want == Variant::ARRAY) {
			String why;
			if (!typed_array_for(p_export, p_value, r_value, why)) {
				r_what = vformat("the Array does not fit '%s': %s", String(p_export.name), why);
				r_fix = "Pass an Array of that element type.";
				return false;
			}
			return true;
		}
		if (want == Variant::INT && p_export.hint == PROPERTY_HINT_ENUM) {
			r_value = p_value;
			return true;
		}
		r_value = p_value;
		return true;
	}
	if (have == Variant::STRING || have == Variant::STRING_NAME) {
		return from_text(p_export, p_value, r_value, r_what, r_fix, p_sandbox);
	}
	if (want == Variant::STRING) {
		r_value = String(p_value);
		return true;
	}
	if (want == Variant::ARRAY && p_value.get_type() >= Variant::PACKED_BYTE_ARRAY && p_value.get_type() <= Variant::PACKED_VECTOR4_ARRAY) {
		Array a = p_value;
		return from_value(p_export, a, r_value, r_what, r_fix, p_sandbox);
	}
	if (Variant::can_convert_strict(have, want)) {
		Callable::CallError ce;
		const Variant *args[1] = { &p_value };
		Variant out;
		Variant::construct(want, out, args, 1, ce);
		if (ce.error == Callable::CallError::CALL_OK) {
			r_value = out;
			return true;
		}
	}
	r_what = vformat("a value of type %s cannot be %s, which '%s' is.", Variant::get_type_name(have), describe_type(p_export), String(p_export.name));
	r_fix = "Pass a value of that type.";
	return false;
}

// ---------------------------------------------------------------------------------------------------------------------
// Value to text

String ComponentProps::to_text(const ComponentExport &p_export, const Variant &p_value) {
	switch (p_value.get_type()) {
		case Variant::NIL:
			return String();
		case Variant::BOOL:
			return bool(p_value) ? "true" : "false";
		case Variant::INT: {
			Vector<String> names;
			Vector<int64_t> values;
			if (get_enum(p_export, names, values)) {
				for (int i = 0; i < values.size(); i++) {
					if (values[i] == int64_t(p_value)) {
						return names[i];
					}
				}
			}
			return itos(int64_t(p_value));
		}
		case Variant::FLOAT:
			return String::num_real(double(p_value), false);
		case Variant::STRING:
		case Variant::STRING_NAME:
		case Variant::NODE_PATH:
			return String(p_value);
		case Variant::COLOR:
			return StylesheetVariables::color_to_css(p_value);
		case Variant::VECTOR2:
		case Variant::VECTOR2I:
		case Variant::VECTOR3:
		case Variant::VECTOR3I:
		case Variant::VECTOR4:
		case Variant::VECTOR4I:
		case Variant::RECT2:
		case Variant::RECT2I: {
			double v[4] = { 0, 0, 0, 0 };
			switch (p_value.get_type()) {
				case Variant::VECTOR2: {
					const Vector2 x = p_value;
					v[0] = x.x;
					v[1] = x.y;
				} break;
				case Variant::VECTOR2I: {
					const Vector2i x = p_value;
					v[0] = x.x;
					v[1] = x.y;
				} break;
				case Variant::VECTOR3: {
					const Vector3 x = p_value;
					v[0] = x.x;
					v[1] = x.y;
					v[2] = x.z;
				} break;
				case Variant::VECTOR3I: {
					const Vector3i x = p_value;
					v[0] = x.x;
					v[1] = x.y;
					v[2] = x.z;
				} break;
				case Variant::VECTOR4: {
					const Vector4 x = p_value;
					v[0] = x.x;
					v[1] = x.y;
					v[2] = x.z;
					v[3] = x.w;
				} break;
				case Variant::VECTOR4I: {
					const Vector4i x = p_value;
					v[0] = x.x;
					v[1] = x.y;
					v[2] = x.z;
					v[3] = x.w;
				} break;
				case Variant::RECT2: {
					const Rect2 x = p_value;
					v[0] = x.position.x;
					v[1] = x.position.y;
					v[2] = x.size.x;
					v[3] = x.size.y;
				} break;
				default: {
					const Rect2i x = p_value;
					v[0] = x.position.x;
					v[1] = x.position.y;
					v[2] = x.size.x;
					v[3] = x.size.y;
				} break;
			}
			const bool whole = is_integer_vector(p_value.get_type());
			String out;
			for (int k = 0; k < vector_size(p_value.get_type()); k++) {
				out += (k ? " " : "") + (whole ? itos(int64_t(v[k])) : String::num_real(v[k], false));
			}
			return out;
		}
		case Variant::ARRAY:
		case Variant::DICTIONARY:
			return JSON::stringify(p_value);
		default:
			break;
	}
	if (p_value.get_type() >= Variant::PACKED_BYTE_ARRAY && p_value.get_type() <= Variant::PACKED_VECTOR4_ARRAY) {
		const Array as_array = p_value;
		return JSON::stringify(as_array);
	}
	return String();
}
