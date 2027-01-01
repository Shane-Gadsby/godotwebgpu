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
#include "cdp_output.h"
#include "cdp_page.h"
#include "cdp_session.h"
#include "cdp_snippet.h"

#include "core/config/engine.h"
#include "core/config/project_settings.h"
#include "core/debugger/engine_debugger.h"
#include "core/debugger/script_debugger.h"
#include "core/io/resource_loader.h"
#include "core/math/expression.h"
#include "core/object/callable_mp.h"
#include "core/object/script_language.h"
#include "core/os/os.h"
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

// The language whose call stack the game is stopped in (a breakpoint, a step or an error), null while it runs.
static ScriptLanguage *g_condition_language = nullptr; // While a breakpoint's condition is evaluated: the language of the script that runs the line.
static ScriptLanguage *_stack_language() {
	ScriptDebugger *debugger = EngineDebugger::get_script_debugger();
	ScriptLanguage *language = debugger ? debugger->get_break_language() : nullptr;
	return language ? language : g_condition_language;
}

// The base object of every expression: a bare name in an Expression is a property of its base, so `model`, `tree` and `Engine` are
// answered here, and a call with no object (`$('x')` written `_q('x')`) is a method of it. It is the console's global object, which is
// what the frontend's completion asks for as `globalThis`.
class CdpScope : public Object {
	GDCLASS(CdpScope, Object);

	CdpSession *session = nullptr;
	// The locals and members of the top frame while the game is stopped at a breakpoint (read when an input starts), and which are members.
	Dictionary frame;
	HashSet<String> frame_members;

	int level = 0; // The stack frame the names are read from.
	void _load_frame() {
		frame.clear();
		frame_members.clear();
		level = session ? session->get_console_state().eval.frame_level : 0;
		ScriptLanguage *language = _stack_language();
		if (!language || level < 0 || level >= language->debug_get_stack_level_count()) {
			return;
		}
		List<String> names;
		List<Variant> values;
		language->debug_get_stack_level_members(level, &names, &values);
		_take_frame(names, values, true);
		names.clear();
		values.clear();
		language->debug_get_stack_level_locals(level, &names, &values);
		_take_frame(names, values, false);
	}
	void _take_frame(const List<String> &p_names, const List<Variant> &p_values, bool p_members) {
		List<Variant>::ConstIterator v = p_values.begin();
		for (const String &name : p_names) {
			if (v == p_values.end()) {
				break;
			}
			if (name.is_valid_ascii_identifier() && frame.size() < MAX_NAMES) {
				frame[name] = *v;
				if (p_members) {
					frame_members.insert(name);
				} else {
					frame_members.erase(name);
				}
			}
			++v;
		}
	}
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
		if (frame.has(name)) {
			r_ret = frame[name];
			return true;
		}
		if (session) {
			const Dictionary &vars = session->get_console_state().eval.vars;
			if (vars.has(name)) {
				r_ret = vars[name];
				return true;
			}
		}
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
		_load_frame();
	}
	const Dictionary &get_frame() const { return frame; }
	int get_level() const { return level; }
	bool is_frame_member(const String &p_name) const { return frame_members.has(p_name); }

	// The names an input can use. With p_classes the global classes too (they are not listed when the scope is opened: reading one
	// loads its script).
	Vector<String> names_in_scope(bool p_classes) const {
		Vector<String> names;
		for (const char *n : { "document", "globalThis", "model", "root", "scene", "tree", "view" }) {
			names.push_back(n);
		}
		for (const Variant &key : frame.keys()) {
			names.push_back(key);
		}
		if (session) {
			for (const Variant &key : session->get_console_state().eval.vars.keys()) {
				names.push_back(key);
			}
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
		for (int i = names.size() - 1; i > 0; i--) {
			if (names[i] == names[i - 1]) {
				names.remove_at(i);
			}
		}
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
	for (const ObjectID &id : awaits) {
		if (Object *o = ObjectDB::get_instance(id)) {
			memdelete(o);
		}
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

namespace {
// Where a value was read from: what an edit of it writes back to.
struct Provenance {
	ObjectID owner;
	String parent;
	String key;
};
} // namespace

static String _hold(CdpSession &p_session, const Variant &p_value, const String &p_group, const Provenance &p_from) {
	CdpEvalState &state = p_session.get_console_state().eval;
	const String id = vformat("obj:%d", state.next_object++);
	CdpEvalState::Held h;
	h.value = p_value;
	h.group = p_group;
	h.owner = p_from.owner;
	h.parent = p_from.parent;
	h.key = p_from.key;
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

static Dictionary _remote(CdpSession &p_session, const Variant &p_value, const String &p_group, bool p_preview, const Provenance &p_from) {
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
			o["objectId"] = _hold(p_session, p_value, p_group, p_from);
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
			o["objectId"] = _hold(p_session, p_value, p_group, p_from);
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
		o["objectId"] = _hold(p_session, p_value, p_group, p_from);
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
	o["objectId"] = _hold(p_session, p_value, p_group, p_from);
	return o;
}

Dictionary cdp_remote_object(CdpSession &p_session, const Variant &p_value, const String &p_group, bool p_preview) {
	return _remote(p_session, p_value, p_group, p_preview, Provenance());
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

void cdp_evaluate_throws(CdpResponse &r_response, const String &p_class, const String &p_message, int p_line, int p_column) {
	const Dictionary error = _error_object(p_class, p_message);
	Dictionary details;
	details["exceptionId"] = 1;
	details["text"] = "Uncaught";
	details["lineNumber"] = MAX(0, p_line - 1);
	details["columnNumber"] = MAX(0, p_column);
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

// Whether the text calls something (`model.add_gold(5)`): an input that does not cannot have changed the game.
static bool _has_call(const String &p_text) {
	char32_t quote = 0;
	char32_t before = 0;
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
			before = c;
			continue;
		}
		if (c == '(' && (before == '_' || before == ')' || before == ']' || is_ascii_alphanumeric_char(before))) {
			return true;
		}
		if (c != ' ' && c != '\t') {
			before = c;
		}
	}
	return false;
}

// What an input that ran may have changed is told to the page, so it shows the new values without the author having to remember to.
static void _notify_view(CdpSession &p_session) {
	CdpPage *page = p_session.get_page();
	if (page && page->get_view()) {
		page->get_view()->notify_changed();
	}
}

// The answer of an input that ran: the value as the frontend asked for it.
static void _answer(CdpSession &p_session, const Dictionary &p_params, const Variant &p_value, bool p_has_value, CdpResponse &r_response) {
	if (!p_has_value) {
		Dictionary result;
		result["type"] = "undefined";
		r_response.result["result"] = result;
		return;
	}
	if (cdp_get_bool(p_params, "returnByValue")) {
		Dictionary result;
		const Variant plain = _by_value(p_value, 0);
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
	r_response.result["result"] = cdp_remote_object(p_session, p_value, cdp_get_string(p_params, "objectGroup"), cdp_get_bool(p_params, "generatePreview"));
}

// The names a statement can use: the console's own, then its variables, then the locals and members of a paused frame.
static Dictionary _statement_members(CdpSession &p_session, CdpScope *p_scope) {
	Dictionary members;
	for (const char *n : { "view", "model", "tree", "root", "scene", "document", "_last" }) {
		members[n] = p_scope->get(n);
	}
	const Array inputs = _inputs(p_session);
	for (int i = 0; i < inputs.size() && i < CdpEvalState::MAX_SELECTED; i++) {
		members["_" + itos(i)] = inputs[i];
	}
	const Dictionary &vars = p_session.get_console_state().eval.vars;
	for (const Variant &key : vars.keys()) {
		members[key] = vars[key];
	}
	for (const Variant &key : p_scope->get_frame().keys()) {
		members[key] = p_scope->get_frame()[key];
	}
	return members;
}

// After statements ran: the console's variables keep their values, and the members of a paused frame that the input changed are written back.
static void _keep_members(CdpSession &p_session, CdpScope *p_scope, const Dictionary &p_after, const Dictionary &p_before, const Vector<String> &p_declared) {
	CdpEvalState &state = p_session.get_console_state().eval;
	for (const Variant &key : Array(state.vars.keys())) {
		if (p_after.has(key)) {
			state.vars[key] = p_after[key];
		}
	}
	for (const String &name : p_declared) {
		if ((state.vars.has(name) || state.vars.size() < CdpEvalState::MAX_VARS) && p_after.has(name)) {
			state.vars[name] = p_after[name];
		}
	}
	if (p_scope->get_frame().is_empty()) {
		return;
	}
	ScriptLanguage *language = _stack_language();
	ScriptInstance *instance = language && p_scope->get_level() < language->debug_get_stack_level_count() ? language->debug_get_stack_level_instance(p_scope->get_level()) : nullptr;
	if (!instance) {
		return;
	}
	for (const Variant &key : p_scope->get_frame().keys()) {
		const String name = key;
		if (p_scope->is_frame_member(name) && p_after.has(key) && p_before.has(key) && !p_after[key].hash_compare(p_before[key])) {
			instance->set(name, p_after[key]);
		}
	}
}

// ---------------------------------------------------------------------------------------------------------------------
// An input that waits (`await get_tree().create_timer(1).timeout`)

// What a client is waiting for: the script object of the input stays alive until its signal arrives, then the answer is sent. The wait is
// bounded; a script error after the wait goes to the game's output, as the capture of an input ends when it first returns.
class CdpAwait : public Object {
	GDCLASS(CdpAwait, Object);

	CdpSession *session = nullptr;
	int64_t message_id = 0;
	Dictionary params;
	Ref<RefCounted> instance;
	Variant waiting; // The state of the script that waits: it must be kept, or the wait is lost.
	Dictionary members;
	Dictionary before;
	Vector<String> declared;
	bool has_value = false;
	bool done = false;
	uint64_t deadline_msec = 0;

	void _finish(const Variant &p_value, const String &p_error) {
		if (done) {
			return;
		}
		done = true;
		CdpResponse response;
		if (p_error.is_empty()) {
			cdp_snippet_read_members(instance, members);
			CdpScope *scope = _scope_of(*session);
			_keep_members(*session, scope, members, before, declared);
			if (has_value) {
				session->get_console_state().eval.last_result = p_value;
			}
			_answer(*session, params, p_value, has_value, response);
			_notify_view(*session);
		} else {
			cdp_evaluate_throws(response, "Error", p_error);
		}
		instance = Ref<RefCounted>();
		waiting = Variant();
		session->send_response(message_id, response);
	}

protected:
	static void _bind_methods() {}

public:
	bool is_done() const { return done; }
	void _completed(const Variant &p_value) { _finish(p_value, String()); }
	void check_deadline(uint64_t p_now) {
		if (!done && p_now >= deadline_msec) {
			_finish(Variant(), vformat("The input waited %d seconds for its signal and gave up.", int(CdpEvalState::AWAIT_SECONDS)));
		}
	}
	void expire_now() { deadline_msec = 0; }
	void set_deadline_seconds(double p_seconds) { deadline_msec = OS::get_singleton()->get_ticks_msec() + uint64_t(p_seconds * 1000.0); }

	static CdpAwait *make(CdpSession &p_session, const Dictionary &p_params, const CdpSnippetResult &p_result, const Dictionary &p_members, const Dictionary &p_before) {
		CdpAwait *a = memnew(CdpAwait);
		a->session = &p_session;
		a->message_id = p_session.get_current_id();
		a->params = p_params.duplicate();
		a->instance = p_result.instance;
		a->waiting = p_result.waiting;
		a->members = p_members;
		a->before = p_before;
		a->declared = p_result.declared;
		a->has_value = p_result.has_value;
		a->set_deadline_seconds(p_session.get_console_state().eval.await_seconds);
		Object *state = p_result.waiting.get_validated_object();
		state->connect("completed", callable_mp(a, &CdpAwait::_completed), CONNECT_ONE_SHOT);
		return a;
	}
};

void cdp_evaluate_tick(CdpSession &p_session) {
	CdpEvalState &state = p_session.get_console_state().eval;
	if (state.awaits.is_empty()) {
		return;
	}
	const uint64_t now = OS::get_singleton()->get_ticks_msec();
	Vector<ObjectID> keep;
	for (const ObjectID &id : state.awaits) {
		CdpAwait *a = Object::cast_to<CdpAwait>(ObjectDB::get_instance(id));
		if (!a) {
			continue;
		}
		a->check_deadline(now);
		if (a->is_done()) {
			memdelete(a);
		} else {
			keep.push_back(id);
		}
	}
	state.awaits = keep;
}

// ---------------------------------------------------------------------------------------------------------------------
// Statements

static void _run_statements(CdpSession &p_session, const Dictionary &p_params, const String &p_text, CdpResponse &r_response) {
	CdpEvalState &state = p_session.get_console_state().eval;
	if (state.awaits.size() >= CdpEvalState::MAX_AWAITS) {
		cdp_evaluate_throws(r_response, "Error", vformat("%d inputs are waiting for a signal already.", CdpEvalState::MAX_AWAITS));
		return;
	}
	CdpScope *scope = _scope_of(p_session);
	Dictionary members = _statement_members(p_session, scope);
	const Dictionary before = members.duplicate();
	CdpSnippetResult result;
	{
		NoErrorBreaks no_breaks;
		result = cdp_snippet_run(cdp_snippet_rewrite(p_text), members);
	}
	const bool several_lines = p_text.strip_edges().contains_char('\n');
	switch (result.state) {
		case SNIPPET_UNAVAILABLE:
			cdp_evaluate_throws(r_response, "Error", result.message);
			return;
		case SNIPPET_COMPILE_ERROR:
		case SNIPPET_RUN_ERROR: {
			String message = result.message;
			if (several_lines && result.line > 0) {
				message += vformat(" (line %d)", result.line);
			}
			cdp_evaluate_throws(r_response, result.state == SNIPPET_COMPILE_ERROR ? "SyntaxError" : "Error", message, result.line, result.column);
			if (result.state == SNIPPET_RUN_ERROR) {
				_keep_members(p_session, scope, members, before, result.declared);
				_notify_view(p_session);
			}
			return;
		}
		case SNIPPET_PENDING: {
			CdpAwait *a = CdpAwait::make(p_session, p_params, result, members, before);
			state.awaits.push_back(a->get_instance_id());
			r_response.deferred = true;
			return;
		}
		case SNIPPET_DONE:
			break;
	}
	_keep_members(p_session, scope, members, before, result.declared);
	if (result.has_value) {
		state.last_result = result.value;
	}
	_answer(p_session, p_params, result.value, result.has_value, r_response);
	_notify_view(p_session);
}

namespace {
// An evaluation of a stopped game's frame (Debugger.evaluateOnCallFrame) reads the names of that frame, and only while it runs.
struct EvaluationFrame {
	CdpEvalState &state;
	EvaluationFrame(CdpSession &p_session, const Dictionary &p_params) :
			state(p_session.get_console_state().eval) {
		state.frame_level = p_params.has("godotFrame") ? int(p_params["godotFrame"]) : 0;
	}
	~EvaluationFrame() { state.frame_level = 0; }
};
} // namespace

void cdp_evaluate_expression(CdpSession &p_session, const Dictionary &p_params, const String &p_text, CdpResponse &r_response) {
	EvaluationFrame frame_level(p_session, p_params);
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
	// Expression's parser reads the first expression and ignores the rest (`a b` is `a`), so what follows is looked for here.
	const bool parsed = expression->parse(text) == OK;
	if (!parsed || cdp_snippet_is_statements(text)) {
		if (preview_only) {
			cdp_evaluate_throws(r_response, "SyntaxError", parsed ? String("Unexpected token") : expression->get_error_text());
		} else {
			// Not one expression: statements (`model.gold = 500`, `var x = 3`, a loop), with the value of the last line when it has one.
			_run_statements(p_session, p_params, p_text, r_response);
		}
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
	if (!preview_only) {
		p_session.get_console_state().eval.last_result = value;
		if (_has_call(text)) {
			_notify_view(p_session); // A call may have changed the game.
		}
	}
	_answer(p_session, p_params, value, true, r_response);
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

// Methods as function rows, which is what completion offers after a dot.
static void _add_function_row(Array &r_result, HashSet<String> &r_have, const String &p_name, const String &p_signature) {
	if (p_name.is_empty() || p_name.begins_with("_") || p_name.begins_with("@") || r_have.has(p_name) || r_result.size() >= MAX_PROPERTIES + 1500) {
		return;
	}
	r_have.insert(p_name);
	Dictionary f;
	f["type"] = "function";
	f["className"] = "Function";
	f["description"] = p_signature;
	r_result.push_back(_property_row(p_name, f, false));
}

static void _add_method_rows(const Variant &p_value, Array &r_result) {
	HashSet<String> have;
	for (const Variant &row : r_result) {
		have.insert(Dictionary(row)["name"]);
	}
	if (p_value.get_type() == Variant::OBJECT) {
		Object *o = p_value.get_validated_object();
		if (!o) {
			return;
		}
		if (Object::cast_to<CdpScope>(o)) {
			// The console's global object: the engine's functions that are not a method of anything (`print`, `str`, `min`).
			List<StringName> functions;
			Variant::get_utility_function_list(&functions);
			for (const StringName &f : functions) {
				_add_function_row(r_result, have, f, vformat("function %s() { [GDScript] }", String(f)));
			}
			return;
		}
		List<MethodInfo> methods;
		o->get_method_list(&methods);
		for (const MethodInfo &m : methods) {
			_add_function_row(r_result, have, m.name, _method_signature(m));
		}
		return;
	}
	List<StringName> names;
	Variant::get_builtin_method_list(p_value.get_type(), &names);
	for (const StringName &n : names) {
		_add_function_row(r_result, have, n, vformat("function %s() { [GDScript] }", String(n)));
	}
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
		Provenance from;
		from.owner = p_object->get_instance_id();
		from.key = p.name;
		Dictionary value = _remote(p_session, valid ? v : Variant(), p_group, p_preview, from);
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
		Provenance from;
		from.owner = p_object->get_instance_id();
		from.key = p.name;
		r_result.push_back(_property_row(p.name, _remote(p_session, v, p_group, p_preview, from), !(p.usage & PROPERTY_USAGE_READ_ONLY)));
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
	// What completion asks for (the frontend sends ownProperties false with nonIndexedPropertiesOnly): the methods too, as functions.
	const bool completion = non_indexed && p_params.has("ownProperties") && !cdp_get_bool(p_params, "ownProperties");
	if (value.get_type() == Variant::OBJECT) {
		Object *o = value.get_validated_object();
		if (!o) {
			r_internal.push_back(_internal_row("[[state]]", _string_value("freed")));
			return true;
		}
		_list_object(p_session, o, group, preview, non_indexed, r_result, r_internal);
		if (completion) {
			_add_method_rows(value, r_result);
		}
		return true;
	}
	if (value.get_type() == Variant::DICTIONARY) {
		const Dictionary d = value;
		const Array keys = d.keys();
		for (int i = 0; i < keys.size() && i < CdpEvalState::MAX_LISTED; i++) {
			const Variant key = keys[i];
			const String name = key.get_type() == Variant::STRING ? String(key) : _variant_text(key);
			Provenance from;
			from.parent = p_object_id;
			from.key = name;
			r_result.push_back(_property_row(name, _remote(p_session, d[key], group, preview, from), true));
		}
		if (keys.size() > CdpEvalState::MAX_LISTED) {
			r_internal.push_back(_internal_row("[[not listed]]", _string_value(vformat("%d more entries", keys.size() - CdpEvalState::MAX_LISTED))));
		}
		if (completion) {
			_add_method_rows(value, r_result);
		}
		return true;
	}
	if (_is_array_like(value.get_type())) {
		const Array a = value;
		if (!non_indexed) {
			for (int i = 0; i < a.size() && i < CdpEvalState::MAX_LISTED; i++) {
				Provenance from;
				from.parent = p_object_id;
				from.key = itos(i);
				r_result.push_back(_property_row(itos(i), _remote(p_session, a[i], group, preview, from), true));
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
		if (completion) {
			_add_method_rows(value, r_result);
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
			Provenance from;
			from.parent = p_object_id;
			from.key = m;
			r_result.push_back(_property_row(m, _remote(p_session, v, group, false, from), true));
		}
	}
	if (completion) {
		_add_method_rows(value, r_result);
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

// The prompt asks whether what is typed is complete before it runs it. What is cut short (an open bracket, a line that ends with an
// operator or the colon of a block) is a SyntaxError that begins "Unexpected end of input", which makes Enter add a line. Anything else is
// answered as complete: it runs, and an error in it is the red answer of the run.
static void _compile_script(CdpSession &p_session, const Dictionary &p_params, CdpResponse &r_response) {
	if (!p_session.get_page()->console_runs_expressions()) {
		return;
	}
	const String text = cdp_get_string(p_params, "expression");
	if (text.is_empty() || text.length() > MAX_EXPRESSION_TEXT) {
		return;
	}
	Ref<Expression> expression;
	expression.instantiate();
	const String rewritten = _rewrite(text);
	if ((expression->parse(rewritten) == OK && !cdp_snippet_is_statements(rewritten)) || !cdp_snippet_incomplete(text)) {
		return;
	}
	const Dictionary error = _error_object("SyntaxError", "Unexpected end of input");
	Dictionary details;
	details["exceptionId"] = 1;
	details["text"] = "Uncaught";
	details["lineNumber"] = MAX(0, text.strip_edges(false, true).count("\n"));
	details["columnNumber"] = 0;
	details["exception"] = error;
	r_response.result["exceptionDetails"] = details;
}

static void _global_lexical_scope_names(CdpSession &p_session, const Dictionary &p_params, CdpResponse &r_response) {
	Array names;
	if (p_session.get_page()->console_runs_expressions()) {
		for (const String &n : _scope_of(p_session)->names_in_scope(true)) {
			names.push_back(n);
		}
	}
	r_response.result["names"] = names;
}

// ---------------------------------------------------------------------------------------------------------------------
// Editing a value in an opened object

// The value as the type a property has: a number from the frontend is a float (JSON), a string may be a name or a path.
static bool _is_text(Variant::Type p_type) {
	return p_type == Variant::STRING || p_type == Variant::STRING_NAME || p_type == Variant::NODE_PATH;
}

static bool _convert(const Variant &p_value, Variant::Type p_type, Variant &r_value, String &r_error) {
	r_value = p_value;
	const Variant::Type from = p_value.get_type();
	if (p_type == Variant::NIL || p_type == Variant::OBJECT || p_type == from) {
		return true;
	}
	if (p_type == Variant::FLOAT && from == Variant::INT) {
		r_value = double(p_value);
		return true;
	}
	if (p_type == Variant::INT && from == Variant::FLOAT) {
		const double d = p_value;
		if (d != Math::floor(d) || Math::abs(d) > 9007199254740992.0) {
			r_error = "an int needs a whole number.";
			return false;
		}
		r_value = int64_t(d);
		return true;
	}
	// A name or a path from a string, a colour from its name or code. Nothing else is guessed: a string is not a number.
	if ((_is_text(from) && (_is_text(p_type) || p_type == Variant::COLOR)) && Variant::can_convert_strict(from, p_type)) {
		Callable::CallError error;
		const Variant *args[1] = { &p_value };
		Variant out;
		Variant::construct(p_type, out, args, 1, error);
		if (error.error == Callable::CallError::CALL_OK) {
			r_value = out;
			return true;
		}
	}
	r_error = vformat("%s cannot be used as a %s.", Variant::get_type_name(from), Variant::get_type_name(p_type));
	return false;
}

// A new value for a place that holds one already: a number stays a whole number or a fraction as it was, the rest is as given.
static bool _convert_like(const Variant &p_value, const Variant &p_current, Variant &r_value, String &r_error) {
	const Variant::Type type = p_current.get_type();
	if ((type == Variant::INT || type == Variant::FLOAT) && (p_value.get_type() == Variant::INT || p_value.get_type() == Variant::FLOAT)) {
		return _convert(p_value, type, r_value, r_error);
	}
	r_value = p_value;
	return true;
}

static String _set_property(Object *p_object, const String &p_name, const Variant &p_value) {
	List<PropertyInfo> list;
	p_object->get_property_list(&list);
	const PropertyInfo *info = nullptr;
	for (const PropertyInfo &p : list) {
		if (p.name == p_name && !(p.usage & (PROPERTY_USAGE_CATEGORY | PROPERTY_USAGE_GROUP | PROPERTY_USAGE_SUBGROUP))) {
			info = &p;
			break;
		}
	}
	if (!info) {
		return vformat("%s has no property '%s'.", _object_label(p_object), p_name);
	}
	if (info->usage & PROPERTY_USAGE_READ_ONLY) {
		return vformat("'%s' is read only.", p_name);
	}
	Variant value;
	String error;
	if (info->type == Variant::NIL) {
		if (!_convert_like(p_value, p_object->get(p_name), value, error)) {
			return error;
		}
	} else if (!_convert(p_value, info->type, value, error)) {
		return vformat("'%s': %s", p_name, error);
	}
	bool valid = false;
	p_object->set(p_name, value, &valid);
	return valid ? String() : vformat("'%s' could not be set.", p_name);
}

static String _assign(CdpSession &p_session, const String &p_held_id, const String &p_name, const Variant &p_new);

// The value of a part of a built-in value (a Vector2's x) or of a packed array was changed in the copy the console holds: the owner is told.
static String _write_back(CdpSession &p_session, const CdpEvalState::Held &p_held, const Variant &p_value) {
	if (p_held.owner.is_valid()) {
		Object *o = ObjectDB::get_instance(p_held.owner);
		return o ? _set_property(o, p_held.key, p_value) : String("The object this value belongs to was freed.");
	}
	if (!p_held.parent.is_empty()) {
		return _assign(p_session, p_held.parent, p_held.key, p_value);
	}
	return String(); // A value from an expression of its own: nothing owns it.
}

// `this[name] = value` on a held object, list, dictionary or built-in value. Returns the error, or empty.
static String _assign(CdpSession &p_session, const String &p_held_id, const String &p_name, const Variant &p_new) {
	CdpEvalState &state = p_session.get_console_state().eval;
	HashMap<String, CdpEvalState::Held>::Iterator it = state.held.find(p_held_id);
	if (!it) {
		return "That object is not held by the console any more: open it again.";
	}
	const CdpEvalState::Held held = it->value;
	Variant target = held.value;
	String error;
	Variant value;
	switch (target.get_type()) {
		case Variant::OBJECT: {
			Object *o = target.get_validated_object();
			return o ? _set_property(o, p_name, p_new) : String("The object was freed.");
		}
		case Variant::DICTIONARY: {
			Dictionary d = target;
			Variant key = p_name;
			for (const Variant &k : d.keys()) {
				if ((k.get_type() == Variant::STRING ? String(k) : _variant_text(k)) == p_name) {
					key = k;
					break;
				}
			}
			if (!_convert_like(p_new, d.has(key) ? d[key] : Variant(), value, error)) {
				return error;
			}
			d[key] = value;
			return String();
		}
		case Variant::ARRAY: {
			Array a = target;
			if (!p_name.is_valid_int() || p_name.to_int() < 0 || p_name.to_int() >= a.size()) {
				return vformat("'%s' is not an index of this Array.", p_name);
			}
			const int i = p_name.to_int();
			if (!_convert_like(p_new, a[i], value, error)) {
				return error;
			}
			if (a.is_typed() && !_convert(value, Variant::Type(a.get_typed_builtin()), value, error)) {
				return error;
			}
			a[i] = value;
			return String();
		}
		default:
			break;
	}
	bool valid = false;
	if (_is_array_like(target.get_type())) {
		if (!p_name.is_valid_int() || p_name.to_int() < 0) {
			return vformat("'%s' is not an index of this %s.", p_name, Variant::get_type_name(target.get_type()));
		}
		const int i = p_name.to_int();
		bool oob = false;
		const Variant current = target.get_indexed(i, valid, oob);
		if (!valid || oob) {
			return vformat("'%s' is not an index of this %s.", p_name, Variant::get_type_name(target.get_type()));
		}
		if (!_convert_like(p_new, current, value, error)) {
			return error;
		}
		target.set_indexed(i, value, valid, oob);
	} else {
		if (!Variant::has_member(target.get_type(), p_name)) {
			return vformat("%s has no part '%s'.", Variant::get_type_name(target.get_type()), p_name);
		}
		if (!_convert(p_new, Variant::get_member_type(target.get_type(), p_name), value, error)) {
			return vformat("'%s': %s", p_name, error);
		}
		target.set_named(p_name, value, valid);
	}
	if (!valid) {
		return vformat("'%s' could not be set.", p_name);
	}
	it->value.value = target;
	return _write_back(p_session, held, target);
}

// An argument of Runtime.callFunctionOn as a value: by value, a number JSON cannot hold, or a value the console holds.
static bool _argument_value(CdpSession &p_session, const Variant &p_argument, Variant &r_value, String &r_error) {
	if (p_argument.get_type() != Variant::DICTIONARY) {
		r_error = "An argument must be an object.";
		return false;
	}
	const Dictionary arg = p_argument;
	if (arg.has("objectId")) {
		const String id = arg["objectId"];
		HashMap<String, CdpEvalState::Held>::ConstIterator it = p_session.get_console_state().eval.held.find(id);
		if (!it) {
			r_error = "The value is not held by the console any more.";
			return false;
		}
		r_value = it->value.value;
		return true;
	}
	if (arg.has("unserializableValue")) {
		const String text = arg["unserializableValue"];
		if (text == "NaN") {
			r_value = Math::NaN;
		} else if (text == "Infinity") {
			r_value = Math::INF;
		} else if (text == "-Infinity") {
			r_value = -Math::INF;
		} else {
			r_error = vformat("The value %s has no meaning in a game.", text.left(40));
			return false;
		}
		return true;
	}
	r_value = arg.has("value") ? arg["value"] : Variant();
	return true;
}

// The frontend edits a value of an opened object by evaluating what was typed and then sending a function that assigns it. That one
// function is recognised and done: `this[name] = value` on the held object, whatever it is. Any other function is JavaScript, and there is none.
static void _call_function_on(CdpSession &p_session, const Dictionary &p_params, CdpResponse &r_response) {
	if (!p_session.get_page()->console_runs_expressions()) {
		cdp_evaluate_throws(r_response, "Error", "The UI screen's preview runs no expressions, and a page runs no JavaScript.");
		return;
	}
	String declaration = cdp_get_string(p_params, "functionDeclaration");
	for (const char *space : { " ", "\t", "\n", "\r" }) {
		declaration = declaration.replace(space, "");
	}
	if (declaration != "function(a,b){this[a]=b;}" && declaration != "function(a,b){this[a]=b}") {
		cdp_evaluate_throws(r_response, "Error", "A page runs no JavaScript: this console edits the values of the game and does not run JavaScript functions.");
		return;
	}
	const String id = cdp_get_string(p_params, "objectId");
	const Variant *arguments = p_params.getptr("arguments");
	if (id.is_empty() || !arguments || arguments->get_type() != Variant::ARRAY || Array(*arguments).size() != 2) {
		cdp_evaluate_throws(r_response, "Error", "An edit needs the object and two arguments, the name and the value.");
		return;
	}
	const Array args = *arguments;
	Variant name;
	Variant value;
	String error;
	if (!_argument_value(p_session, args[0], name, error) || name.get_type() != Variant::STRING) {
		cdp_evaluate_throws(r_response, "Error", error.is_empty() ? String("The name of the property must be a string.") : error);
		return;
	}
	if (!_argument_value(p_session, args[1], value, error)) {
		cdp_evaluate_throws(r_response, "Error", error);
		return;
	}
	{
		NoErrorBreaks no_breaks;
		error = _assign(p_session, id, name, value);
	}
	if (!error.is_empty()) {
		cdp_evaluate_throws(r_response, "Error", error);
		return;
	}
	_notify_view(p_session);
	Dictionary result;
	result["type"] = "undefined";
	r_response.result["result"] = result;
}

// ---------------------------------------------------------------------------------------------------------------------
// The frames of a stopped game (board task 671)

bool cdp_evaluate_frame_scope(CdpSession &p_session, int p_frame, int p_scope, Array &r_result) {
	ScriptLanguage *language = _stack_language();
	if (!language || p_frame < 0 || p_frame >= language->debug_get_stack_level_count() || p_scope < 0 || p_scope > 2) {
		return false;
	}
	List<String> names;
	List<Variant> values;
	ScriptInstance *instance = language->debug_get_stack_level_instance(p_frame);
	Object *owner = instance ? instance->get_owner() : nullptr;
	if (p_scope == 0) {
		language->debug_get_stack_level_locals(p_frame, &names, &values);
	} else if (p_scope == 1) {
		language->debug_get_stack_level_members(p_frame, &names, &values);
	} else {
		language->debug_get_globals(&names, &values);
	}
	List<Variant>::ConstIterator v = values.begin();
	for (const String &name : names) {
		if (v == values.end() || r_result.size() >= MAX_PROPERTIES) {
			break;
		}
		Provenance from;
		if (p_scope == 1 && owner) {
			from.owner = owner->get_instance_id(); // A part of a member (a Vector2's x) is written back to it.
			from.key = name;
		}
		r_result.push_back(_property_row(name, _remote(p_session, *v, "godot-scope", true, from), p_scope == 1 && owner));
		++v;
	}
	return true;
}

// `this` of each of the first frames, for the stop that is being told to the client.
static void _frame_this(CdpSession &p_session, const Dictionary &p_params, CdpResponse &r_response) {
	ScriptLanguage *language = _stack_language();
	if (!language) {
		r_response.fail(CDP_ERROR_SERVER, "The game is not stopped.");
		return;
	}
	const int count = MIN(int(p_params.get("frames", 0)), language->debug_get_stack_level_count());
	Array result;
	for (int i = 0; i < count; i++) {
		ScriptInstance *instance = language->debug_get_stack_level_instance(i);
		Object *owner = instance ? instance->get_owner() : nullptr;
		if (owner) {
			result.push_back(_remote(p_session, Variant(owner), "godot-scope", true, Provenance()));
		} else {
			Dictionary none;
			none["type"] = "undefined";
			result.push_back(none);
		}
	}
	r_response.result["this"] = result;
}

// Debugger.setVariableValue: a member of the frame's object is written as the console writes a property. A local is a copy of what the
// engine keeps on its stack (there is no way to write one), and a global is an object whose properties are the thing to change.
static void _set_frame_variable(CdpSession &p_session, const Dictionary &p_params, CdpResponse &r_response) {
	ScriptLanguage *language = _stack_language();
	const int frame = p_params.get("frame", -1);
	if (!language || frame < 0 || frame >= language->debug_get_stack_level_count()) {
		r_response.fail(CDP_ERROR_SERVER, "The game is not stopped in that frame.");
		return;
	}
	const int scope = p_params.get("scopeNumber", 0);
	const String name = p_params.get("variableName", String());
	if (scope == 0) {
		r_response.fail(CDP_ERROR_SERVER, vformat("'%s' is a local of a paused frame: Godot keeps it on the stack and cannot write it. Change a member, or an object's property, or use the Console.", name));
		return;
	}
	if (scope != 1) {
		r_response.fail(CDP_ERROR_SERVER, vformat("'%s' is a global: change one of its properties.", name));
		return;
	}
	ScriptInstance *instance = language->debug_get_stack_level_instance(frame);
	Object *owner = instance ? instance->get_owner() : nullptr;
	if (!owner) {
		r_response.fail(CDP_ERROR_SERVER, "This frame has no object to write a member of.");
		return;
	}
	Variant value;
	String error;
	if (!_argument_value(p_session, p_params.get("newValue", Dictionary()), value, error)) {
		r_response.fail(CDP_ERROR_SERVER, error);
		return;
	}
	{
		NoErrorBreaks no_breaks;
		error = _set_property(owner, name, value);
	}
	if (!error.is_empty()) {
		r_response.fail(CDP_ERROR_SERVER, error);
	}
}

// ---------------------------------------------------------------------------------------------------------------------
// Conditional breakpoints and logpoints (board task 671)

namespace {
struct ConditionEntry {
	bool log = false;
	String text;
};
HashMap<String, Vector<ConditionEntry>> g_conditions; // "res://hero.gd:12" -> what the line's breakpoints ask for.
bool g_in_condition = false; // A condition that runs script that reaches a breakpoint is not asked again.
} // namespace

// An expression of a breakpoint, evaluated with the names of the top frame of the script that runs: its locals, its members, the autoloads.
static bool _evaluate_in_top_frame(const String &p_text, Variant &r_value, String &r_error) {
	Ref<Expression> expression;
	expression.instantiate();
	if (expression->parse(_rewrite(p_text)) != OK) {
		r_error = expression->get_error_text();
		return false;
	}
	CdpScope *scope = memnew(CdpScope);
	scope->set_session(nullptr);
	{
		NoErrorBreaks no_breaks;
		r_value = expression->execute(Array(), scope, false);
	}
	memdelete(scope);
	if (expression->has_execute_failed()) {
		r_error = expression->get_error_text();
		return false;
	}
	return true;
}

// `/** DEVTOOLS_LOGPOINT */` was taken off already: what is left is `console.log(a, b)` (or an expression of its own).
static String _logpoint_arguments(const String &p_text) {
	const int open = p_text.find("console.log(");
	if (open < 0) {
		return p_text;
	}
	const int begin = open + String("console.log(").length();
	const int end = p_text.rfind(")");
	return end > begin ? p_text.substr(begin, end - begin) : String();
}

static bool _breakpoint_filter(int p_line, const StringName &p_source) {
	const Vector<ConditionEntry> *entries = g_conditions.getptr(vformat("%s:%d", String(p_source), p_line));
	ScriptDebugger *debugger = EngineDebugger::get_script_debugger();
	if (!entries || g_in_condition || (debugger && debugger->is_skipping_breakpoints())) {
		return true;
	}
	g_in_condition = true;
	if (!g_condition_language) {
		for (int i = 0; i < ScriptServer::get_language_count(); i++) {
			if (ScriptServer::get_language(i)->get_name() == "GDScript") {
				g_condition_language = ScriptServer::get_language(i);
			}
		}
	}
	bool stop = false;
	for (const ConditionEntry &entry : *entries) {
		Variant value;
		String error;
		if (entry.log) {
			String arguments = _logpoint_arguments(entry.text);
			if (!_evaluate_in_top_frame("[" + arguments + "]", value, error)) {
				value = "Logpoint: " + error;
			}
			String message;
			if (value.get_type() == Variant::ARRAY) {
				for (const Variant &part : Array(value)) {
					message += (message.is_empty() ? "" : " ") + (part.get_type() == Variant::STRING ? String(part) : _variant_text(part));
				}
			} else {
				message = value;
			}
			ScriptLanguage *language = g_condition_language;
			cdp_output_game_log()->add(error.is_empty() ? CdpOutputLog::LEVEL_LOG : CdpOutputLog::LEVEL_WARNING, message,
					language ? language->debug_get_stack_level_function(0) : String(), String(p_source), p_line);
		} else if (!_evaluate_in_top_frame(entry.text, value, error)) {
			// A condition that cannot be evaluated stops the game, so the mistake shows where it is.
			cdp_output_game_log()->add(CdpOutputLog::LEVEL_WARNING, "Breakpoint condition `" + entry.text + "`: " + error, String(), String(p_source), p_line);
			stop = true;
		} else if (value.booleanize()) {
			stop = true;
		}
	}
	g_condition_language = nullptr;
	g_in_condition = false;
	return stop;
}

void cdp_set_breakpoint_conditions(const Array &p_table) {
	g_conditions.clear();
	for (const Variant &r : p_table) {
		const Dictionary row = r;
		Vector<ConditionEntry> entries;
		for (const Variant &e : Array(row.get("entries", Array()))) {
			const Dictionary entry = e;
			ConditionEntry c;
			c.log = entry.get("log", false);
			c.text = entry.get("text", String());
			entries.push_back(c);
		}
		g_conditions[vformat("%s:%d", String(row.get("path", String())), int(row.get("line", 0)))] = entries;
	}
	if (ScriptDebugger *debugger = EngineDebugger::get_script_debugger()) {
		debugger->set_breakpoint_filter(g_conditions.is_empty() ? nullptr : &_breakpoint_filter);
	}
}

void cdp_register_evaluate(CdpMethodTable &r_methods) {
	r_methods["Runtime.compileScript"] = _compile_script;
	r_methods["Runtime.globalLexicalScopeNames"] = _global_lexical_scope_names;
	r_methods["Godot.frameThis"] = _frame_this;
	r_methods["Godot.setFrameVariable"] = _set_frame_variable;
	r_methods["Runtime.callFunctionOn"] = _call_function_on;
}

} // namespace HtmlUI
