/**************************************************************************/
/*  config.h                                                              */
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

#include "core/templates/hash_set.h"

#include <platform_gl.h>
#undef ConnectFlags // Defined by windows.h through egl.h, breaks object.h.

#include "drivers/gles3/gl_samplers.h" // IWYU pragma: export.

#ifdef ANDROID_ENABLED
typedef void (*PFNGLFRAMEBUFFERTEXTUREMULTIVIEWOVRPROC)(GLenum, GLenum, GLuint, GLint, GLint, GLsizei);
typedef void (*PFNGLTEXSTORAGE3DMULTISAMPLEPROC)(GLenum, GLsizei, GLenum, GLsizei, GLsizei, GLsizei, GLboolean);
typedef void (*PFNGLFRAMEBUFFERTEXTURE2DMULTISAMPLEEXTPROC)(GLenum, GLenum, GLenum, GLuint, GLint, GLsizei);
typedef void (*PFNGLFRAMEBUFFERTEXTUREMULTISAMPLEMULTIVIEWOVRPROC)(GLenum, GLenum, GLuint, GLint, GLsizei, GLint, GLsizei);
typedef void (*PFNEGLIMAGETARGETTEXTURE2DOESPROC)(GLenum, void *);
#endif

class String;

namespace GLES3 {

class Config {
private:
	static Config *singleton;

public:
	bool use_nearest_mip_filter = false;
	bool use_depth_prepass = true;

	GLint max_vertex_texture_image_units = 0;
	GLint max_texture_image_units = 0;
	// The renderer's own textures are on the units counted down from this one. Above max_texture_image_units, which only
	// limits how many a stage samples, so that they stay clear of the materials' units (from 0 up).
	GLint renderer_texture_unit_end = 0;
	// How many textures a program which leaves out what does not fit may sample in one stage (see material_units_inc.glsl).
	// One under the limit of 16 unit devices: Chrome on Windows (ANGLE D3D11, seen on WARP) loses the context drawing
	// some scene programs which sample all 16.
	GLint texture_sample_budget = 0;
	GLint max_texture_size = 0;
	GLint max_viewport_size[2] = { 0, 0 };
	GLint max_vertex_attribs = 0;
	GLint64 max_uniform_buffer_size = 0;
	uint32_t max_shader_varyings = 0;

	int64_t max_decals = 64;
	int64_t max_renderable_elements = 0;
	int64_t max_renderable_lights = 0;
	int64_t max_lights_per_object = 0;
	int64_t max_shadowed_lights_per_object = 0;
	// Above 2, reflection probes are kept as octahedral maps in one 2D array and each object blends that many.
	int max_reflection_probes_per_object = 2;
	static constexpr int MAX_REFLECTION_ARRAY_PROBES = 128; // Each takes 128 bytes of a 16 KB uniform block.

	bool generate_wireframes = false;

	HashSet<String> extensions;

	bool float_texture_supported = false;
	bool float_texture_linear_supported = false;
	// The 2D shadow atlas is sampled with linear filtering: without it for floats, depth is packed in RGBA8.
	bool shadow_atlas_2d_float = false;
	// RGBA16F can be a colour attachment (HDR 2D). Without it, HDR 2D keeps the 8 and 10 bit formats.
	bool half_float_color_buffer_supported = false;
	// The 3D scene is kept linear until the post pass, run for it even with no effect on (project setting).
	bool linear_blending = false;

	// The format of the sky radiance cubemaps and the reflection probes, which hold linear light above 1.0: a small
	// float format where the device can render to one, or else 10 bits encoded by radiance_inc.glsl.
	struct {
		GLenum internal_format = GL_RGB10_A2;
		GLenum format = GL_RGBA;
		GLenum type = GL_UNSIGNED_INT_2_10_10_10_REV;
		uint32_t pixel_size = 4;
		bool encoded = true;
	} radiance;
	bool s3tc_supported = false;
	bool rgtc_supported = false;
	bool bptc_supported = false;
	bool etc2_supported = false;
	bool astc_supported = false;
	bool astc_hdr_supported = false;
	bool astc_layered_supported = false;
	bool astc_3d_supported = false;
	bool srgb_framebuffer_supported = false;
	bool unorm16_texture_supported = false;

	bool force_vertex_shading = false;
	bool specular_occlusion = false;

	bool support_anisotropic_filter = false;
	float anisotropic_level = 0.0f;

	GLint msaa_max_samples = 0;
	bool msaa_supported = false;
	bool msaa_multiview_supported = false;
	bool rt_msaa_supported = false;
	bool rt_msaa_multiview_supported = false;
	bool multiview_supported = false;
	bool external_texture_supported = false;
	// KHR_parallel_shader_compile: a program can be asked whether the driver has finished with it, without waiting.
	// Only read on the web, where the browser compiles on its own threads.
	bool parallel_shader_compile_supported = false;
	// WEBGL_multi_draw: many indexed draws in one call, with gl_DrawID. Web only.
	bool multi_draw_supported = false;
	// Web only: `EXT_disjoint_timer_query_webgl2`, for the GPU times of the profiler and of measured viewports.
	bool gpu_timer_supported = false;

	// Adreno 3XX compatibility.
	bool disable_particles_workaround = false; // Set to 'true' to disable 'GPUParticles'.

	// PowerVR GE 8320 workaround.
	bool disable_transform_feedback_shader_cache = false;

	// ANGLE shader workaround.
	bool polyfill_half2float = true;

#ifdef ANDROID_ENABLED
	PFNGLFRAMEBUFFERTEXTUREMULTIVIEWOVRPROC eglFramebufferTextureMultiviewOVR = nullptr;
	PFNGLTEXSTORAGE3DMULTISAMPLEPROC eglTexStorage3DMultisample = nullptr;
	PFNGLFRAMEBUFFERTEXTURE2DMULTISAMPLEEXTPROC eglFramebufferTexture2DMultisampleEXT = nullptr;
	PFNGLFRAMEBUFFERTEXTUREMULTISAMPLEMULTIVIEWOVRPROC eglFramebufferTextureMultisampleMultiviewOVR = nullptr;
	PFNEGLIMAGETARGETTEXTURE2DOESPROC eglEGLImageTargetTexture2DOES = nullptr;

#define glFramebufferTextureMultiviewOVR GLES3::Config::get_singleton()->eglFramebufferTextureMultiviewOVR
#define glTexStorage3DMultisample GLES3::Config::get_singleton()->eglTexStorage3DMultisample
#define glFramebufferTexture2DMultisampleEXT GLES3::Config::get_singleton()->eglFramebufferTexture2DMultisampleEXT
#define glFramebufferTextureMultisampleMultiviewOVR GLES3::Config::get_singleton()->eglFramebufferTextureMultisampleMultiviewOVR
#define glEGLImageTargetTexture2DOES GLES3::Config::get_singleton()->eglEGLImageTargetTexture2DOES
#endif // ANDROID_ENABLED

	static Config *get_singleton() { return singleton; }

	Config();
	~Config();
};

} // namespace GLES3

#endif // GLES3_ENABLED
