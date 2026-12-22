/**************************************************************************/
/*  lang_model.cpp                                                        */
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

#include "lang_model.h"

#include "lang_expression.h"

#include "core/config/engine.h"
#include "core/object/class_db.h"
#include "core/object/method_info.h"
#include "core/templates/hash_set.h"
#include "core/variant/variant.h"

namespace HtmlUI {

namespace {

constexpr int MAX_DEPTH = 8;

bool is_word_char(char32_t c) {
	return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || c > 127;
}

const HashMap<String, Variant::Type> &builtin_types() {
	static HashMap<String, Variant::Type> types;
	static bool done = false;
	if (!done) {
		done = true;
		for (int i = 1; i < Variant::VARIANT_MAX; i++) {
			const Variant::Type type = (Variant::Type)i;
			if (type == Variant::OBJECT) {
				continue; // An Object is a native class.
			}
			types[Variant::get_type_name(type)] = type;
		}
	}
	return types;
}

String last_segment(const String &p_name) {
	const int dot = p_name.rfind(".");
	return dot >= 0 ? p_name.substr(dot + 1) : p_name;
}

String property_type_name(const PropertyInfo &p_info) {
	if (p_info.type == Variant::NIL) {
		return String();
	}
	if (p_info.type == Variant::OBJECT) {
		return String(p_info.class_name);
	}
	if (p_info.type == Variant::ARRAY && p_info.hint == PROPERTY_HINT_ARRAY_TYPE && !p_info.hint_string.is_empty()) {
		return "Array[" + p_info.hint_string.get_slicec(':', p_info.hint_string.contains(":") ? 1 : 0) + "]";
	}
	return Variant::get_type_name(p_info.type);
}

String arguments_text(const MethodInfo &p_method) {
	String out;
	for (const PropertyInfo &a : p_method.arguments) {
		if (!out.is_empty()) {
			out += ", ";
		}
		const String type = property_type_name(a);
		out += String(a.name) + (type.is_empty() ? String() : ": " + type);
	}
	return "(" + out + ")";
}

// Skips the bracket group that starts at p_at (`(`, `[`), strings included; returns the index after it, -1 when it never closes.
int skip_group(const String &p_text, int p_at) {
	int depth = 0;
	for (int i = p_at; i < p_text.length(); i++) {
		const char32_t c = p_text[i];
		if (c == '"' || c == '\'') {
			int j = i + 1;
			while (j < p_text.length() && p_text[j] != c) {
				j += (p_text[j] == '\\') ? 2 : 1;
			}
			i = j;
		} else if (c == '(' || c == '[' || c == '{') {
			depth++;
		} else if (c == ')' || c == ']' || c == '}') {
			depth--;
			if (depth == 0) {
				return i + 1;
			}
		}
	}
	return -1;
}

// A class of the project: its declarations and what it extends. The document is held so the pointers stay valid.
struct ClassRef {
	Ref<LangDocument> doc;
	const Vector<LangScriptItem> *items = nullptr;
	String name;
	String extends_name;
	bool is_valid() const { return items != nullptr; }
};

ClassRef class_of_script(const Ref<LangDocument> &p_doc) {
	ClassRef c;
	c.doc = p_doc;
	c.items = &p_doc->get_script_info().items;
	c.name = p_doc->get_script_info().class_name;
	c.extends_name = p_doc->get_script_info().extends_name;
	return c;
}

ClassRef find_class(const LangModelContext &p_context, const String &p_name) {
	if (p_name.is_empty()) {
		return ClassRef();
	}
	const String name = last_segment(p_name);
	for (const Vector<Ref<LangDocument>> *list : { &p_context.scripts, &p_context.project_scripts }) {
		for (const Ref<LangDocument> &doc : *list) {
			const LangScriptInfo &info = doc->get_script_info();
			if (!info.class_name.is_empty() && info.class_name == name) {
				return class_of_script(doc);
			}
			// A script by its path (an autoload's): `res://` in the editor; the language server keys files by their path on disk.
			if (p_name.begins_with("res://") && (doc->get_path() == p_name || doc->get_path().ends_with("/" + p_name.substr(6)))) {
				return class_of_script(doc);
			}
			for (const LangScriptClass &inner : info.classes) {
				if (inner.name == name) {
					ClassRef c;
					c.doc = doc;
					c.items = &inner.items;
					c.name = inner.name;
					c.extends_name = inner.extends_name;
					return c;
				}
			}
		}
	}
	return ClassRef();
}

bool is_native_class(const String &p_name) {
	return !p_name.is_empty() && ClassDB::class_exists(StringName(p_name));
}

LangModelType type_from_item(const LangScriptItem &p_item) {
	return LangModel::type_from_text(p_item.type, p_item.keys, p_item.element_keys);
}

// The declaration of a name in a class and the classes it extends.
bool find_item(const LangModelContext &p_context, const ClassRef &p_class, const String &p_name, LangScriptItem &r_item, int p_depth = 0) {
	if (!p_class.is_valid() || p_depth > MAX_DEPTH) {
		return false;
	}
	for (const LangScriptItem &item : *p_class.items) {
		if (item.name == p_name && item.kind != LangScriptItem::SIGNAL && item.kind != LangScriptItem::ENUM) {
			r_item = item;
			return true;
		}
	}
	return find_item(p_context, find_class(p_context, p_class.extends_name), p_name, r_item, p_depth + 1);
}

void add_native_members(const String &p_class, Vector<LangModelMember> &r_out, HashSet<String> &r_seen) {
	List<PropertyInfo> properties;
	ClassDB::get_property_list(StringName(p_class), &properties);
	for (const PropertyInfo &p : properties) {
		const String name = p.name;
		if (name.is_empty() || name.begins_with("_") || name.contains("/") || p.type == Variant::NIL || (p.usage & (PROPERTY_USAGE_GROUP | PROPERTY_USAGE_CATEGORY | PROPERTY_USAGE_SUBGROUP)) || r_seen.has(name)) {
			continue;
		}
		r_seen.insert(name);
		LangModelMember m;
		m.kind = LangModelMember::PROPERTY;
		m.name = name;
		m.type = property_type_name(p);
		m.source = p_class;
		r_out.push_back(m);
	}
	List<MethodInfo> methods;
	ClassDB::get_method_list(StringName(p_class), &methods);
	for (const MethodInfo &mi : methods) {
		const String name = mi.name;
		if (name.is_empty() || name.begins_with("_") || (mi.flags & METHOD_FLAG_VIRTUAL) || r_seen.has(name + "()")) {
			continue;
		}
		r_seen.insert(name + "()");
		LangModelMember m;
		m.kind = LangModelMember::METHOD;
		m.name = name;
		m.type = property_type_name(mi.return_val);
		m.detail = arguments_text(mi);
		m.source = p_class;
		r_out.push_back(m);
	}
}

void add_builtin_members(Variant::Type p_type, Vector<LangModelMember> &r_out, HashSet<String> &r_seen) {
	const String type_name = Variant::get_type_name(p_type);
	List<StringName> members;
	Variant::get_member_list(p_type, &members);
	for (const StringName &name : members) {
		if (r_seen.has(name)) {
			continue;
		}
		r_seen.insert(name);
		LangModelMember m;
		m.kind = LangModelMember::PROPERTY;
		m.name = name;
		m.type = Variant::get_type_name(Variant::get_member_type(p_type, name));
		m.source = type_name;
		r_out.push_back(m);
	}
	List<StringName> methods;
	Variant::get_builtin_method_list(p_type, &methods);
	for (const StringName &name : methods) {
		if (r_seen.has(String(name) + "()")) {
			continue;
		}
		r_seen.insert(String(name) + "()");
		LangModelMember m;
		m.kind = LangModelMember::METHOD;
		m.name = name;
		if (Variant::has_builtin_method_return_value(p_type, name)) {
			const Variant::Type ret = Variant::get_builtin_method_return_type(p_type, name);
			m.type = ret == Variant::NIL ? String() : Variant::get_type_name(ret);
		}
		m.detail = arguments_text(Variant::get_builtin_method_info(p_type, name));
		m.source = type_name;
		r_out.push_back(m);
	}
}

void add_class_members(const LangModelContext &p_context, const String &p_class_name, Vector<LangModelMember> &r_out, HashSet<String> &r_seen, int p_depth) {
	if (p_depth > MAX_DEPTH) {
		return;
	}
	const ClassRef c = find_class(p_context, p_class_name);
	if (!c.is_valid()) {
		if (is_native_class(p_class_name)) {
			add_native_members(p_class_name, r_out, r_seen);
		}
		return;
	}
	for (const LangScriptItem &item : *c.items) {
		if (item.name.begins_with("_") || item.kind == LangScriptItem::SIGNAL || item.kind == LangScriptItem::ENUM) {
			continue;
		}
		const String key = item.kind == LangScriptItem::FUNC ? item.name + "()" : item.name;
		if (r_seen.has(key)) {
			continue;
		}
		r_seen.insert(key);
		LangModelMember m;
		m.kind = item.kind == LangScriptItem::FUNC ? LangModelMember::METHOD : (item.kind == LangScriptItem::CONSTANT ? LangModelMember::CONSTANT : LangModelMember::PROPERTY);
		m.name = item.name;
		m.type = item.type.begins_with("const:") ? item.type.substr(6) : item.type;
		m.detail = item.kind == LangScriptItem::FUNC ? "(" + item.detail + ")" : String();
		m.source = c.name.is_empty() ? c.doc->get_path().get_file() : c.name;
		r_out.push_back(m);
	}
	if (!c.extends_name.is_empty()) {
		add_class_members(p_context, c.extends_name, r_out, r_seen, p_depth + 1);
	}
}

// The type of a member (not a call) of a value of this type.
LangModelType member_type(const LangModelContext &p_context, const LangModelType &p_type, const String &p_name) {
	if (p_type.name == "Dictionary") {
		return p_type.element.is_empty() ? LangModelType() : LangModel::type_from_text(p_type.element);
	}
	const ClassRef c = find_class(p_context, p_type.name);
	if (c.is_valid()) {
		LangScriptItem item;
		if (find_item(p_context, c, p_name, item) && item.kind != LangScriptItem::FUNC) {
			return type_from_item(item);
		}
		// The members of what it extends natively.
		String base = c.extends_name;
		for (int depth = 0; depth < MAX_DEPTH && !base.is_empty(); depth++) {
			const ClassRef up = find_class(p_context, base);
			if (!up.is_valid()) {
				break;
			}
			base = up.extends_name;
		}
		if (is_native_class(base)) {
			return member_type(p_context, LangModelType{ base, String(), Vector<String>(), Vector<String>() }, p_name);
		}
		return LangModelType();
	}
	const HashMap<String, Variant::Type>::ConstIterator builtin = builtin_types().find(p_type.name);
	if (builtin) {
		if (!Variant::has_member(builtin->value, StringName(p_name))) {
			return LangModelType();
		}
		return LangModel::type_from_text(Variant::get_type_name(Variant::get_member_type(builtin->value, StringName(p_name))));
	}
	if (is_native_class(p_type.name)) {
		List<PropertyInfo> properties;
		ClassDB::get_property_list(StringName(p_type.name), &properties);
		for (const PropertyInfo &p : properties) {
			if (String(p.name) == p_name) {
				return LangModel::type_from_text(property_type_name(p));
			}
		}
	}
	return LangModelType();
}

// The type a call of a method has.
LangModelType method_return_type(const LangModelContext &p_context, const LangModelType &p_type, const String &p_name) {
	const ClassRef c = find_class(p_context, p_type.name);
	if (c.is_valid()) {
		LangScriptItem item;
		if (find_item(p_context, c, p_name, item) && item.kind == LangScriptItem::FUNC) {
			return type_from_item(item);
		}
		String base = c.extends_name;
		for (int depth = 0; depth < MAX_DEPTH && !base.is_empty(); depth++) {
			const ClassRef up = find_class(p_context, base);
			if (!up.is_valid()) {
				break;
			}
			base = up.extends_name;
		}
		if (is_native_class(base)) {
			return method_return_type(p_context, LangModelType{ base, String(), Vector<String>(), Vector<String>() }, p_name);
		}
		return LangModelType();
	}
	const HashMap<String, Variant::Type>::ConstIterator builtin = builtin_types().find(p_type.name);
	if (builtin) {
		const StringName method(p_name);
		if (!Variant::has_builtin_method(builtin->value, method) || !Variant::has_builtin_method_return_value(builtin->value, method)) {
			return LangModelType();
		}
		const Variant::Type ret = Variant::get_builtin_method_return_type(builtin->value, method);
		if (ret == Variant::NIL) {
			return LangModelType();
		}
		// A method that gives back what it holds: Array.duplicate() keeps the element type.
		LangModelType out = LangModel::type_from_text(Variant::get_type_name(ret));
		if (out.name == p_type.name) {
			out.element = p_type.element;
			out.keys = p_type.keys;
			out.element_keys = p_type.element_keys;
		}
		return out;
	}
	if (is_native_class(p_type.name)) {
		List<MethodInfo> methods;
		ClassDB::get_method_list(StringName(p_type.name), &methods);
		for (const MethodInfo &mi : methods) {
			if (String(mi.name) == p_name) {
				return LangModel::type_from_text(property_type_name(mi.return_val));
			}
		}
	}
	return LangModelType();
}

} // namespace

bool LangModel::is_builtin_type(const String &p_name) {
	return builtin_types().has(p_name);
}

LangModelContext LangModelContext::from_snapshot(const Ref<ProjectIndexSnapshot> &p_snapshot, const String &p_html_path) {
	LangModelContext context;
	if (p_snapshot.is_null()) {
		return context;
	}
	HashSet<String> seen;
	for (const LangSymbolLocation &m : p_snapshot->get_member_candidates(p_html_path)) {
		if (seen.has(m.file)) {
			continue;
		}
		seen.insert(m.file);
		const Ref<LangDocument> doc = p_snapshot->get_document(m.file);
		if (doc.is_valid() && doc->get_file_kind() == FILE_SCRIPT) {
			context.scripts.push_back(doc);
		}
	}
	for (const String &path : p_snapshot->get_paths()) {
		const Ref<LangDocument> doc = p_snapshot->get_document(path);
		if (doc.is_valid() && doc->get_file_kind() == FILE_SCRIPT) {
			context.project_scripts.push_back(doc);
		}
	}
	return context;
}

LangModelType LangModel::type_from_text(const String &p_type, const Vector<String> &p_keys, const Vector<String> &p_element_keys) {
	LangModelType out;
	String t = p_type.strip_edges();
	if (t.begins_with("const:")) {
		// `Color.RED`: a constant of a type; only the engine's own types are taken for it.
		t = t.substr(6);
		if (!is_builtin_type(t)) {
			return out;
		}
	}
	if (t.is_empty() || t == "Variant" || t == "void") {
		return out;
	}
	const int bracket = t.find("[");
	if (bracket > 0 && t.ends_with("]")) {
		out.name = last_segment(t.left(bracket));
		const String inner = t.substr(bracket + 1, t.length() - bracket - 2);
		// Array[T] holds T; Dictionary[K, V] holds V.
		const int comma = inner.rfind(",");
		out.element = last_segment(comma >= 0 ? inner.substr(comma + 1) : inner);
	} else {
		out.name = last_segment(t);
	}
	out.keys = p_keys;
	out.element_keys = p_element_keys;
	return out;
}

LangModelType LangModel::element_of(const LangModelContext &p_context, const LangModelType &p_type) {
	(void)p_context;
	if (p_type.name == "Array") {
		if (!p_type.element.is_empty()) {
			return type_from_text(p_type.element, p_type.element == "Dictionary" ? p_type.element_keys : Vector<String>());
		}
		return LangModelType();
	}
	if (p_type.name == "Dictionary") {
		return p_type.element.is_empty() ? LangModelType() : type_from_text(p_type.element);
	}
	static const struct {
		const char *container;
		const char *element;
	} elements[] = {
		{ "PackedStringArray", "String" },
		{ "PackedInt32Array", "int" },
		{ "PackedInt64Array", "int" },
		{ "PackedByteArray", "int" },
		{ "PackedFloat32Array", "float" },
		{ "PackedFloat64Array", "float" },
		{ "PackedVector2Array", "Vector2" },
		{ "PackedVector3Array", "Vector3" },
		{ "PackedVector4Array", "Vector4" },
		{ "PackedColorArray", "Color" },
		{ "String", "String" },
		{ "Vector2", "float" },
		{ "Vector2i", "int" },
		{ "Vector3", "float" },
		{ "Vector3i", "int" },
		{ "Vector4", "float" },
		{ "Vector4i", "int" },
		{ "Color", "float" },
	};
	for (const auto &e : elements) {
		if (p_type.name == e.container) {
			return type_from_text(e.element);
		}
	}
	return LangModelType();
}

LangModelType LangModel::resolve(const LangModelContext &p_context, const String &p_path) {
	const String path = p_path.strip_edges();
	const int n = path.length();
	if (n == 0) {
		return LangModelType();
	}
	int i = 0;
	if (path[0] == '$') {
		i = 1;
	}
	int root_end = i;
	while (root_end < n && is_word_char(path[root_end])) {
		root_end++;
	}
	if (root_end == i) {
		return LangModelType();
	}
	const String root = path.substr(0, root_end);
	i = root_end;
	LangModelType type;
	const bool root_called = i < n && path[i] == '(';
	if (root_called) {
		const int after = skip_group(path, i);
		if (after < 0) {
			return LangModelType();
		}
		i = after;
	}
	if (p_context.variables.has(root) && !root_called) {
		type = p_context.variables[root];
	} else if (root == "$event" && !root_called) {
		type = is_native_class("HtmlEvent") ? type_from_text("HtmlEvent") : LangModelType();
	} else {
		bool found = false;
		for (const Ref<LangDocument> &doc : p_context.scripts) {
			LangScriptItem item;
			if (find_item(p_context, class_of_script(doc), root, item) && (item.kind == LangScriptItem::FUNC) == root_called) {
				type = type_from_item(item);
				found = true;
				break;
			}
		}
		if (!found && !root_called) {
			// An autoload (its script, by path) or an engine singleton (its class): what handlers and bindings may also start with.
			const String autoload = LangExpression::get_autoload_path(root);
			if (!autoload.is_empty()) {
				type.name = autoload;
				found = true;
			} else if (LangExpression::is_global_name(root)) {
				const Object *singleton = Engine::get_singleton()->has_singleton(StringName(root)) ? Engine::get_singleton()->get_singleton_object(StringName(root)) : nullptr;
				type.name = singleton ? String(singleton->get_class()) : root;
				found = true;
			}
		}
		if (!found) {
			return LangModelType();
		}
	}
	while (i < n && type.is_known()) {
		if (path[i] == ' ') {
			i++;
		} else if (path[i] == '.') {
			int name_end = i + 1;
			while (name_end < n && is_word_char(path[name_end])) {
				name_end++;
			}
			const String name = path.substr(i + 1, name_end - i - 1);
			if (name.is_empty()) {
				return LangModelType();
			}
			i = name_end;
			if (i < n && path[i] == '(') {
				const int after = skip_group(path, i);
				if (after < 0) {
					return LangModelType();
				}
				i = after;
				type = method_return_type(p_context, type, name);
			} else {
				type = member_type(p_context, type, name);
			}
		} else if (path[i] == '[') {
			const int after = skip_group(path, i);
			if (after < 0) {
				return LangModelType();
			}
			i = after;
			type = element_of(p_context, type);
		} else {
			return LangModelType();
		}
	}
	return i >= n ? type : LangModelType();
}

Vector<LangModelMember> LangModel::members_of(const LangModelContext &p_context, const LangModelType &p_type) {
	Vector<LangModelMember> out;
	if (!p_type.is_known()) {
		return out;
	}
	HashSet<String> seen;
	if (p_type.name == "Dictionary") {
		for (const String &key : p_type.keys) {
			LangModelMember m;
			m.kind = LangModelMember::KEY;
			m.name = key;
			m.type = p_type.element;
			m.source = "dictionary";
			out.push_back(m);
			seen.insert(key);
		}
	}
	const ClassRef c = find_class(p_context, p_type.name);
	if (c.is_valid()) {
		add_class_members(p_context, p_type.name, out, seen, 0);
		return out;
	}
	const HashMap<String, Variant::Type>::ConstIterator builtin = builtin_types().find(p_type.name);
	if (builtin) {
		add_builtin_members(builtin->value, out, seen);
	} else if (is_native_class(p_type.name)) {
		add_native_members(p_type.name, out, seen);
	}
	return out;
}

} // namespace HtmlUI
