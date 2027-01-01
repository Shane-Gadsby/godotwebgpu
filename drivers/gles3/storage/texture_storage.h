/**************************************************************************/
/*  texture_storage.h                                                     */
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

#include "core/io/image.h"
#include "core/math/transform_3d.h"
#include "core/templates/paged_array.h"
#include "core/templates/rb_map.h"
#include "core/templates/rid_owner.h"
#include "drivers/gles3/effects/scratch_buffers.h"
#include "drivers/gles3/shaders/canvas_sdf.glsl.gen.h"
#include "drivers/gles3/storage/config.h"
#include "servers/rendering/rendering_server_enums.h"
#include "servers/rendering/rendering_server_types.h"
#include "servers/rendering/storage/texture_storage.h"
#include "servers/rendering/storage/utilities.h"

#include <platform_gl.h>

namespace GLES3 {

#define _GL_TEXTURE_MAX_ANISOTROPY_EXT 0x84FE
#define _GL_MAX_TEXTURE_MAX_ANISOTROPY_EXT 0x84FF

#define _EXT_COMPRESSED_RGB_S3TC_DXT1_EXT 0x83F0
#define _EXT_COMPRESSED_RGBA_S3TC_DXT1_EXT 0x83F1
#define _EXT_COMPRESSED_RGBA_S3TC_DXT3_EXT 0x83F2
#define _EXT_COMPRESSED_RGBA_S3TC_DXT5_EXT 0x83F3

#define _EXT_COMPRESSED_RED_RGTC1_EXT 0x8DBB
#define _EXT_COMPRESSED_RED_RGTC1 0x8DBB
#define _EXT_COMPRESSED_SIGNED_RED_RGTC1 0x8DBC
#define _EXT_COMPRESSED_RG_RGTC2 0x8DBD
#define _EXT_COMPRESSED_SIGNED_RG_RGTC2 0x8DBE
#define _EXT_COMPRESSED_SIGNED_RED_RGTC1_EXT 0x8DBC
#define _EXT_COMPRESSED_RED_GREEN_RGTC2_EXT 0x8DBD
#define _EXT_COMPRESSED_SIGNED_RED_GREEN_RGTC2_EXT 0x8DBE
#define _EXT_ETC1_RGB8_OES 0x8D64

#define _EXT_COMPRESSED_RGBA_BPTC_UNORM 0x8E8C
#define _EXT_COMPRESSED_SRGB_ALPHA_BPTC_UNORM 0x8E8D
#define _EXT_COMPRESSED_RGB_BPTC_SIGNED_FLOAT 0x8E8E
#define _EXT_COMPRESSED_RGB_BPTC_UNSIGNED_FLOAT 0x8E8F

#define _EXT_COMPRESSED_R11_EAC 0x9270
#define _EXT_COMPRESSED_SIGNED_R11_EAC 0x9271
#define _EXT_COMPRESSED_RG11_EAC 0x9272
#define _EXT_COMPRESSED_SIGNED_RG11_EAC 0x9273
#define _EXT_COMPRESSED_RGB8_ETC2 0x9274
#define _EXT_COMPRESSED_SRGB8_ETC2 0x9275
#define _EXT_COMPRESSED_RGB8_PUNCHTHROUGH_ALPHA1_ETC2 0x9276
#define _EXT_COMPRESSED_SRGB8_PUNCHTHROUGH_ALPHA1_ETC2 0x9277
#define _EXT_COMPRESSED_RGBA8_ETC2_EAC 0x9278
#define _EXT_COMPRESSED_SRGB8_ALPHA8_ETC2_EAC 0x9279

#define _EXT_COMPRESSED_RGBA_ASTC_4x4_KHR 0x93B0
#define _EXT_COMPRESSED_RGBA_ASTC_5x4_KHR 0x93B1
#define _EXT_COMPRESSED_RGBA_ASTC_5x5_KHR 0x93B2
#define _EXT_COMPRESSED_RGBA_ASTC_6x5_KHR 0x93B3
#define _EXT_COMPRESSED_RGBA_ASTC_6x6_KHR 0x93B4
#define _EXT_COMPRESSED_RGBA_ASTC_8x5_KHR 0x93B5
#define _EXT_COMPRESSED_RGBA_ASTC_8x6_KHR 0x93B6
#define _EXT_COMPRESSED_RGBA_ASTC_8x8_KHR 0x93B7
#define _EXT_COMPRESSED_RGBA_ASTC_10x5_KHR 0x93B8
#define _EXT_COMPRESSED_RGBA_ASTC_10x6_KHR 0x93B9
#define _EXT_COMPRESSED_RGBA_ASTC_10x8_KHR 0x93BA
#define _EXT_COMPRESSED_RGBA_ASTC_10x10_KHR 0x93BB
#define _EXT_COMPRESSED_RGBA_ASTC_12x10_KHR 0x93BC
#define _EXT_COMPRESSED_RGBA_ASTC_12x12_KHR 0x93BD

#define _EXT_COMPRESSED_SRGB8_ALPHA8_ASTC_4x4_KHR 0x93D0
#define _EXT_COMPRESSED_SRGB8_ALPHA8_ASTC_5x4_KHR 0x93D1
#define _EXT_COMPRESSED_SRGB8_ALPHA8_ASTC_5x5_KHR 0x93D2
#define _EXT_COMPRESSED_SRGB8_ALPHA8_ASTC_6x5_KHR 0x93D3
#define _EXT_COMPRESSED_SRGB8_ALPHA8_ASTC_6x6_KHR 0x93D4
#define _EXT_COMPRESSED_SRGB8_ALPHA8_ASTC_8x5_KHR 0x93D5
#define _EXT_COMPRESSED_SRGB8_ALPHA8_ASTC_8x6_KHR 0x93D6
#define _EXT_COMPRESSED_SRGB8_ALPHA8_ASTC_8x8_KHR 0x93D7
#define _EXT_COMPRESSED_SRGB8_ALPHA8_ASTC_10x5_KHR 0x93D8
#define _EXT_COMPRESSED_SRGB8_ALPHA8_ASTC_10x6_KHR 0x93D9
#define _EXT_COMPRESSED_SRGB8_ALPHA8_ASTC_10x8_KHR 0x93DA
#define _EXT_COMPRESSED_SRGB8_ALPHA8_ASTC_10x10_KHR 0x93DB
#define _EXT_COMPRESSED_SRGB8_ALPHA8_ASTC_12x10_KHR 0x93DC
#define _EXT_COMPRESSED_SRGB8_ALPHA8_ASTC_12x12_KHR 0x93DD

#define _GL_TEXTURE_EXTERNAL_OES 0x8D65

#define _EXT_TEXTURE_CUBE_MAP_SEAMLESS 0x884F

#define _EXT_R16 0x822A
#define _EXT_RG16 0x822C
#define _EXT_RGB16 0x8054
#define _EXT_RGBA16 0x805B

enum DefaultGLTexture {
	DEFAULT_GL_TEXTURE_WHITE,
	DEFAULT_GL_TEXTURE_BLACK,
	DEFAULT_GL_TEXTURE_TRANSPARENT,
	DEFAULT_GL_TEXTURE_NORMAL,
	DEFAULT_GL_TEXTURE_ANISO,
	DEFAULT_GL_TEXTURE_DEPTH,
	DEFAULT_GL_TEXTURE_CUBEMAP_BLACK,
	//DEFAULT_GL_TEXTURE_CUBEMAP_ARRAY_BLACK, // Cubemap Arrays not supported in GL 3.3 or GL ES 3.0
	DEFAULT_GL_TEXTURE_CUBEMAP_WHITE,
	DEFAULT_GL_TEXTURE_CUBEMAP_TRANSPARENT,
	DEFAULT_GL_TEXTURE_3D_WHITE,
	DEFAULT_GL_TEXTURE_3D_BLACK,
	DEFAULT_GL_TEXTURE_3D_TRANSPARENT,
	DEFAULT_GL_TEXTURE_2D_ARRAY_WHITE,
	DEFAULT_GL_TEXTURE_2D_ARRAY_BLACK,
	DEFAULT_GL_TEXTURE_2D_ARRAY_TRANSPARENT,
	DEFAULT_GL_TEXTURE_2D_UINT,
	DEFAULT_GL_TEXTURE_EXT,
	DEFAULT_GL_TEXTURE_MAX
};

struct CanvasTexture {
	RID diffuse;
	RID normal_map;
	RID specular;
	RID emission_map;
	Color specular_color = Color(1, 1, 1, 1);
	float shininess = 1.0;
	float emission_energy = 1.0;

	RSE::CanvasItemTextureFilter texture_filter = RSE::CANVAS_ITEM_TEXTURE_FILTER_DEFAULT;
	RSE::CanvasItemTextureRepeat texture_repeat = RSE::CANVAS_ITEM_TEXTURE_REPEAT_DEFAULT;
};

struct RenderTarget;

struct Texture {
	RID self;

	bool is_proxy = false;
	bool is_from_native_handle = false;
	bool is_render_target = false;
	// The texture of a render target which is drawn straight into the window, so it has no picture (see get_texture()).
	bool screen_only = false;

	RID proxy_to;
	LocalVector<RID> proxies;

	String path;
	int width = 0;
	int height = 0;
	int depth = 0;
	int mipmaps = 1;
	int layers = 1;
	int alloc_width = 0;
	int alloc_height = 0;
	Image::Format format = Image::FORMAT_R8;
	Image::Format real_format = Image::FORMAT_R8;

	enum Type {
		TYPE_2D,
		TYPE_LAYERED,
		TYPE_3D
	};

	Type type = TYPE_2D;
	RSE::TextureLayeredType layered_type = RSE::TEXTURE_LAYERED_2D_ARRAY;
	RSE::TextureDrawableFormat drawable_type = RSE::TEXTURE_DRAWABLE_FORMAT_RGBA8;

	GLenum target = GL_TEXTURE_2D;
	GLenum gl_format_cache = 0;
	GLenum gl_internal_format_cache = 0;
	GLenum gl_type_cache = 0;

	int total_data_size = 0;

	bool compressed = false;

	bool resize_to_po2 = false;

	bool active = false;
	GLuint tex_id = 0;

	uint16_t stored_cube_sides = 0;

	// The size, levels and internal format of the storage the last upload made (of 2D, cube and array textures).
	Size2i storage_size;
	int storage_mipmaps = 0;
	GLenum storage_internal_format = 0;

	RenderTarget *render_target = nullptr;

	Ref<Image> image_cache_2d;
	Vector<Ref<Image>> image_cache_3d;

	bool redraw_if_visible = false;

	RenderingServerTypes::TextureDetectCallback detect_3d_callback = nullptr;
	void *detect_3d_callback_ud = nullptr;

	RenderingServerTypes::TextureDetectCallback detect_normal_callback = nullptr;
	void *detect_normal_callback_ud = nullptr;

	RenderingServerTypes::TextureDetectRoughnessCallback detect_roughness_callback = nullptr;
	void *detect_roughness_callback_ud = nullptr;

	CanvasTexture *canvas_texture = nullptr;

	void copy_from(const Texture &o) {
		proxy_to = o.proxy_to;
		is_proxy = o.is_proxy;
		is_from_native_handle = o.is_from_native_handle;
		width = o.width;
		height = o.height;
		alloc_width = o.alloc_width;
		alloc_height = o.alloc_height;
		format = o.format;
		type = o.type;
		layered_type = o.layered_type;
		target = o.target;
		total_data_size = o.total_data_size;
		compressed = o.compressed;
		mipmaps = o.mipmaps;
		resize_to_po2 = o.resize_to_po2;
		active = o.active;
		tex_id = o.tex_id;
		stored_cube_sides = o.stored_cube_sides;
		render_target = o.render_target;
		is_render_target = o.is_render_target;
		redraw_if_visible = o.redraw_if_visible;
		detect_3d_callback = o.detect_3d_callback;
		detect_3d_callback_ud = o.detect_3d_callback_ud;
		detect_normal_callback = o.detect_normal_callback;
		detect_normal_callback_ud = o.detect_normal_callback_ud;
		detect_roughness_callback = o.detect_roughness_callback;
		detect_roughness_callback_ud = o.detect_roughness_callback_ud;
	}

	// texture state

	// Writes the filter or repeat into the texture object, which must be bound on the active unit. For uploads and for passes of
	// the renderer's own; the next `gl_bind()` may replace it.
	void gl_set_filter(RSE::CanvasItemTextureFilter p_filter) {
		state_claimed = false;
		if (p_filter == state_filter) {
			return;
		}
		state_filter = p_filter;
		GLenum pmin = GL_NEAREST;
		GLenum pmag = GL_NEAREST;
		GLfloat anisotropy = 1.0f;
		if (!_get_filter_params(p_filter, mipmaps > 1, pmin, pmag, anisotropy)) {
			return;
		}
		glTexParameteri(target, GL_TEXTURE_MIN_FILTER, pmin);
		glTexParameteri(target, GL_TEXTURE_MAG_FILTER, pmag);
		glTexParameteri(target, GL_TEXTURE_BASE_LEVEL, 0);
		// Every level, whatever the filter: a filter without mipmaps reads the first only, and a sampler with them needs the rest.
		glTexParameteri(target, GL_TEXTURE_MAX_LEVEL, MAX(mipmaps - 1, 0));
		if (Config::get_singleton()->support_anisotropic_filter) {
			glTexParameterf(target, _GL_TEXTURE_MAX_ANISOTROPY_EXT, anisotropy);
		}
	}
	void gl_set_repeat(RSE::CanvasItemTextureRepeat p_repeat) {
		state_claimed = false;
		if (p_repeat == state_repeat) {
			return;
		}
		state_repeat = p_repeat;
		GLenum prep = GL_CLAMP_TO_EDGE;
		if (!_get_repeat_param(p_repeat, prep)) {
			return;
		}
		glTexParameteri(target, GL_TEXTURE_WRAP_T, prep);
		glTexParameteri(target, GL_TEXTURE_WRAP_R, prep);
		glTexParameteri(target, GL_TEXTURE_WRAP_S, prep);
	}

	// Binds the texture to the active unit, to be sampled with this filter and repeat. The first use after an upload puts them
	// on the texture object; a use that differs leaves the texture alone and binds a sampler object to the unit, so one texture
	// can be sampled two ways at once and going from one to the other costs one call.
	void gl_bind(GLenum p_target, RSE::CanvasItemTextureFilter p_filter, RSE::CanvasItemTextureRepeat p_repeat) {
		GLSamplers::bind_texture_keep_sampler(p_target, tex_id);
		GLuint sampler = 0;
		if (p_target == _GL_TEXTURE_EXTERNAL_OES) {
			// External textures take few states, and no sampler is made for them.
			gl_set_filter(p_filter);
			gl_set_repeat(p_repeat);
		} else {
			// A proxy shares another texture's object, so it never writes there.
			if (!state_claimed && !is_proxy) {
				gl_set_filter(p_filter);
				gl_set_repeat(p_repeat);
				state_claimed = true;
			}
			if (is_proxy || _without_mipmaps(p_filter) != _without_mipmaps(state_filter) || p_repeat != state_repeat) {
				sampler = gl_get_sampler(_without_mipmaps(p_filter), p_repeat, mipmaps > 1);
			}
		}
		GLSamplers::set(GLSamplers::state.active_unit, sampler);
	}

	// A sampler object for a filter and repeat, made on first use.
	static GLuint gl_get_sampler(RSE::CanvasItemTextureFilter p_filter, RSE::CanvasItemTextureRepeat p_repeat, bool p_use_mipmaps) {
		GLenum pmin = GL_NEAREST;
		GLenum pmag = GL_NEAREST;
		GLenum prep = GL_CLAMP_TO_EDGE;
		GLfloat anisotropy = 1.0f;
		if (!_get_filter_params(p_filter, p_use_mipmaps, pmin, pmag, anisotropy) || !_get_repeat_param(p_repeat, prep)) {
			return 0;
		}
		GLuint &sampler = GLSamplers::state.objects[p_filter][p_repeat][p_use_mipmaps ? 1 : 0];
		if (sampler == 0) {
			glGenSamplers(1, &sampler);
			glSamplerParameteri(sampler, GL_TEXTURE_MIN_FILTER, pmin);
			glSamplerParameteri(sampler, GL_TEXTURE_MAG_FILTER, pmag);
			glSamplerParameteri(sampler, GL_TEXTURE_WRAP_S, prep);
			glSamplerParameteri(sampler, GL_TEXTURE_WRAP_T, prep);
			glSamplerParameteri(sampler, GL_TEXTURE_WRAP_R, prep);
			if (Config::get_singleton()->support_anisotropic_filter) {
				glSamplerParameterf(sampler, _GL_TEXTURE_MAX_ANISOTROPY_EXT, anisotropy);
			}
		}
		return sampler;
	}

private:
	RSE::CanvasItemTextureFilter state_filter = RSE::CANVAS_ITEM_TEXTURE_FILTER_MAX;
	RSE::CanvasItemTextureRepeat state_repeat = RSE::CANVAS_ITEM_TEXTURE_REPEAT_MAX;
	bool state_claimed = false; // Whether a `gl_bind()` chose what is on the texture object.

	// On a texture without mipmaps the plain mipmap filters are the same as the filters without.
	RSE::CanvasItemTextureFilter _without_mipmaps(RSE::CanvasItemTextureFilter p_filter) const {
		if (mipmaps <= 1) {
			if (p_filter == RSE::CANVAS_ITEM_TEXTURE_FILTER_NEAREST_WITH_MIPMAPS) {
				return RSE::CANVAS_ITEM_TEXTURE_FILTER_NEAREST;
			}
			if (p_filter == RSE::CANVAS_ITEM_TEXTURE_FILTER_LINEAR_WITH_MIPMAPS) {
				return RSE::CANVAS_ITEM_TEXTURE_FILTER_LINEAR;
			}
		}
		return p_filter;
	}

	static bool _get_filter_params(RSE::CanvasItemTextureFilter p_filter, bool p_use_mipmaps, GLenum &r_min, GLenum &r_mag, GLfloat &r_anisotropy) {
		const Config *config = Config::get_singleton();
		r_anisotropy = 1.0f;
		switch (p_filter) {
			case RSE::CANVAS_ITEM_TEXTURE_FILTER_NEAREST: {
				r_min = r_mag = GL_NEAREST;
			} break;
			case RSE::CANVAS_ITEM_TEXTURE_FILTER_LINEAR: {
				r_min = r_mag = GL_LINEAR;
			} break;
			case RSE::CANVAS_ITEM_TEXTURE_FILTER_NEAREST_WITH_MIPMAPS_ANISOTROPIC: {
				r_anisotropy = config->anisotropic_level;
			};
				[[fallthrough]];
			case RSE::CANVAS_ITEM_TEXTURE_FILTER_NEAREST_WITH_MIPMAPS: {
				r_mag = GL_NEAREST;
				r_min = !p_use_mipmaps ? GL_NEAREST : (config->use_nearest_mip_filter ? GL_NEAREST_MIPMAP_NEAREST : GL_NEAREST_MIPMAP_LINEAR);
			} break;
			case RSE::CANVAS_ITEM_TEXTURE_FILTER_LINEAR_WITH_MIPMAPS_ANISOTROPIC: {
				r_anisotropy = config->anisotropic_level;
			};
				[[fallthrough]];
			case RSE::CANVAS_ITEM_TEXTURE_FILTER_LINEAR_WITH_MIPMAPS: {
				r_mag = GL_LINEAR;
				r_min = !p_use_mipmaps ? GL_LINEAR : (config->use_nearest_mip_filter ? GL_LINEAR_MIPMAP_NEAREST : GL_LINEAR_MIPMAP_LINEAR);
			} break;
			default: {
				return false;
			} break;
		}
		return true;
	}

	static bool _get_repeat_param(RSE::CanvasItemTextureRepeat p_repeat, GLenum &r_wrap) {
		switch (p_repeat) {
			case RSE::CANVAS_ITEM_TEXTURE_REPEAT_DISABLED: {
				r_wrap = GL_CLAMP_TO_EDGE;
			} break;
			case RSE::CANVAS_ITEM_TEXTURE_REPEAT_ENABLED: {
				r_wrap = GL_REPEAT;
			} break;
			case RSE::CANVAS_ITEM_TEXTURE_REPEAT_MIRROR: {
				r_wrap = GL_MIRRORED_REPEAT;
			} break;
			default: {
				return false;
			} break;
		}
		return true;
	}
};

struct Decal {
	Vector3 size = Vector3(2, 2, 2);
	RID textures[RSE::DECAL_TEXTURE_MAX];
	float emission_energy = 1.0;
	float albedo_mix = 1.0;
	Color modulate = Color(1, 1, 1, 1);
	uint32_t cull_mask = (1 << 20) - 1;
	float upper_fade = 0.3;
	float lower_fade = 0.3;
	bool distance_fade = false;
	float distance_fade_begin = 40.0;
	float distance_fade_length = 10.0;
	float normal_fade = 0.0;

	Dependency dependency;
};

#define MAX_DECAL_CULL 8

struct DecalInstance {
	RID decal;
	Transform3D transform;
	float sorting_offset = 0.0;
	uint32_t cull_mask = 0;
	int32_t decal_id = -1;
};

struct DecalData {
	float xform[16];
	float inv_extents[3];
	float albedo_mix;
	float albedo_rect[4];
	float normal_rect[4];
	float orm_rect[4];
	float emission_rect[4];
	float modulate[4];
	float emission_energy;
	uint32_t mask;
	float upper_fade;
	float lower_fade;
	float normal_xform[12];
	float normal[3];
	float normal_fade;
};

struct RenderTarget {
	Point2i position = Point2i(0, 0);
	Size2i size = Size2i(0, 0);
	uint32_t view_count = 1;
	int mipmap_count = 1;
	RID self;
	GLuint fbo = 0;
	GLuint color = 0;
	GLuint depth = 0;
	GLuint backbuffer_fbo = 0;
	GLuint backbuffer = 0;
	GLuint backbuffer_depth = 0;
	bool depth_has_stencil = true;

	Size2i velocity_target_size;

	bool hdr = false; // For Compatibility this effects both 2D and 3D rendering!
	// HDR 2D (board task 920): a float target that 2D draws into in linear light, as the RenderingDevice renderers do.
	bool linear_capable = false;
	// What the colour texture holds now. 3D writes sRGB-encoded colour and leaves it so: it is converted only when 2D
	// draws over it, so a viewport with only 3D in it costs what it did.
	bool holds_linear = false;
	Ref<ScratchBuffers> convert_buffers;
	GLuint color_internal_format = GL_RGBA8;
	GLuint color_format = GL_RGBA;
	GLuint color_type = GL_UNSIGNED_BYTE;
	uint32_t color_format_size = 4;
	Image::Format image_format = Image::FORMAT_RGBA8;

	GLuint sdf_texture_write = 0;
	GLuint sdf_texture_write_fb = 0;
	GLuint sdf_process_fb = 0;
	GLuint sdf_texture_process[2] = { 0, 0 };
	GLuint sdf_texture_read = 0;
	RSE::ViewportSDFOversize sdf_oversize = RSE::VIEWPORT_SDF_OVERSIZE_120_PERCENT;
	RSE::ViewportSDFScale sdf_scale = RSE::VIEWPORT_SDF_SCALE_50_PERCENT;
	Size2i process_size;
	bool sdf_enabled = false;

	bool is_transparent = false;
	bool direct_to_screen = false;
	int window_height = 0; // Zero: not shown in a window, or not known.

	// The GL row a screen rectangle starts at: GL counts up from the window's bottom, the rectangle is given from its top.
	int get_screen_gl_y(int p_top, int p_height) const;
	bool screen_auto = false; // direct_to_screen was set by render_target_set_screen_if_possible(), not by the project.
	bool screen_copy_wanted = false; // Something needed the picture as a texture: this target keeps its own from then on.

	bool used_in_frame = false;
	RSE::ViewportMSAA msaa = RSE::VIEWPORT_MSAA_DISABLED;
	bool reattach_textures = false;

	Rect2i render_region;

	struct RTOverridden {
		bool is_overridden = false;
		bool depth_has_stencil = false;
		RID color;
		RID depth;
		RID velocity;
		RID velocity_depth;

		struct FBOCacheEntry {
			GLuint fbo = 0;
			GLuint color = 0;
			GLuint depth = 0;
			Size2i size;
			Vector<GLuint> allocated_textures;
			bool depth_has_stencil = false;
		};
		RBMap<uint32_t, FBOCacheEntry> fbo_cache;

		GLuint velocity_fbo = 0;
		RBMap<uint32_t, GLuint> velocity_fbo_cache;
	} overridden;

	RID texture;

	Color clear_color = Color(1, 1, 1, 1);
	bool clear_requested = false;

	RenderTarget() {
	}
};

class TextureStorage : public RendererTextureStorage {
private:
	static TextureStorage *singleton;

	RID default_gl_textures[DEFAULT_GL_TEXTURE_MAX];

	/* Canvas Texture API */

	RID_Owner<CanvasTexture, true> canvas_texture_owner;

	/* Texture API */
	// Textures can be created from threads, so this RID_Owner is thread safe.
	mutable RID_Owner<Texture, true> texture_owner;

	Ref<Image> _get_gl_image_and_format(const Ref<Image> &p_image, Image::Format p_format, Image::Format &r_real_format, GLenum &r_gl_format, GLenum &r_gl_internal_format, GLenum &r_gl_type, bool &r_compressed, bool p_force_decompress) const;

	/* DECAL API */

	struct DecalAtlas {
		struct Texture {
			int users;
			Rect2 uv_rect;
			// Omni light projectors among the users: the atlas then holds the panorama as a dual paraboloid.
			int panorama_to_dp_users = 0;
		};

		struct SortItem {
			RID texture;
			Size2i pixel_size;
			Size2i size;
			Point2i pos;

			bool operator<(const SortItem &p_item) const {
				//sort larger to smaller
				if (size.height == p_item.size.height) {
					return size.width > p_item.size.width;
				} else {
					return size.height > p_item.size.height;
				}
			}
		};

		HashMap<RID, Texture> textures;
		bool dirty = true;
		int mipmaps = 5;

		GLuint texture = 0;
		GLuint framebuffer = 0;
		Size2i size;
		RSE::DecalFilter filter_state = RSE::DECAL_FILTER_NEAREST;
	} decal_atlas;

	mutable RID_Owner<Decal, true> decal_owner;

	/* DECAL INSTANCE API */

	struct DecalIDAllocator {
		LocalVector<bool> allocations;
		LocalVector<uint8_t> map;
		LocalVector<uint64_t> view_stamp; // The last view whose buffer held the decal.
	} decal_id_allocator;
	uint64_t decal_view_stamp = 0; // One per update_decal_buffer() call.

	int32_t allocate_decal_id();
	void free_decal_id(int32_t p_id);
	void map_decal_id(int32_t p_id, uint32_t p_index);

	mutable RID_Owner<DecalInstance> decal_instance_owner;

	/* DECAL DATA (UBO) */

	struct DecalInstanceSort {
		float depth;
		DecalInstance *decal_instance;
		Decal *decal;
		bool operator<(const DecalInstanceSort &p_sort) const {
			return depth < p_sort.depth;
		}
	};

	uint32_t max_decals = 0;
	uint32_t decal_count = 0;
	DecalData *decals = nullptr;
	DecalInstanceSort *decal_sort = nullptr;
	GLuint decal_buffer = 0;

	/* TEXTURE ATLAS API */

	struct TextureAtlas {
		struct Texture {
			int users;
			Rect2 uv_rect;
			bool drawn = false;
		};

		struct SortItem {
			RID texture;
			Size2i pixel_size;
			Size2i size;
			Point2i pos;

			bool operator<(const SortItem &p_item) const {
				//sort larger to smaller
				if (size.height == p_item.size.height) {
					return size.width > p_item.size.width;
				} else {
					return size.height > p_item.size.height;
				}
			}
		};

		HashMap<RID, Texture> textures;
		bool dirty = true;
		bool draw_dirty = false;

		GLuint texture = 0;
		GLuint framebuffer = 0;
		Size2i size;
	} texture_atlas;

	/* Render Target API */

	mutable RID_Owner<RenderTarget> render_target_owner;

	void _clear_render_target(RenderTarget *rt);
	void _update_render_target_color(RenderTarget *rt);
	void _render_target_leave_screen(RenderTarget *rt, bool p_keep_picture);
	// Before p_texture is read: a viewport's own texture keeps the picture from now on. True if it was not keeping it.
	bool _texture_2d_read_leaves_screen(RID p_texture);
	static void _render_target_create_depth(RenderTarget *rt);
	static void _render_target_attach_depth(RenderTarget *rt);
	void _update_render_target_velocity(RenderTarget *rt);
	void _create_render_target_backbuffer(RenderTarget *rt);
	void _render_target_allocate_sdf(RenderTarget *rt);
	void _render_target_clear_sdf(RenderTarget *rt);
	Rect2i _render_target_get_sdf_rect(const RenderTarget *rt) const;

	void _texture_set_data(RID p_texture, const Ref<Image> &p_image, int p_layer, bool p_initialize);
	void _texture_set_3d_data(RID p_texture, const Vector<Ref<Image>> &p_data, bool p_initialize);
	void _texture_set_swizzle(Texture *p_texture, Image::Format p_real_format);
	Vector<Ref<Image>> _texture_3d_read_framebuffer(Texture *p_texture) const;

	/* 2D readback without glGetTexImage */

	const Texture *_texture_2d_read_source(RID p_texture, const Texture *p_fallback) const;
	void _texture_2d_read_rgba8(const Texture *p_texture, uint8_t *r_pixels) const;
	Ref<Image> _texture_2d_image_from_rgba8(const Vector<uint8_t> &p_data, const Size2i &p_size, Image::Format p_format, bool p_mipmaps, const String &p_path) const;

#ifdef WEB_ENABLED
	// texture_2d_get_async(): the pixels wait in a pack buffer until the fence says the GPU has written them. Collected
	// oldest first, so requests complete in the order they were made.
	struct Readback {
		RID texture;
		Callable callback;
		GLuint buffer = 0;
		GLsync fence = nullptr; // Null: there is nothing to read, the callback gets null.
		Size2i size;
		Image::Format format = Image::FORMAT_RGBA8;
		bool mipmaps = false;
		String path;
	};
	LocalVector<Readback> readbacks;
	SafeNumeric<uint32_t> readback_count; // Read from the main thread.

	void _free_readback(const Readback &p_readback) const;
#endif // WEB_ENABLED

	struct RenderTargetSDF {
		CanvasSdfShaderGLES3 shader;
		RID shader_version;
	} sdf_shader;

	/* Texture Blit Shader API */

	struct TexBlitShader {
		bool initialized = false;
		RID default_shader;
		RID default_material;
		RID default_shader_version;
	} tex_blit_shader;

	GLuint tex_blit_fbo;
	GLuint tex_blit_quad;
	GLuint tex_blit_quad_array;

public:
	static TextureStorage *get_singleton();

	void _tex_blit_shader_initialize();
	void _tex_blit_shader_free();

	TextureStorage();
	virtual ~TextureStorage();

	_FORCE_INLINE_ RID texture_gl_get_default(DefaultGLTexture p_texture) {
		return default_gl_textures[p_texture];
	}

	/* Canvas Texture API */

	CanvasTexture *get_canvas_texture(RID p_rid) { return canvas_texture_owner.get_or_null(p_rid); }
	bool owns_canvas_texture(RID p_rid) { return canvas_texture_owner.owns(p_rid); }

	virtual RID canvas_texture_allocate() override;
	virtual void canvas_texture_initialize(RID p_rid) override;
	virtual void canvas_texture_free(RID p_rid) override;

	virtual void canvas_texture_set_channel(RID p_canvas_texture, RSE::CanvasTextureChannel p_channel, RID p_texture) override;
	virtual void canvas_texture_set_shading_parameters(RID p_canvas_texture, const Color &p_base_color, float p_shininess) override;
	virtual void canvas_texture_set_emission_energy(RID p_canvas_texture, float p_energy) override;

	virtual void canvas_texture_set_texture_filter(RID p_item, RSE::CanvasItemTextureFilter p_filter) override;
	virtual void canvas_texture_set_texture_repeat(RID p_item, RSE::CanvasItemTextureRepeat p_repeat) override;

	/* Texture API */

	Texture *get_texture(RID p_rid) const {
		Texture *texture = texture_owner.get_or_null(p_rid);
		if (texture && texture->is_proxy) {
			texture = texture_owner.get_or_null(texture->proxy_to);
		}
		// Whatever asks for it wants the picture, so from the next frame the target is drawn into a texture again.
		if (texture && unlikely(texture->screen_only)) {
			texture->render_target->screen_copy_wanted = true;
		}
		return texture;
	}
	bool owns_texture(RID p_rid) { return texture_owner.owns(p_rid); }

	void texture_2d_initialize_from_texture(RID p_texture, Texture &p_tex) {
		texture_owner.initialize_rid(p_texture, p_tex);
	}

	virtual RID texture_allocate() override;
	virtual void texture_free(RID p_rid) override;

	virtual void texture_2d_initialize(RID p_texture, const Ref<Image> &p_image) override;
	virtual void texture_2d_layered_initialize(RID p_texture, const Vector<Ref<Image>> &p_layers, RSE::TextureLayeredType p_layered_type) override;
	virtual void texture_3d_initialize(RID p_texture, Image::Format, int p_width, int p_height, int p_depth, bool p_mipmaps, const Vector<Ref<Image>> &p_data) override;
	virtual void texture_external_initialize(RID p_texture, int p_width, int p_height, uint64_t p_external_buffer) override;
	virtual void texture_proxy_initialize(RID p_texture, RID p_base) override; //all slices, then all the mipmaps, must be coherent
	virtual void texture_drawable_initialize(RID p_texture, int p_width, int p_height, RSE::TextureDrawableFormat p_format, const Color &p_color, bool p_with_mipmaps) override;

	virtual RID texture_create_from_native_handle(RSE::TextureType p_type, Image::Format p_format, uint64_t p_native_handle, int p_width, int p_height, int p_depth, int p_layers = 1, RSE::TextureLayeredType p_layered_type = RSE::TEXTURE_LAYERED_2D_ARRAY) override;

	virtual void texture_2d_update(RID p_texture, const Ref<Image> &p_image, int p_layer = 0) override;
	virtual void texture_2d_update_rows(RID p_texture, const Vector<uint8_t> &p_data, const Vector<Vector2i> &p_spans) override;
	virtual void texture_3d_update(RID p_texture, const Vector<Ref<Image>> &p_data) override;
	virtual void texture_external_update(RID p_texture, int p_width, int p_height, uint64_t p_external_buffer) override;
	virtual void texture_proxy_update(RID p_proxy, RID p_base) override;
	void texture_remap_proxies(RID p_from_texture, RID p_to_texture);

	virtual void texture_drawable_blit_rect(const TypedArray<RID> &p_textures, const Rect2i &p_rect, RID p_material, const Color &p_modulate, const TypedArray<RID> &p_source_textures, int p_to_mipmap) override;

	Ref<Image> texture_2d_placeholder;
	Vector<Ref<Image>> texture_2d_array_placeholder;
	Vector<Ref<Image>> cubemap_placeholder;
	Vector<Ref<Image>> texture_3d_placeholder;

	//these two APIs can be used together or in combination with the others.
	virtual void texture_2d_placeholder_initialize(RID p_texture) override;
	virtual void texture_2d_layered_placeholder_initialize(RID p_texture, RSE::TextureLayeredType p_layered_type) override;
	virtual void texture_3d_placeholder_initialize(RID p_texture) override;

	virtual Ref<Image> texture_2d_get(RID p_texture) const override;
	virtual void texture_2d_get_async(RID p_texture, const Callable &p_callback) override;
	virtual bool texture_2d_get_async_requested(RID p_texture) override;
#ifdef WEB_ENABLED
	virtual void texture_readbacks_poll() override;
	virtual bool texture_readbacks_pending() const override { return readback_count.get() > 0; }
#endif // WEB_ENABLED
	virtual Ref<Image> texture_2d_layer_get(RID p_texture, int p_layer) const override;
	virtual Vector<Ref<Image>> texture_3d_get(RID p_texture) const override;

	virtual void texture_drawable_generate_mipmaps(RID p_texture) override;
	virtual RID texture_drawable_get_default_material() const override;

	virtual void texture_replace(RID p_texture, RID p_by_texture) override;
	virtual void texture_replace_compatible(RID p_texture, RID p_by_texture) override {
		texture_replace(p_texture, p_by_texture);
	}
	virtual void texture_set_size_override(RID p_texture, int p_width, int p_height) override;

	virtual void texture_set_path(RID p_texture, const String &p_path) override;
	virtual String texture_get_path(RID p_texture) const override;

	virtual void texture_set_detect_3d_callback(RID p_texture, RenderingServerTypes::TextureDetectCallback p_callback, void *p_userdata) override;
	void texture_set_detect_srgb_callback(RID p_texture, RenderingServerTypes::TextureDetectCallback p_callback, void *p_userdata);
	virtual void texture_set_detect_normal_callback(RID p_texture, RenderingServerTypes::TextureDetectCallback p_callback, void *p_userdata) override;
	virtual void texture_set_detect_roughness_callback(RID p_texture, RenderingServerTypes::TextureDetectRoughnessCallback p_callback, void *p_userdata) override;

	virtual void texture_debug_usage(List<RenderingServerTypes::TextureInfo> *r_info) override;

	virtual void texture_set_force_redraw_if_visible(RID p_texture, bool p_enable) override;

	virtual Size2 texture_size_with_proxy(RID p_proxy) override;

	virtual void texture_rd_initialize(RID p_texture, const RID &p_rd_texture, const RSE::TextureLayeredType p_layer_type = RSE::TEXTURE_LAYERED_2D_ARRAY) override;
	virtual RID texture_get_rd_texture(RID p_texture, bool p_srgb = false) const override;
	virtual uint64_t texture_get_native_handle(RID p_texture, bool p_srgb = false) const override;

	void texture_set_data(RID p_texture, const Ref<Image> &p_image, int p_layer = 0);
	virtual Image::Format texture_get_format(RID p_texture) const override;
	uint32_t texture_get_texid(RID p_texture) const;
	Vector3i texture_get_size(RID p_texture) const;
	uint32_t texture_get_width(RID p_texture) const;
	uint32_t texture_get_height(RID p_texture) const;
	uint32_t texture_get_depth(RID p_texture) const;
	void texture_bind(RID p_texture, uint32_t p_texture_no);

	/* TEXTURE ATLAS API */

	void update_texture_atlas();
	void texture_atlas_redraw_textures();

	GLuint texture_atlas_get_texture() const;
	_FORCE_INLINE_ Rect2 texture_atlas_get_texture_rect(RID p_texture) {
		TextureAtlas::Texture *t = texture_atlas.textures.getptr(p_texture);
		if (!t) {
			return Rect2();
		}

		return t->uv_rect;
	}

	void texture_add_to_texture_atlas(RID p_texture);
	void texture_remove_from_texture_atlas(RID p_texture);
	void texture_atlas_mark_dirty_on_texture(RID p_texture);
	void texture_atlas_mark_draw_on_texture(RID p_texture);
	void texture_atlas_remove_texture(RID p_texture);

	/* AREA LIGHT ATLAS API */
	virtual void texture_add_to_area_light_atlas(RID p_texture) override {}
	virtual void texture_remove_from_area_light_atlas(RID p_texture) override {}

	/* DECAL API */

	bool owns_decal(RID p_rid) const { return decal_owner.owns(p_rid); }

	virtual RID decal_allocate() override;
	virtual void decal_initialize(RID p_decal) override;
	virtual void decal_free(RID p_decal) override;

	virtual void decal_set_size(RID p_decal, const Vector3 &p_size) override;
	virtual void decal_set_texture(RID p_decal, RSE::DecalTexture p_type, RID p_texture) override;
	virtual void decal_set_emission_energy(RID p_decal, float p_energy) override;
	virtual void decal_set_albedo_mix(RID p_decal, float p_mix) override;
	virtual void decal_set_modulate(RID p_decal, const Color &p_modulate) override;
	virtual void decal_set_cull_mask(RID p_decal, uint32_t p_layers) override;
	virtual void decal_set_distance_fade(RID p_decal, bool p_enabled, float p_begin, float p_length) override;
	virtual void decal_set_fade(RID p_decal, float p_above, float p_below) override;
	virtual void decal_set_normal_fade(RID p_decal, float p_fade) override;

	virtual AABB decal_get_aabb(RID p_decal) const override;
	virtual uint32_t decal_get_cull_mask(RID p_decal) const override;

	Dependency *decal_get_dependency(RID p_decal);

	/* DECAL ATLAS API */

	void update_decal_atlas();

	GLuint decal_atlas_get_texture() const;
	_FORCE_INLINE_ Rect2 decal_atlas_get_texture_rect(RID p_texture) {
		DecalAtlas::Texture *t = decal_atlas.textures.getptr(p_texture);
		if (!t) {
			return Rect2();
		}

		return t->uv_rect;
	}
	// Decals in the buffer for the view being drawn.
	uint32_t get_visible_decal_count() const { return decal_count; }
	void decal_atlas_set_filter(RSE::DecalFilter p_filter, bool p_force = false);

	virtual void texture_add_to_decal_atlas(RID p_texture, bool p_panorama_to_dp = false) override;
	virtual void texture_remove_from_decal_atlas(RID p_texture, bool p_panorama_to_dp = false) override;
	void decal_atlas_mark_dirty_on_texture(RID p_texture);
	void decal_atlas_remove_texture(RID p_texture);

	/* DECAL INSTANCE */

	bool owns_decal_instance(RID p_rid) const { return decal_instance_owner.owns(p_rid); }

	virtual RID decal_instance_create(RID p_decal) override;
	virtual void decal_instance_free(RID p_decal_instance) override;
	virtual void decal_instance_set_transform(RID p_decal_instance, const Transform3D &p_transform) override;
	virtual void decal_instance_set_sorting_offset(RID p_decal_instance, float p_sorting_offset) override;

	_FORCE_INLINE_ RID decal_instance_get_base(RID p_decal_instance) const {
		DecalInstance *di = decal_instance_owner.get_or_null(p_decal_instance);
		return di->decal;
	}

	_FORCE_INLINE_ Transform3D decal_instance_get_transform(RID p_decal_instance) const {
		DecalInstance *di = decal_instance_owner.get_or_null(p_decal_instance);
		return di->transform;
	}

	_FORCE_INLINE_ int32_t decal_instance_get_decal_id(RID p_decal_instance) const {
		DecalInstance *di = decal_instance_owner.get_or_null(p_decal_instance);
		return di->decal_id;
	}

	_FORCE_INLINE_ void decal_instance_set_cullmask(RID p_decal_instance, uint32_t p_cull_mask) const {
		DecalInstance *di = decal_instance_owner.get_or_null(p_decal_instance);
		di->cull_mask = p_cull_mask;
	}

	// Whether the last update_decal_buffer() put the decal in the buffer, at get_decal_map().
	_FORCE_INLINE_ bool is_decal_in_view(int32_t p_decal_id) const {
		return decal_id_allocator.view_stamp[p_decal_id] == decal_view_stamp;
	}

	_FORCE_INLINE_ uint8_t get_decal_map(int32_t p_decal_id) {
		return decal_id_allocator.map[p_decal_id];
	}

	/* DECAL DATA API */

	void free_decal_data();
	void set_max_decals(const uint32_t p_max_decals);
	GLuint get_decal_buffer() { return decal_buffer; }
	void update_decal_buffer(const PagedArray<RID> &p_decals, const Transform3D &p_camera_xform);

	/* RENDER TARGET API */

	static GLuint system_fbo;
	// The framebuffer to have bound while transform feedback runs.
	static GLuint get_feedback_fbo();

	RenderTarget *get_render_target(RID p_rid) { return render_target_owner.get_or_null(p_rid); }
	bool owns_render_target(RID p_rid) { return render_target_owner.owns(p_rid); }

	virtual RID render_target_create() override;
	virtual void render_target_free(RID p_rid) override;

	virtual void render_target_set_position(RID p_render_target, int p_x, int p_y) override;
	virtual Point2i render_target_get_position(RID p_render_target) const override;
	virtual void render_target_set_window_height(RID p_render_target, int p_height) override;
	virtual void render_target_set_size(RID p_render_target, int p_width, int p_height, uint32_t p_view_count) override;
	virtual Size2i render_target_get_size(RID p_render_target) const override;
	virtual void render_target_set_transparent(RID p_render_target, bool p_is_transparent) override;
	// The back buffer copy here is a plain copy of the framebuffer, alpha included, so there is nothing to keep.
	virtual void render_target_set_keep_back_buffer_alpha(RID p_render_target, bool p_keep) override {}
	virtual bool render_target_get_transparent(RID p_render_target) const override;
	virtual void render_target_set_direct_to_screen(RID p_render_target, bool p_direct_to_screen) override;
	virtual bool render_target_get_direct_to_screen(RID p_render_target) const override;
	virtual bool render_target_set_screen_if_possible(RID p_render_target, bool p_possible) override;
	// Ends what render_target_set_screen_if_possible() started (nothing if it did not), before something which needs the
	// target's texture. With p_keep_picture, what the window holds is copied into it, so this frame goes on as it was.
	void render_target_leave_screen(RID p_render_target, bool p_keep_picture);
	// A direct-to-screen target is the window itself, so it must be drawn the way up the screen shows it, not upside down as
	// a texture is. If it is, returns true, with the target's lower left corner in the window.
	bool render_target_get_screen_upright(RID p_render_target, Point2i &r_origin) const;
	virtual bool render_target_was_used(RID p_render_target) const override;
	void render_target_clear_used(RID p_render_target);
	virtual void render_target_set_msaa(RID p_render_target, RSE::ViewportMSAA p_msaa) override;
	virtual RSE::ViewportMSAA render_target_get_msaa(RID p_render_target) const override;
	virtual void render_target_set_msaa_needs_resolve(RID p_render_target, bool p_needs_resolve) override {}
	virtual bool render_target_get_msaa_needs_resolve(RID p_render_target) const override { return false; }
	virtual void render_target_do_msaa_resolve(RID p_render_target) override {}
	virtual void render_target_set_use_hdr(RID p_render_target, bool p_use_hdr_2d) override;
	virtual bool render_target_is_using_hdr(RID p_render_target) const override;
	// Converts the colour texture to linear light or to sRGB encoding, if the target blends 2D in linear light and holds the other.
	void render_target_set_color_linear(RID p_render_target, bool p_linear);
	// How many render targets blend 2D in linear light: while there are none, nothing needs to ask about a texture.
	uint32_t linear_render_target_count = 0;
	// Whether a texture's texels are sRGB-encoded colors: what Forward+ has an sRGB format for.
	static bool texture_holds_srgb(const Texture &p_texture);
	virtual void render_target_set_use_debanding(RID p_render_target, bool p_use_debanding) override {}
	virtual bool render_target_is_using_debanding(RID p_render_target) const override { return false; }

	// new
	void render_target_set_as_unused(RID p_render_target) override {
		render_target_clear_used(p_render_target);
	}

	GLuint render_target_get_color_internal_format(RID p_render_target) const;
	GLuint render_target_get_color_format(RID p_render_target) const;
	GLuint render_target_get_color_type(RID p_render_target) const;
	uint32_t render_target_get_color_format_size(RID p_render_target) const;

	void render_target_request_clear(RID p_render_target, const Color &p_clear_color) override;
	bool render_target_is_clear_requested(RID p_render_target) override;
	Color render_target_get_clear_request_color(RID p_render_target) override;
	void render_target_disable_clear_request(RID p_render_target) override;
	void render_target_do_clear_request(RID p_render_target) override;

	GLuint render_target_get_fbo(RID p_render_target) const;
	GLuint render_target_get_color(RID p_render_target) const;
	// Makes p_texture (a server texture) show p_tex_id, a 2D copy of the render target's color texture with its size and
	// internal format, read back as the render target's own texture is. p_tex_id stays the caller's.
	void render_target_copy_texture_set(RID p_texture, GLuint p_tex_id, RID p_render_target);
	GLuint render_target_get_depth(RID p_render_target) const;
	// Makes and attaches the depth buffer, for 3D drawn straight into the render target (2D has no use for one).
	void render_target_ensure_depth(RID p_render_target);
	// Frees it again when the 3D moves to internal buffers. Returns true when something was freed.
	bool render_target_release_depth(RID p_render_target);
	bool render_target_get_depth_has_stencil(RID p_render_target) const;
	void render_target_set_reattach_textures(RID p_render_target, bool p_reattach_textures) const;
	bool render_target_is_reattach_textures(RID p_render_target) const;

	virtual void render_target_set_sdf_size_and_scale(RID p_render_target, RSE::ViewportSDFOversize p_size, RSE::ViewportSDFScale p_scale) override;
	virtual Rect2i render_target_get_sdf_rect(RID p_render_target) const override;
	GLuint render_target_get_sdf_texture(RID p_render_target);
	GLuint render_target_get_sdf_framebuffer(RID p_render_target);
	void render_target_sdf_process(RID p_render_target);
	virtual void render_target_mark_sdf_enabled(RID p_render_target, bool p_enabled) override;
	bool render_target_is_sdf_enabled(RID p_render_target) const;

	void render_target_copy_to_back_buffer(RID p_render_target, const Rect2i &p_region, bool p_gen_mipmaps);
	void render_target_clear_back_buffer(RID p_render_target, const Rect2i &p_region, const Color &p_color);
	void render_target_gen_back_buffer_mipmaps(RID p_render_target, const Rect2i &p_region);

	virtual void render_target_set_vrs_mode(RID p_render_target, RSE::ViewportVRSMode p_mode) override {}
	virtual RSE::ViewportVRSMode render_target_get_vrs_mode(RID p_render_target) const override { return RSE::VIEWPORT_VRS_DISABLED; }
	virtual void render_target_set_vrs_update_mode(RID p_render_target, RSE::ViewportVRSUpdateMode p_mode) override {}
	virtual RSE::ViewportVRSUpdateMode render_target_get_vrs_update_mode(RID p_render_target) const override { return RSE::VIEWPORT_VRS_UPDATE_DISABLED; }
	virtual void render_target_set_vrs_texture(RID p_render_target, RID p_texture) override {}
	virtual RID render_target_get_vrs_texture(RID p_render_target) const override { return RID(); }

	virtual void render_target_set_override(RID p_render_target, RID p_color_texture, RID p_depth_texture, RID p_velocity_texture, RID p_velocity_depth_texture) override;
	virtual RID render_target_get_override_color(RID p_render_target) const override;
	virtual RID render_target_get_override_depth(RID p_render_target) const override;
	virtual RID render_target_get_override_velocity(RID p_render_target) const override;
	virtual RID render_target_get_override_velocity_depth(RID p_render_target) const override;

	virtual void render_target_set_render_region(RID p_render_target, const Rect2i &p_render_region) override;
	virtual Rect2i render_target_get_render_region(RID p_render_target) const override;

	virtual void render_target_set_subsampled_enabled(RID p_render_target, bool p_enabled) override {}
	virtual bool render_target_is_subsampled_enabled(RID p_render_target) const override { return false; }

	virtual void render_target_set_subsampled_allowed(RID p_render_target, bool p_allowed) override {}
	virtual bool render_target_is_subsampled_allowed(RID p_render_target) const override { return false; }

	virtual RID render_target_get_texture(RID p_render_target) override;

	virtual void render_target_set_velocity_target_size(RID p_render_target, const Size2i &p_target_size) override;
	virtual Size2i render_target_get_velocity_target_size(RID p_render_target) const override;

	void bind_framebuffer(GLuint framebuffer) {
		glBindFramebuffer(GL_FRAMEBUFFER, framebuffer);
	}

	void bind_framebuffer_system() {
		glBindFramebuffer(GL_FRAMEBUFFER, GLES3::TextureStorage::system_fbo);
	}

	String get_framebuffer_error(GLenum p_status);

	virtual void texture_2d_attach_streaming_state(RID p_texture, RID p_streaming_state) override {}
};

inline String TextureStorage::get_framebuffer_error(GLenum p_status) {
#if defined(DEBUG_ENABLED) && defined(GL_API_ENABLED)
	if (p_status == GL_FRAMEBUFFER_INCOMPLETE_ATTACHMENT) {
		return "GL_FRAMEBUFFER_INCOMPLETE_ATTACHMENT";
	} else if (p_status == GL_FRAMEBUFFER_INCOMPLETE_MISSING_ATTACHMENT) {
		return "GL_FRAMEBUFFER_INCOMPLETE_MISSING_ATTACHMENT";
	} else if (p_status == GL_FRAMEBUFFER_INCOMPLETE_DRAW_BUFFER) {
		return "GL_FRAMEBUFFER_INCOMPLETE_DRAW_BUFFER";
	} else if (p_status == GL_FRAMEBUFFER_INCOMPLETE_READ_BUFFER) {
		return "GL_FRAMEBUFFER_INCOMPLETE_READ_BUFFER";
	}
#endif
	return itos(p_status);
}

} // namespace GLES3

#endif // GLES3_ENABLED
