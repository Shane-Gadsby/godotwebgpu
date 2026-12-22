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
	TestShader(const char *p_name) {
		setup(nullptr, "void main() {}", nullptr, p_name);
		Vector<ShaderRD::VariantDefine> variants;
		variants.push_back(ShaderRD::VariantDefine(0, "", true));
		variants.push_back(ShaderRD::VariantDefine(1, "#define SECOND\n", true));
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

} // namespace TestShaderRDCache

#endif // RD_ENABLED
