/**************************************************************************/
/*  gdscript_safe_grants.cpp                                              */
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

#include "gdscript_safe_grants.h"

#include "gdscript.h"
#include "gdscript_safe_mode.h"

#include "core/object/class_db.h"
#include "core/object/script_instance.h"
#include "core/object/script_language.h"
#include "core/variant/array.h"
#include "core/variant/callable.h"
#include "core/variant/dictionary.h"

namespace {

// Limits on copying one value across: a container may hold itself.
constexpr int MAX_DEPTH = 32;
constexpr int MAX_VALUES = 100000;

enum Direction {
	TO_SCRIPT,
	TO_SCRIPT_KEEPING_OWN, // as TO_SCRIPT, and what the scripts themselves made stays as it is
	TO_GAME,
};

Variant _convert(const Variant &p_value, const Ref<GDScriptSafeScope> &p_scope, Direction p_direction, int p_depth, int &r_left);

Variant _cross(const Variant &p_value, const Ref<GDScriptSafeScope> &p_scope, Direction p_direction) {
	int left = MAX_VALUES;
	return _convert(p_value, p_scope, p_direction, 0, left);
}

// A method of a granted object taken as a value (`api.greet`): calling it goes through the proxy.
class CallableSafeMethod : public CallableCustom {
	ObjectID proxy;
	StringName method;

	static bool _equal(const CallableCustom *p_a, const CallableCustom *p_b) {
		const CallableSafeMethod *a = static_cast<const CallableSafeMethod *>(p_a);
		const CallableSafeMethod *b = static_cast<const CallableSafeMethod *>(p_b);
		return a->proxy == b->proxy && a->method == b->method;
	}
	static bool _less(const CallableCustom *p_a, const CallableCustom *p_b) {
		return p_a < p_b;
	}

public:
	virtual uint32_t hash() const override { return method.hash() ^ uint32_t(uint64_t(proxy)); }
	virtual String get_as_text() const override { return "Granted::" + String(method); }
	virtual CompareEqualFunc get_compare_equal_func() const override { return _equal; }
	virtual CompareLessFunc get_compare_less_func() const override { return _less; }
	virtual StringName get_method() const override { return method; }
	virtual ObjectID get_object() const override { return proxy; }
	virtual bool is_valid() const override {
		const GDScriptSafeProxy *object = Object::cast_to<GDScriptSafeProxy>(ObjectDB::get_instance(proxy));
		return object && object->has_granted_method(method);
	}
	virtual void call(const Variant **p_arguments, int p_argcount, Variant &r_return_value, Callable::CallError &r_call_error) const override {
		Object *object = ObjectDB::get_instance(proxy);
		if (object == nullptr) {
			r_call_error.error = Callable::CallError::CALL_ERROR_INSTANCE_IS_NULL;
			return;
		}
		r_return_value = object->callp(method, p_arguments, p_argcount, r_call_error);
	}

	CallableSafeMethod(ObjectID p_proxy, const StringName &p_method) :
			proxy(p_proxy), method(p_method) {}
};

// A script's Callable as the game holds it: what the game passes in is filtered as a return value is.
class CallableSafeCallback : public CallableCustom {
	static bool _equal(const CallableCustom *p_a, const CallableCustom *p_b) {
		const CallableSafeCallback *a = static_cast<const CallableSafeCallback *>(p_a);
		const CallableSafeCallback *b = static_cast<const CallableSafeCallback *>(p_b);
		return a->scope == b->scope && a->inner == b->inner;
	}
	static bool _less(const CallableCustom *p_a, const CallableCustom *p_b) {
		return p_a < p_b;
	}

public:
	// Null unless p_callable is one of these: found by its comparison function, without RTTI.
	static const CallableSafeCallback *from(const Callable &p_callable) {
		return p_callable.is_custom() && p_callable.get_custom()->get_compare_equal_func() == &CallableSafeCallback::_equal ? static_cast<const CallableSafeCallback *>(p_callable.get_custom()) : nullptr;
	}

	const Callable inner;
	const Ref<GDScriptSafeScope> scope;

	virtual uint32_t hash() const override { return inner.hash(); }
	virtual String get_as_text() const override { return String(inner); }
	virtual CompareEqualFunc get_compare_equal_func() const override { return _equal; }
	virtual CompareLessFunc get_compare_less_func() const override { return _less; }
	virtual StringName get_method() const override { return inner.get_method(); }
	virtual ObjectID get_object() const override { return inner.get_object_id(); }
	virtual bool is_valid() const override { return inner.is_valid(); }
	virtual int get_argument_count(bool &r_is_valid) const override {
		return inner.get_argument_count(&r_is_valid);
	}
	virtual void call(const Variant **p_arguments, int p_argcount, Variant &r_return_value, Callable::CallError &r_call_error) const override {
		LocalVector<Variant> values;
		LocalVector<const Variant *> pointers;
		values.resize(p_argcount);
		pointers.resize(p_argcount);
		for (int i = 0; i < p_argcount; i++) {
			values[i] = _cross(*p_arguments[i], scope, TO_SCRIPT);
			pointers[i] = &values[i];
		}
		Variant returned;
		inner.callp(pointers.ptr(), p_argcount, returned, r_call_error);
		r_return_value = _cross(returned, scope, TO_GAME);
	}

	CallableSafeCallback(const Callable &p_inner, const Ref<GDScriptSafeScope> &p_scope) :
			inner(p_inner), scope(p_scope) {}
};

// Connected to a granted object's signal: emits the proxy's signal of the same name with filtered arguments. Its object is the
// proxy, so the connection goes when the proxy does.
class CallableSafeRelay : public CallableCustom {
	ObjectID proxy;
	StringName signal;

	static bool _equal(const CallableCustom *p_a, const CallableCustom *p_b) {
		return p_a == p_b;
	}
	static bool _less(const CallableCustom *p_a, const CallableCustom *p_b) {
		return p_a < p_b;
	}

public:
	virtual uint32_t hash() const override { return signal.hash() ^ uint32_t(uint64_t(proxy)); }
	virtual String get_as_text() const override { return "GrantedSignal::" + String(signal); }
	virtual CompareEqualFunc get_compare_equal_func() const override { return _equal; }
	virtual CompareLessFunc get_compare_less_func() const override { return _less; }
	virtual ObjectID get_object() const override { return proxy; }
	virtual void call(const Variant **p_arguments, int p_argcount, Variant &r_return_value, Callable::CallError &r_call_error) const override {
		r_call_error.error = Callable::CallError::CALL_OK;
		// The reference keeps the proxy alive through a handler that revokes it.
		const Ref<GDScriptSafeProxy> object = Object::cast_to<GDScriptSafeProxy>(ObjectDB::get_instance(proxy));
		if (object.is_null() || object->get_target() == nullptr) {
			return;
		}
		LocalVector<Variant> values;
		LocalVector<const Variant *> pointers;
		values.resize(p_argcount);
		pointers.resize(p_argcount);
		for (int i = 0; i < p_argcount; i++) {
			values[i] = _cross(*p_arguments[i], object->get_scope(), TO_SCRIPT);
			pointers[i] = &values[i];
		}
		object->emit_signalp(signal, pointers.ptr(), p_argcount);
	}

	CallableSafeRelay(ObjectID p_proxy, const StringName &p_signal) :
			proxy(p_proxy), signal(p_signal) {}
};

// Whether p_object is one of these scripts' own: an instance of one of them, or one of them.
bool _is_own(Object *p_object, const Ref<GDScriptSafeScope> &p_scope) {
	const GDScript *script = Object::cast_to<GDScript>(p_object);
	const Ref<Script> instance_script = p_object->get_script();
	if (instance_script.is_valid()) {
		script = Object::cast_to<GDScript>(instance_script.ptr());
	}
	while (script && !script->is_root_script()) {
		script = script->get_owner_script();
	}
	return script && p_scope->scripts.has(script->get_instance_id());
}

// The proxy a script may hold for p_object: itself if it is one of this scope, the proxy of a granted object, else null.
Ref<GDScriptSafeProxy> _proxy_for(Object *p_object, const Ref<GDScriptSafeScope> &p_scope) {
	GDScriptSafeProxy *proxy = Object::cast_to<GDScriptSafeProxy>(p_object);
	if (proxy) {
		return proxy->get_scope() == p_scope ? Ref<GDScriptSafeProxy>(proxy) : Ref<GDScriptSafeProxy>();
	}
	HashMap<ObjectID, ObjectID>::ConstIterator E = p_scope->proxies.find(p_object->get_instance_id());
	return E ? Ref<GDScriptSafeProxy>(Object::cast_to<GDScriptSafeProxy>(ObjectDB::get_instance(E->value))) : Ref<GDScriptSafeProxy>();
}

Variant _convert(const Variant &p_value, const Ref<GDScriptSafeScope> &p_scope, Direction p_direction, int p_depth, int &r_left) {
	if (p_depth > MAX_DEPTH || --r_left < 0) {
		return Variant();
	}
	switch (p_value.get_type()) {
		case Variant::OBJECT: {
			Object *object = p_value.get_validated_object();
			if (object == nullptr) {
				return Variant();
			}
			if (p_direction != TO_GAME) {
				if (p_direction == TO_SCRIPT_KEEPING_OWN && _is_own(object, p_scope)) {
					return p_value;
				}
				const Ref<GDScriptSafeProxy> proxy = _proxy_for(object, p_scope);
				return proxy.is_valid() ? Variant(proxy) : Variant();
			}
			const GDScriptSafeProxy *proxy = Object::cast_to<GDScriptSafeProxy>(object);
			if (proxy) {
				return proxy->get_scope() == p_scope ? Variant(proxy->get_target()) : Variant();
			}
			return p_value; // The script's own.
		}
		case Variant::CALLABLE: {
			const Callable callable = p_value;
			if (callable.is_null()) {
				return Variant();
			}
			if (p_direction == TO_GAME) {
				return Callable(memnew(CallableSafeCallback(callable, p_scope)));
			}
			if (p_direction == TO_SCRIPT_KEEPING_OWN) {
				Object *object = callable.get_object();
				if (object && _is_own(object, p_scope)) {
					return p_value;
				}
			}
			// Only the script's own, coming back.
			const CallableSafeCallback *wrapped = CallableSafeCallback::from(callable);
			return wrapped && wrapped->scope == p_scope ? Variant(wrapped->inner) : Variant();
		}
		case Variant::SIGNAL: {
			const Signal signal = p_value;
			Object *object = signal.get_object();
			if (object == nullptr) {
				return Variant();
			}
			if (p_direction != TO_GAME) {
				if (p_direction == TO_SCRIPT_KEEPING_OWN && _is_own(object, p_scope)) {
					return p_value;
				}
				const Ref<GDScriptSafeProxy> proxy = _proxy_for(object, p_scope);
				return proxy.is_valid() && proxy->has_granted_signal(signal.get_name()) ? Variant(Signal(proxy.ptr(), signal.get_name())) : Variant();
			}
			const GDScriptSafeProxy *proxy = Object::cast_to<GDScriptSafeProxy>(object);
			if (proxy) {
				Object *target = proxy->get_scope() == p_scope ? proxy->get_target() : nullptr;
				return target ? Variant(Signal(target, signal.get_name())) : Variant();
			}
			return p_value;
		}
		case Variant::ARRAY: {
			const Array from = p_value;
			Array to;
			if (from.is_typed() && from.get_typed_builtin() != Variant::OBJECT) {
				to.set_typed(from.get_typed_builtin(), StringName(), Variant());
			}
			for (int i = 0; i < from.size() && r_left > 0; i++) {
				to.push_back(_convert(from[i], p_scope, p_direction, p_depth + 1, r_left));
			}
			return to;
		}
		case Variant::DICTIONARY: {
			const Dictionary from = p_value;
			Dictionary to;
			if (from.is_typed() && from.get_typed_key_builtin() != Variant::OBJECT && from.get_typed_value_builtin() != Variant::OBJECT) {
				to.set_typed(from.get_typed_key_builtin(), StringName(), Variant(), from.get_typed_value_builtin(), StringName(), Variant());
			}
			for (const KeyValue<Variant, Variant> &E : from) {
				if (r_left <= 0) {
					break;
				}
				const Variant key = _convert(E.key, p_scope, p_direction, p_depth + 1, r_left);
				if (key.get_type() == Variant::NIL && E.key.get_type() != Variant::NIL) {
					continue;
				}
				to[key] = _convert(E.value, p_scope, p_direction, p_depth + 1, r_left);
			}
			return to;
		}
		case Variant::RID:
			return p_direction == TO_GAME ? p_value : Variant();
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
			return p_value.duplicate(); // They are passed by reference.
		default:
			return p_value;
	}
}

// Whether _convert() hands a value of this type over as it is, in either direction: it holds no object and nothing shared.
_FORCE_INLINE_ bool _crosses_unchanged(Variant::Type p_type) {
	return p_type != Variant::OBJECT && p_type != Variant::CALLABLE && p_type != Variant::SIGNAL && p_type != Variant::ARRAY &&
			p_type != Variant::DICTIONARY && p_type != Variant::RID && (p_type < Variant::PACKED_BYTE_ARRAY || p_type >= Variant::VARIANT_MAX);
}

// A name a script may use on p_object: declared by its own script, not private and not the engine's.
bool _is_grantable_name(const Object *p_object, const StringName &p_name) {
	const String name = p_name;
	return !name.begins_with("_") && !name.begins_with("@") && name != "free" && !ClassDB::has_method(p_object->get_class_name(), p_name) &&
			!ClassDB::has_signal(p_object->get_class_name(), p_name);
}

} // namespace

Ref<GDScriptSafeProxy> GDScriptSafeProxy::create(const Ref<GDScriptSafeScope> &p_scope, Object *p_object, const String &p_label) {
	Ref<GDScriptSafeProxy> proxy;
	proxy.instantiate();
	proxy->scope = p_scope;
	proxy->label = p_label;
	proxy->target = p_object->get_instance_id();
	if (Object::cast_to<RefCounted>(p_object)) {
		proxy->keep_alive = p_object;
	}
	const Ref<Script> script = p_object->get_script();
	List<MethodInfo> methods;
	script->get_script_method_list(&methods);
	for (const MethodInfo &method : methods) {
		const StringName name = method.name;
		if (_is_grantable_name(p_object, name)) {
			proxy->declared_methods.insert(name);
		}
	}
	List<MethodInfo> signals;
	script->get_script_signal_list(&signals);
	for (const MethodInfo &signal : signals) {
		const StringName name = signal.name;
		if (!_is_grantable_name(p_object, name) || proxy->signal_names.has(name)) {
			continue;
		}
		proxy->signal_names.insert(name);
		proxy->add_user_signal(signal);
		const Callable relay(memnew(CallableSafeRelay(proxy->get_instance_id(), name)));
		if (p_object->connect(name, relay) == OK) {
			proxy->relays[name] = relay;
		}
	}
	return proxy;
}

Object *GDScriptSafeProxy::get_target() const {
	return ObjectDB::get_instance(target);
}

Object *GDScriptSafeProxy::_get_method_target(const StringName &p_name) const {
	Object *object = get_target();
	const ScriptInstance *instance = object ? object->get_script_instance() : nullptr;
	// A name the script gained since the grant (set_script(), a reload) is looked at in full.
	if (instance == nullptr || (!declared_methods.has(p_name) && !_is_grantable_name(object, p_name))) {
		return nullptr;
	}
	return instance->has_method(p_name) ? object : nullptr;
}

bool GDScriptSafeProxy::has_granted_method(const StringName &p_name) const {
	return _get_method_target(p_name) != nullptr;
}

bool GDScriptSafeProxy::has_granted_signal(const StringName &p_name) const {
	return get_target() && signal_names.has(p_name);
}

void GDScriptSafeProxy::revoke() {
	Object *object = get_target();
	if (object) {
		for (const KeyValue<StringName, Callable> &E : relays) {
			if (object->is_connected(E.key, E.value)) {
				object->disconnect(E.key, E.value);
			}
		}
	}
	relays.clear();
	// What the script connected goes too: a lambda there holds its instance, which holds this.
	for (const StringName &name : signal_names) {
		List<Object::Connection> made;
		get_signal_connection_list(name, &made);
		for (const Object::Connection &connection : made) {
			while (is_connected(name, connection.callable)) {
				disconnect(name, connection.callable);
			}
		}
	}
	scope->proxies.erase(target);
	target = ObjectID();
	keep_alive = Variant();
}

bool GDScriptSafeProxy::_get(const StringName &p_name, Variant &r_value) const {
	if (has_granted_method(p_name)) {
		r_value = Callable(memnew(CallableSafeMethod(get_instance_id(), p_name)));
		return true;
	}
	if (has_granted_signal(p_name)) {
		r_value = Signal(this, p_name);
		return true;
	}
	return false;
}

// Nothing of `Object` is reached: only what is granted.
Variant GDScriptSafeProxy::callp(const StringName &p_method, const Variant **p_args, int p_argcount, Callable::CallError &r_error) {
	Object *object = _get_method_target(p_method);
	if (object == nullptr) {
		r_error.error = get_target() ? Callable::CallError::CALL_ERROR_INVALID_METHOD : Callable::CallError::CALL_ERROR_INSTANCE_IS_NULL;
		return Variant();
	}
	// Arguments are copied only if one of them has to be changed on the way: a call of plain values allocates nothing.
	bool unchanged = true;
	for (int i = 0; i < p_argcount && unchanged; i++) {
		unchanged = _crosses_unchanged(p_args[i]->get_type());
	}
	LocalVector<Variant> values;
	LocalVector<const Variant *> pointers;
	if (!unchanged) {
		values.resize(p_argcount);
		pointers.resize(p_argcount);
		for (int i = 0; i < p_argcount; i++) {
			values[i] = _cross(*p_args[i], scope, TO_GAME);
			pointers[i] = &values[i];
		}
		p_args = pointers.ptr();
	}
	// The method may revoke this proxy and drop the last reference to it.
	const Ref<GDScriptSafeProxy> self(this);
	// The method is the game's code and does what it does as the game, though a script called it: what it writes into a page
	// is not the script's. The script's own code it calls back into enters safe mode again.
	const int previous = GDScriptSafeMode::enter_host();
	const Variant returned = object->callp(p_method, p_args, p_argcount, r_error);
	GDScriptSafeMode::leave_host(previous);
	if (_crosses_unchanged(returned.get_type())) {
		return returned;
	}
	return _cross(returned, scope, TO_SCRIPT);
}

String GDScriptSafeProxy::_to_string() {
	return "<Granted:" + label + ">";
}

GDScriptSafeGrants::GDScriptSafeGrants() {
	scope.instantiate();
}

void GDScriptSafeGrants::_apply(GDScript *p_script, const StringName &p_name, const Ref<GDScriptSafeProxy> &p_proxy) {
	p_script->safe_mode_grant(p_proxy.ptr());
	p_script->safe_mode_set_value(p_name, p_proxy);
}

void GDScriptSafeGrants::add_script(GDScript *p_script) {
	scope->scripts.insert(p_script->get_instance_id());
	ERR_FAIL_NULL(p_script);
	ERR_FAIL_COND(!p_script->is_safe_mode() || !p_script->is_root_script());
	scripts.push_back(p_script->get_instance_id());
	for (const KeyValue<StringName, Ref<GDScriptSafeProxy>> &E : grants) {
		_apply(p_script, E.key, E.value);
	}
}

Variant GDScriptSafeGrants::filter_for_script(const Variant &p_value) const {
	return _cross(p_value, scope, TO_SCRIPT_KEEPING_OWN);
}

Error GDScriptSafeGrants::grant(const StringName &p_name, Object *p_object) {
	const String name = p_name;
	ERR_FAIL_COND_V_MSG(!name.is_valid_ascii_identifier() || name.begins_with("_"), ERR_INVALID_PARAMETER,
			vformat("A grant needs a variable name that does not start with \"_\", not \"%s\".", name));
	ERR_FAIL_NULL_V_MSG(p_object, ERR_INVALID_PARAMETER, vformat("Nothing to grant as \"%s\".", name));
	const Ref<Script> script = p_object->get_script();
	ERR_FAIL_COND_V_MSG(script.is_null() || p_object->get_script_instance() == nullptr || Object::cast_to<GDScriptSafeProxy>(p_object), ERR_INVALID_PARAMETER,
			vformat("The object granted as \"%s\" has no script, so there is nothing of it a sandboxed script could use. Grant an object whose script declares the API.", name));

	const ObjectID id = p_object->get_instance_id();
	Ref<GDScriptSafeProxy> proxy;
	HashMap<ObjectID, ObjectID>::Iterator existing = scope->proxies.find(id);
	if (existing) {
		proxy = Ref<GDScriptSafeProxy>(Object::cast_to<GDScriptSafeProxy>(ObjectDB::get_instance(existing->value)));
	}
	HashMap<StringName, Ref<GDScriptSafeProxy>>::Iterator held = grants.find(p_name);
	if (held) {
		if (proxy.is_valid() && held->value == proxy) {
			return OK;
		}
		revoke(p_name);
	}
	if (proxy.is_null()) {
		proxy = GDScriptSafeProxy::create(scope, p_object, name);
		scope->proxies[id] = proxy->get_instance_id();
	}
	grants[p_name] = proxy;
	for (const ObjectID &script_id : scripts) {
		GDScript *safe = ObjectDB::get_instance<GDScript>(script_id);
		if (safe) {
			_apply(safe, p_name, proxy);
		}
	}
	return OK;
}

void GDScriptSafeGrants::revoke(const StringName &p_name) {
	HashMap<StringName, Ref<GDScriptSafeProxy>>::Iterator held = grants.find(p_name);
	if (!held) {
		return;
	}
	const Ref<GDScriptSafeProxy> proxy = held->value;
	grants.remove(held);
	bool granted_twice = false;
	for (const KeyValue<StringName, Ref<GDScriptSafeProxy>> &E : grants) {
		granted_twice = granted_twice || E.value == proxy;
	}
	for (const ObjectID &script_id : scripts) {
		GDScript *safe = ObjectDB::get_instance<GDScript>(script_id);
		if (safe) {
			safe->safe_mode_set_value(p_name, Variant());
			if (!granted_twice) {
				safe->safe_mode_revoke(proxy.ptr());
			}
		}
	}
	if (!granted_twice) {
		proxy->revoke();
	}
}

void GDScriptSafeGrants::revoke_all() {
	for (const String &name : get_names()) {
		revoke(name);
	}
}

PackedStringArray GDScriptSafeGrants::get_names() const {
	PackedStringArray names;
	for (const KeyValue<StringName, Ref<GDScriptSafeProxy>> &E : grants) {
		names.push_back(E.key);
	}
	return names;
}

Ref<GDScriptSafeProxy> GDScriptSafeGrants::get_proxy(const StringName &p_name) const {
	HashMap<StringName, Ref<GDScriptSafeProxy>>::ConstIterator E = grants.find(p_name);
	return E ? E->value : Ref<GDScriptSafeProxy>();
}
