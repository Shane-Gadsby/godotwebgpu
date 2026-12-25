/**************************************************************************/
/*  gdscript_safe_guard.h                                                 */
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

#include "core/object/object_id.h"
#include "core/object/ref_counted.h"
#include "core/os/mutex.h"
#include "core/string/ustring.h"
#include "core/templates/hash_set.h"
#include "core/templates/local_vector.h"
#include "core/templates/safe_refcount.h"
#include "core/variant/variant.h"

class GDScript;

// What limits how much harm safe scripts (gdscript_safe_mode.h) can do to the game: time per frame, memory, log lines and
// refused operations. One guard is shared by the scripts of one mod. When a limit is passed the guard disables them: their
// functions stop running, and one error says why.
//
// Threads may share it: what changes is behind a mutex, and whether it is disabled is atomic. The scripts' variables are
// only walked on the main thread, where a walk cannot meet a container another thread is changing under it.
//
// This limits denial of service, it does not prevent it: one engine operation on a large value cannot be interrupted.
class GDScriptSafeGuard : public RefCounted {
	GDCLASS(GDScriptSafeGuard, RefCounted);

public:
	struct Limits {
		uint64_t frame_budget_usec = 8000; // A frame that spends more than this is a strike.
		uint64_t spike_usec = 100000; // One frame that spends more than this disables at once.
		int strike_limit = 30; // Strikes within `strike_window` frames that disable.
		int strike_window = 120;
		int64_t memory_bytes = 64 * 1024 * 1024; // Retained by the scripts, and built up within one entry.
		int log_lines = 50; // Printed lines in one second.
		int64_t log_bytes = 64 * 1024; // Printed characters in one second.
		int max_refusals = 20; // Refused operations and exhausted instruction budgets, over the guard's life.
	};

	// The largest String and the longest Array, Dictionary or packed array one operation of a safe script may make.
	static constexpr int64_t MAX_STRING_LENGTH = 4 * 1024 * 1024;
	static constexpr int64_t MAX_ELEMENTS = 1024 * 1024;
	static constexpr int64_t MAX_DECOMPRESSED_BYTES = 16 * 1024 * 1024;

private:
	mutable Mutex mutex;
	SafeFlag disabled;
	String name;
	Limits limits;
	String disabled_reason;
	LocalVector<ObjectID> scripts;

	uint64_t frame = UINT64_MAX;
	uint64_t frame_used_usec = 0;
	bool frame_struck = false;
	LocalVector<uint64_t> strikes; // Frame numbers.

	uint64_t log_window_start = 0;
	int log_window_lines = 0;
	int64_t log_window_bytes = 0;

	int refusals = 0;
	uint64_t last_memory_check_usec = 0;
	int64_t allocated_since_check = 0;

	void _enter_frame();

public:
	void setup(const String &p_name, const Limits &p_limits);
	const String &get_name() const { return name; }
	const Limits &get_limits() const { return limits; }

	_FORCE_INLINE_ bool is_disabled() const { return disabled.is_set(); }
	String get_disabled_reason() const {
		MutexLock lock(mutex);
		return disabled_reason;
	}
	void disable(const String &p_reason);

	void add_script(const GDScript *p_script);

	// Time: `p_usec` is what the running entry has used so far. False (and disabled) when the frame's spike limit is passed.
	bool check_time(uint64_t p_usec);
	// The end of an outermost entry: what it took, and what its large operations asked for.
	void end_entry(uint64_t p_usec, int64_t p_allocated);

	// False (and disabled) when this line makes too many.
	bool note_log(int64_t p_characters);
	void note_refusal();

	// The bytes the scripts hold on to now, in their variables: what it walks is capped, and passing the cap counts as too much.
	int64_t measure_memory() const;

	// The bytes one method call or operator would newly make, roughly, so it can be refused before it runs. 0 when it makes
	// nothing large. -1 when a single value would pass the limits above.
	static int64_t estimate_call(const Variant &p_base, const StringName &p_method, const Variant *const *p_args, int p_argcount);
	static int64_t estimate_range(const Variant *const *p_args, int p_argcount);
	static int64_t estimate_operator(int p_operator, const Variant &p_left, const Variant &p_right);
};
