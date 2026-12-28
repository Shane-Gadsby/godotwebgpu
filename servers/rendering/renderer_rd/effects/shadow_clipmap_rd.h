/**************************************************************************/
/*  shadow_clipmap_rd.h                                                   */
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

#include "servers/rendering/renderer_rd/shaders/effects/shadow_clipmap_wanted.glsl.gen.h"
#include "servers/rendering/renderer_rd/storage_rd/render_buffer_custom_data_rd.h"
#include "servers/rendering/renderer_rd/storage_rd/render_scene_buffers_rd.h"
#include "servers/rendering/shadow_clipmap.h"

#define RB_SCOPE_SHADOW_CLIPMAP SNAME("ShadowClipmap")

namespace RendererRD {

// The GPU half of the shadow clipmaps (webgpu_notes/TASKS.md 2.89; the CPU half is ShadowClipmap in servers/rendering/).
class ShadowClipmapRD {
public:
	// What the clipmap itself needs of the device: a depth texture array it can both draw into and sample (D32, at the
	// level size and layer count the qualities ask for). Every native driver and WebGPU have it.
	static bool device_supported();
	// Whether the scene shaders compile the clipmap's lookup in (the SHADOW_CLIPMAP_ENABLED define, the binding-46
	// depth array and the binding-47 data). Every native driver, and WebGPU only for a project that uses the clipmaps:
	// its scene fragment stage has no texture to spare for one that does not (SceneFeatureTextures::SHADOW_CLIPMAP,
	// webgpu_notes/TASKS.md section 4.122). The define, the two bindings and the uniform set must all ask this one
	// function, or uniform_set_create fails on the extra binding.
	static bool scene_supported();
	// The define the scene shader reads, or an empty string where scene_supported() is false.
	static String shader_define();

	// One per Forward+ render buffers: the depth array every level lives in, a framebuffer per level, the frame's data.
	class RenderBuffersShadowClipmap : public RenderBufferCustomDataRD {
		GDCLASS(RenderBuffersShadowClipmap, RenderBufferCustomDataRD)

	public:
		bool active = false; // Set by the scene cull each frame the clipmap is used, cleared once the frame has rendered.
		uint64_t generation = 0; // Changes whenever the textures are made again, which empties the cache.
		uint32_t resolution = 0;
		uint32_t levels = 0;
		RID texture;
		RID ubo;
		LocalVector<RID> slices;
		LocalVector<RID> framebuffers;
		ShadowClipmap::GPUData frame_data = {};
		RID light; // The light instance the clipmap shadows.
		float max_distance = 0.0;
		uint64_t used_frame = 0; // The last frame the scene cull handed it data.

		// Which near levels the depth pre-pass found a use for, read back a few frames late.
		RID wanted_buffer;
		uint32_t wanted = 0;
		uint64_t wanted_frame = 0; // The frame the answer arrived; 0 before the first.
		bool wanted_pending = false;
		void _wanted_done(const Vector<uint8_t> &p_data);
		// Bit per near level; all of them when there is no recent answer.
		uint32_t get_near_wanted(uint64_t p_frame) const;

		virtual void configure(RenderSceneBuffersRD *p_render_buffers) override {}
		virtual void free_data() override;
		// Makes the textures for this size if they are not there; returns the generation.
		uint64_t ensure(uint32_t p_resolution, uint32_t p_layers);
		void upload();
		void free_textures();
		~RenderBuffersShadowClipmap();
	};

	static Ref<RenderBuffersShadowClipmap> get_data(const Ref<RenderSceneBuffersRD> &p_render_buffers, bool p_create);

	// Marks the near levels the depth buffer's pixels can use, and asks for the answer. p_depth is the pre-pass depth
	// (multisampled with p_msaa), p_projection the one it was drawn with, depth correction included.
	void find_wanted_levels(RenderBuffersShadowClipmap *p_data, RID p_depth, bool p_msaa, const Size2i &p_size, const Projection &p_projection);

	ShadowClipmapRD();
	~ShadowClipmapRD();

private:
	struct WantedPushConstant {
		float inv_projection[16];
		int32_t size[2];
		float inner_radius;
		float lens;
		uint32_t near_count;
		uint32_t pad[3];
	};

	ShadowClipmapWantedShaderRD wanted_shader;
	RID wanted_shader_version;
	RID wanted_pipelines[2]; // Single sample and multisample depth.
};

} // namespace RendererRD
