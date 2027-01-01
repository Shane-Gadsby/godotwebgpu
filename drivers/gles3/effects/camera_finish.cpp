/**************************************************************************/
/*  camera_finish.cpp                                                     */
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

#include "camera_finish.h"

#ifdef GLES3_ENABLED

#include "drivers/gles3/rasterizer_util_gles3.h"
#include "drivers/gles3/storage/texture_storage.h"
#include "drivers/gles3/storage/utilities.h"

using namespace GLES3;

CameraFinish::CameraFinish() {
	shader.initialize();
	shader_version = shader.version_create();

	glGenBuffers(1, &screen_triangle);
	glBindBuffer(GL_ARRAY_BUFFER, screen_triangle);
	const float qv[6] = { -1.0f, -1.0f, 3.0f, -1.0f, -1.0f, 3.0f };
	glBufferData(GL_ARRAY_BUFFER, sizeof(float) * 6, qv, GL_STATIC_DRAW);
	glGenVertexArrays(1, &screen_triangle_array);
	glBindVertexArray(screen_triangle_array);
	glVertexAttribPointer(RSE::ARRAY_VERTEX, 2, GL_FLOAT, GL_FALSE, sizeof(float) * 2, nullptr);
	glEnableVertexAttribArray(RSE::ARRAY_VERTEX);
	glBindVertexArray(0);
	glBindBuffer(GL_ARRAY_BUFFER, 0);
}

CameraFinish::~CameraFinish() {
	for (KeyValue<RID, CameraCleanFrame> &E : camera_clean_frames) {
		_free_clean_frame(E.value);
	}
	glDeleteBuffers(1, &screen_triangle);
	glDeleteVertexArrays(1, &screen_triangle_array);
	shader.version_free(shader_version);
}

void CameraFinish::_free_clean_frame(CameraCleanFrame &p_clean) {
	if (p_clean.fbo != 0) {
		glDeleteFramebuffers(1, &p_clean.fbo);
		p_clean.fbo = 0;
	}
	if (p_clean.tex != 0) {
		GLES3::Utilities::get_singleton()->texture_free_data(p_clean.tex);
		p_clean.tex = 0;
	}
}

void CameraFinish::free_camera_clean_frame(RID p_camera) {
	CameraCleanFrame *clean = camera_clean_frames.getptr(p_camera);
	if (clean) {
		// The server texture still names the GL texture; it is its owner's (Camera3D's) to free, right after this.
		_free_clean_frame(*clean);
		camera_clean_frames.erase(p_camera);
	}
}

void CameraFinish::_copy_clean_frame(const RendererSceneRender::CameraMonitoring &p_monitoring, GLuint p_source_fbo, RID p_render_target) {
	TextureStorage *texture_storage = TextureStorage::get_singleton();
	if (!p_monitoring.camera.is_valid() || !texture_storage->owns_texture(p_monitoring.clean_texture)) {
		return;
	}
	RenderTarget *rt = texture_storage->get_render_target(p_render_target);
	ERR_FAIL_NULL(rt);
	const Size2i size = rt->size;

	CameraCleanFrame *clean = camera_clean_frames.getptr(p_monitoring.camera);
	if (!clean) {
		clean = &camera_clean_frames.insert(p_monitoring.camera, CameraCleanFrame())->value;
	}
	if (clean->size != size || clean->internal_format != rt->color_internal_format || clean->render_target != p_render_target || clean->texture != p_monitoring.clean_texture || clean->tex == 0) {
		// First frame, a resize, HDR toggled, or another viewport: a new copy target with the render target's format.
		GLuint tex = 0;
		GLuint fbo = 0;
		glGenTextures(1, &tex);
		glBindTexture(GL_TEXTURE_2D, tex);
		glTexImage2D(GL_TEXTURE_2D, 0, rt->color_internal_format, size.x, size.y, 0, rt->color_format, rt->color_type, nullptr);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, 0);
		glBindTexture(GL_TEXTURE_2D, 0);
		GLES3::Utilities::get_singleton()->texture_allocated_data(tex, size.x * size.y * rt->color_format_size, "Camera monitoring clean frame");
		glGenFramebuffers(1, &fbo);
		glBindFramebuffer(GL_FRAMEBUFFER, fbo);
		glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tex, 0);
		texture_storage->render_target_copy_texture_set(p_monitoring.clean_texture, tex, p_render_target);
		_free_clean_frame(*clean);
		clean->tex = tex;
		clean->fbo = fbo;
		clean->texture = p_monitoring.clean_texture;
		clean->render_target = p_render_target;
		clean->size = size;
		clean->internal_format = rt->color_internal_format;
	}
	glDisable(GL_SCISSOR_TEST); // Blits are scissored.
	glBindFramebuffer(GL_READ_FRAMEBUFFER, p_source_fbo);
	glReadBuffer(GL_COLOR_ATTACHMENT0);
	glBindFramebuffer(GL_DRAW_FRAMEBUFFER, clean->fbo);
	glBlitFramebuffer(0, 0, size.x, size.y, 0, 0, size.x, size.y, GL_COLOR_BUFFER_BIT, GL_NEAREST);
	glBindFramebuffer(GL_READ_FRAMEBUFFER, 0);
	glBindFramebuffer(GL_DRAW_FRAMEBUFFER, 0);
}

void CameraFinish::process(RID p_render_target, const Settings &p_settings, Ref<ScratchBuffers> &r_scratch) {
	if (!is_active(p_settings)) {
		return;
	}
	TextureStorage *texture_storage = TextureStorage::get_singleton();
	RenderTarget *rt = texture_storage->get_render_target(p_render_target);
	ERR_FAIL_NULL(rt);
	if (rt->view_count > 1 || rt->fbo == 0) {
		return; // Single view only, as in the RD renderers.
	}
	if (rt->direct_to_screen && (rt->position.x != 0 || rt->get_screen_gl_y(rt->position.y, rt->size.y) != 0)) {
		return; // The passes work from the window's corner: a direct-to-screen viewport placed elsewhere is left as drawn.
	}
	const Size2i size = rt->size;

	const RendererCameraAttributes::CameraFinishSettings &camera = p_settings.camera;
	const RendererSceneRender::CameraMonitoring &monitoring = p_settings.monitoring;

	// The effects in order. A separable one is drawn as a horizontal pass into an intermediate and a vertical pass: taps
	// per side as cf_taps() in camera_finish_inc.glsl, and the square kernel where that is one.
	struct Effect {
		CameraFinishShaderGLES3::ShaderVariant mode;
		CameraFinishShaderGLES3::ShaderVariant horizontal;
		bool separable = false;
	};
	auto taps = [](float p_sigma) { return CLAMP(int(Math::ceil(2.0f * p_sigma)), 1, 4); };
	LocalVector<Effect> effects;
	if (camera.noise_reduction) {
		if (taps(MAX(camera.nr_spatial_sigma_px, 0.1f)) > 1) {
			effects.push_back({ CameraFinishShaderGLES3::MODE_NOISE_REDUCTION_V, CameraFinishShaderGLES3::MODE_NOISE_REDUCTION_H, true });
		} else {
			effects.push_back({ CameraFinishShaderGLES3::MODE_NOISE_REDUCTION, CameraFinishShaderGLES3::MODE_NOISE_REDUCTION, false });
		}
	}
	if (camera.sharpening) {
		if (taps(MAX(camera.sharpen_sigma_px, 0.1f)) > 1) {
			effects.push_back({ CameraFinishShaderGLES3::MODE_SHARPEN_V, CameraFinishShaderGLES3::MODE_SHARPEN_H, true });
		} else {
			effects.push_back({ CameraFinishShaderGLES3::MODE_SHARPEN, CameraFinishShaderGLES3::MODE_SHARPEN, false });
		}
	}
	const bool overlay = monitoring.zebras || monitoring.zebras_second || monitoring.focus_peaking || monitoring.false_color;
	if (overlay) {
		effects.push_back({ CameraFinishShaderGLES3::MODE_OVERLAY, CameraFinishShaderGLES3::MODE_OVERLAY, false });
	}
	const bool clean_frame = monitoring.clean_texture.is_valid();
	if (effects.is_empty()) {
		r_scratch.unref();
		// Only the clean frame: the render target is it, no scratch copies.
		if (clean_frame) {
			_copy_clean_frame(monitoring, rt->fbo, p_render_target);
			glBindFramebuffer(GL_FRAMEBUFFER, GLES3::TextureStorage::system_fbo);
		}
		return;
	}

	// Buffer 0 is the render target, the rest are scratch. Each pass writes a buffer nothing still has to read, the last
	// one the render target. The first effect reads the render target itself unless it is also the last (it would read
	// what it writes) or there is no color texture to read, and then its copy.
	const bool target_readable = rt->color != 0 && !rt->direct_to_screen;
	const bool copy = !target_readable || effects.size() == 1;
	const int scratch_count = target_readable ? 2 : 3;
	static const char *const label = "Camera finish scratch";
	static const char *const label_unreadable = "Camera finish scratch (3)";
	const char *const scratch_label = target_readable ? label : label_unreadable;
	if (r_scratch.is_null() || !r_scratch->matches(scratch_label, size, rt->color_internal_format)) {
		r_scratch.unref(); // First, so a resize does not hold both.
		r_scratch = ScratchBuffers::acquire(scratch_label, scratch_count, size, rt->color_internal_format, rt->color_format, rt->color_type, rt->color_format_size);
		if (r_scratch.is_null()) {
			return;
		}
	}
	const GLuint textures[4] = { rt->color, r_scratch->textures[0], r_scratch->textures[1], r_scratch->textures[2] };
	const GLuint fbos[4] = { rt->fbo, r_scratch->fbos[0], r_scratch->fbos[1], r_scratch->fbos[2] };

	// The render target's color texture is filtered by the canvas's choice: the passes sample between texels.
	GLSamplers::Scope samplers;
	Texture *color_texture = texture_storage->get_texture(rt->overridden.color.is_valid() ? rt->overridden.color : rt->texture);
	ERR_FAIL_NULL(color_texture);

	glDisable(GL_DEPTH_TEST);
	glDepthMask(GL_FALSE);
	glDisable(GL_BLEND);
	glDisable(GL_SCISSOR_TEST);

	int current = 0;
	if (copy) {
		glBindFramebuffer(GL_READ_FRAMEBUFFER, rt->fbo);
		glReadBuffer(GL_COLOR_ATTACHMENT0);
		glBindFramebuffer(GL_DRAW_FRAMEBUFFER, fbos[1]);
		RasterizerUtilGLES3::invalidate_framebuffer(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0); // Written whole by the blit.
		glBlitFramebuffer(0, 0, size.x, size.y, 0, 0, size.x, size.y, GL_COLOR_BUFFER_BIT, GL_NEAREST);
		glBindFramebuffer(GL_READ_FRAMEBUFFER, 0);
		current = 1;
	}

	int flags = 0;
	if (camera.nr_chroma_only) {
		flags |= 2;
	}
	if (monitoring.zebras) {
		flags |= 4;
	}
	if (monitoring.zebras_second) {
		flags |= 8;
	}
	if (monitoring.focus_peaking) {
		flags |= 16;
	}
	if (monitoring.false_color) {
		flags |= 32;
	}
	// How the horizontal sharpening pass splits its result over two channels, see the shader.
	const float pack_levels = rt->color_internal_format == GL_RGB10_A2 ? 1023.0f : (rt->color_internal_format == GL_RGBA8 ? 255.0f : 1.0f);

	// Draws p_mode from buffer p_source (and, for a vertical pass, p_intermediate) into buffer p_destination.
	auto draw = [&](CameraFinishShaderGLES3::ShaderVariant mode, int p_source, int p_intermediate, int p_destination) -> bool {
		glBindFramebuffer(GL_FRAMEBUFFER, fbos[p_destination]);
		glViewport(0, 0, size.x, size.y);

		if (!shader.version_bind_shader(shader_version, mode)) {
			return false;
		}
		if (p_intermediate >= 0) {
			glActiveTexture(GL_TEXTURE1);
			if (p_intermediate == 0) {
				color_texture->gl_bind(GL_TEXTURE_2D, RSE::CANVAS_ITEM_TEXTURE_FILTER_LINEAR, RSE::CANVAS_ITEM_TEXTURE_REPEAT_DISABLED);
			} else {
				glBindTexture(GL_TEXTURE_2D, textures[p_intermediate]);
			}
		}
		// Each pass writes the whole image from other buffers, so there is nothing to load first.
		RasterizerUtilGLES3::invalidate_framebuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0);
		glActiveTexture(GL_TEXTURE0);
		if (p_source == 0) {
			color_texture->gl_bind(GL_TEXTURE_2D, RSE::CANVAS_ITEM_TEXTURE_FILTER_LINEAR, RSE::CANVAS_ITEM_TEXTURE_REPEAT_DISABLED);
		} else {
			glBindTexture(GL_TEXTURE_2D, textures[p_source]);
		}

		// The same parameters as RendererRD::CameraFinish::process(), see there for their sources.
		shader.version_set_uniform(CameraFinishShaderGLES3::PIXEL_SIZE, 1.0f / size.x, 1.0f / size.y, shader_version, mode);
		shader.version_set_uniform(CameraFinishShaderGLES3::FLAGS, int32_t(flags), shader_version, mode);
		if (mode == CameraFinishShaderGLES3::MODE_NOISE_REDUCTION || mode == CameraFinishShaderGLES3::MODE_NOISE_REDUCTION_H || mode == CameraFinishShaderGLES3::MODE_NOISE_REDUCTION_V) {
			shader.version_set_uniform(CameraFinishShaderGLES3::NR_SPATIAL_SIGMA, MAX(camera.nr_spatial_sigma_px, 0.1f), shader_version, mode);
			shader.version_set_uniform(CameraFinishShaderGLES3::NR_RANGE_SIGMA, MAX(camera.nr_range_sigma, 1e-4f), shader_version, mode);
		} else if (mode == CameraFinishShaderGLES3::MODE_SHARPEN || mode == CameraFinishShaderGLES3::MODE_SHARPEN_H || mode == CameraFinishShaderGLES3::MODE_SHARPEN_V) {
			shader.version_set_uniform(CameraFinishShaderGLES3::PACK_LEVELS, pack_levels, shader_version, mode);
			shader.version_set_uniform(CameraFinishShaderGLES3::SHARPEN_AMOUNT, camera.sharpen_amount, shader_version, mode);
			shader.version_set_uniform(CameraFinishShaderGLES3::SHARPEN_SIGMA, MAX(camera.sharpen_sigma_px, 0.1f), shader_version, mode);
			shader.version_set_uniform(CameraFinishShaderGLES3::SHARPEN_HALO, camera.sharpen_halo, shader_version, mode);
		} else {
			shader.version_set_uniform(CameraFinishShaderGLES3::TIME, float(Math::fmod(p_settings.time, 3600.0)), shader_version, mode);
			shader.version_set_uniform(CameraFinishShaderGLES3::STRIPE_PERIOD, MAX(size.y / 90.0f, 4.0f), shader_version, mode);
			shader.version_set_uniform(CameraFinishShaderGLES3::ZEBRAS_LEVEL, monitoring.zebras_level * 0.01f, shader_version, mode);
			shader.version_set_uniform(CameraFinishShaderGLES3::ZEBRAS_SECOND_LEVEL, monitoring.zebras_second_level * 0.01f, shader_version, mode);
			shader.version_set_uniform(CameraFinishShaderGLES3::PEAKING_THRESHOLD, 0.4f - 0.37f * monitoring.focus_peaking_sensitivity, shader_version, mode);
			const Color &c = monitoring.focus_peaking_color;
			shader.version_set_uniform(CameraFinishShaderGLES3::PEAKING_COLOR, Vector3(c.r, c.g, c.b), shader_version, mode);
			const Color &zc = monitoring.zebras_color;
			shader.version_set_uniform(CameraFinishShaderGLES3::ZEBRAS_COLOR, Vector3(zc.r, zc.g, zc.b), shader_version, mode);
			const Color &zc2 = monitoring.zebras_second_color;
			shader.version_set_uniform(CameraFinishShaderGLES3::ZEBRAS_SECOND_COLOR, Vector3(zc2.r, zc2.g, zc2.b), shader_version, mode);
		}

		glBindVertexArray(screen_triangle_array);
		glDrawArrays(GL_TRIANGLES, 0, 3);
		glBindVertexArray(0);
		return true;
	};

	const int buffers = 1 + scratch_count;
	for (uint32_t i = 0; i < effects.size(); i++) {
		const Effect &effect = effects[i];
		const bool last = i == effects.size() - 1;
		if (clean_frame && effect.mode == CameraFinishShaderGLES3::MODE_OVERLAY) {
			// The overlays are the last pass: what it reads is the finished image without them.
			_copy_clean_frame(monitoring, fbos[current], p_render_target);
		}
		int destination = 0;
		if (!last) {
			for (destination = 1; destination == current; destination++) {
			}
		}
		if (effect.separable) {
			// A scratch buffer if one is left, the render target (whose content is no longer needed) if not.
			int intermediate = target_readable ? 0 : -1;
			for (int b = 1; b < buffers; b++) {
				if (b != current && b != destination) {
					intermediate = b;
					break;
				}
			}
			if (!draw(effect.horizontal, current, -1, intermediate) || !draw(effect.mode, current, intermediate, destination)) {
				break;
			}
		} else if (!draw(effect.mode, current, -1, destination)) {
			break;
		}
		current = destination;
	}

	if (clean_frame && !overlay) {
		_copy_clean_frame(monitoring, rt->fbo, p_render_target); // After noise reduction and sharpening.
	}

	glActiveTexture(GL_TEXTURE1);
	glBindTexture(GL_TEXTURE_2D, 0);
	glActiveTexture(GL_TEXTURE0);
	glBindTexture(GL_TEXTURE_2D, 0);
	glEnable(GL_DEPTH_TEST);
	glDepthMask(GL_TRUE);
	glBindFramebuffer(GL_FRAMEBUFFER, GLES3::TextureStorage::system_fbo);
}

#endif // GLES3_ENABLED
