/**************************************************************************/
/*  image_decode.cpp                                                      */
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

#include "image_decode.h"

#include "image_atlas.h"

#include "core/config/project_settings.h"
#include "core/io/file_access.h"
#include "core/io/image.h"
#include "core/io/image_loader.h"
#include "core/io/resource_loader.h"
#include "core/object/worker_thread_pool.h"
#include "core/os/os.h"
#include "scene/resources/image_texture.h"

namespace HtmlUI {

static bool s_async = false;
static HashSet<String> *s_waits = nullptr;

ImageDecodeScope::ImageDecodeScope(bool p_async, HashSet<String> *p_waits) {
	previous_async = s_async;
	previous_waits = s_waits;
	s_async = p_async;
	s_waits = p_waits;
}

ImageDecodeScope::~ImageDecodeScope() {
	s_async = previous_async;
	s_waits = previous_waits;
}

bool ImageDecodeScope::is_async() {
	return s_async;
}

void ImageDecodeScope::note_pending(const String &p_key) {
	if (s_waits) {
		s_waits->insert(p_key);
	}
}

namespace ImageDecode {

Ref<Image> load_plain(const String &p_path) {
	if (p_path.is_empty() || !FileAccess::exists(p_path)) {
		return Ref<Image>();
	}
	Ref<Image> img;
	img.instantiate();
	if (ImageLoader::load_image(p_path, img) != OK || img->is_empty()) {
		return Ref<Image>();
	}
	return img;
}

namespace {

// One picture on its way. The worker task reads path/mime/bytes and writes image/error; the main thread reads those after the task
// has completed, and owns everything else.
struct Job {
	String key;
	String path; // a file (empty for a data: URL)
	String mime; // a data: URL's media type
	Vector<uint8_t> bytes; // a data: URL's content
	Ref<Image> image;
	Ref<Texture2D> resource; // a ResourceLoader result
	bool as_resource = false; // loaded by ResourceLoader's threaded request
	bool plain = false; // only ever read as an image file (a sandboxed page's), never by ResourceLoader
	int64_t task = -1; // -1: nothing runs, tick() decodes it in place (no threads)
	bool decoded = false; // the inline decode has run
	bool fresh = false; // the file changed since it was last loaded: the resource loader's own cache is not asked
	uint64_t started = 0; // usec, for the debug delay
};

struct State {
	HashMap<String, Job *> jobs;
	LocalVector<Job *> order; // in the order they were requested, so a flood of pictures arrives in the order it was asked for
	LocalVector<String> log;
	uint64_t log_base = 0;
	LocalVector<String> changed_log; // the keys whose cached picture was dropped (note_invalidated())
	uint64_t changed_base = 0;
	bool hold = false;
	bool force_inline = false;
	void (*store)(const String &, const Ref<Texture2D> &, const Ref<Image> &) = nullptr;
};

// Not a Ref in a static: the jobs hold Refs, so the state is cleared by html_ui_clear_image_cache() (the view's teardown and the
// test leak check call it) and its members are plain containers that are empty by then.
State &state() {
	static State s;
	return s;
}

constexpr uint32_t LOG_LIMIT = 4096;

bool can_thread() {
	if (state().force_inline) {
		return false;
	}
#ifdef THREADS_ENABLED
	WorkerThreadPool *pool = WorkerThreadPool::get_singleton();
	return pool && pool->get_thread_count() > 0 && OS::get_singleton()->get_processor_count() >= 2;
#else
	return false;
#endif
}

void decode_job(Job *p_job) {
	Ref<Image> img;
	img.instantiate();
	Error err = ERR_FILE_UNRECOGNIZED;
	if (!p_job->path.is_empty()) {
		img = p_job->plain ? load_plain(p_job->path) : Image::load_from_file(p_job->path);
		err = img.is_valid() ? OK : ERR_FILE_CANT_READ;
	} else if (p_job->mime == "image/png") {
		err = img->load_png_from_buffer(p_job->bytes);
	} else if (p_job->mime == "image/jpeg" || p_job->mime == "image/jpg") {
		err = img->load_jpg_from_buffer(p_job->bytes);
	} else if (p_job->mime == "image/webp") {
		err = img->load_webp_from_buffer(p_job->bytes);
	} else if (p_job->mime == "image/bmp") {
		err = img->load_bmp_from_buffer(p_job->bytes);
	}
	if (err == OK && img.is_valid() && !img->is_empty()) {
		p_job->image = img;
	}
	p_job->bytes.clear();
}

float debug_delay() {
	return ProjectSettings::get_singleton() && ProjectSettings::get_singleton()->has_setting("html_ui/debug/image_load_delay") ? (float)(double)GLOBAL_GET("html_ui/debug/image_load_delay") : 0.0f;
}

void release(State &s, Job *p_job) {
	if (p_job->task >= 0) {
		WorkerThreadPool::get_singleton()->wait_for_task_completion(p_job->task); // (the task reads the job's memory)
		p_job->task = -1;
	}
	if (p_job->as_resource) {
		ResourceLoader::load_threaded_get(p_job->path); // finishes the request, so the loader keeps nothing for it
		p_job->as_resource = false;
	}
	s.jobs.erase(p_job->key);
	s.order.erase(p_job);
	memdelete(p_job);
}

// Whether the job has finished, or can be finished on this thread now.
bool ready(Job *p_job) {
	if (p_job->as_resource) {
		return ResourceLoader::load_threaded_get_status(p_job->path) != ResourceLoader::THREAD_LOAD_IN_PROGRESS;
	}
	if (p_job->task >= 0) {
		return WorkerThreadPool::get_singleton()->is_task_completed(p_job->task);
	}
	return true;
}

// Makes the texture of a finished job (waiting for it if p_wait), stores it, logs the arrival and drops the job.
void complete(State &s, Job *p_job) {
	if (p_job->as_resource) {
		Ref<Resource> r = ResourceLoader::load_threaded_get(p_job->path);
		p_job->as_resource = false;
		p_job->resource = r;
		if (p_job->resource.is_null()) {
			// Not a texture the importer made: read the file as it is, on this thread (a file with a wrong extension).
			decode_job(p_job);
		}
	} else if (p_job->task >= 0) {
		WorkerThreadPool::get_singleton()->wait_for_task_completion(p_job->task);
		p_job->task = -1;
	} else if (!p_job->decoded) {
		p_job->decoded = true;
		if (!p_job->plain && !p_job->path.is_empty() && ResourceLoader::exists(p_job->path)) {
			Ref<Resource> r = ResourceLoader::load(p_job->path, "Texture2D", p_job->fresh ? ResourceLoader::CACHE_MODE_IGNORE : ResourceLoader::CACHE_MODE_REUSE);
			p_job->resource = r;
		}
		if (p_job->resource.is_null()) {
			decode_job(p_job);
		}
	}
	const Ref<Texture2D> resource = p_job->resource;
	const Ref<Image> image = p_job->image;
	const String key = p_job->key;
	release(s, p_job);
	if (s.store) {
		s.store(key, resource, image); // a failed load is cached as null, as the synchronous path does
	}
	s.log.push_back(key);
	if (s.log.size() > LOG_LIMIT) {
		const uint32_t drop = s.log.size() / 2;
		for (uint32_t i = drop; i < s.log.size(); i++) {
			s.log[i - drop] = s.log[i];
		}
		s.log.resize(s.log.size() - drop);
		s.log_base += drop;
	}
}

void enqueue(State &s, Job *p_job) {
	p_job->started = OS::get_singleton()->get_ticks_usec();
	s.jobs[p_job->key] = p_job;
	s.order.push_back(p_job);
}

void launch_task(Job *p_job) {
	p_job->task = WorkerThreadPool::get_singleton()->add_native_task([](void *p_data) {
		decode_job(static_cast<Job *>(p_data));
	},
			p_job, false, "HtmlView image");
}

} // namespace

String key_for(const String &p_url, const String &p_base_path) {
	const String url = p_url.strip_edges();
	if (url.is_empty() || url.begins_with("http:") || url.begins_with("https:")) {
		return String();
	}
	if (url.to_lower().begins_with("data:image/")) {
		return url;
	}
	if (url.begins_with("data:")) {
		return String();
	}
	if (url.contains("://") || url.begins_with("/")) {
		return url;
	}
	if (p_base_path.is_empty()) {
		return url;
	}
	return p_base_path.get_base_dir().path_join(url).simplify_path();
}

bool is_pending(const String &p_key) {
	return state().jobs.has(p_key);
}

int pending_count() {
	return (int)state().jobs.size();
}

void start_file(const String &p_key, const String &p_path, bool p_plain, bool p_fresh) {
	State &s = state();
	if (s.jobs.has(p_key)) {
		return;
	}
	Job *job = memnew(Job);
	job->key = p_key;
	job->path = p_path;
	job->plain = p_plain;
	job->fresh = p_fresh;
	enqueue(s, job);
	if (!can_thread()) {
		return;
	}
	if (!p_plain && ResourceLoader::exists(p_path) && ResourceLoader::load_threaded_request(p_path, "Texture2D", true, p_fresh ? ResourceLoader::CACHE_MODE_IGNORE : ResourceLoader::CACHE_MODE_REUSE) == OK) {
		job->as_resource = true;
		return;
	}
	launch_task(job);
}

void start_data(const String &p_key, const String &p_mime, const Vector<uint8_t> &p_bytes) {
	State &s = state();
	if (s.jobs.has(p_key)) {
		return;
	}
	Job *job = memnew(Job);
	job->key = p_key;
	job->mime = p_mime;
	job->bytes = p_bytes;
	enqueue(s, job);
	if (can_thread()) {
		launch_task(job);
	}
}

int tick(uint64_t p_budget_usec) {
	State &s = state();
	if (s.order.is_empty() || s.hold) {
		return 0;
	}
	const uint64_t t0 = OS::get_singleton()->get_ticks_usec();
	const uint64_t delay = (uint64_t)(debug_delay() * 1000000.0f);
	int arrived = 0;
	// (completing a job removes it from `order`: walk a copy of the ones to take)
	LocalVector<Job *> snapshot;
	snapshot.resize(s.order.size());
	for (uint32_t i = 0; i < s.order.size(); i++) {
		snapshot[i] = s.order[i];
	}
	for (Job *job : snapshot) {
		if (delay > 0 && t0 - job->started < delay) {
			continue;
		}
		if (!ready(job)) {
			continue;
		}
		complete(s, job);
		arrived++;
		if (OS::get_singleton()->get_ticks_usec() - t0 >= p_budget_usec) {
			break;
		}
	}
	ImageAtlas::flush(); // one upload for each page that took pictures
	return arrived;
}

bool wait_for(const String &p_key) {
	State &s = state();
	HashMap<String, Job *>::Iterator it = s.jobs.find(p_key);
	if (!it) {
		return false;
	}
	complete(s, it->value);
	ImageAtlas::flush();
	return true;
}

void wait_all() {
	State &s = state();
	while (!s.order.is_empty()) {
		complete(s, s.order[0]);
	}
	ImageAtlas::flush();
}

void clear() {
	State &s = state();
	while (!s.order.is_empty()) {
		release(s, s.order[0]);
	}
	s.log.clear();
	s.log_base = 0;
	s.changed_base += s.changed_log.size(); // (the serial only grows: a view that was told of fewer changes is not told of fewer again)
	s.changed_log.clear();
	s.hold = false;
	s.force_inline = false;
}

void set_hold(bool p_hold) {
	state().hold = p_hold;
}

void set_force_inline(bool p_inline) {
	state().force_inline = p_inline;
}

bool is_hold() {
	return state().hold;
}

uint64_t serial() {
	const State &s = state();
	return s.log_base + s.log.size();
}

bool arrivals_since(uint64_t p_since, Vector<String> &r_keys) {
	const State &s = state();
	if (p_since < s.log_base) {
		return false;
	}
	for (uint64_t i = p_since - s.log_base; i < s.log.size(); i++) {
		r_keys.push_back(s.log[i]);
	}
	return true;
}

void note_invalidated(const String &p_key) {
	State &s = state();
	s.changed_log.push_back(p_key);
	if (s.changed_log.size() > LOG_LIMIT) {
		const uint32_t drop = s.changed_log.size() / 2;
		for (uint32_t i = drop; i < s.changed_log.size(); i++) {
			s.changed_log[i - drop] = s.changed_log[i];
		}
		s.changed_log.resize(s.changed_log.size() - drop);
		s.changed_base += drop;
	}
}

uint64_t invalidation_serial() {
	const State &s = state();
	return s.changed_base + s.changed_log.size();
}

bool invalidations_since(uint64_t p_since, Vector<String> &r_keys) {
	const State &s = state();
	if (p_since < s.changed_base) {
		return false;
	}
	for (uint64_t i = p_since - s.changed_base; i < s.changed_log.size(); i++) {
		r_keys.push_back(s.changed_log[i]);
	}
	return true;
}

void set_store(void (*p_store)(const String &, const Ref<Texture2D> &, const Ref<Image> &)) {
	state().store = p_store;
}

} // namespace ImageDecode
} // namespace HtmlUI
