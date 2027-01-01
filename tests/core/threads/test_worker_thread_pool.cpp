/**************************************************************************/
/*  test_worker_thread_pool.cpp                                           */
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

TEST_FORCE_LINK(test_worker_thread_pool)

#include "core/object/callable_mp.h"
#include "core/object/worker_thread_pool.h"
#include "core/os/os.h"
#include "core/os/thread.h"

namespace TestWorkerThreadPool {

static LocalVector<SafeNumeric<int>> counter;
static SafeFlag exit;

static void static_test(void *p_arg) {
	counter[(uint64_t)p_arg].increment();
	counter[0].add(2);
}
static void static_callable_test() {
	counter[0].sub(2);
}
TEST_CASE("[WorkerThreadPool] Leaving the script languages with low priority tasks queued") {
	// What a game that quits while pipelines are compiling does (task 1204): threads that find the low priority queue
	// over its limit go to sleep, and used to be waited for forever.
	WorkerThreadPool *pool = memnew(WorkerThreadPool(false));
	pool->init(4, 0.25); // One low priority task at a time, so the rest stay queued and three threads sleep.

	static SafeNumeric<uint32_t> done;
	done.set(0);
	for (int i = 0; i < 8; i++) {
		pool->add_native_task([](void *) {
			OS::get_singleton()->delay_usec(20000);
			done.increment();
		},
				nullptr, false);
	}

	struct Exit {
		WorkerThreadPool *pool = nullptr;
		SafeFlag returned;
	} exit_call;
	exit_call.pool = pool;
	Thread thread;
	thread.start([](void *p_userdata) {
		Exit *call = (Exit *)p_userdata;
		call->pool->exit_languages_threads();
		call->returned.set();
	},
			&exit_call);

	const uint64_t deadline = OS::get_singleton()->get_ticks_msec() + 10000;
	while (!exit_call.returned.is_set() && OS::get_singleton()->get_ticks_msec() < deadline) {
		OS::get_singleton()->delay_usec(1000);
	}
	CHECK_MESSAGE(exit_call.returned.is_set(), "exit_languages_threads() never returned.");
	CHECK(done.get() == 8);

	// Failing: new tasks wake the sleeping threads, so the call returns and the pool can be freed.
	while (!exit_call.returned.is_set()) {
		pool->add_native_task([](void *) {}, nullptr, true);
		OS::get_singleton()->delay_usec(1000);
	}
	thread.wait_to_finish();
	memdelete(pool);
}

TEST_CASE("[WorkerThreadPool] Leaving the script languages while tasks still add tasks") {
	// A pipeline compile adds a task that saves the pipeline cache. Threads that had once been idle stayed counted, so
	// the pool could go on to leave the languages with one of them busy again, whose next task then blocked for good.
	struct State {
		WorkerThreadPool *pool = nullptr;
		SafeFlag last_ran;
		SafeFlag returned;
		Thread thread;
	};
	// On the heap, as a failure leaves a pool thread blocked, which nothing can free.
	State *state = memnew(State);
	state->pool = memnew(WorkerThreadPool(false));
	state->pool->init(4, 0.5);

	state->pool->add_native_task([](void *p_userdata) {
		OS::get_singleton()->delay_usec(50000); // Long enough for the other three to be counted as idle.
		((State *)p_userdata)->pool->add_native_task([](void *p_inner) {
			OS::get_singleton()->delay_usec(100000); // Outlives the task that added it.
			((State *)p_inner)->pool->add_native_task([](void *p_last) { ((State *)p_last)->last_ran.set(); }, p_inner, true);
		},
				p_userdata, true);
		OS::get_singleton()->delay_usec(30000); // So that another thread takes it, not this one.
	},
			state, true);
	state->thread.start([](void *p_userdata) {
		State *s = (State *)p_userdata;
		s->pool->exit_languages_threads();
		s->returned.set();
	},
			state);

	const uint64_t deadline = OS::get_singleton()->get_ticks_msec() + 10000;
	while (!state->returned.is_set() && OS::get_singleton()->get_ticks_msec() < deadline) {
		OS::get_singleton()->delay_usec(1000);
	}
	CHECK_MESSAGE(state->returned.is_set(), "exit_languages_threads() never returned.");
	if (state->returned.is_set()) {
		CHECK(state->last_ran.is_set());
		state->thread.wait_to_finish();
		memdelete(state->pool);
		memdelete(state);
	}
}

TEST_CASE("[WorkerThreadPool] Process threads using individual tasks") {
	for (int iterations = 0; iterations < 500; iterations++) {
		const int count = Math::pow(2.0f, Math::random(0.0f, 5.0f));
		const bool low_priority = Math::rand() % 2;

		LocalVector<WorkerThreadPool::TaskID> tasks1;
		LocalVector<WorkerThreadPool::TaskID> tasks2;
		tasks1.resize(count);
		tasks2.resize(count);

		counter.clear();
		counter.resize(count);
		for (int i = 0; i < count; i++) {
			tasks1[i] = WorkerThreadPool::get_singleton()->add_native_task(static_test, (void *)(uintptr_t)i, low_priority);
			tasks2[i] = WorkerThreadPool::get_singleton()->add_task(callable_mp_static(static_callable_test), !low_priority);
		}
		for (int i = 0; i < count; i++) {
			WorkerThreadPool::get_singleton()->wait_for_task_completion(tasks1[i]);
			WorkerThreadPool::get_singleton()->wait_for_task_completion(tasks2[i]);
		}

		bool all_run_once = true;
		for (int i = 0; i < count; i++) {
			//Reduce number of check messages
			all_run_once &= counter[i].get() == 1;
		}
		CHECK(all_run_once);
	}
}

static void static_group_test(void *p_arg, uint32_t p_index) {
	counter[p_index].increment();
	counter[0].add((uintptr_t)p_arg);
}
static void static_callable_group_test(uint32_t p_index) {
	counter[p_index].increment();
	counter[0].sub(2);
}
TEST_CASE("[WorkerThreadPool] Process elements using group tasks") {
	for (int iterations = 0; iterations < 500; iterations++) {
		const int count = Math::pow(2.0f, Math::random(0.0f, 5.0f));
		const int tasks = Math::pow(2.0f, Math::random(0.0f, 5.0f));
		const bool low_priority = Math::rand() % 2;

		counter.clear();
		counter.resize(count);
		WorkerThreadPool::GroupID group1 = WorkerThreadPool::get_singleton()->add_native_group_task(static_group_test, (void *)2, count, tasks, !low_priority);
		WorkerThreadPool::GroupID group2 = WorkerThreadPool::get_singleton()->add_group_task(callable_mp_static(static_callable_group_test), count, tasks, low_priority);
		WorkerThreadPool::get_singleton()->wait_for_group_task_completion(group1);
		WorkerThreadPool::get_singleton()->wait_for_group_task_completion(group2);

		bool all_run_once = true;
		for (int i = 0; i < count; i++) {
			//Reduce number of check messages
			all_run_once &= counter[i].get() == 2;
		}
		CHECK(all_run_once);
	}
}

static void static_test_daemon(void *p_arg) {
	while (!exit.is_set()) {
		counter[0].add(1);
		WorkerThreadPool::get_singleton()->yield();
	}
}

static void static_busy_task(void *p_arg) {
	while (!exit.is_set()) {
		OS::get_singleton()->delay_usec(1);
	}
}

static void static_legit_task(void *p_arg) {
	*((bool *)p_arg) = counter[0].get() > 0;
	counter[1].add(1);
}

TEST_CASE("[WorkerThreadPool] Run a yielding daemon as the only hope for other tasks to run") {
	exit.clear();
	counter.clear();
	counter.resize(2);

	WorkerThreadPool::TaskID daemon_task_id = WorkerThreadPool::get_singleton()->add_native_task(static_test_daemon, nullptr, true);

	int num_threads = WorkerThreadPool::get_singleton()->get_thread_count();

	// Keep all the other threads busy.
	LocalVector<WorkerThreadPool::TaskID> task_ids;
	for (int i = 0; i < num_threads - 1; i++) {
		task_ids.push_back(WorkerThreadPool::get_singleton()->add_native_task(static_busy_task, nullptr, true));
	}

	LocalVector<bool> legit_task_needed_yield;
	int legit_tasks_count = num_threads * 4;
	legit_task_needed_yield.resize(legit_tasks_count);
	for (int i = 0; i < legit_tasks_count; i++) {
		legit_task_needed_yield[i] = false;
		task_ids.push_back(WorkerThreadPool::get_singleton()->add_native_task(static_legit_task, &legit_task_needed_yield[i], i >= legit_tasks_count / 2));
	}

	while (counter[1].get() != legit_tasks_count) {
		OS::get_singleton()->delay_usec(1);
	}

	exit.set();
	for (uint32_t i = 0; i < task_ids.size(); i++) {
		WorkerThreadPool::get_singleton()->wait_for_task_completion(task_ids[i]);
	}
	WorkerThreadPool::get_singleton()->notify_yield_over(daemon_task_id);
	WorkerThreadPool::get_singleton()->wait_for_task_completion(daemon_task_id);

	CHECK_MESSAGE(counter[0].get() > 0, "Daemon task should have looped at least once.");
	CHECK_MESSAGE(counter[1].get() == legit_tasks_count, "All legit tasks should have been able to run.");

	bool all_needed_yield = true;
	for (int i = 0; i < legit_tasks_count; i++) {
		if (!legit_task_needed_yield[i]) {
			all_needed_yield = false;
			break;
		}
	}
	CHECK_MESSAGE(all_needed_yield, "All legit tasks should have needed the daemon yielding to run.");
}

static SafeNumeric<uint32_t> arrived;
static SafeNumeric<uint32_t> met;

// Waits, having stepped aside, until as many tasks as there are threads are here at once.
static void static_step_aside_task(void *p_arg) {
	WorkerThreadPool *pool = WorkerThreadPool::get_singleton();
	const bool stepped_aside = pool->step_aside();
	const uint32_t all = pool->get_thread_count();
	arrived.increment();
	const uint64_t deadline = OS::get_singleton()->get_ticks_msec() + 2000;
	while (arrived.get() < all && OS::get_singleton()->get_ticks_msec() < deadline) {
		OS::get_singleton()->delay_usec(100);
	}
	if (arrived.get() >= all) {
		met.increment();
	}
	if (stepped_aside) {
		pool->step_back();
	}
}

TEST_CASE("[WorkerThreadPool] Low priority tasks that step aside let the next ones run") {
	const int num_threads = WorkerThreadPool::get_singleton()->get_thread_count();
	arrived.set(0);
	met.set(0);

	LocalVector<WorkerThreadPool::TaskID> task_ids;
	for (int i = 0; i < num_threads; i++) {
		task_ids.push_back(WorkerThreadPool::get_singleton()->add_native_task(static_step_aside_task, nullptr, false));
	}
	for (WorkerThreadPool::TaskID id : task_ids) {
		WorkerThreadPool::get_singleton()->wait_for_task_completion(id);
	}

	CHECK_MESSAGE(met.get() == (uint32_t)num_threads, "All the low priority tasks should have been running at once.");
}

} // namespace TestWorkerThreadPool
