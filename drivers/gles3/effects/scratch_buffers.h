/**************************************************************************/
/*  scratch_buffers.h                                                     */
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

#ifdef GLES3_ENABLED

#include "core/object/ref_counted.h"
#include "core/templates/local_vector.h"

#include <platform_gl.h>

namespace GLES3 {

// The scratch textures (and a framebuffer each) of a screen-space effect. The render buffers of every viewport that runs
// the effect hold a reference: viewports of the same size and format share one set, viewports of different sizes get one
// each (nothing is rebuilt from frame to frame), and the set is freed when the last one stops using the effect.
class ScratchBuffers : public RefCounted {
	GDSOFTCLASS(ScratchBuffers, RefCounted);

	static LocalVector<ScratchBuffers *> pool;

	const char *label = nullptr;
	GLenum internal_format = 0;

public:
	static constexpr int MAX_COUNT = 3;

	Size2i size;
	int count = 0;
	GLuint textures[MAX_COUNT] = {};
	GLuint fbos[MAX_COUNT] = {};

	bool matches(const char *p_label, const Size2i &p_size, GLenum p_internal_format) const {
		return label == p_label && size == p_size && internal_format == p_internal_format;
	}

	// The set for p_label (a string literal) at this size and format: the shared one, or a new one. Returns null when the
	// device can't render to the format.
	static Ref<ScratchBuffers> acquire(const char *p_label, int p_count, const Size2i &p_size, GLenum p_internal_format, GLenum p_format, GLenum p_type, uint32_t p_pixel_size);

	~ScratchBuffers();
};

} // namespace GLES3

#endif // GLES3_ENABLED
