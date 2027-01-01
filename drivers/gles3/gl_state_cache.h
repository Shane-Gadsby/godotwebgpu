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
// the vertex array with its attributes and element buffer, the array and uniform buffers and the framebuffers. A bind that names what is already bound is
// not sent. On the web every GL call crosses from WebAssembly into the browser, and again into the GPU process, so a
// redundant bind is not free: a scene of unique materials rebinds the same default textures for every draw.
//
// Included at the end of platform_gl.h on the web (the macros below take over the `gl*` names for everything that includes
// it). The shadow is unreliable after code outside the renderer touched the context (Emscripten's frame blit, a WebXR
// session), so the renderer drops it at the start and end of every frame (`GLStateCache::invalidate()`).

#include "core/os/memory.h"

#include <stdint.h>
#include <string.h>

namespace GLStateCache {

constexpr int MAX_UNITS = 96;
constexpr int MAX_UBO_BINDINGS = 32;
constexpr GLuint UNKNOWN = 0xFFFFFFFFu;
constexpr int CAP_COUNT = 8;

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

	// Fixed function state. Capabilities: 0 off, 1 on, -1 not known. The rest is UNKNOWN until set.
	int8_t cap[CAP_COUNT];
	GLuint blend_equation_rgb = UNKNOWN;
	GLuint blend_equation_alpha = UNKNOWN;
	GLuint blend_src_rgb = UNKNOWN;
	GLuint blend_dst_rgb = UNKNOWN;
	GLuint blend_src_alpha = UNKNOWN;
	GLuint blend_dst_alpha = UNKNOWN;
	GLuint depth_func = UNKNOWN;
	GLuint cull_face = UNKNOWN;
	GLuint front_face = UNKNOWN;
	int depth_mask = -1;
	uint32_t color_mask = UNKNOWN; // One bit per channel, UNKNOWN when not known.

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
		memset(cap, 0xFF, sizeof(cap));
		blend_equation_rgb = blend_equation_alpha = UNKNOWN;
		blend_src_rgb = blend_dst_rgb = blend_src_alpha = blend_dst_alpha = UNKNOWN;
		depth_func = cull_face = front_face = UNKNOWN;
		depth_mask = -1;
		color_mask = UNKNOWN;
	}
};

inline State state;

// Per vertex array attribute records (below), indexed by the vertex array's id. `vao_generation` moves on whenever the shadow
// is dropped, which makes every record stale.
constexpr GLuint MAX_TRACKED_VAOS = 4096;
struct VaoAttribs;
inline VaoAttribs *vao_attribs[MAX_TRACKED_VAOS];
inline uint32_t vao_generation = 1;

// The element buffer each vertex array holds, by the vertex array's id: it is part of the vertex array, so binding the array
// brings it back, and the bind that names it again need not be sent. 0 is what a new array holds. `invalidate()` keeps these:
// code outside the renderer does not know the renderer's arrays.
inline GLuint vao_element_buffer[MAX_TRACKED_VAOS];

// The scissor test as the renderer left it, for the frame present: 0 off, 1 on, -1 not known (it has not been set yet).
inline int scissor_test() {
	return state.scissor;
}

inline void invalidate() {
	state.invalidate();
	vao_generation++;
	vao_element_buffer[0] = UNKNOWN; // Array 0 is shared with whatever else draws on the context.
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

// What each vertex array holds for attributes 0 to 15: enabled or not, the divisor, and the last pointer set. The canvas renderer
// sets 8 instance attributes for every batch of rects, and only the pointer's offset changes between two of them.
struct AttribPointer {
	GLuint buffer = UNKNOWN;
	const void *offset = nullptr;
	GLsizei stride = 0;
	GLenum type = 0;
	GLint size = 0;
	uint8_t normalized = 0;
	uint8_t integer = 0;
};

struct VaoAttribs {
	uint32_t generation = 0;
	uint16_t enabled = 0;
	uint16_t enabled_known = 0;
	uint16_t divisor_known = 0;
	uint32_t divisor[16];
	AttribPointer pointer[16];
};

// The record of the current vertex array, or null when it is not known (or beyond what is tracked).
static inline VaoAttribs *current_vao_attribs() {
	GLuint vao = state.vertex_array;
	if (vao >= MAX_TRACKED_VAOS) {
		return nullptr;
	}
	VaoAttribs *a = vao_attribs[vao];
	if (!a) {
		a = memnew(VaoAttribs);
		a->generation = 0;
		vao_attribs[vao] = a;
	}
	if (a->generation != vao_generation) {
		a->generation = vao_generation;
		a->enabled = 0;
		a->enabled_known = 0;
		a->divisor_known = 0;
		for (int i = 0; i < 16; i++) {
			a->pointer[i] = AttribPointer();
		}
	}
	return a;
}

static inline void enable_attrib(GLuint p_index, bool p_enable) {
	VaoAttribs *a = p_index < 16 ? current_vao_attribs() : nullptr;
	if (a) {
		uint16_t bit = 1u << p_index;
		if ((a->enabled_known & bit) && (((a->enabled & bit) != 0) == p_enable)) {
			return;
		}
		a->enabled_known |= bit;
		a->enabled = p_enable ? (a->enabled | bit) : (a->enabled & ~bit);
	}
	if (p_enable) {
		::glEnableVertexAttribArray(p_index);
	} else {
		::glDisableVertexAttribArray(p_index);
	}
}

static inline void attrib_divisor(GLuint p_index, GLuint p_divisor) {
	VaoAttribs *a = p_index < 16 ? current_vao_attribs() : nullptr;
	if (a) {
		uint16_t bit = 1u << p_index;
		if ((a->divisor_known & bit) && a->divisor[p_index] == p_divisor) {
			return;
		}
		a->divisor_known |= bit;
		a->divisor[p_index] = p_divisor;
	}
	::glVertexAttribDivisor(p_index, p_divisor);
}

static inline bool attrib_pointer_unchanged(GLuint p_index, bool p_integer, GLint p_size, GLenum p_type, GLboolean p_normalized, GLsizei p_stride, const void *p_offset) {
	VaoAttribs *a = p_index < 16 ? current_vao_attribs() : nullptr;
	if (!a || state.array_buffer == UNKNOWN) {
		return false;
	}
	AttribPointer &p = a->pointer[p_index];
	if (p.buffer == state.array_buffer && p.offset == p_offset && p.stride == p_stride && p.type == p_type && p.size == p_size && p.normalized == (p_normalized ? 1 : 0) && p.integer == (p_integer ? 1 : 0)) {
		return true;
	}
	p.buffer = state.array_buffer;
	p.offset = p_offset;
	p.stride = p_stride;
	p.type = p_type;
	p.size = p_size;
	p.normalized = p_normalized ? 1 : 0;
	p.integer = p_integer ? 1 : 0;
	return false;
}

static inline void attrib_pointer(GLuint p_index, GLint p_size, GLenum p_type, GLboolean p_normalized, GLsizei p_stride, const void *p_offset) {
	if (!attrib_pointer_unchanged(p_index, false, p_size, p_type, p_normalized, p_stride, p_offset)) {
		::glVertexAttribPointer(p_index, p_size, p_type, p_normalized, p_stride, p_offset);
	}
}

static inline void attrib_ipointer(GLuint p_index, GLint p_size, GLenum p_type, GLsizei p_stride, const void *p_offset) {
	if (!attrib_pointer_unchanged(p_index, true, p_size, p_type, GL_FALSE, p_stride, p_offset)) {
		::glVertexAttribIPointer(p_index, p_size, p_type, p_stride, p_offset);
	}
}

static inline void bind_vertex_array(GLuint p_array) {
	if (state.vertex_array != p_array) {
		state.vertex_array = p_array;
		state.element_buffer = p_array < MAX_TRACKED_VAOS ? vao_element_buffer[p_array] : UNKNOWN;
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
	if (p_target == GL_ELEMENT_ARRAY_BUFFER) {
		if (state.vertex_array < MAX_TRACKED_VAOS) {
			vao_element_buffer[state.vertex_array] = p_buffer;
		} else if (state.vertex_array == UNKNOWN) {
			memset(vao_element_buffer, 0xFF, sizeof(vao_element_buffer)); // Which array this changed is not known.
		}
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

// The capabilities the renderer switches on and off.
static inline int cap_slot(GLenum p_cap) {
	switch (p_cap) {
		case GL_BLEND:
			return 0;
		case GL_DEPTH_TEST:
			return 1;
		case GL_CULL_FACE:
			return 2;
		case GL_STENCIL_TEST:
			return 3;
		case GL_POLYGON_OFFSET_FILL:
			return 4;
		case GL_RASTERIZER_DISCARD:
			return 5;
		case GL_SAMPLE_ALPHA_TO_COVERAGE:
			return 6;
		default:
			return -1;
	}
}

static inline void set_cap(GLenum p_cap, bool p_on) {
	if (p_cap == GL_SCISSOR_TEST) {
		if (state.scissor == (p_on ? 1 : 0)) {
			return;
		}
		state.scissor = p_on ? 1 : 0;
	} else {
		int slot = cap_slot(p_cap);
		if (slot >= 0) {
			if (state.cap[slot] == (p_on ? 1 : 0)) {
				return;
			}
			state.cap[slot] = p_on ? 1 : 0;
		}
	}
	if (p_on) {
		::glEnable(p_cap);
	} else {
		::glDisable(p_cap);
	}
}

static inline void enable(GLenum p_cap) {
	set_cap(p_cap, true);
}

static inline void disable(GLenum p_cap) {
	set_cap(p_cap, false);
}

static inline void blend_equation(GLenum p_mode) {
	if (state.blend_equation_rgb == p_mode && state.blend_equation_alpha == p_mode) {
		return;
	}
	state.blend_equation_rgb = state.blend_equation_alpha = p_mode;
	::glBlendEquation(p_mode);
}

static inline void blend_equation_separate(GLenum p_rgb, GLenum p_alpha) {
	if (state.blend_equation_rgb == p_rgb && state.blend_equation_alpha == p_alpha) {
		return;
	}
	state.blend_equation_rgb = p_rgb;
	state.blend_equation_alpha = p_alpha;
	::glBlendEquationSeparate(p_rgb, p_alpha);
}

static inline void blend_func_separate(GLenum p_src_rgb, GLenum p_dst_rgb, GLenum p_src_alpha, GLenum p_dst_alpha) {
	if (state.blend_src_rgb == p_src_rgb && state.blend_dst_rgb == p_dst_rgb && state.blend_src_alpha == p_src_alpha && state.blend_dst_alpha == p_dst_alpha) {
		return;
	}
	state.blend_src_rgb = p_src_rgb;
	state.blend_dst_rgb = p_dst_rgb;
	state.blend_src_alpha = p_src_alpha;
	state.blend_dst_alpha = p_dst_alpha;
	::glBlendFuncSeparate(p_src_rgb, p_dst_rgb, p_src_alpha, p_dst_alpha);
}

static inline void blend_func(GLenum p_src, GLenum p_dst) {
	blend_func_separate(p_src, p_dst, p_src, p_dst);
}

static inline void depth_mask(GLboolean p_flag) {
	int v = p_flag ? 1 : 0;
	if (state.depth_mask == v) {
		return;
	}
	state.depth_mask = v;
	::glDepthMask(p_flag);
}

static inline void depth_func(GLenum p_func) {
	if (state.depth_func == p_func) {
		return;
	}
	state.depth_func = p_func;
	::glDepthFunc(p_func);
}

static inline void cull_face(GLenum p_mode) {
	if (state.cull_face == p_mode) {
		return;
	}
	state.cull_face = p_mode;
	::glCullFace(p_mode);
}

static inline void front_face(GLenum p_mode) {
	if (state.front_face == p_mode) {
		return;
	}
	state.front_face = p_mode;
	::glFrontFace(p_mode);
}

static inline void color_mask(GLboolean p_r, GLboolean p_g, GLboolean p_b, GLboolean p_a) {
	uint32_t v = (p_r ? 1u : 0u) | (p_g ? 2u : 0u) | (p_b ? 4u : 0u) | (p_a ? 8u : 0u);
	if (state.color_mask == v) {
		return;
	}
	state.color_mask = v;
	::glColorMask(p_r, p_g, p_b, p_a);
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
		// Arrays that are not bound keep the deleted buffer, and its name can come back.
		for (GLuint vao = 0; p_buffers[i] != 0 && vao < MAX_TRACKED_VAOS; vao++) {
			if (vao_element_buffer[vao] == p_buffers[i]) {
				vao_element_buffer[vao] = UNKNOWN;
			}
		}
	}
	vao_generation++; // A deleted buffer is gone from the attributes that used it.
	::glDeleteBuffers(p_count, p_buffers);
}

static inline void delete_vertex_arrays(GLsizei p_count, const GLuint *p_arrays) {
	for (GLsizei i = 0; i < p_count; i++) {
		if (state.vertex_array == p_arrays[i]) {
			state.vertex_array = UNKNOWN;
			state.element_buffer = UNKNOWN;
		}
		if (p_arrays[i] < MAX_TRACKED_VAOS) {
			vao_element_buffer[p_arrays[i]] = 0;
			if (vao_attribs[p_arrays[i]]) {
				vao_attribs[p_arrays[i]]->generation = 0;
			}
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
#define glBlendEquation GLStateCache::blend_equation
#define glBlendEquationSeparate GLStateCache::blend_equation_separate
#define glBlendFunc GLStateCache::blend_func
#define glBlendFuncSeparate GLStateCache::blend_func_separate
#define glDepthMask GLStateCache::depth_mask
#define glDepthFunc GLStateCache::depth_func
#define glCullFace GLStateCache::cull_face
#define glFrontFace GLStateCache::front_face
#define glColorMask GLStateCache::color_mask
#define glEnableVertexAttribArray(i) GLStateCache::enable_attrib(i, true)
#define glDisableVertexAttribArray(i) GLStateCache::enable_attrib(i, false)
#define glVertexAttribDivisor GLStateCache::attrib_divisor
#define glVertexAttribPointer GLStateCache::attrib_pointer
#define glVertexAttribIPointer GLStateCache::attrib_ipointer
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
