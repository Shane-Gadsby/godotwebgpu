/**************************************************************************/
/*  scratch_buffers.cpp                                                   */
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

#include "scratch_buffers.h"

#ifdef GLES3_ENABLED

#include "drivers/gles3/storage/texture_storage.h"
#include "drivers/gles3/storage/utilities.h"

using namespace GLES3;

LocalVector<ScratchBuffers *> ScratchBuffers::pool;

Ref<ScratchBuffers> ScratchBuffers::acquire(const char *p_label, int p_count, const Size2i &p_size, GLenum p_internal_format, GLenum p_format, GLenum p_type, uint32_t p_pixel_size) {
	ERR_FAIL_COND_V(p_count > MAX_COUNT, Ref<ScratchBuffers>());

	for (ScratchBuffers *set : pool) {
		if (set->matches(p_label, p_size, p_internal_format)) {
			return Ref<ScratchBuffers>(set);
		}
	}

	Ref<ScratchBuffers> set;
	set.instantiate();
	set->label = p_label;
	set->internal_format = p_internal_format;
	set->size = p_size;
	set->count = p_count;

	for (int i = 0; i < p_count; i++) {
		glGenTextures(1, &set->textures[i]);
		glActiveTexture(GL_TEXTURE0);
		glBindTexture(GL_TEXTURE_2D, set->textures[i]);
		glTexImage2D(GL_TEXTURE_2D, 0, p_internal_format, p_size.x, p_size.y, 0, p_format, p_type, nullptr);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, 0);
		GLES3::Utilities::get_singleton()->texture_allocated_data(set->textures[i], p_size.x * p_size.y * p_pixel_size, p_label);

		glGenFramebuffers(1, &set->fbos[i]);
		glBindFramebuffer(GL_FRAMEBUFFER, set->fbos[i]);
		glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, set->textures[i], 0);
		GLenum status = glCheckFramebufferStatus(GL_FRAMEBUFFER);
		if (status != GL_FRAMEBUFFER_COMPLETE) {
			WARN_PRINT_ONCE(vformat("Could not create the %s, status: %s", p_label, GLES3::TextureStorage::get_singleton()->get_framebuffer_error(status)));
			glBindTexture(GL_TEXTURE_2D, 0);
			glBindFramebuffer(GL_FRAMEBUFFER, GLES3::TextureStorage::system_fbo);
			return Ref<ScratchBuffers>(); // The destructor frees what was made.
		}
	}
	glBindTexture(GL_TEXTURE_2D, 0);
	glBindFramebuffer(GL_FRAMEBUFFER, GLES3::TextureStorage::system_fbo);

	pool.push_back(set.ptr());
	return set;
}

ScratchBuffers::~ScratchBuffers() {
	pool.erase(this);
	for (int i = 0; i < count; i++) {
		if (fbos[i] != 0) {
			glDeleteFramebuffers(1, &fbos[i]);
		}
		if (textures[i] != 0) {
			GLES3::Utilities::get_singleton()->texture_free_data(textures[i]);
		}
	}
}

#endif // GLES3_ENABLED
