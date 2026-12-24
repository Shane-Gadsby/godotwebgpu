/**************************************************************************/
/*  wgsl_needles.h                                                        */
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

#include <cstring>

// What the passes over a stage's WGSL at shader creation each look for before they do anything, found in one walk of the text: each
// pass used to search the whole text (up to 40 KB, hundreds of stages at start-up) for its own needle. Every needle is `read_write` or
// starts with `texture_`:
//   storage_textures: `texture_storage_`   (the format remap, the read-only storage to sampled conversion)
//   read_write:       `read_write`          (the read_write storage texture split)
//   float_textures:   `texture_2d<f32>`, `texture_multisampled_2d<f32>`, `texture_cube<f32>`, `texture_2d_array<f32>`
//                     (the types wgsl_text_scan::reclassify_single_component_depth_textures() turns into depth textures)
// A pass whose flag is false would have found nothing and changed nothing. A pass that rewrites the text makes the flags stale: scan again.
//
// A header of its own, std-only (webgpu_tests/wgsl_text_scan/needles_test.cpp compiles it alone), and not in wgsl_text_scan.cpp on
// purpose: that file is an input of the shader toolchain fingerprint (servers/rendering/shader_toolchain.py), and nothing here changes
// what a bake produces, so an edit here must not make every baked export unreadable by the engine that loads it.
namespace wgsl_needles {

struct Needles {
	bool storage_textures = false;
	bool read_write = false;
	bool float_textures = false;
};

inline Needles scan(const char *p_wgsl) {
	Needles found;
	for (const char *c = p_wgsl; *c; c++) {
		if (*c == 't') {
			if (strncmp(c, "texture_", 8) != 0) {
				continue;
			}
			const char *rest = c + 8;
			if (strncmp(rest, "storage_", 8) == 0) {
				found.storage_textures = true;
			} else if (strncmp(rest, "2d<f32>", 7) == 0 || strncmp(rest, "multisampled_2d<f32>", 20) == 0 ||
					strncmp(rest, "cube<f32>", 9) == 0 || strncmp(rest, "2d_array<f32>", 13) == 0) {
				found.float_textures = true;
			}
			c += 7;
		} else if (*c == 'r' && strncmp(c, "read_write", 10) == 0) {
			found.read_write = true;
			c += 9;
		} else {
			continue;
		}
		if (found.storage_textures && found.read_write && found.float_textures) {
			break;
		}
	}
	return found;
}

} // namespace wgsl_needles
