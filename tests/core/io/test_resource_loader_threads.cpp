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
#include "core/templates/hash_map.h"

namespace TestResourceLoaderThreads {

// A graph of resources that load one another, as scenes, materials and textures do with sub threads. A path is
// "res://<test>/<node>.graphprobe" and its dependencies are in `dependencies`.
class GraphLoader : public ResourceFormatLoader {
	GDSOFTCLASS(GraphLoader, ResourceFormatLoader)

public:
	HashMap<String, Vector<String>> dependencies;
	// Like the binary loader, which puts its resource in the cache before it has read the properties.
	bool register_early = false;
	// A resource holds on to what it loaded, as a scene does. Not for a cycle, which would never be freed.
	bool keep_dependencies = false;
	// Each of these loads waits for all of them to have started, the first time it runs.
	int gated = 0;
	SafeNumeric<int> arrived;
	SafeNumeric<int> met; // Gated loads that saw the others arrive.

	Mutex mutex;
	HashMap<String, int> runs;
	HashMap<String, ObjectID> handed_out; // What a dependent was given.
	SafeNumeric<int> unfilled; // Dependencies handed out before their loader was done with them.
	SafeNumeric<int> missing; // Dependencies not handed out at all.
	SafeNumeric<int> running; // Loads that are inside load() now.

	virtual Ref<Resource> load(const String &p_path, const String &p_original_path = "", Error *r_error = nullptr, bool p_use_sub_threads = false, float *r_progress = nullptr, CacheMode p_cache_mode = CACHE_MODE_REUSE) override {
		int run = 0;
		{
			MutexLock lock(mutex);
			run = ++runs[p_path];
		}
		running.increment();
		if (run == 1 && gated > 0) {
			arrived.increment();
			for (int i = 0; i < 5000 && arrived.get() < gated; i++) {
				OS::get_singleton()->delay_usec(1000);
			}
			if (arrived.get() >= gated) {
				met.increment();
			}
		}

		Ref<Resource> res;
		res.instantiate();
		if (register_early && !ResourceCache::has(p_path)) {
			res->set_path(p_path);
		}

		Vector<Ref<ResourceLoader::LoadToken>> tokens;
		for (const String &dependency : dependencies[p_path]) {
			tokens.push_back(ResourceLoader::_load_start(dependency, "", p_use_sub_threads ? ResourceLoader::LOAD_THREAD_DISTRIBUTE : ResourceLoader::LOAD_THREAD_FROM_CURRENT, CACHE_MODE_REUSE));
		}
		// Uneven amounts of work, so that the threads meet in ever different places.
		OS::get_singleton()->delay_usec((p_path.hash() + run) % 700);
		Array held;
		for (const Ref<ResourceLoader::LoadToken> &token : tokens) {
			Ref<Resource> dependency = ResourceLoader::_load_complete(*token.ptr(), nullptr);
			if (dependency.is_valid() && !dependency->has_meta("filled")) {
				unfilled.increment();
			}
			held.push_back(dependency);
			if (dependency.is_null()) {
				missing.increment();
			}
			if (dependency.is_valid()) {
				MutexLock lock(mutex);
				handed_out[dependencies[p_path][held.size() - 1]] = dependency->get_instance_id();
			}
		}
		if (keep_dependencies) {
			res->set_meta("dependencies", held);
		}

		res->set_meta("filled", true);
		if (r_error) {
			*r_error = OK;
		}
		running.decrement();
		return res;
	}

	virtual bool recognize_path(const String &p_path, const String &p_for_type = String()) const override { return p_path.ends_with(".graphprobe"); }
	virtual bool handles_type(const String &p_type) const override { return p_type == "Resource"; }
	virtual void get_recognized_extensions(List<String> *p_extensions) const override { p_extensions->push_back("graphprobe"); }
	virtual String get_resource_type(const String &p_path) const override { return p_path.ends_with(".graphprobe") ? "Resource" : ""; }
};

static bool wait_for_load(const String &p_path, int p_ms) {
	for (int i = 0; i < p_ms; i++) {
		if (ResourceLoader::load_threaded_get_status(p_path) != ResourceLoader::THREAD_LOAD_IN_PROGRESS) {
			return true;
		}
		OS::get_singleton()->delay_usec(1000);
	}
	return false;
}

// Layers of nodes, each depending on a few shared ones further down.
static void build_layers(const Ref<GraphLoader> &p_loader, const String &p_prefix, uint32_t p_seed, const int *p_layers, int p_layer_count) {
	uint32_t seed = p_seed;
	for (int layer = 0; layer < p_layer_count; layer++) {
		for (int node = 0; node < p_layers[layer]; node++) {
			Vector<String> deps;
			for (int i = 0; layer + 1 < p_layer_count && i < 8; i++) {
				seed = seed * 1103515245 + 12345;
				// Mostly the next layer, sometimes further down.
				const int below = MIN(p_layer_count - 1, layer + 1 + ((seed >> 8) % 4 == 0 ? 1 : 0));
				const String dep = p_prefix + itos(below) + "_" + itos((seed >> 16) % p_layers[below]) + ".graphprobe";
				if (!deps.has(dep)) {
					deps.push_back(dep);
				}
			}
			p_loader->dependencies[p_prefix + itos(layer) + "_" + itos(node) + ".graphprobe"] = deps;
		}
	}
}

TEST_CASE("[ResourceLoader][Threads] Sub threaded loads load each resource once and hand out only finished ones") {
	Ref<GraphLoader> loader;
	loader.instantiate();
	loader->register_early = true;
	loader->keep_dependencies = true;
	ResourceLoader::add_resource_format_loader(loader);

	const int layers[] = { 1, 6, 16, 30, 40 };
	const int rounds = 150;
	int loaded = 0;
	int repeated = 0;

	for (int round = 0; round < rounds; round++) {
		loader->dependencies.clear();
		loader->runs.clear();
		const String prefix = "res://resource_graph_" + itos(round) + "/";
		build_layers(loader, prefix, 1 + round * 7919, layers, 5);

		const String root = prefix + "0_0.graphprobe";
		REQUIRE(ResourceLoader::load_threaded_request(root, "", true) == OK);
		REQUIRE_MESSAGE(wait_for_load(root, 20000), "A sub threaded load never finished.");
		Ref<Resource> res = ResourceLoader::load_threaded_get(root);
		CHECK(res.is_valid());

		for (const KeyValue<String, int> &E : loader->runs) {
			loaded++;
			repeated += E.value - 1;
		}
	}

	CHECK(loaded > rounds * 50);
	CHECK_MESSAGE(repeated == 0, vformat("%d resources were loaded a second time.", repeated));
	CHECK_MESSAGE(loader->missing.get() == 0, vformat("%d dependencies were not handed out.", loader->missing.get()));
	CHECK_MESSAGE(loader->unfilled.get() == 0, vformat("%d resources were handed out before they were filled.", loader->unfilled.get()));

	ResourceLoader::remove_resource_format_loader(loader);
}

// Without sub threads each dependency is loaded by the task that asks for it, under that task's id.
TEST_CASE("[ResourceLoader][Threads] Loads without sub threads that share dependencies load each resource once") {
	Ref<GraphLoader> loader;
	loader.instantiate();
	loader->register_early = true;
	loader->keep_dependencies = true;
	ResourceLoader::add_resource_format_loader(loader);

	const int layers[] = { 12, 6, 16, 30, 40 };
	const int rounds = 100;
	int repeated = 0;

	for (int round = 0; round < rounds; round++) {
		loader->dependencies.clear();
		loader->runs.clear();
		const String prefix = "res://resource_graph_single_" + itos(round) + "/";
		build_layers(loader, prefix, 1 + round * 7919, layers, 5);

		Vector<String> roots;
		for (int i = 0; i < layers[0]; i++) {
			roots.push_back(prefix + "0_" + itos(i) + ".graphprobe");
			REQUIRE(ResourceLoader::load_threaded_request(roots[i]) == OK);
		}
		Vector<Ref<Resource>> results;
		for (const String &root : roots) {
			REQUIRE_MESSAGE(wait_for_load(root, 20000), "A load never finished.");
		}
		for (const String &root : roots) {
			results.push_back(ResourceLoader::load_threaded_get(root));
			CHECK(results[results.size() - 1].is_valid());
		}

		for (const KeyValue<String, int> &E : loader->runs) {
			repeated += E.value - 1;
		}
	}

	CHECK_MESSAGE(repeated == 0, vformat("%d resources were loaded a second time.", repeated));
	CHECK_MESSAGE(loader->missing.get() == 0, vformat("%d dependencies were not handed out.", loader->missing.get()));
	CHECK_MESSAGE(loader->unfilled.get() == 0, vformat("%d resources were handed out before they were filled.", loader->unfilled.get()));

	ResourceLoader::remove_resource_format_loader(loader);
}

TEST_CASE("[ResourceLoader][Threads] Two threads loading resources that need each other both finish") {
	Ref<GraphLoader> loader;
	loader.instantiate();
	loader->gated = 2;
	const String a = "res://test_resource_loader_threads_a.graphprobe";
	const String b = "res://test_resource_loader_threads_b.graphprobe";
	loader->dependencies[a] = { b };
	loader->dependencies[b] = { a };
	ResourceLoader::add_resource_format_loader(loader);

	// Each is being loaded by the time the other asks for it, so one thread has to run the other's load too.
	CHECK(ResourceLoader::load_threaded_request(a) == OK);
	CHECK(ResourceLoader::load_threaded_request(b) == OK);
	REQUIRE_MESSAGE(wait_for_load(a, 10000), "The first of the two loads never finished.");
	REQUIRE_MESSAGE(wait_for_load(b, 10000), "The second of the two loads never finished.");
	// With four cores or fewer the pool runs one such load at a time: the first then runs the second itself, and no load
	// runs twice.
	CHECK(loader->runs[a] + loader->runs[b] == (loader->met.get() == 2 ? 3 : 2));

	Ref<Resource> results[] = { ResourceLoader::load_threaded_get(a), ResourceLoader::load_threaded_get(b) };
	const String paths[] = { a, b };
	for (int i = 0; i < 2; i++) {
		REQUIRE(results[i].is_valid());
		if (loader->handed_out.has(paths[i])) {
			// The second run of a load must not replace what the first one has already given away.
			CHECK(results[i]->get_instance_id() == loader->handed_out[paths[i]]);
		}
		results[i].unref();
	}

	// The load that ran twice is finished once its second run is. The first may still be in the loader, which must
	// outlive it.
	for (int i = 0; i < 10000 && loader->running.get() > 0; i++) {
		OS::get_singleton()->delay_usec(1000);
	}
	CHECK(loader->running.get() == 0);
	ResourceLoader::remove_resource_format_loader(loader);
}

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
