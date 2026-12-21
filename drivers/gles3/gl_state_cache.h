/**************************************************************************/
/*  gl_state_cache.h                                                      */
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

// A shadow of the GL bindings the Compatibility renderer sets over and over: the active texture unit, the texture on each unit,
// the vertex array, the array, element and uniform buffers and the framebuffers. A bind that names what is already bound is
// not sent. On the web every GL call crosses from WebAssembly into the browser, and again into the GPU process, so a
// redundant bind is not free: a scene of unique materials rebinds the same default textures for every draw.
//
// Included at the end of platform_gl.h on the web (the macros below take over the `gl*` names for everything that includes
// it). The shadow is unreliable after code outside the renderer touched the context (Emscripten's frame blit, a WebXR
// session), so the renderer drops it at the start and end of every frame (`GLStateCache::invalidate()`).

#include <string.h>

namespace GLStateCache {

constexpr int MAX_UNITS = 96;
constexpr int MAX_UBO_BINDINGS = 32;
constexpr GLuint UNKNOWN = 0xFFFFFFFFu;

struct State {
	GLuint active_unit = UNKNOWN; // The unit the renderer asked for last. Not sent until something needs it (`sync_unit()`).
	GLuint real_unit = UNKNOWN; // The unit GL has.
	// Per unit: 2D, 3D, 2D array, cube map.
	GLuint texture[MAX_UNITS][4];
	GLuint vertex_array = UNKNOWN;
	GLuint array_buffer = UNKNOWN;
	GLuint element_buffer = UNKNOWN; // Belongs to the current vertex array.
	GLuint uniform_buffer = UNKNOWN; // The generic binding point, not an indexed one.
	GLuint ubo_base[MAX_UBO_BINDINGS]; // What an indexed binding holds when it was set with glBindBufferBase().
	GLuint read_framebuffer = UNKNOWN;
	GLuint draw_framebuffer = UNKNOWN;

	// Whether the scissor test is on, or -1 when not known. Unlike the bindings it is never forgotten: nothing outside the
	// renderer changes it, and the frame present reads it (see `scissor_test()`).
	int scissor = -1;

	State() { invalidate(); }

	void invalidate() {
		active_unit = UNKNOWN;
		real_unit = UNKNOWN;
		memset(texture, 0xFF, sizeof(texture));
		vertex_array = UNKNOWN;
		array_buffer = UNKNOWN;
		element_buffer = UNKNOWN;
		uniform_buffer = UNKNOWN;
		memset(ubo_base, 0xFF, sizeof(ubo_base));
		read_framebuffer = UNKNOWN;
		draw_framebuffer = UNKNOWN;
	}
};

inline State state;

// The scissor test as the renderer left it, for the frame present: 0 off, 1 on, -1 not known (it has not been set yet).
inline int scissor_test() {
	return state.scissor;
}

inline void invalidate() {
	state.invalidate();
}

static inline int texture_slot(GLenum p_target) {
	switch (p_target) {
		case GL_TEXTURE_2D:
			return 0;
		case GL_TEXTURE_3D:
			return 1;
		case GL_TEXTURE_2D_ARRAY:
			return 2;
		case GL_TEXTURE_CUBE_MAP:
			return 3;
		default:
			return -1;
	}
}

// Makes the unit the renderer asked for the one GL has. Every call that works on "the texture on the active unit" starts with it.
static inline void sync_unit() {
	if (state.active_unit != UNKNOWN && state.real_unit != state.active_unit) {
		state.real_unit = state.active_unit;
		::glActiveTexture(state.active_unit);
	}
}

static inline void active_texture(GLenum p_unit) {
	state.active_unit = p_unit;
}

static inline void bind_texture(GLenum p_target, GLuint p_texture) {
	const int slot = texture_slot(p_target);
	const GLuint unit = state.active_unit == UNKNOWN ? UNKNOWN : state.active_unit - GL_TEXTURE0;
	if (slot >= 0 && unit < (GLuint)MAX_UNITS) {
		if (state.texture[unit][slot] == p_texture) {
			return;
		}
		state.texture[unit][slot] = p_texture;
	}
	sync_unit();
	::glBindTexture(p_target, p_texture);
}

static inline void bind_vertex_array(GLuint p_array) {
	if (state.vertex_array != p_array) {
		state.vertex_array = p_array;
		state.element_buffer = UNKNOWN;
		::glBindVertexArray(p_array);
	}
}

static inline void bind_buffer(GLenum p_target, GLuint p_buffer) {
	GLuint *shadow = nullptr;
	switch (p_target) {
		case GL_ARRAY_BUFFER:
			shadow = &state.array_buffer;
			break;
		case GL_ELEMENT_ARRAY_BUFFER:
			shadow = &state.element_buffer;
			break;
		case GL_UNIFORM_BUFFER:
			shadow = &state.uniform_buffer;
			break;
		default:
			break;
	}
	if (shadow) {
		if (*shadow == p_buffer) {
			return;
		}
		*shadow = p_buffer;
	}
	::glBindBuffer(p_target, p_buffer);
}

static inline void bind_buffer_base(GLenum p_target, GLuint p_index, GLuint p_buffer) {
	if (p_target == GL_UNIFORM_BUFFER && p_index < (GLuint)MAX_UBO_BINDINGS) {
		if (state.ubo_base[p_index] == p_buffer && state.uniform_buffer == p_buffer) {
			return;
		}
		state.ubo_base[p_index] = p_buffer;
		state.uniform_buffer = p_buffer; // Binding an indexed point binds the generic one too.
	}
	::glBindBufferBase(p_target, p_index, p_buffer);
}

static inline void bind_buffer_range(GLenum p_target, GLuint p_index, GLuint p_buffer, GLintptr p_offset, GLsizeiptr p_size) {
	if (p_target == GL_UNIFORM_BUFFER) {
		if (p_index < (GLuint)MAX_UBO_BINDINGS) {
			state.ubo_base[p_index] = UNKNOWN; // A range is not a base binding.
		}
		state.uniform_buffer = p_buffer;
	}
	::glBindBufferRange(p_target, p_index, p_buffer, p_offset, p_size);
}

static inline void enable(GLenum p_cap) {
	if (p_cap == GL_SCISSOR_TEST) {
		state.scissor = 1;
	}
	::glEnable(p_cap);
}

static inline void disable(GLenum p_cap) {
	if (p_cap == GL_SCISSOR_TEST) {
		state.scissor = 0;
	}
	::glDisable(p_cap);
}

static inline void bind_framebuffer(GLenum p_target, GLuint p_framebuffer) {
	switch (p_target) {
		case GL_FRAMEBUFFER:
			if (state.read_framebuffer == p_framebuffer && state.draw_framebuffer == p_framebuffer) {
				return;
			}
			state.read_framebuffer = p_framebuffer;
			state.draw_framebuffer = p_framebuffer;
			break;
		case GL_READ_FRAMEBUFFER:
			if (state.read_framebuffer == p_framebuffer) {
				return;
			}
			state.read_framebuffer = p_framebuffer;
			break;
		case GL_DRAW_FRAMEBUFFER:
			if (state.draw_framebuffer == p_framebuffer) {
				return;
			}
			state.draw_framebuffer = p_framebuffer;
			break;
		default:
			break;
	}
	::glBindFramebuffer(p_target, p_framebuffer);
}

// Deleting an object unbinds it everywhere it was bound: forget those bindings.
static inline void forget_texture(GLuint p_texture) {
	for (int unit = 0; unit < MAX_UNITS; unit++) {
		for (int slot = 0; slot < 4; slot++) {
			if (state.texture[unit][slot] == p_texture) {
				state.texture[unit][slot] = UNKNOWN;
			}
		}
	}
}

static inline void forget_buffer(GLuint p_buffer) {
	if (state.array_buffer == p_buffer) {
		state.array_buffer = UNKNOWN;
	}
	if (state.element_buffer == p_buffer) {
		state.element_buffer = UNKNOWN;
	}
	if (state.uniform_buffer == p_buffer) {
		state.uniform_buffer = UNKNOWN;
	}
	for (int i = 0; i < MAX_UBO_BINDINGS; i++) {
		if (state.ubo_base[i] == p_buffer) {
			state.ubo_base[i] = UNKNOWN;
		}
	}
}

static inline void delete_textures(GLsizei p_count, const GLuint *p_textures) {
	for (GLsizei i = 0; i < p_count; i++) {
		forget_texture(p_textures[i]);
	}
	::glDeleteTextures(p_count, p_textures);
}

static inline void delete_buffers(GLsizei p_count, const GLuint *p_buffers) {
	for (GLsizei i = 0; i < p_count; i++) {
		forget_buffer(p_buffers[i]);
	}
	::glDeleteBuffers(p_count, p_buffers);
}

static inline void delete_vertex_arrays(GLsizei p_count, const GLuint *p_arrays) {
	for (GLsizei i = 0; i < p_count; i++) {
		if (state.vertex_array == p_arrays[i]) {
			state.vertex_array = UNKNOWN;
			state.element_buffer = UNKNOWN;
		}
	}
	::glDeleteVertexArrays(p_count, p_arrays);
}

static inline void delete_framebuffers(GLsizei p_count, const GLuint *p_framebuffers) {
	for (GLsizei i = 0; i < p_count; i++) {
		if (state.read_framebuffer == p_framebuffers[i]) {
			state.read_framebuffer = UNKNOWN;
		}
		if (state.draw_framebuffer == p_framebuffers[i]) {
			state.draw_framebuffer = UNKNOWN;
		}
	}
	::glDeleteFramebuffers(p_count, p_framebuffers);
}

// Everything that works on "the texture on the active unit" makes the unit current first (glActiveTexture is lazy).
#define GL_STATE_CACHE_SYNCED(name) \
	template <typename... Args> \
	static inline auto synced_##name(Args... p_args) { \
		sync_unit(); \
		return ::name(p_args...); \
	}
GL_STATE_CACHE_SYNCED(glTexParameteri)
GL_STATE_CACHE_SYNCED(glTexParameterf)
GL_STATE_CACHE_SYNCED(glTexParameteriv)
GL_STATE_CACHE_SYNCED(glTexParameterfv)
GL_STATE_CACHE_SYNCED(glTexImage2D)
GL_STATE_CACHE_SYNCED(glTexImage3D)
GL_STATE_CACHE_SYNCED(glTexSubImage2D)
GL_STATE_CACHE_SYNCED(glTexSubImage3D)
GL_STATE_CACHE_SYNCED(glTexStorage2D)
GL_STATE_CACHE_SYNCED(glTexStorage3D)
GL_STATE_CACHE_SYNCED(glCompressedTexImage2D)
GL_STATE_CACHE_SYNCED(glCompressedTexImage3D)
GL_STATE_CACHE_SYNCED(glCompressedTexSubImage2D)
GL_STATE_CACHE_SYNCED(glCompressedTexSubImage3D)
GL_STATE_CACHE_SYNCED(glCopyTexImage2D)
GL_STATE_CACHE_SYNCED(glCopyTexSubImage2D)
GL_STATE_CACHE_SYNCED(glCopyTexSubImage3D)
GL_STATE_CACHE_SYNCED(glGenerateMipmap)
GL_STATE_CACHE_SYNCED(glGetTexParameteriv)
GL_STATE_CACHE_SYNCED(glGetTexParameterfv)
#undef GL_STATE_CACHE_SYNCED

} // namespace GLStateCache

#define glEnable GLStateCache::enable
#define glDisable GLStateCache::disable
#define glActiveTexture GLStateCache::active_texture
#define glBindTexture GLStateCache::bind_texture
#define glBindVertexArray GLStateCache::bind_vertex_array
#define glBindBuffer GLStateCache::bind_buffer
#define glBindBufferBase GLStateCache::bind_buffer_base
#define glBindBufferRange GLStateCache::bind_buffer_range
#define glBindFramebuffer GLStateCache::bind_framebuffer
#define glDeleteTextures GLStateCache::delete_textures
#define glDeleteBuffers GLStateCache::delete_buffers
#define glDeleteVertexArrays GLStateCache::delete_vertex_arrays
#define glDeleteFramebuffers GLStateCache::delete_framebuffers
#define glTexParameteri GLStateCache::synced_glTexParameteri
#define glTexParameterf GLStateCache::synced_glTexParameterf
#define glTexParameteriv GLStateCache::synced_glTexParameteriv
#define glTexParameterfv GLStateCache::synced_glTexParameterfv
#define glTexImage2D GLStateCache::synced_glTexImage2D
#define glTexImage3D GLStateCache::synced_glTexImage3D
#define glTexSubImage2D GLStateCache::synced_glTexSubImage2D
#define glTexSubImage3D GLStateCache::synced_glTexSubImage3D
#define glTexStorage2D GLStateCache::synced_glTexStorage2D
#define glTexStorage3D GLStateCache::synced_glTexStorage3D
#define glCompressedTexImage2D GLStateCache::synced_glCompressedTexImage2D
#define glCompressedTexImage3D GLStateCache::synced_glCompressedTexImage3D
#define glCompressedTexSubImage2D GLStateCache::synced_glCompressedTexSubImage2D
#define glCompressedTexSubImage3D GLStateCache::synced_glCompressedTexSubImage3D
#define glCopyTexImage2D GLStateCache::synced_glCopyTexImage2D
#define glCopyTexSubImage2D GLStateCache::synced_glCopyTexSubImage2D
#define glCopyTexSubImage3D GLStateCache::synced_glCopyTexSubImage3D
#define glGenerateMipmap GLStateCache::synced_glGenerateMipmap
#define glGetTexParameteriv GLStateCache::synced_glGetTexParameteriv
#define glGetTexParameterfv GLStateCache::synced_glGetTexParameterfv
