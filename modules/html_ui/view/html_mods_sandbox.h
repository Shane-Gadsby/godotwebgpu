/**************************************************************************/
/*  html_mods_sandbox.h                                                   */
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
#include "core/object/script_language.h"
#include "core/string/ustring.h"
#include "core/variant/callable.h"
#include "core/variant/variant.h"

// The scripts of a SANDBOXED mod (view/html_mods.cpp): GDScript's safe mode (modules/gdscript/gdscript_safe_mode.h), what of
// HtmlElement, HtmlEvent and HtmlComponent such a script may use, and the limits on it. Without the gdscript module nothing
// here does anything, and SANDBOXED mods run no script.
namespace HtmlUI {
namespace ModSandbox {

bool is_available();
void register_classes();
void unregister_classes();

// The limits of one mod's scripts, from the project settings. Kept as a RefCounted so this header needs no gdscript.
Ref<RefCounted> make_guard(const String &p_mod_id);
bool is_disabled(const Ref<RefCounted> &p_guard);
String get_disabled_reason(const Ref<RefCounted> &p_guard);

// Whether the code running now is a mod's sandboxed script (not the game's own code it called into).
bool is_running_mod_code();

// Counts a refused operation against the limits of p_object's script, when it is a sandboxed mod's (the guard disables the mod
// at its limit). Nothing for any other object.
void note_refusal(Object *p_object);

// Held while the engine calls a script (a listener, a component method): what a normal script does in there is not the mod's,
// even when a mod's call (`focus()`, `set_attribute()`) led to it.
struct HostCall {
	int previous = 0;
	HostCall();
	~HostCall();
};

// The objects the game has granted to one mod's scripts (modules/gdscript/gdscript_safe_grants.h).
Ref<RefCounted> make_grants();
Error grant(const Ref<RefCounted> &p_grants, const StringName &p_name, Object *p_object);
void revoke(const Ref<RefCounted> &p_grants, const StringName &p_name);
void revoke_all(const Ref<RefCounted> &p_grants);
PackedStringArray get_grant_names(const Ref<RefCounted> &p_grants);

// p_value as these grants' scripts may be handed it by the game (GDScriptSafeGrants::filter_for_script()).
Variant filter_value(const Ref<RefCounted> &p_grants, const Variant &p_value);
// Whether p_callable is a sandboxed mod script's: its method, or a lambda of one.
bool is_mod_callable(const Callable &p_callable);

// Compiles p_path in safe mode, with p_grants. Null, with r_problem set, when it must not or cannot be loaded.
Ref<Script> load_script(const String &p_path, const Ref<RefCounted> &p_guard, const Ref<RefCounted> &p_grants, String &r_problem);

} // namespace ModSandbox
} // namespace HtmlUI
