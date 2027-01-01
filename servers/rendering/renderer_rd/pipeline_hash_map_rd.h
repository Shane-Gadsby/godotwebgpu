/**************************************************************************/
/*  pipeline_hash_map_rd.h                                                */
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
#include "core/templates/hash_map.h"
#include "core/templates/local_vector.h"
#include "core/templates/rb_map.h"
#include "core/templates/rb_set.h"
#include "core/templates/rid.h"
#include "core/templates/vector.h"
#include "servers/rendering/pipeline_compile_log.h"
#include "servers/rendering/renderer_rd/pipeline_compilation.h"
#include "servers/rendering/rendering_device.h"
#include "servers/rendering/rendering_server_enums.h"

#define PRINT_PIPELINE_COMPILATION_KEYS 0

template <typename Key, typename CreationClass, typename CreationFunction>
class PipelineHashMapRD {
private:
	CreationClass *creation_object = nullptr;
	CreationFunction creation_function = nullptr;
	Mutex *compilations_mutex = nullptr;
	uint32_t *compilations = nullptr;
	RBMap<uint32_t, RID> hash_map;
	LocalVector<Pair<uint32_t, RID>> compiled_queue;
	Mutex compiled_queue_mutex;
	RBSet<uint32_t> compilation_set;

	// Compiles on a worker thread, by hash, until the pipeline is in the map.
	class Compilation : public PipelineCompilation {
		PipelineHashMapRD *map = nullptr;
		Key key;

	protected:
		virtual void _compile() override {
			(map->creation_object->*(map->creation_function))(key);
		}
		virtual void _finished() override {
			RD::get_singleton()->pipeline_compilation_finished();
		}

	public:
		uint32_t hash = 0;

		Compilation(PipelineHashMapRD *p_map, const Key &p_key, uint32_t p_hash) :
				map(p_map), key(p_key), hash(p_hash) {}
	};
	HashMap<uint32_t, Ref<PipelineCompilation>> compilations_by_hash;
	Mutex local_mutex;

	// Pipelines compiled asynchronously by a driver that compiles on the calling thread (see
	// RenderingDevice::set_pipeline_creation_async()), by hash. They wait in compiled_queue
	// until the driver reports them ready, and keep their key so they can be compiled again
	// synchronously by a caller that cannot wait (_finish_pending_now()).
	struct PendingPipeline {
		Key key;
		uint64_t frame = 0;
	};
	HashMap<uint32_t, PendingPipeline> pending_pipelines;
	// After this many frames a pending pipeline is compiled synchronously instead: its
	// completion is delivered by the browser's event loop, which a render thread that never
	// returns to it does not run.
	static constexpr uint64_t PENDING_PIPELINE_MAX_FRAMES = 300;

	bool _add_new_pipelines_to_map() {
		thread_local Vector<uint32_t> hashes_added;
		hashes_added.clear();

		{
			MutexLock local_lock(local_mutex);
			MutexLock lock(compiled_queue_mutex);
			uint32_t still_compiling = 0;
			for (uint32_t i = 0; i < compiled_queue.size(); i++) {
				const Pair<uint32_t, RID> pair = compiled_queue[i];
				if (pending_pipelines.has(pair.first)) {
					if (pair.second.is_valid() && !RD::get_singleton()->render_pipeline_is_ready(pair.second)) {
						compiled_queue[still_compiling++] = pair;
						continue;
					}
					pending_pipelines.erase(pair.first);
				}
				hash_map[pair.first] = pair.second;
				hashes_added.push_back(pair.first);
			}

			compiled_queue.resize(still_compiling);
		}

		{
			MutexLock local_lock(local_mutex);
			for (uint32_t hash : hashes_added) {
				// Kept while the compile is still returning, so clear_pipelines() waits for it.
				const Ref<PipelineCompilation> *compilation = compilations_by_hash.getptr(hash);
				if (compilation != nullptr && (*compilation)->is_done()) {
					compilations_by_hash.erase(hash);
				}
			}
		}

		return !hashes_added.is_empty();
	}

	bool _is_pending_too_long(uint32_t p_hash) {
		MutexLock local_lock(local_mutex);
		const PendingPipeline *pending = pending_pipelines.getptr(p_hash);
		return pending != nullptr && RD::get_singleton()->get_frames_drawn() - pending->frame > PENDING_PIPELINE_MAX_FRAMES;
	}

	// Compiles a pipeline that is still compiling asynchronously again, synchronously, for a
	// caller that needs it now. The asynchronous one is freed, and the driver drops its result.
	void _finish_pending_now(uint32_t p_hash) {
		MutexLock local_lock(local_mutex);
		const PendingPipeline *pending = pending_pipelines.getptr(p_hash);
		if (pending == nullptr) {
			return;
		}
		const Key key = pending->key;
		pending_pipelines.erase(p_hash);
		{
			MutexLock lock(compiled_queue_mutex);
			for (uint32_t i = 0; i < compiled_queue.size(); i++) {
				if (compiled_queue[i].first == p_hash) {
					if (compiled_queue[i].second.is_valid()) {
						RD::get_singleton()->free_rid(compiled_queue[i].second);
					}
					compiled_queue.remove_at(i);
					break;
				}
			}
		}
		(creation_object->*creation_function)(key);
	}

public:
	void add_compiled_pipeline(uint32_t p_hash, RID p_pipeline) {
		compiled_queue_mutex.lock();
		compiled_queue.push_back({ p_hash, p_pipeline });
		compiled_queue_mutex.unlock();
	}

	// Start compilation of a pipeline ahead of time in the background. Source is only used for collecting statistics.
	// Returns what to finish() to wait for it, which stays safe after the shader is freed. Null if there is nothing to wait for.
	Ref<PipelineCompilation> compile_pipeline(const Key &p_key, uint32_t p_key_hash, RSE::PipelineSource p_source, bool p_high_priority) {
		return _compile_pipeline(p_key, p_key_hash, p_source, p_high_priority, false);
	}

private:
	// p_needed_now: get_pipeline() is about to wait for it, so it is made on the calling thread instead of given to
	// the pool, and where pipelines compile on the calling thread there is no point in compiling it asynchronously.
	Ref<PipelineCompilation> _compile_pipeline(const Key &p_key, uint32_t p_key_hash, RSE::PipelineSource p_source, bool p_high_priority, bool p_needed_now) {
		DEV_ASSERT((creation_object != nullptr) && (creation_function != nullptr) && "Creation object and function was not set before attempting to compile a pipeline.");

		MutexLock local_lock(local_mutex);
		if (compilation_set.has(p_key_hash)) {
			// Check if the pipeline was already submitted.
			const Ref<PipelineCompilation> *compilation = compilations_by_hash.getptr(p_key_hash);
			return compilation != nullptr ? *compilation : Ref<PipelineCompilation>();
		}

		// Record the pipeline as submitted, a task can't be started for it again.
		compilation_set.insert(p_key_hash);

		if (compilations_mutex != nullptr) {
			MutexLock compilations_lock(*compilations_mutex);
			compilations[p_source]++;
		}

#if PRINT_PIPELINE_COMPILATION_KEYS
		String source_name = "UNKNOWN";
		switch (p_source) {
			case RSE::PIPELINE_SOURCE_CANVAS:
				source_name = "CANVAS";
				break;
			case RSE::PIPELINE_SOURCE_MESH:
				source_name = "MESH";
				break;
			case RSE::PIPELINE_SOURCE_SURFACE:
				source_name = "SURFACE";
				break;
			case RSE::PIPELINE_SOURCE_DRAW:
				source_name = "DRAW";
				break;
			case RSE::PIPELINE_SOURCE_SPECIALIZATION:
				source_name = "SPECIALIZATION";
				break;
		}

		print_line("HASH:", p_key_hash, "SOURCE:", source_name);
#endif

		// Some backends (currently WebGPU) require pipeline creation to happen on
		// whichever thread owns the device rather than an arbitrary WorkerThreadPool
		// background thread -- see API_TRAIT_REQUIRES_SYNCHRONOUS_PIPELINE_COMPILATION's
		// doc comment in rendering_device_driver.h for why. Call the creation function
		// directly instead of dispatching it as a background task in that case; it's
		// still responsible for calling add_compiled_pipeline() itself, exactly as the
		// background-task path expects.
		//
		// A pipeline that is not needed this moment -- one compiled ahead of time, such as
		// a material's ubershader while its scene loads, or a specialization the renderer
		// draws with the ubershader until it is ready -- is created asynchronously instead,
		// so its compilation does not stall the frame. _add_new_pipelines_to_map() moves it
		// into the map once the driver reports it ready; until then get_pipeline() returns an
		// empty RID, as for a background task still running, or compiles it again
		// synchronously if its caller waits (_finish_pending_now()).
		if (RD::get_singleton()->requires_synchronous_pipeline_compilation()) {
			if (!p_needed_now) {
				pending_pipelines.insert(p_key_hash, { p_key, RD::get_singleton()->get_frames_drawn() });
				RD::get_singleton()->set_pipeline_creation_async(true);
			}
			(creation_object->*creation_function)(p_key);
			if (!p_needed_now) {
				RD::get_singleton()->set_pipeline_creation_async(false);
			}
			return Ref<PipelineCompilation>();
		}

		// Queue a background compilation.
		RD::get_singleton()->pipeline_compilation_queued();
		Ref<PipelineCompilation> compilation = memnew(Compilation(this, p_key, p_key_hash));
		compilations_by_hash.insert(p_key_hash, compilation);
		if (!p_needed_now) {
			PipelineCompilation::submit(compilation, p_high_priority);
		}
		return compilation;
	}

private:
	void _finish(const Ref<PipelineCompilation> &p_compilation) {
		if (p_compilation->is_done()) {
			return;
		}
		const uint64_t wait_start = OS::get_singleton()->get_ticks_usec();
		p_compilation->finish();
		PipelineCompileLog::record(PipelineCompileLog::KIND_WAIT, "wait_for_pipeline", OS::get_singleton()->get_ticks_usec() - wait_start, static_cast<Compilation *>(p_compilation.ptr())->hash);
	}

public:
	// Retrieve a pipeline. It'll return an empty pipeline if it's not available yet, but it'll be guaranteed to succeed if 'wait for compilation' is true and stall as necessary. Source is just an optional number to aid debugging.
	RID get_pipeline(const Key &p_key, uint32_t p_key_hash, bool p_wait_for_compilation, RSE::PipelineSource p_source) {
		RBMap<uint32_t, RID>::Element *e = hash_map.find(p_key_hash);

		if (e == nullptr) {
			// Check if there's any new pipelines that need to be added and try again. This method triggers a mutex lock.
			if (_add_new_pipelines_to_map()) {
				e = hash_map.find(p_key_hash);
			}
		}

		if (e == nullptr) {
			// Request compilation. The method will ignore the request if it's already being compiled.
			Ref<PipelineCompilation> compilation = _compile_pipeline(p_key, p_key_hash, p_source, p_wait_for_compilation, p_wait_for_compilation);

			if (p_wait_for_compilation) {
				if (compilation.is_valid()) {
					_finish(compilation);
				}
				_add_new_pipelines_to_map();

				e = hash_map.find(p_key_hash);
				if (e == nullptr) {
					// Requested in the background earlier and still compiling asynchronously.
					_finish_pending_now(p_key_hash);
					_add_new_pipelines_to_map();
					e = hash_map.find(p_key_hash);
				}
				if (e != nullptr) {
					return e->value();
				} else if (compilation.is_valid() && !compilation->is_done()) {
					return RID(); // finish() refused to wait for itself: not a failure.
				} else {
					// Pipeline could not be compiled due to an internal error. Store an empty RID so compilation is not attempted again.
					hash_map[p_key_hash] = RID();
					return RID();
				}
			} else if (_is_pending_too_long(p_key_hash)) {
				_finish_pending_now(p_key_hash);
				_add_new_pipelines_to_map();
				e = hash_map.find(p_key_hash);
				return e != nullptr ? e->value() : RID();
			} else {
				return RID();
			}
		} else {
			return e->value();
		}
	}

	// Delete all cached pipelines. Can stall if background compilation is in progress.
	void clear_pipelines() {
		LocalVector<Ref<PipelineCompilation>> running;
		{
			MutexLock local_lock(local_mutex);
			for (const KeyValue<uint32_t, Ref<PipelineCompilation>> &E : compilations_by_hash) {
				running.push_back(E.value);
			}
			compilations_by_hash.clear();
		}
		// Those not started are dropped: nothing can ask for them any more.
		for (const Ref<PipelineCompilation> &compilation : running) {
			compilation->cancel();
		}
		_add_new_pipelines_to_map();

		for (KeyValue<uint32_t, RID> entry : hash_map) {
			RD::get_singleton()->free_rid(entry.value);
		}

		{
			// What is left in the queue is still compiling asynchronously.
			MutexLock local_lock(local_mutex);
			MutexLock lock(compiled_queue_mutex);
			for (const Pair<uint32_t, RID> &pair : compiled_queue) {
				if (pair.second.is_valid()) {
					RD::get_singleton()->free_rid(pair.second);
				}
			}
			compiled_queue.clear();
			pending_pipelines.clear();
		}

		hash_map.clear();
		compilation_set.clear();
	}

	// Set the external pipeline compilations array to increase the counters on every time a pipeline is compiled.
	void set_compilations(uint32_t *p_compilations, Mutex *p_compilations_mutex) {
		compilations = p_compilations;
		compilations_mutex = p_compilations_mutex;
	}

	void set_creation_object_and_function(CreationClass *p_creation_object, CreationFunction p_creation_function) {
		creation_object = p_creation_object;
		creation_function = p_creation_function;
	}

	PipelineHashMapRD() {}

	~PipelineHashMapRD() {
		clear_pipelines();
	}
};
