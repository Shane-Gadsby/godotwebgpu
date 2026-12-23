/**************************************************************************/
/*  test_resource_saver_threads.cpp                                       */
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

TEST_FORCE_LINK(test_resource_saver_threads)

#ifdef THREADS_ENABLED

#include "core/io/resource_saver.h"
#include "core/object/message_queue.h"
#include "core/os/thread.h"

namespace TestResourceSaverThreads {

// Writes nothing: the test is about who runs the save callback, not about the file.
class NullSaver : public ResourceFormatSaver {
	GDSOFTCLASS(NullSaver, ResourceFormatSaver)

public:
	virtual Error save(const Ref<Resource> &p_resource, const String &p_path, uint32_t p_flags = 0) override { return OK; }
	virtual bool recognize(const Ref<Resource> &p_resource) const override { return true; }
	virtual void get_recognized_extensions(const Ref<Resource> &p_resource, List<String> *p_extensions) const override { p_extensions->push_back("saverprobe"); }
};

static int callback_calls = 0;
static bool callback_on_main_thread = false;
static String callback_path;

static void record_callback(Ref<Resource> p_resource, const String &p_path) {
	callback_calls++;
	callback_on_main_thread = Thread::is_main_thread();
	callback_path = p_path;
}

struct SaveJob {
	Ref<Resource> resource;
	String path;
	Error result = FAILED;

	static void run(void *p_userdata) {
		SaveJob *job = static_cast<SaveJob *>(p_userdata);
		job->result = ResourceSaver::save(job->resource, job->path);
	}
};

// The editor's callback updates its file tree. An importer that runs on a worker thread and saves next to its source
// file (CSV translations) used to call it from that thread and corrupt the heap.
TEST_CASE("[ResourceSaver][Threads] The save callback runs on the main thread, also when the save is on another thread") {
	Ref<NullSaver> saver;
	saver.instantiate();
	ResourceSaver::add_resource_format_saver(saver);
	ResourceSaver::set_save_callback(record_callback);
	callback_calls = 0;
	callback_path = "";
	MessageQueue::get_main_singleton()->flush();

	Ref<Resource> res;
	res.instantiate();

	SUBCASE("A save on the main thread calls it at once") {
		CHECK(ResourceSaver::save(res, "res://saver_threads_probe.saverprobe") == OK);
		CHECK(callback_calls == 1);
		CHECK(callback_on_main_thread);
	}

	SUBCASE("A save on another thread calls it later, on the main thread") {
		SaveJob job;
		job.resource = res;
		job.path = "res://saver_threads_probe.saverprobe";
		Thread thread;
		thread.start(SaveJob::run, &job);
		thread.wait_to_finish();
		CHECK(job.result == OK);
		CHECK_MESSAGE(callback_calls == 0, "The callback ran on the saving thread.");
		MessageQueue::get_main_singleton()->flush();
		CHECK(callback_calls == 1);
		CHECK(callback_on_main_thread);
		CHECK(callback_path == "res://saver_threads_probe.saverprobe");
	}

	ResourceSaver::set_save_callback(nullptr);
	ResourceSaver::remove_resource_format_saver(saver);
}

} // namespace TestResourceSaverThreads

#endif // THREADS_ENABLED
