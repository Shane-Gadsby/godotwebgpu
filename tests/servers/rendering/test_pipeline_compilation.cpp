/**************************************************************************/
/*  test_pipeline_compilation.cpp                                         */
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

#include "tests/test_macros.h"

TEST_FORCE_LINK(test_pipeline_compilation)

#ifdef RD_ENABLED

#include "core/os/os.h"
#include "core/os/semaphore.h"
#include "core/os/thread.h"
#include "core/templates/safe_refcount.h"
#include "servers/rendering/renderer_rd/pipeline_compilation.h"

namespace TestPipelineCompilation {

// Stands for a pipeline: compiling it takes until release() where p_held is set.
class TestCompilation : public PipelineCompilation {
	bool held = false;
	Semaphore gate;

protected:
	virtual void _compile() override {
		compiled_on = Thread::get_caller_id();
		started.set();
		if (held) {
			gate.wait();
		}
		compiles.increment();
	}
	virtual void _finished() override { finishes.increment(); }

public:
	SafeFlag started;
	SafeNumeric<int> compiles;
	SafeNumeric<int> finishes;
	Thread::ID compiled_on = Thread::UNASSIGNED_ID;

	void release() { gate.post(); }
	TestCompilation(bool p_held = false) :
			held(p_held) {}
};

struct Asker {
	Ref<PipelineCompilation> compilation;
	LocalVector<Ref<PipelineCompilation>> all;
	bool cancel = false;
	SafeFlag returned;
	Thread thread;

	static void run(void *p_self) {
		Asker *self = static_cast<Asker *>(p_self);
		if (self->cancel) {
			self->compilation->cancel();
		} else if (self->compilation.is_valid()) {
			self->compilation->finish();
		} else {
			PipelineCompilation::finish_all(self->all);
		}
		self->returned.set();
	}
	void start() { thread.start(&Asker::run, this); }
};

static bool wait_for(const SafeFlag &p_flag, int p_msec = 5000) {
	for (int i = 0; i < p_msec && !p_flag.is_set(); i++) {
		OS::get_singleton()->delay_usec(1000);
	}
	return p_flag.is_set();
}

TEST_CASE("[Servers][PipelineCompilation] A second thread that needs a pipeline being made waits until it is made") {
	Ref<TestCompilation> compilation = memnew(TestCompilation(true));
	PipelineCompilation::submit(compilation, true);
	REQUIRE(wait_for(compilation->started));

	Asker asker;
	asker.compilation = compilation;
	asker.start();
	CHECK_FALSE(wait_for(asker.returned, 100));
	CHECK_FALSE(compilation->is_done());

	compilation->release();
	CHECK(wait_for(asker.returned));
	CHECK(compilation->is_done());
	CHECK(compilation->compiles.get() == 1);
	asker.thread.wait_to_finish();
}

TEST_CASE("[Servers][PipelineCompilation] A thread that needs a pipeline nobody has started makes it itself, once") {
	Ref<TestCompilation> compilation = memnew(TestCompilation);
	compilation->finish();
	CHECK(compilation->compiled_on == Thread::get_caller_id());
	compilation->finish();
	CHECK(compilation->compiles.get() == 1);
	CHECK(compilation->finishes.get() == 1);
}

TEST_CASE("[Servers][PipelineCompilation] Waiting for several makes the ones not started while another is made elsewhere") {
	Ref<TestCompilation> slow = memnew(TestCompilation(true));
	Ref<TestCompilation> queued = memnew(TestCompilation);
	PipelineCompilation::submit(slow, true);
	REQUIRE(wait_for(slow->started));

	Asker asker;
	asker.all.push_back(slow);
	asker.all.push_back(queued);
	asker.start();
	CHECK(wait_for(queued->started));
	CHECK_FALSE(asker.returned.is_set());

	queued->finish(); // Made already, unless finish_all() left it: then this unsticks the asker.
	slow->release();
	CHECK(wait_for(asker.returned));
	asker.thread.wait_to_finish();
}

TEST_CASE("[Servers][PipelineCompilation] Cancelling drops one not started and waits for one being made") {
	Ref<TestCompilation> queued = memnew(TestCompilation);
	Asker dropper;
	dropper.compilation = queued;
	dropper.cancel = true;
	dropper.start();
	CHECK(wait_for(dropper.returned, 500));
	queued->finish(); // Does nothing for a cancelled one, and unsticks the thread if cancel() waits for it.
	dropper.thread.wait_to_finish();
	CHECK(queued->compiles.get() == 0);
	CHECK(queued->finishes.get() == 1);

	// The shader may be freed when cancel() returns, so not before the compile has.
	Ref<TestCompilation> running = memnew(TestCompilation(true));
	PipelineCompilation::submit(running, true);
	REQUIRE(wait_for(running->started));
	Asker asker;
	asker.compilation = running;
	asker.cancel = true;
	asker.start();
	CHECK_FALSE(wait_for(asker.returned, 100));

	running->release();
	CHECK(wait_for(asker.returned));
	CHECK(running->compiles.get() == 1);
	asker.thread.wait_to_finish();
}

} // namespace TestPipelineCompilation

#endif // RD_ENABLED
