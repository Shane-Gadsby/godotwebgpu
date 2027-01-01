/**************************************************************************/
/*  needles_test.cpp                                                      */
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

// needles_test: wgsl_needles::scan() (one walk of a stage's WGSL for the three passes' needles) against the strstr searches it
// replaced, on hand-written texts and on every ubershader the driver ships pre-converted (drivers/webgpu/wgsl_precompiled.gen.h, when the
// build has made it). Prints one line and exits 1 on a difference.
//   c++ -std=c++17 -I drivers/webgpu needles_test.cpp -o needles_test && ./needles_test
#include "wgsl_needles.h"

#include <cstdio>
#include <cstring>
#include <string>

#if __has_include("wgsl_precompiled.gen.h")
#include "wgsl_precompiled.gen.h"
#define HAVE_CORPUS 1
#endif

static int failures = 0;

static wgsl_needles::Needles by_strstr(const char *p_wgsl) {
	wgsl_needles::Needles n;
	n.storage_textures = strstr(p_wgsl, "texture_storage_") != nullptr;
	n.read_write = strstr(p_wgsl, "read_write") != nullptr;
	n.float_textures = strstr(p_wgsl, "texture_2d<f32>") || strstr(p_wgsl, "texture_multisampled_2d<f32>") ||
			strstr(p_wgsl, "texture_cube<f32>") || strstr(p_wgsl, "texture_2d_array<f32>");
	return n;
}

static void check(const char *p_name, const char *p_wgsl, bool p_storage, bool p_rw, bool p_float) {
	const wgsl_needles::Needles got = wgsl_needles::scan(p_wgsl);
	const wgsl_needles::Needles want = by_strstr(p_wgsl);
	const bool ok = got.storage_textures == want.storage_textures && got.read_write == want.read_write && got.float_textures == want.float_textures &&
			got.storage_textures == p_storage && got.read_write == p_rw && got.float_textures == p_float;
	if (!ok) {
		failures++;
		printf("FAIL %s: scan %d%d%d, strstr %d%d%d, expected %d%d%d\n", p_name, got.storage_textures, got.read_write, got.float_textures,
				want.storage_textures, want.read_write, want.float_textures, p_storage, p_rw, p_float);
	}
}

int main() {
	check("empty", "", false, false, false);
	check("none", "fn main() { let a = 1; }\nvar<private> t : f32;\n", false, false, false);
	check("storage", "@group(0) @binding(0) var a : texture_storage_2d<rgba8unorm, write>;", true, false, false);
	check("read_write", "var<storage, read_write> b : array<u32>;", false, true, false);
	check("float 2d", "var t : texture_2d<f32>;", false, false, true);
	check("float ms", "var t : texture_multisampled_2d<f32>;", false, false, true);
	check("float cube", "var t : texture_cube<f32>;", false, false, true);
	check("float array", "var t : texture_2d_array<f32>;", false, false, true);
	check("near misses", "texture_storage texture_2d<f16> texture_depth_2d texture_3d<f32> read_wri read_writ readwrite texture_ textur", false, false, false);
	check("at the end", "x texture_storage_", true, false, false);
	check("rw at the end", "x read_write", false, true, false);
	check("all three", "read_write texture_storage_3d<r32uint, read_write> texture_cube<f32>", true, true, true);
	check("all three, many", "texture_2d<f32> texture_2d<f32> read_write read_write texture_storage_2d texture_storage_2d tail texture_", true, true, true);
	check("overlap", "texture_texture_storage_ read_read_write", true, true, false);
#ifdef HAVE_CORPUS
	int n = 0, storage = 0, rw = 0, flt = 0;
	for (const WgslPrecompiledEntry &e : _wgsl_precompiled) {
		if (!e.wgsl) {
			continue;
		}
		const wgsl_needles::Needles got = wgsl_needles::scan(e.wgsl);
		const wgsl_needles::Needles want = by_strstr(e.wgsl);
		n++;
		storage += want.storage_textures;
		rw += want.read_write;
		flt += want.float_textures;
		if (got.storage_textures != want.storage_textures || got.read_write != want.read_write || got.float_textures != want.float_textures) {
			failures++;
			printf("FAIL precompiled %016llx\n", (unsigned long long)e.spv_hash);
		}
	}
	printf("%d precompiled texts (%d with storage textures, %d with read_write, %d with float textures)\n", n, storage, rw, flt);
	if (n < 100 || storage == 0 || rw == 0 || flt == 0) {
		failures++;
		printf("FAIL the corpus has too little in it to test anything\n");
	}
#endif
	printf(failures ? "needles_test: %d FAILED\n" : "needles_test: ok\n", failures);
	return failures ? 1 : 0;
}
