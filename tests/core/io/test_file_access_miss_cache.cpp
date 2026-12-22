/**************************************************************************/
/*  test_file_access_miss_cache.cpp                                       */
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

TEST_FORCE_LINK(test_file_access_miss_cache)

#include "core/config/project_settings.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/file_access_miss_cache.h"
#include "core/io/file_access_pack.h"
#include "core/io/pck_packer.h"
#include "tests/test_utils.h"

#include <cstdio>

namespace TestFileAccessMissCache {

// A resource directory in the temp folder, with the miss cache on (the way a web export with a pack runs), put back at the end.
static void remove_folder(const String &p_dir) {
	Ref<DirAccess> da = DirAccess::open(p_dir);
	if (da.is_valid()) {
		da->erase_contents_recursive();
		DirAccess::remove_absolute(p_dir);
	}
}

struct CacheFixture {
	String dir;
	String previous_resource_path;

	CacheFixture(const String &p_name, bool p_enabled = true) {
		dir = TestUtils::get_temp_path(p_name);
		remove_folder(dir);
		DirAccess::make_dir_recursive_absolute(dir);
		previous_resource_path = TestProjectSettingsInternalsAccessor::resource_path();
		TestProjectSettingsInternalsAccessor::resource_path() = dir;
		FileAccessMissCache::set_enabled(p_enabled);
	}

	~CacheFixture() {
		FileAccessMissCache::set_enabled(false);
		TestProjectSettingsInternalsAccessor::resource_path() = previous_resource_path;
		remove_folder(dir);
	}

	// A write the engine's file classes do not see (what JavaScript writing to the file system looks like).
	void write_behind_the_engine(const String &p_relative, const String &p_text) const {
		const CharString path = dir.path_join(p_relative).utf8();
		FILE *f = nullptr;
#ifdef _MSC_VER
		fopen_s(&f, path.get_data(), "wb"); // MSVC and clang-cl call plain fopen deprecated (C4996, an error under werror).
#else
		f = fopen(path.get_data(), "wb");
#endif
		REQUIRE(f != nullptr);
		const CharString text = p_text.utf8();
		fwrite(text.get_data(), 1, text.length(), f);
		fclose(f);
	}
};

static bool can_open(const String &p_path) {
	Error err = OK;
	Ref<FileAccess> f = FileAccess::open(p_path, FileAccess::READ, &err);
	return f.is_valid() && err == OK;
}

TEST_CASE("[FileAccessMissCache] A miss stays a miss until the file system is changed through the engine") {
	CacheFixture fixture("miss_cache_stays");

	CHECK_FALSE(can_open("res://later.txt"));
	CHECK_FALSE(FileAccess::exists("res://later.txt"));
	CHECK(FileAccessMissCache::get_miss_count() == 1);

	// The file turns up behind the engine's back: the cached miss is what the next lookup is told.
	fixture.write_behind_the_engine("later.txt", "hello");
	CHECK_FALSE(can_open("res://later.txt"));
	CHECK_FALSE(FileAccess::exists("res://later.txt"));

	// A file nobody asked about is found at once, and a found file is not cached.
	fixture.write_behind_the_engine("other.txt", "hello");
	CHECK(can_open("res://other.txt"));
	CHECK(FileAccess::exists("res://other.txt"));
	CHECK(FileAccessMissCache::get_miss_count() == 1);

	SUBCASE("The shell's change counter clears it") {
		(*FileAccessMissCache::get_external_change_counter())++;
		CHECK(can_open("res://later.txt"));
		CHECK(FileAccess::exists("res://later.txt"));
	}

	SUBCASE("Turning the cache off clears it") {
		FileAccessMissCache::set_enabled(false);
		CHECK(can_open("res://later.txt"));
	}
}

TEST_CASE("[FileAccessMissCache] Writing a file under res:// clears the misses") {
	CacheFixture fixture("miss_cache_write");

	CHECK_FALSE(can_open("res://made.txt"));
	CHECK_FALSE(FileAccess::exists("res://made.txt"));
	CHECK_FALSE(can_open("res://sub/made.txt"));

	SUBCASE("A write the game opens and closes") {
		{
			Ref<FileAccess> f = FileAccess::open("res://made.txt", FileAccess::WRITE);
			REQUIRE(f.is_valid());
			f->store_string("data");
		}
		CHECK(can_open("res://made.txt"));
		CHECK(FileAccess::exists("res://made.txt"));
		// Everything is cleared, not only the written path.
		fixture.write_behind_the_engine("sub_marker.txt", "x");
		CHECK(FileAccessMissCache::get_miss_count() == 0);
	}

	SUBCASE("A lookup while the file is open for writing is not left behind") {
		Ref<FileAccess> f = FileAccess::open("res://made.txt", FileAccess::WRITE);
		REQUIRE(f.is_valid());
		f->store_string("data");
		CHECK(can_open("res://made.txt")); // The file exists as soon as it is opened.
		f.unref();
		CHECK(can_open("res://made.txt"));
	}

	SUBCASE("A safe save makes the file appear when it is closed") {
		FileAccess::set_backup_save(true);
		Ref<FileAccess> f = FileAccess::open("res://made.txt", FileAccess::WRITE);
		REQUIRE(f.is_valid());
		f->store_string("data");
		CHECK_FALSE(can_open("res://made.txt")); // Written to a temporary file for now: a miss, cached.
		f.unref();
		FileAccess::set_backup_save(false);
		CHECK(can_open("res://made.txt"));
	}

	SUBCASE("A read-write open counts as a write") {
		fixture.write_behind_the_engine("rw.txt", "x");
		CHECK_FALSE(can_open("res://missing_rw.txt"));
		fixture.write_behind_the_engine("missing_rw.txt", "x");
		Ref<FileAccess> f = FileAccess::open("res://rw.txt", FileAccess::READ_WRITE);
		REQUIRE(f.is_valid());
		CHECK(can_open("res://missing_rw.txt"));
	}
}

TEST_CASE("[FileAccessMissCache] Renaming, removing and making directories under res:// clear the misses") {
	CacheFixture fixture("miss_cache_dirs");
	fixture.write_behind_the_engine("a.txt", "a");
	Ref<DirAccess> dir = DirAccess::open("res://");
	REQUIRE(dir.is_valid());

	SUBCASE("rename") {
		CHECK_FALSE(can_open("res://c.txt"));
		fixture.write_behind_the_engine("c.txt", "c");
		CHECK_FALSE(can_open("res://c.txt"));
		CHECK(dir->rename("a.txt", "b.txt") == OK);
		CHECK(can_open("res://c.txt"));
		CHECK(can_open("res://b.txt"));
		CHECK_FALSE(can_open("res://a.txt"));
	}

	SUBCASE("remove") {
		CHECK_FALSE(can_open("res://c.txt"));
		fixture.write_behind_the_engine("c.txt", "c");
		CHECK_FALSE(can_open("res://c.txt"));
		CHECK(dir->remove("a.txt") == OK);
		CHECK(can_open("res://c.txt"));
	}

	SUBCASE("make_dir") {
		CHECK_FALSE(can_open("res://c.txt"));
		fixture.write_behind_the_engine("c.txt", "c");
		CHECK_FALSE(can_open("res://c.txt"));
		CHECK(dir->make_dir("made") == OK);
		CHECK(can_open("res://c.txt"));
	}
}

TEST_CASE("[FileAccessMissCache] Only res:// paths are cached, and only while it is enabled") {
	SUBCASE("A path outside res:// is looked up every time") {
		CacheFixture fixture("miss_cache_other");
		const String outside = fixture.dir.path_join("outside.txt");
		CHECK_FALSE(can_open(outside));
		CHECK(FileAccessMissCache::get_miss_count() == 0);
		fixture.write_behind_the_engine("outside.txt", "x");
		CHECK(can_open(outside));
	}

	SUBCASE("Off, a miss is not remembered (every platform but a web export with a pack)") {
		CacheFixture fixture("miss_cache_off", false);
		CHECK_FALSE(FileAccessMissCache::is_enabled());
		CHECK_FALSE(can_open("res://later.txt"));
		CHECK(FileAccessMissCache::get_miss_count() == 0);
		fixture.write_behind_the_engine("later.txt", "x");
		CHECK(can_open("res://later.txt"));
		CHECK(FileAccess::exists("res://later.txt"));
	}
}

TEST_CASE("[FileAccessMissCache] A file a pack holds is found whatever was cached") {
	CacheFixture fixture("miss_cache_pack");
	PackedData *packed_data = PackedData::get_singleton();
	REQUIRE(packed_data != nullptr);

	// The file system does not have it: a miss, cached.
	CHECK_FALSE(can_open("res://packed_only.txt"));
	CHECK_FALSE(FileAccess::exists("res://packed_only.txt"));
	CHECK(FileAccessMissCache::get_miss_count() == 1);

	const String pck_path = fixture.dir.path_join("test.pck");
	PCKPacker packer;
	REQUIRE(packer.pck_start(pck_path) == OK);
	REQUIRE(packer.add_file_from_buffer("packed_only.txt", String("from the pack").to_utf8_buffer()) == OK);
	REQUIRE(packer.flush() == OK);
	REQUIRE(packed_data->add_pack(pck_path, false, 0) == OK);

	// The pack is asked first, and was never in the cache: the cached miss only answers for the file system.
	Error err = OK;
	Ref<FileAccess> f = FileAccess::open("res://packed_only.txt", FileAccess::READ, &err);
	CHECK(err == OK);
	REQUIRE(f.is_valid());
	CHECK(f->get_as_text() == "from the pack");
	CHECK(FileAccess::exists("res://packed_only.txt"));
	f.unref();

	packed_data->remove_path("res://packed_only.txt");
	CHECK_FALSE(can_open("res://packed_only.txt"));
}

} // namespace TestFileAccessMissCache
