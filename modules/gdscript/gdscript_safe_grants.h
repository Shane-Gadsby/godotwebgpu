/**************************************************************************/
/*  gdscript_safe_grants.h                                                */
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

#include "core/object/ref_counted.h"
#include "core/string/string_name.h"
#include "core/templates/hash_map.h"
#include "core/templates/hash_set.h"
#include "core/templates/local_vector.h"
#include "core/variant/variant.h"

class GDScript;

// How a game hands a safe script (gdscript_safe_mode.h) an object of its own. The script is never given the object: it gets
// a `GDScriptSafeProxy`, which has the methods and signals that the object's own script declares (none starting with `_`,
// none of the engine's, no properties), and filters every value that crosses it:
//
// - into the script (return values, signal arguments, arguments of a callback the game calls): plain values, and copies of
//   arrays, dictionaries and packed arrays. An object becomes its proxy if it was granted to the same scripts and nothing
//   otherwise; a Callable, a Signal or a RID of the game's becomes nothing.
// - into the game (arguments, return values of a callback): a proxy becomes its object, a Callable is wrapped so that what
//   the game passes to it is filtered too.
//
// So nothing the script holds leads to the engine, and revoking a grant or freeing the object leaves a proxy that does nothing.

// Which objects are granted to one set of scripts (one mod). Shared by their proxies.
class GDScriptSafeScope : public RefCounted {
	GDSOFTCLASS(GDScriptSafeScope, RefCounted);

public:
	HashMap<ObjectID, ObjectID> proxies; // Object to its proxy.
	HashSet<ObjectID> scripts; // The safe scripts that hold them.
};

class GDScriptSafeProxy : public RefCounted {
	GDSOFTCLASS(GDScriptSafeProxy, RefCounted);

	ObjectID target;
	Variant keep_alive; // The object, when it is a RefCounted.
	String label;
	Ref<GDScriptSafeScope> scope;
	// The names the target's script declared when it was granted that a script may use: not private and not the engine's.
	// That much about a name cannot change for one object, so a call does not ask again. Whether the object still has the
	// method is asked on every call. Never written after create(), so threads may read it.
	HashSet<StringName> declared_methods;
	HashSet<StringName> signal_names;
	HashMap<StringName, Callable> relays;

	// The target, if p_name is a method of it that a script may call; else null.
	Object *_get_method_target(const StringName &p_name) const;

protected:
	bool _get(const StringName &p_name, Variant &r_value) const;

public:
	static Ref<GDScriptSafeProxy> create(const Ref<GDScriptSafeScope> &p_scope, Object *p_object, const String &p_label);

	// Null once revoked, or once the object is gone.
	Object *get_target() const;
	const Ref<GDScriptSafeScope> &get_scope() const { return scope; }
	bool has_granted_method(const StringName &p_name) const;
	bool has_granted_signal(const StringName &p_name) const;
	void revoke();

	virtual Variant callp(const StringName &p_method, const Variant **p_args, int p_argcount, Callable::CallError &r_error) override;
	virtual String _to_string() override;
};

// The grants of one mod: names to objects, applied to every script added. A script reads a grant from a member variable of the
// same name, which is set when an instance is made (before `_init()`) and on the instances already made.
class GDScriptSafeGrants : public RefCounted {
	GDSOFTCLASS(GDScriptSafeGrants, RefCounted);

	Ref<GDScriptSafeScope> scope;
	HashMap<StringName, Ref<GDScriptSafeProxy>> grants;
	LocalVector<ObjectID> scripts;

	void _apply(GDScript *p_script, const StringName &p_name, const Ref<GDScriptSafeProxy> &p_proxy);

public:
	// A safe script that has been compiled.
	void add_script(GDScript *p_script);
	// A value the game hands one of these scripts other than through a grant (a component's `bind:` attribute): filtered as what
	// a granted object returns, except that the scripts' own objects and Callables stay as they are.
	Variant filter_for_script(const Variant &p_value) const;
	// Replaces what p_name held. Fails for a name starting with `_`, and for an object whose script declares nothing to use.
	Error grant(const StringName &p_name, Object *p_object);
	void revoke(const StringName &p_name);
	void revoke_all();
	PackedStringArray get_names() const;
	// The stand-in the scripts hold for p_name.
	Ref<GDScriptSafeProxy> get_proxy(const StringName &p_name) const;

	GDScriptSafeGrants();
};
