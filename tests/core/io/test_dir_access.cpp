/**************************************************************************/
/*  test_dir_access.cpp                                                   */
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

TEST_FORCE_LINK(test_dir_access)

#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/os/os.h"
#include "core/os/thread.h"
#include "tests/test_utils.h"

namespace TestDirAccess {

TEST_CASE("[DirAccess] change_dir() validates the target without moving the process") {
	const String base = TestUtils::get_temp_path("dir_access_change_dir");
	DirAccess::make_dir_recursive_absolute(base.path_join("a/b"));
	{
		Ref<FileAccess> f = FileAccess::open(base.path_join("file.txt"), FileAccess::WRITE);
		REQUIRE(f.is_valid());
	}

	Ref<DirAccess> process_dir = DirAccess::create(DirAccess::ACCESS_FILESYSTEM);
	const String process_cwd = process_dir->get_current_dir();

	Ref<DirAccess> da = DirAccess::open(base);
	REQUIRE(da.is_valid());
	const String start = da->get_current_dir();
	CHECK(da->change_dir("a") == OK);
	CHECK(da->get_current_dir() == start.path_join("a"));
	CHECK(da->change_dir("b") == OK);
	CHECK(da->get_current_dir() == start.path_join("a/b"));
	CHECK(da->change_dir("../..") == OK);
	CHECK(da->get_current_dir() == start);

	CHECK_MESSAGE(da->change_dir("missing") != OK, "A directory that does not exist is refused.");
	CHECK_MESSAGE(da->change_dir("file.txt") != OK, "A file is not a directory.");
	CHECK_MESSAGE(da->get_current_dir() == start, "A refused change leaves the directory as it was.");

	Ref<DirAccess> after = DirAccess::create(DirAccess::ACCESS_FILESYSTEM);
	CHECK_MESSAGE(after->get_current_dir() == process_cwd, "change_dir() must not change the process's working directory.");

	DirAccess::remove_absolute(base.path_join("file.txt"));
	DirAccess::remove_absolute(base.path_join("a/b"));
	DirAccess::remove_absolute(base.path_join("a"));
	DirAccess::remove_absolute(base);
}

struct ChangeDirThread {
	Thread thread;
	String base;
	static constexpr int ITERATIONS = 2000;

	static void run(void *p_self) {
		ChangeDirThread *self = static_cast<ChangeDirThread *>(p_self);
		for (int i = 0; i < ITERATIONS; i++) {
			Ref<DirAccess> da = DirAccess::open(self->base);
			if (da.is_valid()) {
				da->change_dir("a");
				da->change_dir("..");
			}
		}
	}
};

TEST_CASE("[DirAccess][Thread] Changing directory on one thread does not move another thread's relative paths") {
	const String base = TestUtils::get_temp_path("dir_access_change_dir_threads");
	DirAccess::make_dir_recursive_absolute(base.path_join("a"));

	const String process_cwd = DirAccess::create(DirAccess::ACCESS_FILESYSTEM)->get_current_dir();

	ChangeDirThread changers[2];
	for (ChangeDirThread &c : changers) {
		c.base = base;
		c.thread.start(&ChangeDirThread::run, &c);
	}

	int moved = 0;
	for (int i = 0; i < ChangeDirThread::ITERATIONS * 2; i++) {
		// A DirAccess starts in the process's working directory.
		if (DirAccess::create(DirAccess::ACCESS_FILESYSTEM)->get_current_dir() != process_cwd) {
			moved++;
		}
	}
	for (ChangeDirThread &c : changers) {
		c.thread.wait_to_finish();
	}
	CHECK_MESSAGE(moved == 0, "A new DirAccess started in another directory ", moved, " times.");

	DirAccess::remove_absolute(base.path_join("a"));
	DirAccess::remove_absolute(base);
}

} // namespace TestDirAccess
