/**************************************************************************/
/*  pipeline_compilation.cpp                                              */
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

#include "pipeline_compilation.h"

#include "core/os/condition_variable.h"
#include "core/os/mutex.h"

// One lock for every compilation: it is only held to change a state, and few threads ever wait.
static BinaryMutex compilation_mutex;
static ConditionVariable compilation_done;
// The pool keeps a task until someone waits for it.
static LocalVector<WorkerThreadPool::TaskID> compilation_task_ids;
// How many of them there are before the completed ones are looked for again: twice those left the last time, so
// that thousands of queued compilations are not gone through for each new one.
static const uint32_t MIN_TASK_IDS_TO_SWEEP = 64;
static uint32_t task_ids_to_sweep = MIN_TASK_IDS_TO_SWEEP;

void PipelineCompilation::_task(Ref<PipelineCompilation> p_self) {
	_run_if_queued();
}

bool PipelineCompilation::_run_if_queued() {
	{
		MutexLock lock(compilation_mutex);
		if (state != QUEUED) {
			return false;
		}
		state = RUNNING;
		runner = Thread::get_caller_id();
	}

	_compile();
	_finished();

	{
		MutexLock lock(compilation_mutex);
		state = DONE;
		compilation_done.notify_all();
	}
	return true;
}

void PipelineCompilation::_wait() {
	MutexLock lock(compilation_mutex);
	// A compile that asks for its own pipeline would wait for itself. None does.
	ERR_FAIL_COND(state == RUNNING && runner == Thread::get_caller_id());
	while (state != DONE) {
		compilation_done.wait(lock);
	}
}

void PipelineCompilation::submit(const Ref<PipelineCompilation> &p_compilation, bool p_high_priority) {
	ERR_FAIL_COND(p_compilation.is_null());

	LocalVector<WorkerThreadPool::TaskID> finished_ids;
	{
		MutexLock lock(compilation_mutex);
		if (compilation_task_ids.size() >= task_ids_to_sweep) {
			for (uint32_t i = 0; i < compilation_task_ids.size();) {
				if (WorkerThreadPool::get_singleton()->is_task_completed(compilation_task_ids[i])) {
					finished_ids.push_back(compilation_task_ids[i]);
					compilation_task_ids.remove_at_unordered(i);
				} else {
					i++;
				}
			}
			task_ids_to_sweep = MAX(MIN_TASK_IDS_TO_SWEEP, compilation_task_ids.size() * 2);
		}
	}
	// Returns at once for a completed task.
	for (WorkerThreadPool::TaskID id : finished_ids) {
		WorkerThreadPool::get_singleton()->wait_for_task_completion(id);
	}

	const WorkerThreadPool::TaskID id = WorkerThreadPool::get_singleton()->add_template_task(p_compilation.ptr(), &PipelineCompilation::_task, p_compilation, p_high_priority, "PipelineCompilation");
	MutexLock lock(compilation_mutex);
	compilation_task_ids.push_back(id);
}

void PipelineCompilation::finish() {
	if (!_run_if_queued()) {
		_wait();
	}
}

void PipelineCompilation::finish_all(const LocalVector<Ref<PipelineCompilation>> &p_compilations) {
	bool all_done = true;
	for (const Ref<PipelineCompilation> &compilation : p_compilations) {
		all_done = all_done && compilation->is_done();
	}
	// Resource loads are low priority tasks, and only a few of those run at a time. One that is here for a while
	// lets the next one start, or a threaded load with sub-threads compiles a few pipelines at a time.
	WorkerThreadPool *pool = WorkerThreadPool::get_singleton();
	const bool stepped_aside = !all_done && pool->step_aside();

	for (const Ref<PipelineCompilation> &compilation : p_compilations) {
		compilation->_run_if_queued();
	}
	for (const Ref<PipelineCompilation> &compilation : p_compilations) {
		compilation->_wait();
	}

	if (stepped_aside) {
		pool->step_back();
	}
}

void PipelineCompilation::cancel() {
	bool cancelled = false;
	{
		MutexLock lock(compilation_mutex);
		if (state == QUEUED) {
			state = DONE;
			cancelled = true;
			compilation_done.notify_all();
		}
	}
	if (cancelled) {
		_finished();
	} else {
		_wait();
	}
}

bool PipelineCompilation::is_done() const {
	MutexLock lock(compilation_mutex);
	return state == DONE;
}
