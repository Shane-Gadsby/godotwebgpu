/**************************************************************************/
/*  rasterizer_canvas_gles3.cpp                                           */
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

#include "rasterizer_canvas_gles3.h"

#ifdef GLES3_ENABLED

#include "core/config/engine.h"
#include "core/config/project_settings.h"
#include "core/math/geometry_2d.h"
#include "core/math/transform_interpolator.h"
#include "core/os/os.h"
#include "drivers/gles3/rasterizer_util_gles3.h"
#include "drivers/gles3/storage/config.h"
#include "drivers/gles3/storage/mesh_storage.h"
#include "drivers/gles3/storage/particles_storage.h"
#include "drivers/gles3/storage/texture_storage.h"
#include "drivers/gles3/storage/utilities.h"
#include "servers/rendering/rendering_server_default.h"
#include "servers/rendering/rendering_server_globals.h"
#include "servers/rendering/rendering_server_types.h"

void RasterizerCanvasGLES3::_update_transform_2d_to_mat4(const Transform2D &p_transform, float *p_mat4) {
	p_mat4[0] = p_transform.columns[0][0];
	p_mat4[1] = p_transform.columns[0][1];
	p_mat4[2] = 0;
	p_mat4[3] = 0;
	p_mat4[4] = p_transform.columns[1][0];
	p_mat4[5] = p_transform.columns[1][1];
	p_mat4[6] = 0;
	p_mat4[7] = 0;
	p_mat4[8] = 0;
	p_mat4[9] = 0;
	p_mat4[10] = 1;
	p_mat4[11] = 0;
	p_mat4[12] = p_transform.columns[2][0];
	p_mat4[13] = p_transform.columns[2][1];
	p_mat4[14] = 0;
	p_mat4[15] = 1;
}

void RasterizerCanvasGLES3::_update_transform_2d_to_mat2x4(const Transform2D &p_transform, float *p_mat2x4) {
	p_mat2x4[0] = p_transform.columns[0][0];
	p_mat2x4[1] = p_transform.columns[1][0];
	p_mat2x4[2] = 0;
	p_mat2x4[3] = p_transform.columns[2][0];

	p_mat2x4[4] = p_transform.columns[0][1];
	p_mat2x4[5] = p_transform.columns[1][1];
	p_mat2x4[6] = 0;
	p_mat2x4[7] = p_transform.columns[2][1];
}

void RasterizerCanvasGLES3::_update_transform_2d_to_mat2x3(const Transform2D &p_transform, float *p_mat2x3) {
	p_mat2x3[0] = p_transform.columns[0][0];
	p_mat2x3[1] = p_transform.columns[0][1];
	p_mat2x3[2] = p_transform.columns[1][0];
	p_mat2x3[3] = p_transform.columns[1][1];
	p_mat2x3[4] = p_transform.columns[2][0];
	p_mat2x3[5] = p_transform.columns[2][1];
}

void RasterizerCanvasGLES3::_update_transform_to_mat4(const Transform3D &p_transform, float *p_mat4) {
	p_mat4[0] = p_transform.basis.rows[0][0];
	p_mat4[1] = p_transform.basis.rows[1][0];
	p_mat4[2] = p_transform.basis.rows[2][0];
	p_mat4[3] = 0;
	p_mat4[4] = p_transform.basis.rows[0][1];
	p_mat4[5] = p_transform.basis.rows[1][1];
	p_mat4[6] = p_transform.basis.rows[2][1];
	p_mat4[7] = 0;
	p_mat4[8] = p_transform.basis.rows[0][2];
	p_mat4[9] = p_transform.basis.rows[1][2];
	p_mat4[10] = p_transform.basis.rows[2][2];
	p_mat4[11] = 0;
	p_mat4[12] = p_transform.origin.x;
	p_mat4[13] = p_transform.origin.y;
	p_mat4[14] = p_transform.origin.z;
	p_mat4[15] = 1;
}

bool RasterizerCanvasGLES3::_canvas_needs_target_texture(RID p_to_render_target, const Item *p_item_list) const {
	GLES3::TextureStorage *texture_storage = GLES3::TextureStorage::get_singleton();
	const GLES3::RenderTarget *rt = texture_storage->get_render_target(p_to_render_target);
	if (!rt || !rt->screen_auto) {
		return false;
	}
	// 2D global illumination puts its own passes between the clear and the items.
	if (GLOBAL_GET_CACHED(bool, "rendering/2d/gi/enabled") || get_lighting_environment().gi_enabled) {
		return true;
	}
	GLES3::MaterialStorage *material_storage = GLES3::MaterialStorage::get_singleton();
	for (const Item *ci = p_item_list; ci; ci = ci->next) {
		if (ci->copy_back_buffer || ci->canvas_group || ci->canvas_group_owner) {
			return true;
		}
		const RID material = ci->material_owner == nullptr ? ci->material : ci->material_owner->material;
		if (material.is_valid()) {
			const GLES3::CanvasMaterialData *md = static_cast<GLES3::CanvasMaterialData *>(material_storage->material_get_data(material, RSE::SHADER_CANVAS_ITEM));
			if (md && md->shader_data->valid && md->shader_data->uses_screen_texture) {
				return true;
			}
		}
	}
	return false;
}

void RasterizerCanvasGLES3::canvas_render_items(RID p_to_render_target, Item *p_item_list, const Color &p_modulate, Light *p_light_list, Light *p_directional_light_list, const Transform2D &p_canvas_transform, RSE::CanvasItemTextureFilter p_default_filter, RSE::CanvasItemTextureRepeat p_default_repeat, bool p_snap_2d_vertices_to_pixel, bool &r_sdf_used, RenderingServerTypes::RenderInfo *r_render_info) {
	GLSamplers::Scope samplers; // Release any this pass bound.
	GLES3::TextureStorage *texture_storage = GLES3::TextureStorage::get_singleton();
	GLES3::MaterialStorage *material_storage = GLES3::MaterialStorage::get_singleton();
	GLES3::MeshStorage *mesh_storage = GLES3::MeshStorage::get_singleton();

	Transform2D canvas_transform_inverse = p_canvas_transform.affine_inverse();

	// A viewport drawn straight into the window by itself has no texture: before an item which needs one, it gets one back.
	if (!state.gi_capture_pass && _canvas_needs_target_texture(p_to_render_target, p_item_list)) {
		texture_storage->render_target_leave_screen(p_to_render_target, true);
	}

	// 2D global illumination (board task 919): draws the items with a gi_mode into the GI target and traces it, before anything
	// of this canvas is drawn. Nothing happens, and nothing is read but one setting, when no viewport asks for it.
	if (!state.gi_capture_pass) {
		_gi_update(p_to_render_target, p_item_list, p_light_list, p_canvas_transform, p_default_filter, p_default_repeat, p_snap_2d_vertices_to_pixel);
		// The items add the GI light when the viewport's passes ran for this frame.
		state.gi_texture = 0;
		if (canvas_gi && canvas_gi->has_targets()) {
			state.gi_texture = canvas_gi->get_texture(p_to_render_target);
			state.gi_item_mask = get_lighting_environment().gi_item_mask;
			state.gi_scale = 1.0f / float(canvas_gi->get_divisor(p_to_render_target));
		}
	}
	const GLuint gi_texture = state.gi_capture_pass ? 0 : state.gi_texture;

	// HDR 2D blends in linear light, as in the RenderingDevice renderers: colors and sRGB textures are decoded on the way in,
	// and the blit encodes. A target 3D drew into holds encoded colour, converted before 2D goes over it (a clear replaces it).
	state.linear_colors = false;
	if (GLES3::RenderTarget *rt = texture_storage->get_render_target(p_to_render_target)) {
		state.linear_colors = rt->linear_capable;
		if (rt->linear_capable && !rt->clear_requested && p_item_list) {
			texture_storage->render_target_set_color_linear(p_to_render_target, true);
		}
	}

	// Clear out any state that may have been left from the 3D pass.
	reset_canvas();

	const uint64_t frame = RSG::rasterizer->get_frame_number();
	if (state.instance_frame != frame) {
		_next_instance_frame(frame);
	}

	//setup directional lights if exist

	state.lighting_2d.begin();
	state.stats = State::Stats();
	state.tiled_uploaded = false;
	state.tiled_items = 0;

	uint32_t light_count = 0;
	uint32_t directional_light_count = 0;
	{
		Light *l = p_directional_light_list;
		uint32_t index = 0;

		while (l) {
			if (index == data.max_lights_per_render) {
				l->render_index_cache = -1;
				state.lighting_2d.note_render_limit(1);
				l = l->next_ptr;
				continue;
			}

			CanvasLight *clight = canvas_light_owner.get_or_null(l->light_internal);
			if (!clight) { //unused or invalid texture
				l->render_index_cache = -1;
				l = l->next_ptr;
				ERR_CONTINUE(!clight);
			}

			Vector2 canvas_light_dir = l->xform_cache.columns[1].normalized();

			state.light_uniforms[index].position[0] = -canvas_light_dir.x;
			state.light_uniforms[index].position[1] = -canvas_light_dir.y;

			_update_transform_2d_to_mat2x4(clight->shadow.directional_xform, state.light_uniforms[index].shadow_matrix);

			state.light_uniforms[index].height = l->height; //0..1 here

			for (int i = 0; i < 4; i++) {
				state.light_uniforms[index].shadow_color[i] = uint8_t(CLAMP(int32_t(l->shadow_color[i] * 255.0), 0, 255));
				state.light_uniforms[index].color[i] = l->color[i];
			}

			state.light_uniforms[index].color[3] *= l->energy; //use alpha for energy, so base color can go separate

			if (state.shadow_fb != 0) {
				state.light_uniforms[index].shadow_pixel_size = (1.0 / state.shadow_texture_size) * (1.0 + l->shadow_smooth);
				state.light_uniforms[index].shadow_z_far_inv = 1.0 / clight->shadow.z_far;
				state.light_uniforms[index].shadow_y_ofs = clight->shadow.y_offset;
			} else {
				state.light_uniforms[index].shadow_pixel_size = 1.0;
				state.light_uniforms[index].shadow_z_far_inv = 1.0;
				state.light_uniforms[index].shadow_y_ofs = 0;
			}

			state.light_uniforms[index].flags = l->blend_mode << LIGHT_FLAGS_BLEND_SHIFT;
			state.light_uniforms[index].flags |= CanvasLighting2D::effective_shadow_filter(l, true) << LIGHT_FLAGS_FILTER_SHIFT;

			if (clight->shadow.enabled) {
				state.light_uniforms[index].flags |= LIGHT_FLAGS_HAS_SHADOW;
			}

			l->render_index_cache = index;

			index++;
			l = l->next_ptr;
		}

		light_count = index;
		directional_light_count = light_count;
		state.using_directional_lights = directional_light_count > 0;
		state.using_contact_shadows = false;
		memset(state.contact_shadow_lights, 0, sizeof(state.contact_shadow_lights));
		state.lighting_2d.set_directional_lights(p_directional_light_list);
	}

	//setup lights if exist

	{
		Light *l = p_light_list;
		uint32_t index = light_count;
		const bool fixed_contact_edge = GLOBAL_GET_CACHED(bool, "rendering/gl_compatibility/fixed_2d_contact_shadow_edge");

		while (l) {
			if (index == data.max_lights_per_render) {
				l->render_index_cache = -1;
				state.lighting_2d.note_render_limit(1);
				l = l->next_ptr;
				continue;
			}

			CanvasLight *clight = canvas_light_owner.get_or_null(l->light_internal);
			if (!clight) { //unused or invalid texture
				l->render_index_cache = -1;
				l = l->next_ptr;
				ERR_CONTINUE(!clight);
			}

			Transform2D final_xform;
			if (!RSG::canvas->_interpolation_data.interpolation_enabled || !l->interpolated) {
				final_xform = l->xform_curr;
			} else {
				real_t f = Engine::get_singleton()->get_physics_interpolation_fraction();
				TransformInterpolator::interpolate_transform_2d(l->xform_prev, l->xform_curr, final_xform, f);
			}
			// Convert light position to canvas coordinates, as all computation is done in canvas coordinates to avoid precision loss.
			Vector2 canvas_light_pos = p_canvas_transform.xform(final_xform.get_origin());
			state.light_uniforms[index].position[0] = canvas_light_pos.x;
			state.light_uniforms[index].position[1] = canvas_light_pos.y;

			_update_transform_2d_to_mat2x4(l->light_shader_xform.affine_inverse(), state.light_uniforms[index].matrix);
			_update_transform_2d_to_mat2x4(l->xform_cache.affine_inverse(), state.light_uniforms[index].shadow_matrix);

			state.light_uniforms[index].height = l->height * (p_canvas_transform.columns[0].length() + p_canvas_transform.columns[1].length()) * 0.5; //approximate height conversion to the canvas size, since all calculations are done in canvas coords to avoid precision loss
			for (int i = 0; i < 4; i++) {
				state.light_uniforms[index].shadow_color[i] = uint8_t(CLAMP(int32_t(l->shadow_color[i] * 255.0), 0, 255));
				state.light_uniforms[index].color[i] = l->color[i];
			}

			state.light_uniforms[index].color[3] *= l->energy; //use alpha for energy, so base color can go separate

			// Weak GPUs can give up the contact-hardening edge for PCF13's fixed one (board task 1003): the light is then a PCF13 light
			// to the shader, and no batch compiles the contact code.
			RSE::CanvasLightShadowFilter shadow_filter = l->shadow_filter;
			if (shadow_filter == RSE::CANVAS_LIGHT_FILTER_CONTACT && fixed_contact_edge) {
				shadow_filter = RSE::CANVAS_LIGHT_FILTER_PCF13;
			}

			if (state.shadow_fb != 0) {
				state.light_uniforms[index].shadow_pixel_size = (1.0 / state.shadow_texture_size) * (1.0 + l->shadow_smooth);
				if (shadow_filter == RSE::CANVAS_LIGHT_FILTER_CONTACT) {
					state.light_uniforms[index].shadow_pixel_size = CanvasLighting2D::pack_contact_shadow_params(l);
				}
				state.light_uniforms[index].shadow_z_far_inv = 1.0 / clight->shadow.z_far;
				state.light_uniforms[index].shadow_y_ofs = clight->shadow.y_offset;
			} else {
				state.light_uniforms[index].shadow_pixel_size = 1.0;
				state.light_uniforms[index].shadow_z_far_inv = 1.0;
				state.light_uniforms[index].shadow_y_ofs = 0;
			}

			state.light_uniforms[index].flags = l->blend_mode << LIGHT_FLAGS_BLEND_SHIFT;
			state.light_uniforms[index].flags |= shadow_filter << LIGHT_FLAGS_FILTER_SHIFT;
			if (shadow_filter == RSE::CANVAS_LIGHT_FILTER_CONTACT && clight->shadow.enabled) {
				state.contact_shadow_lights[index >> 5] |= 1u << (index & 31);
				state.using_contact_shadows = true;
			}

			if (clight->shadow.enabled) {
				state.light_uniforms[index].flags |= LIGHT_FLAGS_HAS_SHADOW;
			}

			if (clight->texture.is_valid()) {
				Rect2 atlas_rect = GLES3::TextureStorage::get_singleton()->texture_atlas_get_texture_rect(clight->texture);
				state.light_uniforms[index].atlas_rect[0] = atlas_rect.position.x;
				state.light_uniforms[index].atlas_rect[1] = atlas_rect.position.y;
				state.light_uniforms[index].atlas_rect[2] = atlas_rect.size.width;
				state.light_uniforms[index].atlas_rect[3] = atlas_rect.size.height;

			} else {
				state.light_uniforms[index].atlas_rect[0] = 0;
				state.light_uniforms[index].atlas_rect[1] = 0;
				state.light_uniforms[index].atlas_rect[2] = 0;
				state.light_uniforms[index].atlas_rect[3] = 0;
			}

			l->render_index_cache = index;

			index++;
			l = l->next_ptr;
		}

		light_count = index;
	}

	state.light_grid.build(p_light_list);

	if (light_count > 0) {
		glBindBufferBase(GL_UNIFORM_BUFFER, LIGHT_UNIFORM_LOCATION, state.canvas_instance_data_buffers[state.current_data_buffer_index].light_ubo);

#ifdef WEB_ENABLED
		glBufferSubData(GL_UNIFORM_BUFFER, 0, sizeof(LightUniform) * light_count, state.light_uniforms);
#else
		if (state.light_ubo_written) {
			// An earlier canvas of this frame may still have draws that read it: let the driver keep the order.
			glBufferSubData(GL_UNIFORM_BUFFER, 0, sizeof(LightUniform) * light_count, state.light_uniforms);
		} else {
			// On Desktop and mobile we map the memory without synchronizing for maximum speed.
			void *ubo = glMapBufferRange(GL_UNIFORM_BUFFER, 0, sizeof(LightUniform) * light_count, GL_MAP_WRITE_BIT | GL_MAP_UNSYNCHRONIZED_BIT);
			memcpy(ubo, state.light_uniforms, sizeof(LightUniform) * light_count);
			glUnmapBuffer(GL_UNIFORM_BUFFER);
		}
#endif
		state.light_ubo_written = true;

		GLuint texture_atlas = texture_storage->texture_atlas_get_texture();
		if (texture_atlas == 0) {
			GLES3::Texture *tex = texture_storage->get_texture(texture_storage->texture_gl_get_default(GLES3::DEFAULT_GL_TEXTURE_WHITE));
			texture_atlas = tex->tex_id;
		}
		glActiveTexture(GL_TEXTURE0 + GLES3::Config::get_singleton()->renderer_texture_unit_end - 2);
		glBindTexture(GL_TEXTURE_2D, texture_atlas);
		GLuint shadow_tex = state.shadow_texture;
		if (shadow_tex == 0) {
			GLES3::Texture *tex = texture_storage->get_texture(texture_storage->texture_gl_get_default(GLES3::DEFAULT_GL_TEXTURE_WHITE));
			shadow_tex = tex->tex_id;
		}
		glActiveTexture(GL_TEXTURE0 + GLES3::Config::get_singleton()->renderer_texture_unit_end - 3);
		glBindTexture(GL_TEXTURE_2D, shadow_tex);
	}

	{
		//update canvas state uniform buffer
		StateBuffer state_buffer;

		Size2i ssize = texture_storage->render_target_get_size(p_to_render_target);
		if (state.gi_capture_pass) {
			// The GI capture draws the viewport's pixels into a smaller target: the screen transform maps the whole viewport onto it.
			ssize = Size2i(Math::round(ssize.width / state.gi_capture_scale), Math::round(ssize.height / state.gi_capture_scale));
		}

		// If we've overridden the render target's color texture, then we need
		// to invert the Y axis, so 2D texture appear right side up.
		// We're probably rendering directly to an XR device.
		Point2i screen_origin;
		const bool upright = texture_storage->render_target_get_screen_upright(p_to_render_target, screen_origin);
		float y_scale = upright || texture_storage->render_target_get_override_color(p_to_render_target).is_valid() ? -2.0f : 2.0f;

		state_buffer.frag_coord_transform[0] = upright ? -screen_origin.x : 0.0f;
		state_buffer.frag_coord_transform[1] = upright ? screen_origin.y + ssize.height : 0.0f;
		state_buffer.frag_coord_transform[2] = upright ? -1.0f : 1.0f;
		state_buffer.frag_coord_transform[3] = 0.0f;

		Transform3D screen_transform;
		screen_transform.translate_local(-(ssize.width / 2.0f), -(ssize.height / 2.0f), 0.0f);
		screen_transform.scale(Vector3(2.0f / ssize.width, y_scale / ssize.height, 1.0f));
		_update_transform_to_mat4(screen_transform, state_buffer.screen_transform);
		_update_transform_2d_to_mat4(p_canvas_transform, state_buffer.canvas_transform);

		Transform2D normal_transform = p_canvas_transform;
		normal_transform.columns[0].normalize();
		normal_transform.columns[1].normalize();
		normal_transform.columns[2] = Vector2();
		_update_transform_2d_to_mat4(normal_transform, state_buffer.canvas_normal_transform);

		const Color modulate = _canvas_color(p_modulate);
		state_buffer.canvas_modulate[0] = modulate.r;
		state_buffer.canvas_modulate[1] = modulate.g;
		state_buffer.canvas_modulate[2] = modulate.b;
		state_buffer.canvas_modulate[3] = modulate.a;

		Size2 render_target_size = texture_storage->render_target_get_size(p_to_render_target);
		state_buffer.screen_pixel_size[0] = 1.0 / render_target_size.x;
		state_buffer.screen_pixel_size[1] = 1.0 / render_target_size.y;

		state_buffer.time = state.time;
		state_buffer.use_pixel_snap = p_snap_2d_vertices_to_pixel;

		state_buffer.directional_light_count = directional_light_count;

		Vector2 canvas_scale = p_canvas_transform.get_scale();

		state_buffer.sdf_to_screen[0] = render_target_size.width / canvas_scale.x;
		state_buffer.sdf_to_screen[1] = render_target_size.height / canvas_scale.y;

		state_buffer.screen_to_sdf[0] = 1.0 / state_buffer.sdf_to_screen[0];
		state_buffer.screen_to_sdf[1] = 1.0 / state_buffer.sdf_to_screen[1];

		Rect2 sdf_rect = texture_storage->render_target_get_sdf_rect(p_to_render_target);
		Rect2 sdf_tex_rect(sdf_rect.position / canvas_scale, sdf_rect.size / canvas_scale);

		state_buffer.sdf_to_tex[0] = 1.0 / sdf_tex_rect.size.width;
		state_buffer.sdf_to_tex[1] = 1.0 / sdf_tex_rect.size.height;
		state_buffer.sdf_to_tex[2] = -sdf_tex_rect.position.x / sdf_tex_rect.size.width;
		state_buffer.sdf_to_tex[3] = -sdf_tex_rect.position.y / sdf_tex_rect.size.height;

		state_buffer.tex_to_sdf = 1.0 / ((canvas_scale.x + canvas_scale.y) * 0.5);

		state_buffer.flags = state.lighting_2d.settings.order_independent_blend ? CanvasLighting2D::STATE_FLAG_ORDER_INDEPENDENT_BLEND : 0;

		const CanvasLightingEnvironment2D &canvas_environment = get_lighting_environment();
		state_buffer.ambient_occlusion[0] = canvas_environment.ambient_occlusion_radius;
		state_buffer.ambient_occlusion[1] = canvas_environment.ambient_occlusion_intensity;
		state_buffer.ambient_occlusion[2] = canvas_environment.ambient_occlusion_power;
		state_buffer.ambient_occlusion[3] = 0.0f;
		state_buffer.gi_params[0] = canvas_environment.gi_bounce_strength;
		state_buffer.gi_params[1] = state.gi_scale;
		state_buffer.gi_params[2] = 0.0f;
		state_buffer.gi_params[3] = 0.0f;
		if (state.gi_capture_pass) {
			state_buffer.ambient_occlusion[0] = 1.0f / state.gi_capture_scale; // Viewport pixels per GI pixel (the emitter's radiance).
			state_buffer.ambient_occlusion[3] = state.gi_capture_bounce;
		}

		glBindBufferBase(GL_UNIFORM_BUFFER, BASE_UNIFORM_LOCATION, state.canvas_instance_data_buffers[state.current_data_buffer_index].state_ubo);
		glBufferData(GL_UNIFORM_BUFFER, sizeof(StateBuffer), &state_buffer, GL_STREAM_DRAW);

		glBindBuffer(GL_UNIFORM_BUFFER, 0);

		glActiveTexture(GL_TEXTURE0 + GLES3::Config::get_singleton()->renderer_texture_unit_end - 8);
		glBindTexture(GL_TEXTURE_2D, material_storage->global_shader_parameters_get_texture());
	}

	glActiveTexture(GL_TEXTURE0 + GLES3::Config::get_singleton()->renderer_texture_unit_end - 5);
	glBindTexture(GL_TEXTURE_2D, texture_storage->render_target_get_sdf_texture(p_to_render_target));
	if (gi_texture != 0) {
		glActiveTexture(GL_TEXTURE0 + GLES3::Config::get_singleton()->renderer_texture_unit_end - GI_TEXTURE_UNIT);
		glBindTexture(GL_TEXTURE_2D, gi_texture);
	}

	{
		state.default_filter = p_default_filter;
		state.default_repeat = p_default_repeat;
	}

	Size2 render_target_size = texture_storage->render_target_get_size(p_to_render_target);
	Point2i screen_origin; // Stays at (0, 0) unless the viewport is drawn straight into the window.
	texture_storage->render_target_get_screen_upright(p_to_render_target, screen_origin);
	glViewport(screen_origin.x, screen_origin.y, render_target_size.x, render_target_size.y);

	r_sdf_used = false;
	int item_count = 0;
	bool backbuffer_cleared = false;
	bool time_used = false;
	bool material_screen_texture_cached = false;
	bool material_screen_texture_mipmaps_cached = false;
	Rect2i back_buffer_rect;
	// What the last copy for a screen texture filled: all of the render target (an empty region), or the rectangle of an item's own
	// copy_back_buffer. An item that reaches past it asks for a copy of the whole target, as in the RenderingDevice renderer.
	bool screen_texture_full = true;
	Rect2i screen_texture_region;
	bool backbuffer_copy = false;
	bool backbuffer_gen_mipmaps = false;
	// A canvas group that blurs its mip levels (use_mipmaps) made them in the back buffer and its own draw, which comes later, reads them: that draw
	// binds the back buffer with its mip levels (otherwise only level 0 is sampled and the group's blur reads the sharp picture).
	bool group_mipmaps = false;
	bool update_skeletons = false;

	Item *ci = p_item_list;
	Item *canvas_group_owner = nullptr;
	bool skip_item = false;

	// GODOT_NO_CANVAS_GROUP_RUNS=1 draws every group on its own (A/B measurements, bisecting), as in the RenderingDevice renderer.
	static const bool group_runs = OS::get_singleton()->get_environment("GODOT_NO_CANVAS_GROUP_RUNS").is_empty();

	while (ci) {
		if (group_runs && ci->canvas_group_owner != nullptr && canvas_group_owner == nullptr) {
			// Groups that are apart from each other draw their children into the back buffer in one pass and put their pictures on
			// the target in one pass, instead of a pass each (a page of opacity groups or rounded clips, HTML UI).
			Item *run_last = nullptr;
			if (_plan_canvas_group_run(ci, run_last) >= 2) {
				if (update_skeletons) {
					mesh_storage->update_mesh_instances();
					update_skeletons = false;
				}
				_render_items(p_to_render_target, item_count, canvas_transform_inverse, p_light_list, r_sdf_used, false, r_render_info, material_screen_texture_mipmaps_cached || group_mipmaps);
				group_mipmaps = false;

				// The clears come first: a copy for a clip-only group then fills its own rectangle, which no other group's meets.
				for (const Rect2i &rect : group_run_clears) {
					texture_storage->render_target_clear_back_buffer(p_to_render_target, rect, Color(0, 0, 0, 0));
				}
				for (const Rect2i &rect : group_run_copies) {
					texture_storage->render_target_copy_to_back_buffer(p_to_render_target, rect, false);
				}
				item_count = 0;
				for (Item *child : group_run_children) {
					child->canvas_group_owner = nullptr; // must be cleared
					child->use_canvas_group = false;
					_gather_item(child, item_count);
				}
				_render_items(p_to_render_target, item_count, canvas_transform_inverse, p_light_list, r_sdf_used, true, r_render_info);
				item_count = 0;
				// The groups' own pictures and the items between them wait for the next flush, like any other item.
				for (Item *item : group_run_screen) {
					item->canvas_group_owner = nullptr;
					item->use_canvas_group = item->canvas_group != nullptr; // only the owners of the run's groups are in the list
					_gather_item(item, item_count);
				}
				backbuffer_cleared = false;
				if (!run_last->next || item_count >= MAX_RENDER_ITEMS - 2) {
					_render_items(p_to_render_target, item_count, canvas_transform_inverse, p_light_list, r_sdf_used, false, r_render_info, material_screen_texture_mipmaps_cached);
					item_count = 0;
				}
				ci = run_last->next;
				continue;
			}
		}

		if (ci->copy_back_buffer && canvas_group_owner == nullptr) {
			backbuffer_copy = true;

			if (ci->copy_back_buffer->full) {
				back_buffer_rect = Rect2i();
			} else {
				// The rectangle in the render target's pixels (the item's own transform and the canvas' applied, and cut to what is visible),
				// as the RenderingDevice renderer takes it: the rectangle the item was given is in its own space (task 748).
				const Rect2 &screen = ci->copy_back_buffer->screen_rect;
				const Point2i from = Point2i(Math::floor(screen.position.x), Math::floor(screen.position.y));
				const Point2i to = Point2i(Math::ceil(screen.position.x + screen.size.x), Math::ceil(screen.position.y + screen.size.y));
				back_buffer_rect = Rect2i(from, Size2i(MAX(to.x - from.x, 1), MAX(to.y - from.y, 1)));
			}
		}

		// Check material for something that may change flow of rendering, but do not bind for now.
		RID material = ci->material_owner == nullptr ? ci->material : ci->material_owner->material;
		if (material.is_valid()) {
			GLES3::CanvasMaterialData *md = static_cast<GLES3::CanvasMaterialData *>(material_storage->material_get_data(material, RSE::SHADER_CANVAS_ITEM));
			if (md && md->shader_data->valid) {
				if (md->shader_data->uses_screen_texture && canvas_group_owner == nullptr) {
					// What of the item can be seen: its rectangle cut to the render target (and to its clip).
					Rect2 visible = ci->global_rect_cache.grow(1.0f);
					if (ci->final_clip_owner) {
						visible = visible.intersection(ci->final_clip_rect);
					}
					const Rect2i item_rect = Rect2i(visible).intersection(Rect2i(Point2i(), texture_storage->render_target_get_size(p_to_render_target)));
					const bool covered = material_screen_texture_cached && (screen_texture_full || item_rect.size == Size2i() || screen_texture_region.encloses(item_rect));
					if (!covered) {
						backbuffer_copy = true;
						back_buffer_rect = Rect2i();
						backbuffer_gen_mipmaps = md->shader_data->uses_screen_texture_mipmaps;
					} else if (!material_screen_texture_mipmaps_cached) {
						backbuffer_gen_mipmaps = md->shader_data->uses_screen_texture_mipmaps;
					}
				}

				if (md->shader_data->uses_sdf) {
					r_sdf_used = true;
				}
				if (md->shader_data->uses_time) {
					time_used = true;
				}
			}
		}

		if (ci->skeleton.is_valid()) {
			const Item::Command *c = ci->commands;

			while (c) {
				if (c->type == Item::Command::TYPE_MESH) {
					const Item::CommandMesh *cm = static_cast<const Item::CommandMesh *>(c);
					if (cm->mesh_instance.is_valid()) {
						mesh_storage->mesh_instance_check_for_update(cm->mesh_instance);
						mesh_storage->mesh_instance_set_canvas_item_transform(cm->mesh_instance, canvas_transform_inverse * ci->final_transform);
						update_skeletons = true;
					}
				}
				c = c->next;
			}
		}

		if (ci->canvas_group_owner != nullptr) {
			if (canvas_group_owner == nullptr) {
				if (update_skeletons) {
					mesh_storage->update_mesh_instances();
					update_skeletons = false;
				}
				// Canvas group begins here, render until before this item
				_render_items(p_to_render_target, item_count, canvas_transform_inverse, p_light_list, r_sdf_used, false, r_render_info, material_screen_texture_mipmaps_cached || group_mipmaps);
				group_mipmaps = false;
				item_count = 0;

				if (ci->canvas_group_owner->canvas_group->mode != RSE::CANVAS_GROUP_MODE_TRANSPARENT) {
					Rect2i group_rect = ci->canvas_group_owner->global_rect_cache;
					texture_storage->render_target_copy_to_back_buffer(p_to_render_target, group_rect, false);
					if (ci->canvas_group_owner->canvas_group->mode == RSE::CANVAS_GROUP_MODE_CLIP_AND_DRAW) {
						ci->canvas_group_owner->use_canvas_group = false;
						_gather_item(ci->canvas_group_owner, item_count);
					}
				} else if (!backbuffer_cleared) {
					// A group with no material of its own is drawn by the default group shader, which reads exactly the group's
					// rectangle, so only that is cleared. A group with a material (a filter, a mask) or blurred mip levels may
					// read past it.
					const Item *owner = ci->canvas_group_owner;
					Rect2i group_rect;
					if (!owner->material.is_valid() && owner->material_owner == nullptr && !owner->canvas_group->blur_mipmaps && owner->global_rect_cache.has_area()) {
						group_rect = Rect2i(owner->global_rect_cache).grow(1); // whole pixels: a fractional edge is cleared too
					}
					texture_storage->render_target_clear_back_buffer(p_to_render_target, group_rect, Color(0, 0, 0, 0));
					backbuffer_cleared = true;
				}

				backbuffer_copy = false;
				canvas_group_owner = ci->canvas_group_owner; //continue until owner found
			}

			ci->canvas_group_owner = nullptr; //must be cleared
		}

		if (canvas_group_owner == nullptr && ci->canvas_group != nullptr && ci->canvas_group->mode != RSE::CANVAS_GROUP_MODE_CLIP_AND_DRAW) {
			skip_item = true;
		}

		if (ci == canvas_group_owner) {
			if (update_skeletons) {
				mesh_storage->update_mesh_instances();
				update_skeletons = false;
			}
			_render_items(p_to_render_target, item_count, canvas_transform_inverse, p_light_list, r_sdf_used, true, r_render_info, material_screen_texture_mipmaps_cached);
			item_count = 0;

			if (ci->canvas_group->blur_mipmaps) {
				texture_storage->render_target_gen_back_buffer_mipmaps(p_to_render_target, ci->global_rect_cache);
				group_mipmaps = true;
			}

			canvas_group_owner = nullptr;
			// Backbuffer is dirty now and needs to be re-cleared if another CanvasGroup needs it.
			backbuffer_cleared = false;

			// Tell the renderer to paint this as a canvas group
			ci->use_canvas_group = true;
		} else {
			ci->use_canvas_group = false;
		}

		if (backbuffer_copy) {
			if (update_skeletons) {
				mesh_storage->update_mesh_instances();
				update_skeletons = false;
			}
			//render anything pending, including clearing if no items

			_render_items(p_to_render_target, item_count, canvas_transform_inverse, p_light_list, r_sdf_used, false, r_render_info, material_screen_texture_mipmaps_cached || group_mipmaps);
			group_mipmaps = false;
			item_count = 0;

			texture_storage->render_target_copy_to_back_buffer(p_to_render_target, back_buffer_rect, backbuffer_gen_mipmaps);

			backbuffer_copy = false;
			material_screen_texture_cached = true; // After a backbuffer copy, screen texture makes no further copies of what it covers.
			screen_texture_full = back_buffer_rect == Rect2i();
			screen_texture_region = back_buffer_rect;
			material_screen_texture_mipmaps_cached = backbuffer_gen_mipmaps;
			backbuffer_gen_mipmaps = false;
		}

		if (backbuffer_gen_mipmaps) {
			texture_storage->render_target_gen_back_buffer_mipmaps(p_to_render_target, back_buffer_rect);

			backbuffer_gen_mipmaps = false;
			material_screen_texture_mipmaps_cached = true;
		}

		// just add all items for now
		if (skip_item) {
			skip_item = false;
		} else {
			_gather_item(ci, item_count);
		}

		if (!ci->next || item_count == MAX_RENDER_ITEMS - 1) {
			if (update_skeletons) {
				mesh_storage->update_mesh_instances();
				update_skeletons = false;
			}
			_render_items(p_to_render_target, item_count, canvas_transform_inverse, p_light_list, r_sdf_used, canvas_group_owner != nullptr, r_render_info, material_screen_texture_mipmaps_cached || group_mipmaps);
			if (canvas_group_owner == nullptr) {
				group_mipmaps = false;
			}
			//then reset
			item_count = 0;
		}

		ci = ci->next;
	}

	if (time_used) {
		RenderingServerDefault::redraw_request();
	}

	if (state.tiled_uploaded) {
		// An integer texture: not left where a later pass might sample another kind.
		glActiveTexture(GL_TEXTURE0 + GLES3::Config::get_singleton()->renderer_texture_unit_end - TILED_TEXTURE_UNIT);
		glBindTexture(GL_TEXTURE_2D, 0);
		glActiveTexture(GL_TEXTURE0);
	}

	if (gi_texture != 0) {
		// Not left where the next capture and trace write it.
		glActiveTexture(GL_TEXTURE0 + GLES3::Config::get_singleton()->renderer_texture_unit_end - GI_TEXTURE_UNIT);
		glBindTexture(GL_TEXTURE_2D, 0);
		glActiveTexture(GL_TEXTURE0);
	}

	state.lighting_2d.end(r_render_info);
	if (unlikely(OS::get_singleton()->is_stdout_verbose())) {
		_print_stats();
	}
	static const bool log_work = !OS::get_singleton()->get_environment("GODOT_CANVAS_WORK_LOG").is_empty();
	if (unlikely(log_work)) {
		print_line(vformat("Canvas (GLES3) work: frame=%d rt=%d items=%d recorded=%d batches=%d upload_bytes=%d replayed=%d hashed=%d", uint64_t(frame), p_to_render_target.get_id(), state.stats.items, state.stats.recorded_items, state.stats.batches, state.stats.upload_bytes, state.stats.replayed, state.stats.hashed));
	}

	// Clear out state used in 2D pass
	reset_canvas();
}

// Whether an item may be part of a run of canvas groups: nothing of it reads or copies the screen, and nothing of it needs
// the main loop's own handling.
bool RasterizerCanvasGLES3::_canvas_group_run_item_ok(const Item *p_item) const {
	if (p_item->copy_back_buffer || p_item->skeleton.is_valid() || p_item->vp_render || p_item->repeat_source || p_item->repeat_source_item) {
		return false;
	}
	const RID material = p_item->material_owner == nullptr ? p_item->material : p_item->material_owner->material;
	if (material.is_valid()) {
		// The owner of a group of a known sample reach (a filter of the HTML UI) reads the group's picture through its own
		// material: that is the group's part of the back buffer, not a copy of the screen.
		const bool reach_owner = p_item->canvas_group != nullptr && p_item->canvas_group->sample_reach >= 0.0f && p_item->material_owner == nullptr;
		const GLES3::CanvasMaterialData *md = static_cast<GLES3::CanvasMaterialData *>(GLES3::MaterialStorage::get_singleton()->material_get_data(material, RSE::SHADER_CANVAS_ITEM));
		if (md && md->shader_data->valid && ((md->shader_data->uses_screen_texture && !reach_owner) || md->shader_data->uses_sdf || md->shader_data->uses_time)) {
			return false;
		}
	}
	return true;
}

// The groups from p_first on that can share one pass into the back buffer and one pass on the target, as
// group_run_children (drawn into the back buffer), group_run_screen (the groups' pictures and the items between them, drawn on
// the target in the list's order), and the rectangles to clear (transparent groups) or copy from the target (clip-only groups)
// first. r_last is the last item taken. Returns the number of groups. A group joins when what it draws and reads meets no other
// group's; a clip-only one also when no item before it in the run draws where it copies, as the copy is made before them.
int RasterizerCanvasGLES3::_plan_canvas_group_run(Item *p_first, Item *&r_last) {
	static constexpr uint32_t MAX_RUN_GROUPS = 256; // bounds the rectangle tests of one run
	group_run_children.clear();
	group_run_screen.clear();
	group_run_clears.clear();
	group_run_copies.clear();
	group_run_owns.clear();
	group_run_reaches.clear();
	group_run_plain.clear();

	int groups = 0;
	uint32_t children_end = 0;
	uint32_t screen_end = 0;
	Item *owner = nullptr; // of the open group
	for (Item *c = p_first; c; c = c->next) {
		if (!_canvas_group_run_item_ok(c) || group_run_children.size() >= MAX_RENDER_ITEMS - 2 || group_run_screen.size() >= MAX_RENDER_ITEMS - 2) {
			break;
		}
		if (owner == nullptr) {
			Item *o = c->canvas_group_owner;
			if (o == nullptr) {
				if (c->canvas_group != nullptr) {
					break; // an owner outside its group: the main loop skips it
				}
				group_run_screen.push_back(c);
				// An item with a material may move its vertices, so where it draws is not known.
				group_run_plain.push_back(c->material.is_valid() || c->material_owner != nullptr ? Rect2i(-(1 << 29), -(1 << 29), 1 << 30, 1 << 30) : Rect2i(c->global_rect_cache).grow(2));
				continue;
			}
			const RendererCanvasRender::Item::CanvasGroup *group = o->canvas_group;
			if (groups >= int(MAX_RUN_GROUPS) || group == nullptr || group->blur_mipmaps || o->material_owner != nullptr || !o->global_rect_cache.has_area() || !_canvas_group_run_item_ok(o)) {
				break;
			}
			const bool clip = group->mode == RSE::CANVAS_GROUP_MODE_CLIP_ONLY;
			if (!clip && group->mode != RSE::CANVAS_GROUP_MODE_TRANSPARENT) {
				break; // clip and draw puts its owner on the target before the copy
			}
			if (o->material.is_valid() && (clip || group->sample_reach < 0.0f)) {
				break; // it may read anywhere
			}
			// What the group draws and reads: its rectangle without the clear margin, which holds nothing and which the
			// owner's own quad does not reach (a group with a material reads on, up to its sample reach, scaled to global units
			// and by the diagonal when turned). Neighbouring groups with only margins between them can then share their passes.
			const Rect2 picture = o->global_rect_cache.grow(-group->clear_margin);
			Rect2 read = picture;
			if (!clip && group->sample_reach > 0.0f) {
				const Transform2D &xf = o->final_transform;
				float scale = MAX(xf.columns[0].length(), xf.columns[1].length());
				if (Math::abs(xf.columns[0].y) > 1e-4f * scale || Math::abs(xf.columns[1].x) > 1e-4f * scale) {
					scale *= Math::SQRT2;
				}
				read = picture.grow(group->sample_reach * scale);
			}
			const Rect2i own = Rect2i(Point2i(picture.position.floor()), Size2i(picture.get_end().ceil() - picture.position.floor())).grow(1);
			const Rect2i reach = Rect2i(Point2i(read.position.floor()), Size2i(read.get_end().ceil() - read.position.floor())).grow(1);
			bool clash = false;
			for (uint32_t i = 0; i < group_run_owns.size() && !clash; i++) {
				clash = reach.grow(1).intersects(group_run_owns[i]) || own.grow(1).intersects(group_run_reaches[i]);
			}
			for (uint32_t i = 0; clip && i < group_run_plain.size() && !clash; i++) {
				clash = reach.intersects(group_run_plain[i]);
			}
			if (clash) {
				break;
			}
			owner = o;
			group_run_owns.push_back(own);
			group_run_reaches.push_back(reach);
		}
		if (c == owner) {
			group_run_screen.push_back(c);
			LocalVector<Rect2i> &fill = c->canvas_group->mode == RSE::CANVAS_GROUP_MODE_CLIP_ONLY ? group_run_copies : group_run_clears;
			fill.push_back(group_run_reaches[group_run_reaches.size() - 1]);
			owner = nullptr;
			groups++;
			r_last = c;
			children_end = group_run_children.size();
			screen_end = group_run_screen.size();
		} else {
			if ((c->canvas_group_owner != nullptr && c->canvas_group_owner != owner) || c->canvas_group != nullptr) {
				break; // a group inside the open one: the main loop draws this group on its own
			}
			group_run_children.push_back(c);
		}
	}
	// The run ends at its last finished group.
	group_run_children.resize(children_end);
	group_run_screen.resize(screen_end);
	return groups;
}

void RasterizerCanvasGLES3::_render_items(RID p_to_render_target, int p_item_count, const Transform2D &p_canvas_transform_inverse, Light *p_lights, bool &r_sdf_used, bool p_to_backbuffer, RenderingServerTypes::RenderInfo *r_render_info, bool p_backbuffer_has_mipmaps) {
	GLES3::MaterialStorage *material_storage = GLES3::MaterialStorage::get_singleton();

	canvas_begin(p_to_render_target, p_to_backbuffer, p_backbuffer_has_mipmaps);

	if (p_item_count <= 0) {
		// Nothing to draw, just call canvas_begin() to clear the render target and return.
		return;
	}

	// For the clip rects: a direct-to-screen viewport is drawn the right way up, at its place in the window.
	Point2i screen_origin;
	const bool upright = GLES3::TextureStorage::get_singleton()->render_target_get_screen_upright(p_to_render_target, screen_origin);
	const int target_height = GLES3::TextureStorage::get_singleton()->render_target_get_size(p_to_render_target).y;

	uint32_t index = 0;
	Item *current_clip = nullptr;
	GLES3::CanvasShaderData *shader_data_cache = nullptr;

	// Replay (task 917): with nothing but the items deciding what is recorded (no 2D lights, no GI), the batches of an
	// earlier frame serve as long as the items and their textures are as they were.
	static const bool replay_enabled = OS::get_singleton()->get_environment("GODOT_NO_CANVAS_REPLAY").is_empty();
	ReplaySlot *replay = nullptr;
	state.replay_capture = nullptr;
	bool replaying = false;
	const uint32_t first_instance = state.last_item_index;
	const uint32_t first_instance_buffer = state.current_instance_buffer_index;
	if (replay_enabled && p_lights == nullptr && !state.using_directional_lights && !state.gi_capture_pass && state.gi_texture == 0 && !debug_redraw && !state.instance_data_from_texture) {
		uint64_t key = hash_murmur3_one_64(p_to_render_target.get_id());
		key = hash_murmur3_one_64(uint64_t(uintptr_t(items[0])), key);
		key = hash_fmix32(hash_murmur3_one_32(p_to_backbuffer, key));
		replay = &replay_slots[key];
		replay->frame = state.instance_frame;
		// Looking costs about a tenth of recording, which a canvas that changes every frame pays for nothing. One found
		// changed several times with no replay in between is recorded without being looked at, for longer each time (up to
		// about a second), so a canvas that stops moving is replayed again that much later.
		if (state.instance_frame >= replay->sleep_until) {
			const uint64_t signature = _replay_signature(p_item_count, p_canvas_transform_inverse, p_to_backbuffer);
			state.stats.hashed += p_item_count;
			const bool same = replay->signature_valid && replay->signature == signature;
			const bool changed = replay->signature_valid && !same;
			replaying = same && replay->captured && _replay_textures_current(*replay);
			if (replaying) {
				replay->misses = 0;
			} else {
				_replay_release(*replay);
				if (!same) {
					replay->never = false;
				} else if (!replay->never) {
					state.replay_capture = replay;
				}
			}
			replay->signature = signature;
			replay->signature_valid = true;
			if (changed) {
				replay->misses = MIN(replay->misses + 1, REPLAY_MISSES_MAX);
				if (replay->misses >= REPLAY_MISSES_BEFORE_SLEEP) {
					replay->sleep_until = state.instance_frame + (uint64_t(1) << (replay->misses - REPLAY_MISSES_BEFORE_SLEEP + 2));
					// What it was is not compared with what it will be: a canvas that goes back and forth would seem unchanged.
					replay->signature_valid = false;
				}
			}
		}
	}

	// Record Batches.
	// First item always forms its own batch.
	bool batch_broken = false;
	_new_batch(batch_broken);

	// Override the start position and index as we want to start from where we finished off last time.
	state.canvas_instance_batches[state.current_batch_index].start = state.last_item_index;
	index = 0;

	const int record_count = replaying ? 0 : p_item_count;
	state.stats.items += p_item_count;
	state.stats.recorded_items += record_count;
	for (int i = 0; i < record_count; i++) {
		Item *ci = items[i];

		if (ci->final_clip_owner != state.canvas_instance_batches[state.current_batch_index].clip) {
			_new_batch(batch_broken);
			state.canvas_instance_batches[state.current_batch_index].clip = ci->final_clip_owner;
			current_clip = ci->final_clip_owner;
		}

		RID material = ci->material_owner == nullptr ? ci->material : ci->material_owner->material;
		if (ci->use_canvas_group) {
			if (material.is_valid()) {
				// A material whose program did not link shows the group without it: the group's own shader, as if it had none.
				const GLES3::CanvasMaterialData *group_data = static_cast<GLES3::CanvasMaterialData *>(material_storage->material_get_data(material, RSE::SHADER_CANVAS_ITEM));
				if (group_data && group_data->shader_data->link_failed) {
					material = RID();
				}
			}
			if (ci->canvas_group->mode == RSE::CANVAS_GROUP_MODE_CLIP_AND_DRAW) {
				material = default_clip_children_material;
			} else {
				if (material.is_null()) {
					if (ci->canvas_group->mode == RSE::CANVAS_GROUP_MODE_CLIP_ONLY) {
						material = default_clip_children_material;
					} else {
						material = default_canvas_group_material;
					}
				}
			}
		}

		if (material != state.canvas_instance_batches[state.current_batch_index].material) {
			_new_batch(batch_broken);

			GLES3::CanvasMaterialData *material_data = nullptr;
			if (material.is_valid()) {
				material_data = static_cast<GLES3::CanvasMaterialData *>(material_storage->material_get_data(material, RSE::SHADER_CANVAS_ITEM));
			}
			if (material_data && material_data->shader_data->link_failed) {
				material_data = nullptr; // Drawn without the material.
			}
			shader_data_cache = nullptr;
			if (material_data) {
				if (material_data->shader_data->version.is_valid() && material_data->shader_data->valid) {
					shader_data_cache = material_data->shader_data;
				}
			}

			state.canvas_instance_batches[state.current_batch_index].material = material;
			state.canvas_instance_batches[state.current_batch_index].material_data = material_data;
			if (shader_data_cache) {
				state.canvas_instance_batches[state.current_batch_index].vertex_input_mask = shader_data_cache->vertex_input_mask;
			}
		}

		GLES3::CanvasShaderData::BlendMode blend_mode = shader_data_cache ? shader_data_cache->blend_mode : GLES3::CanvasShaderData::BLEND_MODE_MIX;

		if (!ci->repeat_size.x && !ci->repeat_size.y) {
			_record_item_commands(ci, p_to_render_target, p_canvas_transform_inverse, current_clip, blend_mode, p_lights, index, batch_broken, r_sdf_used, Point2());
		} else {
			Point2 start_pos = ci->repeat_size * -(ci->repeat_times / 2);
			Point2 offset;

			int repeat_times_x = ci->repeat_size.x ? ci->repeat_times : 0;
			int repeat_times_y = ci->repeat_size.y ? ci->repeat_times : 0;
			for (int ry = 0; ry <= repeat_times_y; ry++) {
				offset.y = start_pos.y + ry * ci->repeat_size.y;
				for (int rx = 0; rx <= repeat_times_x; rx++) {
					offset.x = start_pos.x + rx * ci->repeat_size.x;
					_record_item_commands(ci, p_to_render_target, p_canvas_transform_inverse, current_clip, blend_mode, p_lights, index, batch_broken, r_sdf_used, offset);
				}
			}
		}
	}

	if (replaying) {
		state.canvas_instance_batches = replay->batches;
		state.current_batch_index = state.canvas_instance_batches.size() - 1;
		state.polygon_draw_data = replay->polygon_draw_data; // Drawing changes it.
		state.mesh_draw_data = replay->mesh_draw_data;
		state.batch_textures = replay->batch_textures;
		state.batch_texpixel_sizes = replay->batch_texpixel_sizes;
		state.batch_slots = replay->batch_slots;
		state.replay_instance_buffer = replay->instance_buffer;
		state.stats.replayed++;
	} else if (state.current_batch_index == 0 && state.canvas_instance_batches[0].instance_count == 0) {
		// Nothing to render, just return.
		state.replay_capture = nullptr;
		return;
	} else {
		state.stats.batches += state.current_batch_index + 1;
	}

	// Copy over all data needed for rendering.
	bool upload_buffer = true;
	if (state.instance_data_from_texture) {
		_upload_instance_texture(index);
		upload_buffer = false;
		for (uint32_t i = 0; i <= state.current_batch_index; i++) {
			const Item::Command::Type type = state.canvas_instance_batches[i].command_type;
			upload_buffer = upload_buffer || type == Item::Command::TYPE_MESH || type == Item::Command::TYPE_MULTIMESH || type == Item::Command::TYPE_PARTICLES;
		}
	}
	if (upload_buffer && !replaying) {
		_upload_instances(index);
	}

	glDisable(GL_SCISSOR_TEST);
	current_clip = nullptr;

	GLES3::CanvasShaderData::BlendMode last_blend_mode = GLES3::CanvasShaderData::BLEND_MODE_MIX;
	Color last_blend_color;

	state.polygon_run_array = data.polygon_run_array;
	if (replaying) {
		if (replay->run_array != 0) {
			state.polygon_run_array = replay->run_array;
		}
	} else {
		_upload_polygon_runs();
	}
	if (state.replay_capture) {
		// Kept only if all of the instances are still here: a buffer that filled up took the first of them along.
		if (state.current_instance_buffer_index == first_instance_buffer) {
			_replay_keep(*replay, p_item_count, index, first_instance);
		} else {
			replay->never = true;
		}
		state.replay_capture = nullptr;
	}

	state.current_tex = RID();
	state.default_maps_bound = 0;
	// The material whose uniform block and textures are bound: batches of one material in a row bind them once.
	const GLES3::CanvasMaterialData *bound_material = nullptr;

	uint64_t base_specialization = GLES3::Config::get_singleton()->shadow_atlas_2d_float ? 0 : (uint64_t)CanvasShaderGLES3::USE_RGBA_SHADOWS;
	if (state.linear_colors) {
		base_specialization |= (uint64_t)CanvasShaderGLES3::USE_LINEAR_COLORS;
	}
	if (state.gi_capture_pass) {
		base_specialization |= (uint64_t)CanvasShaderGLES3::USE_GI_CAPTURE; // 2D global illumination (board task 919)
	} else {
		if (is_ambient_occlusion_active()) {
			base_specialization |= (uint64_t)CanvasShaderGLES3::USE_AMBIENT_OCCLUSION; // LightingEnvironment2D (board task 543)
		}
		if (state.gi_texture != 0) {
			base_specialization |= (uint64_t)CanvasShaderGLES3::USE_GI;
		}
	}

	for (uint32_t i = 0; i <= state.current_batch_index; i++) {
		// Skipping when there is no instances.
		if (state.canvas_instance_batches[i].instance_count == 0) {
			continue;
		}

		//setup clip
		if (current_clip != state.canvas_instance_batches[i].clip) {
			current_clip = state.canvas_instance_batches[i].clip;
			if (current_clip) {
				glEnable(GL_SCISSOR_TEST);
				const Rect2 &clip_rect = current_clip->final_clip_rect;
				const int clip_y = upright ? screen_origin.y + target_height - int(clip_rect.get_end().y) : int(clip_rect.position.y);
				glScissor(screen_origin.x + int(clip_rect.position.x), clip_y, clip_rect.size.x, clip_rect.size.y);
			} else {
				glDisable(GL_SCISSOR_TEST);
			}
		}

		GLES3::CanvasMaterialData *material_data = state.canvas_instance_batches[i].material_data;
		CanvasShaderGLES3::ShaderVariant variant = CanvasShaderGLES3::MODE_DEFAULT;
		uint64_t specialization = state.canvas_instance_batches[i].specialization;
		specialization |= base_specialization;
		RID shader_version = data.canvas_shader_default_version;

		if (material_data) {
			if (material_data->shader_data->version.is_valid() && material_data->shader_data->valid) {
				// Bind uniform buffer and textures
				if (material_data != bound_material) {
					material_data->bind_uniforms();
					if (state.linear_colors) {
						material_data->bind_linear_colors();
					}
					bound_material = material_data;
					state.stats.material_binds++;
				}
				shader_version = material_data->shader_data->version;
			}
		}

		const Item::Command::Type batch_type = state.canvas_instance_batches[i].command_type;
		const bool from_texture = state.instance_data_from_texture && (batch_type == Item::Command::TYPE_RECT || batch_type == Item::Command::TYPE_NINEPATCH || batch_type == Item::Command::TYPE_PRIMITIVE);
		if (from_texture) {
			specialization |= CanvasShaderGLES3::USE_INSTANCE_TEXTURE;
		}

		// A program that is still compiling: a finished one for the same vertex format and no more features stands in.
		const ShaderGLES3::Fallback fallback = {
			CanvasShaderGLES3::USE_NINEPATCH | CanvasShaderGLES3::USE_PRIMITIVE | CanvasShaderGLES3::USE_ATTRIBUTES | CanvasShaderGLES3::USE_INSTANCING | CanvasShaderGLES3::USE_PARTICLE_TRAILS | CanvasShaderGLES3::USE_RGBA_SHADOWS | CanvasShaderGLES3::USE_INSTANCE_TEXTURE | CanvasShaderGLES3::USE_LINEAR_COLORS | CanvasShaderGLES3::USE_GI_CAPTURE | CanvasShaderGLES3::USE_MULTI_TEXTURE,
			CanvasShaderGLES3::USE_AMBIENT_OCCLUSION | CanvasShaderGLES3::USE_CONTACT_SHADOWS | CanvasShaderGLES3::USE_TILED_LIGHTS | CanvasShaderGLES3::USE_GI,
			CanvasShaderGLES3::DISABLE_LIGHTING,
		};
		const uint64_t wanted_specialization = specialization;
		bool success = material_storage->shaders.canvas_shader.version_bind_or_hold(shader_version, variant, specialization, &fallback);
		// The program for several textures is not there yet (or never will be): the batch is drawn with the one for a single
		// texture, a draw for each run of instances of one texture.
		bool split_textures = false;
		if (!success && (wanted_specialization & CanvasShaderGLES3::USE_MULTI_TEXTURE)) {
			specialization = wanted_specialization & ~uint64_t(CanvasShaderGLES3::USE_MULTI_TEXTURE);
			success = material_storage->shaders.canvas_shader.version_bind_or_hold(shader_version, variant, specialization, &fallback);
			split_textures = true;
		}
		if (!success) {
			// Not one still compiling but one that will never link: from the next frame its items are drawn without the material,
			// rather than not at all.
			if (material_data && shader_version == material_data->shader_data->version && material_storage->shaders.canvas_shader.version_has_failed(shader_version, variant, specialization)) {
				material_data->shader_data->link_failed = true;
				RenderingServerDefault::redraw_request();
			}
			continue;
		}

		// Bind per-batch uniforms.
		material_storage->shaders.canvas_shader.version_set_uniform(CanvasShaderGLES3::BATCH_FLAGS, state.canvas_instance_batches[i].flags, shader_version, variant, specialization);
		material_storage->shaders.canvas_shader.version_set_uniform(CanvasShaderGLES3::SPECULAR_SHININESS_IN, state.canvas_instance_batches[i].specular_shininess, shader_version, variant, specialization);
		material_storage->shaders.canvas_shader.version_set_uniform(CanvasShaderGLES3::EMISSION_ENERGY_IN, state.canvas_instance_batches[i].emission_energy, shader_version, variant, specialization);
		if (state.linear_colors) {
			const uint32_t source_color_mask = material_data && shader_version == material_data->shader_data->version ? material_data->source_color_mask : 0;
			material_storage->shaders.canvas_shader.version_set_uniform(CanvasShaderGLES3::SOURCE_COLOR_MASK, source_color_mask, shader_version, variant, specialization);
		}

		GLES3::CanvasShaderData::BlendMode blend_mode = state.canvas_instance_batches[i].blend_mode;
		Color blend_color = state.canvas_instance_batches[i].blend_color;

		if (state.gi_capture_pass) {
			// The GI capture holds premultiplied radiance and opacity: emitters (alpha 0) add, occluders cover.
			glEnable(GL_BLEND);
			glBlendEquation(GL_FUNC_ADD);
			glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
		} else if (last_blend_mode != blend_mode || last_blend_color != blend_color) {
			if (last_blend_mode == GLES3::CanvasShaderData::BLEND_MODE_DISABLED) {
				// re-enable it
				glEnable(GL_BLEND);
			} else if (blend_mode == GLES3::CanvasShaderData::BLEND_MODE_DISABLED) {
				// disable it
				glDisable(GL_BLEND);
			}

			switch (blend_mode) {
				case GLES3::CanvasShaderData::BLEND_MODE_DISABLED: {
					// Nothing to do here.
				} break;
				case GLES3::CanvasShaderData::BLEND_MODE_LCD: {
					glBlendEquation(GL_FUNC_ADD);
					if (state.transparent_render_target) {
						glBlendFuncSeparate(GL_CONSTANT_COLOR, GL_ONE_MINUS_SRC_COLOR, GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
					} else {
						glBlendFuncSeparate(GL_CONSTANT_COLOR, GL_ONE_MINUS_SRC_COLOR, GL_ZERO, GL_ONE);
					}
					glBlendColor(blend_color.r, blend_color.g, blend_color.b, blend_color.a);

				} break;
				case GLES3::CanvasShaderData::BLEND_MODE_MIX: {
					glBlendEquation(GL_FUNC_ADD);
					if (state.transparent_render_target) {
						glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
					} else {
						glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ZERO, GL_ONE);
					}

				} break;
				case GLES3::CanvasShaderData::BLEND_MODE_ADD: {
					glBlendEquation(GL_FUNC_ADD);
					if (state.transparent_render_target) {
						glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE, GL_SRC_ALPHA, GL_ONE);
					} else {
						glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE, GL_ZERO, GL_ONE);
					}

				} break;
				case GLES3::CanvasShaderData::BLEND_MODE_SUB: {
					glBlendEquation(GL_FUNC_REVERSE_SUBTRACT);
					if (state.transparent_render_target) {
						glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE, GL_SRC_ALPHA, GL_ONE);
					} else {
						glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE, GL_ZERO, GL_ONE);
					}
				} break;
				case GLES3::CanvasShaderData::BLEND_MODE_MUL: {
					glBlendEquation(GL_FUNC_ADD);
					if (state.transparent_render_target) {
						glBlendFuncSeparate(GL_DST_COLOR, GL_ZERO, GL_DST_ALPHA, GL_ZERO);
					} else {
						glBlendFuncSeparate(GL_DST_COLOR, GL_ZERO, GL_ZERO, GL_ONE);
					}

				} break;
				case GLES3::CanvasShaderData::BLEND_MODE_PMALPHA: {
					glBlendEquation(GL_FUNC_ADD);
					if (state.transparent_render_target) {
						glBlendFuncSeparate(GL_ONE, GL_ONE_MINUS_SRC_ALPHA, GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
					} else {
						glBlendFuncSeparate(GL_ONE, GL_ONE_MINUS_SRC_ALPHA, GL_ZERO, GL_ONE);
					}

				} break;
			}
			last_blend_mode = blend_mode;
			last_blend_color = blend_color;
		}

		if (specialization & CanvasShaderGLES3::USE_TILED_LIGHTS) {
			glActiveTexture(GL_TEXTURE0 + GLES3::Config::get_singleton()->renderer_texture_unit_end - TILED_TEXTURE_UNIT);
			glBindTexture(GL_TEXTURE_2D, state.tiled_texture);
		}

		int polygon_data_f = -1;
		int polygon_data_u = -1;
		if (specialization & CanvasShaderGLES3::USE_POLYGON_UNIFORMS) { // Polygons and meshes.
			polygon_data_f = material_storage->shaders.canvas_shader.version_get_uniform(CanvasShaderGLES3::POLYGON_DATA_F, shader_version, variant, specialization);
			polygon_data_u = material_storage->shaders.canvas_shader.version_get_uniform(CanvasShaderGLES3::POLYGON_DATA_U, shader_version, variant, specialization);
		}

		if (specialization & CanvasShaderGLES3::USE_PARTICLE_TRAILS) {
			// The trail mesh's vertex shader blends the particle's segments, which are in a texture.
			const Item::CommandParticles *pt = static_cast<const Item::CommandParticles *>(state.canvas_instance_batches[i].command);
			GLuint trail_texture = 0;
			uint32_t trail_amount = 0;
			uint32_t trail_per_row = 0;
			if (GLES3::ParticlesStorage::get_singleton()->particles_get_trail_data(pt->particles, trail_texture, trail_amount, trail_per_row)) {
				glActiveTexture(GL_TEXTURE0 + GLES3::Config::get_singleton()->renderer_texture_unit_end - 14);
				glBindTexture(GL_TEXTURE_2D, trail_texture);
				material_storage->shaders.canvas_shader.version_set_uniform(CanvasShaderGLES3::PARTICLE_TRAIL_PER_ROW, trail_per_row, shader_version, variant, specialization);
			}
			material_storage->shaders.canvas_shader.version_set_uniform(CanvasShaderGLES3::PARTICLE_TRAIL_AMOUNT, trail_amount, shader_version, variant, specialization);
		}

		if (specialization & CanvasShaderGLES3::USE_MULTI_TEXTURE) {
			bound_material = nullptr; // Its textures' units are about to hold the batch's.
		}

		if (from_texture) {
			glUniform1i(material_storage->shaders.canvas_shader.version_get_uniform(CanvasShaderGLES3::INSTANCE_DATA_START, shader_version, variant, specialization), state.canvas_instance_batches[i].start);
			glActiveTexture(GL_TEXTURE0 + GLES3::Config::get_singleton()->renderer_texture_unit_end - 10);
			glBindTexture(GL_TEXTURE_2D, state.canvas_instance_data_buffers[state.current_data_buffer_index].instance_buffers[state.canvas_instance_batches[i].instance_buffer_index].texture);
		}

		_render_batch(p_lights, i, polygon_data_f, polygon_data_u, split_textures, r_render_info);
	}

	state.replay_instance_buffer = 0;
	glBindVertexArray(0); // A polygon batch leaves its own bound.
	glDisable(GL_SCISSOR_TEST);
	state.current_batch_index = 0;
	state.canvas_instance_batches.clear();
	state.polygon_draw_data.clear();
	state.mesh_draw_data.clear();
	state.polygon_commands.clear();
	state.batch_textures.clear();
	state.batch_texpixel_sizes.clear();
	state.batch_slots.clear();
	state.last_item_index += index;
}

void RasterizerCanvasGLES3::_record_item_commands(const Item *p_item, RID p_render_target, const Transform2D &p_canvas_transform_inverse, Item *&current_clip, GLES3::CanvasShaderData::BlendMode p_blend_mode, Light *p_lights, uint32_t &r_index, bool &r_batch_broken, bool &r_sdf_used, const Point2 &p_repeat_offset) {
	RSE::CanvasItemTextureFilter texture_filter = p_item->texture_filter == RSE::CANVAS_ITEM_TEXTURE_FILTER_DEFAULT ? state.default_filter : p_item->texture_filter;
	const uint64_t specialization_command_mask = ~(CanvasShaderGLES3::USE_NINEPATCH | CanvasShaderGLES3::USE_PRIMITIVE | CanvasShaderGLES3::USE_ATTRIBUTES | CanvasShaderGLES3::USE_POLYGON_UNIFORMS | CanvasShaderGLES3::USE_INSTANCING | CanvasShaderGLES3::USE_PARTICLE_TRAILS);

	if (texture_filter != state.canvas_instance_batches[state.current_batch_index].filter) {
		_new_batch(r_batch_broken);

		state.canvas_instance_batches[state.current_batch_index].filter = texture_filter;
	}

	Transform2D base_transform = p_item->final_transform;
	if (p_item->repeat_source_item && (p_repeat_offset.x || p_repeat_offset.y)) {
		base_transform.columns[2] += p_item->repeat_source_item->final_transform.basis_xform(p_repeat_offset);
	}
	base_transform = p_canvas_transform_inverse * base_transform;

	Transform2D draw_transform; // Used by transform command

	Color base_color = p_item->final_modulate;
	uint32_t base_flags = 0;
	Size2 texpixel_size;

	bool reclip = false;

	bool skipping = false;

	// TODO: consider making lights a per-batch property and then baking light operations in the shader for better performance.
	uint32_t lights[4] = { 0, 0, 0, 0 };

	uint16_t light_count = 0;
	uint16_t shadow_mask = 0;

	{
		// The lights this item answers to: the first 15 that reach it, or the 15 that matter most when more do (task 538).
		uint8_t light_index[CanvasLighting2D::MAX_ITEM_LIGHTS];
		uint32_t candidates = 0;
		light_count = CanvasLighting2D::select_item_lights(p_item, p_lights, state.lighting_2d.settings.light_selection, data.max_lights_per_item - 1, light_index, shadow_mask, candidates, &state.light_grid);
		// More lights reach the item than it can hold: with tiled lights it takes them from the screen tiles instead, unless its
		// material leaves no texture unit for the lists (or lets no light touch it).
		state.item_tiled = false;
		if (candidates > light_count) {
			const GLES3::CanvasMaterialData *material_data = state.canvas_instance_batches[state.current_batch_index].material_data;
			const bool can_tile = !material_data || !material_data->shader_data->valid ||
					(!material_data->shader_data->unshaded && material_data->shader_data->sampled_units + TILED_RENDERER_UNITS + int(state.gi_texture != 0 && !state.gi_capture_pass) <= GLES3::Config::get_singleton()->texture_sample_budget);
			state.item_tiled = state.lighting_2d.settings.tiled_lights && can_tile;
			if (state.item_tiled) {
				if (!state.tiled_uploaded) {
					_upload_tiled_lights(p_lights, GLES3::TextureStorage::get_singleton()->render_target_get_size(p_render_target));
				}
				state.tiled_items++;
				light_count = 0; // The shader takes the tile's.
				shadow_mask = 0;
			} else {
				state.lighting_2d.note_dropped(p_item, candidates, light_count);
			}
		}
		for (uint32_t i = 0; i < light_count; i++) {
			lights[i >> 2] |= uint32_t(light_index[i]) << ((i & 3) * 8);
		}

		if (state.item_tiled) {
			lights[1] = uint32_t(p_item->light_mask);
			lights[2] = uint32_t(p_item->z_final);
			base_flags |= INSTANCE_FLAGS_TILED;
		}
		lights[3] |= state.lighting_2d.directional_exclude_bits(p_item);
		base_flags |= light_count << INSTANCE_FLAGS_LIGHT_COUNT_SHIFT;
		base_flags |= shadow_mask << INSTANCE_FLAGS_SHADOW_MASKED_SHIFT;

		state.item_contact_shadows = state.item_tiled && state.using_contact_shadows; // Which ones reach it is per pixel.
		for (uint32_t i = 0; state.using_contact_shadows && i < light_count; i++) {
			if ((shadow_mask & (1 << i)) && (state.contact_shadow_lights[light_index[i] >> 5] & (1u << (light_index[i] & 31)))) {
				state.item_contact_shadows = true;
				break;
			}
		}
	}

	// 2D global illumination (board task 919).
	if (state.gi_capture_pass) {
		if (!p_item->beam_light) {
			// No light is drawn on the items in the capture: the light count's bits say what the item does in GI, and lights[1] is
			// its emission energy.
			base_flags |= uint32_t(p_item->gi_mode) & 3u;
			base_flags |= p_item->gi_emit_color ? uint32_t(INSTANCE_FLAGS_GI_EMIT_COLOR) : 0u;
		} else {
			// A light's own capture item: an emitter that sends its color (the shader sets the light count to 1).
			base_flags &= ~uint32_t(15u);
			base_flags |= uint32_t(RSE::CANVAS_ITEM_GI_MODE_EMITTER) | uint32_t(INSTANCE_FLAGS_GI_EMIT_COLOR);
		}
		memcpy(&lights[1], &p_item->gi_emission_energy, sizeof(uint32_t));
	} else if (state.gi_texture != 0 && (p_item->light_mask & state.gi_item_mask)) {
		base_flags |= INSTANCE_FLAGS_GI;
	}

	bool lights_disabled = light_count == 0 && !state.item_tiled && !state.using_directional_lights;

	if (lights_disabled != bool(state.canvas_instance_batches[state.current_batch_index].specialization & CanvasShaderGLES3::DISABLE_LIGHTING)) {
		_new_batch(r_batch_broken);
		state.canvas_instance_batches[state.current_batch_index].specialization ^= CanvasShaderGLES3::DISABLE_LIGHTING;
	}

	const RSE::CanvasItemTextureRepeat base_texture_repeat = p_item->texture_repeat == RSE::CANVAS_ITEM_TEXTURE_REPEAT_DEFAULT ? state.default_repeat : p_item->texture_repeat;
	const Item::Command *c = p_item->commands;
	while (c) {
		if (skipping && c->type != Item::Command::TYPE_ANIMATION_SLICE) {
			c = c->next;
			continue;
		}

		if (c->type != Item::Command::TYPE_MESH) {
			// For Meshes, this gets updated below.
			_update_transform_2d_to_mat2x3(base_transform * draw_transform, state.instance_data_array[r_index].world);
		}

		// Zero out most fields.
		for (int i = 0; i < 4; i++) {
			state.instance_data_array[r_index].modulation[i] = 0.0;
			state.instance_data_array[r_index].ninepatch_margins[i] = 0.0;
			state.instance_data_array[r_index].src_rect[i] = 0.0;
			state.instance_data_array[r_index].dst_rect[i] = 0.0;
			state.instance_data_array[r_index].lights[i] = uint32_t(0);
		}
		state.instance_data_array[r_index].color_texture_pixel_size[0] = 0.0;
		state.instance_data_array[r_index].color_texture_pixel_size[1] = 0.0;

		state.instance_data_array[r_index].lights[0] = lights[0];
		state.instance_data_array[r_index].lights[1] = lights[1];
		state.instance_data_array[r_index].lights[2] = lights[2];
		state.instance_data_array[r_index].lights[3] = lights[3];

		state.instance_data_array[r_index].flags = base_flags;
		state.instance_data_array[r_index].instance_uniforms_ofs = p_item->instance_allocated_shader_uniforms_offset;

		// Only LCD text blends with a constant colour. Every other command keeps it white, so that items which differ only
		// in modulation, which is per instance, share a batch.
		Color blend_color = Color(1, 1, 1, 1);
		GLES3::CanvasShaderData::BlendMode blend_mode = p_blend_mode;
		RSE::CanvasItemTextureRepeat texture_repeat = base_texture_repeat;
		if (c->type == Item::Command::TYPE_RECT) {
			const Item::CommandRect *rect = static_cast<const Item::CommandRect *>(c);
			if (rect->flags & CANVAS_RECT_LCD) {
				blend_mode = GLES3::CanvasShaderData::BLEND_MODE_LCD;
				blend_color = _canvas_color(rect->modulate * base_color);
			}

			if (rect->flags & CANVAS_RECT_TILE) {
				texture_repeat = RSE::CanvasItemTextureRepeat::CANVAS_ITEM_TEXTURE_REPEAT_ENABLED;
			}
		}
		if (texture_repeat != state.canvas_instance_batches[state.current_batch_index].repeat) {
			_new_batch(r_batch_broken);
			state.canvas_instance_batches[state.current_batch_index].repeat = texture_repeat;
		}

		if (blend_mode != state.canvas_instance_batches[state.current_batch_index].blend_mode || blend_color != state.canvas_instance_batches[state.current_batch_index].blend_color) {
			_new_batch(r_batch_broken);
			state.canvas_instance_batches[state.current_batch_index].blend_mode = blend_mode;
			state.canvas_instance_batches[state.current_batch_index].blend_color = blend_color;
		}

		switch (c->type) {
			case Item::Command::TYPE_RECT: {
				const Item::CommandRect *rect = static_cast<const Item::CommandRect *>(c);
				// The default material's rects share a batch across textures (board task 916). Not MSDF or LCD text, whose
				// shader reads the first one.
				int slot = 0;
				bool joined = false;
				{
					Batch &batch = state.canvas_instance_batches[state.current_batch_index];
					if (rect->texture != batch.tex && batch.command_type == Item::Command::TYPE_RECT && batch.instance_count > 0 && !batch.material_data && !(rect->flags & (CANVAS_RECT_MSDF | CANVAS_RECT_LCD))) {
						slot = _join_batch_texture(batch, rect->texture);
						joined = slot >= 0;
						slot = MAX(slot, 0);
					}
				}

				if (!joined && (rect->texture != state.canvas_instance_batches[state.current_batch_index].tex || state.canvas_instance_batches[state.current_batch_index].command_type != Item::Command::TYPE_RECT)) {
					_new_batch(r_batch_broken);
					state.canvas_instance_batches[state.current_batch_index].tex = rect->texture;
					state.canvas_instance_batches[state.current_batch_index].command_type = Item::Command::TYPE_RECT;
					state.canvas_instance_batches[state.current_batch_index].command = c;
					state.canvas_instance_batches[state.current_batch_index].specialization &= specialization_command_mask;
					state.canvas_instance_batches[state.current_batch_index].flags = 0;
					state.canvas_instance_batches[state.current_batch_index].texture_prepared = false; // The flags it set are gone.
				}

				if (state.canvas_instance_batches[state.current_batch_index].texture_count > 0) {
					texpixel_size = state.batch_texpixel_sizes[state.canvas_instance_batches[state.current_batch_index].textures_start + slot];
					state.instance_data_array[r_index].color_texture_pixel_size[0] = texpixel_size.x;
					state.instance_data_array[r_index].color_texture_pixel_size[1] = texpixel_size.y;
					state.batch_slots.push_back(slot);
				} else {
					_prepare_canvas_texture(rect->texture, state.canvas_instance_batches[state.current_batch_index].filter, state.canvas_instance_batches[state.current_batch_index].repeat, r_index, texpixel_size);
				}
				if (!state.canvas_instance_batches[state.current_batch_index].material_data) {
					state.instance_data_array[r_index].instance_uniforms_ofs = slot; // For `USE_MULTI_TEXTURE`.
				}

				Rect2 src_rect;
				Rect2 dst_rect;

				if (rect->texture != RID()) {
					src_rect = (rect->flags & CANVAS_RECT_REGION) ? Rect2(rect->source.position * texpixel_size, rect->source.size * texpixel_size) : Rect2(0, 0, 1, 1);
					dst_rect = Rect2(rect->rect.position, rect->rect.size);

					if (dst_rect.size.width < 0) {
						dst_rect.position.x += dst_rect.size.width;
						dst_rect.size.width *= -1;
					}
					if (dst_rect.size.height < 0) {
						dst_rect.position.y += dst_rect.size.height;
						dst_rect.size.height *= -1;
					}

					if (rect->flags & CANVAS_RECT_FLIP_H) {
						src_rect.size.x *= -1;
					}

					if (rect->flags & CANVAS_RECT_FLIP_V) {
						src_rect.size.y *= -1;
					}

					if (rect->flags & CANVAS_RECT_TRANSPOSE) {
						state.instance_data_array[r_index].flags |= INSTANCE_FLAGS_TRANSPOSE_RECT;
					}

					if (rect->flags & CANVAS_RECT_CLIP_UV) {
						state.instance_data_array[r_index].flags |= INSTANCE_FLAGS_CLIP_RECT_UV;
					}

				} else {
					dst_rect = Rect2(rect->rect.position, rect->rect.size);

					if (dst_rect.size.width < 0) {
						dst_rect.position.x += dst_rect.size.width;
						dst_rect.size.width *= -1;
					}
					if (dst_rect.size.height < 0) {
						dst_rect.position.y += dst_rect.size.height;
						dst_rect.size.height *= -1;
					}

					src_rect = Rect2(0, 0, 1, 1);
				}

				if (rect->flags & CANVAS_RECT_MSDF) {
					state.instance_data_array[r_index].flags |= INSTANCE_FLAGS_USE_MSDF;
					state.instance_data_array[r_index].msdf[0] = rect->px_range; // Pixel range.
					state.instance_data_array[r_index].msdf[1] = rect->outline; // Outline size.
					state.instance_data_array[r_index].msdf[2] = 0.f; // Reserved.
					state.instance_data_array[r_index].msdf[3] = 0.f; // Reserved.
				} else if (rect->flags & CANVAS_RECT_LCD) {
					state.instance_data_array[r_index].flags |= INSTANCE_FLAGS_USE_LCD;
				}

				const Color modulated = _canvas_color(rect->modulate * base_color);
				state.instance_data_array[r_index].modulation[0] = modulated.r;
				state.instance_data_array[r_index].modulation[1] = modulated.g;
				state.instance_data_array[r_index].modulation[2] = modulated.b;
				state.instance_data_array[r_index].modulation[3] = modulated.a;

				state.instance_data_array[r_index].src_rect[0] = src_rect.position.x;
				state.instance_data_array[r_index].src_rect[1] = src_rect.position.y;
				state.instance_data_array[r_index].src_rect[2] = src_rect.size.width;
				state.instance_data_array[r_index].src_rect[3] = src_rect.size.height;

				state.instance_data_array[r_index].dst_rect[0] = dst_rect.position.x;
				state.instance_data_array[r_index].dst_rect[1] = dst_rect.position.y;
				state.instance_data_array[r_index].dst_rect[2] = dst_rect.size.width;
				state.instance_data_array[r_index].dst_rect[3] = dst_rect.size.height;

				_add_to_batch(r_index, r_batch_broken);
			} break;

			case Item::Command::TYPE_NINEPATCH: {
				const Item::CommandNinePatch *np = static_cast<const Item::CommandNinePatch *>(c);

				if (np->texture != state.canvas_instance_batches[state.current_batch_index].tex || state.canvas_instance_batches[state.current_batch_index].command_type != Item::Command::TYPE_NINEPATCH) {
					_new_batch(r_batch_broken);
					state.canvas_instance_batches[state.current_batch_index].tex = np->texture;
					state.canvas_instance_batches[state.current_batch_index].command_type = Item::Command::TYPE_NINEPATCH;
					state.canvas_instance_batches[state.current_batch_index].command = c;
					state.canvas_instance_batches[state.current_batch_index].specialization &= specialization_command_mask;
					state.canvas_instance_batches[state.current_batch_index].specialization |= CanvasShaderGLES3::USE_NINEPATCH;
					state.canvas_instance_batches[state.current_batch_index].flags = 0;
					state.canvas_instance_batches[state.current_batch_index].texture_prepared = false; // The flags it set are gone.
				}

				_prepare_canvas_texture(np->texture, state.canvas_instance_batches[state.current_batch_index].filter, state.canvas_instance_batches[state.current_batch_index].repeat, r_index, texpixel_size);

				Rect2 src_rect;
				Rect2 dst_rect(np->rect.position.x, np->rect.position.y, np->rect.size.x, np->rect.size.y);

				if (np->texture == RID()) {
					texpixel_size = Size2(1, 1);
					src_rect = Rect2(0, 0, 1, 1);

				} else {
					if (np->source != Rect2()) {
						src_rect = Rect2(np->source.position.x * texpixel_size.width, np->source.position.y * texpixel_size.height, np->source.size.x * texpixel_size.width, np->source.size.y * texpixel_size.height);
						state.instance_data_array[r_index].color_texture_pixel_size[0] = 1.0 / np->source.size.width;
						state.instance_data_array[r_index].color_texture_pixel_size[1] = 1.0 / np->source.size.height;

					} else {
						src_rect = Rect2(0, 0, 1, 1);
					}
				}

				const Color modulated = _canvas_color(np->color * base_color);
				state.instance_data_array[r_index].modulation[0] = modulated.r;
				state.instance_data_array[r_index].modulation[1] = modulated.g;
				state.instance_data_array[r_index].modulation[2] = modulated.b;
				state.instance_data_array[r_index].modulation[3] = modulated.a;

				state.instance_data_array[r_index].src_rect[0] = src_rect.position.x;
				state.instance_data_array[r_index].src_rect[1] = src_rect.position.y;
				state.instance_data_array[r_index].src_rect[2] = src_rect.size.width;
				state.instance_data_array[r_index].src_rect[3] = src_rect.size.height;

				state.instance_data_array[r_index].dst_rect[0] = dst_rect.position.x;
				state.instance_data_array[r_index].dst_rect[1] = dst_rect.position.y;
				state.instance_data_array[r_index].dst_rect[2] = dst_rect.size.width;
				state.instance_data_array[r_index].dst_rect[3] = dst_rect.size.height;

				state.instance_data_array[r_index].flags |= int(np->axis_x) << INSTANCE_FLAGS_NINEPATCH_H_MODE_SHIFT;
				state.instance_data_array[r_index].flags |= int(np->axis_y) << INSTANCE_FLAGS_NINEPATCH_V_MODE_SHIFT;

				if (np->draw_center) {
					state.instance_data_array[r_index].flags |= INSTANCE_FLAGS_NINEPACH_DRAW_CENTER;
				}

				state.instance_data_array[r_index].ninepatch_margins[0] = np->margin[SIDE_LEFT];
				state.instance_data_array[r_index].ninepatch_margins[1] = np->margin[SIDE_TOP];
				state.instance_data_array[r_index].ninepatch_margins[2] = np->margin[SIDE_RIGHT];
				state.instance_data_array[r_index].ninepatch_margins[3] = np->margin[SIDE_BOTTOM];

				_add_to_batch(r_index, r_batch_broken);

				// Restore if overridden.
				state.instance_data_array[r_index].color_texture_pixel_size[0] = texpixel_size.x;
				state.instance_data_array[r_index].color_texture_pixel_size[1] = texpixel_size.y;
			} break;

			case Item::Command::TYPE_POLYGON: {
				const Item::CommandPolygon *polygon = static_cast<const Item::CommandPolygon *>(c);

				// Consecutive polygons in the same state are one batch, drawn as one (task 943). Anything that differs between
				// them has already started a new batch above, which has no instances yet.
				const PolygonBuffers *polygon_buffer = polygon_buffers.polygons.getptr(polygon->polygon.polygon_id);
				const GLES3::CanvasMaterialData *polygon_material = state.canvas_instance_batches[state.current_batch_index].material_data;
				// A run numbers its vertices through, so a shader that reads VERTEX_ID gets one draw a polygon. A run of a canvas
				// that is being kept is uploaded once; else it is uploaded again every frame, which pays only up to a size
				// that depends on what a draw call costs (see the constructor).
				const bool may_run = polygon_buffer && !polygon_buffer->run_vertices.is_empty() &&
						(state.replay_capture || polygon_buffer->run_vertices.size() <= data.polygon_run_upload_max_vertices * POLYGON_RUN_SOURCE_FLOATS) &&
						(polygon->primitive == RSE::PRIMITIVE_TRIANGLES || polygon->primitive == RSE::PRIMITIVE_TRIANGLE_STRIP) &&
						!(polygon_material && polygon_material->shader_data->valid && polygon_material->shader_data->uses_vertex_id);

				const Batch &last = state.canvas_instance_batches[state.current_batch_index];
				if (!may_run || !last.polygon_run || last.command_type != Item::Command::TYPE_POLYGON || last.instance_count == 0 || last.instance_count >= POLYGON_RUN_MAX || last.tex != polygon->texture) {
					_new_batch(r_batch_broken);

					Batch &batch = state.canvas_instance_batches[state.current_batch_index];
					batch.tex = polygon->texture;
					batch.command_type = Item::Command::TYPE_POLYGON;
					batch.command = c;
					batch.specialization &= specialization_command_mask;
					batch.specialization |= CanvasShaderGLES3::USE_ATTRIBUTES | CanvasShaderGLES3::USE_POLYGON_UNIFORMS;
					batch.flags = 0;
					batch.texture_prepared = false; // The flags it set are gone.
					batch.polygon_run = may_run;
					batch.polygon_data_index = state.polygon_draw_data.size();
				}

				_prepare_canvas_texture(polygon->texture, state.canvas_instance_batches[state.current_batch_index].filter, state.canvas_instance_batches[state.current_batch_index].repeat, r_index, texpixel_size);

				const Color modulated = _canvas_color(base_color);
				state.instance_data_array[r_index].modulation[0] = modulated.r;
				state.instance_data_array[r_index].modulation[1] = modulated.g;
				state.instance_data_array[r_index].modulation[2] = modulated.b;
				state.instance_data_array[r_index].modulation[3] = modulated.a;

				for (int j = 0; j < 4; j++) {
					state.instance_data_array[r_index].src_rect[j] = 0;
					state.instance_data_array[r_index].dst_rect[j] = 0;
					state.instance_data_array[r_index].ninepatch_margins[j] = 0;
				}

				state.polygon_draw_data.push_back(state.instance_data_array[r_index]);
				state.polygon_commands.push_back(polygon);

				_add_to_batch(r_index, r_batch_broken);
			} break;

			case Item::Command::TYPE_PRIMITIVE: {
				const Item::CommandPrimitive *primitive = static_cast<const Item::CommandPrimitive *>(c);

				if (primitive->point_count != state.canvas_instance_batches[state.current_batch_index].primitive_points || state.canvas_instance_batches[state.current_batch_index].command_type != Item::Command::TYPE_PRIMITIVE || primitive->texture != state.canvas_instance_batches[state.current_batch_index].tex) {
					_new_batch(r_batch_broken);
					state.canvas_instance_batches[state.current_batch_index].tex = primitive->texture;
					state.canvas_instance_batches[state.current_batch_index].primitive_points = primitive->point_count;
					state.canvas_instance_batches[state.current_batch_index].command_type = Item::Command::TYPE_PRIMITIVE;
					state.canvas_instance_batches[state.current_batch_index].command = c;
					state.canvas_instance_batches[state.current_batch_index].specialization &= specialization_command_mask;
					state.canvas_instance_batches[state.current_batch_index].specialization |= CanvasShaderGLES3::USE_PRIMITIVE;
					state.canvas_instance_batches[state.current_batch_index].flags = 0;
					state.canvas_instance_batches[state.current_batch_index].texture_prepared = false; // The flags it set are gone.
				}

				_prepare_canvas_texture(state.canvas_instance_batches[state.current_batch_index].tex, state.canvas_instance_batches[state.current_batch_index].filter, state.canvas_instance_batches[state.current_batch_index].repeat, r_index, texpixel_size);

				for (uint32_t j = 0; j < MIN(3u, primitive->point_count); j++) {
					state.instance_data_array[r_index].points[j * 2 + 0] = primitive->points[j].x;
					state.instance_data_array[r_index].points[j * 2 + 1] = primitive->points[j].y;
					state.instance_data_array[r_index].uvs[j * 2 + 0] = primitive->uvs[j].x;
					state.instance_data_array[r_index].uvs[j * 2 + 1] = primitive->uvs[j].y;
					const Color col = _canvas_color(primitive->colors[j] * base_color);
					state.instance_data_array[r_index].colors[j * 2 + 0] = (uint32_t(Math::make_half_float(col.g)) << 16) | Math::make_half_float(col.r);
					state.instance_data_array[r_index].colors[j * 2 + 1] = (uint32_t(Math::make_half_float(col.a)) << 16) | Math::make_half_float(col.b);
				}

				_add_to_batch(r_index, r_batch_broken);

				if (primitive->point_count == 4) {
					// Reset base data.
					_update_transform_2d_to_mat2x3(base_transform * draw_transform, state.instance_data_array[r_index].world);
					_prepare_canvas_texture(state.canvas_instance_batches[state.current_batch_index].tex, state.canvas_instance_batches[state.current_batch_index].filter, state.canvas_instance_batches[state.current_batch_index].repeat, r_index, texpixel_size);
					state.instance_data_array[r_index].lights[0] = lights[0];
					state.instance_data_array[r_index].lights[1] = lights[1];
					state.instance_data_array[r_index].lights[2] = lights[2];
					state.instance_data_array[r_index].lights[3] = lights[3];
					state.instance_data_array[r_index].flags = base_flags;
					state.instance_data_array[r_index].instance_uniforms_ofs = p_item->instance_allocated_shader_uniforms_offset;

					for (uint32_t j = 0; j < 3; j++) {
						int offset = j == 0 ? 0 : 1;
						// Second triangle in the quad. Uses vertices 0, 2, 3.
						state.instance_data_array[r_index].points[j * 2 + 0] = primitive->points[j + offset].x;
						state.instance_data_array[r_index].points[j * 2 + 1] = primitive->points[j + offset].y;
						state.instance_data_array[r_index].uvs[j * 2 + 0] = primitive->uvs[j + offset].x;
						state.instance_data_array[r_index].uvs[j * 2 + 1] = primitive->uvs[j + offset].y;
						const Color col = _canvas_color(primitive->colors[j + offset] * base_color);
						state.instance_data_array[r_index].colors[j * 2 + 0] = (uint32_t(Math::make_half_float(col.g)) << 16) | Math::make_half_float(col.r);
						state.instance_data_array[r_index].colors[j * 2 + 1] = (uint32_t(Math::make_half_float(col.a)) << 16) | Math::make_half_float(col.b);
					}

					_add_to_batch(r_index, r_batch_broken);
				}
			} break;

			case Item::Command::TYPE_MESH:
			case Item::Command::TYPE_MULTIMESH:
			case Item::Command::TYPE_PARTICLES: {
				// Meshes can't be batched, so always create a new batch.
				_new_batch(r_batch_broken);

				Color modulate(1, 1, 1, 1);
				state.canvas_instance_batches[state.current_batch_index].specialization &= specialization_command_mask;
				state.canvas_instance_batches[state.current_batch_index].specialization |= CanvasShaderGLES3::USE_ATTRIBUTES;
				state.canvas_instance_batches[state.current_batch_index].flags = 0;
				state.canvas_instance_batches[state.current_batch_index].texture_prepared = false; // The flags it set are gone.
				if (c->type == Item::Command::TYPE_MESH) {
					const Item::CommandMesh *m = static_cast<const Item::CommandMesh *>(c);
					// One instance: its draw data goes in the polygons' two uniform arrays, not eight attributes (task 951).
					state.canvas_instance_batches[state.current_batch_index].specialization |= CanvasShaderGLES3::USE_POLYGON_UNIFORMS;
					state.canvas_instance_batches[state.current_batch_index].tex = m->texture;
					_update_transform_2d_to_mat2x3(base_transform * draw_transform * m->transform, state.instance_data_array[r_index].world);
					modulate = m->modulate;

				} else if (c->type == Item::Command::TYPE_MULTIMESH) {
					const Item::CommandMultiMesh *mm = static_cast<const Item::CommandMultiMesh *>(c);
					state.canvas_instance_batches[state.current_batch_index].tex = mm->texture;
					state.canvas_instance_batches[state.current_batch_index].specialization |= CanvasShaderGLES3::USE_INSTANCING;

					if (GLES3::MeshStorage::get_singleton()->multimesh_uses_colors(mm->multimesh)) {
						state.canvas_instance_batches[state.current_batch_index].flags |= BATCH_FLAGS_INSTANCING_HAS_COLORS;
					}
					if (GLES3::MeshStorage::get_singleton()->multimesh_uses_custom_data(mm->multimesh)) {
						state.canvas_instance_batches[state.current_batch_index].flags |= BATCH_FLAGS_INSTANCING_HAS_CUSTOM_DATA;
					}
				} else if (c->type == Item::Command::TYPE_PARTICLES) {
					GLES3::ParticlesStorage *particles_storage = GLES3::ParticlesStorage::get_singleton();
					GLES3::TextureStorage *texture_storage = GLES3::TextureStorage::get_singleton();

					const Item::CommandParticles *pt = static_cast<const Item::CommandParticles *>(c);
					RID particles = pt->particles;
					state.canvas_instance_batches[state.current_batch_index].tex = pt->texture;
					state.canvas_instance_batches[state.current_batch_index].specialization |= CanvasShaderGLES3::USE_INSTANCING;
					state.canvas_instance_batches[state.current_batch_index].flags |= BATCH_FLAGS_INSTANCING_HAS_COLORS;
					state.canvas_instance_batches[state.current_batch_index].flags |= BATCH_FLAGS_INSTANCING_HAS_CUSTOM_DATA;
					if (particles_storage->particles_get_trail_size(particles) > 1) {
						// The draw data in uniforms, as a mesh's: the trail mesh's bones take those attribute locations.
						state.canvas_instance_batches[state.current_batch_index].specialization |= CanvasShaderGLES3::USE_PARTICLE_TRAILS | CanvasShaderGLES3::USE_POLYGON_UNIFORMS;
					}

					if (particles_storage->particles_has_collision(particles) && texture_storage->render_target_is_sdf_enabled(p_render_target)) {
						// Pass collision information.
						Transform2D xform = p_item->final_transform;

						GLuint sdf_texture = texture_storage->render_target_get_sdf_texture(p_render_target);

						Rect2 to_screen;
						{
							Rect2 sdf_rect = texture_storage->render_target_get_sdf_rect(p_render_target);

							to_screen.size = Vector2(1.0 / sdf_rect.size.width, 1.0 / sdf_rect.size.height);
							to_screen.position = -sdf_rect.position * to_screen.size;
						}

						particles_storage->particles_set_canvas_sdf_collision(pt->particles, true, xform, to_screen, sdf_texture);
					} else {
						particles_storage->particles_set_canvas_sdf_collision(pt->particles, false, Transform2D(), Rect2(), 0);
					}
					r_sdf_used |= particles_storage->particles_has_collision(particles);
				}

				state.canvas_instance_batches[state.current_batch_index].command = c;
				state.canvas_instance_batches[state.current_batch_index].command_type = c->type;

				_prepare_canvas_texture(state.canvas_instance_batches[state.current_batch_index].tex, state.canvas_instance_batches[state.current_batch_index].filter, state.canvas_instance_batches[state.current_batch_index].repeat, r_index, texpixel_size);

				const Color modulated = _canvas_color(base_color * modulate);
				state.instance_data_array[r_index].modulation[0] = modulated.r;
				state.instance_data_array[r_index].modulation[1] = modulated.g;
				state.instance_data_array[r_index].modulation[2] = modulated.b;
				state.instance_data_array[r_index].modulation[3] = modulated.a;

				for (int j = 0; j < 4; j++) {
					state.instance_data_array[r_index].src_rect[j] = 0;
					state.instance_data_array[r_index].dst_rect[j] = 0;
					state.instance_data_array[r_index].ninepatch_margins[j] = 0;
				}
				if (state.canvas_instance_batches[state.current_batch_index].specialization & CanvasShaderGLES3::USE_POLYGON_UNIFORMS) {
					state.canvas_instance_batches[state.current_batch_index].polygon_data_index = state.mesh_draw_data.size();
					state.mesh_draw_data.push_back(state.instance_data_array[r_index]);
				}
				_add_to_batch(r_index, r_batch_broken);
			} break;

			case Item::Command::TYPE_TRANSFORM: {
				const Item::CommandTransform *transform = static_cast<const Item::CommandTransform *>(c);
				draw_transform = transform->xform;
			} break;

			case Item::Command::TYPE_CLIP_IGNORE: {
				const Item::CommandClipIgnore *ci = static_cast<const Item::CommandClipIgnore *>(c);
				if (current_clip) {
					if (ci->ignore != reclip) {
						_new_batch(r_batch_broken);
						if (ci->ignore) {
							state.canvas_instance_batches[state.current_batch_index].clip = nullptr;
							reclip = true;
						} else {
							state.canvas_instance_batches[state.current_batch_index].clip = current_clip;
							reclip = false;
						}
					}
				}
			} break;

			case Item::Command::TYPE_ANIMATION_SLICE: {
				const Item::CommandAnimationSlice *as = static_cast<const Item::CommandAnimationSlice *>(c);
				double current_time = RSG::rasterizer->get_total_time();
				double local_time = Math::fposmod(current_time - as->offset, as->animation_length);
				skipping = !(local_time >= as->slice_begin && local_time < as->slice_end);

				RenderingServerDefault::redraw_request(); // animation visible means redraw request
			} break;
		}

		c = c->next;
		r_batch_broken = false;
	}

#ifdef DEBUG_ENABLED
	if (unlikely(debug_redraw) && p_item->debug_redraw_time > 0.0) {
		_record_redraw_overlay(p_item, base_transform, r_index, r_batch_broken);
	}
#endif

	if (current_clip && reclip) {
		//will make it re-enable clipping if needed afterwards
		current_clip = nullptr;
	}
}

#ifdef DEBUG_ENABLED
// One more rect over the item, in a batch of its own. The batch the item left is put back behind it, so the items that
// follow compare against the state they would have found.
void RasterizerCanvasGLES3::_record_redraw_overlay(const Item *p_item, const Transform2D &p_transform, uint32_t &r_index, bool &r_batch_broken) {
	const Batch previous = state.canvas_instance_batches[state.current_batch_index];

	r_batch_broken = false;
	_new_batch(r_batch_broken);
	{
		Batch &batch = state.canvas_instance_batches[state.current_batch_index];
		batch.command_type = Item::Command::TYPE_RECT;
		batch.command = nullptr;
		batch.tex = RID();
		batch.texture_prepared = false;
		batch.blend_mode = GLES3::CanvasShaderData::BLEND_MODE_MIX;
		batch.blend_color = Color();
		batch.material = RID();
		batch.material_data = nullptr;
		batch.vertex_input_mask = RSE::ARRAY_FORMAT_VERTEX | RSE::ARRAY_FORMAT_COLOR | RSE::ARRAY_FORMAT_TEX_UV;
		batch.specialization = CanvasShaderGLES3::DISABLE_LIGHTING;
		batch.flags = 0;
		batch.lights_disabled = true;
	}

	InstanceData &instance = state.instance_data_array[r_index];
	memset(&instance, 0, sizeof(InstanceData));
	Size2 texpixel_size;
	_prepare_canvas_texture(RID(), state.canvas_instance_batches[state.current_batch_index].filter, state.canvas_instance_batches[state.current_batch_index].repeat, r_index, texpixel_size);
	_update_transform_2d_to_mat2x3(p_transform, instance.world);

	const Color color = _canvas_color(debug_redraw_color);
	instance.modulation[0] = color.r;
	instance.modulation[1] = color.g;
	instance.modulation[2] = color.b;
	instance.modulation[3] = color.a * float(p_item->debug_redraw_time / debug_redraw_time);

	const Rect2 rect = p_item->get_rect().abs();
	instance.src_rect[2] = 1.0;
	instance.src_rect[3] = 1.0;
	instance.dst_rect[0] = rect.position.x;
	instance.dst_rect[1] = rect.position.y;
	instance.dst_rect[2] = rect.size.width;
	instance.dst_rect[3] = rect.size.height;
	_add_to_batch(r_index, r_batch_broken);

	r_batch_broken = false;
	_new_batch(r_batch_broken);
	Batch &batch = state.canvas_instance_batches[state.current_batch_index];
	const uint32_t start = batch.start;
	const uint32_t instance_buffer_index = batch.instance_buffer_index;
	batch = previous;
	batch.start = start;
	batch.instance_buffer_index = instance_buffer_index;
	batch.instance_count = 0;
	batch.texture_count = 0; // As in `_new_batch()`.
	batch.specialization &= ~uint64_t(CanvasShaderGLES3::USE_MULTI_TEXTURE);
	r_batch_broken = false;

	p_item->debug_redraw_time -= RSG::rasterizer->get_frame_delta_time();
	RenderingServerDefault::redraw_request();
}
#endif // DEBUG_ENABLED

_FORCE_INLINE_ static uint32_t _indices_to_primitives(RSE::PrimitiveType p_primitive, uint32_t p_indices) {
	static const uint32_t divisor[RSE::PRIMITIVE_MAX] = { 1, 2, 1, 3, 1 };
	static const uint32_t subtractor[RSE::PRIMITIVE_MAX] = { 0, 0, 1, 0, 2 };
	return (p_indices - subtractor[p_primitive]) / divisor[p_primitive];
}

void RasterizerCanvasGLES3::_render_batch(Light *p_lights, uint32_t p_index, int p_polygon_data_f, int p_polygon_data_u, bool p_split_textures, RenderingServerTypes::RenderInfo *r_render_info) {
	ERR_FAIL_NULL(state.canvas_instance_batches[state.current_batch_index].command);

	// Used by Polygon and Mesh.
	static const GLenum prim[5] = { GL_POINTS, GL_LINES, GL_LINE_STRIP, GL_TRIANGLES, GL_TRIANGLE_STRIP };

	_bind_canvas_texture(state.canvas_instance_batches[p_index].tex, state.canvas_instance_batches[p_index].filter, state.canvas_instance_batches[p_index].repeat);
	switch (state.canvas_instance_batches[p_index].command_type) {
		case Item::Command::TYPE_RECT:
		case Item::Command::TYPE_NINEPATCH: {
			glBindVertexArray(data.indexed_quad_array);
			const Batch &batch = state.canvas_instance_batches[p_index];
			if (batch.texture_count > 0 && p_split_textures) {
				_draw_texture_runs(batch, r_render_info);
				break;
			}
			for (uint32_t slot = 1; slot < batch.texture_count; slot++) {
				_bind_batch_texture(slot, state.batch_textures[batch.textures_start + slot], batch.filter, batch.repeat);
			}
			if (!state.instance_data_from_texture) {
				glBindBuffer(GL_ARRAY_BUFFER, _batch_instance_buffer(state.canvas_instance_batches[p_index]));
				uint32_t range_start = state.canvas_instance_batches[p_index].start * sizeof(InstanceData);
				_set_instance_attribute_pointers(range_start, false);
			}

			// The vertex array stays bound for the next batch; `_render_items()` unbinds after the last one.
			glDrawElementsInstanced(GL_TRIANGLES, 6, GL_UNSIGNED_INT, nullptr, state.canvas_instance_batches[p_index].instance_count);

			if (r_render_info) {
				r_render_info->info[RSE::VIEWPORT_RENDER_INFO_TYPE_CANVAS][RSE::VIEWPORT_RENDER_INFO_OBJECTS_IN_FRAME] += state.canvas_instance_batches[p_index].instance_count;
				r_render_info->info[RSE::VIEWPORT_RENDER_INFO_TYPE_CANVAS][RSE::VIEWPORT_RENDER_INFO_PRIMITIVES_IN_FRAME] += 2 * state.canvas_instance_batches[p_index].instance_count;
				r_render_info->info[RSE::VIEWPORT_RENDER_INFO_TYPE_CANVAS][RSE::VIEWPORT_RENDER_INFO_DRAW_CALLS_IN_FRAME]++;
			}

		} break;

		case Item::Command::TYPE_POLYGON: {
			if (state.canvas_instance_batches[p_index].instance_count > 1) {
				_render_polygon_run(state.canvas_instance_batches[p_index], p_polygon_data_f, p_polygon_data_u, r_render_info);
				break;
			}
			const Item::CommandPolygon *polygon = static_cast<const Item::CommandPolygon *>(state.canvas_instance_batches[p_index].command);

			PolygonBuffers *pb = polygon_buffers.polygons.getptr(polygon->polygon.polygon_id);
			ERR_FAIL_NULL(pb);

			// The vertex array stays bound: whatever draws next binds its own, and `_render_items()` unbinds at its end.
			glBindVertexArray(pb->vertex_array);

			InstanceData &draw_data = state.polygon_draw_data[state.canvas_instance_batches[p_index].polygon_data_index];
			if (pb->color_disabled) {
				// One colour for the whole polygon: the colour attribute keeps its white default and the modulation carries it.
				const Color color = _canvas_color(pb->color);
				draw_data.modulation[0] *= color.r;
				draw_data.modulation[1] *= color.g;
				draw_data.modulation[2] *= color.b;
				draw_data.modulation[3] *= color.a;
			}
			glUniform4fv(p_polygon_data_f, 3, draw_data.world);
			// The last two vectors of the data: two unused words, the flags, the instance uniform offset and the lights.
			glUniform4uiv(p_polygon_data_u, 2, reinterpret_cast<const GLuint *>(&draw_data.flags) - 2);

			if (pb->index_buffer != 0) {
				glDrawElements(prim[polygon->primitive], pb->count, GL_UNSIGNED_INT, nullptr);
			} else {
				glDrawArrays(prim[polygon->primitive], 0, pb->count);
			}

			if (r_render_info) {
				r_render_info->info[RSE::VIEWPORT_RENDER_INFO_TYPE_CANVAS][RSE::VIEWPORT_RENDER_INFO_OBJECTS_IN_FRAME]++;
				r_render_info->info[RSE::VIEWPORT_RENDER_INFO_TYPE_CANVAS][RSE::VIEWPORT_RENDER_INFO_PRIMITIVES_IN_FRAME] += _indices_to_primitives(polygon->primitive, pb->count);
				r_render_info->info[RSE::VIEWPORT_RENDER_INFO_TYPE_CANVAS][RSE::VIEWPORT_RENDER_INFO_DRAW_CALLS_IN_FRAME]++;
			}
		} break;

		case Item::Command::TYPE_PRIMITIVE: {
			glBindVertexArray(data.canvas_quad_array);
			if (!state.instance_data_from_texture) {
				glBindBuffer(GL_ARRAY_BUFFER, _batch_instance_buffer(state.canvas_instance_batches[p_index]));
				uint32_t range_start = state.canvas_instance_batches[p_index].start * sizeof(InstanceData);
				_set_instance_attribute_pointers(range_start, true);
			}

			const GLenum primitive[5] = { GL_POINTS, GL_POINTS, GL_LINES, GL_TRIANGLES, GL_TRIANGLES };
			int instance_count = state.canvas_instance_batches[p_index].instance_count;
			ERR_FAIL_COND(instance_count <= 0);
			if (instance_count >= 1) {
				glDrawArraysInstanced(primitive[state.canvas_instance_batches[p_index].primitive_points], 0, state.canvas_instance_batches[p_index].primitive_points, instance_count);
			}
			if (r_render_info) {
				const RSE::PrimitiveType rs_primitive[5] = { RSE::PRIMITIVE_POINTS, RSE::PRIMITIVE_POINTS, RSE::PRIMITIVE_LINES, RSE::PRIMITIVE_TRIANGLES, RSE::PRIMITIVE_TRIANGLES };
				r_render_info->info[RSE::VIEWPORT_RENDER_INFO_TYPE_CANVAS][RSE::VIEWPORT_RENDER_INFO_OBJECTS_IN_FRAME] += instance_count;
				r_render_info->info[RSE::VIEWPORT_RENDER_INFO_TYPE_CANVAS][RSE::VIEWPORT_RENDER_INFO_PRIMITIVES_IN_FRAME] += _indices_to_primitives(rs_primitive[state.canvas_instance_batches[p_index].primitive_points], state.canvas_instance_batches[p_index].primitive_points) * instance_count;
				r_render_info->info[RSE::VIEWPORT_RENDER_INFO_TYPE_CANVAS][RSE::VIEWPORT_RENDER_INFO_DRAW_CALLS_IN_FRAME]++;
			}

		} break;

		case Item::Command::TYPE_MESH:
		case Item::Command::TYPE_MULTIMESH:
		case Item::Command::TYPE_PARTICLES: {
			GLES3::MeshStorage *mesh_storage = GLES3::MeshStorage::get_singleton();
			GLES3::ParticlesStorage *particles_storage = GLES3::ParticlesStorage::get_singleton();
			RID mesh;
			RID mesh_instance;
			uint32_t instance_count = 1;
			GLuint instance_buffer = 0;
			uint32_t instance_stride = 0;
			uint32_t instance_color_offset = 0;
			bool instance_uses_color = false;
			bool instance_uses_custom_data = false;
			bool use_instancing = false;

			if (state.canvas_instance_batches[p_index].command_type == Item::Command::TYPE_MESH) {
				const Item::CommandMesh *m = static_cast<const Item::CommandMesh *>(state.canvas_instance_batches[p_index].command);
				mesh = m->mesh;
				mesh_instance = m->mesh_instance;

			} else if (state.canvas_instance_batches[p_index].command_type == Item::Command::TYPE_MULTIMESH) {
				const Item::CommandMultiMesh *mm = static_cast<const Item::CommandMultiMesh *>(state.canvas_instance_batches[p_index].command);
				RID multimesh = mm->multimesh;
				mesh = mesh_storage->multimesh_get_mesh(multimesh);

				if (mesh_storage->multimesh_get_transform_format(multimesh) != RSE::MULTIMESH_TRANSFORM_2D) {
					break;
				}

				instance_count = mesh_storage->multimesh_get_instances_to_draw(multimesh);

				if (instance_count == 0) {
					break;
				}

				instance_buffer = mesh_storage->multimesh_get_gl_buffer(multimesh);
				instance_stride = mesh_storage->multimesh_get_stride(multimesh);
				instance_color_offset = mesh_storage->multimesh_get_color_offset(multimesh);
				instance_uses_color = mesh_storage->multimesh_uses_colors(multimesh);
				instance_uses_custom_data = mesh_storage->multimesh_uses_custom_data(multimesh);
				use_instancing = true;

			} else if (state.canvas_instance_batches[p_index].command_type == Item::Command::TYPE_PARTICLES) {
				const Item::CommandParticles *pt = static_cast<const Item::CommandParticles *>(state.canvas_instance_batches[p_index].command);
				RID particles = pt->particles;
				mesh = particles_storage->particles_get_draw_pass_mesh(particles, 0);

				ERR_BREAK(particles_storage->particles_get_mode(particles) != RSE::PARTICLES_MODE_2D);
				particles_storage->particles_request_process(particles);

				if (particles_storage->particles_is_inactive(particles)) {
					break;
				}

				RenderingServerDefault::redraw_request(); // Active particles means redraw request.

				int dpc = particles_storage->particles_get_draw_passes(particles);
				if (dpc == 0) {
					break; // Nothing to draw.
				}

				instance_count = particles_storage->particles_get_amount(particles);
				instance_buffer = particles_storage->particles_get_gl_buffer(particles);
				instance_stride = 12; // 8 bytes for instance transform and 4 bytes for packed color and custom.
				instance_color_offset = 8; // 8 bytes for instance transform.
				instance_uses_color = true;
				instance_uses_custom_data = true;
				use_instancing = true;
			}

			ERR_FAIL_COND(mesh.is_null());

			// A mesh of its own (not a multimesh or particles) reads its draw data from uniforms, set once for its surfaces.
			// Particle trails too: their bones need the attribute locations.
			const bool trails = state.canvas_instance_batches[p_index].specialization & CanvasShaderGLES3::USE_PARTICLE_TRAILS;
			const bool uniform_draw_data = state.canvas_instance_batches[p_index].command_type == Item::Command::TYPE_MESH || trails;
			if (uniform_draw_data) {
				const InstanceData &draw_data = state.mesh_draw_data[state.canvas_instance_batches[p_index].polygon_data_index];
				glUniform4fv(p_polygon_data_f, 3, draw_data.world);
				glUniform4uiv(p_polygon_data_u, 2, reinterpret_cast<const GLuint *>(&draw_data.flags) - 2);
			}

			uint32_t surf_count = mesh_storage->mesh_get_surface_count(mesh);

			for (uint32_t j = 0; j < surf_count; j++) {
				void *surface = mesh_storage->mesh_get_surface(mesh, j);

				RSE::PrimitiveType primitive = mesh_storage->mesh_surface_get_primitive(surface);
				ERR_CONTINUE(primitive < 0 || primitive >= RSE::PRIMITIVE_MAX);

				GLuint vertex_array_gl = 0;
				GLuint index_array_gl = 0;

				uint64_t vertex_input_mask = state.canvas_instance_batches[p_index].vertex_input_mask;
				if (trails) {
					vertex_input_mask |= RSE::ARRAY_FORMAT_BONES | RSE::ARRAY_FORMAT_WEIGHTS;
				}

				if (mesh_instance.is_valid()) {
					mesh_storage->mesh_instance_surface_get_vertex_arrays_and_format(mesh_instance, j, vertex_input_mask, false, vertex_array_gl);
				} else {
					mesh_storage->mesh_surface_get_vertex_arrays_and_format(surface, vertex_input_mask, false, vertex_array_gl);
				}

				index_array_gl = mesh_storage->mesh_surface_get_index_buffer(surface, 0);
				bool use_index_buffer = false;
				glBindVertexArray(vertex_array_gl);
				if (!uniform_draw_data) {
					glBindBuffer(GL_ARRAY_BUFFER, _batch_instance_buffer(state.canvas_instance_batches[p_index]));

					uint32_t range_start = state.canvas_instance_batches[p_index].start * sizeof(InstanceData);
					_enable_instance_attributes(instance_count);
					_set_instance_attribute_pointers(range_start, false);
				}

				if (index_array_gl != 0) {
					glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, index_array_gl);
					use_index_buffer = true;
				}

				if (use_instancing) {
					if (instance_buffer == 0) {
						break;
					}
					// Bind instance buffers.
					glBindBuffer(GL_ARRAY_BUFFER, instance_buffer);
					glEnableVertexAttribArray(1);
					glVertexAttribPointer(1, 4, GL_FLOAT, GL_FALSE, instance_stride * sizeof(float), CAST_INT_TO_UCHAR_PTR(0));
					glVertexAttribDivisor(1, 1);
					glEnableVertexAttribArray(2);
					glVertexAttribPointer(2, 4, GL_FLOAT, GL_FALSE, instance_stride * sizeof(float), CAST_INT_TO_UCHAR_PTR(4 * 4));
					glVertexAttribDivisor(2, 1);

					if (instance_uses_color || instance_uses_custom_data) {
						glEnableVertexAttribArray(5);
						glVertexAttribIPointer(5, 4, GL_UNSIGNED_INT, instance_stride * sizeof(float), CAST_INT_TO_UCHAR_PTR(instance_color_offset * sizeof(float)));
						glVertexAttribDivisor(5, 1);
					} else {
						// Set all default instance color and custom data values to 1.0 or 0.0 using a compressed format.
						uint16_t zero = Math::make_half_float(0.0f);
						uint16_t one = Math::make_half_float(1.0f);
						GLuint default_color = (uint32_t(one) << 16) | one;
						GLuint default_custom = (uint32_t(zero) << 16) | zero;
						glVertexAttribI4ui(5, default_color, default_color, default_custom, default_custom);
					}
				}

				GLenum primitive_gl = prim[int(primitive)];

				uint32_t vertex_count = mesh_storage->mesh_surface_get_vertices_drawn_count(surface);

				if (use_index_buffer) {
					glDrawElementsInstanced(primitive_gl, vertex_count, mesh_storage->mesh_surface_get_index_type(surface), nullptr, instance_count);
				} else {
					glDrawArraysInstanced(primitive_gl, 0, vertex_count, instance_count);
				}
				if (!uniform_draw_data) {
					glBindBuffer(GL_ARRAY_BUFFER, 0);
				}
				glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, 0);
				if (use_instancing) {
					// The transforms too: the vertex array is shared with draws of the same mesh that are not instanced.
					glDisableVertexAttribArray(1);
					glDisableVertexAttribArray(2);
					glDisableVertexAttribArray(5);
					if (!trails) { // Attribute 10 is a trail mesh's bones.
						glDisableVertexAttribArray(8);
						glDisableVertexAttribArray(9);
						glDisableVertexAttribArray(10);
					}
				}
				if (r_render_info) {
					// Meshes, Particles, and MultiMesh are always just one object with one draw call.
					r_render_info->info[RSE::VIEWPORT_RENDER_INFO_TYPE_CANVAS][RSE::VIEWPORT_RENDER_INFO_OBJECTS_IN_FRAME]++;
					r_render_info->info[RSE::VIEWPORT_RENDER_INFO_TYPE_CANVAS][RSE::VIEWPORT_RENDER_INFO_PRIMITIVES_IN_FRAME] += _indices_to_primitives(primitive, vertex_count) * instance_count;
					r_render_info->info[RSE::VIEWPORT_RENDER_INFO_TYPE_CANVAS][RSE::VIEWPORT_RENDER_INFO_DRAW_CALLS_IN_FRAME]++;
				}
			}

		} break;
		case Item::Command::TYPE_TRANSFORM:
		case Item::Command::TYPE_CLIP_IGNORE:
		case Item::Command::TYPE_ANIMATION_SLICE: {
			// Can ignore these as they only impact batch creation.
		} break;
	}
}

// Copies the vertices of every run of polygons into one buffer, which the runs then draw from.
void RasterizerCanvasGLES3::_upload_polygon_runs() {
	state.polygon_run_vertices.clear();
	state.polygon_run_indices.clear();

	for (uint32_t i = 0; i <= state.current_batch_index; i++) {
		Batch &batch = state.canvas_instance_batches[i];
		if (batch.command_type != Item::Command::TYPE_POLYGON || batch.instance_count < 2) {
			continue;
		}
		batch.run_index_start = state.polygon_run_indices.size();

		for (uint32_t j = 0; j < batch.instance_count; j++) {
			const Item::CommandPolygon *polygon = state.polygon_commands[batch.polygon_data_index + j];
			const PolygonBuffers *pb = polygon_buffers.polygons.getptr(polygon->polygon.polygon_id);
			ERR_CONTINUE(!pb);

			if (pb->color_disabled) {
				// As for a polygon on its own: the modulation carries the one colour.
				InstanceData &draw_data = state.polygon_draw_data[batch.polygon_data_index + j];
				const Color color = _canvas_color(pb->color);
				draw_data.modulation[0] *= color.r;
				draw_data.modulation[1] *= color.g;
				draw_data.modulation[2] *= color.b;
				draw_data.modulation[3] *= color.a;
			}

			const uint32_t base = state.polygon_run_vertices.size() / POLYGON_RUN_FLOATS;
			const uint32_t vertex_count = pb->run_vertices.size() / POLYGON_RUN_SOURCE_FLOATS;
			state.polygon_run_vertices.resize((base + vertex_count) * POLYGON_RUN_FLOATS);
			float *vertices = state.polygon_run_vertices.ptr() + base * POLYGON_RUN_FLOATS;
			for (uint32_t k = 0; k < vertex_count; k++) {
				memcpy(vertices, pb->run_vertices.ptr() + k * POLYGON_RUN_SOURCE_FLOATS, POLYGON_RUN_SOURCE_FLOATS * sizeof(float));
				vertices[POLYGON_RUN_SOURCE_FLOATS] = float(j);
				vertices += POLYGON_RUN_FLOATS;
			}

			// Triangles and strips both become a list of triangles.
			const bool strip = polygon->primitive == RSE::PRIMITIVE_TRIANGLE_STRIP;
			const uint32_t count = pb->count;
			const uint32_t triangles = strip ? (count < 3 ? 0 : count - 2) : count / 3;
			for (uint32_t t = 0; t < triangles; t++) {
				uint32_t corner[3] = { t * 3, t * 3 + 1, t * 3 + 2 };
				if (strip) {
					// Every other triangle of a strip is wound the other way.
					corner[0] = t + (t & 1);
					corner[1] = t + 1 - (t & 1);
					corner[2] = t + 2;
				}
				for (uint32_t k = 0; k < 3; k++) {
					state.polygon_run_indices.push_back(base + (pb->run_indices.is_empty() ? corner[k] : pb->run_indices[corner[k]]));
				}
			}
		}

		batch.run_index_count = state.polygon_run_indices.size() - batch.run_index_start;
	}

	if (state.polygon_run_indices.is_empty()) {
		return;
	}

	// New storage each time, so the GPU is never waited for.
	glBindVertexArray(data.polygon_run_array);
	glBindBuffer(GL_ARRAY_BUFFER, data.polygon_run_buffers[0]);
	state.stats.upload_bytes += state.polygon_run_vertices.size() * sizeof(float) + state.polygon_run_indices.size() * sizeof(uint32_t);
	glBufferData(GL_ARRAY_BUFFER, state.polygon_run_vertices.size() * sizeof(float), state.polygon_run_vertices.ptr(), GL_STREAM_DRAW);
	glBufferData(GL_ELEMENT_ARRAY_BUFFER, state.polygon_run_indices.size() * sizeof(uint32_t), state.polygon_run_indices.ptr(), GL_STREAM_DRAW);
	glBindVertexArray(0);
}

void RasterizerCanvasGLES3::_render_polygon_run(const Batch &p_batch, int p_polygon_data_f, int p_polygon_data_u, RenderingServerTypes::RenderInfo *r_render_info) {
	float data_f[POLYGON_RUN_MAX * 12];
	uint32_t data_u[POLYGON_RUN_MAX * 8];
	const uint32_t polygons = MIN(p_batch.instance_count, uint32_t(POLYGON_RUN_MAX));
	for (uint32_t i = 0; i < polygons; i++) {
		const InstanceData &draw_data = state.polygon_draw_data[p_batch.polygon_data_index + i];
		memcpy(data_f + i * 12, draw_data.world, 12 * sizeof(float));
		// The last two vectors of the data: two unused words, the flags, the instance uniform offset and the lights.
		memcpy(data_u + i * 8, reinterpret_cast<const uint8_t *>(&draw_data) + sizeof(InstanceData) - 8 * sizeof(uint32_t), 8 * sizeof(uint32_t));
	}

	glBindVertexArray(state.polygon_run_array);
	glUniform4fv(p_polygon_data_f, polygons * 3, data_f);
	glUniform4uiv(p_polygon_data_u, polygons * 2, data_u);
	glDrawElements(GL_TRIANGLES, p_batch.run_index_count, GL_UNSIGNED_INT, CAST_INT_TO_UCHAR_PTR(p_batch.run_index_start * sizeof(uint32_t)));

	if (r_render_info) {
		r_render_info->info[RSE::VIEWPORT_RENDER_INFO_TYPE_CANVAS][RSE::VIEWPORT_RENDER_INFO_OBJECTS_IN_FRAME] += p_batch.instance_count;
		r_render_info->info[RSE::VIEWPORT_RENDER_INFO_TYPE_CANVAS][RSE::VIEWPORT_RENDER_INFO_PRIMITIVES_IN_FRAME] += p_batch.run_index_count / 3;
		r_render_info->info[RSE::VIEWPORT_RENDER_INFO_TYPE_CANVAS][RSE::VIEWPORT_RENDER_INFO_DRAW_CALLS_IN_FRAME]++;
	}
}

void RasterizerCanvasGLES3::_add_to_batch(uint32_t &r_index, bool &r_batch_broken) {
	Batch &batch = state.canvas_instance_batches[state.current_batch_index];
	// The contact-hardening shadow code is compiled only into the programs that run it: those of the batches such a light
	// shadows (board tasks 590, 905). The program has the other filters too, so the batch needs no break for it.
	if (state.item_contact_shadows && !(batch.specialization & CanvasShaderGLES3::DISABLE_LIGHTING) && !(batch.material_data && batch.material_data->shader_data->unshaded)) {
		batch.specialization |= CanvasShaderGLES3::USE_CONTACT_SHADOWS;
	}
	// Likewise the tiled loop: the program also has the per-item one, so the batch needs no break for it.
	if (state.item_tiled && !(batch.specialization & CanvasShaderGLES3::DISABLE_LIGHTING)) {
		batch.specialization |= CanvasShaderGLES3::USE_TILED_LIGHTS;
	}
	batch.instance_count++;
	r_index++;
	if (r_index + state.last_item_index >= state.instance_buffer_capacity) {
		// Copy over all data needed for rendering right away
		// then go back to recording item commands.
		_upload_instances(r_index);
		if (state.instance_data_from_texture) {
			_upload_instance_texture(r_index);
		}
		_allocate_instance_buffer();
		r_index = 0;
		r_batch_broken = false; // Force a new batch to be created
		_new_batch(r_batch_broken);
		state.canvas_instance_batches[state.current_batch_index].start = 0;
	} else if (unlikely(r_index >= state.instance_data_array_size)) {
		_resize_instance_data_array(MIN(state.instance_data_array_size * 2, data.max_instances_per_buffer));
	}
}

// Writes the recorded instances after what the current buffer holds already.
void RasterizerCanvasGLES3::_upload_instances(uint32_t p_count) {
	state.stats.upload_bytes += sizeof(InstanceData) * p_count;
	glBindBuffer(GL_ARRAY_BUFFER, state.canvas_instance_data_buffers[state.current_data_buffer_index].instance_buffers[state.current_instance_buffer_index].id);
#ifdef WEB_ENABLED
	glBufferSubData(GL_ARRAY_BUFFER, state.last_item_index * sizeof(InstanceData), sizeof(InstanceData) * p_count, state.instance_data_array);
#else
	// On Desktop and mobile we map the memory without synchronizing for maximum speed.
	void *buffer = glMapBufferRange(GL_ARRAY_BUFFER, state.last_item_index * sizeof(InstanceData), p_count * sizeof(InstanceData), GL_MAP_WRITE_BIT | GL_MAP_UNSYNCHRONIZED_BIT);
	memcpy(buffer, state.instance_data_array, p_count * sizeof(InstanceData));
	glUnmapBuffer(GL_ARRAY_BUFFER);
#endif
}

void RasterizerCanvasGLES3::_resize_instance_data_array(uint32_t p_size) {
	state.instance_data_array = (InstanceData *)memrealloc(state.instance_data_array, p_size * sizeof(InstanceData));
	CRASH_COND_MSG(!state.instance_data_array, "Out of memory.");
	state.instance_data_array_size = p_size;
}

// Builds this render's screen tile light lists (see CanvasLighting2D::build_tile_lists()) and uploads them.
void RasterizerCanvasGLES3::_upload_tiled_lights(const Light *p_lights, const Size2i &p_target_size) {
	CanvasLighting2D::TileLists &lists = state.tiled_lists;
	// The shader checks each light against its item, so the items' common masks and z are not needed.
	CanvasLighting2D::build_tile_lists(p_lights, p_target_size, CanvasLighting2D::TileItemRange(), lists);
	if (lists.dropped > 0) {
		state.lighting_2d.note_tile_overflow(lists.dropped);
	}
	constexpr uint32_t ROW_WORDS = TILED_TEXTURE_WIDTH * 4;
	const uint32_t rows = Math::division_round_up(lists.words.size(), ROW_WORDS);
	lists.words.resize(rows * ROW_WORDS);

	glActiveTexture(GL_TEXTURE0 + GLES3::Config::get_singleton()->renderer_texture_unit_end - TILED_TEXTURE_UNIT);
	if (state.tiled_texture == 0) {
		glGenTextures(1, &state.tiled_texture);
		glBindTexture(GL_TEXTURE_2D, state.tiled_texture);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
	}
	glBindTexture(GL_TEXTURE_2D, state.tiled_texture);
	// Specified anew each time, so that draws still in flight keep the last one.
	glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA32UI, TILED_TEXTURE_WIDTH, rows, 0, GL_RGBA_INTEGER, GL_UNSIGNED_INT, lists.words.ptr());
	state.tiled_uploaded = true;
}

// Prototype (task 945): writes the first `p_count` instances of `instance_data_array` into the current buffer's texture,
// where they start at `state.last_item_index`. 256 instances to a row, so it takes at most three uploads.
void RasterizerCanvasGLES3::_upload_instance_texture(uint32_t p_count) {
	constexpr uint32_t PER_ROW = 256;
	constexpr uint32_t TEXELS = sizeof(InstanceData) / 16;
	InstanceBuffer &buffer = state.canvas_instance_data_buffers[state.current_data_buffer_index].instance_buffers[state.current_instance_buffer_index];

	glActiveTexture(GL_TEXTURE0 + GLES3::Config::get_singleton()->renderer_texture_unit_end - 10);
	if (buffer.texture == 0) {
		// Sized as its buffer: it is freed with it and grows and chains with it.
		glGenTextures(1, &buffer.texture);
		glBindTexture(GL_TEXTURE_2D, buffer.texture);
		const uint32_t texture_rows = Math::division_round_up(buffer.capacity, PER_ROW);
#ifdef WEB_ENABLED
		glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA32UI, PER_ROW * TEXELS, texture_rows);
#else
		// Desktop OpenGL 3.3 has no glTexStorage2D.
		glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA32UI, PER_ROW * TEXELS, texture_rows, 0, GL_RGBA_INTEGER, GL_UNSIGNED_INT, nullptr);
#endif
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
	}
	glBindTexture(GL_TEXTURE_2D, buffer.texture);

	uint32_t done = 0;
	while (done < p_count) {
		const uint32_t at = state.last_item_index + done;
		const uint32_t column = at % PER_ROW;
		// The rest of a started row, then all the whole rows, then what is left.
		const uint32_t rows = column == 0 ? (p_count - done) / PER_ROW : 0;
		const uint32_t width = rows > 0 ? PER_ROW : MIN(p_count - done, PER_ROW - column);
		glTexSubImage2D(GL_TEXTURE_2D, 0, column * TEXELS, at / PER_ROW, width * TEXELS, MAX(rows, 1u), GL_RGBA_INTEGER, GL_UNSIGNED_INT, state.instance_data_array + done);
		done += width * MAX(rows, 1u);
	}
}

void RasterizerCanvasGLES3::_new_batch(bool &r_batch_broken) {
	if (state.canvas_instance_batches.is_empty()) {
		Batch new_batch;
		new_batch.instance_buffer_index = state.current_instance_buffer_index;
		state.canvas_instance_batches.push_back(new_batch);
		return;
	}

	if (r_batch_broken || state.canvas_instance_batches[state.current_batch_index].instance_count == 0) {
		return;
	}

	r_batch_broken = true;

	// Copy the properties of the current batch, we will manually update the things that changed.
	Batch new_batch = state.canvas_instance_batches[state.current_batch_index];
	new_batch.instance_count = 0;
	new_batch.texture_count = 0;
	new_batch.specialization &= ~uint64_t(CanvasShaderGLES3::USE_CONTACT_SHADOWS | CanvasShaderGLES3::USE_TILED_LIGHTS | CanvasShaderGLES3::USE_MULTI_TEXTURE); // Its own items decide.
	new_batch.start = state.canvas_instance_batches[state.current_batch_index].start + state.canvas_instance_batches[state.current_batch_index].instance_count;
	new_batch.instance_buffer_index = state.current_instance_buffer_index;
	state.current_batch_index++;
	state.canvas_instance_batches.push_back(new_batch);
}

// The instance data of a batch is attributes 8 to 15. A quad vertex array has them enabled from the start, so a batch only
// moves their pointers; a mesh's vertex array is enabled at each draw, with that draw's divisor.
void RasterizerCanvasGLES3::_enable_instance_attributes(uint32_t p_rate) {
	for (uint32_t i = 8; i <= 15; i++) {
		glEnableVertexAttribArray(i);
		glVertexAttribDivisor(i, p_rate);
	}
}

// Points attributes 8 to 15 of the bound vertex array at the instance data from byte `p_start` of the bound buffer: WebGL 2
// and OpenGL ES 3.0 have no base instance, so this is how a batch says where its instances start.
void RasterizerCanvasGLES3::_set_instance_attribute_pointers(uint32_t p_start, bool p_primitive) {
	uint32_t split = p_primitive ? 13 : 14;
	for (uint32_t i = 8; i < split; i++) {
		glVertexAttribPointer(i, 4, GL_FLOAT, GL_FALSE, sizeof(InstanceData), CAST_INT_TO_UCHAR_PTR(p_start + (i - 8) * 4 * sizeof(float)));
	}
	for (uint32_t i = split; i <= 15; i++) {
		glVertexAttribIPointer(i, 4, GL_UNSIGNED_INT, sizeof(InstanceData), CAST_INT_TO_UCHAR_PTR(p_start + (i - 8) * 4 * sizeof(float)));
	}
}
RID RasterizerCanvasGLES3::light_create() {
	CanvasLight canvas_light;
	return canvas_light_owner.make_rid(canvas_light);
}

void RasterizerCanvasGLES3::light_set_texture(RID p_rid, RID p_texture) {
	GLES3::TextureStorage *texture_storage = GLES3::TextureStorage::get_singleton();

	CanvasLight *cl = canvas_light_owner.get_or_null(p_rid);
	ERR_FAIL_NULL(cl);
	if (cl->texture == p_texture) {
		return;
	}

	ERR_FAIL_COND(p_texture.is_valid() && !texture_storage->owns_texture(p_texture));

	if (cl->texture.is_valid()) {
		texture_storage->texture_remove_from_texture_atlas(cl->texture);
	}
	cl->texture = p_texture;

	if (cl->texture.is_valid()) {
		texture_storage->texture_add_to_texture_atlas(cl->texture);
	}
}

void RasterizerCanvasGLES3::light_set_use_shadow(RID p_rid, bool p_enable) {
	CanvasLight *cl = canvas_light_owner.get_or_null(p_rid);
	ERR_FAIL_NULL(cl);

	cl->shadow.enabled = p_enable;
}

bool RasterizerCanvasGLES3::ShadowDraw::operator!=(const ShadowDraw &p_other) const {
	for (int i = 0; i < 6; i++) {
		if (modelview[i] != p_other.modelview[i]) {
			return true;
		}
	}
	return shape_version != p_other.shape_version || vertex_array != p_other.vertex_array || index_count != p_other.index_count || cull_mode != p_other.cull_mode || quadrants != p_other.quadrants;
}

RasterizerCanvasGLES3::ShadowDraw RasterizerCanvasGLES3::_shadow_draw(const OccluderPolygon &p_polygon, const Transform2D &p_modelview) const {
	ShadowDraw draw;
	draw.shape_version = p_polygon.shape_version;
	draw.modelview[0] = p_modelview.columns[0][0];
	draw.modelview[1] = p_modelview.columns[1][0];
	draw.modelview[2] = p_modelview.columns[2][0];
	draw.modelview[3] = p_modelview.columns[0][1];
	draw.modelview[4] = p_modelview.columns[1][1];
	draw.modelview[5] = p_modelview.columns[2][1];
	draw.vertex_array = p_polygon.vertex_array;
	draw.index_count = 3 * p_polygon.line_point_count;
	draw.cull_mode = p_polygon.cull_mode;
	return draw;
}

bool RasterizerCanvasGLES3::_shadow_row_is_current(uint32_t p_row, bool p_directional, float p_range0, float p_range1) const {
	if (p_row >= shadow_render.rows.size()) {
		return false;
	}
	const ShadowRow &row = shadow_render.rows[p_row];
	if (!row.valid || row.directional != p_directional || row.range[0] != p_range0 || row.range[1] != p_range1 || row.draws.size() != shadow_render.draws.size()) {
		return false;
	}
	for (uint32_t i = 0; i < row.draws.size(); i++) {
		if (row.draws[i] != shadow_render.draws[i]) {
			return false;
		}
	}
	return true;
}

void RasterizerCanvasGLES3::_shadow_row_drawn(uint32_t p_row, bool p_directional, float p_range0, float p_range1) {
	if (p_row >= shadow_render.rows.size()) {
		return;
	}
	ShadowRow &row = shadow_render.rows[p_row];
	row.valid = true;
	row.directional = p_directional;
	row.range[0] = p_range0;
	row.range[1] = p_range1;
	row.draws = shadow_render.draws;
}

void RasterizerCanvasGLES3::_shadow_draw_occluder(const ShadowDraw &p_draw, RSE::CanvasOccluderPolygonCullMode &r_cull_mode, CanvasOcclusionShaderGLES3::ShaderVariant p_variant) {
	shadow_render.shader.version_set_uniform(CanvasOcclusionShaderGLES3::MODELVIEW1, p_draw.modelview[0], p_draw.modelview[1], 0, p_draw.modelview[2], shadow_render.shader_version, p_variant);
	shadow_render.shader.version_set_uniform(CanvasOcclusionShaderGLES3::MODELVIEW2, p_draw.modelview[3], p_draw.modelview[4], 0, p_draw.modelview[5], shadow_render.shader_version, p_variant);

	if (p_draw.cull_mode != r_cull_mode) {
		if (p_draw.cull_mode == RSE::CANVAS_OCCLUDER_POLYGON_CULL_DISABLED) {
			glDisable(GL_CULL_FACE);
		} else {
			if (r_cull_mode == RSE::CANVAS_OCCLUDER_POLYGON_CULL_DISABLED) {
				// Last time was disabled, so enable and set proper face.
				glEnable(GL_CULL_FACE);
			}
			glCullFace(p_draw.cull_mode == RSE::CANVAS_OCCLUDER_POLYGON_CULL_CLOCKWISE ? GL_FRONT : GL_BACK);
		}
		r_cull_mode = p_draw.cull_mode;
	}

	glBindVertexArray(p_draw.vertex_array);
	glDrawElements(GL_TRIANGLES, p_draw.index_count, GL_UNSIGNED_SHORT, nullptr);
}

// The quarters of a point light's shadow map that a box around an occluder, in the light's space, can show in: each quarter is
// a 90 degree view from the light along one axis, between near and far. What is outside all four would be clipped away.
static uint32_t _shadow_quadrants(const Vector2 *p_corners, float p_near, float p_far, float p_slack) {
	static const Vector2 directions[4] = { Vector2(1, 0), Vector2(0, 1), Vector2(-1, 0), Vector2(0, -1) };
	uint32_t quadrants = 0;
	for (int i = 0; i < 4; i++) {
		int behind = 0;
		int beyond = 0;
		int left = 0;
		int right = 0;
		for (int j = 0; j < 4; j++) {
			float forward = directions[i].dot(p_corners[j]);
			float side = directions[i].cross(p_corners[j]);
			behind += forward < p_near - p_slack;
			beyond += forward > p_far + p_slack;
			left += side > forward + p_slack;
			right += -side > forward + p_slack;
		}
		if (behind < 4 && beyond < 4 && left < 4 && right < 4) {
			quadrants |= 1 << i;
		}
	}
	return quadrants;
}

void RasterizerCanvasGLES3::light_shadow_reserve(int p_rows) {
	// The atlas only grows, so that viewports with different numbers of lights do not make it again each frame.
	uint32_t rows = MIN(Math::next_power_of_2(uint32_t(MAX(p_rows, 1))), uint32_t(data.max_lights_per_render));
	if (rows <= shadow_render.rows.size()) {
		return;
	}
	_free_shadow_atlas();
	shadow_render.rows.resize(rows);
	_update_shadow_atlas();
}

void RasterizerCanvasGLES3::light_update_shadow(RID p_rid, int p_shadow_index, const Transform2D &p_light_xform, int p_light_mask, float p_near, float p_far, LightOccluderInstance *p_occluders, const Rect2 &p_light_rect, float p_filter_reach) {
	GLES3::Config *config = GLES3::Config::get_singleton();

	CanvasLight *cl = canvas_light_owner.get_or_null(p_rid);
	ERR_FAIL_COND(!cl->shadow.enabled);

	_update_shadow_atlas();

	cl->shadow.z_far = p_far;
	cl->shadow.y_offset = float(p_shadow_index * 2 + 1) / float(MAX(shadow_render.rows.size(), 1u) * 2);

	// The part of the light's space a lit pixel's shadow can come from: the light's rectangle, the light itself (an occluder
	// between them shades the rectangle when the texture is offset) and as far to the sides as the shadow filter reads (a
	// quarter of the map covers 2 units of side over forward in a quarter of its width).
	// Forward+ and Mobile draw what meets the rectangle. What is dropped here only ever changed the linear blend of a texel
	// at the edge of a nearer shadow.
	const float slack = p_far * 0.001;
	Rect2 reached;
	if (p_filter_reach >= 0) {
		reached = p_light_xform.xform(p_light_rect).expand(Vector2()).grow(p_far * 8.0 * p_filter_reach / state.shadow_texture_size + slack);
	}

	shadow_render.draws.clear();
	for (LightOccluderInstance *instance = p_occluders; instance; instance = instance->next) {
		OccluderPolygon *co = occluder_polygon_owner.get_or_null(instance->occluder);

		if (!co || co->vertex_array == 0 || !(p_light_mask & instance->light_mask)) {
			continue;
		}

		Transform2D modelview = p_light_xform * instance->xform_cache;
		const Rect2 &aabb = instance->aabb_cache;
		const Vector2 corners[4] = {
			modelview.xform(aabb.position),
			modelview.xform(aabb.position + Vector2(aabb.size.x, 0)),
			modelview.xform(aabb.position + aabb.size),
			modelview.xform(aabb.position + Vector2(0, aabb.size.y)),
		};
		if (p_filter_reach >= 0) {
			Rect2 bounds(corners[0], Size2());
			for (int i = 1; i < 4; i++) {
				bounds.expand_to(corners[i]);
			}
			if (!reached.intersects(bounds, true)) {
				continue;
			}
		}
		uint32_t quadrants = _shadow_quadrants(corners, p_near, p_far, slack);
		if (quadrants == 0) {
			continue;
		}

		ShadowDraw draw = _shadow_draw(*co, modelview);
		draw.quadrants = quadrants;
		shadow_render.draws.push_back(draw);
	}

	if (_shadow_row_is_current(p_shadow_index, false, p_near, p_far)) {
		return;
	}
	if (uint32_t(p_shadow_index) < shadow_render.rows.size()) {
		shadow_render.rows[p_shadow_index].valid = false;
	}

	glBindFramebuffer(GL_FRAMEBUFFER, state.shadow_fb);
	glViewport(0, p_shadow_index * 2, state.shadow_texture_size, 2);

	glDepthMask(GL_TRUE);
	glEnable(GL_DEPTH_TEST);
	glDepthFunc(GL_LESS);
	glDisable(GL_BLEND);

	glEnable(GL_SCISSOR_TEST);
	glScissor(0, p_shadow_index * 2, state.shadow_texture_size, 2);
	glClearColor(p_far, p_far, p_far, 1.0);
	RasterizerUtilGLES3::clear_depth(1.0);

	glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

	glCullFace(GL_BACK);
	glDisable(GL_CULL_FACE);
	RSE::CanvasOccluderPolygonCullMode cull_mode = RSE::CANVAS_OCCLUDER_POLYGON_CULL_DISABLED;

	CanvasOcclusionShaderGLES3::ShaderVariant variant = config->shadow_atlas_2d_float ? CanvasOcclusionShaderGLES3::MODE_SHADOW : CanvasOcclusionShaderGLES3::MODE_SHADOW_RGBA;
	bool success = shadow_render.shader.version_bind_shader(shadow_render.shader_version, variant);
	if (!success) {
		return;
	}

	Projection projection;
	{
		real_t fov = 90;
		real_t nearp = p_near;
		real_t farp = p_far;
		real_t aspect = 1.0;

		real_t ymax = nearp * Math::tan(Math::deg_to_rad(fov * 0.5));
		real_t ymin = -ymax;
		real_t xmin = ymin * aspect;
		real_t xmax = ymax * aspect;

		projection.set_frustum(xmin, xmax, ymin, ymax, nearp, farp);
	}

	// Precomputed:
	// Vector3 cam_target = Basis::from_euler(Vector3(0, 0, Math::TAU * ((i + 3) / 4.0))).xform(Vector3(0, 1, 0));
	// projection = projection * Projection(Transform3D().looking_at(cam_targets[i], Vector3(0, 0, -1)).affine_inverse());
	const Projection projections[4] = {
		projection * Projection(Vector4(0, 0, -1, 0), Vector4(1, 0, 0, 0), Vector4(0, -1, 0, 0), Vector4(0, 0, 0, 1)),

		projection * Projection(Vector4(-1, 0, 0, 0), Vector4(0, 0, -1, 0), Vector4(0, -1, 0, 0), Vector4(0, 0, 0, 1)),

		projection * Projection(Vector4(0, 0, 1, 0), Vector4(-1, 0, 0, 0), Vector4(0, -1, 0, 0), Vector4(0, 0, 0, 1)),

		projection * Projection(Vector4(1, 0, 0, 0), Vector4(0, 0, 1, 0), Vector4(0, -1, 0, 0), Vector4(0, 0, 0, 1))

	};

	for (int i = 0; i < 4; i++) {
		bool quadrant_set = false;
		for (const ShadowDraw &draw : shadow_render.draws) {
			if (!(draw.quadrants & (1 << i))) {
				continue;
			}
			if (!quadrant_set) {
				quadrant_set = true;
				glViewport((state.shadow_texture_size / 4) * i, p_shadow_index * 2, (state.shadow_texture_size / 4), 2);

				shadow_render.shader.version_set_uniform(CanvasOcclusionShaderGLES3::PROJECTION, projections[i], shadow_render.shader_version, variant);

				static const Vector2 directions[4] = { Vector2(1, 0), Vector2(0, 1), Vector2(-1, 0), Vector2(0, -1) };
				shadow_render.shader.version_set_uniform(CanvasOcclusionShaderGLES3::DIRECTION, directions[i].x, directions[i].y, shadow_render.shader_version, variant);
				shadow_render.shader.version_set_uniform(CanvasOcclusionShaderGLES3::Z_FAR, p_far, shadow_render.shader_version, variant);
			}
			_shadow_draw_occluder(draw, cull_mode, variant);
		}
	}

	_shadow_row_drawn(p_shadow_index, false, p_near, p_far);

	glBindVertexArray(0);
	// The depth only sorted this light's occluders. Each light clears its rows before drawing, so it need not be stored.
	RasterizerUtilGLES3::invalidate_framebuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT);
	glBindFramebuffer(GL_FRAMEBUFFER, GLES3::TextureStorage::system_fbo);
	glDepthMask(GL_FALSE);
	glDisable(GL_DEPTH_TEST);
	glDisable(GL_SCISSOR_TEST);
	glDisable(GL_CULL_FACE);
}

void RasterizerCanvasGLES3::light_update_directional_shadow(RID p_rid, int p_shadow_index, const Transform2D &p_light_xform, int p_light_mask, float p_cull_distance, const Rect2 &p_clip_rect, LightOccluderInstance *p_occluders) {
	GLES3::Config *config = GLES3::Config::get_singleton();

	CanvasLight *cl = canvas_light_owner.get_or_null(p_rid);
	ERR_FAIL_COND(!cl->shadow.enabled);

	_update_shadow_atlas();

	Vector2 light_dir = p_light_xform.columns[1].normalized();

	Vector2 center = p_clip_rect.get_center();

	float to_edge_distance = Math::abs(light_dir.dot(p_clip_rect.get_support(-light_dir)) - light_dir.dot(center));

	Vector2 from_pos = center - light_dir * (to_edge_distance + p_cull_distance);
	float distance = to_edge_distance * 2.0 + p_cull_distance;
	float half_size = p_clip_rect.size.length() * 0.5; //shadow length, must keep this no matter the angle

	cl->shadow.z_far = distance;
	cl->shadow.y_offset = float(p_shadow_index * 2 + 1) / float(MAX(shadow_render.rows.size(), 1u) * 2);

	Transform2D to_light_xform;

	to_light_xform[2] = from_pos;
	to_light_xform[1] = light_dir;
	to_light_xform[0] = -light_dir.orthogonal();

	to_light_xform.invert();

	Transform2D to_shadow;
	to_shadow.columns[0].x = 1.0 / -(half_size * 2.0);
	to_shadow.columns[2].x = 0.5;

	cl->shadow.directional_xform = to_shadow * to_light_xform;

	shadow_render.draws.clear();
	for (LightOccluderInstance *instance = p_occluders; instance; instance = instance->next) {
		OccluderPolygon *co = occluder_polygon_owner.get_or_null(instance->occluder);

		if (!co || co->vertex_array == 0 || !(p_light_mask & instance->light_mask)) {
			continue;
		}

		shadow_render.draws.push_back(_shadow_draw(*co, to_light_xform * instance->xform_cache));
	}

	if (_shadow_row_is_current(p_shadow_index, true, half_size, distance)) {
		return;
	}
	if (uint32_t(p_shadow_index) < shadow_render.rows.size()) {
		shadow_render.rows[p_shadow_index].valid = false;
	}

	glBindFramebuffer(GL_FRAMEBUFFER, state.shadow_fb);
	glViewport(0, p_shadow_index * 2, state.shadow_texture_size, 2);

	glDepthMask(GL_TRUE);
	glEnable(GL_DEPTH_TEST);
	glDepthFunc(GL_LESS);
	glDisable(GL_BLEND);

	glEnable(GL_SCISSOR_TEST);
	glScissor(0, p_shadow_index * 2, state.shadow_texture_size, 2);
	glClearColor(1.0, 1.0, 1.0, 1.0);
	RasterizerUtilGLES3::clear_depth(1.0);

	glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

	glCullFace(GL_BACK);
	glDisable(GL_CULL_FACE);
	RSE::CanvasOccluderPolygonCullMode cull_mode = RSE::CANVAS_OCCLUDER_POLYGON_CULL_DISABLED;

	CanvasOcclusionShaderGLES3::ShaderVariant variant = config->shadow_atlas_2d_float ? CanvasOcclusionShaderGLES3::MODE_SHADOW : CanvasOcclusionShaderGLES3::MODE_SHADOW_RGBA;
	bool success = shadow_render.shader.version_bind_shader(shadow_render.shader_version, variant);
	if (!success) {
		return;
	}

	Projection projection;
	projection.set_orthogonal(-half_size, half_size, -0.5, 0.5, 0.0, distance);
	projection = projection * Projection(Transform3D().looking_at(Vector3(0, 1, 0), Vector3(0, 0, -1)).affine_inverse());

	shadow_render.shader.version_set_uniform(CanvasOcclusionShaderGLES3::PROJECTION, projection, shadow_render.shader_version, variant);
	shadow_render.shader.version_set_uniform(CanvasOcclusionShaderGLES3::DIRECTION, 0.0, 1.0, shadow_render.shader_version, variant);
	shadow_render.shader.version_set_uniform(CanvasOcclusionShaderGLES3::Z_FAR, distance, shadow_render.shader_version, variant);

	for (const ShadowDraw &draw : shadow_render.draws) {
		_shadow_draw_occluder(draw, cull_mode, variant);
	}

	_shadow_row_drawn(p_shadow_index, true, half_size, distance);

	glBindVertexArray(0);
	// The depth only sorted this light's occluders. Each light clears its rows before drawing, so it need not be stored.
	RasterizerUtilGLES3::invalidate_framebuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT);
	glBindFramebuffer(GL_FRAMEBUFFER, GLES3::TextureStorage::system_fbo);
	glDepthMask(GL_FALSE);
	glDisable(GL_DEPTH_TEST);
	glDisable(GL_SCISSOR_TEST);
	glDisable(GL_CULL_FACE);
}

void RasterizerCanvasGLES3::_free_shadow_atlas() {
	if (state.shadow_fb != 0) {
		glDeleteFramebuffers(1, &state.shadow_fb);
		GLES3::Utilities::get_singleton()->texture_free_data(state.shadow_texture);
		glDeleteRenderbuffers(1, &state.shadow_depth_buffer);
		state.shadow_fb = 0;
		state.shadow_texture = 0;
		state.shadow_depth_buffer = 0;
	}
}

void RasterizerCanvasGLES3::_update_shadow_atlas() {
	GLES3::Config *config = GLES3::Config::get_singleton();

	if (state.shadow_fb == 0) {
		if (shadow_render.rows.is_empty()) {
			shadow_render.rows.resize(1);
		}
		for (ShadowRow &row : shadow_render.rows) {
			row.valid = false;
		}
		const int height = shadow_render.rows.size() * 2;

		glActiveTexture(GL_TEXTURE0);

		glGenFramebuffers(1, &state.shadow_fb);
		glBindFramebuffer(GL_FRAMEBUFFER, state.shadow_fb);

		glGenRenderbuffers(1, &state.shadow_depth_buffer);
		glBindRenderbuffer(GL_RENDERBUFFER, state.shadow_depth_buffer);
		glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH_COMPONENT24, state.shadow_texture_size, height);
		glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, state.shadow_depth_buffer);

		glGenTextures(1, &state.shadow_texture);
		glBindTexture(GL_TEXTURE_2D, state.shadow_texture);
		if (config->shadow_atlas_2d_float) {
			glTexImage2D(GL_TEXTURE_2D, 0, GL_R32F, state.shadow_texture_size, height, 0, GL_RED, GL_FLOAT, nullptr);
		} else {
			glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, state.shadow_texture_size, height, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
		}

		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_BASE_LEVEL, 0);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, 1);
		glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, state.shadow_texture, 0);

		GLenum status = glCheckFramebufferStatus(GL_FRAMEBUFFER);
		if (status != GL_FRAMEBUFFER_COMPLETE) {
			glDeleteFramebuffers(1, &state.shadow_fb);
			glDeleteTextures(1, &state.shadow_texture);
			glDeleteRenderbuffers(1, &state.shadow_depth_buffer);
			state.shadow_fb = 0;
			state.shadow_texture = 0;
			state.shadow_depth_buffer = 0;
			WARN_PRINT("Could not create CanvasItem shadow atlas, status: " + GLES3::TextureStorage::get_singleton()->get_framebuffer_error(status));
		}
		GLES3::Utilities::get_singleton()->texture_allocated_data(state.shadow_texture, state.shadow_texture_size * height * 4, "2D shadow atlas texture");
		glBindFramebuffer(GL_FRAMEBUFFER, GLES3::TextureStorage::system_fbo);
	}
}

void RasterizerCanvasGLES3::render_sdf(RID p_render_target, LightOccluderInstance *p_occluders) {
	GLSamplers::Scope samplers; // Release any this pass bound.
	GLES3::TextureStorage *texture_storage = GLES3::TextureStorage::get_singleton();

	GLuint fb = texture_storage->render_target_get_sdf_framebuffer(p_render_target);
	Rect2i rect = texture_storage->render_target_get_sdf_rect(p_render_target);

	Transform2D to_sdf;
	to_sdf.columns[0] *= rect.size.width;
	to_sdf.columns[1] *= rect.size.height;
	to_sdf.columns[2] = rect.position;

	Transform2D to_clip;
	to_clip.columns[0] *= 2.0;
	to_clip.columns[1] *= 2.0;
	to_clip.columns[2] = -Vector2(1.0, 1.0);

	to_clip = to_clip * to_sdf.affine_inverse();

	glBindFramebuffer(GL_FRAMEBUFFER, fb);
	glViewport(0, 0, rect.size.width, rect.size.height);

	glDepthMask(GL_FALSE);
	glDisable(GL_DEPTH_TEST);
	glDisable(GL_BLEND);
	glDisable(GL_CULL_FACE);
	glDisable(GL_SCISSOR_TEST);

	glClearColor(0.0, 0.0, 0.0, 0.0);
	glClear(GL_COLOR_BUFFER_BIT);

	CanvasOcclusionShaderGLES3::ShaderVariant variant = CanvasOcclusionShaderGLES3::MODE_SDF;
	bool success = shadow_render.shader.version_bind_shader(shadow_render.shader_version, variant);
	if (!success) {
		return;
	}

	shadow_render.shader.version_set_uniform(CanvasOcclusionShaderGLES3::PROJECTION, Projection(), shadow_render.shader_version, variant);
	shadow_render.shader.version_set_uniform(CanvasOcclusionShaderGLES3::DIRECTION, 0.0, 0.0, shadow_render.shader_version, variant);
	shadow_render.shader.version_set_uniform(CanvasOcclusionShaderGLES3::Z_FAR, 0.0, shadow_render.shader_version, variant);

	LightOccluderInstance *instance = p_occluders;

	while (instance) {
		OccluderPolygon *oc = occluder_polygon_owner.get_or_null(instance->occluder);

		if (!oc || oc->sdf_vertex_array == 0 || !instance->sdf_collision) {
			instance = instance->next;
			continue;
		}

		Transform2D modelview = to_clip * instance->xform_cache;
		shadow_render.shader.version_set_uniform(CanvasOcclusionShaderGLES3::MODELVIEW1, modelview.columns[0][0], modelview.columns[1][0], 0, modelview.columns[2][0], shadow_render.shader_version, variant);
		shadow_render.shader.version_set_uniform(CanvasOcclusionShaderGLES3::MODELVIEW2, modelview.columns[0][1], modelview.columns[1][1], 0, modelview.columns[2][1], shadow_render.shader_version, variant);

		glBindVertexArray(oc->sdf_vertex_array);
		glDrawElements(oc->sdf_is_lines ? GL_LINES : GL_TRIANGLES, oc->sdf_index_count, GL_UNSIGNED_INT, nullptr);

		instance = instance->next;
	}

	texture_storage->render_target_sdf_process(p_render_target); //done rendering, process it
	glBindVertexArray(0);
	glBindFramebuffer(GL_FRAMEBUFFER, GLES3::TextureStorage::system_fbo);
}

RID RasterizerCanvasGLES3::occluder_polygon_create() {
	OccluderPolygon occluder;

	return occluder_polygon_owner.make_rid(occluder);
}

void RasterizerCanvasGLES3::occluder_polygon_set_shape(RID p_occluder, const Vector<Vector2> &p_points, bool p_closed) {
	OccluderPolygon *oc = occluder_polygon_owner.get_or_null(p_occluder);
	ERR_FAIL_NULL(oc);

	Vector<Vector2> lines;

	if (p_points.size()) {
		int lc = p_points.size() * 2;

		lines.resize(lc - (p_closed ? 0 : 2));
		{
			Vector2 *w = lines.ptrw();
			const Vector2 *r = p_points.ptr();

			int max = lc / 2;
			if (!p_closed) {
				max--;
			}
			for (int i = 0; i < max; i++) {
				Vector2 a = r[i];
				Vector2 b = r[(i + 1) % (lc / 2)];
				w[i * 2 + 0] = a;
				w[i * 2 + 1] = b;
			}
		}
	}

	oc->shape_version = ++shadow_render.shape_versions;

	if (oc->line_point_count != lines.size() && oc->vertex_array != 0) {
		glDeleteVertexArrays(1, &oc->vertex_array);
		GLES3::Utilities::get_singleton()->buffer_free_data(oc->vertex_buffer);
		GLES3::Utilities::get_singleton()->buffer_free_data(oc->index_buffer);

		oc->vertex_array = 0;
		oc->vertex_buffer = 0;
		oc->index_buffer = 0;
	}

	if (lines.size()) {
		Vector<uint8_t> geometry;
		Vector<uint8_t> indices;
		int lc = lines.size();

		geometry.resize(lc * 6 * sizeof(float));
		indices.resize(lc * 3 * sizeof(uint16_t));

		{
			uint8_t *vw = geometry.ptrw();
			float *vwptr = reinterpret_cast<float *>(vw);
			uint8_t *iw = indices.ptrw();
			uint16_t *iwptr = (uint16_t *)iw;

			const Vector2 *lr = lines.ptr();

			const int POLY_HEIGHT = 16384;

			for (int i = 0; i < lc / 2; i++) {
				vwptr[i * 12 + 0] = lr[i * 2 + 0].x;
				vwptr[i * 12 + 1] = lr[i * 2 + 0].y;
				vwptr[i * 12 + 2] = POLY_HEIGHT;

				vwptr[i * 12 + 3] = lr[i * 2 + 1].x;
				vwptr[i * 12 + 4] = lr[i * 2 + 1].y;
				vwptr[i * 12 + 5] = POLY_HEIGHT;

				vwptr[i * 12 + 6] = lr[i * 2 + 1].x;
				vwptr[i * 12 + 7] = lr[i * 2 + 1].y;
				vwptr[i * 12 + 8] = -POLY_HEIGHT;

				vwptr[i * 12 + 9] = lr[i * 2 + 0].x;
				vwptr[i * 12 + 10] = lr[i * 2 + 0].y;
				vwptr[i * 12 + 11] = -POLY_HEIGHT;

				iwptr[i * 6 + 0] = i * 4 + 0;
				iwptr[i * 6 + 1] = i * 4 + 1;
				iwptr[i * 6 + 2] = i * 4 + 2;

				iwptr[i * 6 + 3] = i * 4 + 2;
				iwptr[i * 6 + 4] = i * 4 + 3;
				iwptr[i * 6 + 5] = i * 4 + 0;
			}
		}

		if (oc->vertex_array == 0) {
			oc->line_point_count = lc;
			glGenVertexArrays(1, &oc->vertex_array);
			glBindVertexArray(oc->vertex_array);
			glGenBuffers(1, &oc->vertex_buffer);
			glBindBuffer(GL_ARRAY_BUFFER, oc->vertex_buffer);

			GLES3::Utilities::get_singleton()->buffer_allocate_data(GL_ARRAY_BUFFER, oc->vertex_buffer, lc * 6 * sizeof(float), geometry.ptr(), GL_STATIC_DRAW, "Occluder polygon vertex buffer");

			glEnableVertexAttribArray(RSE::ARRAY_VERTEX);
			glVertexAttribPointer(RSE::ARRAY_VERTEX, 3, GL_FLOAT, GL_FALSE, 3 * sizeof(float), nullptr);

			glGenBuffers(1, &oc->index_buffer);
			glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, oc->index_buffer);
			GLES3::Utilities::get_singleton()->buffer_allocate_data(GL_ELEMENT_ARRAY_BUFFER, oc->index_buffer, 3 * lc * sizeof(uint16_t), indices.ptr(), GL_STATIC_DRAW, "Occluder polygon index buffer");

			glBindVertexArray(0);
		} else {
			glBindBuffer(GL_ARRAY_BUFFER, oc->vertex_buffer);
			glBufferData(GL_ARRAY_BUFFER, lc * 6 * sizeof(float), geometry.ptr(), GL_STATIC_DRAW);
			glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, oc->index_buffer);
			glBufferData(GL_ELEMENT_ARRAY_BUFFER, 3 * lc * sizeof(uint16_t), indices.ptr(), GL_STATIC_DRAW);
			glBindBuffer(GL_ARRAY_BUFFER, 0);
			glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, 0);
		}
	}

	// sdf

	Vector<int> sdf_indices;

	if (p_points.size()) {
		if (p_closed) {
			sdf_indices = Geometry2D::triangulate_polygon(p_points);
			oc->sdf_is_lines = false;
		} else {
			int max = p_points.size();
			sdf_indices.resize(max * 2);

			int *iw = sdf_indices.ptrw();
			for (int i = 0; i < max; i++) {
				iw[i * 2 + 0] = i;
				iw[i * 2 + 1] = (i + 1) % max;
			}
			oc->sdf_is_lines = true;
		}
	}

	if (oc->sdf_index_count != sdf_indices.size() && oc->sdf_point_count != p_points.size() && oc->sdf_vertex_array != 0) {
		glDeleteVertexArrays(1, &oc->sdf_vertex_array);
		GLES3::Utilities::get_singleton()->buffer_free_data(oc->sdf_vertex_buffer);
		GLES3::Utilities::get_singleton()->buffer_free_data(oc->sdf_index_buffer);

		oc->sdf_vertex_array = 0;
		oc->sdf_vertex_buffer = 0;
		oc->sdf_index_buffer = 0;

		oc->sdf_index_count = sdf_indices.size();
		oc->sdf_point_count = p_points.size();
	}

	// The GI capture draws a closed polygon's triangles, and lines for an open one or one that does not triangulate.
	const bool gi_triangles = p_closed && !sdf_indices.is_empty();
	oc->gi_points = gi_triangles ? p_points : Vector<Vector2>();
	oc->gi_triangles = gi_triangles ? sdf_indices : Vector<int>();
	oc->gi_segments = gi_triangles ? Vector<Vector2>() : lines;

	if (sdf_indices.size()) {
		if (oc->sdf_vertex_array == 0) {
			oc->sdf_index_count = sdf_indices.size();
			oc->sdf_point_count = p_points.size();
			glGenVertexArrays(1, &oc->sdf_vertex_array);
			glBindVertexArray(oc->sdf_vertex_array);
			glGenBuffers(1, &oc->sdf_vertex_buffer);
			glBindBuffer(GL_ARRAY_BUFFER, oc->sdf_vertex_buffer);

			GLES3::Utilities::get_singleton()->buffer_allocate_data(GL_ARRAY_BUFFER, oc->sdf_vertex_buffer, oc->sdf_point_count * 2 * sizeof(float), p_points.ptr(), GL_STATIC_DRAW, "Occluder polygon SDF vertex buffer");

			glEnableVertexAttribArray(RSE::ARRAY_VERTEX);
			glVertexAttribPointer(RSE::ARRAY_VERTEX, 2, GL_FLOAT, GL_FALSE, 2 * sizeof(float), nullptr);

			glGenBuffers(1, &oc->sdf_index_buffer);
			glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, oc->sdf_index_buffer);
			GLES3::Utilities::get_singleton()->buffer_allocate_data(GL_ELEMENT_ARRAY_BUFFER, oc->sdf_index_buffer, oc->sdf_index_count * sizeof(uint32_t), sdf_indices.ptr(), GL_STATIC_DRAW, "Occluder polygon SDF index buffer");

			glBindVertexArray(0);
		} else {
			glBindBuffer(GL_ARRAY_BUFFER, oc->sdf_vertex_buffer);
			glBufferData(GL_ARRAY_BUFFER, p_points.size() * 2 * sizeof(float), p_points.ptr(), GL_STATIC_DRAW);
			glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, oc->sdf_index_buffer);
			glBufferData(GL_ELEMENT_ARRAY_BUFFER, sdf_indices.size() * sizeof(uint32_t), sdf_indices.ptr(), GL_STATIC_DRAW);
			glBindBuffer(GL_ARRAY_BUFFER, 0);
			glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, 0);
		}
	}
}

void RasterizerCanvasGLES3::occluder_polygon_set_cull_mode(RID p_occluder, RSE::CanvasOccluderPolygonCullMode p_mode) {
	OccluderPolygon *oc = occluder_polygon_owner.get_or_null(p_occluder);
	ERR_FAIL_NULL(oc);
	oc->cull_mode = p_mode;
}

void RasterizerCanvasGLES3::set_shadow_texture_size(int p_size) {
	GLES3::Config *config = GLES3::Config::get_singleton();
	p_size = Math::nearest_power_of_2_templated(p_size);

	if (p_size > config->max_texture_size) {
		p_size = config->max_texture_size;
		WARN_PRINT("Attempting to set CanvasItem shadow atlas size to " + itos(p_size) + " which is beyond limit of " + itos(config->max_texture_size) + "supported by hardware.");
	}

	if (p_size == state.shadow_texture_size) {
		return;
	}
	state.shadow_texture_size = p_size;

	_free_shadow_atlas();
	_update_shadow_atlas();
}

bool RasterizerCanvasGLES3::free(RID p_rid) {
	if (canvas_light_owner.owns(p_rid)) {
		CanvasLight *cl = canvas_light_owner.get_or_null(p_rid);
		ERR_FAIL_NULL_V(cl, false);
		canvas_light_owner.free(p_rid);
	} else if (occluder_polygon_owner.owns(p_rid)) {
		occluder_polygon_set_shape(p_rid, Vector<Vector2>(), false);
		occluder_polygon_owner.free(p_rid);
	} else {
		return false;
	}

	return true;
}

void RasterizerCanvasGLES3::update() {
}

void RasterizerCanvasGLES3::canvas_begin(RID p_to_render_target, bool p_to_backbuffer, bool p_backbuffer_has_mipmaps) {
	GLES3::TextureStorage *texture_storage = GLES3::TextureStorage::get_singleton();
	GLES3::Config *config = GLES3::Config::get_singleton();

	GLES3::RenderTarget *render_target = texture_storage->get_render_target(p_to_render_target);

	if (p_to_backbuffer) {
		glBindFramebuffer(GL_FRAMEBUFFER, render_target->backbuffer_fbo);
		glActiveTexture(GL_TEXTURE0 + config->renderer_texture_unit_end - 4);
		GLES3::Texture *tex = texture_storage->get_texture(texture_storage->texture_gl_get_default(GLES3::DEFAULT_GL_TEXTURE_WHITE));
		glBindTexture(GL_TEXTURE_2D, tex->tex_id);
	} else {
		glBindFramebuffer(GL_FRAMEBUFFER, render_target->fbo);
		glActiveTexture(GL_TEXTURE0 + config->renderer_texture_unit_end - 4);
		glBindTexture(GL_TEXTURE_2D, render_target->backbuffer);
		if (render_target->backbuffer != 0) {
			glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, p_backbuffer_has_mipmaps ? render_target->mipmap_count - 1 : 0);
		}
	}

	if (render_target->is_transparent || p_to_backbuffer) {
		state.transparent_render_target = true;
		glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
	} else {
		state.transparent_render_target = false;
		glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ZERO, GL_ONE);
	}

	if (render_target && render_target->clear_requested) {
		const Color col = render_target->linear_capable ? render_target->clear_color.srgb_to_linear() : render_target->clear_color;
		render_target->holds_linear = render_target->linear_capable;
		glClearColor(col.r, col.g, col.b, render_target->is_transparent ? col.a : 1.0f);

		glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);
		render_target->clear_requested = false;
	}

	glActiveTexture(GL_TEXTURE0);
	GLES3::Texture *tex = texture_storage->get_texture(texture_storage->texture_gl_get_default(GLES3::DEFAULT_GL_TEXTURE_WHITE));
	glBindTexture(GL_TEXTURE_2D, tex->tex_id);
}

void RasterizerCanvasGLES3::_bind_canvas_texture(RID p_texture, RSE::CanvasItemTextureFilter p_base_filter, RSE::CanvasItemTextureRepeat p_base_repeat) {
	GLES3::TextureStorage *texture_storage = GLES3::TextureStorage::get_singleton();
	GLES3::Config *config = GLES3::Config::get_singleton();

	if (p_texture == RID()) {
		p_texture = default_canvas_texture;
	}

	if (state.current_tex == p_texture && state.current_filter_mode == p_base_filter && state.current_repeat_mode == p_base_repeat) {
		return;
	}

	state.current_tex = p_texture;
	state.current_filter_mode = p_base_filter;
	state.current_repeat_mode = p_base_repeat;

	GLES3::CanvasTexture *ct = nullptr;

	GLES3::Texture *t = texture_storage->get_texture(p_texture);

	if (t) {
		ERR_FAIL_NULL(t->canvas_texture);
		ct = t->canvas_texture;
		if (t->render_target) {
			t->render_target->used_in_frame = true;
		}
	} else {
		ct = texture_storage->get_canvas_texture(p_texture);
	}

	if (!ct) {
		// Invalid Texture RID.
		_bind_canvas_texture(default_canvas_texture, p_base_filter, p_base_repeat);
		return;
	}

	RSE::CanvasItemTextureFilter filter = ct->texture_filter != RSE::CANVAS_ITEM_TEXTURE_FILTER_DEFAULT ? ct->texture_filter : p_base_filter;
	ERR_FAIL_COND(filter == RSE::CANVAS_ITEM_TEXTURE_FILTER_DEFAULT);

	RSE::CanvasItemTextureRepeat repeat = ct->texture_repeat != RSE::CANVAS_ITEM_TEXTURE_REPEAT_DEFAULT ? ct->texture_repeat : p_base_repeat;
	ERR_FAIL_COND(repeat == RSE::CANVAS_ITEM_TEXTURE_REPEAT_DEFAULT);

	GLES3::Texture *texture = texture_storage->get_texture(ct->diffuse);

	if (!texture) {
		GLES3::Texture *tex = texture_storage->get_texture(texture_storage->texture_gl_get_default(GLES3::DEFAULT_GL_TEXTURE_WHITE));
		glActiveTexture(GL_TEXTURE0);
		glBindTexture(GL_TEXTURE_2D, tex->tex_id);
	} else {
		glActiveTexture(GL_TEXTURE0);
		texture->gl_bind(GL_TEXTURE_2D, filter, repeat);
		if (texture->render_target) {
			texture->render_target->used_in_frame = true;
		}
	}

	GLES3::Texture *normal_map = texture_storage->get_texture(ct->normal_map);

	if (!normal_map) {
		// The unit keeps the default from the texture before.
		if (!(state.default_maps_bound & State::DEFAULT_NORMAL_BOUND)) {
			glActiveTexture(GL_TEXTURE0 + config->renderer_texture_unit_end - 6);
			GLES3::Texture *tex = texture_storage->get_texture(texture_storage->texture_gl_get_default(GLES3::DEFAULT_GL_TEXTURE_NORMAL));
			glBindTexture(GL_TEXTURE_2D, tex->tex_id);
			state.default_maps_bound |= State::DEFAULT_NORMAL_BOUND;
			state.stats.map_binds++;
		}
	} else {
		state.default_maps_bound &= ~State::DEFAULT_NORMAL_BOUND;
		state.stats.map_binds++;
		glActiveTexture(GL_TEXTURE0 + config->renderer_texture_unit_end - 6);
		normal_map->gl_bind(GL_TEXTURE_2D, filter, repeat);
		if (normal_map->render_target) {
			normal_map->render_target->used_in_frame = true;
		}
	}

	GLES3::Texture *specular_map = texture_storage->get_texture(ct->specular);

	if (!specular_map) {
		// The unit keeps the default from the texture before.
		if (!(state.default_maps_bound & State::DEFAULT_SPECULAR_BOUND)) {
			glActiveTexture(GL_TEXTURE0 + config->renderer_texture_unit_end - 7);
			GLES3::Texture *tex = texture_storage->get_texture(texture_storage->texture_gl_get_default(GLES3::DEFAULT_GL_TEXTURE_WHITE));
			glBindTexture(GL_TEXTURE_2D, tex->tex_id);
			state.default_maps_bound |= State::DEFAULT_SPECULAR_BOUND;
			state.stats.map_binds++;
		}
	} else {
		state.default_maps_bound &= ~State::DEFAULT_SPECULAR_BOUND;
		state.stats.map_binds++;
		glActiveTexture(GL_TEXTURE0 + config->renderer_texture_unit_end - 7);
		specular_map->gl_bind(GL_TEXTURE_2D, filter, repeat);
		if (specular_map->render_target) {
			specular_map->render_target->used_in_frame = true;
		}
	}

	GLES3::Texture *emission_map = texture_storage->get_texture(ct->emission_map);

	if (!emission_map) {
		// The unit keeps the default from the texture before.
		if (!(state.default_maps_bound & State::DEFAULT_EMISSION_BOUND)) {
			glActiveTexture(GL_TEXTURE0 + config->renderer_texture_unit_end - 9);
			GLES3::Texture *tex = texture_storage->get_texture(texture_storage->texture_gl_get_default(GLES3::DEFAULT_GL_TEXTURE_BLACK));
			glBindTexture(GL_TEXTURE_2D, tex->tex_id);
			state.default_maps_bound |= State::DEFAULT_EMISSION_BOUND;
			state.stats.map_binds++;
		}
	} else {
		state.default_maps_bound &= ~State::DEFAULT_EMISSION_BOUND;
		state.stats.map_binds++;
		glActiveTexture(GL_TEXTURE0 + config->renderer_texture_unit_end - 9);
		emission_map->gl_bind(GL_TEXTURE_2D, filter, repeat);
		if (emission_map->render_target) {
			emission_map->render_target->used_in_frame = true;
		}
	}
}

void RasterizerCanvasGLES3::_prepare_canvas_texture(RID p_texture, RSE::CanvasItemTextureFilter p_base_filter, RSE::CanvasItemTextureRepeat p_base_repeat, uint32_t &r_index, Size2 &r_texpixel_size) {
	// What the texture puts in the batch is the same for every command that shares it, so it is looked up once for a batch
	// (a page of text is one command for each glyph).
	Batch &batch = state.canvas_instance_batches[state.current_batch_index];
	if (!batch.texture_prepared || batch.prepared_tex != p_texture) {
		_resolve_canvas_texture(p_texture, batch);
		batch.texture_prepared = true;
		batch.prepared_tex = p_texture;
		if (state.replay_capture) {
			state.replay_capture->textures.push_back({ p_texture, batch.flags & REPLAY_TEXTURE_FLAGS, batch.specular_shininess, batch.emission_energy, batch.texpixel_size });
		}
	}

	r_texpixel_size = batch.texpixel_size;
	state.instance_data_array[r_index].color_texture_pixel_size[0] = r_texpixel_size.x;
	state.instance_data_array[r_index].color_texture_pixel_size[1] = r_texpixel_size.y;
}

void RasterizerCanvasGLES3::_resolve_canvas_texture(RID p_texture, Batch &r_batch) {
	GLES3::TextureStorage *texture_storage = GLES3::TextureStorage::get_singleton();
	state.stats.texture_resolves++;

	if (p_texture == RID()) {
		p_texture = default_canvas_texture;
	}

	GLES3::CanvasTexture *ct = nullptr;

	GLES3::Texture *t = texture_storage->get_texture(p_texture);

	if (t) {
		//regular texture
		if (!t->canvas_texture) {
			t->canvas_texture = memnew(GLES3::CanvasTexture);
			t->canvas_texture->diffuse = p_texture;
		}

		ct = t->canvas_texture;
	} else {
		ct = texture_storage->get_canvas_texture(p_texture);
	}

	if (!ct) {
		// Invalid Texture RID.
		_resolve_canvas_texture(default_canvas_texture, r_batch);
		return;
	}

	GLES3::Texture *texture = texture_storage->get_texture(ct->diffuse);
	Size2i size_cache;

	// Cache default white resource ID.
	const RID default_texture_id = texture_storage->texture_gl_get_default(GLES3::DEFAULT_GL_TEXTURE_WHITE);

	// If no texture is assigned, assign default white.
	if (!texture) {
		ct->diffuse = default_texture_id;
	}

	// Enforce a 1x1 size if default white texture.
	size_cache = ct->diffuse == default_texture_id ? Size2i(1, 1) : Size2i(texture->width, texture->height);

	GLES3::Texture *normal_map = texture_storage->get_texture(ct->normal_map);

	if (ct->specular_color.a < 0.999) {
		r_batch.flags |= BATCH_FLAGS_DEFAULT_SPECULAR_MAP_USED;
	} else {
		r_batch.flags &= ~BATCH_FLAGS_DEFAULT_SPECULAR_MAP_USED;
	}

	if (normal_map) {
		r_batch.flags |= BATCH_FLAGS_DEFAULT_NORMAL_MAP_USED;
	} else {
		r_batch.flags &= ~BATCH_FLAGS_DEFAULT_NORMAL_MAP_USED;
	}

	const GLES3::Texture *emission_map = texture_storage->get_texture(ct->emission_map);
	if (emission_map) {
		r_batch.flags |= BATCH_FLAGS_DEFAULT_EMISSION_MAP_USED;
	} else {
		r_batch.flags &= ~BATCH_FLAGS_DEFAULT_EMISSION_MAP_USED;
	}

	// Which of the two hold sRGB-encoded colors: only a shader drawing into a linear (HDR 2D) target reads these.
	r_batch.flags &= ~(BATCH_FLAGS_TEXTURE_SRGB | BATCH_FLAGS_EMISSION_SRGB);
	if (state.linear_colors) {
		if (texture && GLES3::TextureStorage::texture_holds_srgb(*texture)) {
			r_batch.flags |= BATCH_FLAGS_TEXTURE_SRGB;
		}
		if (emission_map && GLES3::TextureStorage::texture_holds_srgb(*emission_map)) {
			r_batch.flags |= BATCH_FLAGS_EMISSION_SRGB;
		}
	}
	r_batch.emission_energy = ct->emission_energy;

	r_batch.specular_shininess = uint32_t(CLAMP(ct->specular_color.a * 255.0, 0, 255)) << 24;
	r_batch.specular_shininess |= uint32_t(CLAMP(ct->specular_color.b * 255.0, 0, 255)) << 16;
	r_batch.specular_shininess |= uint32_t(CLAMP(ct->specular_color.g * 255.0, 0, 255)) << 8;
	r_batch.specular_shininess |= uint32_t(CLAMP(ct->specular_color.r * 255.0, 0, 255));

	r_batch.texpixel_size = Size2(1.0 / float(size_cache.x), 1.0 / float(size_cache.y));
}

// What can change behind a texture's RID and keep it out of a batch of several: it is gone, or it has a filter or repeat
// of its own, which only a batch of that texture alone is drawn with.
bool RasterizerCanvasGLES3::_can_keep_sharing(RID p_texture) const {
	if (p_texture == RID()) {
		return true;
	}
	GLES3::TextureStorage *texture_storage = GLES3::TextureStorage::get_singleton();
	GLES3::Texture *t = texture_storage->get_texture(p_texture);
	GLES3::CanvasTexture *ct = t ? t->canvas_texture : texture_storage->get_canvas_texture(p_texture);
	if (!t && !ct) {
		return false;
	}
	return !ct || (ct->texture_filter == RSE::CANVAS_ITEM_TEXTURE_FILTER_DEFAULT && ct->texture_repeat == RSE::CANVAS_ITEM_TEXTURE_REPEAT_DEFAULT);
}

// Whether `p_texture` can be one of the several textures of `p_batch`: what it puts in the batch is what every slot has
// (no maps of its own, the same shininess and color space), and it is sampled as the batch is, without mipmaps.
bool RasterizerCanvasGLES3::_can_share_batch(RID p_texture, const Batch &p_batch, Size2 &r_texpixel_size) {
	if (!_can_keep_sharing(p_texture)) {
		return false;
	}

	Batch resolved;
	_resolve_canvas_texture(p_texture, resolved);
	r_texpixel_size = resolved.texpixel_size;
	const uint32_t maps = BATCH_FLAGS_DEFAULT_NORMAL_MAP_USED | BATCH_FLAGS_DEFAULT_EMISSION_MAP_USED;
	const bool can = !(resolved.flags & maps) && resolved.flags == p_batch.flags && resolved.specular_shininess == p_batch.specular_shininess;
	if (can && state.replay_capture) {
		// A replay (task 917) checks every texture of a batch, not only the one `_prepare_canvas_texture()` resolved.
		state.replay_capture->textures.push_back({ p_texture, resolved.flags & REPLAY_TEXTURE_FLAGS, resolved.specular_shininess, resolved.emission_energy, resolved.texpixel_size, true });
	}
	return can;
}

// The slot `p_texture` has in the current batch, which takes it on if it can; -1 if it cannot.
int RasterizerCanvasGLES3::_join_batch_texture(Batch &r_batch, RID p_texture) {
	if (data.batch_texture_slots < 2 || (r_batch.filter != RSE::CANVAS_ITEM_TEXTURE_FILTER_NEAREST && r_batch.filter != RSE::CANVAS_ITEM_TEXTURE_FILTER_LINEAR)) {
		return -1;
	}
	for (uint32_t i = 0; i < r_batch.texture_count; i++) {
		if (state.batch_textures[r_batch.textures_start + i] == p_texture) {
			return i;
		}
	}
	if (r_batch.texture_count >= data.batch_texture_slots) {
		return -1;
	}
	Size2 first_size;
	Size2 size;
	if ((r_batch.texture_count == 0 && !_can_share_batch(r_batch.tex, r_batch, first_size)) || !_can_share_batch(p_texture, r_batch, size)) {
		return -1;
	}
	if (r_batch.texture_count == 0) {
		r_batch.textures_start = state.batch_textures.size();
		r_batch.slots_start = state.batch_slots.size();
		state.batch_textures.push_back(r_batch.tex);
		state.batch_texpixel_sizes.push_back(first_size);
		for (uint32_t i = 0; i < r_batch.instance_count; i++) {
			state.batch_slots.push_back(0);
		}
		r_batch.texture_count = 1;
		r_batch.specialization |= CanvasShaderGLES3::USE_MULTI_TEXTURE;
	}
	state.batch_textures.push_back(p_texture);
	state.batch_texpixel_sizes.push_back(size);
	return r_batch.texture_count++;
}

// Puts a batch's texture of slot 1 or above on the unit of the same number (`texunit` in canvas.glsl). Those units are a
// material's, which `_render_items()` binds again after such a batch.
void RasterizerCanvasGLES3::_bind_batch_texture(uint32_t p_slot, RID p_texture, RSE::CanvasItemTextureFilter p_filter, RSE::CanvasItemTextureRepeat p_repeat) {
	GLES3::TextureStorage *texture_storage = GLES3::TextureStorage::get_singleton();
	if (p_texture == RID()) {
		p_texture = default_canvas_texture;
	}
	GLES3::Texture *t = texture_storage->get_texture(p_texture);
	GLES3::CanvasTexture *ct = t ? t->canvas_texture : texture_storage->get_canvas_texture(p_texture);
	ERR_FAIL_NULL(ct);
	GLES3::Texture *texture = texture_storage->get_texture(ct->diffuse);
	glActiveTexture(GL_TEXTURE0 + p_slot);
	if (texture) {
		texture->gl_bind(GL_TEXTURE_2D, p_filter, p_repeat);
		if (texture->render_target) {
			texture->render_target->used_in_frame = true;
		}
	} else {
		glBindTexture(GL_TEXTURE_2D, texture_storage->get_texture(texture_storage->texture_gl_get_default(GLES3::DEFAULT_GL_TEXTURE_WHITE))->tex_id);
	}
}

// A batch of several textures without its program: a draw for each run of instances of one texture, bound as the only one.
void RasterizerCanvasGLES3::_draw_texture_runs(const Batch &p_batch, RenderingServerTypes::RenderInfo *r_render_info) {
	glBindBuffer(GL_ARRAY_BUFFER, _batch_instance_buffer(p_batch));
	uint32_t first = 0;
	while (first < p_batch.instance_count) {
		const uint8_t slot = state.batch_slots[p_batch.slots_start + first];
		uint32_t end = first + 1;
		while (end < p_batch.instance_count && state.batch_slots[p_batch.slots_start + end] == slot) {
			end++;
		}
		_bind_canvas_texture(state.batch_textures[p_batch.textures_start + slot], p_batch.filter, p_batch.repeat);
		_set_instance_attribute_pointers((p_batch.start + first) * sizeof(InstanceData), false);
		glDrawElementsInstanced(GL_TRIANGLES, 6, GL_UNSIGNED_INT, nullptr, end - first);
		if (r_render_info) {
			r_render_info->info[RSE::VIEWPORT_RENDER_INFO_TYPE_CANVAS][RSE::VIEWPORT_RENDER_INFO_OBJECTS_IN_FRAME] += end - first;
			r_render_info->info[RSE::VIEWPORT_RENDER_INFO_TYPE_CANVAS][RSE::VIEWPORT_RENDER_INFO_PRIMITIVES_IN_FRAME] += 2 * (end - first);
			r_render_info->info[RSE::VIEWPORT_RENDER_INFO_TYPE_CANVAS][RSE::VIEWPORT_RENDER_INFO_DRAW_CALLS_IN_FRAME]++;
		}
		first = end;
	}
}

// All that `_record_item_commands()` reads of the gathered items (with no lights and no GI), but for their textures.
uint64_t RasterizerCanvasGLES3::_replay_signature(int p_item_count, const Transform2D &p_canvas_transform_inverse, bool p_to_backbuffer) const {
	GLES3::MaterialStorage *material_storage = GLES3::MaterialStorage::get_singleton();
	uint64_t h = 0x9E3779B97F4A7C15ULL;
	const auto mix = [&h](uint64_t p_value) {
		h = (h ^ p_value) * 0xD6E8FEB86659FD93ULL;
		h ^= h >> 32;
	};
	const auto mix_data = [&mix](const void *p_data, size_t p_size) {
		const uint8_t *bytes = static_cast<const uint8_t *>(p_data);
		for (size_t at = 0; at < p_size; at += sizeof(uint64_t)) {
			uint64_t word = 0;
			memcpy(&word, bytes + at, MIN(sizeof(uint64_t), p_size - at));
			mix(word);
		}
	};

	mix(p_item_count);
	mix_data(&p_canvas_transform_inverse, sizeof(Transform2D));
	mix(uint64_t(state.linear_colors) | (uint64_t(p_to_backbuffer) << 1) | (uint64_t(state.default_filter) << 8) | (uint64_t(state.default_repeat) << 16));

	RID last_material;
	uint64_t last_material_signature = 0;
	for (int i = 0; i < p_item_count; i++) {
		const Item *ci = items[i];
		mix(uint64_t(uintptr_t(ci)));
		mix(ci->commands_version);
		mix_data(&ci->final_transform, sizeof(Transform2D));
		mix_data(&ci->final_modulate, sizeof(Color));
		mix(uint64_t(uintptr_t(ci->final_clip_owner)));
		mix(uint64_t(ci->texture_filter) | (uint64_t(ci->texture_repeat) << 8) | (uint64_t(ci->use_canvas_group) << 16) | (uint64_t(ci->canvas_group ? ci->canvas_group->mode + 1 : 0) << 17) | (uint64_t(ci->beam_light != nullptr) << 24) | (uint64_t(uint32_t(ci->instance_allocated_shader_uniforms_offset)) << 32));
		if (ci->repeat_size.x || ci->repeat_size.y) {
			mix_data(&ci->repeat_size, sizeof(Point2));
			mix(ci->repeat_times);
			if (ci->repeat_source_item) {
				mix_data(&ci->repeat_source_item->final_transform, sizeof(Transform2D));
			}
		}

		const RID material = ci->material_owner == nullptr ? ci->material : ci->material_owner->material;
		if (material != last_material) {
			last_material = material;
			last_material_signature = 0;
			const GLES3::CanvasMaterialData *md = material.is_valid() ? static_cast<GLES3::CanvasMaterialData *>(material_storage->material_get_data(material, RSE::SHADER_CANVAS_ITEM)) : nullptr;
			if (md) {
				const GLES3::CanvasShaderData *shader = md->shader_data;
				last_material_signature = hash_murmur3_one_64(uint64_t(uintptr_t(md)));
				last_material_signature = (last_material_signature << 32) | hash_murmur3_one_64(uint64_t(uintptr_t(shader)));
				last_material_signature ^= (uint64_t(shader->vertex_input_mask) << 8) ^ (uint64_t(shader->blend_mode) << 4) ^ uint64_t(shader->valid) ^ (uint64_t(shader->link_failed) << 1) ^ (uint64_t(shader->version.is_valid()) << 2) ^ (uint64_t(shader->uses_vertex_id) << 3);
			}
		}
		mix(material.get_id());
		mix(last_material_signature);
	}
	return h;
}

bool RasterizerCanvasGLES3::_replay_textures_current(const ReplaySlot &p_slot) {
	const uint32_t resolves = state.stats.texture_resolves; // Looked up, but nothing is recorded from them.
	bool current = true;
	for (const ReplayTexture &texture : p_slot.textures) {
		Batch batch;
		_resolve_canvas_texture(texture.texture, batch);
		if (texture.shared && !_can_keep_sharing(texture.texture)) {
			current = false;
			break;
		}
		if ((batch.flags & REPLAY_TEXTURE_FLAGS) != texture.flags || batch.specular_shininess != texture.specular_shininess || batch.emission_energy != texture.emission_energy || batch.texpixel_size != texture.texpixel_size) {
			current = false;
			break;
		}
	}
	state.stats.texture_resolves = resolves;
	return current;
}

void RasterizerCanvasGLES3::_replay_release(ReplaySlot &p_slot) {
	if (p_slot.instance_buffer != 0) {
		GLES3::Utilities::get_singleton()->buffer_free_data(p_slot.instance_buffer);
		p_slot.instance_buffer = 0;
	}
	if (p_slot.run_array != 0) {
		glDeleteVertexArrays(1, &p_slot.run_array);
		glDeleteBuffers(2, p_slot.run_buffers);
		p_slot.run_array = 0;
	}
	p_slot.captured = false;
	p_slot.batches.clear();
	p_slot.polygon_draw_data.clear();
	p_slot.mesh_draw_data.clear();
	p_slot.batch_textures.clear();
	p_slot.batch_texpixel_sizes.clear();
	p_slot.batch_slots.clear();
	p_slot.textures.clear();
}

// Copies what was just recorded into the slot, before it is drawn (drawing changes the polygons' draw data).
void RasterizerCanvasGLES3::_replay_keep(ReplaySlot &p_slot, int p_item_count, uint32_t p_instance_count, uint32_t p_first_instance) {
	for (int i = 0; i < p_item_count; i++) {
		for (const Item::Command *c = items[i]->commands; c; c = c->next) {
			// A multimesh's format is read while it is recorded, particles and animation slices change with time.
			if (c->type == Item::Command::TYPE_MULTIMESH || c->type == Item::Command::TYPE_PARTICLES || c->type == Item::Command::TYPE_ANIMATION_SLICE) {
				p_slot.never = true;
				p_slot.textures.clear();
				return;
			}
		}
	}

	p_slot.batches = state.canvas_instance_batches;
	for (Batch &batch : p_slot.batches) {
		batch.start -= MIN(batch.start, p_first_instance); // The slot's buffer holds these instances alone.
		batch.instance_buffer_index = 0;
	}
	p_slot.polygon_draw_data = state.polygon_draw_data;
	p_slot.mesh_draw_data = state.mesh_draw_data;
	p_slot.batch_textures = state.batch_textures;
	p_slot.batch_texpixel_sizes = state.batch_texpixel_sizes;
	p_slot.batch_slots = state.batch_slots;

	glGenBuffers(1, &p_slot.instance_buffer);
	glBindBuffer(GL_ARRAY_BUFFER, p_slot.instance_buffer);
	GLES3::Utilities::get_singleton()->buffer_allocate_data(GL_ARRAY_BUFFER, p_slot.instance_buffer, MAX(p_instance_count, 1u) * sizeof(InstanceData), nullptr, GL_STATIC_DRAW, "2D replay instance buffer");
	glBufferSubData(GL_ARRAY_BUFFER, 0, p_instance_count * sizeof(InstanceData), state.instance_data_array);

	if (!state.polygon_run_indices.is_empty()) {
		_setup_polygon_run_array(p_slot.run_array, p_slot.run_buffers);
		glBindVertexArray(p_slot.run_array);
		glBindBuffer(GL_ARRAY_BUFFER, p_slot.run_buffers[0]);
		glBufferData(GL_ARRAY_BUFFER, state.polygon_run_vertices.size() * sizeof(float), state.polygon_run_vertices.ptr(), GL_STATIC_DRAW);
		glBufferData(GL_ELEMENT_ARRAY_BUFFER, state.polygon_run_indices.size() * sizeof(uint32_t), state.polygon_run_indices.ptr(), GL_STATIC_DRAW);
		glBindVertexArray(0);
	}
	glBindBuffer(GL_ARRAY_BUFFER, 0);
	p_slot.captured = true;
}

// Once a frame: a canvas not drawn for two frames gives its buffers back.
void RasterizerCanvasGLES3::_replay_free_unused(uint64_t p_frame) {
	LocalVector<uint64_t> unused;
	for (KeyValue<uint64_t, ReplaySlot> &slot : replay_slots) {
		if (p_frame - slot.value.frame > 2) {
			_replay_release(slot.value);
			unused.push_back(slot.key);
		}
	}
	for (const uint64_t key : unused) {
		replay_slots.erase(key);
	}
}

// With `--verbose`, what a canvas cost to record, each time it changes and no more than 32 times in a run.
void RasterizerCanvasGLES3::_print_stats() {
	if (stats_printed >= 32 || state.stats.texture_resolves == 0) {
		return;
	}
	const String line = vformat("Canvas (GLES3) stats: texture_resolves=%d light_tests=%d material_binds=%d map_binds=%d tiled_items=%d", state.stats.texture_resolves, state.light_grid.tests, state.stats.material_binds, state.stats.map_binds, state.tiled_items);
	if (line != last_stats) {
		last_stats = line;
		stats_printed++;
		print_line(line);
	}
}

void RasterizerCanvasGLES3::reset_canvas() {
	glDisable(GL_CULL_FACE);
	glDisable(GL_DEPTH_TEST);
	glDisable(GL_SCISSOR_TEST);
	glEnable(GL_BLEND);
	glBlendEquation(GL_FUNC_ADD);
	glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ZERO, GL_ONE);

	glActiveTexture(GL_TEXTURE0 + GLES3::Config::get_singleton()->renderer_texture_unit_end - 2);
	glBindTexture(GL_TEXTURE_2D, 0);
	glActiveTexture(GL_TEXTURE0 + GLES3::Config::get_singleton()->renderer_texture_unit_end - 3);
	glBindTexture(GL_TEXTURE_2D, 0);
	glActiveTexture(GL_TEXTURE0);

	glBindBuffer(GL_ARRAY_BUFFER, 0);
	glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, 0);
}

void RasterizerCanvasGLES3::draw_lens_distortion_rect(const Rect2 &p_rect, float p_k1, float p_k2, const Vector2 &p_eye_center, float p_oversample) {
}

RendererCanvasRender::PolygonID RasterizerCanvasGLES3::request_polygon(const Vector<int> &p_indices, const Vector<Point2> &p_points, const Vector<Color> &p_colors, const Vector<Point2> &p_uvs, const Vector<int> &p_bones, const Vector<float> &p_weights, int p_count) {
	// We interleave the vertex data into one big VBO to improve cache coherence
	uint32_t vertex_count = p_points.size();
	uint32_t stride = 2;
	if ((uint32_t)p_colors.size() == vertex_count) {
		stride += 4;
	}
	if ((uint32_t)p_uvs.size() == vertex_count) {
		stride += 2;
	}
	// Bones and weights are left out of the buffer: their attribute locations carry this renderer's instance data, so they could not reach the
	// shader. Such a polygon draws unskinned.

	PolygonBuffers pb;
	glGenBuffers(1, &pb.vertex_buffer);
	glGenVertexArrays(1, &pb.vertex_array);
	glBindVertexArray(pb.vertex_array);
	pb.count = vertex_count;
	pb.index_buffer = 0;

	uint32_t buffer_size = stride * p_points.size();

	Vector<uint8_t> polygon_buffer;
	polygon_buffer.resize(buffer_size * sizeof(float));
	{
		glBindBuffer(GL_ARRAY_BUFFER, pb.vertex_buffer);
		uint8_t *r = polygon_buffer.ptrw();
		float *fptr = reinterpret_cast<float *>(r);
		uint32_t base_offset = 0;
		{
			// Always uses vertex positions
			glEnableVertexAttribArray(RSE::ARRAY_VERTEX);
			glVertexAttribPointer(RSE::ARRAY_VERTEX, 2, GL_FLOAT, GL_FALSE, stride * sizeof(float), nullptr);
			const Vector2 *points_ptr = p_points.ptr();

			for (uint32_t i = 0; i < vertex_count; i++) {
				fptr[base_offset + i * stride + 0] = points_ptr[i].x;
				fptr[base_offset + i * stride + 1] = points_ptr[i].y;
			}

			base_offset += 2;
		}

		// Next add colors
		if ((uint32_t)p_colors.size() == vertex_count) {
			glEnableVertexAttribArray(RSE::ARRAY_COLOR);
			glVertexAttribPointer(RSE::ARRAY_COLOR, 4, GL_FLOAT, GL_FALSE, stride * sizeof(float), CAST_INT_TO_UCHAR_PTR(base_offset * sizeof(float)));

			const Color *color_ptr = p_colors.ptr();

			for (uint32_t i = 0; i < vertex_count; i++) {
				fptr[base_offset + i * stride + 0] = color_ptr[i].r;
				fptr[base_offset + i * stride + 1] = color_ptr[i].g;
				fptr[base_offset + i * stride + 2] = color_ptr[i].b;
				fptr[base_offset + i * stride + 3] = color_ptr[i].a;
			}
			base_offset += 4;
		} else {
			glDisableVertexAttribArray(RSE::ARRAY_COLOR);
			pb.color_disabled = true;
			pb.color = p_colors.size() == 1 ? p_colors[0] : Color(1.0, 1.0, 1.0, 1.0);
		}

		if ((uint32_t)p_uvs.size() == vertex_count) {
			glEnableVertexAttribArray(RSE::ARRAY_TEX_UV);
			glVertexAttribPointer(RSE::ARRAY_TEX_UV, 2, GL_FLOAT, GL_FALSE, stride * sizeof(float), CAST_INT_TO_UCHAR_PTR(base_offset * sizeof(float)));

			const Vector2 *uv_ptr = p_uvs.ptr();

			for (uint32_t i = 0; i < vertex_count; i++) {
				fptr[base_offset + i * stride + 0] = uv_ptr[i].x;
				fptr[base_offset + i * stride + 1] = uv_ptr[i].y;
			}

			base_offset += 2;
		} else {
			glDisableVertexAttribArray(RSE::ARRAY_TEX_UV);
		}

		glDisableVertexAttribArray(RSE::ARRAY_BONES);
		glDisableVertexAttribArray(RSE::ARRAY_WEIGHTS);

		ERR_FAIL_COND_V(base_offset != stride, 0);
		GLES3::Utilities::get_singleton()->buffer_allocate_data(GL_ARRAY_BUFFER, pb.vertex_buffer, vertex_count * stride * sizeof(float), polygon_buffer.ptr(), GL_STATIC_DRAW, "Polygon 2D vertex buffer");
	}

	bool may_run = vertex_count <= POLYGON_RUN_MAX_VERTICES && (p_indices.is_empty() || (p_count > 0 && p_count <= POLYGON_RUN_MAX_INDICES && p_count <= p_indices.size()));
	for (int i = 0; may_run && !p_indices.is_empty() && i < p_count; i++) {
		may_run = uint32_t(p_indices[i]) < vertex_count; // An index past the end would reach another polygon's vertices.
	}
	if (may_run) {
		pb.run_vertices.resize(vertex_count * POLYGON_RUN_SOURCE_FLOATS);
		for (uint32_t i = 0; i < vertex_count; i++) {
			float *v = pb.run_vertices.ptr() + i * POLYGON_RUN_SOURCE_FLOATS;
			const Color color = pb.color_disabled ? Color(1, 1, 1, 1) : p_colors[i];
			const Vector2 uv = (uint32_t)p_uvs.size() == vertex_count ? p_uvs[i] : Vector2();
			v[0] = p_points[i].x;
			v[1] = p_points[i].y;
			v[2] = color.r;
			v[3] = color.g;
			v[4] = color.b;
			v[5] = color.a;
			v[6] = uv.x;
			v[7] = uv.y;
		}
		if (!p_indices.is_empty()) {
			pb.run_indices.resize(p_count);
			for (int i = 0; i < p_count; i++) {
				pb.run_indices[i] = p_indices[i];
			}
		}
	}

	if (p_indices.size()) {
		//create indices, as indices were requested
		Vector<uint8_t> index_buffer;
		index_buffer.resize(p_count * sizeof(int32_t));
		{
			uint8_t *w = index_buffer.ptrw();
			memcpy(w, p_indices.ptr(), sizeof(int32_t) * p_count);
		}
		glGenBuffers(1, &pb.index_buffer);
		glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, pb.index_buffer);
		GLES3::Utilities::get_singleton()->buffer_allocate_data(GL_ELEMENT_ARRAY_BUFFER, pb.index_buffer, p_count * 4, index_buffer.ptr(), GL_STATIC_DRAW, "Polygon 2D index buffer");
		pb.count = p_count;
	}

	glBindVertexArray(0);
	glBindBuffer(GL_ARRAY_BUFFER, 0);
	glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, 0);

	PolygonID id = polygon_buffers.last_id++;

	polygon_buffers.polygons[id] = pb;

	return id;
}

void RasterizerCanvasGLES3::free_polygon(PolygonID p_polygon) {
	PolygonBuffers *pb_ptr = polygon_buffers.polygons.getptr(p_polygon);
	ERR_FAIL_NULL(pb_ptr);

	PolygonBuffers &pb = *pb_ptr;

	if (pb.index_buffer != 0) {
		GLES3::Utilities::get_singleton()->buffer_free_data(pb.index_buffer);
	}

	glDeleteVertexArrays(1, &pb.vertex_array);
	GLES3::Utilities::get_singleton()->buffer_free_data(pb.vertex_buffer);

	polygon_buffers.polygons.erase(p_polygon);
}

// Creates a new uniform buffer and uses it right away
void RasterizerCanvasGLES3::_setup_polygon_run_array(GLuint &r_array, GLuint *r_buffers) {
	glGenBuffers(2, r_buffers);
	glGenVertexArrays(1, &r_array);
	glBindVertexArray(r_array);
	glBindBuffer(GL_ARRAY_BUFFER, r_buffers[0]);
	glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, r_buffers[1]);
	const GLsizei stride = POLYGON_RUN_FLOATS * sizeof(float);
	const struct {
		GLuint location;
		GLint size;
		uint32_t offset;
	} attributes[4] = { { RSE::ARRAY_VERTEX, 2, 0 }, { RSE::ARRAY_COLOR, 4, 2 }, { RSE::ARRAY_TEX_UV, 2, 6 }, { 1, 1, 8 } };
	for (const auto &attribute : attributes) {
		glEnableVertexAttribArray(attribute.location);
		glVertexAttribPointer(attribute.location, attribute.size, GL_FLOAT, GL_FALSE, stride, CAST_INT_TO_UCHAR_PTR(attribute.offset * sizeof(float)));
	}
	glBindVertexArray(0);
	glBindBuffer(GL_ARRAY_BUFFER, 0);
	glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, 0);
}

RasterizerCanvasGLES3::InstanceBuffer RasterizerCanvasGLES3::_create_instance_buffer(uint32_t p_capacity) {
	InstanceBuffer buffer;
	buffer.capacity = p_capacity;
	glGenBuffers(1, &buffer.id);
	glBindBuffer(GL_ARRAY_BUFFER, buffer.id);
	GLES3::Utilities::get_singleton()->buffer_allocate_data(GL_ARRAY_BUFFER, buffer.id, p_capacity * sizeof(InstanceData), nullptr, GL_STREAM_DRAW, "2D Batch UBO");
	glBindBuffer(GL_ARRAY_BUFFER, 0);
	return buffer;
}

void RasterizerCanvasGLES3::_free_instance_buffer(const InstanceBuffer &p_buffer) {
	GLES3::Utilities::get_singleton()->buffer_free_data(p_buffer.id);
	if (p_buffer.texture != 0) {
		glDeleteTextures(1, &p_buffer.texture);
	}
}

// What to size for a frame of `p_used` instances: a power of two with room to spare, so that a buffer is not filled.
uint32_t RasterizerCanvasGLES3::_instances_to_allocate(uint32_t p_used) const {
	return MAX(Math::next_power_of_2(p_used + 1), uint32_t(MIN_INSTANCES));
}

// Moves to the next of the three data buffers, once a frame.
void RasterizerCanvasGLES3::_next_instance_frame(uint64_t p_frame) {
	const uint32_t used = state.instances_in_full_buffers + state.last_item_index;
	state.instances_peak = MAX(state.instances_peak, used);
	state.instances_wanted = MAX(state.instances_wanted, _instances_to_allocate(used));
	if (p_frame - state.instances_peak_frame >= SHRINK_AFTER_FRAMES) {
		state.instances_wanted = _instances_to_allocate(state.instances_peak);
		state.instances_peak = 0;
		state.instances_peak_frame = p_frame;
		if (state.instance_data_array_size > state.instances_wanted) {
			_resize_instance_data_array(MIN(state.instances_wanted, data.max_instances_per_buffer));
		}
	}

#ifndef WEB_ENABLED
	if (state.instance_frame != UINT64_MAX) {
		state.canvas_instance_data_buffers[state.current_data_buffer_index].fence = glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0);
	}
#endif
	state.instance_frame = p_frame;
	_replay_free_unused(p_frame);
	state.current_data_buffer_index = (state.current_data_buffer_index + 1) % state.canvas_instance_data_buffers.size();
	DataBuffer &db = state.canvas_instance_data_buffers[state.current_data_buffer_index];
#ifndef WEB_ENABLED
	// The buffers are written without synchronizing, so the GPU must be done with what was drawn from them two frames ago
	// (OpenGL can be that far behind). WebGL orders the writes itself and does not like waiting.
	if (db.fence != GLsync()) {
		glClientWaitSync(db.fence, GL_SYNC_FLUSH_COMMANDS_BIT, 100000000); // Wait for up to 100 ms.
		glDeleteSync(db.fence);
		db.fence = GLsync();
	}
#endif

	// One buffer of the size wanted; more only where that is past `item_buffer_size`.
	const uint32_t max_capacity = data.max_instances_per_buffer;
	const uint32_t capacity = MIN(state.instances_wanted, max_capacity);
	const uint32_t count = MAX(1u, Math::division_round_up(state.instances_wanted, max_capacity));
	while (db.instance_buffers.size() > count) {
		_free_instance_buffer(db.instance_buffers[db.instance_buffers.size() - 1]);
		db.instance_buffers.resize(db.instance_buffers.size() - 1);
	}
	for (InstanceBuffer &buffer : db.instance_buffers) {
		if (buffer.capacity != capacity) {
			_free_instance_buffer(buffer);
			buffer = _create_instance_buffer(capacity);
		}
	}

	state.current_instance_buffer_index = 0;
	state.instance_buffer_capacity = db.instance_buffers[0].capacity;
	state.instances_in_full_buffers = 0;
	state.last_item_index = 0;
	state.light_ubo_written = false;
}

// The current buffer is full: on to the next, which is made if this is the first frame to need it.
void RasterizerCanvasGLES3::_allocate_instance_buffer() {
	DataBuffer &db = state.canvas_instance_data_buffers[state.current_data_buffer_index];
	state.instances_in_full_buffers += state.instance_buffer_capacity;
	state.current_instance_buffer_index++;
	if (state.current_instance_buffer_index == db.instance_buffers.size()) {
		db.instance_buffers.push_back(_create_instance_buffer(MIN(state.instance_buffer_capacity * 2, data.max_instances_per_buffer)));
	}
	state.instance_buffer_capacity = db.instance_buffers[state.current_instance_buffer_index].capacity;
	state.last_item_index = 0;
}

void RasterizerCanvasGLES3::set_time(double p_time) {
	state.time = p_time;
}

RasterizerCanvasGLES3 *RasterizerCanvasGLES3::singleton = nullptr;

RasterizerCanvasGLES3 *RasterizerCanvasGLES3::get_singleton() {
	return singleton;
}

RasterizerCanvasGLES3::RasterizerCanvasGLES3() {
	singleton = this;
	// Prototype (task 945), not a registered setting: see webgpu_notes/pending/945.md.
	state.instance_data_from_texture = bool(ProjectSettings::get_singleton()->get_setting("rendering/gl_compatibility/prototype_canvas_instance_texture", false));
	GLES3::TextureStorage *texture_storage = GLES3::TextureStorage::get_singleton();
	GLES3::MaterialStorage *material_storage = GLES3::MaterialStorage::get_singleton();
	GLES3::Config *config = GLES3::Config::get_singleton();

	glVertexAttrib4f(RSE::ARRAY_COLOR, 1.0, 1.0, 1.0, 1.0);

	polygon_buffers.last_id = 1;
	// quad buffer
	{
		glGenBuffers(1, &data.canvas_quad_vertices);
		glBindBuffer(GL_ARRAY_BUFFER, data.canvas_quad_vertices);

		const float qv[8] = {
			0, 0,
			0, 1,
			1, 1,
			1, 0
		};

		glBufferData(GL_ARRAY_BUFFER, sizeof(float) * 8, qv, GL_STATIC_DRAW);

		glBindBuffer(GL_ARRAY_BUFFER, 0);

		glGenVertexArrays(1, &data.canvas_quad_array);
		glBindVertexArray(data.canvas_quad_array);
		glBindBuffer(GL_ARRAY_BUFFER, data.canvas_quad_vertices);
		glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, sizeof(float) * 2, nullptr);
		glEnableVertexAttribArray(0);
		if (!state.instance_data_from_texture) {
			_enable_instance_attributes(1);
		}
		glBindVertexArray(0);
		glBindBuffer(GL_ARRAY_BUFFER, 0); //unbind
	}

	if (config->max_uniform_buffer_size < 65536) {
		data.max_lights_per_render = 64;
	} else {
		data.max_lights_per_render = 256;
	}

	// Reserve 3 Uniform Buffers for instance data Frame N, N+1 and N+2
	data.max_instances_per_buffer = uint32_t(GLOBAL_GET("rendering/gl_compatibility/item_buffer_size"));
	// The largest polygon whose vertices are worth uploading each frame to save its draw call. A WebGL call crosses into
	// JavaScript and the browser checks it, so there it is worth it for every polygon that is copied at all. A native
	// driver draws a polygon from its own static buffer for less than it takes to copy a large one (task 1140).
#ifdef WEB_ENABLED
	data.polygon_run_upload_max_vertices = POLYGON_RUN_MAX_VERTICES;
#else
	data.polygon_run_upload_max_vertices = POLYGON_RUN_NATIVE_UPLOAD_MAX_VERTICES;
#endif
	// Textures to a batch (board task 916). A program samples up to 7 of the renderer's own besides (both light atlases,
	// three default maps, the tiled light lists and GI), within the device's budget. Not with the instance texture prototype,
	// whose draws say where they start by a uniform.
	data.batch_texture_slots = state.instance_data_from_texture ? 1 : uint32_t(CLAMP(MIN(int(GLOBAL_GET("rendering/gl_compatibility/max_batch_textures")), GLES3::Config::get_singleton()->texture_sample_budget - TILED_RENDERER_UNITS), 1, int(BATCH_TEXTURE_SLOTS)));
	state.instances_wanted = MIN_INSTANCES;
	state.canvas_instance_data_buffers.resize(3);
	state.canvas_instance_batches.reserve(200);

	for (int i = 0; i < 3; i++) {
		DataBuffer &db = state.canvas_instance_data_buffers[i];
		db.instance_buffers.push_back(_create_instance_buffer(MIN(uint32_t(MIN_INSTANCES), data.max_instances_per_buffer)));
		GLuint new_buffers[2];
		glGenBuffers(2, new_buffers);
		// Light uniform buffer.
		glBindBuffer(GL_UNIFORM_BUFFER, new_buffers[0]);
		GLES3::Utilities::get_singleton()->buffer_allocate_data(GL_UNIFORM_BUFFER, new_buffers[0], sizeof(LightUniform) * data.max_lights_per_render, nullptr, GL_STREAM_DRAW, "2D lights UBO[0]");
		// State buffer.
		glBindBuffer(GL_UNIFORM_BUFFER, new_buffers[1]);
		GLES3::Utilities::get_singleton()->buffer_allocate_data(GL_UNIFORM_BUFFER, new_buffers[1], sizeof(StateBuffer), nullptr, GL_STREAM_DRAW, "2D state UBO[0]");
		db.light_ubo = new_buffers[0];
		db.state_ubo = new_buffers[1];
	}
	glBindBuffer(GL_ARRAY_BUFFER, 0);
	glBindBuffer(GL_UNIFORM_BUFFER, 0);

	_resize_instance_data_array(MIN(uint32_t(MIN_INSTANCES), data.max_instances_per_buffer));
	state.light_uniforms = memnew_arr(LightUniform, data.max_lights_per_render);

	{
		const uint32_t indices[6] = { 0, 2, 1, 3, 2, 0 };
		glGenVertexArrays(1, &data.indexed_quad_array);
		glBindVertexArray(data.indexed_quad_array);
		glBindBuffer(GL_ARRAY_BUFFER, data.canvas_quad_vertices);
		glGenBuffers(1, &data.indexed_quad_buffer);
		glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, data.indexed_quad_buffer);
		glBufferData(GL_ELEMENT_ARRAY_BUFFER, sizeof(uint32_t) * 6, indices, GL_STATIC_DRAW);
		if (!state.instance_data_from_texture) {
			_enable_instance_attributes(1);
		}
		glBindVertexArray(0);
	}

	_setup_polygon_run_array(data.polygon_run_array, data.polygon_run_buffers);

	String global_defines;
	global_defines += "#define GLOBAL_SHADER_UNIFORM_TEXTURE_WIDTH_SHIFT " + itos(GLES3::GlobalShaderUniforms::TEXTURE_WIDTH_SHIFT) + "\n";
	global_defines += "#define MAX_LIGHTS " + itos(data.max_lights_per_render) + "\n";
	global_defines += "#define TILED_TILES_BASE " + itos(CanvasLighting2D::TILED_TILES_BASE) + "u\n";
	global_defines += "#define TILED_TILE_STRIDE " + itos(CanvasLighting2D::TILED_TILE_STRIDE) + "u\n";
	global_defines += "#define TILED_MAX_LIGHTS_PER_TILE " + itos(CanvasLighting2D::TILED_MAX_LIGHTS_PER_TILE) + "u\n";
	if (!GLES3::Config::get_singleton()->float_texture_supported) {
		global_defines += "#define SDF_PACKED\n"; // See sdf_inc.glsl.
	}

	GLES3::MaterialStorage::get_singleton()->shaders.canvas_shader.initialize(global_defines, 1);
	GLES3::MaterialStorage::get_singleton()->shaders.canvas_shader.canvas_programs = true;
	data.canvas_shader_default_version = GLES3::MaterialStorage::get_singleton()->shaders.canvas_shader.version_create();
	// Every 2D game draws with it: on the web the browser compiles it while the rest of the engine starts.
	const uint64_t float_shadows = GLES3::Config::get_singleton()->float_texture_supported ? 0 : uint64_t(CanvasShaderGLES3::USE_RGBA_SHADOWS);
	GLES3::MaterialStorage::get_singleton()->shaders.canvas_shader.version_begin_compile(data.canvas_shader_default_version, CanvasShaderGLES3::MODE_DEFAULT, CanvasShaderGLES3::DISABLE_LIGHTING | float_shadows);

	state.shadow_texture_size = GLOBAL_GET("rendering/2d/shadow_atlas/size");
	shadow_render.shader.initialize();
	shadow_render.shader.canvas_programs = true;
	shadow_render.shader_version = shadow_render.shader.version_create();

	{
		default_canvas_group_shader = material_storage->shader_allocate();
		material_storage->shader_initialize(default_canvas_group_shader);

		material_storage->shader_set_code(default_canvas_group_shader, R"(
// Default CanvasGroup shader.

shader_type canvas_item;
render_mode unshaded;

uniform sampler2D screen_texture : hint_screen_texture, repeat_disable, filter_nearest;

void fragment() {
	vec4 c = textureLod(screen_texture, SCREEN_UV, 0.0);

	if (c.a > 0.0001) {
		c.rgb /= c.a;
	}

	COLOR *= c;
}
)");
		default_canvas_group_material = material_storage->material_allocate();
		material_storage->material_initialize(default_canvas_group_material);

		material_storage->material_set_shader(default_canvas_group_material, default_canvas_group_shader);
	}

	{
		default_clip_children_shader = material_storage->shader_allocate();
		material_storage->shader_initialize(default_clip_children_shader);

		material_storage->shader_set_code(default_clip_children_shader, R"(
// Default clip children shader.

shader_type canvas_item;
render_mode unshaded;

uniform sampler2D screen_texture : hint_screen_texture, repeat_disable, filter_nearest;

void fragment() {
	vec4 c = textureLod(screen_texture, SCREEN_UV, 0.0);
	COLOR.rgb = c.rgb;
}
)");
		default_clip_children_material = material_storage->material_allocate();
		material_storage->material_initialize(default_clip_children_material);

		material_storage->material_set_shader(default_clip_children_material, default_clip_children_shader);
	}

	default_canvas_texture = texture_storage->canvas_texture_allocate();
	texture_storage->canvas_texture_initialize(default_canvas_texture);

	state.time = 0.0;
}

RasterizerCanvasGLES3::~RasterizerCanvasGLES3() {
	for (Item *item : gi_light_items) {
		memdelete(item);
	}
	gi_light_items.clear();
	if (canvas_gi) {
		memdelete(canvas_gi);
		canvas_gi = nullptr;
	}

	singleton = nullptr;

	GLES3::MaterialStorage *material_storage = GLES3::MaterialStorage::get_singleton();
	material_storage->shaders.canvas_shader.version_free(data.canvas_shader_default_version);
	shadow_render.shader.version_free(shadow_render.shader_version);
	material_storage->material_free(default_canvas_group_material);
	material_storage->shader_free(default_canvas_group_shader);
	material_storage->material_free(default_clip_children_material);
	material_storage->shader_free(default_clip_children_shader);
	singleton = nullptr;

	glDeleteBuffers(1, &data.canvas_quad_vertices);
	glDeleteVertexArrays(1, &data.canvas_quad_array);
	glDeleteBuffers(1, &data.indexed_quad_buffer);
	glDeleteVertexArrays(1, &data.indexed_quad_array);
	for (KeyValue<uint64_t, ReplaySlot> &slot : replay_slots) {
		_replay_release(slot.value);
	}
	replay_slots.clear();
	glDeleteBuffers(2, data.polygon_run_buffers);
	glDeleteVertexArrays(1, &data.polygon_run_array);

	GLES3::TextureStorage::get_singleton()->canvas_texture_free(default_canvas_texture);
	memfree(state.instance_data_array);
	memdelete_arr(state.light_uniforms);
	if (state.tiled_texture != 0) {
		glDeleteTextures(1, &state.tiled_texture);
	}

	if (state.shadow_fb != 0) {
		glDeleteFramebuffers(1, &state.shadow_fb);
		GLES3::Utilities::get_singleton()->texture_free_data(state.shadow_texture);
		glDeleteRenderbuffers(1, &state.shadow_depth_buffer);
		state.shadow_fb = 0;
		state.shadow_texture = 0;
		state.shadow_depth_buffer = 0;
	}

	for (uint32_t i = 0; i < state.canvas_instance_data_buffers.size(); i++) {
		for (const InstanceBuffer &buffer : state.canvas_instance_data_buffers[i].instance_buffers) {
			_free_instance_buffer(buffer);
		}
		if (state.canvas_instance_data_buffers[i].light_ubo) {
			GLES3::Utilities::get_singleton()->buffer_free_data(state.canvas_instance_data_buffers[i].light_ubo);
		}
		if (state.canvas_instance_data_buffers[i].state_ubo) {
			GLES3::Utilities::get_singleton()->buffer_free_data(state.canvas_instance_data_buffers[i].state_ubo);
		}
	}
}

#endif // GLES3_ENABLED
