/**************************************************************************/
/*  depth_of_field.cpp                                                    */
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

#include "depth_of_field.h"

#ifdef GLES3_ENABLED

#include "core/config/project_settings.h"
#include "core/math/math_funcs.h"
#include "drivers/gles3/rasterizer_util_gles3.h"
#include "drivers/gles3/storage/config.h"
#include "drivers/gles3/storage/texture_storage.h"
#include "servers/rendering/rendering_server_globals.h"

using namespace GLES3;

// The share of the image height the physically-sized Circle gather reaches at most (BokehDOF::_physical_circle_reach()).
static constexpr float PHYSICAL_CIRCLE_MAX_BLUR_PERCENT = 3.0f;

DepthOfField::DepthOfField() {
	shader.initialize();
	shader_version = shader.version_create();

	glGenBuffers(1, &screen_triangle);
	glBindBuffer(GL_ARRAY_BUFFER, screen_triangle);
	const float qv[6] = { -1.0f, -1.0f, 3.0f, -1.0f, -1.0f, 3.0f };
	glBufferData(GL_ARRAY_BUFFER, sizeof(float) * 6, qv, GL_STATIC_DRAW);
	glBindBuffer(GL_ARRAY_BUFFER, 0);

	glGenVertexArrays(1, &screen_triangle_array);
	glBindVertexArray(screen_triangle_array);
	glBindBuffer(GL_ARRAY_BUFFER, screen_triangle);
	glVertexAttribPointer(RSE::ARRAY_VERTEX, 2, GL_FLOAT, GL_FALSE, sizeof(float) * 2, nullptr);
	glEnableVertexAttribArray(RSE::ARRAY_VERTEX);
	glBindVertexArray(0);
	glBindBuffer(GL_ARRAY_BUFFER, 0);

	glGenFramebuffers(1, &output_fbo);
}

DepthOfField::~DepthOfField() {
	glDeleteFramebuffers(1, &output_fbo);
	glDeleteBuffers(1, &screen_triangle);
	glDeleteVertexArrays(1, &screen_triangle_array);
	shader.version_free(shader_version);
}

void DepthOfField::_draw_screen_triangle() {
	glBindVertexArray(screen_triangle_array);
	glDrawArrays(GL_TRIANGLES, 0, 3);
	glBindVertexArray(0);
}

void DepthOfField::process(const Parameters &p_params, Buffers &r_buffers) {
	ERR_FAIL_COND(p_params.color == 0 || p_params.depth == 0);

	RendererCameraAttributes *attributes = RSG::camera_attributes;
	const RID camera = p_params.camera_attributes;
	const Size2i size = p_params.size;
	const Size2i half_size = Size2i(MAX(size.x >> 1, 1), MAX(size.y >> 1, 1));

	// The settings, as BokehDOF::bokeh_dof_compute() takes them.
	bool far_enabled = attributes->camera_attributes_get_dof_far_enabled(camera);
	const float far_begin = attributes->camera_attributes_get_dof_far_distance(camera);
	const float far_transition = attributes->camera_attributes_get_dof_far_transition(camera);
	bool near_enabled = attributes->camera_attributes_get_dof_near_enabled(camera);
	const float near_begin = attributes->camera_attributes_get_dof_near_distance(camera);
	const float near_transition = attributes->camera_attributes_get_dof_near_transition(camera);
	float bokeh_size = attributes->camera_attributes_get_dof_blur_amount(camera) * 64; // Base 64 pixel radius.
	const bool physical_near = near_transition < 0.0;
	const bool physical_far = far_transition < 0.0;

	// CameraAttributesPhysical.dof_physical_blur_size (BokehDOF::_physical_blur_size()).
	float physical_reach = 32.0f;
	bool sized_gather = false;
	const float physical_radius = attributes->camera_attributes_get_dof_physical_blur_radius(camera, size);
	if (physical_radius >= 0.0f) {
		bokeh_size = physical_radius;
		if (!attributes->camera_attributes_get_dof_legacy_gather(camera)) {
			const float max_percent = GLOBAL_GET_CACHED(float, "rendering/camera/depth_of_field/depth_of_field_physical_max_blur_size");
			physical_reach = MAX(0.01f * max_percent * float(size.height), 1.0f);
			sized_gather = true;
		}
	}
	float blur_size = (physical_near && physical_far) ? physical_reach : bokeh_size; // Caps the physically-based gather.

	RSE::DOFBokehShape bokeh_shape = attributes->camera_attributes_get_dof_blur_bokeh_shape();
	const RSE::DOFBlurQuality quality = attributes->camera_attributes_get_dof_blur_quality();

	// The aperture (CameraAttributes): a custom shape needs the circular gather; tilt-shift makes every pixel's focus
	// distance its own, so both sides run.
	const RendererCameraAttributes::BokehShape shape = attributes->camera_attributes_get_bokeh_shape(camera, size.y > 0 ? float(size.x) / float(size.y) : 1.0f);
	const RendererCameraAttributes::LongitudinalCA longitudinal_ca = attributes->camera_attributes_get_longitudinal_chromatic_aberration(camera);
	const bool tilt = shape.tilt && !p_params.orthogonal;
	const bool aperture = shape.custom || longitudinal_ca.enabled || tilt;
	if (shape.custom) {
		bokeh_shape = RSE::DOF_BOKEH_CIRCLE;
	}
	if (sized_gather && bokeh_shape == RSE::DOF_BOKEH_CIRCLE && physical_near && physical_far) {
		blur_size = MIN(physical_reach, MAX(0.01f * PHYSICAL_CIRCLE_MAX_BLUR_PERCENT * float(size.height), 1.0f));
	}
	if (tilt) {
		far_enabled = true;
		near_enabled = true;
	}

	const bool circle = bokeh_shape == RSE::DOF_BOKEH_CIRCLE;
	// Box and hexagon run at full size only at High. Forward+ does so at Medium too, which costs four times the pixels
	// with twice the samples of Low: too much for the machines this renderer is for.
	const bool full_size = !circle && quality == RSE::DOF_BLUR_QUALITY_HIGH;
	// Forward+'s Very Low and Low blur twice as wide as the settings say (the half-size gather takes the blur sizes as
	// its own pixels). Kept, to look the same; Medium, at half size here, converts them as Forward+'s full size would.
	const bool convert_sizes = !circle && !full_size && (sized_gather || quality == RSE::DOF_BLUR_QUALITY_MEDIUM);

	// Buffers: half float where the device can render to it, so the blur size keeps its sign and the light its range.
	const bool use_float = Config::get_singleton()->half_float_color_buffer_supported;
	const GLenum internal_format = use_float ? GL_RGBA16F : GL_RGBA8;
	const GLenum type = use_float ? GL_HALF_FLOAT : GL_UNSIGNED_BYTE;
	const uint32_t pixel_size = use_float ? 8 : 4;
	static const char *const coc_label = "DOF blur size buffer";
	static const char *const full_label = "DOF full size blur buffer";
	static const char *const half_label = "DOF half size blur buffers";
	auto ensure = [&](Ref<ScratchBuffers> &r_set, const char *p_label, int p_count, const Size2i &p_size) -> bool {
		if (r_set.is_null() || !r_set->matches(p_label, p_size, internal_format)) {
			r_set.unref(); // First, so a resize does not hold both.
			r_set = ScratchBuffers::acquire(p_label, p_count, p_size, internal_format, GL_RGBA, type, pixel_size);
		}
		return r_set.is_valid();
	};
	if (!ensure(r_buffers.coc, coc_label, 1, size)) {
		return;
	}
	if (full_size) {
		r_buffers.half.unref();
		if (!ensure(r_buffers.full, full_label, 1, size)) {
			return;
		}
	} else {
		r_buffers.full.unref();
		if (!ensure(r_buffers.half, half_label, 2, half_size)) {
			return;
		}
	}

	uint64_t base_spec = 0;
	if (!use_float) {
		base_spec |= DepthOfFieldShaderGLES3::ENCODED_BUFFERS;
	}
	if (aperture) {
		base_spec |= DepthOfFieldShaderGLES3::USE_APERTURE;
	}
	const float y_sign = p_params.flip_y ? 1.0f : -1.0f;
	// Large enough for any blur the gathers can tell apart (8-bit buffers only).
	const float coc_range = MAX(2.0f * MAX(blur_size, bokeh_size), 1.0f);

	// Binds a variant and sets what every pass has.
	auto bind = [&](DepthOfFieldShaderGLES3::ShaderVariant p_mode, uint64_t p_spec) -> bool {
		if (!shader.version_bind_shader(shader_version, p_mode, p_spec)) {
			return false;
		}
		shader.version_set_uniform(DepthOfFieldShaderGLES3::SOURCE_LINEAR, p_params.source_linear ? 1.0f : 0.0f, shader_version, p_mode, p_spec);
		shader.version_set_uniform(DepthOfFieldShaderGLES3::LUMINANCE_MULTIPLIER, p_params.luminance_multiplier, shader_version, p_mode, p_spec);
		shader.version_set_uniform(DepthOfFieldShaderGLES3::COC_RANGE, coc_range, shader_version, p_mode, p_spec);
		if (p_spec & DepthOfFieldShaderGLES3::USE_APERTURE) {
			shader.version_set_uniform(DepthOfFieldShaderGLES3::Y_SIGN, y_sign, shader_version, p_mode, p_spec);
			shader.version_set_uniform(DepthOfFieldShaderGLES3::LONGITUDINAL_CA, longitudinal_ca.enabled ? longitudinal_ca.offset : 0.0f, longitudinal_ca.enabled ? longitudinal_ca.scale : 0.0f, shader_version, p_mode, p_spec);
		}
		return true;
	};
	// Each pass but the composite writes its whole target, so there is nothing to load first.
	auto target = [&](GLuint p_fbo, const Size2i &p_size, bool p_whole) {
		glBindFramebuffer(GL_FRAMEBUFFER, p_fbo);
		glViewport(0, 0, p_size.x, p_size.y);
		if (p_whole) {
			RasterizerUtilGLES3::invalidate_framebuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0);
		}
	};
	// The frame's own framebuffer for the last pass, which keeps its alpha.
	auto target_frame = [&](bool p_whole) {
		glBindFramebuffer(GL_FRAMEBUFFER, output_fbo);
		if (p_params.multiview) {
			glFramebufferTextureLayer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, p_params.color, 0, p_params.view);
		} else {
			glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, p_params.color, 0);
		}
		glViewport(0, 0, size.x, size.y);
		if (p_whole) {
			RasterizerUtilGLES3::invalidate_framebuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0);
		}
		glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_FALSE);
	};
	auto bind_texture = [](int p_unit, GLenum p_target, GLuint p_texture) {
		glActiveTexture(GL_TEXTURE0 + p_unit);
		glBindTexture(p_target, p_texture);
	};

	glDisable(GL_BLEND);
	glDisable(GL_DEPTH_TEST);
	glDisable(GL_SCISSOR_TEST);
	glDisable(GL_CULL_FACE);
	glDepthMask(GL_FALSE);
	glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);

	const GLenum source_target = p_params.multiview ? GL_TEXTURE_2D_ARRAY : GL_TEXTURE_2D;
	const uint64_t coc_spec = base_spec | (p_params.multiview ? uint64_t(DepthOfFieldShaderGLES3::USE_MULTIVIEW) : 0);
	const DepthOfFieldShaderGLES3::ShaderVariant gather_mode = circle ? DepthOfFieldShaderGLES3::MODE_CIRCLE : (bokeh_shape == RSE::DOF_BOKEH_BOX ? DepthOfFieldShaderGLES3::MODE_BOX : DepthOfFieldShaderGLES3::MODE_HEXAGON);

	// A pass whose shader is not ready (still compiling) ends the effect, and the frame stays sharp.
	do {
		// The blur size of every pixel, with its colour in linear light.
		const DepthOfFieldShaderGLES3::ShaderVariant coc_mode = DepthOfFieldShaderGLES3::MODE_COC;
		target(r_buffers.coc->fbos[0], size, true);
		if (!bind(coc_mode, coc_spec)) {
			break;
		}
		bind_texture(0, source_target, p_params.color);
		bind_texture(1, source_target, p_params.depth);
		glTexParameteri(source_target, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
		glTexParameteri(source_target, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
		if (p_params.multiview) {
			shader.version_set_uniform(DepthOfFieldShaderGLES3::VIEW, float(p_params.view), shader_version, coc_mode, coc_spec);
		}
		const Projection inv_projection = p_params.projection.inverse();
		GLfloat matrix[16];
		for (int i = 0; i < 4; i++) {
			for (int j = 0; j < 4; j++) {
				matrix[i * 4 + j] = inv_projection.columns[i][j];
			}
		}
		glUniformMatrix4fv(shader.version_get_uniform(DepthOfFieldShaderGLES3::INV_PROJECTION, shader_version, coc_mode, coc_spec), 1, false, matrix);
		shader.version_set_uniform(DepthOfFieldShaderGLES3::NEAR_BLUR, near_enabled ? 1.0f : 0.0f, near_begin, near_begin - near_transition, bokeh_size, shader_version, coc_mode, coc_spec);
		shader.version_set_uniform(DepthOfFieldShaderGLES3::FAR_BLUR, far_enabled ? 1.0f : 0.0f, far_begin, far_begin + far_transition, bokeh_size, shader_version, coc_mode, coc_spec);
		shader.version_set_uniform(DepthOfFieldShaderGLES3::PHYSICAL_MODEL, physical_near ? 1.0f : 0.0f, physical_far ? 1.0f : 0.0f, shader_version, coc_mode, coc_spec);
		shader.version_set_uniform(DepthOfFieldShaderGLES3::BLUR_SIZE, blur_size, shader_version, coc_mode, coc_spec);
		shader.version_set_uniform(DepthOfFieldShaderGLES3::MSAA_EDGES, p_params.msaa ? 1.0f : 0.0f, shader_version, coc_mode, coc_spec);
		if (aperture) {
			// NDC x = (P00 x + P20 z) / -z, so x / -z = (NDC x + P20) / P00 (columns[c][r]); the same for y.
			const float p00 = p_params.view_projection.columns[0][0];
			const float p11 = p_params.view_projection.columns[1][1];
			shader.version_set_uniform(DepthOfFieldShaderGLES3::VIEW_RAY, 1.0f / p00, 1.0f / p11, p_params.view_projection.columns[2][0] / p00, p_params.view_projection.columns[2][1] / p11, shader_version, coc_mode, coc_spec);
			shader.version_set_uniform(DepthOfFieldShaderGLES3::TILT_PLANE, shape.focus_plane_normal.x, shape.focus_plane_normal.y, shape.focal_length, tilt ? 1.0f : 0.0f, shader_version, coc_mode, coc_spec);
		}
		_draw_screen_triangle();

		const GLuint coc_texture = r_buffers.coc->textures[0];
		bind_texture(1, source_target, 0);
		bind_texture(0, source_target, 0);

		if (circle) {
			// One spiral of samples at half size, whatever the quality, as Forward+.
			static const float quality_scale[4] = { 8.0, 4.0, 1.0, 0.5 };
			target(r_buffers.half->fbos[0], half_size, true);
			if (!bind(gather_mode, base_spec)) {
				break;
			}
			bind_texture(0, GL_TEXTURE_2D, coc_texture);
			shader.version_set_uniform(DepthOfFieldShaderGLES3::PIXEL_SIZE, 1.0f / size.x, 1.0f / size.y, shader_version, gather_mode, base_spec);
			shader.version_set_uniform(DepthOfFieldShaderGLES3::UV_OFFSET, -0.25f / half_size.x, -0.25f / half_size.y, shader_version, gather_mode, base_spec);
			shader.version_set_uniform(DepthOfFieldShaderGLES3::REACH_SIZE, blur_size, shader_version, gather_mode, base_spec);
			shader.version_set_uniform(DepthOfFieldShaderGLES3::RADIUS_STEP, quality_scale[quality], shader_version, gather_mode, base_spec);
			shader.version_set_uniform(DepthOfFieldShaderGLES3::PHYSICAL_SIZE, sized_gather ? 1.0f : 0.0f, shader_version, gather_mode, base_spec);
			if (aperture) {
				shader.version_set_uniform(DepthOfFieldShaderGLES3::APERTURE_FLAGS, shape.custom ? 1.0f : 0.0f, shape.custom && shape.cats_eye_offset > 0.0f ? 1.0f : 0.0f, shader_version, gather_mode, base_spec);
				shader.version_set_uniform(DepthOfFieldShaderGLES3::BLADE_COUNT, float(shape.blade_count), shader_version, gather_mode, base_spec);
				shader.version_set_uniform(DepthOfFieldShaderGLES3::BLADE_SHAPE, shape.blade_curvature, shape.rotation, shader_version, gather_mode, base_spec);
				shader.version_set_uniform(DepthOfFieldShaderGLES3::CATS_EYE, shape.cats_eye_offset, shape.cats_eye_radius, shader_version, gather_mode, base_spec);
				shader.version_set_uniform(DepthOfFieldShaderGLES3::FRAME_HALF_EXTENT, shape.frame_half_extent.x, shape.frame_half_extent.y, shader_version, gather_mode, base_spec);
				shader.version_set_uniform(DepthOfFieldShaderGLES3::SQUEEZE, shape.squeeze, shader_version, gather_mode, base_spec);
			}
			_draw_screen_triangle();
		} else {
			static const int quality_samples[4] = { 6, 12, 12, 24 };
			const Size2i gather_size = full_size ? size : half_size;
			const float reach = full_size ? blur_size : blur_size * 0.5f;
			const float jitter_seed = Math::randf() * 1000.0f;
			const bool use_jitter = attributes->camera_attributes_get_dof_blur_use_jitter();

			bool complete = true;
			for (int pass = 0; pass < 2; pass++) {
				// At High the second pass writes the frame; at half size the composite does.
				const uint64_t spec = base_spec | (full_size && pass == 1 ? uint64_t(DepthOfFieldShaderGLES3::OUTPUT_SOURCE) : 0);
				if (!full_size) {
					target(r_buffers.half->fbos[pass], half_size, true);
				} else if (pass == 0) {
					target(r_buffers.full->fbos[0], size, true);
				} else {
					target_frame(true);
				}
				if (!bind(gather_mode, spec)) {
					complete = false;
					break;
				}
				bind_texture(0, GL_TEXTURE_2D, pass == 0 ? coc_texture : (full_size ? r_buffers.full->textures[0] : r_buffers.half->textures[0]));
				shader.version_set_uniform(DepthOfFieldShaderGLES3::PIXEL_SIZE, 1.0f / gather_size.x, 1.0f / gather_size.y, shader_version, gather_mode, spec);
				// The first half-size pass reads the full size buffer: a quarter of its own pixel lands on a full one.
				const float offset = (pass == 0 && !full_size) ? -0.25f : 0.0f;
				shader.version_set_uniform(DepthOfFieldShaderGLES3::UV_OFFSET, offset / gather_size.x, offset / gather_size.y, shader_version, gather_mode, spec);
				shader.version_set_uniform(DepthOfFieldShaderGLES3::REACH_SIZE, reach, shader_version, gather_mode, spec);
				shader.version_set_uniform(DepthOfFieldShaderGLES3::BLUR_STEPS, quality_samples[quality], shader_version, gather_mode, spec);
				shader.version_set_uniform(DepthOfFieldShaderGLES3::LIMIT_SCALE, convert_sizes ? 0.5f : 1.0f, shader_version, gather_mode, spec);
				shader.version_set_uniform(DepthOfFieldShaderGLES3::PHYSICAL_SIZE, sized_gather ? 1.0f : 0.0f, shader_version, gather_mode, spec);
				shader.version_set_uniform(DepthOfFieldShaderGLES3::JITTER, jitter_seed, use_jitter ? 1.0f : 0.0f, shader_version, gather_mode, spec);
				if (gather_mode == DepthOfFieldShaderGLES3::MODE_BOX) {
					shader.version_set_uniform(DepthOfFieldShaderGLES3::DIRECTION, pass == 0 ? 1.0f : 0.0f, pass == 0 ? 0.0f : 1.0f, shader_version, gather_mode, spec);
				} else {
					shader.version_set_uniform(DepthOfFieldShaderGLES3::SECOND_PASS, pass == 0 ? 0.0f : 1.0f, shader_version, gather_mode, spec);
				}
				_draw_screen_triangle();
			}
			if (!complete) {
				break;
			}
		}

		if (!full_size) {
			const DepthOfFieldShaderGLES3::ShaderVariant mode = DepthOfFieldShaderGLES3::MODE_COMPOSITE;
			const uint64_t spec = base_spec | DepthOfFieldShaderGLES3::OUTPUT_SOURCE;
			target_frame(false); // It keeps the pixels in focus.
			if (!bind(mode, spec)) {
				break;
			}
			bind_texture(0, GL_TEXTURE_2D, coc_texture);
			bind_texture(1, GL_TEXTURE_2D, r_buffers.half->textures[circle ? 0 : 1]);
			_draw_screen_triangle();
		}
	} while (false);

	bind_texture(1, GL_TEXTURE_2D, 0);
	bind_texture(0, GL_TEXTURE_2D, 0);
	glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
	glEnable(GL_DEPTH_TEST);
	glDepthMask(GL_TRUE);
	glEnable(GL_CULL_FACE);
	glBindFramebuffer(GL_FRAMEBUFFER, TextureStorage::system_fbo);
}

#endif // GLES3_ENABLED
