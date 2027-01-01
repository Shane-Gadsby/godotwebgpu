/**************************************************************************/
/*  rasterizer_canvas_gles3.h                                             */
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

#include "drivers/gles3/effects/canvas_gi.h"
#include "drivers/gles3/shaders/canvas.glsl.gen.h"
#include "drivers/gles3/shaders/canvas_occlusion.glsl.gen.h"
#include "drivers/gles3/storage/material_storage.h"
#include "servers/rendering/canvas_lighting_2d.h"
#include "servers/rendering/renderer_canvas_render.h"
#include "servers/rendering/rendering_server_enums.h"

class RasterizerCanvasGLES3 : public RendererCanvasRender {
	static RasterizerCanvasGLES3 *singleton;

	_FORCE_INLINE_ void _update_transform_2d_to_mat2x4(const Transform2D &p_transform, float *p_mat2x4);
	_FORCE_INLINE_ void _update_transform_2d_to_mat2x3(const Transform2D &p_transform, float *p_mat2x3);

	_FORCE_INLINE_ void _update_transform_2d_to_mat4(const Transform2D &p_transform, float *p_mat4);
	_FORCE_INLINE_ void _update_transform_to_mat4(const Transform3D &p_transform, float *p_mat4);

	enum {
		INSTANCE_FLAGS_LIGHT_COUNT_SHIFT = 0, // 4 bits for light count.

		INSTANCE_FLAGS_CLIP_RECT_UV = (1 << 4),
		INSTANCE_FLAGS_TRANSPOSE_RECT = (1 << 5),
		INSTANCE_FLAGS_USE_MSDF = (1 << 6),
		INSTANCE_FLAGS_USE_LCD = (1 << 7),

		INSTANCE_FLAGS_NINEPACH_DRAW_CENTER = (1 << 8),
		INSTANCE_FLAGS_NINEPATCH_H_MODE_SHIFT = 9,
		INSTANCE_FLAGS_NINEPATCH_V_MODE_SHIFT = 11,

		INSTANCE_FLAGS_SHADOW_MASKED_SHIFT = 13, // 16 bits.
		// Tiled lights (task 918): the item takes its lights from the screen tile lists; lights[1] is its light mask and lights[2] its z.
		INSTANCE_FLAGS_TILED = (1 << 29),
		// 2D global illumination (board task 919): the item receives it (its light mask meets the environment's gi_item_mask).
		INSTANCE_FLAGS_GI = (1 << 30),
		// In the GI capture, bits 0 and 1 of the flags are the item's gi_mode, this one whether an emitter also sends out its own
		// color, and lights[1] its emission energy.
		INSTANCE_FLAGS_GI_EMIT_COLOR = (1 << 2),
	};

	enum {
		GI_TEXTURE_UNIT = 12, // 2D global illumination's cascade 0, `texunit:-12` in canvas.glsl.
		TILED_TEXTURE_UNIT = 11, // Counted down from Config::renderer_texture_unit_end, as `texunit:-11` in canvas.glsl.
		TILED_TEXTURE_WIDTH = 256, // Texels.
		TILED_RENDERER_UNITS = 7, // What a tiled program samples of the renderer's: colour, both atlases, three maps and the lists.
		BATCH_TEXTURE_SLOTS = 8, // `color_texture` and `color_texture_1` to `_7` in canvas.glsl (board task 916).
	};

	enum {
		BATCH_FLAGS_INSTANCING_MASK = 0x7F,
		BATCH_FLAGS_INSTANCING_HAS_COLORS = (1 << 7),
		BATCH_FLAGS_INSTANCING_HAS_CUSTOM_DATA = (1 << 8),

		BATCH_FLAGS_DEFAULT_NORMAL_MAP_USED = (1 << 9),
		BATCH_FLAGS_DEFAULT_SPECULAR_MAP_USED = (1 << 10),
		BATCH_FLAGS_DEFAULT_EMISSION_MAP_USED = (1 << 11), // CanvasTexture.emission_texture (board task 542).
		BATCH_FLAGS_TEXTURE_SRGB = (1 << 12), // Its texels are sRGB-encoded colors: HDR 2D decodes them.
		BATCH_FLAGS_EMISSION_SRGB = (1 << 13),
	};

	// The bits of a batch's flags which its texture decides.
	// Sleeping starts at 4 frames and doubles up to 64.
	static constexpr uint32_t REPLAY_MISSES_BEFORE_SLEEP = 4;
	static constexpr uint32_t REPLAY_MISSES_MAX = REPLAY_MISSES_BEFORE_SLEEP + 4;
	static constexpr uint32_t REPLAY_TEXTURE_FLAGS = BATCH_FLAGS_DEFAULT_NORMAL_MAP_USED | BATCH_FLAGS_DEFAULT_SPECULAR_MAP_USED | BATCH_FLAGS_DEFAULT_EMISSION_MAP_USED | BATCH_FLAGS_TEXTURE_SRGB | BATCH_FLAGS_EMISSION_SRGB;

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
		MIN_INSTANCES = 1024, // The size the instance data pool starts at.
		SHRINK_AFTER_FRAMES = 600,
		MAX_LIGHT_TEXTURES = 1024,
		MAX_LIGHTS_PER_ITEM = 16,
		DEFAULT_MAX_LIGHTS_PER_RENDER = 256,
	};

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

	struct OccluderPolygon {
		RSE::CanvasOccluderPolygonCullMode cull_mode = RSE::CANVAS_OCCLUDER_POLYGON_CULL_DISABLED;
		int line_point_count = 0;
		GLuint vertex_buffer = 0;
		GLuint vertex_array = 0;
		GLuint index_buffer = 0;

		// A new number at each change of the lines above, so that a shadow atlas row drawn from the old ones is drawn again.
		uint64_t shape_version = 0;

		// The shape for the 2D global illumination capture (board task 919): a closed polygon's triangles, or lines.
		Vector<Vector2> gi_points;
		Vector<int> gi_triangles;
		Vector<Vector2> gi_segments;

		int sdf_point_count = 0;
		int sdf_index_count = 0;
		GLuint sdf_vertex_buffer = 0;
		GLuint sdf_vertex_array = 0;
		GLuint sdf_index_buffer = 0;
		bool sdf_is_lines = false;
	};

	RID_Owner<OccluderPolygon> occluder_polygon_owner;

	void _update_shadow_atlas();
	void _free_shadow_atlas();

	// One occluder of a shadow atlas row, as it is drawn (task 902).
	struct ShadowDraw {
		uint64_t shape_version = 0;
		float modelview[6] = {};
		GLuint vertex_array = 0;
		int index_count = 0;
		RSE::CanvasOccluderPolygonCullMode cull_mode = RSE::CANVAS_OCCLUDER_POLYGON_CULL_DISABLED;
		uint32_t quadrants = 0; // The quarters of a point light's row that the occluder reaches.

		bool operator!=(const ShadowDraw &p_other) const;
	};

	// Everything a shadow atlas row was last drawn from: the row is drawn again only when some of it differs. Rows are shared
	// by every viewport, so this belongs to the row and not to a light.
	struct ShadowRow {
		bool valid = false;
		bool directional = false;
		float range[2] = {}; // Near and far of a point light; half width and depth of a directional one.
		LocalVector<ShadowDraw> draws;
	};

	struct {
		CanvasOcclusionShaderGLES3 shader;
		RID shader_version;
		LocalVector<ShadowRow> rows; // As many as the atlas has.
		LocalVector<ShadowDraw> draws; // Of the row being updated.
		uint64_t shape_versions = 0;
	} shadow_render;

	bool _shadow_row_is_current(uint32_t p_row, bool p_directional, float p_range0, float p_range1) const;
	void _shadow_row_drawn(uint32_t p_row, bool p_directional, float p_range0, float p_range1);
	ShadowDraw _shadow_draw(const OccluderPolygon &p_polygon, const Transform2D &p_modelview) const;
	void _shadow_draw_occluder(const ShadowDraw &p_draw, RSE::CanvasOccluderPolygonCullMode &r_cull_mode, CanvasOcclusionShaderGLES3::ShaderVariant p_variant);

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

	static_assert(sizeof(LightUniform) % 16 == 0, "2D light UBO size must be a multiple of 16 bytes");

public:
	enum {
		BASE_UNIFORM_LOCATION = 0,
		LIGHT_UNIFORM_LOCATION = 1,
		INSTANCE_UNIFORM_LOCATION = 2,
		MATERIAL_UNIFORM_LOCATION = 3,
	};

	struct StateBuffer {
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
		uint32_t flags; // CanvasLighting2D::STATE_FLAG_*
		uint32_t pad2;

		float ambient_occlusion[4]; // Radius, intensity and power of LightingEnvironment2D's ambient occlusion.

		float frag_coord_transform[4]; // Offset (xy) and Y sign (z) from gl_FragCoord to FRAGCOORD.

		float gi_params[4]; // 2D global illumination: LightingEnvironment2D's gi_bounce_strength, GI pixels per viewport pixel.
	};

	static_assert(sizeof(StateBuffer) % 16 == 0, "2D state UBO size must be a multiple of 16 bytes");

	struct PolygonBuffers {
		GLuint vertex_buffer = 0;
		GLuint vertex_array = 0;
		GLuint index_buffer = 0;
		int count = 0;
		bool color_disabled = false;
		Color color = Color(1.0, 1.0, 1.0, 1.0);
		// A small polygon also keeps its vertices, so that a run of polygons can be drawn as one (task 943).
		LocalVector<float> run_vertices; // Position, colour and UV: POLYGON_RUN_SOURCE_FLOATS a vertex. Empty if it is never part of a run.
		LocalVector<uint16_t> run_indices; // Empty without an index buffer.
	};

	enum {
		POLYGON_RUN_MAX = 32, // Polygons in a run: the length of the uniform arrays in canvas.glsl.
		POLYGON_RUN_MAX_VERTICES = 256, // A larger polygon is not copied and draws on its own.
		POLYGON_RUN_MAX_INDICES = 768,
		POLYGON_RUN_NATIVE_UPLOAD_MAX_VERTICES = 16, // Natively, a larger polygon only joins a run that is kept.
		POLYGON_RUN_SOURCE_FLOATS = 8,
		POLYGON_RUN_FLOATS = POLYGON_RUN_SOURCE_FLOATS + 1, // And the polygon's place in the run.
	};

	struct {
		HashMap<PolygonID, PolygonBuffers> polygons;
		PolygonID last_id = 0;
	} polygon_buffers;

	RendererCanvasRender::PolygonID request_polygon(const Vector<int> &p_indices, const Vector<Point2> &p_points, const Vector<Color> &p_colors, const Vector<Point2> &p_uvs = Vector<Point2>(), const Vector<int> &p_bones = Vector<int>(), const Vector<float> &p_weights = Vector<float>(), int p_count = -1) override;
	void free_polygon(PolygonID p_polygon) override;

	struct InstanceData {
		float world[6];
		float color_texture_pixel_size[2];
		union {
			//rect
			struct {
				float modulation[4];
				union {
					float msdf[4];
					float ninepatch_margins[4];
				};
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
	static_assert(offsetof(InstanceData, flags) == 104, "Polygons upload the last two vectors of the 2D instance data on their own");

	struct Data {
		GLuint canvas_quad_vertices;
		GLuint canvas_quad_array;

		GLuint indexed_quad_buffer;
		GLuint indexed_quad_array;

		// The vertices and indices of the polygon runs of one `_render_items()`.
		GLuint polygon_run_buffers[2] = {};
		GLuint polygon_run_array = 0;

		RID canvas_shader_default_version;

		uint32_t max_lights_per_render = 256;
		uint32_t max_lights_per_item = 16;
		uint32_t max_instances_per_buffer = 16384; // The most one instance buffer grows to (`item_buffer_size`).
		uint32_t polygon_run_upload_max_vertices = 0; // Of a polygon in a run that is uploaded every frame.
		uint32_t batch_texture_slots = 1; // Textures a rect batch may hold.
	} data;

	struct Batch {
		// Position in the UBO measured in bytes
		uint32_t start = 0;
		uint32_t instance_count = 0;
		uint32_t instance_buffer_index = 0;

		RID tex;
		RSE::CanvasItemTextureFilter filter = RSE::CANVAS_ITEM_TEXTURE_FILTER_MAX;
		RSE::CanvasItemTextureRepeat repeat = RSE::CANVAS_ITEM_TEXTURE_REPEAT_MAX;

		GLES3::CanvasShaderData::BlendMode blend_mode = GLES3::CanvasShaderData::BLEND_MODE_MIX;
		Color blend_color = Color(1.0, 1.0, 1.0, 1.0);

		Item *clip = nullptr;

		RID material;
		GLES3::CanvasMaterialData *material_data = nullptr;
		uint64_t vertex_input_mask = RSE::ARRAY_FORMAT_VERTEX | RSE::ARRAY_FORMAT_COLOR | RSE::ARRAY_FORMAT_TEX_UV;
		uint64_t specialization = 0;

		const Item::Command *command = nullptr;
		uint32_t polygon_data_index = 0; // Into `State::polygon_draw_data` (and `State::polygon_commands`), or `State::mesh_draw_data` for a mesh.
		// A polygon batch of `instance_count` polygons drawn as one, from `run_index_start` of the run index buffer.
		bool polygon_run = false; // More polygons may join.
		uint32_t run_index_start = 0;
		uint32_t run_index_count = 0;
		Item::Command::Type command_type = Item::Command::TYPE_ANIMATION_SLICE; // Can default to any type that doesn't form a batch.
		uint32_t primitive_points = 0;

		uint32_t flags = 0;
		uint32_t specular_shininess = 0.0;
		float emission_energy = 1.0;

		// `_prepare_canvas_texture()` has filled the fields above (and `texpixel_size`) from `prepared_tex`.
		bool texture_prepared = false;
		RID prepared_tex;
		Size2 texpixel_size;

		bool lights_disabled = false;

		// Rects of more than one texture (board task 916): `texture_count` of them in `State::batch_textures` from
		// `textures_start`, the first being `tex`, and each instance's slot in `State::batch_slots` from `slots_start`.
		// 0 for a batch of `tex` alone.
		uint32_t texture_count = 0;
		uint32_t textures_start = 0;
		uint32_t slots_start = 0;
	};

	struct InstanceBuffer {
		GLuint id = 0;
		GLuint texture = 0; // Prototype: the same data as a texture, made at its first upload.
		uint32_t capacity = 0; // In instances.
	};

	// DataBuffer contains our per-frame data. I.e. the resources that are updated each frame.
	// There is one for each of the three frames that may be in flight, shared by every canvas and viewport of a frame, which
	// write their instances one after the other.
	// Replay of an unchanged canvas (task 917): what one `_render_items()` recorded is kept, in buffers of its own, when the
	// next frame gathers the same items in the same state, and drawn again from there for as long as they stay the same.
	struct ReplayTexture { // What a texture put into a batch and its instances.
		RID texture;
		uint32_t flags = 0;
		uint32_t specular_shininess = 0;
		float emission_energy = 1.0;
		Size2 texpixel_size;
		bool shared = false; // One of a batch of several (task 916).
	};

	struct ReplaySlot {
		uint64_t signature = 0;
		uint64_t frame = UINT64_MAX; // The last one that drew it.
		// A canvas that changes all the time stops being looked at for a while (task 1161): see `_render_items()`.
		uint64_t sleep_until = 0; // The frame it is next looked at again.
		uint32_t misses = 0; // Times it was found changed since a replay last drew it.
		bool signature_valid = false; // `signature` is that of the last frame it was drawn in.
		bool captured = false;
		bool never = false; // These items draw something that has to be recorded each time.
		GLuint instance_buffer = 0;
		GLuint run_array = 0; // The polygon runs, if there are any.
		GLuint run_buffers[2] = {};
		LocalVector<Batch> batches;
		LocalVector<InstanceData> polygon_draw_data;
		LocalVector<InstanceData> mesh_draw_data;
		LocalVector<RID> batch_textures; // As `State`'s, for the batches of several textures.
		LocalVector<Size2> batch_texpixel_sizes;
		LocalVector<uint8_t> batch_slots;
		LocalVector<ReplayTexture> textures;
	};

	HashMap<uint64_t, ReplaySlot> replay_slots; // By render target, first item and target of the call.

	struct DataBuffer {
		LocalVector<InstanceBuffer> instance_buffers; // More than one when a frame filled the first.
		GLuint light_ubo = 0;
		GLuint state_ubo = 0;
		GLsync fence = GLsync(); // Native only: WebGL orders the writes itself.
	};

	struct State {
		LocalVector<DataBuffer> canvas_instance_data_buffers;
		LocalVector<Batch> canvas_instance_batches;
		// The draw data of each polygon batch, set as uniforms when it is drawn. Kept apart from `instance_data_array`,
		// which is reused when a frame fills an instance buffer.
		LocalVector<InstanceData> polygon_draw_data;
		LocalVector<InstanceData> mesh_draw_data; // The same for mesh batches (not multimeshes or particles).
		LocalVector<const Item::CommandPolygon *> polygon_commands; // One for each of `polygon_draw_data`.
		// The batches of several textures (`Batch::texture_count`): their textures, the pixel size of each, and the slot of
		// every instance.
		LocalVector<RID> batch_textures;
		LocalVector<Size2> batch_texpixel_sizes;
		LocalVector<uint8_t> batch_slots;
		LocalVector<float> polygon_run_vertices;
		LocalVector<uint32_t> polygon_run_indices;
		uint32_t current_data_buffer_index = 0;
		uint32_t current_instance_buffer_index = 0;
		uint32_t current_batch_index = 0;
		uint32_t last_item_index = 0;

		// The instances being recorded, before they are uploaded. Grows as far as one instance buffer holds.
		InstanceData *instance_data_array = nullptr;
		uint32_t instance_data_array_size = 0;

		// The instance data pool starts small, grows with what a frame draws and shrinks after a long idle. All in instances.
		uint64_t instance_frame = UINT64_MAX; // The frame `current_data_buffer_index` belongs to.
		uint32_t instance_buffer_capacity = 0; // Of the buffer being written.
		uint32_t instances_in_full_buffers = 0; // Written this frame before that buffer.
		uint32_t instances_wanted = 0; // What a frame's buffers are sized for.
		uint32_t instances_peak = 0; // The most of a frame since `instances_peak_frame`.
		uint64_t instances_peak_frame = 0;
		bool light_ubo_written = false; // This frame.

		LightUniform *light_uniforms = nullptr;

		GLuint shadow_texture = 0;
		GLuint shadow_depth_buffer = 0;
		GLuint shadow_fb = 0;
		int shadow_texture_size = 2048;

		bool using_directional_lights = false;
		// The point lights of this render with a contact-hardening shadow, a bit per render index, and whether there are any.
		uint32_t contact_shadow_lights[DEFAULT_MAX_LIGHTS_PER_RENDER / 32] = {};
		bool using_contact_shadows = false;
		bool item_contact_shadows = false; // One of them shadows the item being recorded.
		// Tiled lights (rendering/2d/lighting/tiled_lights, task 918): only for items which more lights reach than they can
		// hold, so the lists are built and uploaded when a render first has one.
		CanvasLighting2D::TileLists tiled_lists;
		GLuint tiled_texture = 0; // The lists, four words to a RGBA32UI texel, TILED_TEXTURE_WIDTH texels to a row.
		bool tiled_uploaded = false; // This render's.
		bool item_tiled = false; // The item being recorded.
		uint32_t tiled_items = 0; // Recorded this canvas_render_items(), for --verbose.
		CanvasLighting2D::FrameState lighting_2d; // light selection, the order-independent blend and the directional masks of this canvas_render_items() (task 538)
		CanvasLighting2D::LightGrid light_grid; // the positional lights of this canvas_render_items(), for light selection
		bool linear_colors = false; // The render target being drawn blends in linear light (HDR 2D).
		bool gi_warned = false; // 2D global illumination needs float color buffers (board task 919): warned once without them

		// 2D global illumination (board task 919). While the capture of the items with a gi_mode is being drawn: the pass
		// flag, the occluder bounce and the GI pixels per viewport pixel. While a canvas with GI is drawn: cascade 0, the item
		// mask that takes it and the same scale.
		bool gi_capture_pass = false;
		float gi_capture_bounce = 0.0f;
		float gi_capture_scale = 1.0f;
		GLuint gi_texture = 0;
		uint32_t gi_item_mask = 0;
		float gi_scale = 1.0f;

		// Work counted over one `canvas_render_items()`, printed with `--verbose` (webgpu_tests/gl_canvas_cpu).
		struct Stats {
			uint32_t texture_resolves = 0; // canvas textures looked up to record commands
			uint32_t material_binds = 0;
			uint32_t map_binds = 0; // normal, specular and emission units bound
			// Printed with GODOT_CANVAS_WORK_LOG=1.
			uint32_t items = 0; // gathered for drawing
			uint32_t recorded_items = 0; // whose commands were turned into batches (not replayed)
			uint32_t batches = 0; // built
			uint32_t upload_bytes = 0; // instance and polygon run data given to GL
			uint32_t replayed = 0; // `_render_items()` calls that drew the batches of an earlier frame
			uint32_t hashed = 0; // items looked at for a change, to decide on replaying
		} stats;

		// Which of the three map units hold the default texture.
		enum {
			DEFAULT_NORMAL_BOUND = 1 << 0,
			DEFAULT_SPECULAR_BOUND = 1 << 1,
			DEFAULT_EMISSION_BOUND = 1 << 2,
		};
		uint32_t default_maps_bound = 0;

		// Set while the draw loop of a replayed `_render_items()` runs, instead of the frame's own buffers.
		GLuint replay_instance_buffer = 0;
		GLuint polygon_run_array = 0; // The one to draw runs from.
		ReplaySlot *replay_capture = nullptr; // The slot being recorded for.
		// Prototype (task 945): rect and primitive batches read their instance data from a texture.
		bool instance_data_from_texture = false;

		RID current_tex;
		RSE::CanvasItemTextureFilter current_filter_mode = RSE::CANVAS_ITEM_TEXTURE_FILTER_MAX;
		RSE::CanvasItemTextureRepeat current_repeat_mode = RSE::CANVAS_ITEM_TEXTURE_REPEAT_MAX;

		bool transparent_render_target = false;

		double time = 0.0;

		RSE::CanvasItemTextureFilter default_filter = RSE::CANVAS_ITEM_TEXTURE_FILTER_DEFAULT;
		RSE::CanvasItemTextureRepeat default_repeat = RSE::CANVAS_ITEM_TEXTURE_REPEAT_DEFAULT;
	} state;

	// A color as the current render target takes it: HDR 2D blends in linear light.
	// The decode is out of line on purpose. Written inline, Clang for WebAssembly ran its three `powf` calls for every
	// color and picked the result afterwards, so every rect of an ordinary (not HDR 2D) canvas paid for them (task 1161).
	static _NO_INLINE_ Color _decode_canvas_color(const Color &p_color) {
		return p_color.srgb_to_linear();
	}
	_FORCE_INLINE_ Color _canvas_color(const Color &p_color) const {
		if (unlikely(state.linear_colors)) {
			return _decode_canvas_color(p_color);
		}
		return p_color;
	}

	LocalVector<Item *> items; // The items gathered for `_render_items()`; grows up to `MAX_RENDER_ITEMS`.
	_FORCE_INLINE_ void _gather_item(Item *p_item, int &r_count) {
		if (unlikely(r_count == int(items.size()))) {
			items.resize(MAX(256u, items.size() * 2));
		}
		items[r_count++] = p_item;
	}

	RID default_canvas_texture;
	RID default_canvas_group_material;
	RID default_canvas_group_shader;
	RID default_clip_children_material;
	RID default_clip_children_shader;

	typedef void Texture;

	// 2D global illumination (board task 919): made at the first use.
	GLES3::CanvasGI *canvas_gi = nullptr;
	LocalVector<Item *> gi_light_items; // The items that stand for the lights in the capture.
	// Whether drawing these items reads the target back (screen texture, BackBufferCopy, CanvasGroup, 2D GI).
	bool _canvas_needs_target_texture(RID p_to_render_target, const Item *p_item_list) const;
	void _gi_update(RID p_to_render_target, Item *p_item_list, Light *p_light_list, const Transform2D &p_canvas_transform, RSE::CanvasItemTextureFilter p_default_filter, RSE::CanvasItemTextureRepeat p_default_repeat, bool p_snap_2d_vertices_to_pixel);
	void _gi_draw_occluders(RID p_to_render_target, const Transform2D &p_canvas_transform);

	void canvas_begin(RID p_to_render_target, bool p_to_backbuffer, bool p_backbuffer_has_mipmaps);

	//virtual void draw_window_margins(int *black_margin, RID *black_image) override;
	void draw_lens_distortion_rect(const Rect2 &p_rect, float p_k1, float p_k2, const Vector2 &p_eye_center, float p_oversample);

	void reset_canvas();

	RID light_create() override;
	void light_set_texture(RID p_rid, RID p_texture) override;
	void light_set_use_shadow(RID p_rid, bool p_enable) override;
	void light_update_shadow(RID p_rid, int p_shadow_index, const Transform2D &p_light_xform, int p_light_mask, float p_near, float p_far, LightOccluderInstance *p_occluders, const Rect2 &p_light_rect, float p_filter_reach) override;
	void light_shadow_reserve(int p_rows) override;
	void light_update_directional_shadow(RID p_rid, int p_shadow_index, const Transform2D &p_light_xform, int p_light_mask, float p_cull_distance, const Rect2 &p_clip_rect, LightOccluderInstance *p_occluders) override;
	Dictionary canvas_gi_get_info(RID p_render_target) override;

	void render_sdf(RID p_render_target, LightOccluderInstance *p_occluders) override;
	RID occluder_polygon_create() override;
	void occluder_polygon_set_shape(RID p_occluder, const Vector<Vector2> &p_points, bool p_closed) override;
	void occluder_polygon_set_cull_mode(RID p_occluder, RSE::CanvasOccluderPolygonCullMode p_mode) override;
	void set_shadow_texture_size(int p_size) override;

	bool free(RID p_rid) override;
	void update() override;

	void _bind_canvas_texture(RID p_texture, RSE::CanvasItemTextureFilter p_base_filter, RSE::CanvasItemTextureRepeat p_base_repeat);
	void _prepare_canvas_texture(RID p_texture, RSE::CanvasItemTextureFilter p_base_filter, RSE::CanvasItemTextureRepeat p_base_repeat, uint32_t &r_index, Size2 &r_texpixel_size);
	void _resolve_canvas_texture(RID p_texture, Batch &r_batch);
	bool _can_keep_sharing(RID p_texture) const;
	bool _can_share_batch(RID p_texture, const Batch &p_batch, Size2 &r_texpixel_size);
	int _join_batch_texture(Batch &r_batch, RID p_texture);
	void _bind_batch_texture(uint32_t p_slot, RID p_texture, RSE::CanvasItemTextureFilter p_filter, RSE::CanvasItemTextureRepeat p_repeat);
	void _draw_texture_runs(const Batch &p_batch, RenderingServerTypes::RenderInfo *r_render_info);
	uint64_t _replay_signature(int p_item_count, const Transform2D &p_canvas_transform_inverse, bool p_to_backbuffer) const;
	bool _replay_textures_current(const ReplaySlot &p_slot);
	void _replay_release(ReplaySlot &p_slot);
	void _replay_keep(ReplaySlot &p_slot, int p_item_count, uint32_t p_instance_count, uint32_t p_first_instance);
	void _replay_free_unused(uint64_t p_frame);
	_FORCE_INLINE_ GLuint _batch_instance_buffer(const Batch &p_batch) const {
		return state.replay_instance_buffer != 0 ? state.replay_instance_buffer : state.canvas_instance_data_buffers[state.current_data_buffer_index].instance_buffers[p_batch.instance_buffer_index].id;
	}
	void _setup_polygon_run_array(GLuint &r_array, GLuint *r_buffers);
	void _print_stats();
	String last_stats;
	uint32_t stats_printed = 0;

	void canvas_render_items(RID p_to_render_target, Item *p_item_list, const Color &p_modulate, Light *p_light_list, Light *p_directional_list, const Transform2D &p_canvas_transform, RSE::CanvasItemTextureFilter p_default_filter, RSE::CanvasItemTextureRepeat p_default_repeat, bool p_snap_2d_vertices_to_pixel, bool &r_sdf_used, RenderingServerTypes::RenderInfo *r_render_info = nullptr) override;
	// Canvas groups that share their passes (see _plan_canvas_group_run()).
	LocalVector<Item *> group_run_children;
	LocalVector<Item *> group_run_screen;
	LocalVector<Rect2i> group_run_clears;
	LocalVector<Rect2i> group_run_copies;
	LocalVector<Rect2i> group_run_owns;
	LocalVector<Rect2i> group_run_reaches;
	LocalVector<Rect2i> group_run_plain;
	bool _canvas_group_run_item_ok(const Item *p_item) const;
	int _plan_canvas_group_run(Item *p_first, Item *&r_last);

	void _render_items(RID p_to_render_target, int p_item_count, const Transform2D &p_canvas_transform_inverse, Light *p_lights, bool &r_sdf_used, bool p_to_backbuffer = false, RenderingServerTypes::RenderInfo *r_render_info = nullptr, bool p_backbuffer_has_mipmaps = false);
	void _record_item_commands(const Item *p_item, RID p_render_target, const Transform2D &p_canvas_transform_inverse, Item *&current_clip, GLES3::CanvasShaderData::BlendMode p_blend_mode, Light *p_lights, uint32_t &r_index, bool &r_break_batch, bool &r_sdf_used, const Point2 &p_repeat_offset);
	void _render_batch(Light *p_lights, uint32_t p_index, int p_polygon_data_f, int p_polygon_data_u, bool p_split_textures, RenderingServerTypes::RenderInfo *r_render_info = nullptr);
	bool _bind_material(GLES3::CanvasMaterialData *p_material_data, CanvasShaderGLES3::ShaderVariant p_variant, uint64_t p_specialization);
	void _upload_instance_texture(uint32_t p_count);
	void _upload_tiled_lights(const Light *p_lights, const Size2i &p_target_size);
	void _new_batch(bool &r_batch_broken);
	void _add_to_batch(uint32_t &r_index, bool &r_batch_broken);
	void _next_instance_frame(uint64_t p_frame);
	InstanceBuffer _create_instance_buffer(uint32_t p_capacity);
	void _free_instance_buffer(const InstanceBuffer &p_buffer);
	uint32_t _instances_to_allocate(uint32_t p_used) const;
	void _upload_instances(uint32_t p_count);
	void _resize_instance_data_array(uint32_t p_size);
	void _allocate_instance_buffer();
	void _upload_polygon_runs();
	void _render_polygon_run(const Batch &p_batch, int p_polygon_data_f, int p_polygon_data_u, RenderingServerTypes::RenderInfo *r_render_info);
	void _enable_instance_attributes(uint32_t p_rate);
	void _set_instance_attribute_pointers(uint32_t p_start, bool p_primitive);

	void set_time(double p_time);

	virtual void set_debug_redraw(bool p_enabled, double p_time, const Color &p_color) override {
		debug_redraw = p_enabled;
		debug_redraw_time = p_time;
		debug_redraw_color = p_color;
	}

	virtual uint32_t get_pipeline_compilations(RSE::PipelineSource p_source) override {
		return p_source == RSE::PIPELINE_SOURCE_CANVAS ? ShaderGLES3::compilations[p_source] : 0;
	}

private:
	// The "draw redraws" debug option: a tint over the items whose commands changed lately (debug builds).
	bool debug_redraw = false;
	double debug_redraw_time = 1.0;
	Color debug_redraw_color;
#ifdef DEBUG_ENABLED
	void _record_redraw_overlay(const Item *p_item, const Transform2D &p_transform, uint32_t &r_index, bool &r_batch_broken);
#endif

public:
	static RasterizerCanvasGLES3 *get_singleton();
	RasterizerCanvasGLES3();
	~RasterizerCanvasGLES3();
};

#endif // GLES3_ENABLED
