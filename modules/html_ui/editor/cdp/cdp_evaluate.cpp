/**************************************************************************/
/*  cdp_evaluate.cpp                                                      */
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

#include "cdp_evaluate.h"

#include "../../view/html_element.h"
#include "../../view/html_view.h"
#include "cdp_domains.h"
#include "cdp_page.h"
#include "cdp_session.h"

#include "core/config/engine.h"
#include "core/config/project_settings.h"
#include "core/debugger/engine_debugger.h"
#include "core/debugger/script_debugger.h"
#include "core/io/resource_loader.h"
#include "core/math/expression.h"
#include "core/object/script_language.h"
#include "core/variant/typed_array.h"
#include "core/variant/variant_parser.h"
#include "scene/main/node.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"

namespace HtmlUI {

static const int EXECUTION_CONTEXT = 1;
static const int MAX_EXPRESSION_TEXT = 4096;
static const int MAX_STRING_VALUE = 100000;
static const int MAX_DESCRIPTION = 200;
static const int MAX_PREVIEW_PROPERTIES = 5;
static const int MAX_PREVIEW_ITEMS = 100;
static const int MAX_PROPERTIES = 1000;
static const int MAX_NAMES = 600;

// ---------------------------------------------------------------------------------------------------------------------
// The names an expression can use

// The base object of every expression: a bare name in an Expression is a property of its base, so `model`, `tree` and `Engine` are
// answered here, and a call with no object (`$('x')` written `_q('x')`) is a method of it. It is the console's global object, which is
// what the frontend's completion asks for as `globalThis`.
class CdpScope : public Object {
	GDCLASS(CdpScope, Object);

	CdpSession *session = nullptr;

	HtmlView *_view() const {
		return session && session->get_page() ? session->get_page()->get_view() : nullptr;
	}
	static ::Node *_autoload(const StringName &p_name) {
		SceneTree *tree = SceneTree::get_singleton();
		if (!tree || !tree->get_root() || !ProjectSettings::get_singleton()->has_setting("autoload/" + String(p_name))) {
			return nullptr;
		}
		return tree->get_root()->get_node_or_null(NodePath(String(p_name)));
	}
	static bool _is_name_char(char32_t c) {
		return c == '_' || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9');
	}
	Variant _query(const Variant &p_selector, bool p_all) const {
		HtmlView *view = _view();
		if (!view || p_selector.get_type() != Variant::STRING) {
			return Variant();
		}
		if (p_all) {
			return view->query_selector_all(p_selector);
		}
		return view->query_selector(p_selector);
	}
	Variant _call(const StringName &p_method, const Variant **p_args, int p_argcount, Callable::CallError &r_error, bool &r_handled) const {
		r_handled = false;
		const String m = p_method;
		const bool all = m == "_qa" || m == "querySelectorAll";
		if (all || m == "_q" || m == "querySelector") {
			r_handled = true;
			if (p_argcount != 1) {
				r_error.error = p_argcount < 1 ? Callable::CallError::CALL_ERROR_TOO_FEW_ARGUMENTS : Callable::CallError::CALL_ERROR_TOO_MANY_ARGUMENTS;
				r_error.expected = 1;
				return Variant();
			}
			r_error.error = Callable::CallError::CALL_OK;
			return _query(*p_args[0], all);
		}
		return Variant();
	}

protected:
	static void _bind_methods() {}

	bool _get(const StringName &p_name, Variant &r_ret) const {
		const String name = p_name;
		HtmlView *view = _view();
		if (name == "globalThis" || name == "document") {
			r_ret = Variant(const_cast<CdpScope *>(this));
			return true;
		}
		if (name == "view") {
			r_ret = view ? Variant(view) : Variant();
			return true;
		}
		if (name == "model") {
			r_ret = view ? view->get_model() : Variant();
			return true;
		}
		SceneTree *tree = SceneTree::get_singleton();
		if (name == "tree") {
			r_ret = tree ? Variant(tree) : Variant();
			return true;
		}
		if (name == "root") {
			r_ret = tree && tree->get_root() ? Variant(tree->get_root()) : Variant();
			return true;
		}
		if (name == "scene") {
			r_ret = tree && tree->get_current_scene() ? Variant(tree->get_current_scene()) : Variant();
			return true;
		}
		if (name == "_last") {
			r_ret = session ? session->get_console_state().eval.last_result : Variant();
			return true;
		}
		if (::Node *autoload = _autoload(p_name)) {
			r_ret = Variant(autoload);
			return true;
		}
		if (Engine::get_singleton()->has_singleton(p_name)) {
			r_ret = Variant(Engine::get_singleton()->get_singleton_object(p_name));
			return true;
		}
		if (ScriptServer::is_global_class(p_name)) {
			Ref<Script> script = ResourceLoader::load(ScriptServer::get_global_class_path(name));
			if (script.is_valid()) {
				r_ret = script;
				return true;
			}
		}
		missed = true;
		missed_name = name;
		return false;
	}

	void _get_property_list(List<PropertyInfo> *p_list) const {
		// What the opened console global lists (and the completion with it): the names above, the autoloads and the singletons.
		Vector<String> names = names_in_scope(false);
		for (const String &n : names) {
			if (n == "globalThis" || n == "document") {
				continue; // They are this object itself.
			}
			p_list->push_back(PropertyInfo(Variant::NIL, n, PROPERTY_HINT_NONE, "", PROPERTY_USAGE_EDITOR | PROPERTY_USAGE_NIL_IS_VARIANT));
		}
	}

public:
	mutable bool missed = false; // A bare name was not found: the error says so as a ReferenceError.
	mutable String missed_name;

	void set_session(CdpSession *p_session) {
		session = p_session;
		missed = false;
		missed_name = String();
	}

	// The names an input can use. With p_classes the global classes too (they are not listed when the scope is opened: reading one
	// loads its script).
	Vector<String> names_in_scope(bool p_classes) const {
		Vector<String> names;
		for (const char *n : { "document", "globalThis", "model", "root", "scene", "tree", "view" }) {
			names.push_back(n);
		}
		if (ProjectSettings::get_singleton()) {
			List<PropertyInfo> settings;
			ProjectSettings::get_singleton()->get_property_list(&settings);
			for (const PropertyInfo &p : settings) {
				if (p.name.begins_with("autoload/") && names.size() < MAX_NAMES) {
					names.push_back(p.name.substr(9));
				}
			}
		}
		List<Engine::Singleton> singletons;
		Engine::get_singleton()->get_singletons(&singletons);
		for (const Engine::Singleton &s : singletons) {
			if (names.size() < MAX_NAMES) {
				names.push_back(s.name);
			}
		}
		if (p_classes) {
			LocalVector<StringName> classes;
			ScriptServer::get_global_class_list(classes);
			for (const StringName &c : classes) {
				if (names.size() < MAX_NAMES) {
					names.push_back(c);
				}
			}
		}
		names.sort();
		return names;
	}

	virtual Variant callp(const StringName &p_method, const Variant **p_args, int p_argcount, Callable::CallError &r_error) override {
		bool handled = false;
		const Variant v = _call(p_method, p_args, p_argcount, r_error, handled);
		return handled ? v : Object::callp(p_method, p_args, p_argcount, r_error);
	}
	virtual Variant call_const(const StringName &p_method, const Variant **p_args, int p_argcount, Callable::CallError &r_error) override {
		bool handled = false;
		const Variant v = _call(p_method, p_args, p_argcount, r_error, handled);
		return handled ? v : Object::call_const(p_method, p_args, p_argcount, r_error);
	}
};

CdpEvalState::~CdpEvalState() {
	if (Object *o = ObjectDB::get_instance(scope)) {
		memdelete(o);
	}
}

static CdpScope *_scope_of(CdpSession &p_session) {
	CdpEvalState &state = p_session.get_console_state().eval;
	CdpScope *scope = Object::cast_to<CdpScope>(ObjectDB::get_instance(state.scope));
	if (!scope) {
		scope = memnew(CdpScope);
		state.scope = scope->get_instance_id();
	}
	scope->set_session(&p_session);
	return scope;
}

// ---------------------------------------------------------------------------------------------------------------------
// Values as remote objects

// Godot's own text for a value: Vector2(1, 2), Color(1, 0, 0, 1).
static String _variant_text(const Variant &p_value) {
	String text;
	VariantWriter::write_to_string(p_value, text);
	return text;
}

static String _clip(const String &p_text, int p_length) {
	return p_text.length() > p_length ? p_text.left(p_length) + String::utf8("…") : p_text;
}

// The script's own name for an object: its `class_name`, else the file it is written in; then the engine's class.
static String _object_label(Object *p_object) {
	Ref<Script> script = p_object->get_script();
	if (script.is_valid()) {
		const String global = script->get_global_name();
		if (!global.is_empty()) {
			return global;
		}
		if (!script->get_path().is_empty() && !script->get_path().contains("::")) {
			return script->get_path().get_file().get_basename();
		}
	}
	return p_object->get_class();
}

static String _object_description(Object *p_object) {
	String label = _object_label(p_object);
	if (::Node *node = Object::cast_to<::Node>(p_object)) {
		label += " \"" + String(node->get_name()) + "\"";
	}
	return label;
}

static Dictionary _null_object() {
	Dictionary d;
	d["type"] = "object";
	d["subtype"] = "null";
	d["value"] = Variant();
	d["description"] = "null";
	return d;
}

static bool _is_array_like(Variant::Type p_type) {
	switch (p_type) {
		case Variant::ARRAY:
		case Variant::PACKED_BYTE_ARRAY:
		case Variant::PACKED_INT32_ARRAY:
		case Variant::PACKED_INT64_ARRAY:
		case Variant::PACKED_FLOAT32_ARRAY:
		case Variant::PACKED_FLOAT64_ARRAY:
		case Variant::PACKED_STRING_ARRAY:
		case Variant::PACKED_VECTOR2_ARRAY:
		case Variant::PACKED_VECTOR3_ARRAY:
		case Variant::PACKED_COLOR_ARRAY:
		case Variant::PACKED_VECTOR4_ARRAY:
			return true;
		default:
			return false;
	}
}

static Variant _held_value(CdpSession &p_session, const String &p_id, const CdpEvalState::Held **r_held = nullptr) {
	CdpEvalState &state = p_session.get_console_state().eval;
	HashMap<String, CdpEvalState::Held>::ConstIterator it = state.held.find(p_id);
	if (!it) {
		return Variant();
	}
	if (r_held) {
		*r_held = &it->value;
	}
	return it->value.value;
}

static String _hold(CdpSession &p_session, const Variant &p_value, const String &p_group, ObjectID p_owner, const String &p_key) {
	CdpEvalState &state = p_session.get_console_state().eval;
	const String id = vformat("obj:%d", state.next_object++);
	CdpEvalState::Held h;
	h.value = p_value;
	h.group = p_group;
	h.owner = p_owner;
	h.key = p_key;
	state.held[id] = h;
	state.order.push_back(id);
	while (state.order.size() > CdpEvalState::MAX_HELD) {
		state.held.erase(state.order[0]);
		state.order.remove_at(0);
	}
	return id;
}

// One property of an object or one entry of a list, in the short form a preview has.
static Dictionary _preview_property(const String &p_name, const Variant &p_value) {
	Dictionary p;
	p["name"] = p_name;
	switch (p_value.get_type()) {
		case Variant::NIL:
			p["type"] = "object";
			p["subtype"] = "null";
			p["value"] = "null";
			break;
		case Variant::BOOL:
			p["type"] = "boolean";
			p["value"] = String(p_value);
			break;
		case Variant::INT:
		case Variant::FLOAT:
			p["type"] = "number";
			p["value"] = String(p_value);
			break;
		case Variant::STRING:
		case Variant::STRING_NAME:
		case Variant::NODE_PATH:
			p["type"] = "string";
			p["value"] = _clip(String(p_value), 100);
			break;
		default: {
			p["type"] = "object";
			if (_is_array_like(p_value.get_type())) {
				p["subtype"] = "array";
				p["value"] = vformat("%s(%d)", Variant::get_type_name(p_value.get_type()), Array(p_value).size());
			} else if (p_value.get_type() == Variant::DICTIONARY) {
				p["value"] = vformat("Dictionary(%d)", Dictionary(p_value).size());
			} else if (p_value.get_type() == Variant::OBJECT) {
				Object *o = p_value.get_validated_object();
				p["value"] = o ? _object_description(o) : String("<freed object>");
			} else {
				p["value"] = _clip(_variant_text(p_value), 60);
			}
		}
	}
	return p;
}

static void _add_list_preview(Dictionary &r_object, const Variant &p_value, const String &p_description, bool p_array) {
	Dictionary preview;
	preview["type"] = "object";
	if (p_array) {
		preview["subtype"] = "array";
	}
	preview["description"] = p_description;
	Array properties;
	bool overflow = false;
	if (p_array) {
		const Array a = p_value;
		for (int i = 0; i < a.size(); i++) {
			if (i >= MAX_PREVIEW_ITEMS) {
				overflow = true;
				break;
			}
			properties.push_back(_preview_property(itos(i), a[i]));
		}
	} else {
		const Dictionary d = p_value;
		const Array keys = d.keys();
		for (int i = 0; i < keys.size(); i++) {
			if (i >= MAX_PREVIEW_PROPERTIES) {
				overflow = true;
				break;
			}
			const Variant key = keys[i];
			properties.push_back(_preview_property(key.get_type() == Variant::STRING ? String(key) : _variant_text(key), d[key]));
		}
	}
	preview["overflow"] = overflow;
	preview["properties"] = properties;
	r_object["preview"] = preview;
}

// The properties of a script object a preview and the first rows of an opened one show: its script's variables.
static void _script_variables(Object *p_object, Vector<PropertyInfo> &r_list) {
	List<PropertyInfo> all;
	p_object->get_property_list(&all);
	for (const PropertyInfo &p : all) {
		if ((p.usage & PROPERTY_USAGE_SCRIPT_VARIABLE) && !(p.usage & (PROPERTY_USAGE_CATEGORY | PROPERTY_USAGE_GROUP | PROPERTY_USAGE_SUBGROUP))) {
			r_list.push_back(p);
		}
	}
}

Dictionary cdp_remote_object(CdpSession &p_session, const Variant &p_value, const String &p_group, bool p_preview) {
	Dictionary o;
	switch (p_value.get_type()) {
		case Variant::NIL:
			return _null_object();
		case Variant::BOOL:
			o["type"] = "boolean";
			o["value"] = p_value;
			return o;
		case Variant::INT:
			o["type"] = "number";
			o["value"] = p_value;
			o["description"] = String(p_value);
			return o;
		case Variant::FLOAT: {
			const double d = p_value;
			o["type"] = "number";
			if (Math::is_nan(d)) {
				o["unserializableValue"] = "NaN";
			} else if (Math::is_inf(d)) {
				o["unserializableValue"] = d > 0 ? "Infinity" : "-Infinity";
			} else {
				o["value"] = p_value;
			}
			o["description"] = String(p_value);
			return o;
		}
		case Variant::STRING:
		case Variant::STRING_NAME:
		case Variant::NODE_PATH:
			o["type"] = "string";
			o["value"] = String(p_value).left(MAX_STRING_VALUE);
			return o;
		case Variant::DICTIONARY: {
			const Dictionary d = p_value;
			const String description = vformat("Dictionary(%d)", d.size());
			o["type"] = "object";
			o["className"] = "Dictionary";
			o["description"] = description;
			o["objectId"] = _hold(p_session, p_value, p_group, ObjectID(), String());
			if (p_preview) {
				_add_list_preview(o, p_value, description, false);
			}
			return o;
		}
		case Variant::OBJECT: {
			Object *obj = p_value.get_validated_object();
			if (!obj) {
				o["type"] = "object";
				o["className"] = "Object";
				o["description"] = "<freed object>";
				return o;
			}
			if (HtmlElement *element = Object::cast_to<HtmlElement>(obj)) {
				// An element of the page is the element, a link into the Elements panel.
				CdpPage *page = p_session.get_page();
				HtmlView *view = page->get_view();
				if (view && element->get_view() == view && view->get_dom().is_alive(element->get_node()) && page->node_to_id(element->get_node()) > 0) {
					return cdp_node_remote_object(p_session, element->get_node());
				}
			}
			const String description = _object_description(obj);
			o["type"] = "object";
			o["className"] = _object_label(obj);
			o["description"] = description;
			o["objectId"] = _hold(p_session, p_value, p_group, ObjectID(), String());
			if (p_preview) {
				Vector<PropertyInfo> vars;
				_script_variables(obj, vars);
				if (!vars.is_empty()) {
					Dictionary preview;
					preview["type"] = "object";
					preview["description"] = description;
					Array properties;
					for (int i = 0; i < vars.size() && i < MAX_PREVIEW_PROPERTIES; i++) {
						bool valid = false;
						const Variant v = obj->get(vars[i].name, &valid);
						properties.push_back(_preview_property(vars[i].name, valid ? v : Variant()));
					}
					preview["overflow"] = vars.size() > MAX_PREVIEW_PROPERTIES;
					preview["properties"] = properties;
					o["preview"] = preview;
				}
			}
			return o;
		}
		default:
			break;
	}
	if (_is_array_like(p_value.get_type())) {
		const Array a = p_value;
		const String description = vformat("%s(%d)", p_value.get_type() == Variant::ARRAY ? String("Array") : Variant::get_type_name(p_value.get_type()), a.size());
		o["type"] = "object";
		o["subtype"] = "array";
		o["className"] = p_value.get_type() == Variant::ARRAY ? String("Array") : Variant::get_type_name(p_value.get_type());
		o["description"] = description;
		o["objectId"] = _hold(p_session, p_value, p_group, ObjectID(), String());
		if (p_preview) {
			_add_list_preview(o, a, description, true);
		}
		return o;
	}
	// Vector2, Color, Rect2, Callable and the rest: Godot's own text, and their components as the properties.
	const String type_name = Variant::get_type_name(p_value.get_type());
	String description = _clip(_variant_text(p_value), MAX_DESCRIPTION);
	if (p_value.get_type() == Variant::CALLABLE || p_value.get_type() == Variant::SIGNAL || p_value.get_type() == Variant::RID) {
		description = _clip(String(p_value), MAX_DESCRIPTION);
	}
	o["type"] = "object";
	o["className"] = type_name;
	o["description"] = description;
	o["objectId"] = _hold(p_session, p_value, p_group, ObjectID(), String());
	return o;
}

// The value as JSON (returnByValue): what is not plain data is its text.
static Variant _by_value(const Variant &p_value, int p_depth) {
	switch (p_value.get_type()) {
		case Variant::NIL:
		case Variant::BOOL:
		case Variant::INT:
		case Variant::FLOAT:
			return p_value;
		case Variant::STRING:
		case Variant::STRING_NAME:
		case Variant::NODE_PATH:
			return String(p_value).left(MAX_STRING_VALUE);
		case Variant::DICTIONARY: {
			if (p_depth > 6) {
				return "Dictionary";
			}
			const Dictionary d = p_value;
			Dictionary out;
			for (const Variant &key : d.keys()) {
				out[key.get_type() == Variant::STRING ? String(key) : _variant_text(key)] = _by_value(d[key], p_depth + 1);
			}
			return out;
		}
		default:
			break;
	}
	if (_is_array_like(p_value.get_type())) {
		if (p_depth > 6) {
			return "Array";
		}
		const Array a = p_value;
		Array out;
		for (int i = 0; i < a.size() && i < CdpEvalState::MAX_LISTED; i++) {
			out.push_back(_by_value(a[i], p_depth + 1));
		}
		return out;
	}
	if (Object *o = p_value.get_validated_object()) {
		return _object_description(o);
	}
	return _clip(_variant_text(p_value), MAX_DESCRIPTION);
}

// ---------------------------------------------------------------------------------------------------------------------
// Runtime.evaluate

static Dictionary _error_object(const String &p_class, const String &p_message) {
	Dictionary d;
	d["type"] = "object";
	d["subtype"] = "error";
	d["className"] = p_class;
	d["description"] = p_class + ": " + p_message;
	return d;
}

void cdp_evaluate_throws(CdpResponse &r_response, const String &p_class, const String &p_message) {
	const Dictionary error = _error_object(p_class, p_message);
	Dictionary details;
	details["exceptionId"] = 1;
	details["text"] = "Uncaught";
	details["lineNumber"] = 0;
	details["columnNumber"] = 0;
	details["exception"] = error;
	details["executionContextId"] = EXECUTION_CONTEXT;
	r_response.result["result"] = error;
	r_response.result["exceptionDetails"] = details;
}

// What the frontend's `$_`, `$('x')` and `$$('x')` are in an Expression, which reads `$` only as `$0`: their names in the scope. Strings are
// left as they are.
static String _rewrite(const String &p_text) {
	String out;
	char32_t quote = 0;
	for (int i = 0; i < p_text.length(); i++) {
		const char32_t c = p_text[i];
		if (quote != 0) {
			out += c;
			if (c == '\\' && i + 1 < p_text.length()) {
				out += p_text[++i];
			} else if (c == quote) {
				quote = 0;
			}
			continue;
		}
		if (c == '\'' || c == '"') {
			quote = c;
			out += c;
			continue;
		}
		if (c == '$' && i + 1 < p_text.length()) {
			const char32_t n = p_text[i + 1];
			if (n == '$' && i + 2 < p_text.length() && p_text[i + 2] == '(') {
				out += "_qa";
				i++;
				continue;
			}
			if (n == '(') {
				out += "_q";
				continue;
			}
			if (n == '_' && (i + 2 >= p_text.length() || !(p_text[i + 2] == '_' || is_ascii_alphanumeric_char(p_text[i + 2])))) {
				out += "_last";
				i++;
				continue;
			}
		}
		out += c;
	}
	return out;
}

// The engine's own functions that Expression runs even when it may only call what changes nothing: the ones that write somewhere.
static bool _names_side_effect_function(const String &p_text) {
	static const char *names[] = { "print", "prints", "printt", "print_rich", "print_verbose", "printerr", "printraw", "push_error", "push_warning", "randomize", "seed", nullptr };
	char32_t quote = 0;
	for (int i = 0; i < p_text.length(); i++) {
		const char32_t c = p_text[i];
		if (quote != 0) {
			if (c == '\\') {
				i++;
			} else if (c == quote) {
				quote = 0;
			}
			continue;
		}
		if (c == '\'' || c == '"') {
			quote = c;
			continue;
		}
		if (!(c == '_' || is_ascii_alphabet_char(c)) || (i > 0 && (p_text[i - 1] == '.' || p_text[i - 1] == '_' || is_ascii_alphanumeric_char(p_text[i - 1])))) {
			continue;
		}
		int end = i;
		while (end < p_text.length() && (p_text[end] == '_' || is_ascii_alphanumeric_char(p_text[end]))) {
			end++;
		}
		const String word = p_text.substr(i, end - i);
		int after = end;
		while (after < p_text.length() && p_text[after] == ' ') {
			after++;
		}
		if (after < p_text.length() && p_text[after] == '(') {
			for (int n = 0; names[n]; n++) {
				if (word == names[n]) {
					return true;
				}
			}
		}
		i = end - 1;
	}
	return false;
}

namespace {
// The call check of a preview (what the frontend evaluates as the user types: throwOnSideEffect). Expression's "const calls only" refuses
// the engine's methods that change something, but not a script's own: it runs them. A script's method is refused here, as Chrome refuses a
// call it cannot prove harmless, and the answer is the same: press Enter to run it.
struct PreviewFilter {
	bool refused = false;
	static bool allow(void *p_user, const Variant &p_receiver, const StringName &p_method, const Variant **p_args, int p_argc, Object *p_base, String &r_reason) {
		PreviewFilter *self = static_cast<PreviewFilter *>(p_user);
		if (p_receiver.get_type() == Variant::CALLABLE || p_receiver.get_type() == Variant::SIGNAL) {
			self->refused = true;
			r_reason = "a Callable or Signal could run anything";
			return false;
		}
		if (p_receiver.get_type() == Variant::OBJECT) {
			Object *o = p_receiver.get_validated_object();
			if (o && !Object::cast_to<CdpScope>(o)) {
				ScriptInstance *si = o->get_script_instance();
				if (si && si->has_method(p_method)) {
					self->refused = true;
					r_reason = vformat("'%s' is a method of a script and may change things", String(p_method));
					return false;
				}
			}
		}
		return true;
	}
};

// Godot's debugger stops the game on a script error. An expression typed in the console must not freeze the game at generated code.
struct NoErrorBreaks {
	ScriptDebugger *debugger = nullptr;
	bool was = false;
	NoErrorBreaks() {
		debugger = EngineDebugger::get_script_debugger();
		if (debugger) {
			was = debugger->is_ignoring_error_breaks();
			debugger->set_ignore_error_breaks(true);
		}
	}
	~NoErrorBreaks() {
		if (debugger) {
			debugger->set_ignore_error_breaks(was);
		}
	}
};
} // namespace

static Array _inputs(CdpSession &p_session) {
	// $0 to $4: the element selected in Elements, then the four before it.
	Array inputs;
	CdpPage *page = p_session.get_page();
	HtmlView *view = page->get_view();
	const NodeId selected = page->get_selected_node();
	if (view && selected != INVALID_NODE && view->get_dom().is_alive(selected)) {
		inputs.push_back(view->get_element_handle(selected));
	} else {
		inputs.push_back(Variant());
	}
	const CdpEvalState &state = p_session.get_console_state().eval;
	for (int i = 0; i < CdpEvalState::MAX_SELECTED - 1; i++) {
		NodeId node = INVALID_NODE;
		if (view && i < state.selected.size() && page->id_to_node(state.selected[i], node) && view->get_dom().is_alive(node)) {
			inputs.push_back(view->get_element_handle(node));
		} else {
			inputs.push_back(Variant());
		}
	}
	return inputs;
}

void cdp_evaluate_expression(CdpSession &p_session, const Dictionary &p_params, const String &p_text, CdpResponse &r_response) {
	CdpPage *page = p_session.get_page();
	if (!page->get_view()) {
		cdp_evaluate_throws(r_response, "Error", "No page is open here.");
		return;
	}
	const bool preview_only = cdp_get_bool(p_params, "throwOnSideEffect");
	const String text = _rewrite(p_text);
	if (preview_only && _names_side_effect_function(text)) {
		cdp_evaluate_throws(r_response, "EvalError", "Possible side-effect in debug-evaluate");
		return;
	}
	Ref<Expression> expression;
	expression.instantiate();
	if (expression->parse(text) != OK) {
		cdp_evaluate_throws(r_response, "SyntaxError", expression->get_error_text());
		return;
	}
	CdpScope *scope = _scope_of(p_session);
	PreviewFilter filter;
	if (preview_only) {
		expression->set_call_filter(&PreviewFilter::allow, &filter);
	}
	Variant value;
	{
		NoErrorBreaks no_breaks;
		value = expression->execute(_inputs(p_session), scope, false, preview_only);
	}
	if (expression->has_execute_failed()) {
		const String error = expression->get_error_text();
		if (preview_only && (filter.refused || error.begins_with("On call to"))) {
			cdp_evaluate_throws(r_response, "EvalError", "Possible side-effect in debug-evaluate");
		} else if (scope->missed && error.begins_with("Invalid named index")) {
			cdp_evaluate_throws(r_response, "ReferenceError", vformat("%s is not defined", scope->missed_name));
		} else {
			cdp_evaluate_throws(r_response, "Error", error);
		}
		return;
	}
	CdpEvalState &state = p_session.get_console_state().eval;
	if (!preview_only) {
		state.last_result = value;
	}
	if (cdp_get_bool(p_params, "returnByValue")) {
		Dictionary result;
		const Variant plain = _by_value(value, 0);
		result["type"] = plain.get_type() == Variant::NIL ? "undefined" : (plain.get_type() == Variant::DICTIONARY || plain.get_type() == Variant::ARRAY ? "object" : "string");
		if (plain.get_type() == Variant::BOOL) {
			result["type"] = "boolean";
		} else if (plain.get_type() == Variant::INT || plain.get_type() == Variant::FLOAT) {
			result["type"] = "number";
		}
		if (plain.get_type() != Variant::NIL) {
			result["value"] = plain;
		}
		r_response.result["result"] = result;
		return;
	}
	r_response.result["result"] = cdp_remote_object(p_session, value, cdp_get_string(p_params, "objectGroup"), cdp_get_bool(p_params, "generatePreview"));
}

// ---------------------------------------------------------------------------------------------------------------------
// Runtime.getProperties

static Dictionary _property_row(const String &p_name, const Dictionary &p_value, bool p_writable) {
	Dictionary p;
	p["name"] = p_name;
	p["value"] = p_value;
	p["writable"] = p_writable;
	p["configurable"] = true;
	p["enumerable"] = true;
	p["isOwn"] = true;
	return p;
}

static Dictionary _internal_row(const String &p_name, const Dictionary &p_value) {
	Dictionary p;
	p["name"] = p_name;
	p["value"] = p_value;
	return p;
}

static Dictionary _string_value(const String &p_text) {
	Dictionary d;
	d["type"] = "string";
	d["value"] = p_text;
	return d;
}

static String _method_signature(const MethodInfo &p_method) {
	String args;
	for (const PropertyInfo &a : p_method.arguments) {
		args += (args.is_empty() ? "" : ", ") + String(a.name);
	}
	return vformat("function %s(%s) { [GDScript] }", String(p_method.name), args); // The frontend shows a function from a description in this form.
}

static void _list_object(CdpSession &p_session, Object *p_object, const String &p_group, bool p_preview, bool p_non_indexed, Array &r_result, Array &r_internal) {
	Vector<PropertyInfo> vars;
	_script_variables(p_object, vars);
	HashSet<String> listed;
	for (const PropertyInfo &p : vars) {
		if (r_result.size() >= MAX_PROPERTIES) {
			break;
		}
		bool valid = false;
		const Variant v = p_object->get(p.name, &valid);
		listed.insert(p.name);
		Dictionary value = cdp_remote_object(p_session, valid ? v : Variant(), p_group, p_preview);
		r_result.push_back(_property_row(p.name, value, !(p.usage & PROPERTY_USAGE_READ_ONLY)));
	}
	List<PropertyInfo> all;
	p_object->get_property_list(&all);
	for (const PropertyInfo &p : all) {
		if (r_result.size() >= MAX_PROPERTIES) {
			break;
		}
		if (listed.has(p.name) || (p.usage & (PROPERTY_USAGE_CATEGORY | PROPERTY_USAGE_GROUP | PROPERTY_USAGE_SUBGROUP)) || !(p.usage & PROPERTY_USAGE_EDITOR) || p.name.is_empty()) {
			continue;
		}
		bool valid = false;
		const Variant v = p_object->get(p.name, &valid);
		if (!valid) {
			continue;
		}
		listed.insert(p.name);
		r_result.push_back(_property_row(p.name, cdp_remote_object(p_session, v, p_group, p_preview), !(p.usage & PROPERTY_USAGE_READ_ONLY)));
	}
	// The script's own methods, as functions: they are what completion offers after a dot.
	Ref<Script> script = p_object->get_script();
	if (script.is_valid()) {
		List<MethodInfo> methods;
		script->get_script_method_list(&methods);
		for (const MethodInfo &m : methods) {
			if (r_result.size() >= MAX_PROPERTIES) {
				break;
			}
			if (String(m.name).begins_with("@") || listed.has(m.name)) {
				continue;
			}
			Dictionary f;
			f["type"] = "function";
			f["className"] = "Function";
			f["description"] = _method_signature(m);
			r_result.push_back(_property_row(m.name, f, false));
		}
	}
	// Rows that are not properties, the way DevTools shows [[Prototype]].
	if (script.is_valid() && !script->get_path().is_empty() && !script->get_path().contains("::")) {
		r_internal.push_back(_internal_row("[[script]]", _string_value(script->get_path())));
	}
	r_internal.push_back(_internal_row("[[class]]", _string_value(p_object->get_class())));
	if (::Node *node = Object::cast_to<::Node>(p_object)) {
		if (node->get_parent()) {
			r_internal.push_back(_internal_row("[[parent]]", cdp_remote_object(p_session, Variant(node->get_parent()), p_group, false)));
		}
		if (node->get_child_count() > 0) {
			Array children;
			for (int i = 0; i < node->get_child_count() && i < CdpEvalState::MAX_LISTED; i++) {
				children.push_back(Variant(node->get_child(i)));
			}
			r_internal.push_back(_internal_row("[[children]]", cdp_remote_object(p_session, children, p_group, true)));
		}
	}
	List<MethodInfo> signals;
	p_object->get_signal_list(&signals);
	Array connected;
	for (const MethodInfo &s : signals) {
		List<Object::Connection> connections;
		p_object->get_signal_connection_list(s.name, &connections);
		const int n = connections.size();
		if (n > 0) {
			connected.push_back(vformat("%s (%d connected)", String(s.name), n));
		}
	}
	if (!connected.is_empty()) {
		r_internal.push_back(_internal_row("[[signals]]", cdp_remote_object(p_session, connected, p_group, true)));
	}
}

bool cdp_evaluate_holds(CdpSession &p_session, const String &p_object_id) {
	return p_session.get_console_state().eval.held.has(p_object_id);
}

bool cdp_evaluate_properties(CdpSession &p_session, const Dictionary &p_params, const String &p_object_id, Array &r_result, Array &r_internal) {
	const CdpEvalState::Held *held = nullptr;
	const Variant value = _held_value(p_session, p_object_id, &held);
	if (!held) {
		return false;
	}
	const String group = held->group;
	// The frontend asks twice for an object it opens: for its accessors, then for its own properties. A value here is never an accessor,
	// so the first is answered with nothing, or every row would be listed twice.
	if (cdp_get_bool(p_params, "accessorPropertiesOnly")) {
		return true;
	}
	const bool preview = cdp_get_bool(p_params, "generatePreview");
	const bool non_indexed = cdp_get_bool(p_params, "nonIndexedPropertiesOnly");
	if (value.get_type() == Variant::OBJECT) {
		Object *o = value.get_validated_object();
		if (!o) {
			r_internal.push_back(_internal_row("[[state]]", _string_value("freed")));
			return true;
		}
		_list_object(p_session, o, group, preview, non_indexed, r_result, r_internal);
		return true;
	}
	if (value.get_type() == Variant::DICTIONARY) {
		const Dictionary d = value;
		const Array keys = d.keys();
		for (int i = 0; i < keys.size() && i < CdpEvalState::MAX_LISTED; i++) {
			const Variant key = keys[i];
			r_result.push_back(_property_row(key.get_type() == Variant::STRING ? String(key) : _variant_text(key), cdp_remote_object(p_session, d[key], group, preview), true));
		}
		if (keys.size() > CdpEvalState::MAX_LISTED) {
			r_internal.push_back(_internal_row("[[not listed]]", _string_value(vformat("%d more entries", keys.size() - CdpEvalState::MAX_LISTED))));
		}
		return true;
	}
	if (_is_array_like(value.get_type())) {
		const Array a = value;
		if (!non_indexed) {
			for (int i = 0; i < a.size() && i < CdpEvalState::MAX_LISTED; i++) {
				r_result.push_back(_property_row(itos(i), cdp_remote_object(p_session, a[i], group, preview), true));
			}
		}
		Dictionary length;
		length["type"] = "number";
		length["value"] = a.size();
		length["description"] = itos(a.size());
		Dictionary row = _property_row("length", length, false);
		row["enumerable"] = false;
		row["configurable"] = false;
		r_result.push_back(row);
		if (a.size() > CdpEvalState::MAX_LISTED && !non_indexed) {
			r_internal.push_back(_internal_row("[[not listed]]", _string_value(vformat("%d more entries", a.size() - CdpEvalState::MAX_LISTED))));
		}
		return true;
	}
	// A built-in value: its components.
	List<StringName> members;
	Variant::get_member_list(value.get_type(), &members);
	for (const StringName &m : members) {
		bool valid = false;
		const Variant v = value.get_named(m, valid);
		if (valid) {
			r_result.push_back(_property_row(m, cdp_remote_object(p_session, v, group, false), false));
		}
	}
	return true;
}

void cdp_evaluate_release(CdpSession &p_session, const String &p_object_id) {
	CdpEvalState &state = p_session.get_console_state().eval;
	if (state.held.erase(p_object_id)) {
		state.order.erase(p_object_id);
	}
}

void cdp_evaluate_release_group(CdpSession &p_session, const String &p_group) {
	CdpEvalState &state = p_session.get_console_state().eval;
	Vector<String> gone;
	for (const KeyValue<String, CdpEvalState::Held> &kv : state.held) {
		if (kv.value.group == p_group) {
			gone.push_back(kv.key);
		}
	}
	for (const String &id : gone) {
		state.held.erase(id);
		state.order.erase(id);
	}
}

void cdp_evaluate_note_selection(CdpSession &p_session, int64_t p_node_id) {
	CdpEvalState &state = p_session.get_console_state().eval;
	// What was selected is what $0 is now; the one before it goes to $1.
	CdpPage *page = p_session.get_page();
	const NodeId current = page->get_selected_node();
	if (current != INVALID_NODE) {
		const int64_t current_id = page->node_to_id(current);
		if (current_id > 0 && current_id != p_node_id) {
			state.selected.erase(current_id);
			state.selected.insert(0, current_id);
			while (state.selected.size() > CdpEvalState::MAX_SELECTED - 1) {
				state.selected.remove_at(state.selected.size() - 1);
			}
		}
	}
}

// ---------------------------------------------------------------------------------------------------------------------
// The commands

// The prompt asks whether what is typed is complete before it runs it. An expression is one line: there is nothing to continue.
static void _compile_script(CdpSession &p_session, const Dictionary &p_params, CdpResponse &r_response) {}

static void _global_lexical_scope_names(CdpSession &p_session, const Dictionary &p_params, CdpResponse &r_response) {
	Array names;
	if (p_session.get_page()->console_runs_expressions()) {
		for (const String &n : _scope_of(p_session)->names_in_scope(true)) {
			names.push_back(n);
		}
	}
	r_response.result["names"] = names;
}

// The frontend edits a value of an opened object by sending a function that assigns it. Changing a value from the console is for a later
// step of the console: the answer says so, as the console's red error.
static void _call_function_on(CdpSession &p_session, const Dictionary &p_params, CdpResponse &r_response) {
	cdp_evaluate_throws(r_response, "Error", "This console reads values of the game and does not change them yet.");
}

void cdp_register_evaluate(CdpMethodTable &r_methods) {
	r_methods["Runtime.compileScript"] = _compile_script;
	r_methods["Runtime.globalLexicalScopeNames"] = _global_lexical_scope_names;
	r_methods["Runtime.callFunctionOn"] = _call_function_on;
}

} // namespace HtmlUI
