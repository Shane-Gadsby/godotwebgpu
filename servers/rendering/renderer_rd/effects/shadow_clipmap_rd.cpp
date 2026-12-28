/**************************************************************************/
/*  shadow_clipmap_rd.cpp                                                 */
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

#include "shadow_clipmap_rd.h"

#include "core/io/marshalls.h"
#include "core/object/callable_mp.h"
#include "servers/rendering/renderer_compositor.h"
#include "servers/rendering/renderer_rd/scene_feature_textures.h"
#include "servers/rendering/renderer_rd/storage_rd/material_storage.h"
#include "servers/rendering/renderer_rd/uniform_set_cache_rd.h"
#include "servers/rendering/rendering_device.h"
#include "servers/rendering/rendering_server_globals.h"

namespace RendererRD {

namespace {
uint64_t next_generation = 1;
// An answer older than this many frames says nothing (the pre-pass did not run, or readbacks stopped).
constexpr uint64_t WANTED_STALE_FRAMES = 16;
} // namespace

ShadowClipmapRD::ShadowClipmapRD() {
	Vector<String> modes;
	modes.push_back("\n");
	modes.push_back("\n#define USE_MSAA\n");
	wanted_shader.initialize(modes);
	wanted_shader_version = wanted_shader.version_create();
	for (int i = 0; i < 2; i++) {
		wanted_pipelines[i] = RD::get_singleton()->compute_pipeline_create(wanted_shader.version_get_shader(wanted_shader_version, i));
	}
}

ShadowClipmapRD::~ShadowClipmapRD() {
	wanted_shader.version_free(wanted_shader_version);
}

void ShadowClipmapRD::find_wanted_levels(RenderBuffersShadowClipmap *p_data, RID p_depth, bool p_msaa, const Size2i &p_size, const Projection &p_projection) {
	const uint32_t near_count = uint32_t(p_data->frame_data.header2[3]);
	if (near_count == 0 || p_data->wanted_pending) {
		return;
	}
	RD *rd = RD::get_singleton();
	if (p_data->wanted_buffer.is_null()) {
		p_data->wanted_buffer = rd->storage_buffer_create(sizeof(uint32_t));
		rd->set_resource_name(p_data->wanted_buffer, "Shadow clipmap wanted levels");
	}
	const uint32_t zero = 0;
	rd->buffer_update(p_data->wanted_buffer, 0, sizeof(uint32_t), &zero);

	const int mode = p_msaa ? 1 : 0;
	const RID shader = wanted_shader.version_get_shader(wanted_shader_version, mode);
	RID sampler = MaterialStorage::get_singleton()->sampler_rd_get_default(RSE::CANVAS_ITEM_TEXTURE_FILTER_NEAREST, RSE::CANVAS_ITEM_TEXTURE_REPEAT_DISABLED);
	RD::Uniform u_depth(RD::UNIFORM_TYPE_SAMPLER_WITH_TEXTURE, 0, Vector<RID>({ sampler, p_depth }));
	RD::Uniform u_wanted(RD::UNIFORM_TYPE_STORAGE_BUFFER, 1, p_data->wanted_buffer);

	WantedPushConstant push = {};
	const Projection inverse = p_projection.inverse();
	for (int i = 0; i < 16; i++) {
		push.inv_projection[i] = float(inverse.columns[i / 4][i % 4]);
	}
	push.size[0] = p_size.x;
	push.size[1] = p_size.y;
	push.inner_radius = p_data->frame_data.header[2];
	push.lens = p_data->frame_data.header2[1];
	push.near_count = near_count;

	RD::ComputeListID compute_list = rd->compute_list_begin();
	rd->compute_list_bind_compute_pipeline(compute_list, wanted_pipelines[mode]);
	rd->compute_list_bind_uniform_set(compute_list, UniformSetCacheRD::get_singleton()->get_cache(shader, 0, u_depth, u_wanted), 0);
	rd->compute_list_set_push_constant(compute_list, &push, sizeof(WantedPushConstant));
	rd->compute_list_dispatch_threads(compute_list, (p_size.x + 7) / 8, (p_size.y + 7) / 8, 1);
	rd->compute_list_end();

	p_data->wanted_pending = rd->buffer_get_data_async(p_data->wanted_buffer, callable_mp(p_data, &RenderBuffersShadowClipmap::_wanted_done)) == OK;
}

void ShadowClipmapRD::RenderBuffersShadowClipmap::_wanted_done(const Vector<uint8_t> &p_data) {
	wanted_pending = false;
	if (p_data.size() < int(sizeof(uint32_t))) {
		return;
	}
	wanted = decode_uint32(p_data.ptr());
	wanted_frame = RSG::rasterizer->get_frame_number();
}

uint32_t ShadowClipmapRD::RenderBuffersShadowClipmap::get_near_wanted(uint64_t p_frame) const {
	if (wanted_frame == 0 || p_frame > wanted_frame + WANTED_STALE_FRAMES) {
		return 0xFFFFFFFF;
	}
	return wanted;
}

bool ShadowClipmapRD::device_supported() {
	RD *rd = RD::get_singleton();
	if (rd == nullptr) {
		return false;
	}
	// A D32 array to draw into and to sample, with the layers of the deepest clipmap (every level and the moving
	// casters' layers) at 2048 texels, the largest level the web builds make (ShadowClipmap::get_settings()). WebGPU
	// guarantees 8192 texels and 256 layers; this asks the device for what it reports.
	return rd->texture_is_format_supported_for_usage(RD::DATA_FORMAT_D32_SFLOAT, RD::TEXTURE_USAGE_SAMPLING_BIT | RD::TEXTURE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT) &&
			rd->limit_get(RD::LIMIT_MAX_TEXTURE_SIZE_2D) >= 2048 &&
			rd->limit_get(RD::LIMIT_MAX_TEXTURE_ARRAY_LAYERS) >= ShadowClipmap::MAX_LEVELS * 2;
}

bool ShadowClipmapRD::scene_supported() {
	// Native drivers answer yes (SceneFeatureTextures::allows() sees room to spare); WebGPU, and the shader baker's web
	// target, answer from the project's scene_feature_textures setting.
	return device_supported() && SceneFeatureTextures::allows(SceneFeatureTextures::SHADOW_CLIPMAP);
}

String ShadowClipmapRD::shader_define() {
	return scene_supported() ? "\n#define SHADOW_CLIPMAP_ENABLED\n" : "";
}

Ref<ShadowClipmapRD::RenderBuffersShadowClipmap> ShadowClipmapRD::get_data(const Ref<RenderSceneBuffersRD> &p_render_buffers, bool p_create) {
	Ref<RenderBuffersShadowClipmap> data;
	if (p_render_buffers.is_null()) {
		return data;
	}
	if (p_render_buffers->has_custom_data(RB_SCOPE_SHADOW_CLIPMAP)) {
		data = p_render_buffers->get_custom_data(RB_SCOPE_SHADOW_CLIPMAP);
	} else if (p_create) {
		data.instantiate();
		p_render_buffers->set_custom_data(RB_SCOPE_SHADOW_CLIPMAP, data);
	}
	return data;
}

void ShadowClipmapRD::RenderBuffersShadowClipmap::free_textures() {
	RD *rd = RD::get_singleton();
	if (rd == nullptr) {
		return;
	}
	for (RID &fb : framebuffers) {
		if (fb.is_valid()) {
			rd->free_rid(fb);
		}
	}
	framebuffers.clear();
	for (RID &slice : slices) {
		if (slice.is_valid()) {
			rd->free_rid(slice);
		}
	}
	slices.clear();
	if (texture.is_valid()) {
		rd->free_rid(texture);
		texture = RID();
	}
	if (ubo.is_valid()) {
		rd->free_rid(ubo);
		ubo = RID();
	}
	if (wanted_buffer.is_valid()) {
		rd->free_rid(wanted_buffer);
		wanted_buffer = RID();
	}
	wanted_frame = 0;
	wanted_pending = false;
	resolution = 0;
	levels = 0;
}

void ShadowClipmapRD::RenderBuffersShadowClipmap::free_data() {
	free_textures();
}

ShadowClipmapRD::RenderBuffersShadowClipmap::~RenderBuffersShadowClipmap() {
	free_textures();
}

uint64_t ShadowClipmapRD::RenderBuffersShadowClipmap::ensure(uint32_t p_resolution, uint32_t p_layers) {
	const uint32_t p_levels = p_layers;
	if (texture.is_valid() && resolution == p_resolution && levels == p_levels) {
		return generation;
	}
	free_textures();
	RD *rd = RD::get_singleton();
	resolution = p_resolution;
	levels = p_levels;
	generation = next_generation++;

	RD::TextureFormat tf;
	tf.format = RD::DATA_FORMAT_D32_SFLOAT;
	tf.width = resolution;
	tf.height = resolution;
	tf.array_layers = levels;
	tf.texture_type = RD::TEXTURE_TYPE_2D_ARRAY;
	tf.usage_bits = RD::TEXTURE_USAGE_SAMPLING_BIT | RD::TEXTURE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT;
	texture = rd->texture_create(tf, RD::TextureView());
	rd->set_resource_name(texture, "Shadow clipmap");
	for (uint32_t l = 0; l < levels; l++) {
		RID slice = rd->texture_create_shared_from_slice(RD::TextureView(), texture, l, 0, 1, RD::TEXTURE_SLICE_2D);
		slices.push_back(slice);
		Vector<RID> fb_tex;
		fb_tex.push_back(slice);
		RID fb = rd->framebuffer_create(fb_tex);
		framebuffers.push_back(fb);
	}
	ubo = rd->uniform_buffer_create(sizeof(ShadowClipmap::GPUData));
	rd->set_resource_name(ubo, "Shadow clipmap data");
	return generation;
}

void ShadowClipmapRD::RenderBuffersShadowClipmap::upload() {
	if (ubo.is_valid()) {
		RD::get_singleton()->buffer_update(ubo, 0, sizeof(ShadowClipmap::GPUData), &frame_data);
	}
}

} // namespace RendererRD
