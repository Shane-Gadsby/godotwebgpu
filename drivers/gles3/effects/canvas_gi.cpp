/**************************************************************************/
/*  canvas_gi.cpp                                                         */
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

#ifdef GLES3_ENABLED

#include "canvas_gi.h"

#include "drivers/gles3/rasterizer_util_gles3.h"
#include "drivers/gles3/storage/config.h"
#include "drivers/gles3/storage/texture_storage.h"
#include "drivers/gles3/storage/utilities.h"

using namespace GLES3;

bool CanvasGI::is_supported() {
	return Config::get_singleton()->half_float_color_buffer_supported;
}

CanvasGI::CanvasGI() {
	shader.initialize();
	shader_version = shader.version_create();

	glGenBuffers(1, &screen_triangle);
	glBindBuffer(GL_ARRAY_BUFFER, screen_triangle);
	const float qv[6] = { -1.0f, -1.0f, 3.0f, -1.0f, -1.0f, 3.0f };
	glBufferData(GL_ARRAY_BUFFER, sizeof(float) * 6, qv, GL_STATIC_DRAW);

	glGenVertexArrays(1, &screen_triangle_array);
	glBindVertexArray(screen_triangle_array);
	glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, sizeof(float) * 2, nullptr);
	glEnableVertexAttribArray(0);
	glBindVertexArray(0);
	glBindBuffer(GL_ARRAY_BUFFER, 0);
}

CanvasGI::~CanvasGI() {
	for (KeyValue<RID, Targets> &kv : targets) {
		_free_targets(kv.value);
	}
	targets.clear();
	glDeleteBuffers(1, &screen_triangle);
	glDeleteVertexArrays(1, &screen_triangle_array);
	shader.version_free(shader_version);
}

void CanvasGI::_draw_screen_triangle() {
	glBindVertexArray(screen_triangle_array);
	glDrawArrays(GL_TRIANGLES, 0, 3);
}

void CanvasGI::_free_occluder_buffers(Targets &r_targets) {
	if (r_targets.occluder_vertex_array != 0) {
		glDeleteVertexArrays(1, &r_targets.occluder_vertex_array);
		Utilities::get_singleton()->buffer_free_data(r_targets.occluder_buffers[0]);
		Utilities::get_singleton()->buffer_free_data(r_targets.occluder_buffers[1]);
		r_targets.occluder_vertex_array = 0;
		r_targets.occluder_buffers[0] = 0;
		r_targets.occluder_buffers[1] = 0;
	}
	r_targets.occluder_index_count = 0;
	r_targets.occluder_vertex_count = 0;
}

void CanvasGI::_free_targets(Targets &r_targets) {
	_free_occluder_buffers(r_targets);
	r_targets.occluder_state.clear();
	TextureStorage *texture_storage = TextureStorage::get_singleton();
	for (RID &rid : r_targets.info_textures) {
		if (rid.is_valid()) {
			texture_storage->texture_free(rid);
			rid = RID();
		}
	}
	if (r_targets.capture_render_target.is_valid()) {
		texture_storage->render_target_free(r_targets.capture_render_target);
		r_targets.capture_render_target = RID();
	}
	for (int i = 0; i < 2; i++) {
		if (r_targets.jfa_fbo[i] != 0) {
			glDeleteFramebuffers(1, &r_targets.jfa_fbo[i]);
			glDeleteFramebuffers(1, &r_targets.cascades_fbo[i]);
			Utilities::get_singleton()->texture_free_data(r_targets.jfa[i]);
			Utilities::get_singleton()->texture_free_data(r_targets.cascades[i]);
			r_targets.jfa_fbo[i] = 0;
			r_targets.cascades_fbo[i] = 0;
			r_targets.jfa[i] = 0;
			r_targets.cascades[i] = 0;
		}
	}
}

bool CanvasGI::prepare(RID p_render_target, const Size2i &p_viewport_size, const CanvasGI2D::Settings &p_settings, Capture &r_capture) {
	ERR_FAIL_COND_V(p_viewport_size.x <= 0 || p_viewport_size.y <= 0, false);
	TextureStorage *texture_storage = TextureStorage::get_singleton();

	const CanvasGI2D::Layout layout = CanvasGI2D::compute_layout(p_viewport_size, p_settings);
	const int max_size = Config::get_singleton()->max_texture_size;
	ERR_FAIL_COND_V(layout.size.x > max_size || layout.size.y > max_size, false);

	Targets &t = targets[p_render_target];
	const bool same = t.capture_render_target.is_valid() && t.layout.size == layout.size && t.layout.content == layout.content && t.layout.cascades == layout.cascades;
	if (!same) {
		_free_targets(t);
		t.capture_render_target = texture_storage->render_target_create();
		texture_storage->render_target_set_use_hdr(t.capture_render_target, true);
		texture_storage->render_target_set_transparent(t.capture_render_target, true);
		texture_storage->render_target_set_size(t.capture_render_target, layout.size.x, layout.size.y, 1);

		GLuint *textures[2] = { t.jfa, t.cascades };
		GLuint *fbos[2] = { t.jfa_fbo, t.cascades_fbo };
		glActiveTexture(GL_TEXTURE0);
		for (int set = 0; set < 2; set++) {
			for (int i = 0; i < 2; i++) {
				glGenTextures(1, &textures[set][i]);
				glBindTexture(GL_TEXTURE_2D, textures[set][i]);
				glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA16F, layout.size.x, layout.size.y, 0, GL_RGBA, GL_HALF_FLOAT, nullptr);
				glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
				glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
				glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
				glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
				Utilities::get_singleton()->texture_allocated_data(textures[set][i], layout.size.x * layout.size.y * 8, set == 0 ? "Canvas GI jump flood" : "Canvas GI cascades");
				glGenFramebuffers(1, &fbos[set][i]);
				glBindFramebuffer(GL_FRAMEBUFFER, fbos[set][i]);
				glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, textures[set][i], 0);
				const GLenum status = glCheckFramebufferStatus(GL_FRAMEBUFFER);
				if (status != GL_FRAMEBUFFER_COMPLETE) {
					WARN_PRINT_ONCE("2D global illumination: could not make its float framebuffers, status: " + texture_storage->get_framebuffer_error(status));
					glBindTexture(GL_TEXTURE_2D, 0);
					glBindFramebuffer(GL_FRAMEBUFFER, TextureStorage::system_fbo);
					release(p_render_target);
					return false;
				}
			}
		}
		glBindTexture(GL_TEXTURE_2D, 0);
		glBindFramebuffer(GL_FRAMEBUFFER, TextureStorage::system_fbo);
		t.occluder_uploads = 0;
	}
	t.layout = layout;
	t.settings = p_settings;
	t.ran = false;
	t.passes = 0;
	t.occluder_draws = 0;

	// The capture starts empty every frame: nothing sends light and nothing blocks it.
	texture_storage->render_target_request_clear(t.capture_render_target, Color(0, 0, 0, 0));

	r_capture.render_target = t.capture_render_target;
	r_capture.scale = 1.0f / float(p_settings.divisor());
	return true;
}

void CanvasGI::_update_occluders(Targets &r_targets, const LocalVector<Occluder> &p_occluders, float p_bounce) {
	if (!CanvasGI2D::update_occluder_state(p_occluders, p_bounce, r_targets.occluder_state, r_targets.occluder_bounce)) {
		return;
	}
	LocalVector<CanvasGI2D::OccluderVertex> vertices;
	LocalVector<uint32_t> indices;
	CanvasGI2D::build_occluder_geometry(p_occluders, p_bounce, vertices, indices);
	if (indices.is_empty()) {
		_free_occluder_buffers(r_targets);
		return;
	}
	r_targets.occluder_uploads++;
	const uint32_t vertex_bytes = vertices.size() * sizeof(CanvasGI2D::OccluderVertex);
	const uint32_t index_bytes = indices.size() * sizeof(uint32_t);
	if (r_targets.occluder_vertex_array != 0 && r_targets.occluder_vertex_count == vertices.size() && r_targets.occluder_index_count == indices.size()) {
		// The usual change, occluders that moved: the same buffers, new contents.
		glBindVertexArray(r_targets.occluder_vertex_array);
		glBindBuffer(GL_ARRAY_BUFFER, r_targets.occluder_buffers[0]);
		glBufferSubData(GL_ARRAY_BUFFER, 0, vertex_bytes, vertices.ptr());
		glBufferSubData(GL_ELEMENT_ARRAY_BUFFER, 0, index_bytes, indices.ptr());
	} else {
		_free_occluder_buffers(r_targets);
		glGenVertexArrays(1, &r_targets.occluder_vertex_array);
		glGenBuffers(2, r_targets.occluder_buffers);
		glBindVertexArray(r_targets.occluder_vertex_array);
		glBindBuffer(GL_ARRAY_BUFFER, r_targets.occluder_buffers[0]);
		glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, r_targets.occluder_buffers[1]);
		Utilities::get_singleton()->buffer_allocate_data(GL_ARRAY_BUFFER, r_targets.occluder_buffers[0], vertex_bytes, vertices.ptr(), GL_DYNAMIC_DRAW, "Canvas GI occluder vertex buffer");
		Utilities::get_singleton()->buffer_allocate_data(GL_ELEMENT_ARRAY_BUFFER, r_targets.occluder_buffers[1], index_bytes, indices.ptr(), GL_DYNAMIC_DRAW, "Canvas GI occluder index buffer");
		const uint32_t stride = sizeof(CanvasGI2D::OccluderVertex);
		const int sizes[4] = { 2, 2, 4, 1 };
		const size_t offsets[4] = { offsetof(CanvasGI2D::OccluderVertex, position), offsetof(CanvasGI2D::OccluderVertex, other), offsetof(CanvasGI2D::OccluderVertex, color), offsetof(CanvasGI2D::OccluderVertex, corner) };
		for (int i = 0; i < 4; i++) {
			glVertexAttribPointer(i, sizes[i], GL_FLOAT, GL_FALSE, stride, CAST_INT_TO_UCHAR_PTR(offsets[i]));
			glEnableVertexAttribArray(i);
		}
		r_targets.occluder_vertex_count = vertices.size();
	}
	r_targets.occluder_index_count = indices.size();
	glBindVertexArray(0);
	glBindBuffer(GL_ARRAY_BUFFER, 0);
	glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, 0);
}

void CanvasGI::draw_occluders(RID p_render_target, const LocalVector<Occluder> &p_occluders, const Transform2D &p_canvas_transform, float p_bounce) {
	Targets *t = targets.getptr(p_render_target);
	ERR_FAIL_NULL(t);
	if (p_occluders.is_empty()) {
		return;
	}
	_update_occluders(*t, p_occluders, p_bounce);
	if (t->occluder_index_count == 0) {
		return;
	}
	if (!shader.version_bind_shader(shader_version, CanvasGiShaderGLES3::MODE_OCCLUDER)) {
		return;
	}
	TextureStorage *texture_storage = TextureStorage::get_singleton();

	// Viewport pixels to clip space of the capture (which maps the padded GI size times the divisor, as the items' capture does).
	const Vector2 size = Vector2(t->layout.size) * float(t->settings.divisor());
	Transform2D to_clip;
	to_clip.columns[0] = Vector2(2.0f / size.x, 0);
	to_clip.columns[1] = Vector2(0, 2.0f / size.y);
	to_clip.columns[2] = Vector2(-1, -1);
	const Transform2D xform = to_clip * p_canvas_transform;
	shader.version_set_uniform(CanvasGiShaderGLES3::MODELVIEW_X, Vector4(xform.columns[0][0], xform.columns[1][0], 0.0, xform.columns[2][0]), shader_version, CanvasGiShaderGLES3::MODE_OCCLUDER);
	shader.version_set_uniform(CanvasGiShaderGLES3::MODELVIEW_Y, Vector4(xform.columns[0][1], xform.columns[1][1], 0.0, xform.columns[2][1]), shader_version, CanvasGiShaderGLES3::MODE_OCCLUDER);
	// Half a line quad's width is one GI pixel: two clip units cover size / divisor GI pixels.
	shader.version_set_uniform(CanvasGiShaderGLES3::LINE_WIDTH, Vector2(2.0f / t->layout.size.x, 2.0f / t->layout.size.y), shader_version, CanvasGiShaderGLES3::MODE_OCCLUDER);

	glBindFramebuffer(GL_FRAMEBUFFER, texture_storage->render_target_get_fbo(t->capture_render_target));
	glViewport(0, 0, t->layout.size.x, t->layout.size.y);
	glDisable(GL_SCISSOR_TEST);
	glDisable(GL_DEPTH_TEST);
	glDisable(GL_CULL_FACE);
	glColorMask(1, 1, 1, 1);
	// The capture is empty until something is drawn into it: the first draw of the frame clears it.
	if (texture_storage->render_target_is_clear_requested(t->capture_render_target)) {
		glClearColor(0.0, 0.0, 0.0, 0.0);
		glClear(GL_COLOR_BUFFER_BIT);
		texture_storage->render_target_disable_clear_request(t->capture_render_target);
	}
	glEnable(GL_BLEND);
	glBlendEquation(GL_FUNC_ADD);
	glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
	glBindVertexArray(t->occluder_vertex_array);
	glDrawElements(GL_TRIANGLES, t->occluder_index_count, GL_UNSIGNED_INT, nullptr);
	glBindVertexArray(0);
	glBindFramebuffer(GL_FRAMEBUFFER, TextureStorage::system_fbo);
	t->occluder_draws++;
}

void CanvasGI::trace(RID p_render_target, uint64_t p_frame) {
	Targets *t = targets.getptr(p_render_target);
	ERR_FAIL_NULL(t);
	TextureStorage *texture_storage = TextureStorage::get_singleton();

	// No item was drawn into the capture (all of them off screen, say): the target still holds last frame's picture, clear it.
	if (texture_storage->render_target_is_clear_requested(t->capture_render_target)) {
		texture_storage->render_target_do_clear_request(t->capture_render_target);
	}
	RenderTarget *capture_rt = texture_storage->get_render_target(t->capture_render_target);
	ERR_FAIL_NULL(capture_rt);
	const GLuint capture = capture_rt->color;
	ERR_FAIL_COND(capture == 0);

	const bool jfa_ready = shader.version_bind_shader(shader_version, CanvasGiShaderGLES3::MODE_JFA);
	const bool cascade_ready = shader.version_bind_shader(shader_version, CanvasGiShaderGLES3::MODE_CASCADE);
	if (!jfa_ready || !cascade_ready) {
		return;
	}

	glDisable(GL_BLEND);
	glDisable(GL_SCISSOR_TEST);
	glDisable(GL_DEPTH_TEST);
	glDisable(GL_CULL_FACE);
	glColorMask(1, 1, 1, 1);
	glViewport(0, 0, t->layout.size.x, t->layout.size.y);

	auto set = [&](CanvasGiShaderGLES3::Uniforms p_uniform, float p_value, CanvasGiShaderGLES3::ShaderVariant p_mode) {
		shader.version_set_uniform(p_uniform, p_value, shader_version, p_mode);
	};
	auto target = [&](GLuint p_fbo) {
		glBindFramebuffer(GL_FRAMEBUFFER, p_fbo);
		// Every pass writes all of its target: nothing to load.
		RasterizerUtilGLES3::invalidate_framebuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0);
	};
	auto bind = [](int p_unit, GLuint p_texture) {
		glActiveTexture(GL_TEXTURE0 + p_unit);
		glBindTexture(GL_TEXTURE_2D, p_texture);
	};
	uint32_t passes = 0;

	// The capture's render target is made with nearest filtering: the cascades sample it between texels, as Forward+ does.
	bind(0, capture);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);

	// Jump flood: seed from the capture into jfa[0], then each jump reads one and writes the other.
	const Vector2 size(t->layout.size);
	{
		const CanvasGiShaderGLES3::ShaderVariant mode = CanvasGiShaderGLES3::MODE_JFA;
		shader.version_bind_shader(shader_version, mode);
		shader.version_set_uniform(CanvasGiShaderGLES3::SIZE, size, shader_version, mode);
		set(CanvasGiShaderGLES3::MODE, 0.0f, mode);
		target(t->jfa_fbo[0]);
		_draw_screen_triangle();
		passes++;
		set(CanvasGiShaderGLES3::MODE, 1.0f, mode);
		for (int k = 0; k < t->layout.jumps.size(); k++) {
			set(CanvasGiShaderGLES3::CASCADE, t->layout.jumps[k], mode);
			target(t->jfa_fbo[(k + 1) % 2]);
			bind(0, t->jfa[k % 2]);
			_draw_screen_triangle();
			passes++;
		}
	}
	const GLuint field = t->jfa[t->layout.jumps.size() % 2];

	// Cascades, top down: cascade c writes cascades[c % 2] and reads the one above it in the other, so cascade 0 ends in cascades[0].
	{
		const CanvasGiShaderGLES3::ShaderVariant mode = CanvasGiShaderGLES3::MODE_CASCADE;
		shader.version_bind_shader(shader_version, mode);
		shader.version_set_uniform(CanvasGiShaderGLES3::SIZE, size, shader_version, mode);
		shader.version_set_uniform(CanvasGiShaderGLES3::CONTENT, Vector2(t->layout.content), shader_version, mode);
		set(CanvasGiShaderGLES3::NUM_CASCADES, t->layout.cascades, mode);
		set(CanvasGiShaderGLES3::INTERVAL_LENGTH, float(CanvasGI2D::INTERVAL_LENGTH_0), mode);
		set(CanvasGiShaderGLES3::STEPS, t->settings.trace_iterations(), mode);
		set(CanvasGiShaderGLES3::BILINEAR_FIX, t->settings.bilinear_fix() ? 1.0f : 0.0f, mode);
		bind(0, capture);
		bind(2, field);
		for (int c = t->layout.cascades - 1; c >= 0; c--) {
			set(CanvasGiShaderGLES3::CASCADE, c, mode);
			// The upper cascade's texture is bound before its partner is drawn to: never the one attached.
			bind(1, t->cascades[(c + 1) % 2]);
			target(t->cascades_fbo[c % 2]);
			_draw_screen_triangle();
			passes++;
		}
	}

	// Not left bound where a later draw might write them.
	bind(2, 0);
	bind(1, 0);
	bind(0, 0);
	glBindVertexArray(0);
	glBindFramebuffer(GL_FRAMEBUFFER, TextureStorage::system_fbo);

	t->ran = true;
	t->passes = passes;
	t->frame = p_frame;
}

void CanvasGI::mark_empty(RID p_render_target, uint64_t p_frame) {
	Targets *t = targets.getptr(p_render_target);
	if (t && t->frame != p_frame) {
		t->ran = false;
		t->passes = 0;
	}
}

void CanvasGI::release(RID p_render_target) {
	Targets *t = targets.getptr(p_render_target);
	if (t) {
		_free_targets(*t);
		targets.erase(p_render_target);
	}
}

GLuint CanvasGI::get_texture(RID p_render_target) const {
	const Targets *t = targets.getptr(p_render_target);
	return t && t->ran ? t->cascades[0] : 0;
}

int CanvasGI::get_divisor(RID p_render_target) const {
	const Targets *t = targets.getptr(p_render_target);
	return t ? t->settings.divisor() : 1;
}

void CanvasGI::free_stale() {
	TextureStorage *texture_storage = TextureStorage::get_singleton();
	LocalVector<RID> stale;
	for (const KeyValue<RID, Targets> &kv : targets) {
		if (!texture_storage->owns_render_target(kv.key)) {
			stale.push_back(kv.key);
		}
	}
	for (const RID &rid : stale) {
		release(rid);
	}
}

RID CanvasGI::_info_texture(Targets &r_targets, int p_index, GLuint p_texture) {
	RID &rid = r_targets.info_textures[p_index];
	TextureStorage *texture_storage = TextureStorage::get_singleton();
	if (rid.is_null()) {
		rid = texture_storage->texture_create_from_native_handle(RSE::TEXTURE_TYPE_2D, Image::FORMAT_RGBAF, p_texture, r_targets.layout.size.x, r_targets.layout.size.y, 1, 1);
	}
	Texture *texture = texture_storage->get_texture(rid);
	ERR_FAIL_NULL_V(texture, RID());
	texture->tex_id = p_texture;
	texture->gl_format_cache = GL_RGBA;
	texture->gl_type_cache = GL_FLOAT;
	return rid;
}

Dictionary CanvasGI::get_info(RID p_render_target) {
	Dictionary info;
	Targets *t = targets.getptr(p_render_target);
	if (!t) {
		return info;
	}
	RenderTarget *capture_rt = TextureStorage::get_singleton()->get_render_target(t->capture_render_target);
	info["ran"] = t->ran;
	info["texture"] = t->ran ? _info_texture(*t, 0, t->cascades[0]) : RID();
	info["jump_flood_texture"] = t->ran ? _info_texture(*t, 1, t->jfa[t->layout.jumps.size() % 2]) : RID();
	info["capture_texture"] = capture_rt && capture_rt->color != 0 ? _info_texture(*t, 2, capture_rt->color) : RID();
	info["size"] = Vector2i(t->layout.size);
	info["content"] = Vector2i(t->layout.content);
	info["cascades"] = t->layout.cascades;
	info["resolution_divisor"] = t->settings.divisor();
	info["trace_iterations"] = t->settings.trace_iterations();
	info["bilinear_fix"] = t->settings.bilinear_fix();
	info["interval_length"] = int(CanvasGI2D::INTERVAL_LENGTH_0);
	info["passes"] = int(t->passes);
	info["occluder_draws"] = int(t->occluder_draws);
	info["occluder_uploads"] = int(t->occluder_uploads);
	return info;
}

#endif // GLES3_ENABLED
