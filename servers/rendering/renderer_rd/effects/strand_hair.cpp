/**************************************************************************/
/*  strand_hair.cpp                                                       */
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

#include "strand_hair.h"

#include "servers/rendering/renderer_rd/framebuffer_cache_rd.h"
#include "servers/rendering/renderer_rd/storage_rd/material_storage.h"
#include "servers/rendering/renderer_rd/uniform_set_cache_rd.h"

using namespace RendererRD;

StrandHairComposite::StrandHairComposite() {
	Vector<String> modes;
	modes.push_back("\n#define MODE_COLOR\n");
	modes.push_back("\n#define MODE_VELOCITY\n");
	modes.push_back("\n#define MODE_DEPTH\n");
	modes.push_back("\n#define MODE_SHADOW\n");
	shader.initialize(modes);
	shader_version = shader.version_create();

	// Premultiplied "over"; the frame's alpha stays.
	RD::PipelineColorBlendState over = RD::PipelineColorBlendState::create_disabled();
	over.attachments.write[0].enable_blend = true;
	over.attachments.write[0].src_color_blend_factor = RD::BLEND_FACTOR_ONE;
	over.attachments.write[0].dst_color_blend_factor = RD::BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
	over.attachments.write[0].src_alpha_blend_factor = RD::BLEND_FACTOR_ZERO;
	over.attachments.write[0].dst_alpha_blend_factor = RD::BLEND_FACTOR_ONE;
	over.attachments.write[0].write_a = false;

	// Reverse Z: nearer is larger.
	RD::PipelineDepthStencilState write_depth;
	write_depth.enable_depth_test = true;
	write_depth.depth_compare_operator = RD::COMPARE_OP_GREATER_OR_EQUAL;
	write_depth.enable_depth_write = true;

	pipelines[MODE_COLOR].setup(shader.version_get_shader(shader_version, MODE_COLOR), RD::RENDER_PRIMITIVE_TRIANGLES, RD::PipelineRasterizationState(), RD::PipelineMultisampleState(), RD::PipelineDepthStencilState(), over, 0);
	pipelines[MODE_VELOCITY].setup(shader.version_get_shader(shader_version, MODE_VELOCITY), RD::RENDER_PRIMITIVE_TRIANGLES, RD::PipelineRasterizationState(), RD::PipelineMultisampleState(), RD::PipelineDepthStencilState(), RD::PipelineColorBlendState::create_disabled(), 0);
	pipelines[MODE_SHADOW].setup(shader.version_get_shader(shader_version, MODE_SHADOW), RD::RENDER_PRIMITIVE_TRIANGLES, RD::PipelineRasterizationState(), RD::PipelineMultisampleState(), write_depth, RD::PipelineColorBlendState(), 0);
	pipelines[MODE_DEPTH].setup(shader.version_get_shader(shader_version, MODE_DEPTH), RD::RENDER_PRIMITIVE_TRIANGLES, RD::PipelineRasterizationState(), RD::PipelineMultisampleState(), write_depth, RD::PipelineColorBlendState(), 0);
}

StrandHairComposite::~StrandHairComposite() {
	for (int i = 0; i < MODE_MAX; i++) {
		pipelines[i].clear();
	}
	shader.version_free(shader_version);
}

void StrandHairComposite::composite(const StrandHairSource::Output &p_hair, RID p_color, RID p_depth, RID p_velocity) {
	UniformSetCacheRD *uniform_set_cache = UniformSetCacheRD::get_singleton();
	const RID sampler = MaterialStorage::get_singleton()->sampler_rd_get_default(RSE::CANVAS_ITEM_TEXTURE_FILTER_NEAREST, RSE::CANVAS_ITEM_TEXTURE_REPEAT_DISABLED);
	const RD::Uniform u_color(RD::UNIFORM_TYPE_SAMPLER_WITH_TEXTURE, 0, Vector<RID>({ sampler, p_hair.color }));
	const RD::Uniform u_surface(RD::UNIFORM_TYPE_SAMPLER_WITH_TEXTURE, 1, Vector<RID>({ sampler, p_hair.surface }));

	const RID targets[MODE_MAX] = { p_color, p_velocity, p_depth, RID() };

	RD::get_singleton()->draw_command_begin_label("Composite Strand Hair");
	for (int mode = 0; mode < MODE_MAX; mode++) {
		if (targets[mode].is_null()) {
			continue;
		}
		const RID framebuffer = FramebufferCacheRD::get_singleton()->get_cache(targets[mode]);
		const RID shader_rid = shader.version_get_shader(shader_version, mode);
		RD::DrawListID draw_list = RD::get_singleton()->draw_list_begin(framebuffer);
		RD::get_singleton()->draw_list_bind_render_pipeline(draw_list, pipelines[mode].get_render_pipeline(RD::INVALID_ID, RD::get_singleton()->framebuffer_get_format(framebuffer)));
		RD::get_singleton()->draw_list_bind_uniform_set(draw_list, uniform_set_cache->get_cache(shader_rid, 0, u_color, u_surface), 0);
		RD::get_singleton()->draw_list_draw(draw_list, false, 1u, 3u);
		RD::get_singleton()->draw_list_end();
	}
	RD::get_singleton()->draw_command_end_label();
}

void StrandHairComposite::composite_shadow(RID p_depths, RID p_framebuffer, const Rect2i &p_rect) {
	const RID shader_rid = shader.version_get_shader(shader_version, MODE_SHADOW);
	const RD::Uniform u_depths(RD::UNIFORM_TYPE_STORAGE_BUFFER, 2, p_depths);
	const int32_t region[4] = { p_rect.position.x, p_rect.position.y, p_rect.size.x, p_rect.size.y };

	RD::get_singleton()->draw_command_begin_label("Strand Hair Shadow");
	RD::DrawListID draw_list = RD::get_singleton()->draw_list_begin(p_framebuffer, RD::DRAW_DEFAULT_ALL, Vector<Color>(), 1.0f, 0, p_rect);
	RD::get_singleton()->draw_list_bind_render_pipeline(draw_list, pipelines[MODE_SHADOW].get_render_pipeline(RD::INVALID_ID, RD::get_singleton()->framebuffer_get_format(p_framebuffer)));
	RD::get_singleton()->draw_list_bind_uniform_set(draw_list, UniformSetCacheRD::get_singleton()->get_cache(shader_rid, 0, u_depths), 0);
	RD::get_singleton()->draw_list_set_push_constant(draw_list, region, sizeof(region));
	RD::get_singleton()->draw_list_draw(draw_list, false, 1u, 3u);
	RD::get_singleton()->draw_list_end();
	RD::get_singleton()->draw_command_end_label();
}
