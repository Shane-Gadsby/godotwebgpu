/**************************************************************************/
/*  pipeline_compilation.h                                                */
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
#include "core/object/worker_thread_pool.h"
#include "core/os/thread.h"
#include "core/templates/local_vector.h"

// One pipeline to make on a worker thread, which any thread that needs it can make itself or wait for.
//
// It replaces waiting on the pool task: a pool thread that waits for a task runs other tasks on top of the
// waiting one, other resource loads included, which then wait in the same way. And a task id only says
// something to the one thread that takes it, while several may need the same pipeline, and whoever frees
// the shader must know that its compile is still running.
class PipelineCompilation : public RefCounted {
	enum State {
		QUEUED, // Nobody has started it.
		RUNNING,
		DONE, // Made, failed or cancelled.
	};

	State state = QUEUED;
	Thread::ID runner = Thread::UNASSIGNED_ID;

	void _task(Ref<PipelineCompilation> p_self);
	bool _run_if_queued();
	void _wait();

protected:
	virtual void _compile() = 0;
	// Called once, when the compilation ends by being made or cancelled.
	virtual void _finished() {}

public:
	// Gives the compilation to the worker pool.
	static void submit(const Ref<PipelineCompilation> &p_compilation, bool p_high_priority);

	// Returns once it is made: makes it here if no thread has started it, and waits if one has. No other
	// task of the pool runs on the calling thread while it waits.
	void finish();
	// finish() for several. Makes all those not started first, so the thread is not idle while others are waited for.
	static void finish_all(const LocalVector<Ref<PipelineCompilation>> &p_compilations);
	// Returns once no thread is compiling it and none will, which is when its creation object may be freed.
	void cancel();

	bool is_done() const;
};
