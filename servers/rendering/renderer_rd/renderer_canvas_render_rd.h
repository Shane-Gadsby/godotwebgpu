/**************************************************************************/
/*  renderer_canvas_render_rd.h                                           */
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

#include "core/templates/lru.h"
#include "servers/rendering/canvas_lighting_2d.h"
#include "servers/rendering/multi_uma_buffer.h"
#include "servers/rendering/renderer_canvas_render.h"
#include "servers/rendering/renderer_rd/effects/canvas_gi.h"
#include "servers/rendering/renderer_rd/pipeline_hash_map_rd.h"
#include "servers/rendering/renderer_rd/shaders/canvas.glsl.gen.h"
#include "servers/rendering/renderer_rd/shaders/canvas_occlusion.glsl.gen.h"
#include "servers/rendering/renderer_rd/storage_rd/material_storage.h"
#include "servers/rendering/rendering_device.h"
#include "servers/rendering/rendering_server_types.h"
#include "servers/rendering/shader_compiler.h"

class RendererCanvasRenderRD : public RendererCanvasRender {
	enum {
		BASE_UNIFORM_SET = 0,
		MATERIAL_UNIFORM_SET = 1,
		TRANSFORMS_UNIFORM_SET = 2,
		BATCH_UNIFORM_SET = 3,
	};

	const int SAMPLERS_BINDING_FIRST_INDEX = 11; // after the base set's buffers and textures (gi_texture is binding 10)
	// The size of the ring buffer to store GPU buffers. Triple-buffering the max expected frames in flight.
	static const uint32_t BATCH_DATA_BUFFER_COUNT = 3;

	enum ShaderVariant {
		SHADER_VARIANT_QUAD,
		SHADER_VARIANT_NINEPATCH,
		SHADER_VARIANT_PRIMITIVE,
		SHADER_VARIANT_PRIMITIVE_POINTS,
		SHADER_VARIANT_ATTRIBUTES,
		SHADER_VARIANT_ATTRIBUTES_POINTS,
		SHADER_VARIANT_MAX
	};

	enum {
		INSTANCE_FLAGS_LIGHT_COUNT_SHIFT = 0, // 4 bits for light count.

		INSTANCE_FLAGS_CLIP_RECT_UV = (1 << 4),
		INSTANCE_FLAGS_TRANSPOSE_RECT = (1 << 5),

		INSTANCE_FLAGS_NINEPACH_DRAW_CENTER = (1 << 8),
		INSTANCE_FLAGS_NINEPATCH_H_MODE_SHIFT = 9,
		INSTANCE_FLAGS_NINEPATCH_V_MODE_SHIFT = 11,

		INSTANCE_FLAGS_SHADOW_MASKED_SHIFT = 13, // 16 bits.
	};

	enum {
		BATCH_FLAGS_INSTANCING_MASK = 0x7F,
		BATCH_FLAGS_INSTANCING_HAS_COLORS = (1 << 7),
		BATCH_FLAGS_INSTANCING_HAS_CUSTOM_DATA = (1 << 8),

		BATCH_FLAGS_DEFAULT_NORMAL_MAP_USED = (1 << 9),
		BATCH_FLAGS_DEFAULT_SPECULAR_MAP_USED = (1 << 10),
		BATCH_FLAGS_DEFAULT_EMISSION_MAP_USED = (1 << 11), // CanvasTexture.emission_texture (board task 542).
	};

	enum {
		CANVAS_FLAGS_CONVERT_ATTRIBUTES_TO_LINEAR = (1 << 0),
		CANVAS_FLAGS_LIGHT_BLEND_ORDER_INDEPENDENT = (1 << 1), // CanvasLighting2D::STATE_FLAG_ORDER_INDEPENDENT_BLEND
	};

	enum {
		LIGHT_FLAGS_TEXTURE_MASK = 0xFFFF,
		LIGHT_FLAGS_BLEND_SHIFT = 16,
		LIGHT_FLAGS_BLEND_MASK = (3 << 16),
		LIGHT_FLAGS_BLEND_MODE_ADD = (0 << 16),
		LIGHT_FLAGS_BLEND_MODE_SUB = (1 << 16),
		LIGHT_FLAGS_BLEND_MODE_MIX = (2 << 16),
		LIGHT_FLAGS_BLEND_MODE_MASK = (3 << 16),
		LIGHT_FLAGS_HAS_SHADOW = (1 << 20),
		LIGHT_FLAGS_FILTER_SHIFT = 22

	};

	enum {
		MAX_RENDER_ITEMS = 256 * 1024,
		MAX_LIGHT_TEXTURES = 1024,
		MAX_LIGHTS_PER_ITEM = 16,
		MAX_LIGHTS_PER_RENDER = 256,
	};

	/****************/
	/**** SHADER ****/
	/****************/

	struct ShaderSpecialization {
		union {
			uint32_t packed_0;

			struct {
				uint32_t use_lighting : 1;
				uint32_t use_msdf : 1;
				uint32_t use_lcd : 1;
				uint32_t use_ambient_occlusion : 1;
				uint32_t use_tiled_lights : 1;
				uint32_t use_gi_capture : 1; // The GI variant: EMISSION and opacity only (board task 545).
				uint32_t use_gi : 1; // Items add the indirect light of the GI texture (board task 545, phase 9).
				uint32_t use_tiled_item_checks : 1; // Tiled lights: some light can refuse some item (light mask, z range), so the shader checks each (board task 588).
			};
		};
	};

	struct PipelineKey {
		ShaderVariant variant = SHADER_VARIANT_MAX;
		RD::FramebufferFormatID framebuffer_format_id = RD::INVALID_FORMAT_ID;
		RD::VertexFormatID vertex_format_id = RD::INVALID_ID;
		RD::RenderPrimitive render_primitive = RD::RENDER_PRIMITIVE_MAX;
		ShaderSpecialization shader_specialization = {};
		uint32_t lcd_blend = 0;
		uint32_t ubershader = 0;

		uint32_t hash() const {
			uint32_t h = hash_murmur3_one_32(variant);
			h = hash_murmur3_one_32(framebuffer_format_id, h);
			h = hash_murmur3_one_64((uint64_t)vertex_format_id, h);
			h = hash_murmur3_one_32(render_primitive, h);
			h = hash_murmur3_one_32(shader_specialization.packed_0, h);
			h = hash_murmur3_one_32(lcd_blend, h);
			h = hash_murmur3_one_32(ubershader, h);
			return hash_fmix32(h);
		}
	};

	struct CanvasShaderData : public RendererRD::MaterialStorage::ShaderData {
		Vector<ShaderCompiler::GeneratedCode::Texture> texture_uniforms;
		int blend_mode = 0;

		Vector<uint32_t> ubo_offsets;
		uint32_t ubo_size = 0;

		String code;
		RID version;
		PipelineHashMapRD<PipelineKey, CanvasShaderData, void (CanvasShaderData::*)(PipelineKey)> pipeline_hash_map;

		static const uint32_t VERTEX_INPUT_MASKS_SIZE = SHADER_VARIANT_MAX * 2;
		std::atomic<uint64_t> vertex_input_masks[VERTEX_INPUT_MASKS_SIZE] = {};

		bool uses_screen_texture = false;
		bool uses_screen_texture_mipmaps = false;
		bool uses_sdf = false;
		bool uses_time = false;

		void _clear_vertex_input_mask_cache();
		void _create_pipeline(PipelineKey p_pipeline_key);
		virtual void set_code(const String &p_Code);
		virtual bool is_animated() const;
		virtual bool casts_shadows() const;
		virtual RenderingServerTypes::ShaderNativeSourceCode get_native_source_code() const;
		virtual Pair<ShaderRD *, RID> get_native_shader_and_version() const;
		RID get_shader(ShaderVariant p_shader_variant, bool p_ubershader) const;
		uint64_t get_vertex_input_mask(ShaderVariant p_shader_variant, bool p_ubershader);
		bool is_valid() const;

		CanvasShaderData();
		virtual ~CanvasShaderData();
	};

	struct {
		// Data must be guaranteed to be erased before the rest on the destructor.
		CanvasShaderData *default_version_data = nullptr;
		CanvasShaderRD canvas_shader;
		RID default_version_rd_shader;
		RID quad_index_buffer;
		RID quad_index_array;
		RD::VertexFormatID quad_vertex_format_id;
		RD::VertexFormatID primitive_vertex_format_id;
		ShaderCompiler compiler;
		uint32_t pipeline_compilations[RSE::PIPELINE_SOURCE_MAX] = {};
		Mutex mutex;
	} shader;

	RendererRD::MaterialStorage::ShaderData *_create_shader_func();
	static RendererRD::MaterialStorage::ShaderData *_create_shader_funcs() {
		return static_cast<RendererCanvasRenderRD *>(singleton)->_create_shader_func();
	}

	struct CanvasMaterialData : public RendererRD::MaterialStorage::MaterialData {
		CanvasShaderData *shader_data = nullptr;
		RID uniform_set;
		RID uniform_set_srgb;

		virtual void set_render_priority(int p_priority) {}
		virtual void set_next_pass(RID p_pass) {}
		virtual bool update_parameters(const HashMap<StringName, Variant> &p_parameters, bool p_uniform_dirty, bool p_textures_dirty);
		virtual ~CanvasMaterialData();
	};

	RendererRD::MaterialStorage::MaterialData *_create_material_func(CanvasShaderData *p_shader);
	static RendererRD::MaterialStorage::MaterialData *_create_material_funcs(RendererRD::MaterialStorage::ShaderData *p_shader) {
		return static_cast<RendererCanvasRenderRD *>(singleton)->_create_material_func(static_cast<CanvasShaderData *>(p_shader));
	}

	/**************************/
	/**** CANVAS TEXTURES *****/
	/**************************/

	struct {
		RSE::CanvasItemTextureFilter default_filter;
		RSE::CanvasItemTextureRepeat default_repeat;
	} default_samplers;

	/******************/
	/**** POLYGONS ****/
	/******************/

	struct PolygonBuffers {
		RD::VertexFormatID vertex_format_id;
		RID vertex_buffer;
		RID vertex_array;
		RID index_buffer;
		RID indices;
		uint32_t primitive_count = 0;
	};

	struct {
		HashMap<PolygonID, PolygonBuffers> polygons;
		PolygonID last_id;
	} polygon_buffers;

	/********************/
	/**** PRIMITIVES ****/
	/********************/

	struct {
		RID index_array[4];
	} primitive_arrays;

	/*******************/
	/**** MATERIALS ****/
	/*******************/

	/******************/
	/**** LIGHTING ****/
	/******************/

	struct CanvasLight {
		RID texture;
		struct {
			bool enabled = false;
			float z_far;
			float y_offset;
			Transform2D directional_xform;
		} shadow;
	};

	RID_Owner<CanvasLight> canvas_light_owner;

	struct PositionalShadowRenderPushConstant {
		float modelview[8];
		float rotation[4];
		float direction[2];
		float z_far;
		uint32_t pad;
		float z_near;
		uint32_t cull_mode;
		float pad2[2];
	};

	struct ShadowRenderPushConstant {
		float projection[16];
		float modelview[8];
		float direction[2];
		float z_far;
		uint32_t cull_mode;
	};

	struct OccluderPolygon {
		RSE::CanvasOccluderPolygonCullMode cull_mode;
		int line_point_count;
		RID vertex_buffer;
		RID vertex_array;
		RID index_buffer;
		RID index_array;

		int sdf_point_count;
		int sdf_index_count;
		RID sdf_vertex_buffer;
		RID sdf_vertex_array;
		RID sdf_index_buffer;
		RID sdf_index_array;
		bool sdf_is_lines;
		// The CPU copy of the shape that the GI capture batches: a closed polygon's points and triangles, or the lines of one that
		// is open or does not triangulate (both ends of each line, which the capture thickens).
		Vector<Vector2> gi_points;
		Vector<int> gi_triangles;
		Vector<Vector2> gi_segments;
		uint64_t gi_version = 0; // unique for every shape set, so that the GI capture's cache sees a change.
	};

	struct LightUniform {
		float matrix[8]; //light to texture coordinate matrix
		float shadow_matrix[8]; //light to shadow coordinate matrix
		float color[4];

		uint8_t shadow_color[4];
		uint32_t flags; //index to light texture
		float shadow_pixel_size;
		float height;

		float position[2];
		float shadow_z_far_inv;
		float shadow_y_ofs;

		float atlas_rect[4];
	};

	RID_Owner<OccluderPolygon> occluder_polygon_owner;
	uint64_t occluder_gi_version = 0;

	enum ShadowRenderMode {
		SHADOW_RENDER_MODE_DIRECTIONAL_SHADOW,
		SHADOW_RENDER_MODE_POSITIONAL_SHADOW,
		SHADOW_RENDER_MODE_SDF,
	};

	enum {
		SHADOW_RENDER_SDF_TRIANGLES,
		SHADOW_RENDER_SDF_LINES,
	};

	struct {
		CanvasOcclusionShaderRD shader;
		RID shader_version;
		RID render_pipelines[2];
		RID sdf_render_pipelines[2];
		RD::VertexFormatID vertex_format;
		RD::VertexFormatID sdf_vertex_format;
		RD::FramebufferFormatID framebuffer_format;
		RD::FramebufferFormatID sdf_framebuffer_format;
	} shadow_render;

	/***************/
	/**** STATE ****/
	/***************/

	//state that does not vary across rendering all items

	struct InstanceData {
		float world[6];
		float ninepatch_pixel_size[2];
		union {
			//rect
			struct {
				float modulation[4];
				float ninepatch_margins[4];
				float dst_rect[4];
				float src_rect[4];
				float pad[2];
			};
			//primitive
			struct {
				float points[6]; // vec2 points[3]
				float uvs[6]; // vec2 points[3]
				uint32_t colors[6]; // colors encoded as half
			};
		};
		uint32_t flags;
		uint32_t instance_uniforms_ofs;
		uint32_t lights[4];
	};

	static_assert(sizeof(InstanceData) == 128, "2D instance data struct size must be 128 bytes");

	struct PushConstant {
		ShaderSpecialization shader_specialization;
		uint32_t specular_shininess;
		uint32_t batch_flags;
		float emission_energy; // CanvasTexture.emission_energy; only read with BATCH_FLAGS_DEFAULT_EMISSION_MAP_USED.

		float msdf[2];
		float color_texture_pixel_size[2];
	};

	struct PushConstantAttributes {
		PushConstant base;

		float world[6];
		uint32_t flags;
		uint32_t instance_uniforms_ofs;
		float modulation[4];
		uint32_t lights[4];

		operator PushConstant &() {
			return base;
		}
	};

	// TextureState is used to determine when a new batch is required due to a change of texture state.
	struct TextureState {
		static const uint32_t FILTER_SHIFT = 0;
		static const uint32_t FILTER_BITS = 3;
		static const uint32_t FILTER_MASK = (1 << FILTER_BITS) - 1;
		static const uint32_t REPEAT_SHIFT = FILTER_BITS;
		static const uint32_t REPEAT_BITS = 2;
		static const uint32_t REPEAT_MASK = (1 << REPEAT_BITS) - 1;
		static const uint32_t TEXTURE_IS_DATA_SHIFT = REPEAT_SHIFT + REPEAT_BITS;
		static const uint32_t TEXTURE_IS_DATA_BITS = 1;
		static const uint32_t TEXTURE_IS_DATA_MASK = (1 << TEXTURE_IS_DATA_BITS) - 1;
		static const uint32_t LINEAR_COLORS_SHIFT = TEXTURE_IS_DATA_SHIFT + TEXTURE_IS_DATA_BITS;
		static const uint32_t LINEAR_COLORS_BITS = 1;
		static const uint32_t LINEAR_COLORS_MASK = (1 << LINEAR_COLORS_BITS) - 1;

		RID texture;
		uint32_t other = 0;

		TextureState() {}

		TextureState(RID p_texture, RSE::CanvasItemTextureFilter p_base_filter, RSE::CanvasItemTextureRepeat p_base_repeat, bool p_texture_is_data, bool p_use_linear_colors) {
			texture = p_texture;
			other = (((uint32_t)p_base_filter & FILTER_MASK) << FILTER_SHIFT) |
					(((uint32_t)p_base_repeat & REPEAT_MASK) << REPEAT_SHIFT) |
					(((uint32_t)p_texture_is_data & TEXTURE_IS_DATA_MASK) << TEXTURE_IS_DATA_SHIFT) |
					(((uint32_t)p_use_linear_colors & LINEAR_COLORS_MASK) << LINEAR_COLORS_SHIFT);
		}

		_ALWAYS_INLINE_ RSE::CanvasItemTextureFilter texture_filter() const {
			return (RSE::CanvasItemTextureFilter)((other >> FILTER_SHIFT) & FILTER_MASK);
		}

		_ALWAYS_INLINE_ RSE::CanvasItemTextureRepeat texture_repeat() const {
			return (RSE::CanvasItemTextureRepeat)((other >> REPEAT_SHIFT) & REPEAT_MASK);
		}

		_ALWAYS_INLINE_ bool linear_colors() const {
			return (other >> LINEAR_COLORS_SHIFT) & LINEAR_COLORS_MASK;
		}

		_ALWAYS_INLINE_ bool texture_is_data() const {
			return (other >> TEXTURE_IS_DATA_SHIFT) & TEXTURE_IS_DATA_MASK;
		}

		_ALWAYS_INLINE_ bool operator==(const TextureState &p_val) const {
			return (texture == p_val.texture) && (other == p_val.other);
		}

		_ALWAYS_INLINE_ bool operator!=(const TextureState &p_val) const {
			return (texture != p_val.texture) || (other != p_val.other);
		}

		_ALWAYS_INLINE_ bool is_valid() const { return texture.is_valid(); }
		_ALWAYS_INLINE_ bool is_null() const { return texture.is_null(); }

		uint32_t hash() const {
			uint32_t hash = hash_murmur3_one_64(texture.get_id());
			return hash_murmur3_one_32(other, hash);
		}
	};

	struct TextureInfo {
		TextureState state;
		RID diffuse;
		RID normal;
		RID specular;
		RID emission;
		RID sampler;
		Vector2 texpixel_size;
		uint32_t specular_shininess = 0;
		float emission_energy = 1.0;
		uint32_t flags = 0;
	};

	/// A key used to uniquely identify a distinct BATCH_UNIFORM_SET
	struct RIDSetKey {
		TextureState state;

		RIDSetKey() {
		}

		RIDSetKey(TextureState p_state) :
				state(p_state) {
		}

		_ALWAYS_INLINE_ bool operator==(const RIDSetKey &p_val) const {
			return state == p_val.state;
		}

		_ALWAYS_INLINE_ bool operator!=(const RIDSetKey &p_val) const {
			return !(*this == p_val);
		}

		_ALWAYS_INLINE_ uint32_t hash() const {
			return state.hash();
		}
	};

	static void _before_evict(RendererCanvasRenderRD::RIDSetKey &p_key, RID &p_rid);
	static void _uniform_set_invalidation_callback(void *p_userdata);
	static void _canvas_texture_invalidation_callback(bool p_deleted, void *p_userdata);

	typedef LRUCache<RIDSetKey, RID, HashMapHasherDefault, HashMapComparatorDefault<RIDSetKey>, _before_evict> RIDCache;
	RIDCache rid_set_to_uniform_set;
	/// Maps a CanvasTexture to its associated uniform sets, which must
	/// be invalidated when the CanvasTexture is updated, such as changing the
	/// diffuse texture.
	HashMap<RID, TightLocalVector<RID>> canvas_texture_to_uniform_set;

	static constexpr uint32_t PUSH_DATA_INSTANCE_COUNT = 0x8000'0000; // Use high bit to indicate instance data comes from push_data.
	static constexpr uint32_t INSTANCE_COUNT_MASK = 0x7fff'ffff;

	struct Batch {
		/// First instance index into the instance buffer for this batch.
		uint32_t start = 0;
		/// Number of instances in this batch.
		uint32_t instance_count = 0;
		/// Resource ID of the instance buffer for this batch.
		RID instance_buffer; // UMA
		/// Push-constant payload for non-VAO draws.
		InstanceData push_data = {};

		TextureInfo *tex_info;

		Color modulate = Color(1.0, 1.0, 1.0, 1.0);
		float msdf_pix_range = 0.0;
		float msdf_outline = 0.0;

		Item *clip = nullptr;

		RID material;
		CanvasMaterialData *material_data = nullptr;

		const Item::Command *command = nullptr;
		Item::Command::Type command_type = Item::Command::TYPE_ANIMATION_SLICE; // Can default to any type that doesn't form a batch.
		ShaderVariant shader_variant = SHADER_VARIANT_QUAD;
		RD::RenderPrimitive render_primitive = RD::RENDER_PRIMITIVE_TRIANGLES;
		bool use_lighting = false;
		bool use_msdf = false;
		bool use_lcd = false;
		bool has_blend = false;

		// batch-specific data
		union {
			// TYPE_PRIMITIVE
			uint32_t primitive_points = 0;
			// TYPE_PARTICLES
			uint32_t mesh_instance_count;
		};
		uint32_t flags = 0;
		// Where a canvas group run drew the children of a group that have a clip rectangle, as two signed 16 bit pixel offsets (x low,
		// y high): the rectangle moves with them. 0 for everything else (see InstanceData::lights).
		uint32_t clip_shift = 0;

		_FORCE_INLINE_ PushConstant push_constant() const {
			PushConstant pc;
			pc.specular_shininess = tex_info->specular_shininess;
			pc.batch_flags = tex_info->flags | flags;
			pc.emission_energy = tex_info->emission_energy;

			pc.msdf[0] = msdf_pix_range;
			pc.msdf[1] = msdf_outline;
			pc.color_texture_pixel_size[0] = tex_info->texpixel_size.x;
			pc.color_texture_pixel_size[1] = tex_info->texpixel_size.y;
			return pc;
		}

		_FORCE_INLINE_ PushConstantAttributes push_constant_attributes() const {
			PushConstantAttributes pc;
			pc.base = push_constant();
			memcpy(pc.world, push_data.world, sizeof(pc.world));
			memcpy(pc.modulation, push_data.modulation, sizeof(pc.modulation));
			memcpy(pc.lights, push_data.lights, sizeof(pc.lights));
			pc.flags = push_data.flags;
			pc.instance_uniforms_ofs = push_data.instance_uniforms_ofs;
			return pc;
		}
	};

	HashMap<TextureState, TextureInfo, HashMapHasherDefault, HashMapComparatorDefault<TextureState>, PagedAllocator<HashMapElement<TextureState, TextureInfo>>> texture_info_map;

	struct State {
		//state buffer
		struct Buffer {
			float canvas_transform[16];
			float screen_transform[16];
			float canvas_normal_transform[16];
			float canvas_modulate[4];

			float screen_pixel_size[2];
			float time;
			uint32_t use_pixel_snap;

			float sdf_to_tex[4];
			float sdf_to_screen[2];
			float screen_to_sdf[2];

			uint32_t directional_light_count;
			float tex_to_sdf;
			float shadow_pixel_size;
			uint32_t flags;

			float ambient_occlusion[4]; // Radius, intensity and power of LightingEnvironment2D's ambient occlusion.
			float gi_params[4]; // gi_bounce_strength and the GI pixels per viewport pixel (read when the GI texture is bound).
		};

		LocalVector<Batch> canvas_instance_batches;
		uint32_t current_batch_index = 0;

		static_assert(std::is_trivially_destructible_v<InstanceData>);
		static_assert(std::is_trivially_constructible_v<InstanceData>);

		MultiUmaBuffer<1u> instance_buffers = MultiUmaBuffer<1u>("CANVAS_INSTANCE_DATA");
		/// A pointer to the current instance buffer retrieved from <c>instance_buffers</c>.
		InstanceData *instance_data = nullptr;
		/// The index of the next instance to be added to <c>instance_data</c>.
		uint32_t instance_data_index = 0;
		/// Save the previous instance data to allow us to append .
		InstanceData *prev_instance_data = nullptr;
		uint32_t prev_instance_data_index = 0;

		InstanceData intermediary_instance_data;

		uint32_t max_instances_per_buffer = 16384;
		uint32_t max_instance_buffer_size = 16384 * sizeof(InstanceData);

		Vector<RD::Uniform> batch_texture_uniforms;
		RID current_batch_uniform_set;

		LightUniform *light_uniforms = nullptr;

		RID lights_storage_buffer;
		RID tiled_lights_buffer; // the screen tile light lists (tiled lights, task 546), grown when a larger render needs it
		uint32_t tiled_lights_buffer_words = 0;
		CanvasLighting2D::TileLists tiled_lists;
		CanvasLighting2D::LightGrid light_grid; // the render's positional lights by where they are, built with the light buffer (task 949)
		RID canvas_state_buffer;
		RID shadow_sampler;
		RID shadow_texture;
		RID shadow_depth_texture;
		RID shadow_fb;
		int shadow_texture_size = 2048;

		RID shadow_occluder_buffer;
		uint32_t shadow_occluder_buffer_size;
		RID shadow_ocluder_uniform_set;

		RID default_transforms_uniform_set;

		double time;

	} state;

	Item *items[MAX_RENDER_ITEMS];
	LocalVector<Item *> group_run_children; // (see _plan_canvas_group_run)
	LocalVector<Item *> group_run_screen;
	LocalVector<Vector2i> group_run_children_shift; // where each of those is drawn in the back buffer, relative to where it stands (task 528)
	LocalVector<Vector2i> group_run_screen_shift;
	bool group_run_shift_ok = false; // groups of a run may be drawn elsewhere in the back buffer (no lights), for this canvas_render_items()
	bool batch_clear_back_buffer = false; // the next _render_batch_items() into the back buffer clears it as its pass begins
	LocalVector<Item *> group_run_pending; // the items waiting on the target while a run draws its children first
	LocalVector<Vector2i> items_shift; // parallel to items[]: for a run's items, the shift of their group; all zero outside a _render_batch_items() call
	bool items_shifted = false;
	uint32_t record_group_shift = 0; // for _record_item_commands(): the shift of the item it records, packed (lights[0] of its instances)
	int light_stats_printed = 0;
	String last_light_stats;
	CanvasLighting2D::FrameState lighting_2d; // light selection, the order-independent blend and the directional masks of this canvas_render_items() (task 538)
	bool lighting_tiled_item_checks = false; // with lighting_tiled_lights: the shader must check each light against the item's light mask and z (task 588)
	bool lighting_tiled_lights = false; // this canvas_render_items() reads its lights from the screen tile lists (task 546)
	// 2D global illumination (board task 545, renderer_canvas_render_rd_gi.cpp): the passes, and whether this canvas_render_items() is
	// the capture of the GI items into the GI target (the items draw with the GI variant, no lights, premultiplied blend).
	RendererRD::CanvasGI *canvas_gi = nullptr;
	bool gi_capture_pass = false;
	float gi_capture_bounce = 0.0f;
	float gi_capture_scale = 1.0f; // GI pixels per viewport pixel
	// Phase 9: the items of this canvas_render_items() add the GI texture's light when this is valid (the viewport's passes ran).
	RID lighting_gi_texture;
	int lighting_gi_item_mask = 0;
	float lighting_gi_scale = 1.0f; // GI pixels per viewport pixel
	RID _gi_bound_texture; // what _create_base_uniform_set() binds at binding 10 for the render target it makes the set of
	// The items that stand for the lights with gi_contribute in the GI capture, kept from frame to frame.
	LocalVector<Item *> gi_light_items;
	void _gi_draw_occluders(RID p_to_render_target, const Transform2D &p_canvas_transform);
	void _gi_update(RID p_to_render_target, Item *p_item_list, Light *p_light_list, const Transform2D &p_canvas_transform, RSE::CanvasItemTextureFilter p_default_filter, RSE::CanvasItemTextureRepeat p_default_repeat, bool p_snap_2d_vertices_to_pixel);

	bool lighting_ambient_occlusion = false; // the viewport's LightingEnvironment2D asks for ambient occlusion in this canvas_render_items() (task 543)

	TextureInfo default_texture_info;

	bool using_directional_lights = false;
	RID default_canvas_texture;

	RID default_canvas_group_shader;
	RID default_canvas_group_material;
	RID default_clip_children_material;
	RID default_clip_children_shader;

	RSE::CanvasItemTextureFilter default_filter = RSE::CANVAS_ITEM_TEXTURE_FILTER_LINEAR;
	RSE::CanvasItemTextureRepeat default_repeat = RSE::CANVAS_ITEM_TEXTURE_REPEAT_DISABLED;

	RID _create_base_uniform_set(RID p_to_render_target, bool p_backbuffer);
	void _update_tiled_lights(Light *p_light_list, const Item *p_item_list, const Size2i &p_target_size);

	bool debug_redraw = false;
	Color debug_redraw_color;
	double debug_redraw_time = 1.0;

	// A structure to store cached render target information
	struct RenderTarget {
		// Current render target for the canvas.
		RID render_target;
		bool use_linear_colors = false;
	};

	inline RID _get_pipeline_specialization_or_ubershader(CanvasShaderData *p_shader_data, PipelineKey &r_pipeline_key, PushConstant &r_push_constant, RID p_mesh_instance = RID(), void *p_surface = nullptr, uint32_t p_surface_index = 0, RID *r_vertex_array = nullptr);
	// Consecutive canvas groups drawn through the engine's default group shader (a plain opacity group), planned as one run: their
	// children are drawn into the back buffer together and their pictures put on the target together, so each further group costs no
	// extra clear and render pass (see the main loop in canvas_render()). Returns the number of groups; fewer than two means none.
	// Both read the list in order and every decision depends only on the items before it, so each keeps its state at the places a run
	// of items begins (the checkpoints) and a plan whose list changed from one item on resumes from the last checkpoint before it
	// (canvas_group_run_cache.cpp, task 559). Each returns the position of the checkpoint it began from (0: from the first item).
	struct GroupPlanPass;
	struct GroupHoistPass;
	struct GroupRunPlan;
	uint32_t _plan_canvas_group_run(Item *p_first, GroupPlanPass &r_pass, uint32_t p_checkpoint, int p_start_budget, const Size2i &p_backbuffer_size);
	void _plan_canvas_group_run_output(const GroupPlanPass &p_pass, GroupRunPlan &r_plan);
	uint32_t _hoist_canvas_group_run(Item *p_first, GroupHoistPass &r_pass, uint32_t p_checkpoint, int p_start_budget);
	bool _hoist_canvas_group_run_apply(Item *p_first, GroupRunPlan &r_plan, int p_planned);
	void _set_item_shift(uint32_t p_index, const Vector2i &p_shift);
	bool _canvas_group_run_item_ok(Item *p_item);
	bool _canvas_group_run_rects(Item *p_owner, Rect2i &r_own, Rect2i &r_reach);
	int group_hoist_budget = 0; // steps and rectangle tests _hoist_canvas_group_run() may still make in this frame

	// The plan of a canvas group run and the hoist before it, kept from frame to frame while nothing they read has changed (task 549).
	// What they read of each item of the list they walk is a GroupRunKey; a plan is reused when the keys of the same items, in the
	// same order, are the same (_group_run_keys_match()), so a static page plans its groups once. canvas_group_run_cache.cpp.
	struct GroupRunKey {
		Item *item;
		Item *group_owner;
		Item *material_owner;
		RID material;
		RID owner_material; // the material of material_owner
		Rect2 rect; // global_rect_cache
		float transform[4]; // final_transform's first two columns
		uint32_t flags; // what the item has (a copy of the back buffer, a skeleton, ...), see _group_run_key_fill()
		uint32_t shader; // what the material's shader says (uses the screen, time, a distance field)
		uint32_t group_mode;
		float group_sample_reach;
		float group_clear_margin;
		uint32_t group_blur_mipmaps;
	};
	// The state of _plan_canvas_group_run() before the item at a position: the lists it had made (the entries past the sizes belong to
	// later items), what it counted, and what it had spent of the budget. Pushed where no group is open, where nothing later has
	// been read yet, so the pass can be taken up again from there (prev is the item before, null at the first).
	struct GroupPlanCheckpoint {
		uint32_t pos = 0;
		Item *prev = nullptr;
		uint32_t children = 0;
		uint32_t screen = 0;
		uint32_t rects = 0;
		int groups = 0;
		int shifted = 0;
		Item *last_good = nullptr;
		Rect2i clear;
		int used = 0;
		bool operator==(const GroupPlanCheckpoint &p_other) const {
			return pos == p_other.pos && prev == p_other.prev && children == p_other.children && screen == p_other.screen && rects == p_other.rects && groups == p_other.groups && shifted == p_other.shifted && last_good == p_other.last_good && clear == p_other.clear && used == p_other.used;
		}
	};
	struct GroupPlanPass {
		LocalVector<Item *> children; // as found: before the groups left open are taken off and the order is changed for the shifts
		LocalVector<Item *> screen;
		LocalVector<Vector2i> children_shift;
		LocalVector<Vector2i> screen_shift;
		LocalVector<Rect2i> rects; // what each group of the run clears and reads
		LocalVector<Rect2i> owns; // what each draws
		LocalVector<GroupPlanCheckpoint> checkpoints;
		int groups = 0;
		int shifted = 0;
		Item *last_good = nullptr;
		Rect2i clear;
		bool open = false; // the pass ended with a group begun and its owner not reached
		uint32_t children_mark = 0;
		uint32_t screen_mark = 0;
		uint32_t visited = 0; // items looked at
		int used = 0; // of the budget the pass began with
	};
	struct GroupHoistSegment {
		Item *first; // a group (its children up to its owner) or a single item
		Item *last;
		bool taken;
		uint32_t position; // of first in the list given
		uint32_t count; // items
		bool operator==(const GroupHoistSegment &p_other) const {
			return first == p_other.first && last == p_other.last && taken == p_other.taken && position == p_other.position && count == p_other.count;
		}
	};
	struct GroupHoistCheckpoint {
		uint32_t pos = 0; // position in the list of the segment about to be looked at
		Item *prev = nullptr;
		uint32_t segments = 0;
		uint32_t skipped = 0;
		uint32_t owns = 0;
		int steps = 0;
		int taken_count = 0;
		int last_taken = -1;
		int first_skipped = -1;
		uint32_t visited = 0;
		int used = 0;
		bool operator==(const GroupHoistCheckpoint &p_other) const {
			return pos == p_other.pos && prev == p_other.prev && segments == p_other.segments && skipped == p_other.skipped && owns == p_other.owns && steps == p_other.steps && taken_count == p_other.taken_count && last_taken == p_other.last_taken && first_skipped == p_other.first_skipped && visited == p_other.visited && used == p_other.used;
		}
	};
	struct GroupHoistPass {
		LocalVector<GroupHoistSegment> segments;
		LocalVector<Rect2i> skipped; // what the segments left behind draw
		LocalVector<Rect2i> owns; // of the groups taken: what they draw, and what they clear and read
		LocalVector<Rect2i> reaches;
		LocalVector<GroupHoistCheckpoint> checkpoints;
		int taken_count = 0;
		int last_taken = -1;
		int first_skipped = -1;
		bool rejected = false; // the first group could not be in a run
		uint32_t visited = 0; // how far into the list it looked
		int used = 0;
	};
	struct GroupRunPlan {
		bool used = false;
		uint64_t clock = 0; // when it was last reused or made
		Item *first = nullptr;
		bool shift_ok = false;
		bool hoists = false;
		Size2i backbuffer_size;
		LocalVector<GroupRunKey> keys; // of the items the plan looked at, in the order of the list as it was given
		uint32_t count = 0; // the items they cover
		Item *tail = nullptr; // the item after them
		int budget_used = 0; // of group_hoist_budget
		LocalVector<Item *> hoist_before; // the items the hoist moved, as they stood, and as they were put (empty: no hoist)
		LocalVector<Item *> hoist_after;
		LocalVector<uint32_t> hoist_perm; // for each of hoist_after, its place in hoist_before
		Item *hoist_rest = nullptr; // what followed the items the hoist moved
		bool hoisted = false; // plan_b is the plan that counts (the list was changed)
		LocalVector<Item *> children;
		LocalVector<Item *> screen;
		LocalVector<Vector2i> children_shift;
		LocalVector<Vector2i> screen_shift;
		Item *last = nullptr;
		Rect2i clear;
		int shifted = 0;
		int groups = 0;
		// The passes that made it, to resume from (task 559): the plan of the list given, the hoist, and the plan of the list the hoist changed.
		GroupPlanPass plan_a;
		GroupHoistPass hoist;
		GroupPlanPass plan_b;
	};
	enum {
		GROUP_RUN_PLANS = 32,
		GROUP_RUN_PLAN_MAX_ITEMS = 4096,
	};
	GroupRunPlan group_run_plans[GROUP_RUN_PLANS];
	GroupRunPlan group_run_spare; // what a frame makes when it is not kept, or the cache is off
	GroupRunPlan group_run_verify; // the plan made from the first item in verification, to compare with the one reused or resumed
	LocalVector<uint32_t> group_run_old_perm;
	uint64_t group_run_plan_clock = 0;
	LocalVector<Item *> group_plan_ordered; // the lists of the planning, kept to reuse their memory
	LocalVector<Item *> group_run_seen; // the items of a plan being kept, in order
	LocalVector<Vector2i> group_plan_ordered_shift;
	LocalVector<Vector2i> group_plan_kinds;
	uint64_t group_run_plan_usec = 0; // spent in _plan_canvas_group_run_cached() in this canvas_render_items(), for the verbose log
	uint32_t group_run_plans_reused = 0; // for the verbose log
	uint32_t group_run_plans_made = 0;
	uint32_t group_run_plans_resumed = 0; // of the made ones, those that began past the first item
	struct GroupRunShaderMemo { // what the shaders asked of in one pass said (nothing changes in the middle of a pass)
		const CanvasShaderData *shader[8];
		uint32_t bits[8];
		uint32_t count = 0;
	};
	void _group_run_key_fill(GroupRunKey &r_key, Item *p_item, uint32_t p_skip, GroupRunShaderMemo &r_memo);
	uint32_t _group_run_keys_match(const GroupRunPlan &p_plan, Item *p_first, uint32_t p_skip);
	void _group_run_plan_build(GroupRunPlan &r_plan, Item *p_first, bool p_hoists, const Size2i &p_backbuffer_size, uint32_t p_changed, uint32_t p_skip, bool p_keep, bool &r_resumed);
	const char *_group_run_plan_diff(const GroupRunPlan &p_a, const GroupRunPlan &p_b);
	int _plan_canvas_group_run_cached(Item *p_first, bool p_hoists, Item *&r_last, Rect2i &r_clear, const Size2i &p_backbuffer_size, int &r_shifted);
	void _render_batch_items(RenderTarget p_to_render_target, int p_item_count, const Transform2D &p_canvas_transform_inverse, Light *p_lights, bool &r_sdf_used, bool p_to_backbuffer = false, RenderingServerTypes::RenderInfo *r_render_info = nullptr);
	void _record_item_commands(const Item *p_item, RenderTarget p_render_target, const Transform2D &p_base_transform, Item *&r_current_clip, Light *p_lights, bool &r_batch_broken, bool &r_sdf_used, Batch *&r_current_batch);
	void _render_batch(RD::DrawListID p_draw_list, CanvasShaderData *p_shader_data, RenderingDevice::FramebufferFormatID p_framebuffer_format, Light *p_lights, const Batch *p_batch, RenderingServerTypes::RenderInfo *r_render_info = nullptr);
	void _prepare_batch_texture_info(RID p_texture, TextureState &p_state, TextureInfo *p_info);

	// non-UMA
	InstanceData *new_instance_data(Batch &p_current_batch, const InstanceData &template_instance, bool p_use_push_data = false);
	[[nodiscard]] Batch *_new_batch(bool &r_batch_broken);
	void _add_to_batch(bool &r_batch_broken, Batch *&r_current_batch);
	void _allocate_instance_buffer();

	_FORCE_INLINE_ void _update_transform_2d_to_mat2x4(const Transform2D &p_transform, float *p_mat2x4);
	_FORCE_INLINE_ void _update_transform_2d_to_mat2x3(const Transform2D &p_transform, float *p_mat2x3);

	_FORCE_INLINE_ void _update_transform_2d_to_mat4(const Transform2D &p_transform, float *p_mat4);
	_FORCE_INLINE_ void _update_transform_to_mat4(const Transform3D &p_transform, float *p_mat4);

	void _update_shadow_atlas();
	void _update_occluder_buffer(uint32_t p_size);

public:
	PolygonID request_polygon(const Vector<int> &p_indices, const Vector<Point2> &p_points, const Vector<Color> &p_colors, const Vector<Point2> &p_uvs = Vector<Point2>(), const Vector<int> &p_bones = Vector<int>(), const Vector<float> &p_weights = Vector<float>(), int p_count = -1) override;
	void free_polygon(PolygonID p_polygon) override;

	RID light_create() override;
	void light_set_texture(RID p_rid, RID p_texture) override;
	void light_set_use_shadow(RID p_rid, bool p_enable) override;
	void light_update_shadow(RID p_rid, int p_shadow_index, const Transform2D &p_light_xform, int p_light_mask, float p_near, float p_far, LightOccluderInstance *p_occluders, const Rect2 &p_light_rect, float p_filter_reach) override;
	void light_update_directional_shadow(RID p_rid, int p_shadow_index, const Transform2D &p_light_xform, int p_light_mask, float p_cull_distance, const Rect2 &p_clip_rect, LightOccluderInstance *p_occluders) override;

	virtual void render_sdf(RID p_render_target, LightOccluderInstance *p_occluders) override;
	virtual Dictionary canvas_gi_get_info(RID p_render_target) override;

	RID occluder_polygon_create() override;
	void occluder_polygon_set_shape(RID p_occluder, const Vector<Vector2> &p_points, bool p_closed) override;
	void occluder_polygon_set_cull_mode(RID p_occluder, RSE::CanvasOccluderPolygonCullMode p_mode) override;

	void canvas_render_items(RID p_to_render_target, Item *p_item_list, const Color &p_modulate, Light *p_light_list, Light *p_directional_light_list, const Transform2D &p_canvas_transform, RSE::CanvasItemTextureFilter p_default_filter, RSE::CanvasItemTextureRepeat p_default_repeat, bool p_snap_2d_vertices_to_pixel, bool &r_sdf_used, RenderingServerTypes::RenderInfo *r_render_info = nullptr) override;

	virtual void set_shadow_texture_size(int p_size) override;

	void set_debug_redraw(bool p_enabled, double p_time, const Color &p_color) override;
	uint32_t get_pipeline_compilations(RSE::PipelineSource p_source) override;

	void set_time(double p_time);
	void update() override;
	bool free(RID p_rid) override;
	RendererCanvasRenderRD();
	~RendererCanvasRenderRD();
};
