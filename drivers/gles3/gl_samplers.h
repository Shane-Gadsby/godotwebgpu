/**************************************************************************/
/*  gl_samplers.h                                                         */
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

#include "servers/rendering/rendering_server_enums.h"

#include <platform_gl.h>

// Sampler objects for a texture used with a second filter or repeat. GL keeps both on the texture object, so a texture has the
// pair of its first use there, and a use that differs binds a sampler to the texture unit (see `GLES3::Texture::gl_bind()`).
//
// A sampler on a unit overrides whatever texture is there, so `glBindTexture` is taken over (below) to unbind it: a pass that
// binds its own texture gets that texture's own state, without knowing about samplers. The renderer's passes also release all of
// them when they end (`Scope`), so none is left bound for other code, or for another window's context.

namespace GLSamplers {

constexpr int MAX_UNITS = 96;

struct State {
	int active_unit = 0;
	GLuint bound[MAX_UNITS] = {};
	int bound_count = 0;
	// Made on first use: filter, repeat, and whether the texture has mipmaps.
	GLuint objects[RSE::CANVAS_ITEM_TEXTURE_FILTER_MAX][RSE::CANVAS_ITEM_TEXTURE_REPEAT_MAX][2] = {};
};

inline State state;

// Binds a sampler (0 for none) to a unit, when that changes something.
static inline void set(int p_unit, GLuint p_sampler) {
	if (state.bound[p_unit] == p_sampler) {
		return;
	}
	state.bound_count += (p_sampler != 0) - (state.bound[p_unit] != 0);
	state.bound[p_unit] = p_sampler;
	glBindSampler(p_unit, p_sampler);
}

static inline void release_all() {
	for (int i = 0; state.bound_count > 0 && i < MAX_UNITS; i++) {
		set(i, 0);
	}
}

struct Scope {
	~Scope() { release_all(); }
};

static inline void active_texture(GLenum p_unit) {
	state.active_unit = int(p_unit - GL_TEXTURE0);
	glActiveTexture(p_unit);
}

// For `GLES3::Texture::gl_bind()`, which decides the unit's sampler itself: leaves it as it is.
static inline void bind_texture_keep_sampler(GLenum p_target, GLuint p_texture) {
	glBindTexture(p_target, p_texture);
}

static inline void bind_texture(GLenum p_target, GLuint p_texture) {
	set(state.active_unit, 0);
	glBindTexture(p_target, p_texture);
}

} // namespace GLSamplers

// The functions above are compiled before these, so they call GL (or, on the web, `GLStateCache`).
#undef glActiveTexture
#undef glBindTexture
#define glActiveTexture GLSamplers::active_texture
#define glBindTexture GLSamplers::bind_texture

#endif // GLES3_ENABLED
