/**************************************************************************/
/*  test_shader_rd_cache.cpp                                              */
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

TEST_FORCE_LINK(test_shader_rd_cache)

// ShaderRD exists only with a RenderingDevice driver (Vulkan, D3D12, Metal or WebGPU): a WebGL 2 only web template has none.
#ifdef RD_ENABLED

#include "core/io/dir_access.h"
#include "servers/rendering/renderer_rd/shader_rd.h"
#include "tests/test_utils.h"

namespace TestShaderRDCache {

// A ShaderRD with two groups, which needs no rendering device until a version is made.
struct TestShader : public ShaderRD {
	TestShader(const char *p_name, bool p_second_enabled = true) {
		setup(nullptr, "void main() {}", nullptr, p_name);
		Vector<ShaderRD::VariantDefine> variants;
		variants.push_back(ShaderRD::VariantDefine(0, "", true));
		variants.push_back(ShaderRD::VariantDefine(1, "#define SECOND\n", p_second_enabled));
		initialize(variants, "");
	}
};

static bool dir_exists(const String &p_path) {
	return DirAccess::dir_exists_absolute(p_path);
}

TEST_CASE("[Servers][ShaderRD] The user cache's folders are made when the cache is first used, not when a shader is set up") {
	const String cache = TestUtils::get_temp_path("shader_rd_cache_lazy");
	DirAccess::make_dir_recursive_absolute(cache);
	const String previous_dir = ShaderRD::get_shader_cache_user_dir();
	const String previous_res_dir = ShaderRD::get_shader_cache_res_dir();
	ShaderRD::set_shader_cache_user_dir(cache);
	ShaderRD::set_shader_cache_res_dir(String());

	TestShader shader("TestCacheLazy");
	const String group_0 = cache.path_join("TestCacheLazy").path_join(shader.get_group_cache_dir_name(0));
	const String group_1 = cache.path_join("TestCacheLazy").path_join(shader.get_group_cache_dir_name(1));
	CHECK_FALSE(shader.get_group_cache_dir_name(0).is_empty());
	CHECK_NE(shader.get_group_cache_dir_name(0), shader.get_group_cache_dir_name(1));

	// A web export with baked shaders never uses it and used to pay for these folders at every start-up.
	CHECK_FALSE(dir_exists(cache.path_join("TestCacheLazy")));
	CHECK_FALSE(shader.is_user_cache_prepared());

	// The first read or write sets them up, once.
	CHECK(shader.prepare_user_cache());
	CHECK(shader.is_user_cache_prepared());
	CHECK(dir_exists(group_0));
	CHECK(dir_exists(group_1));
	CHECK(shader.prepare_user_cache());

	// Computing the groups again (the defines changed) asks for the folders again.
	shader.set_general_defines("#define CHANGED\n");
	CHECK_FALSE(shader.is_user_cache_prepared());
	CHECK(shader.prepare_user_cache());
	CHECK(dir_exists(cache.path_join("TestCacheLazy").path_join(shader.get_group_cache_dir_name(0))));

	ShaderRD::set_shader_cache_user_dir(previous_dir);
	ShaderRD::set_shader_cache_res_dir(previous_res_dir);
	DirAccess::remove_absolute(cache);
}

TEST_CASE("[Servers][ShaderRD] Stale cache groups are swept for every shader in one pass, and by a shader that is made after it") {
	const String cache = TestUtils::get_temp_path("shader_rd_cache_sweep");
	DirAccess::make_dir_recursive_absolute(cache);
	const String previous_dir = ShaderRD::get_shader_cache_user_dir();
	const String previous_res_dir = ShaderRD::get_shader_cache_res_dir();
	ShaderRD::set_shader_cache_user_dir(cache);
	ShaderRD::set_shader_cache_res_dir(String());

	// An empty group folder was last written to never, so it is stale; a shader nobody made is none of the sweep's business.
	DirAccess::make_dir_recursive_absolute(cache.path_join("TestCacheSweepA").path_join("stalegroup"));
	DirAccess::make_dir_recursive_absolute(cache.path_join("TestCacheSweepUnknown").path_join("stalegroup"));

	TestShader shader_a("TestCacheSweepA");
	const String live = cache.path_join("TestCacheSweepA").path_join(shader_a.get_group_cache_dir_name(0));
	DirAccess::make_dir_recursive_absolute(live);
	CHECK(dir_exists(cache.path_join("TestCacheSweepA").path_join("stalegroup"))); // Not at set-up.

	ShaderRD::remove_stale_user_cache_groups();
	CHECK_FALSE(dir_exists(cache.path_join("TestCacheSweepA").path_join("stalegroup")));
	CHECK(dir_exists(live));
	CHECK(dir_exists(cache.path_join("TestCacheSweepUnknown").path_join("stalegroup")));

	// Made after the pass: it sweeps its own folder when it first uses the cache.
	DirAccess::make_dir_recursive_absolute(cache.path_join("TestCacheSweepB").path_join("stalegroup"));
	TestShader shader_b("TestCacheSweepB");
	CHECK(dir_exists(cache.path_join("TestCacheSweepB").path_join("stalegroup")));
	CHECK(shader_b.prepare_user_cache());
	CHECK_FALSE(dir_exists(cache.path_join("TestCacheSweepB").path_join("stalegroup")));
	CHECK(dir_exists(cache.path_join("TestCacheSweepB").path_join(shader_b.get_group_cache_dir_name(1))));

	ShaderRD::set_shader_cache_user_dir(previous_dir);
	ShaderRD::set_shader_cache_res_dir(previous_res_dir);
	Ref<DirAccess> da = DirAccess::open(cache);
	if (da.is_valid()) {
		da->erase_contents_recursive();
	}
	DirAccess::remove_absolute(cache);
}

TEST_CASE("[Servers][ShaderRD] A compressed cache file reads back as it was, also from the middle of another file, and a damaged one reads as nothing") {
	// Variants that repeat each other, as the scene shader's do.
	LocalVector<int> variants;
	Vector<Vector<uint8_t>> data;
	for (int i = 0; i < 8; i++) {
		Vector<uint8_t> text;
		text.resize(40000);
		uint32_t noise = 1;
		for (int j = 0; j < text.size(); j++) {
			noise = noise * 1664525 + 1013904223;
			text.write[j] = noise >> 24;
		}
		text.write[100] = i;
		variants.push_back(i);
		data.push_back(text);
	}
	const PackedByteArray plain = ShaderRD::save_shader_cache_bytes(variants, data);
	const PackedByteArray packed = ShaderRD::compress_shader_cache_bytes(plain);
	CHECK_LT(packed.size() * 6, plain.size());
	REQUIRE(memcmp(packed.ptr(), "GDSZ", 4) == 0);

	const String path = TestUtils::get_temp_path("shader_rd_compressed.cache");
	const auto read_back = [&](const PackedByteArray &p_bytes, int p_before) {
		{
			Ref<FileAccess> w = FileAccess::open(path, FileAccess::WRITE);
			for (int i = 0; i < p_before; i++) {
				w->store_8(7);
			}
			w->store_buffer(p_bytes);
		}
		Ref<FileAccess> f = FileAccess::open(path, FileAccess::READ);
		f->seek(p_before + 4); // Past the magic, which _load_from_cache() has read by then.
		return ShaderRD::decompress_shader_cache_file(f);
	};
	CHECK(read_back(packed, 0) == plain);
	CHECK(read_back(packed, 11) == plain); // An entry of the extras archive.

	CHECK(read_back(packed.slice(0, packed.size() - 20), 0).is_empty()); // Cut short.
	PackedByteArray wrong_size = packed;
	wrong_size.write[7] = 0x7f; // Claims about 2 GB.
	CHECK(read_back(wrong_size, 0).is_empty());

	// Nothing to gain: left as it is.
	PackedByteArray tiny;
	tiny.push_back(1);
	CHECK(ShaderRD::compress_shader_cache_bytes(tiny) == tiny);
	DirAccess::remove_absolute(path);
}

static int extras_requests = 0;
static void count_extras_request() {
	extras_requests++;
}

static Vector<Pair<String, Vector<uint8_t>>> make_extras_files() {
	Vector<Pair<String, Vector<uint8_t>>> files;
	Vector<uint8_t> a;
	a.push_back(1);
	a.push_back(2);
	a.push_back(3);
	Vector<uint8_t> b;
	b.push_back(9);
	b.push_back(8);
	files.push_back(Pair<String, Vector<uint8_t>>("Scene/aaaa/one", a));
	files.push_back(Pair<String, Vector<uint8_t>>("Scene/bbbb/two", b));
	return files;
}

static void write_bytes(const String &p_path, const PackedByteArray &p_bytes) {
	Ref<FileAccess> f = FileAccess::open(p_path, FileAccess::WRITE);
	REQUIRE(f.is_valid());
	f->store_buffer(p_bytes);
}

TEST_CASE("[Servers][ShaderRD] The extras' listing is the archive's header and index, so a miss can tell what the extras hold before they arrive") {
	const Vector<Pair<String, Vector<uint8_t>>> files = make_extras_files();
	const PackedByteArray full = ShaderRD::build_shader_cache_extras(files);
	const PackedByteArray index = ShaderRD::build_shader_cache_extras(files, true);
	CHECK_GT(index.size(), 12);
	CHECK_LT(index.size(), full.size());
	// Same bytes as the start of the full archive, so the offsets in it are the full archive's.
	CHECK(memcmp(index.ptr(), full.ptr(), index.size()) == 0);
	CHECK_EQ(full.size() - index.size(), 5);
}

TEST_CASE("[Servers][ShaderRD] The extras are requested once, by the first miss on a shader that is in them, and read once they have arrived") {
	const String dir = TestUtils::get_temp_path("shader_rd_extras_request");
	DirAccess::make_dir_recursive_absolute(dir);
	const String extras_path = dir.path_join("extras.bin");
	const String previous_res_dir = ShaderRD::get_shader_cache_res_dir();
	ShaderRD::set_shader_cache_res_dir(dir);
	ShaderRD::set_shader_cache_extras_path(extras_path);
	ShaderRD::set_shader_cache_extras_request_callback(&count_extras_request);
	extras_requests = 0;

	const Vector<Pair<String, Vector<uint8_t>>> files = make_extras_files();
	write_bytes(dir.path_join(ShaderRD::get_shader_cache_extras_index_name()), ShaderRD::build_shader_cache_extras(files, true));

	// Nowhere: a shader the export did not bake at all does not fetch anything.
	CHECK(ShaderRD::open_shader_cache_extras_file("Scene/cccc/missing").is_null());
	CHECK_EQ(extras_requests, 0);
	// In the extras, not arrived: asks, and compiles from source meanwhile.
	CHECK(ShaderRD::open_shader_cache_extras_file("Scene/aaaa/one").is_null());
	CHECK_EQ(extras_requests, 1);
	// Under way: the second shader does not ask again.
	CHECK(ShaderRD::open_shader_cache_extras_file("Scene/bbbb/two").is_null());
	CHECK_EQ(extras_requests, 1);

	// Arrived: the file is read from the archive, at its entry.
	write_bytes(extras_path, ShaderRD::build_shader_cache_extras(files));
	Ref<FileAccess> f = ShaderRD::open_shader_cache_extras_file("Scene/bbbb/two");
	REQUIRE(f.is_valid());
	CHECK_EQ(f->get_8(), 9);
	CHECK_EQ(f->get_8(), 8);
	CHECK(ShaderRD::open_shader_cache_extras_file("Scene/cccc/missing").is_null());
	CHECK_EQ(extras_requests, 1);

	ShaderRD::set_shader_cache_extras_request_callback(nullptr);
	ShaderRD::set_shader_cache_extras_path(String());
	ShaderRD::set_shader_cache_res_dir(previous_res_dir);
	Ref<DirAccess> da = DirAccess::open(dir);
	if (da.is_valid()) {
		da->erase_contents_recursive();
	}
	DirAccess::remove_absolute(dir);
}

TEST_CASE("[Servers][ShaderRD] An export with no listing asks for the extras on its first miss") {
	const String dir = TestUtils::get_temp_path("shader_rd_extras_no_listing");
	DirAccess::make_dir_recursive_absolute(dir);
	const String previous_res_dir = ShaderRD::get_shader_cache_res_dir();
	ShaderRD::set_shader_cache_res_dir(dir);
	ShaderRD::set_shader_cache_extras_path(dir.path_join("extras.bin"));
	ShaderRD::set_shader_cache_extras_request_callback(&count_extras_request);
	extras_requests = 0;

	CHECK(ShaderRD::open_shader_cache_extras_file("Scene/aaaa/one").is_null());
	CHECK_EQ(extras_requests, 1);
	CHECK(ShaderRD::open_shader_cache_extras_file("Scene/bbbb/two").is_null());
	CHECK_EQ(extras_requests, 1);

	ShaderRD::set_shader_cache_extras_request_callback(nullptr);
	ShaderRD::set_shader_cache_extras_path(String());
	ShaderRD::set_shader_cache_res_dir(previous_res_dir);
	DirAccess::remove_absolute(dir);
}

// A two-group shader with its baked group 1 listed in the extras, which have not arrived (no versions, so no device).
struct ExtrasGroupFixture {
	String dir = TestUtils::get_temp_path("shader_rd_extras_group");
	String extras_path = dir.path_join("extras.bin");
	String previous_res_dir = ShaderRD::get_shader_cache_res_dir();
	String previous_user_dir = ShaderRD::get_shader_cache_user_dir();

	ExtrasGroupFixture() {
		DirAccess::make_dir_recursive_absolute(dir);
		ShaderRD::set_shader_cache_res_dir(dir);
		ShaderRD::set_shader_cache_user_dir(dir); // The group hashes are computed when a user cache is set.
		ShaderRD::set_shader_cache_extras_path(extras_path);
		ShaderRD::set_shader_cache_extras_request_callback(&count_extras_request);
		ShaderRD::set_shader_cache_extras_wait_msec(30000);
		extras_requests = 0;
	}
	void write_listing(const ShaderRD &p_shader, int p_group) {
		Vector<Pair<String, Vector<uint8_t>>> files;
		Vector<uint8_t> a;
		a.push_back(1);
		files.push_back(Pair<String, Vector<uint8_t>>(String("TestCacheExtrasGroup").path_join(p_shader.get_group_cache_dir_name(p_group)).path_join("version.cache"), a));
		write_bytes(dir.path_join(ShaderRD::get_shader_cache_extras_index_name()), ShaderRD::build_shader_cache_extras(files, true));
	}
	~ExtrasGroupFixture() {
		ShaderRD::set_shader_cache_extras_request_callback(nullptr);
		ShaderRD::set_shader_cache_extras_path(String());
		ShaderRD::set_shader_cache_extras_wait_msec(30000);
		ShaderRD::set_shader_cache_res_dir(previous_res_dir);
		ShaderRD::set_shader_cache_user_dir(previous_user_dir);
		Ref<DirAccess> da = DirAccess::open(dir);
		if (da.is_valid()) {
			da->erase_contents_recursive();
		}
		DirAccess::remove_absolute(dir);
	}
};

TEST_CASE("[Servers][ShaderRD] A group whose shaders are in the extras waits for them, and is enabled once they arrive") {
	ExtrasGroupFixture fixture;
	TestShader shader("TestCacheExtrasGroup", false);
	fixture.write_listing(shader, 1);
	CHECK_FALSE(shader.is_group_enabled(1));

	CHECK_FALSE(shader.enable_group_when_available(1));
	CHECK_FALSE(shader.is_group_enabled(1));
	CHECK_EQ(extras_requests, 1);
	CHECK_FALSE(shader.enable_group_when_available(1)); // Asked again next frame: still waiting, not fetched twice.
	CHECK_EQ(extras_requests, 1);

	write_bytes(fixture.extras_path, ShaderRD::build_shader_cache_extras(Vector<Pair<String, Vector<uint8_t>>>()));
	CHECK(shader.enable_group_when_available(1));
	CHECK(shader.is_group_enabled(1));
}

TEST_CASE("[Servers][ShaderRD] A group stops waiting for extras that do not arrive in time") {
	ExtrasGroupFixture fixture;
	ShaderRD::set_shader_cache_extras_wait_msec(0);
	TestShader shader("TestCacheExtrasGroup", false);
	fixture.write_listing(shader, 1);
	CHECK(shader.enable_group_when_available(1));
	CHECK(shader.is_group_enabled(1));
}

TEST_CASE("[Servers][ShaderRD] A group the extras do not list, or with no listing at all, does not wait") {
	ExtrasGroupFixture fixture;
	{
		TestShader shader("TestCacheExtrasGroup", false); // No listing file: an export of an older editor.
		CHECK(shader.enable_group_when_available(1));
		CHECK_EQ(extras_requests, 0);
	}
	ShaderRD::set_shader_cache_extras_path(fixture.extras_path); // Read the listing again.
	TestShader shader("TestCacheExtrasGroup", false);
	fixture.write_listing(shader, 0);
	CHECK(shader.enable_group_when_available(1));
	CHECK_EQ(extras_requests, 0);
}

} // namespace TestShaderRDCache

#endif // RD_ENABLED
