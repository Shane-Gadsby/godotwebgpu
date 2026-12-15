/**************************************************************************/
/*  pipeline_compile_log.cpp                                              */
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

#include "pipeline_compile_log.h"

#include "core/object/worker_thread_pool.h"
#include "core/os/os.h"

bool PipelineCompileLog::enabled = false;
bool PipelineCompileLog::initialized = false;
Mutex PipelineCompileLog::mutex;
FILE *PipelineCompileLog::file = nullptr;
uint64_t PipelineCompileLog::start_usec = 0;
uint64_t PipelineCompileLog::last_frame_usec = 0;
uint32_t PipelineCompileLog::frame_fg_count = 0;
uint64_t PipelineCompileLog::frame_fg_usec = 0;
uint32_t PipelineCompileLog::total_fg_count = 0;
uint32_t PipelineCompileLog::total_bg_count = 0;

void PipelineCompileLog::_init() {
	MutexLock lock(mutex);
	if (initialized) {
		return;
	}
	String path = OS::get_singleton()->get_environment("GODOT_PIPELINE_LOG");
	if (!path.is_empty()) {
#ifdef _MSC_VER
		// MSVC's runtime deprecates fopen (an error under werror); clang-cl uses the same runtime.
		if (fopen_s(&file, path.utf8().get_data(), "w") != 0) {
			file = nullptr;
		}
#else
		file = fopen(path.utf8().get_data(), "w");
#endif
		if (file) {
			enabled = true;
			start_usec = OS::get_singleton()->get_ticks_usec();
			fprintf(file, "# start_ticks_usec=%llu\n", (unsigned long long)start_usec);
			fprintf(file, "# kind\tt_ms\tframe_or_dur\tthread\tdur_ms\textra\tname\n");
		}
	}
	initialized = true;
}

bool PipelineCompileLog::is_background_thread() {
	WorkerThreadPool *pool = WorkerThreadPool::get_singleton();
	return pool && pool->get_caller_task_id() != WorkerThreadPool::INVALID_TASK_ID;
}

void PipelineCompileLog::record(Kind p_kind, const String &p_name, uint64_t p_duration_usec, uint32_t p_extra) {
	if (!is_enabled()) {
		return;
	}
	const bool background = is_background_thread();
	const uint64_t now = OS::get_singleton()->get_ticks_usec();
	static const char *kind_names[KIND_MAX] = { "render", "compute", "wait", "setup" };
	MutexLock lock(mutex);
	if (!file) {
		return;
	}
	// A wait is always a stall of the thread that waits. A setup scope is a line of its own: it often encloses pipelines
	// that are logged themselves, so counting it in the frame's compile time would count them twice.
	if (p_kind == KIND_SETUP) {
		// Not counted.
	} else if (!background || p_kind == KIND_WAIT) {
		frame_fg_count++;
		frame_fg_usec += p_duration_usec;
		total_fg_count++;
	} else {
		total_bg_count++;
	}
	fprintf(file, "P\t%.3f\t%s\t%s\t%.3f\t%u\t%s\n", (now - start_usec) / 1000.0, kind_names[p_kind], background ? "bg" : "fg", p_duration_usec / 1000.0, p_extra, p_name.utf8().get_data());
	fflush(file);
}

void PipelineCompileLog::frame_end(uint64_t p_frame_index) {
	if (!is_enabled()) {
		return;
	}
	const uint64_t now = OS::get_singleton()->get_ticks_usec();
	MutexLock lock(mutex);
	if (!file) {
		return;
	}
	if (last_frame_usec != 0) {
		fprintf(file, "F\t%.3f\t%llu\t-\t%.3f\t%u\tfg_compile_ms=%.3f\n", (now - start_usec) / 1000.0, (unsigned long long)p_frame_index, (now - last_frame_usec) / 1000.0, frame_fg_count, frame_fg_usec / 1000.0);
	}
	last_frame_usec = now;
	frame_fg_count = 0;
	frame_fg_usec = 0;
	fflush(file);
}
