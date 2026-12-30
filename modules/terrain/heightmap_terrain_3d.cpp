/**************************************************************************/
/*  heightmap_terrain_3d.cpp                                              */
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

#include "heightmap_terrain_3d.h"

#include "core/config/engine.h"
#include "core/config/project_settings.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "core/object/worker_thread_pool.h"
#include "scene/3d/camera_3d.h"
#include "scene/3d/physics/collision_shape_3d.h"
#include "scene/3d/physics/static_body_3d.h"
#include "scene/main/viewport.h"
#include "scene/resources/3d/height_map_shape_3d.h"

#ifdef TOOLS_ENABLED
#include "editor/scene/3d/node_3d_editor_plugin.h"
#include "editor/scene/3d/node_3d_editor_viewport.h"
#endif

// Cells in a quarter of a ring's side, by quality. A ring is 4 * block cells across with a hole 2 * block cells across
// for the next finer ring, so the block is what sets how far each level of detail reaches.
static const int QUALITY_BLOCK[4] = { 16, 32, 48, 64 };
// How many layers a pixel blends at most, by quality.
static const int QUALITY_BLEND[4] = { 2, 4, 4, 8 };

/* Shader */

static const char *TERRAIN_SHADER_BODY = R"GLSL(
uniform sampler2D height_tex : filter_nearest, repeat_disable;
uniform sampler2D normal_tex : filter_linear, repeat_disable;
uniform sampler2D splat_a : filter_linear, repeat_disable;
uniform sampler2D splat_b : filter_linear, repeat_disable;
uniform sampler2DArray albedo_arr : source_color, filter_linear_mipmap_anisotropic, repeat_enable;
uniform sampler2DArray normal_arr : filter_linear_mipmap_anisotropic, repeat_enable;

uniform vec3 terrain_origin;
uniform vec2 map_size;
uniform float texel_size;
uniform vec2 camera_t;
uniform vec2 morph_range;
uniform float height_blend;
uniform vec4 layer_p[8];
uniform vec4 layer_h[8];
uniform vec4 layer_tint[8];

instance uniform vec3 strip_data;

varying vec2 v_t;

float height_at(vec2 t) {
	vec2 tc = clamp(t, vec2(0.0), map_size - 1.0);
	ivec2 i0 = ivec2(floor(tc));
	ivec2 i1 = min(i0 + ivec2(1), ivec2(map_size) - ivec2(1));
	vec2 f = tc - vec2(i0);
	float a = texelFetch(height_tex, i0, 0).r;
	float b = texelFetch(height_tex, ivec2(i1.x, i0.y), 0).r;
	float c = texelFetch(height_tex, ivec2(i0.x, i1.y), 0).r;
	float d = texelFetch(height_tex, i1, 0).r;
	return mix(mix(a, b, f.x), mix(c, d, f.x), f.y);
}

void vertex() {
	vec2 org = strip_data.xy;
	float cell = strip_data.z;
	vec2 t = org + UV * cell;

	// Slide the vertices of the ring's outer band onto the next coarser grid: a vertex on an odd lattice line moves back
	// by one cell, so at the ring's edge every vertex sits where the coarser ring has one.
	vec2 dcam = abs(t - camera_t) / cell;
	float d = max(dcam.x, dcam.y);
	float morph = clamp((d - morph_range.x) / (morph_range.y - morph_range.x), 0.0, 1.0);
	vec2 idx = floor(t / cell + 0.5);
	vec2 odd = abs(idx - 2.0 * floor(idx * 0.5 + 0.5));
	t -= odd * cell * morph;
	t = clamp(t, vec2(0.0), map_size - 1.0);

	v_t = t;
	vec2 local = (t - 0.5 * (map_size - 1.0)) * texel_size;
	VERTEX = vec3(terrain_origin.x + local.x, terrain_origin.y + height_at(t), terrain_origin.z + local.y);
	NORMAL = vec3(0.0, 1.0, 0.0);
}

float hash21(vec2 p) {
	return fract(sin(dot(p, vec2(127.1, 311.7))) * 43758.5453);
}

float value_noise(vec2 p) {
	vec2 i = floor(p);
	vec2 f = fract(p);
	f = f * f * (3.0 - 2.0 * f);
	return mix(mix(hash21(i), hash21(i + vec2(1.0, 0.0)), f.x), mix(hash21(i + vec2(0.0, 1.0)), hash21(i + vec2(1.0, 1.0)), f.x), f.y);
}

void fragment() {
	vec2 uv = (v_t + 0.5) / map_size;
	vec2 nxz = texture(normal_tex, uv).rg * 2.0 - 1.0;
	vec3 N0 = vec3(nxz.x, sqrt(max(1.0 - dot(nxz, nxz), 0.0)), nxz.y);

	vec4 sa = texture(splat_a, uv);
	vec4 sb = texture(splat_b, uv);
	float w[8];
	w[0] = sa.r;
	w[1] = sa.g;
	w[2] = sa.b;
	w[3] = sa.a;
	w[4] = sb.r;
	w[5] = sb.g;
	w[6] = sb.b;
	w[7] = sb.a;
	for (int i = TERRAIN_LAYER_COUNT; i < 8; i++) {
		w[i] = 0.0;
	}

#if TERRAIN_BLEND_N < 8
	// Keep the strongest few layers of this pixel.
	{
		float tmp[8];
		for (int i = 0; i < 8; i++) {
			tmp[i] = w[i];
		}
		float thr = 0.0;
		for (int k = 0; k < TERRAIN_BLEND_N; k++) {
			float mx = -1.0;
			int mi = 0;
			for (int i = 0; i < 8; i++) {
				if (tmp[i] > mx) {
					mx = tmp[i];
					mi = i;
				}
			}
			tmp[mi] = -1.0;
			thr = mx;
		}
		for (int i = 0; i < 8; i++) {
			if (w[i] < thr) {
				w[i] = 0.0;
			}
		}
	}
#endif

	float wsum = 0.0;
	for (int i = 0; i < 8; i++) {
		wsum += w[i];
	}
	if (wsum < 0.0001) {
		w[0] = 1.0;
		wsum = 1.0;
	}
	float inv_wsum = 1.0 / wsum;

	vec2 lp = (v_t - 0.5 * (map_size - 1.0)) * texel_size;
	vec2 gx = dFdx(lp);
	vec2 gy = dFdy(lp);

#if TERRAIN_TRIPLANAR
	float wy = (INV_VIEW_MATRIX * vec4(VERTEX, 1.0)).y - terrain_origin.y;
	vec3 pw = vec3(lp.x, wy, lp.y);
	vec3 gpx = dFdx(pw);
	vec3 gpy = dFdy(pw);
	vec3 tw = vec3(0.0, 1.0, 0.0);
	bool steep = N0.y < 0.82;
	if (steep) {
		tw = pow(abs(N0), vec3(4.0));
		tw /= (tw.x + tw.y + tw.z);
	}
#endif

	vec4 A[8];
	vec4 Nh[8];
	float hb[8];
	float ma = -1000.0;
	for (int i = 0; i < TERRAIN_LAYER_COUNT; i++) {
		hb[i] = -1000.0;
		float wi = w[i] * inv_wsum;
		if (wi > 0.002) {
			float s = layer_p[i].x;
			vec3 luv = vec3(lp * s, float(i));
			vec4 a = textureGrad(albedo_arr, luv, gx * s, gy * s);
			vec4 n = textureGrad(normal_arr, luv, gx * s, gy * s);
#if TERRAIN_ANTITILE
			{
				float s2 = s * 0.27;
				vec2 q = vec2(lp.x * 0.8 - lp.y * 0.6, lp.x * 0.6 + lp.y * 0.8) * s2 + vec2(0.37, 0.11);
				vec2 g2x = vec2(gx.x * 0.8 - gx.y * 0.6, gx.x * 0.6 + gx.y * 0.8) * s2;
				vec2 g2y = vec2(gy.x * 0.8 - gy.y * 0.6, gy.x * 0.6 + gy.y * 0.8) * s2;
				vec4 a2 = textureGrad(albedo_arr, vec3(q, float(i)), g2x, g2y);
				vec4 n2 = textureGrad(normal_arr, vec3(q, float(i)), g2x, g2y);
				float k = smoothstep(0.3, 0.7, value_noise(lp * 0.021));
				a = mix(a, a2, k);
				n = mix(n, n2, k);
			}
#endif
#if TERRAIN_TRIPLANAR
			if (steep) {
				vec4 ax = textureGrad(albedo_arr, vec3(vec2(pw.z, pw.y) * s, float(i)), gpx.zy * s, gpy.zy * s);
				vec4 az = textureGrad(albedo_arr, vec3(vec2(pw.x, pw.y) * s, float(i)), gpx.xy * s, gpy.xy * s);
				vec4 nx = textureGrad(normal_arr, vec3(vec2(pw.z, pw.y) * s, float(i)), gpx.zy * s, gpy.zy * s);
				vec4 nz = textureGrad(normal_arr, vec3(vec2(pw.x, pw.y) * s, float(i)), gpx.xy * s, gpy.xy * s);
				a = a * tw.y + ax * tw.x + az * tw.z;
				n.b = n.b * tw.y + nx.b * tw.x + nz.b * tw.z;
				n.rg = (n.rg - 0.5) * tw.y + 0.5;
			}
#endif
			A[i] = a;
			Nh[i] = n;
			hb[i] = wi + (n.b - 0.5) * layer_h[i].x;
			ma = max(ma, hb[i]);
		}
	}

	vec3 albedo = vec3(0.0);
	float rough = 0.0;
	vec2 dn = vec2(0.0);
	float bsum = 0.0;
	for (int i = 0; i < TERRAIN_LAYER_COUNT; i++) {
		if (hb[i] > -500.0) {
			float b = max(hb[i] - ma + height_blend, 0.0);
			albedo += A[i].rgb * layer_tint[i].rgb * b;
			rough += A[i].a * layer_p[i].w * b;
			dn += (Nh[i].rg * 2.0 - 1.0) * layer_p[i].y * b;
			bsum += b;
		}
	}
	float inv_b = 1.0 / max(bsum, 0.0001);

	vec3 Nw = normalize(N0 + vec3(dn.x, 0.0, -dn.y) * inv_b);
	ALBEDO = albedo * inv_b;
	ROUGHNESS = clamp(rough * inv_b, 0.04, 1.0);
	METALLIC = 0.0;
	SPECULAR = 0.4;
	NORMAL = normalize((VIEW_MATRIX * vec4(Nw, 0.0)).xyz);
}
)GLSL";

String HeightmapTerrain3D::_build_shader_code() const {
	return build_shader_code(int(RS::get_singleton()->terrain_get_quality()), layer_count_in_use);
}

String HeightmapTerrain3D::build_shader_code(int p_quality, int p_layer_count) {
	const int quality = CLAMP(p_quality, 0, 3);
	String code = "shader_type spatial;\nrender_mode world_vertex_coords, cull_back, depth_draw_opaque, diffuse_burley, specular_schlick_ggx;\n";
	code += vformat("#define TERRAIN_BLEND_N %d\n", QUALITY_BLEND[quality]);
	code += vformat("#define TERRAIN_TRIPLANAR %d\n", quality >= 2 ? 1 : 0);
	code += vformat("#define TERRAIN_ANTITILE %d\n", quality >= 3 ? 1 : 0);
	code += vformat("#define TERRAIN_LAYER_COUNT %d\n", p_layer_count);
	code += TERRAIN_SHADER_BODY;
	return code;
}

/* Value noise for the layer rules */

static float _hash2(int p_x, int p_y) {
	uint32_t h = uint32_t(p_x) * 374761393u + uint32_t(p_y) * 668265263u;
	h = (h ^ (h >> 13)) * 1274126177u;
	return float((h ^ (h >> 16)) & 0xFFFFFFu) / 16777215.0f;
}

static float _value_noise(float p_x, float p_y) {
	const int xi = Math::floor(p_x);
	const int yi = Math::floor(p_y);
	float fx = p_x - xi;
	float fy = p_y - yi;
	fx = fx * fx * (3.0f - 2.0f * fx);
	fy = fy * fy * (3.0f - 2.0f * fy);
	const float a = Math::lerp(_hash2(xi, yi), _hash2(xi + 1, yi), fx);
	const float b = Math::lerp(_hash2(xi, yi + 1), _hash2(xi + 1, yi + 1), fx);
	return Math::lerp(a, b, fy);
}

/* Parallel jobs */

struct NormalJob {
	const float *h;
	uint8_t *out;
	int w;
	int hgt;
	float ts;
};

static void _normal_row(void *p_userdata, uint32_t p_row) {
	const NormalJob &job = *static_cast<const NormalJob *>(p_userdata);
	const int y = p_row;
	const int y0 = MAX(y - 1, 0);
	const int y1 = MIN(y + 1, job.hgt - 1);
	for (int x = 0; x < job.w; x++) {
		const int x0 = MAX(x - 1, 0);
		const int x1 = MIN(x + 1, job.w - 1);
		const float dhdx = (job.h[y * job.w + x1] - job.h[y * job.w + x0]) / ((x1 - x0) * job.ts);
		const float dhdz = (job.h[y1 * job.w + x] - job.h[y0 * job.w + x]) / ((y1 - y0) * job.ts);
		Vector3 n(-dhdx, 1.0f, -dhdz);
		n.normalize();
		uint8_t *o = job.out + (y * job.w + x) * 2;
		o[0] = uint8_t(CLAMP(Math::round((n.x * 0.5f + 0.5f) * 255.0f), 0.0f, 255.0f));
		o[1] = uint8_t(CLAMP(Math::round((n.z * 0.5f + 0.5f) * 255.0f), 0.0f, 255.0f));
	}
}

struct SplatJob {
	const float *h;
	const uint8_t *nxz;
	int map_w;
	int map_h;
	float ts;
	int out_w;
	int out_h;
	uint8_t *out_a;
	uint8_t *out_b;
	int layer_count;
	const TerrainLayer *rules[HeightmapTerrain3D::MAX_LAYERS];
};

static void _splat_row(void *p_userdata, uint32_t p_row) {
	const SplatJob &job = *static_cast<const SplatJob *>(p_userdata);
	const int y = p_row;
	const int sy = MIN(int((float(y) + 0.5f) / job.out_h * job.map_h), job.map_h - 1);
	for (int x = 0; x < job.out_w; x++) {
		const int sx = MIN(int((float(x) + 0.5f) / job.out_w * job.map_w), job.map_w - 1);
		const int si = sy * job.map_w + sx;
		const float height = job.h[si];
		const float nx = job.nxz[si * 2] / 255.0f * 2.0f - 1.0f;
		const float nz = job.nxz[si * 2 + 1] / 255.0f * 2.0f - 1.0f;
		const float ny = Math::sqrt(MAX(1.0f - nx * nx - nz * nz, 0.0f));
		const float slope = Math::rad_to_deg(Math::acos(CLAMP(ny, 0.0f, 1.0f)));
		const float wx = sx * job.ts;
		const float wz = sy * job.ts;

		float weights[HeightmapTerrain3D::MAX_LAYERS] = {};
		float remaining = 1.0f;
		for (int i = job.layer_count - 1; i >= 1; i--) {
			const TerrainLayer *layer = job.rules[i];
			if (layer == nullptr || !layer->is_rule_enabled()) {
				continue;
			}
			const float scale = layer->get_rule_noise_scale();
			const float noise = _value_noise(wx / scale + i * 17.0f, wz / scale + i * 31.0f) * 0.65f + _value_noise(wx / (scale * 0.31f) + i * 5.0f, wz / (scale * 0.31f)) * 0.35f;
			const float a = layer->evaluate_rule(height, slope, noise);
			weights[i] = remaining * a;
			remaining -= weights[i];
		}
		weights[0] = MAX(remaining, 0.0f);

		const int oi = (y * job.out_w + x) * 4;
		for (int k = 0; k < 4; k++) {
			job.out_a[oi + k] = uint8_t(CLAMP(Math::round(weights[k] * 255.0f), 0.0f, 255.0f));
			job.out_b[oi + k] = uint8_t(CLAMP(Math::round(weights[4 + k] * 255.0f), 0.0f, 255.0f));
		}
	}
}

/* Construction */

HeightmapTerrain3D::HeightmapTerrain3D() {
	set_notify_transform(true);
	set_process_priority(1000);
}

HeightmapTerrain3D::~HeightmapTerrain3D() {
	_free_geometry();
	_free_data();
}

void HeightmapTerrain3D::_free_data() {
	height_tex.unref();
	normal_tex.unref();
	generated_splat_a.unref();
	generated_splat_b.unref();
	albedo_array.unref();
	normal_array.unref();
}

void HeightmapTerrain3D::_free_geometry() {
	RenderingServer *rs = RenderingServer::get_singleton();
	if (rs == nullptr) {
		return;
	}
	for (Level &level : levels) {
		for (Piece &piece : level.pieces) {
			if (piece.instance.is_valid()) {
				rs->free_rid(piece.instance);
				piece.instance = RID();
			}
		}
	}
	levels.clear();
	for (const KeyValue<uint64_t, RID> &kv : strip_meshes) {
		rs->free_rid(kv.value);
	}
	strip_meshes.clear();
	built_quality = -1;
	last_camera_t = Vector2(Math::INF, Math::INF);
}

void HeightmapTerrain3D::_queue(uint32_t p_what) {
	dirty |= p_what;
}

/* Setters */

void HeightmapTerrain3D::set_heightmap(const Ref<Texture2D> &p_texture) {
	heightmap = p_texture;
	_queue(DIRTY_DATA | DIRTY_SPLAT | DIRTY_GEOMETRY | DIRTY_COLLISION | DIRTY_PARAMS);
	update_configuration_warnings();
}

void HeightmapTerrain3D::set_height_scale(float p_scale) {
	height_scale = p_scale;
	_queue(DIRTY_DATA | DIRTY_SPLAT | DIRTY_GEOMETRY | DIRTY_COLLISION | DIRTY_PARAMS);
}

void HeightmapTerrain3D::set_texel_size(float p_metres) {
	texel_size = MAX(p_metres, 0.01f);
	_queue(DIRTY_DATA | DIRTY_SPLAT | DIRTY_GEOMETRY | DIRTY_COLLISION | DIRTY_PARAMS);
}

void HeightmapTerrain3D::_layer_changed() {
	_queue(DIRTY_LAYERS | DIRTY_SPLAT | DIRTY_PARAMS);
}

void HeightmapTerrain3D::set_layers(const TypedArray<TerrainLayer> &p_layers) {
	for (int i = 0; i < layers.size(); i++) {
		Ref<TerrainLayer> layer = layers[i];
		if (layer.is_valid()) {
			layer->disconnect_changed(callable_mp(this, &HeightmapTerrain3D::_layer_changed));
		}
	}
	layers = p_layers;
	for (int i = 0; i < layers.size(); i++) {
		Ref<TerrainLayer> layer = layers[i];
		if (layer.is_valid()) {
			layer->connect_changed(callable_mp(this, &HeightmapTerrain3D::_layer_changed));
		}
	}
	_queue(DIRTY_LAYERS | DIRTY_SPLAT | DIRTY_GEOMETRY | DIRTY_PARAMS);
}

void HeightmapTerrain3D::set_splat_map_a(const Ref<Texture2D> &p_texture) {
	splat_map_a = p_texture;
	_queue(DIRTY_PARAMS);
}

void HeightmapTerrain3D::set_splat_map_b(const Ref<Texture2D> &p_texture) {
	splat_map_b = p_texture;
	_queue(DIRTY_PARAMS);
}

void HeightmapTerrain3D::set_use_layer_rules(bool p_enabled) {
	use_layer_rules = p_enabled;
	_queue(DIRTY_SPLAT | DIRTY_PARAMS);
}

void HeightmapTerrain3D::set_height_blend(float p_blend) {
	height_blend = CLAMP(p_blend, 0.001f, 1.0f);
	_queue(DIRTY_PARAMS);
}

void HeightmapTerrain3D::set_collision_enabled(bool p_enabled) {
	collision_enabled = p_enabled;
	_queue(DIRTY_COLLISION);
}

void HeightmapTerrain3D::set_collision_downsample(int p_factor) {
	collision_downsample = CLAMP(p_factor, 1, 16);
	_queue(DIRTY_COLLISION);
}

void HeightmapTerrain3D::set_collision_layer(uint32_t p_layer) {
	collision_layer = p_layer;
	if (body != nullptr) {
		body->set_collision_layer(p_layer);
	}
}

void HeightmapTerrain3D::set_collision_mask(uint32_t p_mask) {
	collision_mask = p_mask;
	if (body != nullptr) {
		body->set_collision_mask(p_mask);
	}
}

void HeightmapTerrain3D::set_cast_shadows_setting(RSE::ShadowCastingSetting p_setting) {
	shadow_casting = p_setting;
	for (Level &level : levels) {
		for (Piece &piece : level.pieces) {
			if (piece.instance.is_valid()) {
				RS::get_singleton()->instance_geometry_set_cast_shadows_setting(piece.instance, shadow_casting);
			}
		}
	}
}

void HeightmapTerrain3D::set_visual_layers(uint32_t p_layers) {
	visual_layers = p_layers;
	for (Level &level : levels) {
		for (Piece &piece : level.pieces) {
			if (piece.instance.is_valid()) {
				RS::get_singleton()->instance_set_layer_mask(piece.instance, visual_layers);
			}
		}
	}
}

/* Data */

void HeightmapTerrain3D::_rebuild_data() {
	heights.clear();
	normals_xz.clear();
	height_tex.unref();
	normal_tex.unref();
	map_w = 0;
	map_h = 0;
	min_height = 0.0;
	max_height = 0.0;
	if (heightmap.is_null()) {
		return;
	}
	Ref<Image> img = heightmap->get_image();
	if (img.is_null() || img->is_empty()) {
		return;
	}
	if (img->is_compressed()) {
		img = img->duplicate();
		ERR_FAIL_COND_MSG(img->decompress() != OK, "HeightmapTerrain3D: could not decompress the heightmap.");
	}
	const int w = img->get_width();
	const int h = img->get_height();
	ERR_FAIL_COND_MSG(w < 2 || h < 2, "HeightmapTerrain3D: the heightmap must be at least 2x2 texels.");
	ERR_FAIL_COND_MSG(int64_t(w) * h > 64LL * 1024 * 1024, "HeightmapTerrain3D: the heightmap is larger than 64 million texels.");

	heights.resize(w * h);
	float *dst = heights.ptrw();
	const Image::Format fmt = img->get_format();
	const uint8_t *src = img->ptr();
	if (fmt == Image::FORMAT_RF) {
		memcpy(dst, src, size_t(w) * h * sizeof(float));
	} else if (fmt == Image::FORMAT_RH) {
		const uint16_t *s = reinterpret_cast<const uint16_t *>(src);
		for (int i = 0; i < w * h; i++) {
			dst[i] = Math::half_to_float(s[i]);
		}
	} else {
		for (int y = 0; y < h; y++) {
			for (int x = 0; x < w; x++) {
				dst[y * w + x] = img->get_pixel(x, y).r;
			}
		}
	}
	float lo = Math::INF;
	float hi = -Math::INF;
	for (int i = 0; i < w * h; i++) {
		dst[i] *= height_scale;
		lo = MIN(lo, dst[i]);
		hi = MAX(hi, dst[i]);
	}
	map_w = w;
	map_h = h;
	min_height = lo;
	max_height = hi;

	normals_xz.resize(w * h * 2);
	NormalJob job;
	job.h = heights.ptr();
	job.out = normals_xz.ptrw();
	job.w = w;
	job.hgt = h;
	job.ts = texel_size;
	WorkerThreadPool::GroupID group = WorkerThreadPool::get_singleton()->add_native_group_task(&_normal_row, &job, h, -1, true, "HeightmapTerrain3D normals");
	WorkerThreadPool::get_singleton()->wait_for_group_task_completion(group);

	if (RS::get_singleton()->is_terrain_supported()) {
		Vector<uint8_t> height_bytes;
		height_bytes.resize(w * h * sizeof(float));
		memcpy(height_bytes.ptrw(), heights.ptr(), height_bytes.size());
		height_tex = ImageTexture::create_from_image(Image::create_from_data(w, h, false, Image::FORMAT_RF, height_bytes));
		normal_tex = ImageTexture::create_from_image(Image::create_from_data(w, h, false, Image::FORMAT_RG8, normals_xz));
	}
}

void HeightmapTerrain3D::_rebuild_splat() {
	generated_splat_a.unref();
	generated_splat_b.unref();
	if (!RS::get_singleton()->is_terrain_supported()) {
		return;
	}
	const int count = CLAMP(layers.size(), 1, MAX_LAYERS);
	bool any_rule = false;
	for (int i = 1; i < count; i++) {
		Ref<TerrainLayer> layer = layers[i];
		if (layer.is_valid() && layer->is_rule_enabled()) {
			any_rule = true;
		}
	}
	Vector<uint8_t> a;
	Vector<uint8_t> b;
	int out_w = 1;
	int out_h = 1;
	if (!use_layer_rules || !any_rule || map_w == 0) {
		a.resize(4);
		b.resize(4);
		a.fill(0);
		b.fill(0);
		a.write[0] = 255;
	} else {
		out_w = MIN(map_w, 2048);
		out_h = MIN(map_h, 2048);
		a.resize(out_w * out_h * 4);
		b.resize(out_w * out_h * 4);
		SplatJob job;
		job.h = heights.ptr();
		job.nxz = normals_xz.ptr();
		job.map_w = map_w;
		job.map_h = map_h;
		job.ts = texel_size;
		job.out_w = out_w;
		job.out_h = out_h;
		job.out_a = a.ptrw();
		job.out_b = b.ptrw();
		job.layer_count = count;
		for (int i = 0; i < MAX_LAYERS; i++) {
			Ref<TerrainLayer> layer;
			if (i < layers.size()) {
				layer = layers[i];
			}
			job.rules[i] = layer.ptr();
		}
		WorkerThreadPool::GroupID group = WorkerThreadPool::get_singleton()->add_native_group_task(&_splat_row, &job, out_h, -1, true, "HeightmapTerrain3D layer rules");
		WorkerThreadPool::get_singleton()->wait_for_group_task_completion(group);
	}
	generated_splat_a = ImageTexture::create_from_image(Image::create_from_data(out_w, out_h, false, Image::FORMAT_RGBA8, a));
	generated_splat_b = ImageTexture::create_from_image(Image::create_from_data(out_w, out_h, false, Image::FORMAT_RGBA8, b));
}

Ref<Image> HeightmapTerrain3D::_layer_image(const Ref<Texture2D> &p_texture, int p_size) const {
	if (p_texture.is_null()) {
		return Ref<Image>();
	}
	Ref<Image> img = p_texture->get_image();
	if (img.is_null() || img->is_empty()) {
		return Ref<Image>();
	}
	img = img->duplicate();
	if (img->is_compressed()) {
		if (img->decompress() != OK) {
			return Ref<Image>();
		}
	}
	if (img->get_format() != Image::FORMAT_RGBA8) {
		img->convert(Image::FORMAT_RGBA8);
	}
	if (img->get_width() != p_size || img->get_height() != p_size) {
		img->resize(p_size, p_size, Image::INTERPOLATE_CUBIC);
	}
	return img;
}

void HeightmapTerrain3D::_rebuild_layers() {
	albedo_array.unref();
	normal_array.unref();
	if (!RS::get_singleton()->is_terrain_supported()) {
		return;
	}
	const int count = CLAMP(layers.size(), 1, MAX_LAYERS);
	layer_count_in_use = count;

	int largest = 0;
	for (int i = 0; i < count && i < layers.size(); i++) {
		Ref<TerrainLayer> layer = layers[i];
		if (layer.is_null()) {
			continue;
		}
		Ref<Texture2D> textures[4] = { layer->get_albedo(), layer->get_normal(), layer->get_roughness_texture(), layer->get_height_texture() };
		for (const Ref<Texture2D> &t : textures) {
			if (t.is_valid()) {
				largest = MAX(largest, MAX(t->get_width(), t->get_height()));
			}
		}
	}
	const int limit = CLAMP(int(GLOBAL_GET("rendering/terrain/layer_texture_size")), 256, 4096);
	const int size = largest == 0 ? 4 : MIN(limit, int(Math::next_power_of_2(uint32_t(largest))));

	Vector<Ref<Image>> albedo_images;
	Vector<Ref<Image>> normal_images;
	for (int i = 0; i < count; i++) {
		Ref<TerrainLayer> layer;
		if (i < layers.size()) {
			layer = layers[i];
		}
		Ref<Image> alb = layer.is_valid() ? _layer_image(layer->get_albedo(), size) : Ref<Image>();
		Ref<Image> nrm = layer.is_valid() ? _layer_image(layer->get_normal(), size) : Ref<Image>();
		Ref<Image> rgh = layer.is_valid() ? _layer_image(layer->get_roughness_texture(), size) : Ref<Image>();
		Ref<Image> hgt = layer.is_valid() ? _layer_image(layer->get_height_texture(), size) : Ref<Image>();

		Vector<uint8_t> abytes;
		Vector<uint8_t> nbytes;
		abytes.resize(size * size * 4);
		nbytes.resize(size * size * 4);
		uint8_t *ap = abytes.ptrw();
		uint8_t *np = nbytes.ptrw();
		const uint8_t *alb_p = alb.is_valid() ? alb->ptr() : nullptr;
		const uint8_t *nrm_p = nrm.is_valid() ? nrm->ptr() : nullptr;
		const uint8_t *rgh_p = rgh.is_valid() ? rgh->ptr() : nullptr;
		const uint8_t *hgt_p = hgt.is_valid() ? hgt->ptr() : nullptr;
		for (int p = 0; p < size * size; p++) {
			ap[p * 4 + 0] = alb_p ? alb_p[p * 4 + 0] : 255;
			ap[p * 4 + 1] = alb_p ? alb_p[p * 4 + 1] : 255;
			ap[p * 4 + 2] = alb_p ? alb_p[p * 4 + 2] : 255;
			ap[p * 4 + 3] = rgh_p ? rgh_p[p * 4] : 255;
			np[p * 4 + 0] = nrm_p ? nrm_p[p * 4 + 0] : 128;
			np[p * 4 + 1] = nrm_p ? nrm_p[p * 4 + 1] : 128;
			np[p * 4 + 2] = hgt_p ? hgt_p[p * 4] : 128;
			np[p * 4 + 3] = 255;
		}
		Ref<Image> ai = Image::create_from_data(size, size, false, Image::FORMAT_RGBA8, abytes);
		Ref<Image> ni = Image::create_from_data(size, size, false, Image::FORMAT_RGBA8, nbytes);
		ai->generate_mipmaps();
		ni->generate_mipmaps();
		albedo_images.push_back(ai);
		normal_images.push_back(ni);
	}
	albedo_array.instantiate();
	normal_array.instantiate();
	albedo_array->create_from_images(albedo_images);
	normal_array->create_from_images(normal_images);
}

/* Shader and material */

void HeightmapTerrain3D::_rebuild_shader_and_material() {
	if (!RS::get_singleton()->is_terrain_supported()) {
		return;
	}
	if (shader.is_null()) {
		shader.instantiate();
	}
	if (material.is_null()) {
		material.instantiate();
		material->set_shader(shader);
	}
	shader->set_code(_build_shader_code());
}

void HeightmapTerrain3D::_update_params() {
	if (material.is_null() || map_w == 0) {
		return;
	}
	const Vector3 origin = _origin();
	const int quality = int(RS::get_singleton()->terrain_get_quality());
	const float block = QUALITY_BLOCK[quality];

	material->set_shader_parameter("height_tex", height_tex);
	material->set_shader_parameter("normal_tex", normal_tex);
	material->set_shader_parameter("splat_a", splat_map_a.is_valid() ? splat_map_a : Ref<Texture2D>(generated_splat_a));
	material->set_shader_parameter("splat_b", splat_map_a.is_valid() ? splat_map_b : Ref<Texture2D>(generated_splat_b));
	material->set_shader_parameter("albedo_arr", albedo_array);
	material->set_shader_parameter("normal_arr", normal_array);
	material->set_shader_parameter("terrain_origin", origin);
	material->set_shader_parameter("map_size", Vector2(map_w, map_h));
	material->set_shader_parameter("texel_size", texel_size);
	material->set_shader_parameter("morph_range", Vector2(block + 0.5f + 0.4f * (block - 1.5f), 2.0f * block - 1.0f));
	material->set_shader_parameter("height_blend", height_blend);

	PackedFloat32Array lp;
	PackedFloat32Array lh;
	PackedFloat32Array lt;
	lp.resize(MAX_LAYERS * 4);
	lh.resize(MAX_LAYERS * 4);
	lt.resize(MAX_LAYERS * 4);
	for (int i = 0; i < MAX_LAYERS; i++) {
		Ref<TerrainLayer> layer;
		if (i < layers.size()) {
			layer = layers[i];
		}
		const float tile = layer.is_valid() ? layer->get_tile_size() : 4.0f;
		const Color tint = (layer.is_valid() ? layer->get_tint() : Color(1, 1, 1)).srgb_to_linear();
		lp.write[i * 4 + 0] = 1.0f / tile;
		lp.write[i * 4 + 1] = layer.is_valid() ? layer->get_normal_strength() : 1.0f;
		lp.write[i * 4 + 2] = 0.0f;
		lp.write[i * 4 + 3] = layer.is_valid() ? layer->get_roughness() : 1.0f;
		lh.write[i * 4 + 0] = layer.is_valid() ? layer->get_height_influence() : 0.5f;
		lh.write[i * 4 + 1] = 0.0f;
		lh.write[i * 4 + 2] = 0.0f;
		lh.write[i * 4 + 3] = 0.0f;
		lt.write[i * 4 + 0] = tint.r;
		lt.write[i * 4 + 1] = tint.g;
		lt.write[i * 4 + 2] = tint.b;
		lt.write[i * 4 + 3] = 1.0f;
	}
	material->set_shader_parameter("layer_p", lp);
	material->set_shader_parameter("layer_h", lh);
	material->set_shader_parameter("layer_tint", lt);
	last_camera_t = Vector2(Math::INF, Math::INF);

	// Pieces keep their transforms across a move of the node unless the origin changed.
	for (Level &level : levels) {
		for (Piece &piece : level.pieces) {
			piece.last_origin = Vector2(Math::INF, Math::INF);
		}
	}
}

/* Geometry */

RID HeightmapTerrain3D::_get_strip_mesh(int p_w, int p_h) {
	const uint64_t key = (uint64_t(p_w) << 32) | uint64_t(p_h);
	HashMap<uint64_t, RID>::Iterator it = strip_meshes.find(key);
	if (it) {
		return it->value;
	}
	const int vw = p_w + 1;
	const int vh = p_h + 1;
	Vector<Vector3> vertices;
	Vector<Vector2> uvs;
	Vector<int32_t> indices;
	vertices.resize(vw * vh);
	uvs.resize(vw * vh);
	indices.resize(p_w * p_h * 6);
	Vector3 *vp = vertices.ptrw();
	Vector2 *up = uvs.ptrw();
	for (int z = 0; z < vh; z++) {
		for (int x = 0; x < vw; x++) {
			vp[z * vw + x] = Vector3(x, 0, z);
			up[z * vw + x] = Vector2(x, z);
		}
	}
	int32_t *ip = indices.ptrw();
	int n = 0;
	for (int z = 0; z < p_h; z++) {
		for (int x = 0; x < p_w; x++) {
			const int v00 = z * vw + x;
			const int v10 = v00 + 1;
			const int v01 = v00 + vw;
			const int v11 = v01 + 1;
			ip[n++] = v00;
			ip[n++] = v10;
			ip[n++] = v01;
			ip[n++] = v10;
			ip[n++] = v11;
			ip[n++] = v01;
		}
	}
	Array arrays;
	arrays.resize(RSE::ARRAY_MAX);
	arrays[RSE::ARRAY_VERTEX] = vertices;
	arrays[RSE::ARRAY_TEX_UV] = uvs;
	arrays[RSE::ARRAY_INDEX] = indices;
	RenderingServer *rs = RenderingServer::get_singleton();
	RID mesh = rs->mesh_create();
	rs->mesh_add_surface_from_arrays(mesh, RSE::PRIMITIVE_TRIANGLES, arrays);
	rs->mesh_set_custom_aabb(mesh, AABB(Vector3(-1, -1000, -1), Vector3(p_w + 2, 2000, p_h + 2)));
	strip_meshes[key] = mesh;
	return mesh;
}

void HeightmapTerrain3D::_rebuild_geometry() {
	_free_geometry();
	if (!RS::get_singleton()->is_terrain_supported() || map_w == 0 || material.is_null()) {
		return;
	}
	RenderingServer *rs = RenderingServer::get_singleton();
	const int quality = int(rs->terrain_get_quality());
	built_quality = quality;
	built_block = QUALITY_BLOCK[quality];
	const float extent = MAX(map_w, map_h);
	int needed = 0;
	while (2.0f * built_block * float(1 << needed) < extent && needed < 16) {
		needed++;
	}
	level_count = needed + 1;
	levels.resize(level_count);
	for (int l = 0; l < level_count; l++) {
		const int pieces = l == 0 ? 1 : 4;
		for (int p = 0; p < pieces; p++) {
			Piece &piece = levels.write[l].pieces[p];
			piece.instance = rs->instance_create();
			rs->instance_geometry_set_material_override(piece.instance, material->get_rid());
			rs->instance_geometry_set_cast_shadows_setting(piece.instance, shadow_casting);
			rs->instance_set_layer_mask(piece.instance, visual_layers);
			rs->instance_set_visible(piece.instance, false);
			if (scenario.is_valid()) {
				rs->instance_set_scenario(piece.instance, scenario);
			}
		}
	}
}

Vector2 HeightmapTerrain3D::_origin_texel_offset() const {
	return Vector2((map_w - 1) * 0.5f, (map_h - 1) * 0.5f);
}

void HeightmapTerrain3D::_set_piece(Piece &r_piece, int p_w, int p_h, const Vector2 &p_origin_texel, float p_cell, bool p_force) {
	RenderingServer *rs = RenderingServer::get_singleton();
	if (!r_piece.instance.is_valid()) {
		return;
	}
	const Vector2 half = _origin_texel_offset();
	// Does the piece reach the map at all?
	const bool inside = p_origin_texel.x + p_w * p_cell > 0 && p_origin_texel.y + p_h * p_cell > 0 && p_origin_texel.x < map_w - 1 && p_origin_texel.y < map_h - 1;
	if (inside != r_piece.visible) {
		r_piece.visible = inside;
		rs->instance_set_visible(r_piece.instance, inside && is_visible_in_tree());
	}
	if (!inside) {
		return;
	}
	if (p_w != r_piece.last_w || p_h != r_piece.last_h) {
		rs->instance_set_base(r_piece.instance, _get_strip_mesh(p_w, p_h));
		r_piece.last_w = p_w;
		r_piece.last_h = p_h;
		p_force = true;
	}
	if (!p_force && r_piece.last_origin == p_origin_texel) {
		return;
	}
	r_piece.last_origin = p_origin_texel;

	const Vector3 origin = _origin();
	const float scale = p_cell * texel_size;
	Transform3D xform(Basis::from_scale(Vector3(scale, 1, scale)), Vector3(origin.x + (p_origin_texel.x - half.x) * texel_size, origin.y, origin.z + (p_origin_texel.y - half.y) * texel_size));
	rs->instance_set_transform(r_piece.instance, xform);
	rs->instance_set_custom_aabb(r_piece.instance, AABB(Vector3(-1, min_height - 1, -1), Vector3(p_w + 2, max_height - min_height + 2, p_h + 2)));
	rs->instance_geometry_set_shader_parameter(r_piece.instance, "strip_data", Vector3(p_origin_texel.x, p_origin_texel.y, p_cell));
}

void HeightmapTerrain3D::compute_layout(int p_block, int p_levels, const Vector2 &p_camera_texel, LocalVector<LayoutPiece> &r_pieces) {
	const int m = p_block;
	Vector2 prev_t;
	for (int l = 0; l < p_levels; l++) {
		const float cell = float(1 << l);
		const float step = 2.0f * cell;
		// Every ring is centred on a multiple of the next coarser ring's cell, so its outer edge lands on that ring's lattice.
		const Vector2 t(Math::round(p_camera_texel.x / step) * step, Math::round(p_camera_texel.y / step) * step);
		if (l == 0) {
			r_pieces.push_back({ 0, 0, t - Vector2(2 * m, 2 * m) * cell, 4 * m, 4 * m, cell });
		} else {
			// The finer ring's footprint is the hole; it sits off centre by at most one cell of this ring.
			const int dx = CLAMP(int(Math::round((prev_t.x - t.x) / cell)), -1, 1);
			const int dz = CLAMP(int(Math::round((prev_t.y - t.y) / cell)), -1, 1);
			r_pieces.push_back({ l, 0, t + Vector2(-2 * m, -2 * m) * cell, 4 * m, m + dz, cell });
			r_pieces.push_back({ l, 1, t + Vector2(-2 * m, dz + m) * cell, 4 * m, m - dz, cell });
			r_pieces.push_back({ l, 2, t + Vector2(-2 * m, dz - m) * cell, m + dx, 2 * m, cell });
			r_pieces.push_back({ l, 3, t + Vector2(dx + m, dz - m) * cell, m - dx, 2 * m, cell });
		}
		prev_t = t;
	}
}

void HeightmapTerrain3D::_update_clipmap(const Vector3 &p_camera_world) {
	if (levels.is_empty() || map_w == 0 || material.is_null()) {
		return;
	}
	const Vector3 origin = _origin();
	const Vector2 half = _origin_texel_offset();
	const Vector2 cam_t((p_camera_world.x - origin.x) / texel_size + half.x, (p_camera_world.z - origin.z) / texel_size + half.y);
	if (cam_t != last_camera_t) {
		material->set_shader_parameter("camera_t", cam_t);
		last_camera_t = cam_t;
	}
	LocalVector<LayoutPiece> layout;
	compute_layout(built_block, level_count, cam_t, layout);
	int instances = 0;
	int64_t triangles = 0;
	for (const LayoutPiece &lp : layout) {
		Piece &piece = levels.write[lp.level].pieces[lp.slot];
		_set_piece(piece, lp.w, lp.h, lp.origin, lp.cell, false);
		if (piece.visible) {
			instances++;
			triangles += int64_t(lp.w) * lp.h * 2;
		}
	}
	stat_instances = instances;
	stat_triangles = triangles;
}

void HeightmapTerrain3D::_set_instances_visible(bool p_visible) {
	for (Level &level : levels) {
		for (Piece &piece : level.pieces) {
			if (piece.instance.is_valid()) {
				RS::get_singleton()->instance_set_visible(piece.instance, p_visible && piece.visible);
			}
		}
	}
}

Camera3D *HeightmapTerrain3D::_find_camera() const {
#ifdef TOOLS_ENABLED
	if (Engine::get_singleton()->is_editor_hint()) {
		Node3DEditor *editor = Node3DEditor::get_singleton();
		if (editor != nullptr) {
			Node3DEditorViewport *viewport = editor->get_last_used_viewport();
			if (viewport == nullptr) {
				viewport = editor->get_editor_viewport(0);
			}
			if (viewport != nullptr && viewport->get_camera_3d() != nullptr) {
				return viewport->get_camera_3d();
			}
		}
	}
#endif
	Viewport *vp = get_viewport();
	return vp != nullptr ? vp->get_camera_3d() : nullptr;
}

/* Collision */

void HeightmapTerrain3D::_rebuild_collision() {
	if (Engine::get_singleton()->is_editor_hint() || !collision_enabled || map_w == 0 || !is_inside_tree()) {
		if (body != nullptr) {
			body->queue_free();
			body = nullptr;
			body_shape = nullptr;
		}
		return;
	}
	const int k = collision_downsample;
	const int cw = MAX((map_w - 1) / k + 1, 2);
	const int ch = MAX((map_h - 1) / k + 1, 2);
	Vector<real_t> shape_data;
	shape_data.resize(cw * ch);
	real_t *dp = shape_data.ptrw();
	const float *hp = heights.ptr();
	for (int z = 0; z < ch; z++) {
		const float fz = float(z) * (map_h - 1) / float(ch - 1);
		const int z0 = MIN(int(fz), map_h - 2);
		const float tz = fz - z0;
		for (int x = 0; x < cw; x++) {
			const float fx = float(x) * (map_w - 1) / float(cw - 1);
			const int x0 = MIN(int(fx), map_w - 2);
			const float tx = fx - x0;
			const float a = hp[z0 * map_w + x0];
			const float b = hp[z0 * map_w + x0 + 1];
			const float c = hp[(z0 + 1) * map_w + x0];
			const float d = hp[(z0 + 1) * map_w + x0 + 1];
			dp[z * cw + x] = Math::lerp(Math::lerp(a, b, tx), Math::lerp(c, d, tx), tz);
		}
	}
	Ref<HeightMapShape3D> shape;
	shape.instantiate();
	shape->set_map_width(cw);
	shape->set_map_depth(ch);
	shape->set_map_data(shape_data);

	if (body == nullptr) {
		body = memnew(StaticBody3D);
		body->set_as_top_level(true);
		add_child(body, false, INTERNAL_MODE_FRONT);
		body_shape = memnew(CollisionShape3D);
		body->add_child(body_shape, false, INTERNAL_MODE_FRONT);
	}
	body->set_collision_layer(collision_layer);
	body->set_collision_mask(collision_mask);
	body->set_global_transform(Transform3D(Basis(), _origin()));
	body_shape->set_shape(shape);
	const float sx = (map_w - 1) * texel_size / float(cw - 1);
	const float sz = (map_h - 1) * texel_size / float(ch - 1);
	body_shape->set_transform(Transform3D(Basis::from_scale(Vector3(sx, 1, sz)), Vector3()));
}

/* Update loop */

void HeightmapTerrain3D::_apply_updates() {
	if (dirty == 0) {
		return;
	}
	const uint32_t what = dirty;
	dirty = 0;
	if (what & DIRTY_DATA) {
		_rebuild_data();
	}
	if (what & DIRTY_SPLAT) {
		_rebuild_splat();
	}
	if (what & DIRTY_LAYERS) {
		_rebuild_layers();
	}
	if (what & (DIRTY_LAYERS | DIRTY_GEOMETRY | DIRTY_DATA)) {
		layer_count_in_use = CLAMP(layers.size(), 1, MAX_LAYERS);
		_rebuild_shader_and_material();
	}
	if (what & (DIRTY_GEOMETRY | DIRTY_DATA)) {
		_rebuild_geometry();
	}
	_update_params();
	if (what & (DIRTY_COLLISION | DIRTY_DATA)) {
		_rebuild_collision();
	}
}

void HeightmapTerrain3D::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_ENTER_TREE: {
			set_process_internal(true);
			_queue(DIRTY_DATA | DIRTY_LAYERS | DIRTY_SPLAT | DIRTY_GEOMETRY | DIRTY_COLLISION | DIRTY_PARAMS);
		} break;
		case NOTIFICATION_ENTER_WORLD: {
			scenario = get_world_3d()->get_scenario();
			for (Level &level : levels) {
				for (Piece &piece : level.pieces) {
					if (piece.instance.is_valid()) {
						RS::get_singleton()->instance_set_scenario(piece.instance, scenario);
					}
				}
			}
		} break;
		case NOTIFICATION_EXIT_WORLD: {
			for (Level &level : levels) {
				for (Piece &piece : level.pieces) {
					if (piece.instance.is_valid()) {
						RS::get_singleton()->instance_set_scenario(piece.instance, RID());
					}
				}
			}
			scenario = RID();
		} break;
		case NOTIFICATION_VISIBILITY_CHANGED: {
			_set_instances_visible(is_visible_in_tree());
		} break;
		case NOTIFICATION_TRANSFORM_CHANGED: {
			if (material.is_valid()) {
				material->set_shader_parameter("terrain_origin", _origin());
			}
			for (Level &level : levels) {
				for (Piece &piece : level.pieces) {
					piece.last_origin = Vector2(Math::INF, Math::INF);
				}
			}
			if (body != nullptr) {
				body->set_global_transform(Transform3D(Basis(), _origin()));
			}
		} break;
		case NOTIFICATION_INTERNAL_PROCESS: {
			if (!RS::get_singleton()->is_terrain_supported()) {
				_apply_updates();
				break;
			}
			if (built_quality >= 0 && built_quality != int(RS::get_singleton()->terrain_get_quality())) {
				_queue(DIRTY_GEOMETRY | DIRTY_PARAMS);
			}
			_apply_updates();
			Camera3D *camera = _find_camera();
			if (camera != nullptr) {
				_update_clipmap(camera->get_global_position());
			} else {
				_update_clipmap(_origin());
			}
		} break;
		case NOTIFICATION_EXIT_TREE: {
			set_process_internal(false);
			_free_geometry();
			if (body != nullptr) {
				body->queue_free();
				body = nullptr;
				body_shape = nullptr;
			}
		} break;
	}
}

/* Queries */

float HeightmapTerrain3D::get_height_at(const Vector3 &p_world_position) const {
	if (dirty & DIRTY_DATA) {
		const_cast<HeightmapTerrain3D *>(this)->dirty &= ~DIRTY_DATA;
		const_cast<HeightmapTerrain3D *>(this)->_rebuild_data();
		const_cast<HeightmapTerrain3D *>(this)->_queue(DIRTY_SPLAT | DIRTY_GEOMETRY | DIRTY_COLLISION | DIRTY_PARAMS);
	}
	if (map_w == 0) {
		return 0.0f;
	}
	const Vector3 origin = _origin();
	const Vector2 half = _origin_texel_offset();
	const float tx = CLAMP((p_world_position.x - origin.x) / texel_size + half.x, 0.0f, float(map_w - 1));
	const float tz = CLAMP((p_world_position.z - origin.z) / texel_size + half.y, 0.0f, float(map_h - 1));
	const int x0 = MIN(int(tx), map_w - 2);
	const int z0 = MIN(int(tz), map_h - 2);
	const float fx = tx - x0;
	const float fz = tz - z0;
	const float *hp = heights.ptr();
	const float h00 = hp[z0 * map_w + x0];
	const float h10 = hp[z0 * map_w + x0 + 1];
	const float h01 = hp[(z0 + 1) * map_w + x0];
	const float h11 = hp[(z0 + 1) * map_w + x0 + 1];
	// The two triangles of a cell, split along the diagonal the mesh uses.
	float h = 0.0f;
	if (fx + fz <= 1.0f) {
		h = h00 + fx * (h10 - h00) + fz * (h01 - h00);
	} else {
		h = h11 + (1.0f - fx) * (h01 - h11) + (1.0f - fz) * (h10 - h11);
	}
	return origin.y + h;
}

Vector3 HeightmapTerrain3D::get_normal_at(const Vector3 &p_world_position) const {
	get_height_at(p_world_position); // Flushes pending data.
	if (map_w == 0) {
		return Vector3(0, 1, 0);
	}
	const Vector3 origin = _origin();
	const Vector2 half = _origin_texel_offset();
	const float tx = CLAMP((p_world_position.x - origin.x) / texel_size + half.x, 0.0f, float(map_w - 1));
	const float tz = CLAMP((p_world_position.z - origin.z) / texel_size + half.y, 0.0f, float(map_h - 1));
	const int x0 = MIN(int(tx), map_w - 2);
	const int z0 = MIN(int(tz), map_h - 2);
	const float fx = tx - x0;
	const float fz = tz - z0;
	auto decode = [&](int p_x, int p_z) {
		const uint8_t *n = normals_xz.ptr() + (p_z * map_w + p_x) * 2;
		const float nx = n[0] / 255.0f * 2.0f - 1.0f;
		const float nz = n[1] / 255.0f * 2.0f - 1.0f;
		return Vector3(nx, Math::sqrt(MAX(1.0f - nx * nx - nz * nz, 0.0f)), nz);
	};
	const Vector3 a = decode(x0, z0).lerp(decode(x0 + 1, z0), fx);
	const Vector3 b = decode(x0, z0 + 1).lerp(decode(x0 + 1, z0 + 1), fx);
	return a.lerp(b, fz).normalized();
}

bool HeightmapTerrain3D::is_position_inside(const Vector3 &p_world_position) const {
	get_height_at(p_world_position);
	if (map_w == 0) {
		return false;
	}
	const Vector3 origin = _origin();
	const Vector2 half = _origin_texel_offset();
	const float tx = (p_world_position.x - origin.x) / texel_size + half.x;
	const float tz = (p_world_position.z - origin.z) / texel_size + half.y;
	return tx >= 0.0f && tz >= 0.0f && tx <= map_w - 1 && tz <= map_h - 1;
}

Vector2 HeightmapTerrain3D::get_terrain_size() const {
	get_height_at(Vector3());
	return Vector2(MAX(map_w - 1, 0), MAX(map_h - 1, 0)) * texel_size;
}

Vector2 HeightmapTerrain3D::get_height_range() const {
	get_height_at(Vector3());
	return Vector2(min_height, max_height) + Vector2(1, 1) * _origin().y;
}

Dictionary HeightmapTerrain3D::get_clipmap_info() const {
	Dictionary d;
	d["levels"] = level_count;
	d["block"] = built_block;
	d["quality"] = built_quality;
	d["instances"] = stat_instances;
	d["triangles"] = stat_triangles;
	d["map_width"] = map_w;
	d["map_height"] = map_h;
	d["layers"] = layer_count_in_use;
	return d;
}

void HeightmapTerrain3D::regenerate() {
	_queue(DIRTY_DATA | DIRTY_LAYERS | DIRTY_SPLAT | DIRTY_GEOMETRY | DIRTY_COLLISION | DIRTY_PARAMS);
}

void HeightmapTerrain3D::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_heightmap", "texture"), &HeightmapTerrain3D::set_heightmap);
	ClassDB::bind_method(D_METHOD("get_heightmap"), &HeightmapTerrain3D::get_heightmap);
	ClassDB::bind_method(D_METHOD("set_height_scale", "scale"), &HeightmapTerrain3D::set_height_scale);
	ClassDB::bind_method(D_METHOD("get_height_scale"), &HeightmapTerrain3D::get_height_scale);
	ClassDB::bind_method(D_METHOD("set_texel_size", "metres"), &HeightmapTerrain3D::set_texel_size);
	ClassDB::bind_method(D_METHOD("get_texel_size"), &HeightmapTerrain3D::get_texel_size);
	ClassDB::bind_method(D_METHOD("set_layers", "layers"), &HeightmapTerrain3D::set_layers);
	ClassDB::bind_method(D_METHOD("get_layers"), &HeightmapTerrain3D::get_layers);
	ClassDB::bind_method(D_METHOD("set_splat_map_a", "texture"), &HeightmapTerrain3D::set_splat_map_a);
	ClassDB::bind_method(D_METHOD("get_splat_map_a"), &HeightmapTerrain3D::get_splat_map_a);
	ClassDB::bind_method(D_METHOD("set_splat_map_b", "texture"), &HeightmapTerrain3D::set_splat_map_b);
	ClassDB::bind_method(D_METHOD("get_splat_map_b"), &HeightmapTerrain3D::get_splat_map_b);
	ClassDB::bind_method(D_METHOD("set_use_layer_rules", "enabled"), &HeightmapTerrain3D::set_use_layer_rules);
	ClassDB::bind_method(D_METHOD("get_use_layer_rules"), &HeightmapTerrain3D::get_use_layer_rules);
	ClassDB::bind_method(D_METHOD("set_height_blend", "blend"), &HeightmapTerrain3D::set_height_blend);
	ClassDB::bind_method(D_METHOD("get_height_blend"), &HeightmapTerrain3D::get_height_blend);
	ClassDB::bind_method(D_METHOD("set_collision_enabled", "enabled"), &HeightmapTerrain3D::set_collision_enabled);
	ClassDB::bind_method(D_METHOD("is_collision_enabled"), &HeightmapTerrain3D::is_collision_enabled);
	ClassDB::bind_method(D_METHOD("set_collision_downsample", "factor"), &HeightmapTerrain3D::set_collision_downsample);
	ClassDB::bind_method(D_METHOD("get_collision_downsample"), &HeightmapTerrain3D::get_collision_downsample);
	ClassDB::bind_method(D_METHOD("set_collision_layer", "layer"), &HeightmapTerrain3D::set_collision_layer);
	ClassDB::bind_method(D_METHOD("get_collision_layer"), &HeightmapTerrain3D::get_collision_layer);
	ClassDB::bind_method(D_METHOD("set_collision_mask", "mask"), &HeightmapTerrain3D::set_collision_mask);
	ClassDB::bind_method(D_METHOD("get_collision_mask"), &HeightmapTerrain3D::get_collision_mask);
	ClassDB::bind_method(D_METHOD("set_cast_shadows_setting", "setting"), &HeightmapTerrain3D::set_cast_shadows_setting);
	ClassDB::bind_method(D_METHOD("get_cast_shadows_setting"), &HeightmapTerrain3D::get_cast_shadows_setting);
	ClassDB::bind_method(D_METHOD("set_visual_layers", "layers"), &HeightmapTerrain3D::set_visual_layers);
	ClassDB::bind_method(D_METHOD("get_visual_layers"), &HeightmapTerrain3D::get_visual_layers);

	ClassDB::bind_method(D_METHOD("get_height_at", "world_position"), &HeightmapTerrain3D::get_height_at);
	ClassDB::bind_method(D_METHOD("get_normal_at", "world_position"), &HeightmapTerrain3D::get_normal_at);
	ClassDB::bind_method(D_METHOD("is_position_inside", "world_position"), &HeightmapTerrain3D::is_position_inside);
	ClassDB::bind_method(D_METHOD("get_terrain_size"), &HeightmapTerrain3D::get_terrain_size);
	ClassDB::bind_method(D_METHOD("get_height_range"), &HeightmapTerrain3D::get_height_range);
	ClassDB::bind_method(D_METHOD("get_clipmap_info"), &HeightmapTerrain3D::get_clipmap_info);
	ClassDB::bind_method(D_METHOD("regenerate"), &HeightmapTerrain3D::regenerate);
	ClassDB::bind_method(D_METHOD("get_collision_body"), &HeightmapTerrain3D::get_collision_body);

	ADD_GROUP("Heightmap", "");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "heightmap", PROPERTY_HINT_RESOURCE_TYPE, "Texture2D"), "set_heightmap", "get_heightmap");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "height_scale", PROPERTY_HINT_RANGE, "0.001,10000,0.001,or_greater,suffix:m"), "set_height_scale", "get_height_scale");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "texel_size", PROPERTY_HINT_RANGE, "0.01,64,0.01,or_greater,suffix:m"), "set_texel_size", "get_texel_size");
	ADD_GROUP("Material", "");
	ADD_PROPERTY(PropertyInfo(Variant::ARRAY, "layers", PROPERTY_HINT_TYPE_STRING, vformat("%d/%d:TerrainLayer", Variant::OBJECT, PROPERTY_HINT_RESOURCE_TYPE)), "set_layers", "get_layers");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "splat_map_a", PROPERTY_HINT_RESOURCE_TYPE, "Texture2D"), "set_splat_map_a", "get_splat_map_a");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "splat_map_b", PROPERTY_HINT_RESOURCE_TYPE, "Texture2D"), "set_splat_map_b", "get_splat_map_b");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "use_layer_rules"), "set_use_layer_rules", "get_use_layer_rules");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "height_blend", PROPERTY_HINT_RANGE, "0.001,1,0.001"), "set_height_blend", "get_height_blend");
	ADD_GROUP("Rendering", "");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "cast_shadows", PROPERTY_HINT_ENUM, "Off,On,Double-Sided,Shadows Only"), "set_cast_shadows_setting", "get_cast_shadows_setting");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "visual_layers", PROPERTY_HINT_LAYERS_3D_RENDER), "set_visual_layers", "get_visual_layers");
	ADD_GROUP("Collision", "collision_");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "collision_enabled"), "set_collision_enabled", "is_collision_enabled");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "collision_downsample", PROPERTY_HINT_RANGE, "1,16,1"), "set_collision_downsample", "get_collision_downsample");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "collision_layer", PROPERTY_HINT_LAYERS_3D_PHYSICS), "set_collision_layer", "get_collision_layer");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "collision_mask", PROPERTY_HINT_LAYERS_3D_PHYSICS), "set_collision_mask", "get_collision_mask");

	BIND_CONSTANT(MAX_LAYERS);
}
