/**************************************************************************/
/*  test_resource_loader_threads.cpp                                      */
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

TEST_FORCE_LINK(test_resource_loader_threads)

#ifdef THREADS_ENABLED

#include "core/io/resource_loader.h"
#include "core/object/worker_thread_pool.h"
#include "core/os/mutex.h"
#include "core/os/os.h"
#include "core/os/semaphore.h"
#include "core/os/thread.h"

namespace TestResourceLoaderThreads {

// Stands in for GDScript's cache: one lock a thread holds while it works on a script, lets go of through an unlock
// allowance zone when it waits on the worker pool, and a script load on another thread needs to get anywhere.
// A loader that wants that lock is a scene that is being loaded, whose script needs the cache.
class LockedLoader : public ResourceFormatLoader {
	GDSOFTCLASS(LockedLoader, ResourceFormatLoader)

public:
	BinaryMutex *cache_lock = nullptr;
	String probe_path;
	Semaphore started;
	SafeFlag got_cache_lock;

	virtual Ref<Resource> load(const String &p_path, const String &p_original_path = "", Error *r_error = nullptr, bool p_use_sub_threads = false, float *r_progress = nullptr, CacheMode p_cache_mode = CACHE_MODE_REUSE) override {
		started.post();
		// Three seconds is far longer than the other thread needs, and a stuck run still ends, so a failure is a
		// failed check and not a test that never finishes.
		for (int i = 0; i < 3000; i++) {
			if (cache_lock->try_lock()) {
				got_cache_lock.set();
				cache_lock->unlock();
				break;
			}
			OS::get_singleton()->delay_usec(1000);
		}
		if (r_error) {
			*r_error = OK;
		}
		Ref<Resource> res;
		res.instantiate();
		return res;
	}

	virtual bool recognize_path(const String &p_path, const String &p_for_type = String()) const override { return p_path == probe_path; }
	virtual bool handles_type(const String &p_type) const override { return p_type == "Resource"; }
	virtual void get_recognized_extensions(List<String> *p_extensions) const override { p_extensions->push_back("lockprobe"); }
	virtual String get_resource_type(const String &p_path) const override { return p_path == probe_path ? "Resource" : ""; }
};

// The thread that holds the cache lock and then wants the same resource the loader thread is busy with, as a script
// does that preloads a scene somebody else is already loading.
struct Holder {
	LockedLoader *loader = nullptr;
	BinaryMutex *cache_lock = nullptr;
	Semaphore holding;
	SafeFlag finished;
	Ref<Resource> result;

	static void run(void *p_userdata) {
		Holder *holder = static_cast<Holder *>(p_userdata);
		{
			MutexLock lock(*holder->cache_lock);
			uint32_t zone = WorkerThreadPool::thread_enter_unlock_allowance_zone(lock);
			holder->holding.post();
			// The other load is now running and about to ask for the lock.
			holder->loader->started.wait();
			holder->result = ResourceLoader::load(holder->loader->probe_path);
			WorkerThreadPool::thread_exit_unlock_allowance_zone(zone);
		}
		holder->finished.set();
	}
};

static void load_on_thread(void *p_userdata) {
	LockedLoader *loader = static_cast<LockedLoader *>(p_userdata);
	Ref<Resource> res = ResourceLoader::load(loader->probe_path);
}

static bool wait_for_flag(const SafeFlag &p_flag, int p_ms) {
	for (int i = 0; i < p_ms && !p_flag.is_set(); i++) {
		OS::get_singleton()->delay_usec(1000);
	}
	return p_flag.is_set();
}

TEST_CASE("[ResourceLoader][Threads] A thread that waits for a load a worker pool task is running lets go of its unlockable locks") {
	BinaryMutex cache_lock;
	Ref<LockedLoader> loader;
	loader.instantiate();
	loader->cache_lock = &cache_lock;
	loader->probe_path = "res://test_resource_loader_threads_pool.lockprobe";
	ResourceLoader::add_resource_format_loader(loader);

	Holder holder;
	holder.loader = loader.ptr();
	holder.cache_lock = &cache_lock;
	Thread holder_thread;
	holder_thread.start(Holder::run, &holder);
	holder.holding.wait();

	// Loaded by a pool task, which the holder then has to wait for.
	CHECK(ResourceLoader::load_threaded_request(loader->probe_path) == OK);

	CHECK_MESSAGE(wait_for_flag(holder.finished, 10000), "The holder never got its load back.");
	CHECK_MESSAGE(loader->got_cache_lock.is_set(), "The load was left waiting for a lock the waiting thread held.");
	holder_thread.wait_to_finish();

	Ref<Resource> res = ResourceLoader::load_threaded_get(loader->probe_path);
	CHECK(res.is_valid());
	CHECK(holder.result == res);

	res.unref();
	holder.result.unref();
	ResourceLoader::remove_resource_format_loader(loader);
}

TEST_CASE("[ResourceLoader][Threads] A thread that waits for a load another thread is running lets go of its unlockable locks") {
	BinaryMutex cache_lock;
	Ref<LockedLoader> loader;
	loader.instantiate();
	loader->cache_lock = &cache_lock;
	loader->probe_path = "res://test_resource_loader_threads_user.lockprobe";
	ResourceLoader::add_resource_format_loader(loader);

	Holder holder;
	holder.loader = loader.ptr();
	holder.cache_lock = &cache_lock;
	Thread holder_thread;
	holder_thread.start(Holder::run, &holder);
	holder.holding.wait();

	// Loaded by a thread of its own, as the main thread does with load().
	Thread loading_thread;
	loading_thread.start(load_on_thread, loader.ptr());

	CHECK_MESSAGE(wait_for_flag(holder.finished, 10000), "The holder never got its load back.");
	CHECK_MESSAGE(loader->got_cache_lock.is_set(), "The load was left waiting for a lock the waiting thread held.");
	holder_thread.wait_to_finish();
	loading_thread.wait_to_finish();

	CHECK(holder.result.is_valid());

	holder.result.unref();
	ResourceLoader::remove_resource_format_loader(loader);
}

} // namespace TestResourceLoaderThreads

#endif // THREADS_ENABLED
