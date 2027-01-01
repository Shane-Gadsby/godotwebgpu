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

#include "gdscript_safe_guard.h"
#include "gdscript_utility_functions.h"

#include "core/os/os.h"
#include "core/string/string_name.h"
#include "core/string/ustring.h"
#include "core/templates/hash_set.h"
#include "core/templates/list.h"
#include "core/templates/pair.h"
#include "core/templates/safe_refcount.h"
#include "core/variant/variant.h"

class GDScript;
class GDScriptParser;

// What a thread has left to spend in safe functions, for the guard (the mod) whose functions are running. Outside the
// class below so that it is complete where that class declares one, and with constant values only, so that reaching the
// thread's copy takes no check for a first use.
struct GDScriptSafeModeBudget {
	int depth = 0; // Of safe calls, whosever they are.
	int host_depth = 0; // The depth at the latest call back into the engine's own code (ModSandbox::HostCall).
	// Loop turns and calls until the next look (`GDScriptSafeMode::refill()`), and those left of the entry's budget after that.
	int64_t steps = 0;
	int64_t left = 0;
	bool reported = false;
	// With a guard: how many steps between two looks at the clock, and when the last look was.
	int64_t quantum = 0;
	uint64_t last_look_usec = 0;
	// Of the outermost entry into this guard's scripts.
	GDScriptSafeGuard *guard = nullptr;
	uint64_t start_usec = 0;
	int64_t allocated = 0; // Bytes the large operations of this entry asked for.
	uint32_t calls = 0;
};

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
	// Compiling: the longest source, the deepest nesting of brackets and blocks the parser takes, the deepest tree the
	// rest of the compiler is given (`a + a + ...` makes one level a term), the sum of the depths of the initialisers
	// of a file's constants and variables (which the analyzer may follow one into the next) and its inner classes.
	static constexpr int64_t MAX_SOURCE_LENGTH = 1024 * 1024;
	static constexpr int MAX_NESTING = 128;
	static constexpr int MAX_TREE_DEPTH = 512;
	static constexpr int MAX_INITIALIZER_DEPTHS = 4096;
	static constexpr int MAX_CLASSES = 256;
	// Elements that comparing, hashing, printing and copying containers may visit between two looks at the clock
	// (`Variant::walk_left`), and in all of compiling one file. Containers that share their elements take exponential
	// time, inside one engine operation, which nothing else can stop.
	static constexpr int64_t WALK_LIMIT = 4 * 1024 * 1024;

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

	// What a guard instruction lets through without asking: bits of its second word.
	enum GuardFlags {
		GUARD_VALUE = 1, // A plain value (not an object, Callable or Signal) may.
		GUARD_CALLABLE = 2, // A Callable may.
		GUARD_SIGNAL = 4, // A Signal may, whatever the arguments.
	};
	static constexpr int GUARD_SIZE = 4; // The opcode, the flags, the index of its two cache words, the address of the base.

	using Budget = GDScriptSafeModeBudget;
	static inline thread_local Budget budget;

	// The clock is read every so many steps, adapted so that the reads are about this far apart: how far past its frame's
	// time a script can run.
	static constexpr uint64_t LOOK_EVERY_USEC = 50;
	// The steps ran out: true if the entry has some left and its guard's frame has time (the count starts again).
	static bool refill();
	// The wall clock, looked at on engine calls too (one may take long): true, and the entry is stopped, when the guard
	// says the frame has had enough.
	static bool over_time();

	// One `GDScriptFunction::call()` of a safe function. The outermost one on a thread, and the outermost one into the
	// scripts of another guard, starts that guard's budget: its time is its own, whoever called it.
	class Entry {
		bool entered = false;
		bool started = false;
		Budget *outer = nullptr; // Set aside while another guard's scripts run, inside them.

	public:
		// False if the function must not run (the budget, the depth of calls, or its guard says so). Inline: every call of
		// a safe function goes through it.
		_FORCE_INLINE_ bool enter(int64_t p_budget, GDScriptSafeGuard *p_guard) {
			Budget &b = budget;
			if (unlikely(p_guard != nullptr) && unlikely(p_guard->is_disabled())) {
				return false;
			}
			if (unlikely(b.depth >= MAX_DEPTH)) {
				return _too_deep();
			}
			if (b.depth == 0 || unlikely(p_guard != b.guard)) {
				_start(p_budget, p_guard);
			} else if (unlikely(--b.steps < 0) && !refill()) {
				// A call counts as a step, or recursion that branches would run for ever without one loop.
				return false;
			}
			b.depth++;
			entered = true;
			return true;
		}
		// Inline: every GDScript call destroys one, and a normal script must pay no more than the test.
		_FORCE_INLINE_ ~Entry() {
			if (unlikely(entered)) {
				--budget.depth;
				if (unlikely(started)) {
					_exit_call();
				}
			}
		}

	private:
		void _start(int64_t p_budget, GDScriptSafeGuard *p_guard);
		void _exit_call();
		static bool _too_deep();
	};

	// Whether safe code is what is running on this thread: true inside a safe function, false again in what the engine calls back
	// while one waits (a ModSandbox::HostCall), so a normal script's writes there are its own.
	static bool is_running();
	static int enter_host(); // Returns what leave_host() takes back.
	static void leave_host(int p_previous);

	static bool check_syntax(const GDScriptParser &p_parser, List<Pair<int, String>> &r_errors);

	// `p_code` points at the instruction, `p_opcode` is its opcode without the safe offset.
	static Result check_instruction(const GDScript *p_script, int p_opcode, const int *p_code, Variant *const *p_addresses,
			const StringName *p_names, const GDScriptUtilityFunctions::FunctionPtr *p_gds_utilities, String &r_error);

	// A value past the size limits: REFUSE with the message.
	static Result refuse_size(String &r_error);

	// The budget ran out: REFUSE with the message the first time, STOP after.
	static Result out_of_budget(String &r_error);

	// A guard stands before a call or a named access whose base the compiler could not vouch for.
	// `p_guard` points at the guard, the guarded instruction follows it. On ALLOW for an object, `r_cache` remembers
	// which class of this file (word 0) or which one object (word 1) may, so that the next time is two compares
	// (`GDScriptFunction::_safe_guard_remembers()`).
	static Result check_guard(const GDScript *p_script, const int *p_guard, Variant *const *p_addresses,
			const StringName *p_names, SafeNumeric<uint64_t> *r_cache, String &r_error);

	// For the code generator: what it may decide while compiling.
	static bool is_allowed_utility(const StringName &p_name);
	static bool is_allowed_gdscript_utility(const StringName &p_name);
	static bool is_denied_value_method(const StringName &p_name);
	static bool is_log_utility(const StringName &p_name);
	static bool is_sized_value_method(const StringName &p_name);
	// An operator whose result can be large (a String, Array or packed array added to, a String formatted).
	static bool is_sized_operator(int p_operator, Variant::Type p_left) {
		if (p_operator == Variant::OP_ADD) {
			return p_left == Variant::STRING || p_left == Variant::ARRAY || (p_left >= Variant::PACKED_BYTE_ARRAY && p_left < Variant::VARIANT_MAX);
		}
		return p_operator == Variant::OP_MODULE && p_left == Variant::STRING;
	}
	static bool is_allowed_callable_method(const StringName &p_name);
	static bool is_plain_signal_method(const StringName &p_name);
	// What may be called on a signal the script itself declares, given the number of arguments of the call.
	static bool is_allowed_own_signal_method(const StringName &p_name, int p_argument_count);
	// A value of this static type holds no object and names none: its operators, members and methods reach nothing.
	static bool is_plain_value_type(Variant::Type p_type) {
		return p_type != Variant::NIL && p_type != Variant::OBJECT && p_type != Variant::CALLABLE && p_type != Variant::SIGNAL && p_type < Variant::VARIANT_MAX;
	}
	// The one integer quotient that does not fit, the lowest int by -1: WebAssembly traps on it, so safe mode refuses it.
	static bool is_trapping_division(const Variant &p_left, const Variant &p_right);
	// Whether an instruction reaches nothing whatever its operands are (it only counts towards the budget).
	static bool is_plain_opcode(int p_opcode);
};
