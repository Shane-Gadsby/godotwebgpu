/**************************************************************************/
/*  gdscript_safe_mode.h                                                  */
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

#include "gdscript_utility_functions.h"

#include "core/string/string_name.h"
#include "core/string/ustring.h"
#include "core/templates/hash_set.h"
#include "core/templates/list.h"
#include "core/templates/pair.h"
#include "core/variant/variant.h"

class GDScript;
class GDScriptParser;
class GDScriptSafeGuard;

// SafeMode: a closed world for scripts that are not trusted (mods).
//
// A root `GDScript` with safe mode on (set from C++ by whoever loads it, before `reload()`; a script cannot
// reach the switch) is held in by two layers, both in gdscript_safe_mode.cpp:
//
// 1. `check_syntax()` walks the parse tree before the analyzer runs. It must come first, because the analyzer
//    loads resources and evaluates constants. Every identifier must be declared by the script or be on a short
//    list, and every kind of node must be known.
// 2. `check_instruction()` runs before every instruction of a safe function. The byte code generator adds
//    `OPCODE_END + 1` to each opcode of a safe function, so the VM reaches this only for them, and normal
//    scripts run the same instructions as without safe mode. An opcode that is not listed is refused, and
//    so is any operation on an object that is not the script's own and was not granted.
//
// Both are allow lists: what upstream adds is refused until it is listed here.
class GDScriptSafeMode {
public:
	static constexpr int MAX_DEPTH = 200;
	static constexpr int64_t DEFAULT_BUDGET = 10'000'000;

	enum Result {
		ALLOW,
		REFUSE, // Abort the function and report `r_error`.
		STOP, // Abort the function quietly (the budget ran out and was already reported).
	};

	// An engine class a safe script may hold and use (registered by the module that has it, at startup). Nothing of it that
	// is not listed here can be called, read or written.
	struct NativeClass {
		HashSet<StringName> methods;
		HashSet<StringName> properties; // Read.
		HashSet<StringName> writable_properties;
		bool extendable = false; // A safe script may extend it.
		bool (*gate)(const Object *p_object) = nullptr; // False: this object is not to be touched at all.
	};

	static void register_native_class(const StringName &p_name, const NativeClass &p_class);
	static void unregister_native_classes();
	static const NativeClass *find_native_class(const StringName &p_name);

	// One `GDScriptFunction::call()` of a safe function. The outermost one on a thread starts the budget.
	class Entry {
		bool entered = false;
		static void _leave();

	public:
		// False if the function must not run (the instruction budget, the depth of calls, or its guard says so).
		bool enter(const GDScript *p_script);
		// Inline: every GDScript call destroys one, and a normal script must pay no more than the test.
		_FORCE_INLINE_ ~Entry() {
			if (unlikely(entered)) {
				_leave();
			}
		}
	};

	// Whether safe code is what is running on this thread: true inside a safe function, false again in what the engine calls back
	// while one waits (a HostScope), so a normal script's writes there are its own.
	static bool is_running();
	static int enter_host(); // Returns what leave_host() takes back.
	static void leave_host(int p_previous);

	static bool check_syntax(const GDScriptParser &p_parser, List<Pair<int, String>> &r_errors);

	// `p_code` points at the instruction, `p_opcode` is its opcode without the safe offset.
	static Result check_instruction(const GDScript *p_script, int p_opcode, const int *p_code, Variant *const *p_addresses,
			const StringName *p_names, const GDScriptUtilityFunctions::FunctionPtr *p_gds_utilities, String &r_error);
};
