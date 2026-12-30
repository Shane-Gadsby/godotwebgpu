/**************************************************************************/
/*  heightmap_terrain_3d.h                                                */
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

#include "terrain_layer.h"

#include "core/templates/hash_map.h"
#include "core/templates/local_vector.h"
#include "scene/3d/node_3d.h"
#include "scene/resources/image_texture.h"
#include "scene/resources/material.h"
#include "scene/resources/shader.h"
#include "servers/rendering/rendering_server.h"

class StaticBody3D;
class CollisionShape3D;
class Camera3D;

// A heightmap terrain drawn as a geometry clipmap: nested square rings of grid cells around the camera, each ring twice
// as coarse as the one inside it, with the vertices of a ring's outer band sliding onto the coarser grid so that the
// rings meet without cracks and without a visible pop. TASKS.md 2.82 has the design and the numbers.
class HeightmapTerrain3D : public Node3D {
	GDCLASS(HeightmapTerrain3D, Node3D);

public:
	static constexpr int MAX_LAYERS = 8;
	// The terrain's shader for a quality tier (rendering/terrain/quality) and a number of layers.
	static String build_shader_code(int p_quality, int p_layer_count);

	// One rectangle of grid cells of the clipmap, in texel coordinates: `origin` is its lower corner and `cell` the
	// texels per cell, which doubles with every level. Public so a test can check that the rings tile without gaps.
	struct LayoutPiece {
		int level;
		int slot; // Level 0 is one piece; the others are the bottom, top, left and right strips.
		Vector2 origin;
		int w;
		int h;
		float cell;
	};
	static void compute_layout(int p_block, int p_levels, const Vector2 &p_camera_texel, LocalVector<LayoutPiece> &r_pieces);

private:
	// Properties.
	Ref<Texture2D> heightmap;
	float height_scale = 100.0;
	float texel_size = 1.0;
	TypedArray<TerrainLayer> layers;
	Ref<Texture2D> splat_map_a;
	Ref<Texture2D> splat_map_b;
	bool use_layer_rules = true;
	float height_blend = 0.25;
	bool collision_enabled = true;
	int collision_downsample = 1;
	uint32_t collision_layer = 1;
	uint32_t collision_mask = 1;
	RSE::ShadowCastingSetting shadow_casting = RSE::SHADOW_CASTING_SETTING_ON;
	uint32_t visual_layers = 1;

	// Map data on the CPU: heights in metres.
	int map_w = 0;
	int map_h = 0;
	Vector<float> heights;
	float min_height = 0.0;
	float max_height = 0.0;
	Vector<uint8_t> normals_xz; // RG8, the unit normal's x and z remapped to 0..255.

	Ref<ImageTexture> height_tex;
	Ref<ImageTexture> normal_tex;
	Ref<ImageTexture> generated_splat_a;
	Ref<ImageTexture> generated_splat_b;
	Ref<Texture2DArray> albedo_array;
	Ref<Texture2DArray> normal_array;
	Ref<Shader> shader;
	Ref<ShaderMaterial> material;
	int layer_count_in_use = 1;

	// The clipmap.
	struct Piece {
		RID instance;
		Vector2 last_origin = Vector2(Math::INF, Math::INF);
		int last_w = -1;
		int last_h = -1;
		bool visible = false;
	};
	struct Level {
		Piece pieces[4]; // Level 0 uses only the first; the others are the bottom, top, left and right strips.
	};
	Vector<Level> levels;
	HashMap<uint64_t, RID> strip_meshes;
	int built_quality = -1;
	int built_block = 0;
	int level_count = 0;
	Vector2 last_camera_t = Vector2(Math::INF, Math::INF);

	// Statistics of the last frame, for tuning and the tests.
	int stat_instances = 0;
	int64_t stat_triangles = 0;

	StaticBody3D *body = nullptr;
	CollisionShape3D *body_shape = nullptr;

	enum Dirty {
		DIRTY_DATA = 1,
		DIRTY_LAYERS = 2,
		DIRTY_GEOMETRY = 4,
		DIRTY_SPLAT = 8,
		DIRTY_COLLISION = 16,
		DIRTY_PARAMS = 32,
	};
	uint32_t dirty = 0;
	bool update_queued = false;
	RID scenario;

	void _queue(uint32_t p_what);
	void _apply_updates();

	void _rebuild_data();
	void _rebuild_layers();
	void _rebuild_splat();
	void _rebuild_shader_and_material();
	void _rebuild_geometry();
	void _rebuild_collision();
	void _update_params();
	void _free_geometry();
	void _free_data();

	RID _get_strip_mesh(int p_w, int p_h);
	void _update_clipmap(const Vector3 &p_camera_world);
	Camera3D *_find_camera() const;
	Vector2 _origin_texel_offset() const;
	Vector3 _origin() const { return is_inside_tree() ? get_global_position() : get_position(); }
	void _set_piece(Piece &r_piece, int p_w, int p_h, const Vector2 &p_origin_texel, float p_cell, bool p_force);
	void _set_instances_visible(bool p_visible);
	Ref<Image> _layer_image(const Ref<Texture2D> &p_texture, int p_size) const;
	String _build_shader_code() const;

	void _layer_changed();
	void _set_layers_internal(const TypedArray<TerrainLayer> &p_layers);

protected:
	void _notification(int p_what);
	static void _bind_methods();

public:
	String get_shader_code() const { return _build_shader_code(); } // the material's shader text, also on a renderer without terrain support (tests)

	void set_heightmap(const Ref<Texture2D> &p_texture);
	Ref<Texture2D> get_heightmap() const { return heightmap; }
	void set_height_scale(float p_scale);
	float get_height_scale() const { return height_scale; }
	void set_texel_size(float p_metres);
	float get_texel_size() const { return texel_size; }
	void set_layers(const TypedArray<TerrainLayer> &p_layers);
	TypedArray<TerrainLayer> get_layers() const { return layers; }
	void set_splat_map_a(const Ref<Texture2D> &p_texture);
	Ref<Texture2D> get_splat_map_a() const { return splat_map_a; }
	void set_splat_map_b(const Ref<Texture2D> &p_texture);
	Ref<Texture2D> get_splat_map_b() const { return splat_map_b; }
	void set_use_layer_rules(bool p_enabled);
	bool get_use_layer_rules() const { return use_layer_rules; }
	void set_height_blend(float p_blend);
	float get_height_blend() const { return height_blend; }
	void set_collision_enabled(bool p_enabled);
	bool is_collision_enabled() const { return collision_enabled; }
	void set_collision_downsample(int p_factor);
	int get_collision_downsample() const { return collision_downsample; }
	void set_collision_layer(uint32_t p_layer);
	uint32_t get_collision_layer() const { return collision_layer; }
	void set_collision_mask(uint32_t p_mask);
	uint32_t get_collision_mask() const { return collision_mask; }
	void set_cast_shadows_setting(RSE::ShadowCastingSetting p_setting);
	RSE::ShadowCastingSetting get_cast_shadows_setting() const { return shadow_casting; }
	void set_visual_layers(uint32_t p_layers);
	uint32_t get_visual_layers() const { return visual_layers; }

	// Queries, in metres in world space. Rotation and scale of the node are ignored: the terrain follows its position.
	float get_height_at(const Vector3 &p_world_position) const;
	Vector3 get_normal_at(const Vector3 &p_world_position) const;
	bool is_position_inside(const Vector3 &p_world_position) const;
	Vector2 get_terrain_size() const;
	Vector2 get_height_range() const;
	Dictionary get_clipmap_info() const;
	void regenerate();
	StaticBody3D *get_collision_body() const { return body; }

	HeightmapTerrain3D();
	~HeightmapTerrain3D();
};
