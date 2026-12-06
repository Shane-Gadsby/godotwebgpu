/**************************************************************************/
/*  pipeline_compile_log.h                                                */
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

#include "core/os/mutex.h"
#include "core/os/os.h"
#include "core/string/ustring.h"

#include <cstdio>

// A diagnostic for pipeline stutter: when the environment variable GODOT_PIPELINE_LOG names a file, every pipeline
// creation (and every wait for a background one) is timed and written there, with whether it ran on the thread that
// draws the frame (a hitch) or on a worker (hidden), and so is every frame's duration. Off, it costs one branch.
class PipelineCompileLog {
public:
	enum Kind {
		KIND_RENDER,
		KIND_COMPUTE,
		KIND_WAIT, // The caller blocked for a background compile to finish.
		KIND_SETUP, // Other work a feature does the first time it is switched on (shader modules, NGX features), see Scope.
		KIND_MAX
	};

private:
	static bool enabled;
	static bool initialized;
	static Mutex mutex;
	static FILE *file;
	static uint64_t start_usec;
	static uint64_t last_frame_usec;
	static uint32_t frame_fg_count;
	static uint64_t frame_fg_usec;
	static uint32_t total_fg_count;
	static uint32_t total_bg_count;

	static void _init();

public:
	static _FORCE_INLINE_ bool is_enabled() {
		if (unlikely(!initialized)) {
			_init();
		}
		return enabled;
	}

	// True when the calling thread is a worker pool task (a pipeline compiled here does not stall the frame).
	static bool is_background_thread();

	static void record(Kind p_kind, const String &p_name, uint64_t p_duration_usec, uint32_t p_extra);
	static void frame_end(uint64_t p_frame_index);

	// Times a block of first-use work that is not a pipeline creation and logs it as KIND_SETUP; free when logging is off.
	class Scope {
		const char *name;
		uint64_t start_usec = 0;

	public:
		_FORCE_INLINE_ explicit Scope(const char *p_name) :
				name(p_name) {
			if (PipelineCompileLog::is_enabled()) {
				start_usec = OS::get_singleton()->get_ticks_usec();
			}
		}
		_FORCE_INLINE_ ~Scope() {
			if (start_usec != 0) {
				PipelineCompileLog::record(KIND_SETUP, name, OS::get_singleton()->get_ticks_usec() - start_usec, 0);
			}
		}
	};
};
