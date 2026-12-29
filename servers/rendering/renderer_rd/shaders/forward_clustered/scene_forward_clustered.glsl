#[vertex]

#version 450

#VERSION_DEFINES

/* Include half precision types. */
#include "../half_inc.glsl"
#include "scene_forward_clustered_inc.glsl"

#define SHADER_IS_SRGB false
#define SHADER_SPACE_FAR 0.0

#ifdef USE_MULTIVIEW
#define OUTPUT_IS_MULTIVIEW true
#else
#define OUTPUT_IS_MULTIVIEW false
#endif

/* INPUT ATTRIBS */

// Always contains vertex position in XYZ, can contain tangent angle in W.
layout(location = 0) in vec4 vertex_angle_attrib;

//only for pure render depth when normal is not used

#if defined(NORMAL_USED) || defined(TANGENT_USED)
// Contains Normal/Axis in RG, can contain tangent in BA.
layout(location = 1) in vec4 axis_tangent_attrib;
#endif

// Location 2 is unused.

#if defined(COLOR_USED)
layout(location = 3) in vec4 color_attrib;
#endif

#ifdef UV_USED
layout(location = 4) in vec2 uv_attrib;
#endif

#if defined(UV2_USED) || defined(USE_LIGHTMAP) || defined(MODE_RENDER_MATERIAL)
layout(location = 5) in vec2 uv2_attrib;
#endif

#if defined(CUSTOM0_USED)
layout(location = 6) in vec4 custom0_attrib;
#endif

#if defined(CUSTOM1_USED)
layout(location = 7) in vec4 custom1_attrib;
#endif

#if defined(CUSTOM2_USED)
layout(location = 8) in vec4 custom2_attrib;
#endif

#if defined(CUSTOM3_USED)
layout(location = 9) in vec4 custom3_attrib;
#endif

#if defined(BONES_USED) || defined(USE_PARTICLE_TRAILS)
layout(location = 10) in uvec4 bone_attrib;
#endif

#if defined(WEIGHTS_USED) || defined(USE_PARTICLE_TRAILS)
layout(location = 11) in vec4 weight_attrib;
#endif

#ifdef MOTION_VECTORS
layout(location = 12) in vec4 previous_vertex_attrib;

#if defined(NORMAL_USED) || defined(TANGENT_USED)
layout(location = 13) in vec4 previous_normal_attrib;
#endif

#endif // MOTION_VECTORS

void axis_angle_to_tbn(vec3 axis, float angle, out vec3 tangent, out vec3 binormal, out vec3 normal) {
	float c = cos(angle);
	float s = sin(angle);
	vec3 omc_axis = (1.0 - c) * axis;
	vec3 s_axis = s * axis;
	tangent = omc_axis.xxx * axis + vec3(c, -s_axis.z, s_axis.y);
	binormal = omc_axis.yyy * axis + vec3(s_axis.z, c, -s_axis.x);
	normal = omc_axis.zzz * axis + vec3(-s_axis.y, s_axis.x, c);
}

/* Varyings */

layout(location = 0) out vec3 vertex_interp;

#ifdef NORMAL_USED
layout(location = 1) out vec3 normal_interp;
#endif

#if defined(COLOR_USED)
layout(location = 2) out vec4 color_interp;
#endif

#ifdef UV_USED
layout(location = 3) out vec2 uv_interp;
#endif

#if defined(UV2_USED) || defined(USE_LIGHTMAP)
layout(location = 4) out vec2 uv2_interp;
#endif

#ifdef TANGENT_USED
layout(location = 5) out vec3 tangent_interp;
layout(location = 6) out vec3 binormal_interp;
#endif

#ifdef MOTION_VECTORS
layout(location = 7) out vec4 screen_position;
layout(location = 8) out vec4 prev_screen_position;
#endif

#ifdef MATERIAL_UNIFORMS_USED
/* clang-format off */
layout(set = MATERIAL_UNIFORM_SET, binding = 0, std140) uniform MaterialUniforms {
#MATERIAL_UNIFORMS
} material;
/* clang-format on */
#endif

float global_time;

#ifdef MODE_DUAL_PARABOLOID

#ifdef DUAL_PARABOLOID_EXACT_DISTANCES
// xyz: the view space position, for the fragment's distance. w: dp_clip.
layout(location = 9) out vec4 dp_position_clip;
#define dp_clip dp_position_clip.w
#else
layout(location = 9) out float dp_clip;
#endif

#endif

layout(location = 10) out flat uint instance_index_interp;

#ifdef USE_MULTIVIEW
#extension GL_EXT_multiview : enable
#define ViewIndex gl_ViewIndex

vec3 multiview_uv(vec2 uv) {
	return vec3(uv, ViewIndex);
}
ivec3 multiview_uv(ivec2 uv) {
	return ivec3(uv, int(ViewIndex));
}
layout(location = 11) out vec4 combined_projected;
#else // USE_MULTIVIEW
#define ViewIndex 0
vec2 multiview_uv(vec2 uv) {
	return uv;
}
ivec2 multiview_uv(ivec2 uv) {
	return uv;
}
#endif //USE_MULTIVIEW

#if !defined(MODE_RENDER_DEPTH) && !defined(MODE_UNSHADED) && defined(USE_VERTEX_LIGHTING)
layout(location = 12) out vec4 diffuse_light_interp;
layout(location = 13) out vec4 specular_light_interp;

#include "../scene_forward_vertex_lights_inc.glsl"

void cluster_get_item_range(uint p_offset, out uint item_min, out uint item_max, out uint item_from, out uint item_to) {
	uint item_min_max = cluster_buffer.data[p_offset];
	item_min = item_min_max & 0xFFFFu;
	item_max = item_min_max >> 16;

	item_from = item_min >> 5;
	item_to = (item_max == 0) ? 0 : ((item_max - 1) >> 5) + 1; //side effect of how it is stored, as item_max 0 means no elements
	// Never above the real maximum, which the data cannot exceed anyway: a loop whose trip count the compiler can bound
	// stays fast on Mesa NVK's compiler (NAK) for Maxwell, where these loops took seconds per frame with no lights at all.
	item_to = min(item_to, implementation_data.max_cluster_element_count_div_32);
}

uint cluster_get_range_clip_mask(uint i, uint z_min, uint z_max) {
	int local_min = clamp(int(z_min) - int(i) * 32, 0, 31);
	int mask_width = min(int(z_max) - int(z_min), 32 - local_min);
	return bitfieldInsert(uint(0), uint(0xFFFFFFFF), local_min, mask_width);
}
#endif // !defined(MODE_RENDER_DEPTH) && !defined(MODE_UNSHADED) && defined(USE_VERTEX_LIGHTING)

#if defined(POINT_SIZE_USED) && defined(POINT_COORD_USED)
layout(location = 14) out vec2 point_coord_interp;
#endif

invariant gl_Position;

#GLOBALS

#ifdef USE_DOUBLE_PRECISION
// Helper functions for emulating double precision when adding floats.
vec3 quick_two_sum(vec3 a, vec3 b, out vec3 out_p) {
	vec3 s = a + b;
	out_p = b - (s - a);
	return s;
}

vec3 two_sum(vec3 a, vec3 b, out vec3 out_p) {
	vec3 s = a + b;
	vec3 v = s - a;
	out_p = (a - (s - v)) + (b - v);
	return s;
}

vec3 double_add_vec3(vec3 base_a, vec3 prec_a, vec3 base_b, vec3 prec_b, out vec3 out_precision) {
	vec3 s, t, se, te;
	s = two_sum(base_a, base_b, se);
	t = two_sum(prec_a, prec_b, te);
	se += t;
	s = quick_two_sum(s, se, se);
	se += te;
	s = quick_two_sum(s, se, out_precision);
	return s;
}
#endif

uint multimesh_stride() {
	uint stride = sc_multimesh_format_2d() ? 2 : 3;
	stride += sc_multimesh_has_color() ? 1 : 0;
	stride += sc_multimesh_has_custom_data() ? 1 : 0;
	return stride;
}

void vertex_shader(vec3 vertex_input,
#ifdef NORMAL_USED
		in vec3 normal_input,
#endif
#ifdef TANGENT_USED
		in vec3 tangent_input,
		in vec3 binormal_input,
#endif
		in uint instance_index, in uint multimesh_offset, in SceneData scene_data, in mat3x4 in_model_matrix,
#ifdef USE_DOUBLE_PRECISION
		in vec3 model_precision,
#endif
		out vec4 screen_pos) {
	vec4 instance_custom = vec4(0.0);
#if defined(COLOR_USED)
	color_interp = color_attrib;
#endif

	mat4 inv_view_matrix = transpose(mat4(scene_data.inv_view_matrix[0],
			scene_data.inv_view_matrix[1],
			scene_data.inv_view_matrix[2],
			vec4(0.0, 0.0, 0.0, 1.0)));

	mat4 model_matrix = transpose(mat4(in_model_matrix[0],
			in_model_matrix[1],
			in_model_matrix[2],
			vec4(0.0, 0.0, 0.0, 1.0)));

#ifdef USE_DOUBLE_PRECISION
	vec3 view_precision = scene_data.inv_view_precision.xyz;
#endif

	mat3 model_normal_matrix;
	if (bool(instances.data[instance_index].flags & INSTANCE_FLAGS_NON_UNIFORM_SCALE)) {
		model_normal_matrix = transpose(inverse(mat3(model_matrix)));
	} else {
		model_normal_matrix = mat3(model_matrix);
	}

	mat4 matrix;
	mat4 read_model_matrix = model_matrix;

	if (sc_multimesh()) {
		//multimesh, instances are for it

#ifdef USE_PARTICLE_TRAILS
		uint trail_size = (instances.data[instance_index].flags >> INSTANCE_FLAGS_PARTICLE_TRAIL_SHIFT) & INSTANCE_FLAGS_PARTICLE_TRAIL_MASK;
		uint stride = 3 + 1 + 1; //particles always uses this format

		uint offset = trail_size * stride * INSTANCE_INDEX;

#ifdef COLOR_USED
		vec4 pcolor;
#endif
		{
			uint boffset = offset + bone_attrib.x * stride;
			matrix = mat4(transforms.data[boffset + 0], transforms.data[boffset + 1], transforms.data[boffset + 2], vec4(0.0, 0.0, 0.0, 1.0)) * weight_attrib.x;
#ifdef COLOR_USED
			pcolor = transforms.data[boffset + 3] * weight_attrib.x;
#endif
		}
		if (weight_attrib.y > 0.001) {
			uint boffset = offset + bone_attrib.y * stride;
			matrix += mat4(transforms.data[boffset + 0], transforms.data[boffset + 1], transforms.data[boffset + 2], vec4(0.0, 0.0, 0.0, 1.0)) * weight_attrib.y;
#ifdef COLOR_USED
			pcolor += transforms.data[boffset + 3] * weight_attrib.y;
#endif
		}
		if (weight_attrib.z > 0.001) {
			uint boffset = offset + bone_attrib.z * stride;
			matrix += mat4(transforms.data[boffset + 0], transforms.data[boffset + 1], transforms.data[boffset + 2], vec4(0.0, 0.0, 0.0, 1.0)) * weight_attrib.z;
#ifdef COLOR_USED
			pcolor += transforms.data[boffset + 3] * weight_attrib.z;
#endif
		}
		if (weight_attrib.w > 0.001) {
			uint boffset = offset + bone_attrib.w * stride;
			matrix += mat4(transforms.data[boffset + 0], transforms.data[boffset + 1], transforms.data[boffset + 2], vec4(0.0, 0.0, 0.0, 1.0)) * weight_attrib.w;
#ifdef COLOR_USED
			pcolor += transforms.data[boffset + 3] * weight_attrib.w;
#endif
		}

		instance_custom = transforms.data[offset + 4];

#ifdef COLOR_USED
		color_interp *= pcolor;
#endif

#else
		uint stride = multimesh_stride();
		uint offset = stride * (INSTANCE_INDEX + multimesh_offset);

		if (sc_multimesh_format_2d()) {
			matrix = mat4(transforms.data[offset + 0], transforms.data[offset + 1], vec4(0.0, 0.0, 1.0, 0.0), vec4(0.0, 0.0, 0.0, 1.0));
			offset += 2;
		} else {
			matrix = mat4(transforms.data[offset + 0], transforms.data[offset + 1], transforms.data[offset + 2], vec4(0.0, 0.0, 0.0, 1.0));
			offset += 3;
		}

		if (sc_multimesh_has_color()) {
#ifdef COLOR_USED
			color_interp *= transforms.data[offset];
#endif
			offset += 1;
		}

		if (sc_multimesh_has_custom_data()) {
			instance_custom = transforms.data[offset];
		}

#endif
		//transpose
		matrix = transpose(matrix);
#if !defined(USE_DOUBLE_PRECISION) || defined(SKIP_TRANSFORM_USED) || defined(VERTEX_WORLD_COORDS_USED) || defined(MODEL_MATRIX_USED)
		// Normally we can bake the multimesh transform into the model matrix, but when using double precision
		// we avoid baking it in so we can emulate high precision.
		read_model_matrix = model_matrix * matrix;
#if !defined(USE_DOUBLE_PRECISION) || defined(SKIP_TRANSFORM_USED) || defined(VERTEX_WORLD_COORDS_USED)
		model_matrix = read_model_matrix;
#endif // !defined(USE_DOUBLE_PRECISION) || defined(SKIP_TRANSFORM_USED) || defined(VERTEX_WORLD_COORDS_USED)
#endif // !defined(USE_DOUBLE_PRECISION) || defined(SKIP_TRANSFORM_USED) || defined(VERTEX_WORLD_COORDS_USED) || defined(MODEL_MATRIX_USED)
		model_normal_matrix = model_normal_matrix * mat3(matrix);
	}

	vec3 vertex = vertex_input;
#ifdef NORMAL_USED
	vec3 normal_highp = normal_input;
#endif

#ifdef TANGENT_USED
	vec3 tangent = tangent_input;
	vec3 binormal = binormal_input;
#endif

#ifdef UV_USED
	uv_interp = uv_attrib;
#endif

#if defined(UV2_USED) || defined(USE_LIGHTMAP)
	uv2_interp = uv2_attrib;
#endif

	vec4 uv_scale = instances.data[instance_index].uv_scale;

	if (uv_scale != vec4(0.0)) { // Compression enabled
#ifdef UV_USED
		uv_interp = (uv_interp - 0.5) * uv_scale.xy;
#endif
#if defined(UV2_USED) || defined(USE_LIGHTMAP)
		uv2_interp = (uv2_interp - 0.5) * uv_scale.zw;
#endif
	}

#ifdef OVERRIDE_POSITION
	vec4 position = vec4(1.0);
#endif

#ifdef USE_MULTIVIEW
	mat4 combined_projection = scene_data.projection_matrix;
	mat4 projection_matrix = scene_data.projection_matrix_view[ViewIndex];
	mat4 inv_projection_matrix = scene_data.inv_projection_matrix_view[ViewIndex];
	vec3 eye_offset = scene_data.eye_offset[ViewIndex].xyz;
#else
	mat4 projection_matrix = scene_data.projection_matrix;
	mat4 inv_projection_matrix = scene_data.inv_projection_matrix;
	vec3 eye_offset = vec3(0.0, 0.0, 0.0);
#endif //USE_MULTIVIEW

//using world coordinates
#if !defined(SKIP_TRANSFORM_USED) && defined(VERTEX_WORLD_COORDS_USED)

	vertex = (model_matrix * vec4(vertex, 1.0)).xyz;

#ifdef NORMAL_USED
	// For correct non-uniform scale handling, normal has to be transformed by normal matrix, but tangent vectors need to use model matrix as is
	normal_highp = model_normal_matrix * normal_highp;
#endif

#ifdef TANGENT_USED
	// For non-uniform scale, this produces non-orthogonal TBNs; ideally binormal should be reconstructed in fragment shader with cross
	tangent = mat3(model_matrix) * tangent;
	binormal = mat3(model_matrix) * binormal;
#endif
#endif

#ifdef Z_CLIP_SCALE_USED
	float z_clip_scale = 1.0;
#endif

	float roughness_highp = 1.0;

	mat4 read_view_matrix = transpose(mat4(scene_data.view_matrix[0],
			scene_data.view_matrix[1],
			scene_data.view_matrix[2],
			vec4(0.0, 0.0, 0.0, 1.0)));

#ifdef USE_DOUBLE_PRECISION
	mat4 modelview = read_view_matrix * model_matrix;

	// We separate the basis from the origin because the basis is fine with single point precision.
	// Then we combine the translations from the model matrix and the view matrix using emulated doubles.
	// We add the result to the vertex and ignore the final lost precision.
	vec3 model_origin = model_matrix[3].xyz;
	if (sc_multimesh()) {
		modelview = modelview * matrix;

		vec3 instance_origin = mat3(model_matrix) * matrix[3].xyz;
		model_origin = double_add_vec3(model_origin, model_precision, instance_origin, vec3(0.0), model_precision);
	}

	// Overwrite the translation part of modelview with improved precision.
	vec3 temp_precision; // Will be ignored.
	modelview[3].xyz = double_add_vec3(model_origin, model_precision, inv_view_matrix[3].xyz, view_precision, temp_precision);
	modelview[3].xyz = mat3(read_view_matrix) * modelview[3].xyz;
#else
	mat4 modelview = read_view_matrix * model_matrix;
#endif
	mat3 modelview_normal = mat3(read_view_matrix) * model_normal_matrix;
	vec2 read_viewport_size = scene_data.viewport_size;

#ifdef POINT_SIZE_USED
	float point_size = 1.0;
#endif

	{
#CODE : VERTEX
	}

	float roughness = roughness_highp;
#ifdef NORMAL_USED
	vec3 normal = normal_highp;
#endif

// using local coordinates (default)
#if !defined(SKIP_TRANSFORM_USED) && !defined(VERTEX_WORLD_COORDS_USED)

	vertex = (modelview * vec4(vertex, 1.0)).xyz;

#ifdef NORMAL_USED
	// For correct non-uniform scale handling, normal has to be transformed by normal matrix, but tangent vectors need to use model matrix as is
	normal = modelview_normal * normal;
#endif

#ifdef TANGENT_USED
	// For non-uniform scale, this produces non-orthogonal TBNs; ideally binormal should be reconstructed in fragment shader with cross
	tangent = mat3(modelview) * tangent;
	binormal = mat3(modelview) * binormal;
#endif
#endif // !defined(SKIP_TRANSFORM_USED) && !defined(VERTEX_WORLD_COORDS_USED)

//using world coordinates
#if !defined(SKIP_TRANSFORM_USED) && defined(VERTEX_WORLD_COORDS_USED)

	vertex = (read_view_matrix * vec4(vertex, 1.0)).xyz;
#ifdef NORMAL_USED
	normal = (read_view_matrix * vec4(normal, 0.0)).xyz;
#endif

#ifdef TANGENT_USED
	binormal = (read_view_matrix * vec4(binormal, 0.0)).xyz;
	tangent = (read_view_matrix * vec4(tangent, 0.0)).xyz;
#endif
#endif

	vertex_interp = vertex;

	// Normalize TBN vectors to account for model/normal transforms that may have scale
#ifdef NORMAL_USED
	normal_interp = normalize(normal);
#endif

#ifdef TANGENT_USED
	tangent_interp = normalize(tangent);
	binormal_interp = normalize(binormal);
#endif

#ifdef MODE_RENDER_DEPTH

#ifdef MODE_DUAL_PARABOLOID

	vertex_interp.z *= scene_data.dual_paraboloid_side;

	dp_clip = vertex_interp.z; //this attempts to avoid noise caused by objects sent to the other parabolloid side due to bias
#ifdef DUAL_PARABOLOID_EXACT_DISTANCES
	dp_position_clip.xyz = vertex_interp;
#endif

	//for dual paraboloid shadow mapping, this is the fastest but least correct way, as it curves straight edges

	vec3 vtx = vertex_interp;
	float distance = length(vtx);
	vtx = normalize(vtx);
	vtx.xy /= 1.0 - vtx.z;
	vtx.z = (distance / scene_data.z_far);
	vtx.z = vtx.z * 2.0 - 1.0;
	vertex_interp = vtx;

#endif

#endif //MODE_RENDER_DEPTH

#ifdef OVERRIDE_POSITION
	gl_Position = position;
#else
	gl_Position = projection_matrix * vec4(vertex_interp, 1.0);
#endif

#ifdef USE_MULTIVIEW
	combined_projected = combined_projection * vec4(vertex_interp, 1.0);
#endif

#ifdef MOTION_VECTORS
	screen_pos = gl_Position;
#endif

#if !defined(MODE_RENDER_DEPTH) && !defined(MODE_UNSHADED) && defined(USE_VERTEX_LIGHTING)
	diffuse_light_interp = vec4(0.0);
	specular_light_interp = vec4(0.0);

#ifdef USE_MULTIVIEW
	vec3 view = scene_view_vector(projection_matrix, vertex_interp, eye_offset);
	vec2 clip_pos = clamp((combined_projected.xy / combined_projected.w) * 0.5 + 0.5, 0.0, 1.0);
#else
	vec3 view = scene_view_vector(projection_matrix, vertex_interp, vec3(0.0));
	vec2 clip_pos = clamp((gl_Position.xy / gl_Position.w) * 0.5 + 0.5, 0.0, 1.0);
#endif

	uvec2 screen_size = uvec2(1.0 / scene_data.screen_pixel_size);
	uvec2 screen_pixel = clamp(uvec2(clip_pos * vec2(screen_size)), uvec2(0), screen_size - uvec2(1));
	uvec2 cluster_pos = screen_pixel >> implementation_data.cluster_shift;
	uint cluster_offset = (implementation_data.cluster_width * cluster_pos.y + cluster_pos.x) * (implementation_data.max_cluster_element_count_div_32 + 32);
	uint cluster_z = uint(clamp((-vertex_interp.z / scene_data.z_far) * 32.0, 0.0, 31.0));

	{ //omni lights

		uint cluster_omni_offset = cluster_offset;

		uint item_min;
		uint item_max;
		uint item_from;
		uint item_to;

		cluster_get_item_range(cluster_omni_offset + implementation_data.max_cluster_element_count_div_32 + cluster_z, item_min, item_max, item_from, item_to);

		for (uint i = item_from; i < item_to; i++) {
			uint mask = cluster_buffer.data[cluster_omni_offset + i];
			mask &= cluster_get_range_clip_mask(i, item_min, item_max);
			uint merged_mask = mask;

			while (merged_mask != 0) {
				uint bit = findMSB(merged_mask);
				merged_mask &= ~(1u << bit);
				uint light_index = 32 * i + bit;

				if (!bool(omni_lights.data[light_index].mask & instances.data[instance_index].layer_mask)) {
					continue; //not masked
				}

				if (omni_lights.data[light_index].bake_mode == LIGHT_BAKE_STATIC && bool(instances.data[instance_index].flags & INSTANCE_FLAGS_USE_LIGHTMAP)) {
					continue; // Statically baked light and object uses lightmap, skip
				}

				light_process_omni_vertex(light_index, vertex, view, normal, roughness,
						diffuse_light_interp.rgb, specular_light_interp.rgb);
			}
		}
	}

	{ //spot lights
		uint cluster_spot_offset = cluster_offset + implementation_data.cluster_type_size;

		uint item_min;
		uint item_max;
		uint item_from;
		uint item_to;

		cluster_get_item_range(cluster_spot_offset + implementation_data.max_cluster_element_count_div_32 + cluster_z, item_min, item_max, item_from, item_to);

		for (uint i = item_from; i < item_to; i++) {
			uint mask = cluster_buffer.data[cluster_spot_offset + i];
			mask &= cluster_get_range_clip_mask(i, item_min, item_max);
			uint merged_mask = mask;

			while (merged_mask != 0) {
				uint bit = findMSB(merged_mask);
				merged_mask &= ~(1u << bit);

				uint light_index = 32 * i + bit;

				if (!bool(spot_lights.data[light_index].mask & instances.data[instance_index].layer_mask)) {
					continue; //not masked
				}

				if (spot_lights.data[light_index].bake_mode == LIGHT_BAKE_STATIC && bool(instances.data[instance_index].flags & INSTANCE_FLAGS_USE_LIGHTMAP)) {
					continue; // Statically baked light and object uses lightmap, skip
				}

				light_process_spot_vertex(light_index, vertex, view, normal, roughness,
						diffuse_light_interp.rgb, specular_light_interp.rgb);
			}
		}
	}

	{ // Directional light.

		// We process the first directional light separately as it may have shadows.
		vec3 directional_diffuse = vec3(0.0);
		vec3 directional_specular = vec3(0.0);

		for (uint i = 0; i < scene_data.directional_light_count; i++) {
			if (!bool(directional_lights.data[i].mask & instances.data[instance_index].layer_mask)) {
				continue; // Not masked, skip.
			}

			if (directional_lights.data[i].bake_mode == LIGHT_BAKE_STATIC && bool(instances.data[instance_index].flags & INSTANCE_FLAGS_USE_LIGHTMAP)) {
				continue; // Statically baked light and object uses lightmap, skip.
			}
			if (i == 0) {
				light_compute_vertex(normal, directional_lights.data[0].direction, view,
						directional_lights.data[0].color * directional_lights.data[0].energy,
						true, roughness,
						directional_diffuse,
						directional_specular);
			} else {
				light_compute_vertex(normal, directional_lights.data[i].direction, view,
						directional_lights.data[i].color * directional_lights.data[i].energy,
						true, roughness,
						diffuse_light_interp.rgb,
						specular_light_interp.rgb);
			}
		}

		// Calculate the contribution from the shadowed light so we can scale the shadows accordingly.
		float diff_avg = dot(diffuse_light_interp.rgb, vec3(0.33333));
		float diff_dir_avg = dot(directional_diffuse, vec3(0.33333));
		if (diff_avg > 0.0) {
			diffuse_light_interp.a = diff_dir_avg / (diff_avg + diff_dir_avg);
		} else {
			diffuse_light_interp.a = 1.0;
		}

		diffuse_light_interp.rgb += directional_diffuse;

		float spec_avg = dot(specular_light_interp.rgb, vec3(0.33333));
		float spec_dir_avg = dot(directional_specular, vec3(0.33333));
		if (spec_avg > 0.0) {
			specular_light_interp.a = spec_dir_avg / (spec_avg + spec_dir_avg);
		} else {
			specular_light_interp.a = 1.0;
		}

		specular_light_interp.rgb += directional_specular;
	}

#endif //!defined(MODE_RENDER_DEPTH) && !defined(MODE_UNSHADED) && defined(USE_VERTEX_LIGHTING)

#ifdef MODE_RENDER_DEPTH
	if (bool(scene_data.flags & SCENE_DATA_FLAGS_USE_PANCAKE_SHADOWS)) {
		if (gl_Position.z >= 0.9999) {
			gl_Position.z = 0.9999;
		}
	}
#endif
#ifdef MODE_RENDER_MATERIAL
	if (bool(scene_data.flags & SCENE_DATA_FLAGS_USE_UV2_MATERIAL)) {
		vec2 uv_dest_attrib;
		if (uv_scale != vec4(0.0)) {
			uv_dest_attrib = (uv2_attrib.xy - 0.5) * uv_scale.zw;
		} else {
			uv_dest_attrib = uv2_attrib.xy;
		}

		vec2 uv_offset = unpackHalf2x16(draw_call.uv_offset);
		gl_Position.xy = (uv_dest_attrib + uv_offset) * 2.0 - 1.0;
		gl_Position.z = 0.00001;
		gl_Position.w = 1.0;
	}
#endif

#ifdef Z_CLIP_SCALE_USED
	if (!bool(scene_data.flags & SCENE_DATA_FLAGS_IN_SHADOW_PASS)) {
		gl_Position.z = mix(gl_Position.w, gl_Position.z, z_clip_scale);
	}
#endif

#ifdef POINT_SIZE_USED
	if (sc_emulate_point_size) {
		vec2 point_coords[6] = vec2[](
				vec2(0, 1),
				vec2(0, 0),
				vec2(1, 1),
				vec2(0, 0),
				vec2(1, 0),
				vec2(1, 1));

		vec2 point_coord = point_coords[gl_VertexIndex % 6];
		gl_Position.xy += (point_coord * 2.0 - 1.0) * (point_size / scene_data.viewport_size) * gl_Position.w;

#ifdef POINT_COORD_USED
		point_coord_interp = point_coord;
#endif
	} else {
		gl_PointSize = point_size;
	}
#endif
}

void _unpack_vertex_attributes(vec4 p_vertex_in, vec3 p_compressed_aabb_position, vec3 p_compressed_aabb_size,
#if defined(NORMAL_USED) || defined(TANGENT_USED)
		vec4 p_normal_in,
#ifdef NORMAL_USED
		out vec3 r_normal,
#endif
		out vec3 r_tangent,
		out vec3 r_binormal,
#endif
		out vec3 r_vertex) {

	r_vertex = p_vertex_in.xyz * p_compressed_aabb_size + p_compressed_aabb_position;
#ifdef NORMAL_USED
	r_normal = oct_to_vec3(p_normal_in.xy * 2.0 - 1.0);
#endif

#if defined(NORMAL_USED) || defined(TANGENT_USED)

	float binormal_sign;

	// This works because the oct value (0, 1) maps onto (0, 0, -1) which encodes to (1, 1).
	// Accordingly, if p_normal_in.z contains octahedral values, it won't equal (0, 1).
	if (p_normal_in.z > 0.0 || p_normal_in.w < 1.0) {
		// Uncompressed format.
		vec2 signed_tangent_attrib = p_normal_in.zw * 2.0 - 1.0;
		r_tangent = oct_to_vec3(vec2(signed_tangent_attrib.x, abs(signed_tangent_attrib.y) * 2.0 - 1.0));
		binormal_sign = sign(signed_tangent_attrib.y);
		r_binormal = normalize(cross(r_normal, r_tangent) * binormal_sign);
	} else {
		// Compressed format.
		float angle = p_vertex_in.w;
		binormal_sign = angle > 0.5 ? 1.0 : -1.0; // 0.5 does not exist in UNORM16, so values are either greater or smaller.
		angle = abs(angle * 2.0 - 1.0) * M_PI; // 0.5 is basically zero, allowing to encode both signs reliably.
		vec3 axis = r_normal;
		axis_angle_to_tbn(axis, angle, r_tangent, r_binormal, r_normal);
		r_binormal *= binormal_sign;
	}
#endif
}

void main() {
	uint instance_index = draw_call.instance_index;
	if (!sc_multimesh()) {
		instance_index += INSTANCE_INDEX;
	}

	instance_index_interp = instance_index;

#ifdef MOTION_VECTORS
	// Previous vertex.
	vec3 prev_vertex;
#ifdef NORMAL_USED
	vec3 prev_normal;
#endif
#if defined(NORMAL_USED) || defined(TANGENT_USED)
	vec3 prev_tangent;
	vec3 prev_binormal;
#endif

	_unpack_vertex_attributes(
			previous_vertex_attrib,
			instances.data[instance_index].compressed_aabb_position_pad.xyz,
			instances.data[instance_index].compressed_aabb_size_pad.xyz,

#if defined(NORMAL_USED) || defined(TANGENT_USED)
			previous_normal_attrib,
#ifdef NORMAL_USED
			prev_normal,
#endif
			prev_tangent,
			prev_binormal,
#endif
			prev_vertex);

	global_time = scene_data_block.prev_data.time;
	vertex_shader(prev_vertex,
#ifdef NORMAL_USED
			prev_normal,
#endif
#ifdef TANGENT_USED
			prev_tangent,
			prev_binormal,
#endif
			instance_index, draw_call.multimesh_motion_vectors_previous_offset, scene_data_block.prev_data, instances.data[instance_index].prev_transform,
#ifdef USE_DOUBLE_PRECISION
			instances.data[instance_index].prev_model_precision.xyz,
#endif
			prev_screen_position);
#else
	// Unused output.
	vec4 screen_position;
#endif

	vec3 vertex;
#ifdef NORMAL_USED
	vec3 normal;
#endif
#if defined(NORMAL_USED) || defined(TANGENT_USED)
	vec3 tangent;
	vec3 binormal;
#endif

	_unpack_vertex_attributes(
			vertex_angle_attrib,
			instances.data[instance_index].compressed_aabb_position_pad.xyz,
			instances.data[instance_index].compressed_aabb_size_pad.xyz,
#if defined(NORMAL_USED) || defined(TANGENT_USED)
			axis_tangent_attrib,
#ifdef NORMAL_USED
			normal,
#endif
			tangent,
			binormal,
#endif
			vertex);

	// Current vertex.
	global_time = scene_data_block.data.time;
	vertex_shader(vertex,
#ifdef NORMAL_USED
			normal,
#endif
#ifdef TANGENT_USED
			tangent,
			binormal,
#endif
			instance_index, draw_call.multimesh_motion_vectors_current_offset, scene_data_block.data, instances.data[instance_index].transform,
#ifdef USE_DOUBLE_PRECISION
			instances.data[instance_index].model_precision.xyz,
#endif

			screen_position);
}

#[fragment]

#version 450

#VERSION_DEFINES

#define SHADER_IS_SRGB false
#define SHADER_SPACE_FAR 0.0

#ifdef USE_MULTIVIEW
#define OUTPUT_IS_MULTIVIEW true
#else
#define OUTPUT_IS_MULTIVIEW false
#endif

/* Include half precision types. */
#include "../half_inc.glsl"
#include "scene_forward_clustered_inc.glsl"

/* Varyings */

#if defined(TEXTURE_STREAMING) && !defined(MODE_RENDER_DEPTH) && (defined(UV_USED) || defined(STREAMING_LOD_USED))
// Since material feedback writes to a ssbo buffer, early fragment tests likely get disabled by the
// driver so unless we want really bad performance, we need to force enable it again.
//
// To Early-Z, or Not To Early-Z
//  - https://therealmjp.github.io/posts/to-earlyz-or-not-to-earlyz/#uavsstorage-texturesstorage-buffers
#if defined(ALPHA_SCISSOR_USED) || defined(ALPHA_HASH_USED) || defined(ENABLE_CLIP_ALPHA) || defined(UBERSHADER) || defined(DISCARD_USED)
#define TEXTURE_STREAMING_MAY_DISCARD
#endif

#if defined(DEPTH_TEST_DISABLED_USED) || defined(DEPTH_DRAW_NEVER_USED) || (defined(TEXTURE_STREAMING_DEPTH_PREPASS) && !defined(DEPTH_DRAW_ALWAYS_USED))
#define TEXTURE_STREAMING_NO_DEPTH_WRITE
#endif

#if !defined(DEPTH_USED) && (!defined(TEXTURE_STREAMING_MAY_DISCARD) || (defined(TEXTURE_STREAMING_NO_DEPTH_WRITE) && !defined(STENCIL_WRITE_USED)))
layout(early_fragment_tests) in;
#endif
#endif // TEXTURE_STREAMING

layout(location = 0) in vec3 vertex_interp;

#ifdef NORMAL_USED
layout(location = 1) in vec3 normal_interp;
#endif

#if defined(COLOR_USED)
layout(location = 2) in vec4 color_interp;
#endif

#ifdef UV_USED
layout(location = 3) in vec2 uv_interp;
#endif

#include "../scene_forward_streaming_inc.glsl"

#ifdef STREAMING_LOD_USED
float streaming_lod = 32.0; // Defaults to value past the coursest quality.
#endif

#if defined(UV2_USED) || defined(USE_LIGHTMAP)
layout(location = 4) in vec2 uv2_interp;
#endif

#ifdef TANGENT_USED
layout(location = 5) in vec3 tangent_interp;
layout(location = 6) in vec3 binormal_interp;
#endif

#ifdef MOTION_VECTORS
layout(location = 7) in vec4 screen_position;
layout(location = 8) in vec4 prev_screen_position;
#endif

// The vertex shader's depth is the distance at the vertices, and linear between them. The true distance is not: inside
// a large triangle it is shorter, so the map holds the surface farther from the light than it is, which cuts 1.5 mm off
// the thickness light through thin parts reads behind an 8 cm box. With DUAL_PARABOLOID_EXACT_DISTANCES (the project
// setting rendering/lights_and_shadows/positional_shadow/exact_paraboloid_distances) each fragment writes its ray's own
// distance, unless the material places the vertex or writes the depth itself. A define, not a branch: a shader that can
// write the depth loses early depth rejection even when it does not.
#if defined(MODE_DUAL_PARABOLOID) && defined(DUAL_PARABOLOID_EXACT_DISTANCES) && !defined(DEPTH_USED) && !defined(OVERRIDE_POSITION)
#define DUAL_PARABOLOID_DEPTH
#endif

#ifdef MODE_DUAL_PARABOLOID

#ifdef DUAL_PARABOLOID_EXACT_DISTANCES
layout(location = 9) in vec4 dp_position_clip;
#define dp_clip dp_position_clip.w
#else
layout(location = 9) in float dp_clip;
#endif

#endif

layout(location = 10) in flat uint instance_index_interp;

#ifdef USE_LIGHTMAP
#include "../bicubic_filter_inc.glsl"
#endif //USE_LIGHTMAP

#ifdef USE_MULTIVIEW
#extension GL_EXT_multiview : enable
#define ViewIndex gl_ViewIndex
vec3 multiview_uv(vec2 uv) {
	return vec3(uv, ViewIndex);
}
ivec3 multiview_uv(ivec2 uv) {
	return ivec3(uv, int(ViewIndex));
}
layout(location = 11) in vec4 combined_projected;
#else // USE_MULTIVIEW
#define ViewIndex 0
vec2 multiview_uv(vec2 uv) {
	return uv;
}
ivec2 multiview_uv(ivec2 uv) {
	return uv;
}
#endif // !USE_MULTIVIEW
#if !defined(MODE_RENDER_DEPTH) && !defined(MODE_UNSHADED) && defined(USE_VERTEX_LIGHTING)
layout(location = 12) in vec4 diffuse_light_interp;
layout(location = 13) in vec4 specular_light_interp;
#endif

#if defined(POINT_SIZE_USED) && defined(POINT_COORD_USED)
layout(location = 14) in vec2 point_coord_interp;
#endif

//defines to keep compatibility with vertex

#ifdef USE_MULTIVIEW
#define projection_matrix scene_data.projection_matrix_view[ViewIndex]
#define inv_projection_matrix scene_data.inv_projection_matrix_view[ViewIndex]
#else
#define projection_matrix scene_data.projection_matrix
#define inv_projection_matrix scene_data.inv_projection_matrix
#endif

#define global_time scene_data_block.data.time

#if defined(ENABLE_SSS) && defined(ENABLE_TRANSMITTANCE)
//both required for transmittance to be enabled
#define LIGHT_TRANSMITTANCE_USED
#endif

#ifdef MATERIAL_UNIFORMS_USED
/* clang-format off */
layout(set = MATERIAL_UNIFORM_SET, binding = 0, std140) uniform MaterialUniforms {
#MATERIAL_UNIFORMS
} material;
/* clang-format on */
#endif

#GLOBALS

#ifdef MODE_RENDER_DEPTH

#ifdef MODE_RENDER_MATERIAL

layout(location = 0) out vec4 albedo_output_buffer;
layout(location = 1) out vec4 normal_output_buffer;
layout(location = 2) out vec4 orm_output_buffer;
layout(location = 3) out vec4 emission_output_buffer;
layout(location = 4) out float depth_output_buffer;

#endif // MODE_RENDER_MATERIAL

#ifdef MODE_RENDER_NORMAL_ROUGHNESS
layout(location = 0) out vec4 normal_roughness_output_buffer;

#ifdef MODE_RENDER_VOXEL_GI
layout(location = 1) out uvec2 voxel_gi_buffer;
#endif

#ifdef MODE_RENDER_RR_GUIDE
// The guide buffers DLSS Ray Reconstruction wants besides the normal and roughness (native Vulkan only).
layout(location = 1) out vec4 rr_diffuse_albedo_buffer;
layout(location = 2) out vec4 rr_specular_albedo_buffer;
#endif

#endif //MODE_RENDER_NORMAL

#if defined(NEEDS_DUMMY_COLOR_ATTACHMENT) && !defined(MODE_RENDER_MATERIAL) && !defined(MODE_RENDER_NORMAL_ROUGHNESS)
// SHADER_VERSION_DEPTH_PASS_WITH_SDF on a backend lacking
// SUPPORTS_FRAGMENT_SHADER_WITH_ONLY_SIDE_EFFECTS (see
// scene_shader_forward_clustered.cpp's constructor and _create_pipeline(),
// and RenderForwardClustered::_render_sdfgi()): this mode otherwise declares
// no color output at all (writes exclusively via the imageStore/
// imageAtomicOr side effects below), which needs a real attachment on such
// backends. Never read; exists purely to satisfy the "one real attachment"
// requirement. webgpu_notes/TASKS.md Task 9.5 Round 26.
layout(location = 0) out vec4 dummy_color_attachment;
#endif

#else // RENDER DEPTH

#ifdef MODE_SEPARATE_SPECULAR

layout(location = 0) out vec4 diffuse_buffer; //diffuse (rgb) and roughness
layout(location = 1) out vec4 specular_buffer; //specular and SSS (subsurface scatter)
#ifdef SSS_MODE_WORLD_RADIUS
// The base colour, so the scattering pass can blur the light without it. Ignored when the framebuffer has no attachment here.
layout(location = 3) out vec4 sss_albedo_buffer;
#endif
#else

layout(location = 0) out vec4 frag_color;
#endif // MODE_SEPARATE_SPECULAR

#endif // RENDER DEPTH

#ifdef MOTION_VECTORS
layout(location = 2) out vec2 motion_vector;
#endif

#include "../scene_forward_aa_inc.glsl"

#if !defined(MODE_RENDER_DEPTH) && !defined(MODE_UNSHADED)

// Default to SPECULAR_SCHLICK_GGX.
#if !defined(SPECULAR_DISABLED) && !defined(SPECULAR_SCHLICK_GGX) && !defined(SPECULAR_TOON)
#define SPECULAR_SCHLICK_GGX
#endif

#include "../scene_forward_gi_inc.glsl"
#include "../scene_forward_lights_inc.glsl"

#if defined(SHADOW_CLIPMAP_ENABLED) && !defined(SHADOWS_DISABLED)
// Not with shadows_disabled: quick_hash() and every caller are left out then.
// One bilinear shadow comparison against a level's torus: the 2x2 texels around the point, each compared the way the
// cascades' sampler does (the point nearer to the light than what the map holds is lit), weighted like a bilinear fetch.
// p_gradient is how the reference depth changes per texel across the receiver's own plane: each of the four texels is
// compared at the depth the receiver has over that texel (receiver plane depth bias, Isidoro, "Shadow Mapping:
// GPU-based Tips and Techniques", GDC 2006), so a surface never shadows itself however wide the filter or low the sun.
// p_floor under p_ref allows for the slope of what casts, down to p_floor (shadow_trace_reference()); over p_ref, as
// the callers that are not a trace pass it (1.0), it does nothing.
float shadow_clipmap_tap(vec4 p_place, vec2 p_uv, float p_floor, float p_ref, vec2 p_gradient, float p_array_resolution) {
	float resolution = p_place.z;
	bool shared_layer = resolution < p_array_resolution;
	// A level that shares its layer is a torus inside its quadrant: wrapped by hand, and the 2x2 gather is kept inside
	// (at the torus seam that is a texel off).
	vec2 texel = (shared_layer ? fract(p_uv) : p_uv) * resolution - 0.5;
	vec2 f = fract(texel);
	vec2 corner = floor(texel) + 1.0;
	if (shared_layer) {
		corner = clamp(corner, vec2(1.0), vec2(resolution - 1.0)) + vec2(mod(p_place.w, 2.0), floor(p_place.w * 0.5)) * resolution;
	}
	corner /= p_array_resolution;
	vec4 d = textureGather(sampler2DArray(shadow_clipmap_depth_texture, SAMPLER_NEAREST_REPEAT), vec3(corner, p_place.x), 0);
	if (p_place.y >= 0.0) {
		// The moving casters of the level: whichever is nearer to the light, the cached or the moving one, shadows.
		d = max(d, textureGather(sampler2DArray(shadow_clipmap_depth_texture, SAMPLER_NEAREST_REPEAT), vec3(corner, p_place.y), 0));
	}
	vec4 rise = p_gradient.x * (vec4(0.0, 1.0, 1.0, 0.0) - f.x) + p_gradient.y * (vec4(1.0, 1.0, 0.0, 0.0) - f.y);
	vec4 ref = p_ref + rise;
	if (p_floor < p_ref) {
		// A trace's look at a caster p_ref up. The receiver's plane (at p_floor) still keeps the receiver from shadowing
		// itself, but where it rises it does not lift the look over what casts, which is not part of that plane: seen at
		// a slant it would rise by more than the whole way up to a thin caster.
		ref = max(p_floor + rise, shadow_trace_reference(d, p_floor, p_ref) + min(rise, vec4(0.0)));
	}
	vec4 lit = vec4(greaterThan(ref, d)); // x: (0,1), y: (1,1), z: (1,0), w: (0,0).
	return mix(mix(lit.w, lit.z, f.x), mix(lit.x, lit.y, f.x), f.y);
}

// Contact hardening for the clipmap (the sun has an angular size): the trace of scene_forward_lights_inc.glsl, on
// light space positions, since a ray's samples may land in different levels.

// The finest level from p_level on that holds a light space position (camera relative), or -1.
int shadow_clipmap_level_at(uint p_level, vec2 p_q) {
	uint count = uint(shadow_clipmap.header.x);
	for (uint l = p_level; l < count; l++) {
		vec2 rel = p_q - shadow_clipmap.levels[l].window.xy;
		if (max(abs(rel.x), abs(rel.y)) >= shadow_clipmap.levels[l].window.w) {
			continue;
		}
		ivec2 page = (ivec2(shadow_clipmap.levels[l].params.yz) + ivec2((rel * shadow_clipmap.levels[l].window.z + 0.5) * 32.0)) & 31;
		uint row = l * 32u + uint(page.y);
		if (((shadow_clipmap.valid[row >> 2u][row & 3u] >> uint(page.x)) & 1u) != 0u) {
			return int(l);
		}
	}
	return -1;
}

// Light space height (camera relative) of the nearest surface to the light around a position, or a very low one. A
// sample outside the level's window, or on a page not drawn yet, is answered by the next coarser level.
float shadow_clipmap_height(uint p_level, vec2 p_q) {
	int l = shadow_clipmap_level_at(p_level, p_q);
	if (l < 0) {
		return -1e20;
	}
	ShadowClipmapLevel lv = shadow_clipmap.levels[l];
	float resolution = lv.place.z;
	float array_resolution = 1.0 / shadow_clipmap.header.y;
	bool shared_layer = resolution < array_resolution;
	vec2 uv = fract(p_q * lv.window.z + lv.camera.xy);
	vec2 corner = floor((shared_layer ? fract(uv) : uv) * resolution - 0.5) + 1.0;
	if (shared_layer) {
		corner = clamp(corner, vec2(1.0), vec2(resolution - 1.0)) + vec2(mod(lv.place.w, 2.0), floor(lv.place.w * 0.5)) * resolution;
	}
	corner /= array_resolution;
	vec4 d = textureGather(sampler2DArray(shadow_clipmap_depth_texture, SAMPLER_NEAREST_REPEAT), vec3(corner, lv.place.x), 0);
	if (lv.place.y >= 0.0) {
		d = max(d, textureGather(sampler2DArray(shadow_clipmap_depth_texture, SAMPLER_NEAREST_REPEAT), vec3(corner, lv.place.y), 0));
	}
	float nearest = max(max(d.x, d.y), max(d.z, d.w));
	// Reversed depth: 0 is what the clear left.
	return nearest > 0.0 ? lv.camera.z - (1.0 - nearest) / lv.camera.w : -1e20;
}

// Whether the map still holds a surface where the ray is at p_height: 1 lit, 0 shadowed, with the bilinear edge of an
// ordinary shadow lookup (and at p_t near 0 that lookup exactly, receiver plane and all).
float shadow_clipmap_ray_tap(uint p_level, vec2 p_q, float p_receiver, float p_height, vec2 p_slope) {
	int l = shadow_clipmap_level_at(p_level, p_q);
	if (l < 0) {
		return 1.0;
	}
	ShadowClipmapLevel lv = shadow_clipmap.levels[l];
	float ref = 1.0 - clamp((lv.camera.z - p_height) * lv.camera.w, 0.0001, 0.9999);
	float receiver = 1.0 - clamp((lv.camera.z - p_receiver) * lv.camera.w, 0.0001, 0.9999);
	vec2 uv = fract(p_q * lv.window.z + lv.camera.xy);
	return shadow_clipmap_tap(lv.place, uv, receiver, ref, p_slope * (lv.params.x * lv.camera.w), 1.0 / shadow_clipmap.header.y);
}

// p_q is the biased receiver in light space, p_slope its plane's rise towards the light per metre along x and y, and
// p_size the tangent of the sun's angular size (scaled by the light's shadow_blur, as for the cascades). Where two
// levels blend, p_next_q is the receiver biased for the next one and p_blend its share: each ray is traced in one of
// the two, picked in that share, so the band costs no second trace.
// The shortest a ray is cut to, in meters: under a caster a few centimeters up, the search still has to look around.
#define SHADOW_TRACE_LEAST_END 4.0

// p_height is the receiver's height over the camera in the world, p_up how far up in the world a ray climbs per metre of
// t at the least.
float shadow_clipmap_trace(uint p_level, vec3 p_q, vec3 p_next_q, float p_blend, vec2 p_slope, float p_size, float p_height, float p_up) {
	ShadowTrace trace = shadow_trace_setup(sc_directional_soft_shadow_samples(), scene_data_block.data.taa_frame_count);
	float furthest = clamp(SHADOW_TRACE_WIDEST / p_size, 8.0, 200.0);
	// A ray climbs, so it is done once it is over the highest caster: samples far past that find next to nothing, and they
	// are the ones that miss the texture cache. Twice that far, since a sample is a search for a caster's height and the
	// ray is then tested at that height: ending at the top narrows the penumbra of the highest casters. The next level's
	// casters too: its window is twice as wide, so it also covers samples that leave this one's. The finer trace goes on:
	// ending here still narrows the highest casters' penumbra a little.
	if (p_up > 0.05 && !shadow_trace_finer()) {
		uint wider = min(p_level + 1u, uint(shadow_clipmap.header.x) - 1u);
		float top = max(shadow_clipmap.levels[p_level].focus.z, shadow_clipmap.levels[wider].focus.z);
		furthest = clamp((top - p_height) * 2.0 / p_up, SHADOW_TRACE_LEAST_END, furthest);
	}

	// Straight up from the receiver: what touches it, shared by every ray of a level.
	float above = shadow_clipmap_height(p_level, p_q.xy) - p_q.z;
	float next_above = above;
	// Where the rays' shares of the next level start, turned with the rays so that neighbors differ.
	float share = 0.0;
	if (p_blend > 0.0) {
		next_above = shadow_clipmap_height(p_level + 1u, p_next_q.xy) - p_next_q.z;
		share = fract(trace.turn * (0.5 / M_PI) * 7.0);
	}

	float lit = 0.0;
	bool seen = above > 0.0 || (p_blend > 0.0 && next_above > 0.0);
	SPEC_CONSTANT_LOOP_ANNOTATION
	for (uint i = 0u; i < trace.rays; i++) {
		if (i == SHADOW_TRACE_LEAST_RAYS && !seen) {
			return 1.0; // The first rays found nothing over the receiver anywhere along their way.
		}
		vec2 way = shadow_trace_way(trace, i) * p_size;
		bool next = fract(share + float(i) * 0.569840) < p_blend;
		uint level = next ? p_level + 1u : p_level;
		vec3 from = next ? p_next_q : p_q;
		float ray = 1.0;
		float tried = 0.0; // The height last looked up, not to read the same again.
		SPEC_CONSTANT_LOOP_ANNOTATION
		for (int k = -1; k < SHADOW_TRACE_STEPS; k++) {
			float over = next ? next_above : above;
			float plane = 0.0; // What of the height over the receiver is the receiver's own plane, where it rises.
			if (k >= 0) {
				vec2 off = way * shadow_trace_distance(trace, i, k, furthest);
				over = shadow_clipmap_height(level, from.xy + off) - from.z;
				plane = max(dot(p_slope, off), 0.0);
			}
			if (over <= plane || abs(over - tried) <= 0.05 * over) {
				continue;
			}
			seen = true;
			tried = over;
			// A tenth under, so that the depth's own steps still count; the tap allows for the caster's slope.
			ray = min(ray, shadow_clipmap_ray_tap(level, from.xy + way * over, from.z, from.z + over * 0.9, p_slope));
			if (ray <= 0.0) {
				break;
			}
		}
		lit += ray;
	}
	return lit / float(trace.rays);
}

// The shadow of one level at a point, or valid = 0 when the level cannot answer (the point is outside its window, or
// its page was not drawn yet). p_light_dir points at the light, all vectors in view space. p_slope is the receiver
// plane's change of depth towards the light per metre along the light's x and y. z of the result is how far the point is
// into the band at the window's edge where the next level takes over.
// With a sized sun nothing is looked up here: y says whether the level can answer and r_q is where the trace starts.
vec3 shadow_clipmap_level(uint p_level, vec3 p_vertex, vec3 p_base_normal_bias, vec3 p_light_dir, vec2 p_slope, float p_soft_scale, float p_size, out vec3 r_q) {
	r_q = vec3(0.0);
	ShadowClipmapLevel lv = shadow_clipmap.levels[p_level];

	float bias_scale = max(p_soft_scale, 1.0);
	if (sc_use_directional_soft_shadows() && p_size > 0.0) {
		// A sized sun's soft_shadow_scale is the light's shadow_blur alone. The bias stays what a sun without a size has at
		// this quality (the filter radius of RendererSceneRenderRD::directional_soft_shadow_filter_set_quality()).
		uint quality = sc_directional_soft_shadow_samples();
		bias_scale = max(p_soft_scale * (quality <= 1u ? 1.5 : (quality <= 8u ? 2.0 : (quality <= 16u ? 3.0 : 4.0))), 1.0);
	}
	float depth_bias = lv.bias.x * (p_level < uint(shadow_clipmap.header2.w) ? bias_scale : 1.0);
	vec3 v = p_vertex + p_light_dir * depth_bias;
	vec3 normal_bias = p_base_normal_bias * lv.bias.y;
	normal_bias -= p_light_dir * dot(p_light_dir, normal_bias);
	v += normal_bias;

	vec3 q = vec3(dot(shadow_clipmap.view_to_light[0].xyz, v), dot(shadow_clipmap.view_to_light[1].xyz, v), dot(shadow_clipmap.view_to_light[2].xyz, v));
	vec2 rel = q.xy - lv.window.xy;
	if (max(abs(rel.x), abs(rel.y)) >= lv.window.w) {
		return vec3(1.0, 0.0, 0.0);
	}
	// Has the page under the point been drawn?
	ivec2 page = (ivec2(lv.params.yz) + ivec2((rel * lv.window.z + 0.5) * 32.0)) & 31;
	uint row = p_level * 32u + uint(page.y);
	uint word = shadow_clipmap.valid[row >> 2u][row & 3u];
	if (((word >> uint(page.x)) & 1u) == 0u) {
		return vec3(1.0, 0.0, 0.0);
	}

	vec2 uv = fract(q.xy * lv.window.z + lv.camera.xy);
	float depth = (lv.camera.z - q.z) * lv.camera.w;
	if (depth <= 0.0 || depth >= 1.0) {
		// Outside the level's depth range (a near level asked for a far point by a narrow lens).
		return vec3(1.0, 0.0, 0.0);
	}
	// A window placed ahead of the camera, or a finer one taken for a narrow lens, can end before the distance says so:
	// the next level takes over towards its edge. Measured from where the center belongs, not from the page it is
	// snapped to, so the band does not jump as the camera moves. Inside params.w of it is always inside the window.
	vec2 from_focus = abs(q.xy - lv.focus.xy);
	float edge = smoothstep(0.85, 1.0, max(from_focus.x, from_focus.y) / lv.params.w);

	// Reversed depth, like the other shadow maps: 1 at the near plane. Clamped, so what is nearer than the near plane
	// is lit and what is beyond the far plane takes what the clear left there.
	float ref = 1.0 - clamp(depth, 0.0001, 0.9999);
	float array_resolution = 1.0 / shadow_clipmap.header.y;
	float resolution = lv.place.z;
	if (sc_use_directional_soft_shadows() && p_size > 0.0 && sc_directional_soft_shadow_samples() > 0) {
		r_q = q;
		return vec3(1.0, 1.0, edge);
	}
	// Depth towards the light per texel, as a change of the reference.
	vec2 gradient = p_slope * (lv.params.x * lv.camera.w);

	if (sc_directional_soft_shadow_samples() == 0) {
		return vec3(shadow_clipmap_tap(lv.place, uv, 1.0, ref, gradient, array_resolution), 1.0, edge);
	}

	mat2 disk_rotation;
	{
		float r = quick_hash(gl_FragCoord.xy + vec2(scene_data_block.data.taa_frame_count * 5.588238)) * 2.0 * M_PI;
		float sr = sin(r);
		float cr = cos(r);
		disk_rotation = mat2(vec2(cr, -sr), vec2(sr, cr));
	}
	float radius = p_soft_scale / resolution;
	float avg = 0.0;
	SPEC_CONSTANT_LOOP_ANNOTATION
	for (uint i = 0; i < sc_directional_soft_shadow_samples(); i++) {
		vec2 offset = radius * (disk_rotation * scene_data_block.data.directional_soft_shadow_kernel[i].xy);
		avg += shadow_clipmap_tap(lv.place, uv + offset, 1.0, ref + dot(gradient, offset * resolution), gradient, array_resolution);
	}
	return vec3(avg * (1.0 / float(sc_directional_soft_shadow_samples())), 1.0, edge);
}

// The directional light's shadow from the clipmap: the finest level that holds the point, blended into the next one
// across the last fifth of its radius so levels never meet in a seam. 1.0 is lit.
float shadow_clipmap_sample(vec3 p_vertex, vec3 p_geo_normal, vec3 p_light_dir, float p_soft_scale, float p_size) {
	uint count = uint(shadow_clipmap.header.x);
	float dist = length(p_vertex);
	vec3 base_normal_bias = p_geo_normal * (1.0 - max(0.0, dot(p_light_dir, -p_geo_normal)));

	vec2 slope = vec2(0.0);
	{
		vec3 n = vec3(dot(shadow_clipmap.view_to_light[0].xyz, p_geo_normal), dot(shadow_clipmap.view_to_light[1].xyz, p_geo_normal), dot(shadow_clipmap.view_to_light[2].xyz, p_geo_normal));
		if (n.z > 0.0) {
			// Kept below a slope of 10: nearer to edge on than that, the plane says nothing.
			slope = -n.xy / max(n.z, 0.1) * shadow_clipmap.header2.z;
		}
	}

	// A narrow lens counts the distance as shorter.
	float lens_dist = dist * shadow_clipmap.header2.y;
	// Level l reaches header.z * 2^e(l): the near levels (header2.w of them) double, and the first far one reaches 16
	// times as far as level 0 (ShadowClipmap::NEAR_SPAN).
	uint near_count = uint(shadow_clipmap.header2.w);
	uint exponent = uint(clamp(ceil(log2(max(lens_dist / shadow_clipmap.header.z, 1.0))), 0.0, 31.0));
	uint skipped = near_count > 0u ? 4u - near_count : 0u;
	uint first = min(exponent < near_count ? exponent : max(exponent, near_count + skipped) - skipped, count - 1u);
	for (uint l = first; l < count; l++) {
		vec3 q;
		vec3 r = shadow_clipmap_level(l, p_vertex, base_normal_bias, p_light_dir, slope, p_soft_scale, p_size, q);
		if (r.y > 0.0) {
			float shadow = r.x;
			float blend = shadow_clipmap.header2.x > 0.5 ? 0.0 : max(smoothstep(0.8, 1.0, lens_dist / shadow_clipmap.levels[l].params.w), r.z);
			vec3 next_q = q;
			float share = 0.0; // Of the next level.
			if (blend > 0.0 && l + 1u < count) {
				vec3 next = shadow_clipmap_level(l + 1u, p_vertex, base_normal_bias, p_light_dir, slope, p_soft_scale, p_size, next_q);
				if (next.y > 0.0) {
					share = blend;
					shadow = mix(shadow, next.x, blend);
				}
			}
			if (sc_use_directional_soft_shadows() && p_size > 0.0 && sc_directional_soft_shadow_samples() > 0) {
				vec3 world_up = scene_data_block.data.inv_view_matrix[1].xyz;
				return shadow_clipmap_trace(l, q, next_q, share, slope, p_size, dot(world_up, p_vertex), dot(world_up, p_light_dir) - p_size);
			}
			return shadow;
		}
	}
	return 1.0;
}
#ifdef LIGHT_TRANSMITTANCE_USED
// Light through a thin part (subsurface transmittance) needs the thickness between the point and the surface nearest to
// the light, which the clipmap holds: the stored depth minus the point's own, in metres. Under the dipole and skin
// profiles of scene_forward_lights_inc.glsl this is what the cascades' path computes: the lookup moves inward along the
// normal (so that it lands on the object at its outline), the depth compared stays the receiver plane's.
//
// Coarse texels cannot tell an ear from the head behind it, so the light through fades out between these two texel
// sizes (metres). The depth is not the limit: a D32 step is under a millimetre at every level.
#define SHADOW_CLIPMAP_THICKNESS_FADE_FROM 0.02
#define SHADOW_CLIPMAP_THICKNESS_FADE_TO 0.04

// The thickness one level sees at p_q (light space, relative to the camera), p_n the geometric normal in light space.
// y is 0 when the level cannot answer (as for the shadow), z as in shadow_clipmap_level().
vec3 shadow_clipmap_level_thickness(uint p_level, vec3 p_q, vec3 p_n, float p_none) {
	ShadowClipmapLevel lv = shadow_clipmap.levels[p_level];
	float texel = lv.params.x;
	// The receiver's plane: how its depth towards the light changes per metre along the light's x and y. Kept below a
	// slope of 10.
	vec2 slope = -p_n.xy / (p_n.z < 0.0 ? min(p_n.z, -0.1) : max(p_n.z, 0.1));
	vec2 shift = -p_n.xy * (max(abs(lv.bias.z), texel) * (lv.bias.z < 0.0 ? -1.0 : 1.0));
	vec3 q = vec3(p_q.xy + shift, p_q.z + dot(slope, shift));

	vec2 rel = q.xy - lv.window.xy;
	if (max(abs(rel.x), abs(rel.y)) >= lv.window.w) {
		return vec3(p_none, 0.0, 0.0);
	}
	ivec2 page = (ivec2(lv.params.yz) + ivec2((rel * lv.window.z + 0.5) * 32.0)) & 31;
	uint row = p_level * 32u + uint(page.y);
	if (((shadow_clipmap.valid[row >> 2u][row & 3u] >> uint(page.x)) & 1u) == 0u) {
		return vec3(p_none, 0.0, 0.0);
	}
	float depth = (lv.camera.z - q.z) * lv.camera.w;
	if (depth <= 0.0 || depth >= 1.0) {
		return vec3(p_none, 0.0, 0.0);
	}
	vec2 from_focus = abs(q.xy - lv.focus.xy);
	float edge = smoothstep(0.85, 1.0, max(from_focus.x, from_focus.y) / lv.params.w);

	// The same 2x2 texels as shadow_clipmap_tap(), here read for their depth.
	float resolution = lv.place.z;
	float array_resolution = 1.0 / shadow_clipmap.header.y;
	bool shared_layer = resolution < array_resolution;
	vec2 uv = fract(q.xy * lv.window.z + lv.camera.xy);
	vec2 at = (shared_layer ? fract(uv) : uv) * resolution - 0.5;
	vec2 f = fract(at);
	vec2 corner = floor(at) + 1.0;
	if (shared_layer) {
		corner = clamp(corner, vec2(1.0), vec2(resolution - 1.0)) + vec2(mod(lv.place.w, 2.0), floor(lv.place.w * 0.5)) * resolution;
	}
	corner /= array_resolution;
	vec4 d = textureGather(sampler2DArray(shadow_clipmap_depth_texture, SAMPLER_NEAREST_REPEAT), vec3(corner, lv.place.x), 0);
	if (lv.place.y >= 0.0) {
		// Moving and skinned casters: whichever of the two layers is nearer to the light.
		d = max(d, textureGather(sampler2DArray(shadow_clipmap_depth_texture, SAMPLER_NEAREST_REPEAT), vec3(corner, lv.place.y), 0));
	}

	// Each texel against the depth the receiver's plane has over it.
	vec2 gradient = slope * (texel * lv.camera.w);
	vec4 ref = 1.0 - depth + gradient.x * (vec4(0.0, 1.0, 1.0, 0.0) - f.x) + gradient.y * (vec4(1.0, 1.0, 0.0, 0.0) - f.y);
	vec4 thickness = (d - ref) / lv.camera.w;
	// A texel that holds nothing as near to the light as the receiver missed the object (its outline, or nothing drawn
	// there): it says nothing about the thickness and is left out.
	vec4 weight = vec4((1.0 - f.x) * f.y, f.x * f.y, f.x * (1.0 - f.y), (1.0 - f.x) * (1.0 - f.y)) * vec4(greaterThan(thickness, vec4(-0.001 - texel)));
	float total = dot(weight, vec4(1.0));
	float result = total > 0.0001 ? min(dot(max(thickness, vec4(0.0)), weight) / total, p_none) : p_none;
	return vec3(mix(result, p_none, smoothstep(SHADOW_CLIPMAP_THICKNESS_FADE_FROM, SHADOW_CLIPMAP_THICKNESS_FADE_TO, texel)), 1.0, edge);
}

// The thickness at a point from the level that answers for it, blended into the next one where the shadow is (see
// shadow_clipmap_sample(), whose choice of level this repeats). p_none, the material's transmittance depth, lets no
// light through.
float shadow_clipmap_thickness(vec3 p_vertex, vec3 p_geo_normal, float p_none) {
	uint count = uint(shadow_clipmap.header.x);
	vec3 q = vec3(dot(shadow_clipmap.view_to_light[0].xyz, p_vertex), dot(shadow_clipmap.view_to_light[1].xyz, p_vertex), dot(shadow_clipmap.view_to_light[2].xyz, p_vertex));
	vec3 n = vec3(dot(shadow_clipmap.view_to_light[0].xyz, p_geo_normal), dot(shadow_clipmap.view_to_light[1].xyz, p_geo_normal), dot(shadow_clipmap.view_to_light[2].xyz, p_geo_normal));
	float lens_dist = length(p_vertex) * shadow_clipmap.header2.y;
	uint near_count = uint(shadow_clipmap.header2.w);
	uint exponent = uint(clamp(ceil(log2(max(lens_dist / shadow_clipmap.header.z, 1.0))), 0.0, 31.0));
	uint skipped = near_count > 0u ? 4u - near_count : 0u;
	uint first = min(exponent < near_count ? exponent : max(exponent, near_count + skipped) - skipped, count - 1u);
	for (uint l = first; l < count; l++) {
		vec3 r = shadow_clipmap_level_thickness(l, q, n, p_none);
		if (r.y > 0.0) {
			float thickness = r.x;
			float blend = shadow_clipmap.header2.x > 0.5 ? 0.0 : max(smoothstep(0.8, 1.0, lens_dist / shadow_clipmap.levels[l].params.w), r.z);
			if (blend > 0.0 && l + 1u < count) {
				vec3 next = shadow_clipmap_level_thickness(l + 1u, q, n, p_none);
				if (next.y > 0.0) {
					thickness = mix(thickness, next.x, blend);
				}
			}
			return thickness;
		}
	}
	return p_none;
}
#endif // LIGHT_TRANSMITTANCE_USED
#endif // SHADOW_CLIPMAP_ENABLED && !SHADOWS_DISABLED

#endif //!defined(MODE_RENDER_DEPTH) && !defined(MODE_UNSHADED)

#if defined(WEATHER_ENABLED) && !defined(MODE_RENDER_SDF)
// Not in the SDFGI voxelisation pass: it has no weather_mask_texture, and weather_apply() is not called there.
// Wet surfaces (webgpu_notes/TASKS.md section 2.88): the weather's wetness applied to every lit material after its own
// code and the decals have run, so the colour pass and the normal-roughness pass (which the screen-space and the ray
// traced reflections read) see the same surface. Everything is a function of the surface's world position, never of
// the screen, so a puddle stays where it is while the camera moves; every noise octave fades out as it gets smaller than
// a pixel, so it does not shimmer either.

float weather_hash12(vec2 p) {
	vec3 p3 = fract(vec3(p.xyx) * 0.1031);
	p3 += dot(p3, p3.yzx + 33.33);
	return fract((p3.x + p3.y) * p3.z);
}

vec2 weather_hash22(vec2 p) {
	vec3 p3 = fract(vec3(p.xyx) * vec3(0.1031, 0.1030, 0.0973));
	p3 += dot(p3, p3.yzx + 33.33);
	return fract((p3.xx + p3.yz) * p3.zy);
}

float weather_value_noise(vec2 p) {
	vec2 i = floor(p);
	vec2 f = fract(p);
	vec2 u = f * f * (3.0 - 2.0 * f);
	return mix(mix(weather_hash12(i), weather_hash12(i + vec2(1.0, 0.0)), u.x), mix(weather_hash12(i + vec2(0.0, 1.0)), weather_hash12(i + vec2(1.0, 1.0)), u.x), u.y);
}

// Fractal value noise in 0..1 (mean 0.5). p_footprint is how many noise cells one pixel covers; an octave whose cells
// are smaller than a pixel is replaced by its mean.
float weather_fbm(vec2 p, float p_footprint, int p_octaves) {
	float sum = 0.0;
	float norm = 0.0;
	float amp = 0.5;
	float footprint = p_footprint;
	for (int i = 0; i < p_octaves; i++) {
		float fade = 1.0 - smoothstep(0.35, 0.8, footprint);
		sum += amp * mix(0.5, weather_value_noise(p), fade);
		norm += amp;
		p = p * 2.03 + vec2(17.1, 9.2);
		footprint *= 2.03;
		amp *= 0.5;
	}
	return sum / norm;
}

// Ring ripples from drops landing: two grids of cells, each with a drop that starts a ring, which spreads and dies away.
// Returns the height's gradient across the surface (metres per metre). p_rain is how many of the cells are active.
vec2 weather_ripples(vec2 p_xz, float p_rain, float p_time) {
	vec2 grad = vec2(0.0);
	for (int layer = 0; layer < 2; layer++) {
		float cell = layer == 0 ? 0.55 : 0.9;
		vec2 p = p_xz / cell + float(layer) * 31.7;
		vec2 ip = floor(p);
		for (int j = -1; j <= 1; j++) {
			for (int i = -1; i <= 1; i++) {
				vec2 c = ip + vec2(float(i), float(j));
				float cell_active = weather_hash12(c * 1.37 + 7.1 + float(layer) * 3.0);
				float on = smoothstep(cell_active, cell_active + 0.1, p_rain);
				if (on <= 0.0) {
					continue;
				}
				vec2 h = weather_hash22(c + float(layer) * 61.7);
				float period = 0.8 + h.x * 0.6;
				float t = fract(p_time / period + h.y);
				vec2 d = (p - (c + 0.15 + 0.7 * h)) * cell;
				float r = length(d);
				float radius = t * (layer == 0 ? 0.26 : 0.4);
				float x = r - radius;
				const float sigma = 0.03;
				float env = exp(-0.5 * x * x / (sigma * sigma));
				float life = (1.0 - t);
				life *= life;
				const float k = 150.0;
				// h(x) = A cos(kx) env; dh/dr = A env (-k sin(kx) - x / sigma^2 cos(kx))
				float dh = env * (-k * sin(k * x) - x / (sigma * sigma) * cos(k * x));
				grad += on * life * 0.0016 * dh * d / max(r, 0.0001);
			}
		}
	}
	return grad;
}

// How dry a point is from the boxes that keep the weather out: 1 inside one, 0 outside them all.
float weather_dry_volume(vec3 p_world) {
	float dry = 0.0;
	for (uint i = 0u; i < implementation_data.weather_volume_count; i++) {
		uint k = i * 4u;
		vec4 ax = implementation_data.weather_volumes[k];
		vec4 ay = implementation_data.weather_volumes[k + 1u];
		vec4 az = implementation_data.weather_volumes[k + 2u];
		vec4 half_size = implementation_data.weather_volumes[k + 3u];
		vec3 local = vec3(dot(ax.xyz, p_world) + ax.w, dot(ay.xyz, p_world) + ay.w, dot(az.xyz, p_world) + az.w);
		vec3 q = abs(local) - half_size.xyz;
		float outside = max(q.x, max(q.y, q.z));
		dry = max(dry, half_size.w > 0.0 ? 1.0 - smoothstep(0.0, half_size.w, outside) : step(outside, 0.0));
	}
	return dry;
}

void weather_apply(inout vec3 p_albedo, inout float p_roughness, inout float p_metallic, inout float p_specular, inout vec3 p_normal, vec3 p_geo_normal, vec3 p_vertex, mat4 p_inv_view, mat4 p_view) {
	float wetness = implementation_data.weather_wetness;
	float quality = float(implementation_data.weather_quality);

	// Damp: porous rough dielectrics soak and darken, a metal does not; every wet surface is smoother.
	float porosity = (1.0 - p_metallic) * mix(0.45, 1.0, smoothstep(0.15, 0.75, p_roughness));
	float damp = wetness * porosity * implementation_data.weather_darkening;
	p_albedo = pow(max(p_albedo, vec3(0.0)), vec3(1.0 + 1.1 * damp)) * (1.0 - 0.18 * min(damp, 1.0));
	p_roughness = max(p_roughness * (1.0 - 0.65 * wetness * mix(1.0, 0.4, p_metallic)), min(p_roughness, 0.04));

	if (quality < 0.5 || implementation_data.weather_puddles <= 0.001) {
		return;
	}

	vec3 world_pos = (p_inv_view * vec4(p_vertex, 1.0)).xyz;
	vec3 geo_normal_world = normalize(mat3(p_inv_view) * p_geo_normal);
	// How many metres a pixel covers here, for fading what is too small to see.
	vec2 world_footprint = fwidth(world_pos.xz);
	float pixel_metres = max(world_footprint.x, world_footprint.y) * (implementation_data.weather_debug == 0u ? 1.0 : 0.0);

	float flatness = smoothstep(0.88, 0.985, geo_normal_world.y);
	if (flatness <= 0.0) {
		return;
	}

	float size = max(implementation_data.weather_puddle_size, 0.05);
	int octaves = quality > 1.5 ? 4 : 3;
	float field = weather_fbm(world_pos.xz / size, pixel_metres / size, octaves);
	if (implementation_data.weather_mask_enabled) {
		vec2 mask_uv = (world_pos.xz - implementation_data.weather_mask_rect.xy) / implementation_data.weather_mask_rect.zw;
		if (all(greaterThanEqual(mask_uv, vec2(0.0))) && all(lessThanEqual(mask_uv, vec2(1.0)))) {
			float authored = textureLod(sampler2D(weather_mask_texture, SAMPLER_LINEAR_CLAMP), mask_uv, 0.0).r;
			// The authored mask says where the water collects; a little noise keeps its edge from being a smooth curve.
			field = clamp(authored + (field - 0.5) * 0.3, 0.0, 1.0);
		}
	}
	float threshold = mix(0.82, 0.36, implementation_data.weather_puddles);
	float depth = smoothstep(threshold, threshold + 0.14, field);
	float puddle = depth * flatness;
	if (puddle <= 0.0) {
		return;
	}

	// Standing water: dark underneath, smooth as glass, a dielectric of F0 0.02 whatever it covers, and flat.
	p_albedo = mix(p_albedo, p_albedo * 0.5, puddle);
	p_roughness = mix(p_roughness, 0.02, smoothstep(0.0, 0.3, puddle));
	p_metallic = mix(p_metallic, 0.0, smoothstep(0.0, 0.3, puddle));
	p_specular = mix(p_specular, 0.25, smoothstep(0.0, 0.3, puddle));
	vec3 flat_normal = p_geo_normal;

	if (quality > 1.5 && implementation_data.weather_rain > 0.001) {
		// Ripples fade with distance and with the pixel's size: a ring is a few centimetres across.
		float ripple_fade = 1.0 - smoothstep(0.004, 0.012, pixel_metres);
		if (ripple_fade > 0.0) {
			vec2 g = weather_ripples(world_pos.xz, implementation_data.weather_rain, implementation_data.weather_time) * ripple_fade * smoothstep(0.2, 0.7, depth);
			flat_normal = normalize(p_geo_normal + mat3(p_view) * vec3(-g.x, 0.0, -g.y));
		}
	}
	p_normal = normalize(mix(p_normal, flat_normal, smoothstep(0.0, 0.5, puddle)));
}
#endif // WEATHER_ENABLED && !MODE_RENDER_SDF

#ifndef MODE_RENDER_DEPTH

vec4 volumetric_fog_process(vec2 screen_uv, float z) {
	vec3 fog_pos = vec3(screen_uv, z * implementation_data.volumetric_fog_inv_length);
	if (fog_pos.z < 0.0) {
		return vec4(0.0, 0.0, 0.0, 1.0);
	} else if (fog_pos.z < 1.0) {
		fog_pos.z = pow(fog_pos.z, implementation_data.volumetric_fog_detail_spread);
	}

	return texture(sampler3D(volumetric_fog_texture, SAMPLER_LINEAR_CLAMP), fog_pos);
}

#ifdef ATMOSPHERE_ENABLED
// Aerial perspective: the light the atmosphere scatters toward the camera (premultiplied, in sun illumination units) and
// how much of the surface's own light survives, from the froxel volume atmosphere.glsl fills.
vec4 atmosphere_aerial_process(vec2 screen_uv, float z) {
	float depth_slices = float(textureSize(sampler3D(atmosphere_aerial_texture, SAMPLER_LINEAR_CLAMP), 0).z);
	float w = pow(max(z, 0.0) * implementation_data.atmosphere_inv_length, implementation_data.atmosphere_depth_exponent);
	vec4 aerial = textureLod(sampler3D(atmosphere_aerial_texture, SAMPLER_LINEAR_CLAMP), vec3(screen_uv, min(w, 1.0)), 0.0);
	// The first slice stands for the depth of its centre, nothing is scattered at the camera itself.
	float fade = clamp(w * 2.0 * depth_slices, 0.0, 1.0);
	float strength = implementation_data.atmosphere_strength;
	aerial.rgb *= fade * strength * implementation_data.atmosphere_illumination;
	if (implementation_data.atmosphere_moon_illumination.a > 0.5) {
		// The moon's light scattered by the same air, from its own volume; the transmittance is the same for any light.
		vec3 moon = textureLod(sampler3D(atmosphere_aerial_moon_texture, SAMPLER_LINEAR_CLAMP), vec3(screen_uv, min(w, 1.0)), 0.0).rgb;
		aerial.rgb += moon * fade * strength * implementation_data.atmosphere_moon_illumination.rgb;
	}
	// An art-directed hue (Environment.atmosphere_aerial_color), keeping the inscatter's own brightness.
	vec4 tint = implementation_data.atmosphere_aerial_color;
	aerial.rgb = mix(aerial.rgb, tint.rgb * dot(aerial.rgb, vec3(0.2126, 0.7152, 0.0722)), tint.a);
	aerial.a = mix(1.0, aerial.a, fade * strength);
	aerial.rgb = mix(aerial.rgb, implementation_data.atmosphere_overcast.rgb * (1.0 - aerial.a), implementation_data.atmosphere_overcast.a);
	return aerial;
}
#endif // ATMOSPHERE_ENABLED

#ifdef CLOUD_SHADOW_ENABLED
// How much of the sun the volumetric clouds let through to a position: p_rel is the position from the camera along the
// world's axes, p_y its height in the world. The map is in a frame perpendicular to the sun, so a point and the same point
// raised along the sun's rays read the same texel. 1 where there is no cloud; surfaces above the layer's base are
// shadowed less, and those above its top not at all.
float cloud_shadow_process(vec3 p_rel, float p_y) {
	vec2 ab = vec2(dot(p_rel, implementation_data.cloud_shadow_right) + implementation_data.cloud_shadow_offset_a, dot(p_rel, implementation_data.cloud_shadow_up) + implementation_data.cloud_shadow_offset_b);
	vec2 map_uv = ab * (0.5 * implementation_data.cloud_shadow_inv_extent) + 0.5;
	float transmittance = textureLod(sampler2D(cloud_shadow_texture, SAMPLER_LINEAR_CLAMP), map_uv, 0.0).r;
	float edge = 1.0 - smoothstep(0.85, 1.0, max(abs(map_uv.x * 2.0 - 1.0), abs(map_uv.y * 2.0 - 1.0)));
	float inside = clamp((implementation_data.cloud_shadow_top_y - p_y) / max(implementation_data.cloud_shadow_top_y - implementation_data.cloud_shadow_base_y, 1.0), 0.0, 1.0);
	return mix(1.0, transmittance, inside * edge * implementation_data.cloud_shadow_strength);
}
#endif // CLOUD_SHADOW_ENABLED

vec4 fog_process(vec3 vertex) {
	vec3 fog_color = scene_data_block.data.fog_light_color;

	if (scene_data_block.data.fog_aerial_perspective > 0.0) {
		vec3 sky_fog_color = vec3(0.0);
		vec3 cube_view = scene_data_block.data.radiance_inverse_xform * vertex;
		// mip_level always reads from the second mipmap and higher so the fog is always slightly blurred
		float mip_level = mix(1.0 / MAX_ROUGHNESS_LOD, 1.0, 1.0 - (abs(vertex.z) - scene_data_block.data.z_near) / (scene_data_block.data.z_far - scene_data_block.data.z_near));
#ifdef USE_RADIANCE_OCTMAP_ARRAY
		float roughness_lod, blend;
		roughness_lod = floor(mip_level * MAX_ROUGHNESS_LOD);
		blend = mip_level * MAX_ROUGHNESS_LOD - roughness_lod;
		float cube_lod = vec3_to_oct_lod(dFdx(cube_view), dFdy(cube_view), scene_data_block.data.radiance_pixel_size);
		vec2 cube_uv = vec3_to_oct_with_border(cube_view, vec2(scene_data_block.data.radiance_border_size, 1.0 - scene_data_block.data.radiance_border_size * 2.0));
		vec3 sky_sample_a = textureLod(sampler2DArray(radiance_octmap, DEFAULT_SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP), vec3(cube_uv, roughness_lod), cube_lod).rgb;
		vec3 sky_sample_b = textureLod(sampler2DArray(radiance_octmap, DEFAULT_SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP), vec3(cube_uv, roughness_lod + 1), cube_lod).rgb;
		sky_fog_color = mix(sky_sample_a, sky_sample_b, blend);
#else
		float roughness_lod = mip_level * MAX_ROUGHNESS_LOD;
		vec2 cube_uv = vec3_to_oct_with_border(cube_view, vec2(scene_data_block.data.radiance_border_size, 1.0 - scene_data_block.data.radiance_border_size * 2.0));
		sky_fog_color = textureLod(sampler2D(radiance_octmap, DEFAULT_SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP), cube_uv, roughness_lod).rgb;
#endif //USE_RADIANCE_OCTMAP_ARRAY
		fog_color = mix(fog_color, sky_fog_color, scene_data_block.data.fog_aerial_perspective);
	}

	if (scene_data_block.data.fog_sun_scatter > 0.001) {
		vec4 sun_scatter = vec4(0.0);
		float sun_total = 0.0;
		vec3 view = -scene_view_vector(scene_data_block.data, vertex);

		for (uint i = 0; i < scene_data_block.data.directional_light_count; i++) {
			vec3 light_color = directional_lights.data[i].color * directional_lights.data[i].energy;
			float light_amount = pow(max(dot(view, directional_lights.data[i].direction), 0.0), 8.0);
			fog_color += light_color * light_amount * scene_data_block.data.fog_sun_scatter;
		}
	}

	float fog_amount = 0.0;

	if (sc_use_depth_fog()) {
		float fog_z = smoothstep(scene_data_block.data.fog_depth_begin, scene_data_block.data.fog_depth_end, length(vertex));
		float fog_quad_amount = pow(fog_z, scene_data_block.data.fog_depth_curve) * scene_data_block.data.fog_density;
		fog_amount = fog_quad_amount;
	} else {
		fog_amount = 1 - exp(min(0.0, -length(vertex) * scene_data_block.data.fog_density));
	}

	if (abs(scene_data_block.data.fog_height_density) >= 0.0001) {
		mat4 inv_view_matrix = transpose(mat4(scene_data_block.data.inv_view_matrix[0],
				scene_data_block.data.inv_view_matrix[1],
				scene_data_block.data.inv_view_matrix[2],
				vec4(0.0, 0.0, 0.0, 1.0)));

		float y = (inv_view_matrix * vec4(vertex, 1.0)).y;

		float y_dist = y - scene_data_block.data.fog_height;

		float vfog_amount = 1.0 - exp(min(0.0, y_dist * scene_data_block.data.fog_height_density));

		fog_amount = max(vfog_amount, fog_amount);
	}

	return vec4(fog_color, fog_amount);
}

void cluster_get_item_range(uint p_offset, out uint item_min, out uint item_max, out uint item_from, out uint item_to) {
	uint item_min_max = cluster_buffer.data[p_offset];
	item_min = item_min_max & 0xFFFFu;
	item_max = item_min_max >> 16;

	item_from = item_min >> 5;
	item_to = (item_max == 0) ? 0 : ((item_max - 1) >> 5) + 1; //side effect of how it is stored, as item_max 0 means no elements
	// Never above the real maximum, which the data cannot exceed anyway: a loop whose trip count the compiler can bound
	// stays fast on Mesa NVK's compiler (NAK) for Maxwell, where these loops took seconds per frame with no lights at all.
	item_to = min(item_to, implementation_data.max_cluster_element_count_div_32);
}

uint cluster_get_range_clip_mask(uint i, uint z_min, uint z_max) {
	int local_min = clamp(int(z_min) - int(i) * 32, 0, 31);
	int mask_width = min(int(z_max) - int(z_min), 32 - local_min);
	return bitfieldInsert(uint(0), uint(0xFFFFFFFF), local_min, mask_width);
}

#endif //!MODE_RENDER DEPTH

#if defined(MODE_RENDER_NORMAL_ROUGHNESS) || defined(MODE_RENDER_MATERIAL)
// https://advances.realtimerendering.com/s2010/Kaplanyan-CryEngine3(SIGGRAPH%202010%20Advanced%20RealTime%20Rendering%20Course).pdf
vec3 encode24(vec3 v) {
	// Unsigned normal (handles most symmetry)
	vec3 vNormalUns = abs(v);
	// Get the major axis for our collapsed cubemap lookup
	float maxNAbs = max(vNormalUns.z, max(vNormalUns.x, vNormalUns.y));
	// Get the collapsed cubemap texture coordinates
	vec2 vTexCoord = vNormalUns.z < maxNAbs ? (vNormalUns.y < maxNAbs ? vNormalUns.yz : vNormalUns.xz) : vNormalUns.xy;
	vTexCoord /= maxNAbs;
	vTexCoord = vTexCoord.x < vTexCoord.y ? vTexCoord.yx : vTexCoord.xy;
	// Stretch:
	vTexCoord.y /= vTexCoord.x;
	float fFittingScale = texture(sampler2D(best_fit_normal_texture, SAMPLER_NEAREST_CLAMP), vTexCoord).r;
	// Make vector touch unit cube
	vec3 result = v / maxNAbs;
	// scale the normal to get the best fit
	result *= fFittingScale;
	return result;
}
#endif // MODE_RENDER_NORMAL_ROUGHNESS

#if !defined(MODE_RENDER_DEPTH) && !defined(MODE_UNSHADED) && !defined(SPECULAR_OCCLUSION_DISABLED)
// How much of the specular cone lies inside the visibility cone around the bent normal, cosine weighted:
// https://blog.selfshadow.com/publications/s2016-shading-course/activision/s2016_pbs_activision_occlusion.pdf
// The visibility cone's aperture follows from the ambient occlusion (p_ao = 1 is the whole hemisphere).
float cone_specular_occlusion(float p_ao, float p_roughness, vec3 p_bent_normal, vec3 p_reflect_dir) {
	float cos_a_v = sqrt(max(1.0 - p_ao, 0.0));
	float limited_roughness = max(p_roughness, 0.01); // Avoid artifacts at really low roughness.
	float cos_a_s = exp2((-log(10.0) / log(2.0)) * limited_roughness * limited_roughness);
	float cos_b = clamp(dot(p_bent_normal, p_reflect_dir), -1.0, 1.0);

	// Intersection between the spherical caps of the visibility and specular cone.
	// Based on Christopher Oat and Pedro V. Sander's "Ambient aperture lighting":
	// https://advances.realtimerendering.com/s2006/Chapter8-Ambient_Aperture_Lighting.pdf
	float r1 = acos(cos_a_v);
	float r2 = acos(cos_a_s);
	float d = acos(cos_b);
	float area = 0.0;

	if (d <= max(r1, r2) - min(r1, r2)) {
		// One cap is enclosed in the other.
		area = M_TAU - M_TAU * max(cos_a_v, cos_a_s);
	} else if (d >= r1 + r2) {
		// No intersection.
		area = 0.0;
	} else {
		float delta = abs(r1 - r2);
		float x = 1.0 - clamp((d - delta) / (r1 + r2 - delta), 0.0, 1.0);
		area = smoothstep(0.0, 1.0, x);
		area *= M_TAU - M_TAU * max(cos_a_v, cos_a_s);
	}

	return area / (M_TAU * (1.0 - cos_a_s));
}
#endif

void fragment_shader(in SceneData scene_data) {
	uint instance_index = sc_multimesh() ? draw_call.instance_index : instance_index_interp;

#ifdef PREMUL_ALPHA_USED
	float premul_alpha = 1.0;
#endif // PREMUL_ALPHA_USED
	//lay out everything, whatever is unused is optimized away anyway
	vec3 vertex = vertex_interp;
#ifdef USE_MULTIVIEW
	vec3 eye_offset = scene_data.eye_offset[ViewIndex].xyz;
	vec3 view_highp = scene_view_vector(projection_matrix, vertex_interp, eye_offset);

	// UV in our combined frustum space is used for certain screen uv processes where it's
	// overkill to render separate left and right eye views
	vec2 combined_uv = (combined_projected.xy / combined_projected.w) * 0.5 + 0.5;
#else
	vec3 eye_offset = vec3(0.0, 0.0, 0.0);
	vec3 view_highp = scene_view_vector(projection_matrix, vertex_interp, vec3(0.0));
#endif
	vec3 albedo_highp = vec3(1.0);
	vec3 backlight = vec3(0.0);
	vec4 transmittance_color = vec4(0.0, 0.0, 0.0, 1.0);
	float transmittance_depth = 0.0;
	float transmittance_boost = 0.0;
	float metallic_highp = 0.0;
	float specular = 0.5;
	vec3 emission = vec3(0.0);
	float roughness_highp = 1.0;
	float rim = 0.0;
	float rim_tint = 0.0;
	float clearcoat = 0.0;
	float clearcoat_roughness = 0.0;
#ifdef CLEARCOAT_NORMAL_MAP_USED
	vec3 clearcoat_normal_map = vec3(0.5, 0.5, 1.0);
	float clearcoat_normal_map_depth = 1.0;
#endif
#ifdef LIGHT_CLEARCOAT_LAYER_USED
	vec3 clearcoat_tint = vec3(1.0);
	float clearcoat_thickness = 1.0;
#endif
#ifdef LIGHT_SHEEN_USED
	float sheen = 0.0;
	vec3 sheen_color = vec3(1.0);
	float sheen_roughness = 0.5;
#endif
#ifdef LIGHT_IRIDESCENCE_USED
	float iridescence = 0.0;
	float iridescence_ior = 1.3;
	float iridescence_thickness = 400.0;
#endif
	float anisotropy = 0.0;
	vec2 anisotropy_flow = vec2(1.0, 0.0);
	vec3 energy_compensation = vec3(1.0);
	vec4 fog = vec4(0.0, 0.0, 0.0, 1.0);
#if defined(CUSTOM_RADIANCE_USED)
	vec4 custom_radiance = vec4(0.0);
#endif
#if defined(CUSTOM_IRRADIANCE_USED)
	vec4 custom_irradiance = vec4(0.0);
#endif

	float ao = 1.0;
	float ao_light_affect = 0.0;

	float alpha_highp = float(instances.data[instance_index].flags >> INSTANCE_FLAGS_FADE_SHIFT) / float(255.0);

	if (sc_dithered_fade()) {
		// Interleaved gradient noise: J. Jimenez, "Next Generation Post Processing in Call of Duty: Advanced Warfare",
		// SIGGRAPH 2014. Stable on screen, so two objects fading over the same distances drop complementary pixels. With
		// a temporal method (the camera is jittered then) it moves every frame, for the method to average.
		vec2 dither_position = gl_FragCoord.xy;
		if (scene_data.taa_jitter != vec2(0.0)) {
			dither_position += 5.588238 * mod(float(scene_data.taa_frame_count), 64.0);
		}
		uint dither = uint(255.0 * fract(52.9829189 * fract(dot(dither_position, vec2(0.06711056, 0.00583715)))));
		uint fade = instances.data[instance_index].flags >> INSTANCE_FLAGS_FADE_SHIFT;
		if (bool(instances.data[instance_index].flags & INSTANCE_FLAGS_DITHER_INVERT) ? dither + fade < 255u : dither >= fade) {
			discard;
		}
		alpha_highp = 1.0;
	}

	// Screen space effects are made from the depth pre-pass, so only a surface that is in it may read them. In the alpha
	// pass that is an alpha to coverage cut-out that is not fading out; blended surfaces read none.
	uint ss_effects_flags = implementation_data.ss_effects_flags;
	if (bool(ss_effects_flags & SCREEN_SPACE_EFFECTS_FLAGS_CUTOUTS_ONLY)) {
#if defined(ALPHA_TO_COVERAGE_USED) && defined(ALPHA_ANTIALIASING_EDGE_USED) && (defined(ALPHA_SCISSOR_USED) || defined(ALPHA_HASH_USED)) && !defined(USE_OPAQUE_PREPASS) && !defined(DEPTH_DRAW_NEVER_USED) && !defined(DEPTH_TEST_DISABLED_USED) && !defined(DEPTH_TEST_INVERTED_USED)
		if (alpha_highp < 1.0) {
			ss_effects_flags = 0;
		}
#else
		ss_effects_flags = 0;
#endif
	}

#ifdef TANGENT_USED
	vec3 binormal = binormal_interp;
	vec3 tangent = tangent_interp;
#else
	vec3 binormal = vec3(0.0);
	vec3 tangent = vec3(0.0);
#endif

#ifdef NORMAL_USED
	vec3 normal_highp = normal_interp;
#if defined(DO_SIDE_CHECK)
	if (!gl_FrontFacing) {
		normal_highp = -normal_highp;
	}
#endif // DO_SIDE_CHECK
#endif // NORMAL_USED

#ifdef UV_USED
	vec2 uv = uv_interp;
#endif

#if defined(UV2_USED) || defined(USE_LIGHTMAP)
	vec2 uv2 = uv2_interp;
#endif

#if defined(COLOR_USED)
	vec4 color = color_interp;
#endif

#if defined(NORMAL_MAP_USED)

	vec3 normal_map = vec3(0.5);
#endif

#if defined(BENT_NORMAL_MAP_USED)
	vec3 bent_normal_vector = vec3(0.5);
	vec3 bent_normal_map = vec3(0.5);
#endif

	float normal_map_depth = 1.0;

	vec2 screen_uv = gl_FragCoord.xy * scene_data.screen_pixel_size;

	float sss_strength = 0.0;
#ifdef SPECULAR_LOBES_USED
	vec3 specular_lobes = vec3(1.0, 1.0, 0.0);
#endif

#ifdef ALPHA_SCISSOR_USED
	float alpha_scissor_threshold = 1.0;
#endif // ALPHA_SCISSOR_USED

#ifdef ALPHA_HASH_USED
	float alpha_hash_scale = 1.0;
#endif // ALPHA_HASH_USED

#ifdef ALPHA_ANTIALIASING_EDGE_USED
	float alpha_antialiasing_edge = 0.0;
	vec2 alpha_texture_coordinate = vec2(0.0, 0.0);
#endif // ALPHA_ANTIALIASING_EDGE_USED

	mat4 inv_view_matrix = transpose(mat4(scene_data.inv_view_matrix[0],
			scene_data.inv_view_matrix[1],
			scene_data.inv_view_matrix[2],
			vec4(0.0, 0.0, 0.0, 1.0)));
	mat4 read_model_matrix = transpose(mat4(instances.data[instance_index].transform[0],
			instances.data[instance_index].transform[1],
			instances.data[instance_index].transform[2],
			vec4(0.0, 0.0, 0.0, 1.0)));

#ifdef LIGHT_VERTEX_USED
	vec3 light_vertex = vertex;
#endif //LIGHT_VERTEX_USED

#ifdef DECAL_VERTEX_USED
	vec3 decal_vertex = vertex;
#endif // DECAL_VERTEX_USED
#ifdef MAIN_LIGHT_VISIBILITY_USED
	float main_light_visibility = 1.0;
#endif // MAIN_LIGHT_VISIBILITY_USED
#ifdef MAIN_LIGHT_DIRECTION_USED
	vec3 main_light_direction = vec3(0.0);
#ifndef MODE_RENDER_DEPTH
	if (scene_data_block.data.directional_light_count > 0) {
		main_light_direction = directional_lights.data[0].direction;
	}
#endif // !MODE_RENDER_DEPTH
#endif // MAIN_LIGHT_DIRECTION_USED

	mat3 model_normal_matrix;
	if (bool(instances.data[instance_index].flags & INSTANCE_FLAGS_NON_UNIFORM_SCALE)) {
		model_normal_matrix = transpose(inverse(mat3(read_model_matrix)));
	} else {
		model_normal_matrix = mat3(read_model_matrix);
	}

	mat4 read_view_matrix = transpose(mat4(scene_data.view_matrix[0],
			scene_data.view_matrix[1],
			scene_data.view_matrix[2],
			vec4(0.0, 0.0, 0.0, 1.0)));
	vec2 read_viewport_size = scene_data.viewport_size;

#ifdef POINT_COORD_USED
#ifdef POINT_SIZE_USED
	vec2 point_coord;
	if (sc_emulate_point_size) {
		point_coord = point_coord_interp;
	} else {
		point_coord = gl_PointCoord;
	}
#else // !POINT_SIZE_USED
	vec2 point_coord = vec2(0.5);
#endif
#endif

#ifdef LIGHT_CLEARCOAT_NORMAL_USED
	vec3 clearcoat_normal = normalize(normal_highp);
#endif
	{
#CODE : FRAGMENT
	}

#if defined(DEPTH_USED) && !defined(MODE_RENDER_DEPTH)
	// The depth pre-pass and this pass compile DEPTH separately, so the two can differ in the last bits, which shows as
	// speckles. Bring this one a hair closer (reversed depth: larger) so it passes the test against the pre-pass.
	gl_FragDepth += abs(gl_FragDepth) * 1e-6;
#endif

#if defined(SPECULAR_LOBES_USED) && !defined(MODE_RENDER_DEPTH) && !defined(MODE_UNSHADED) && !defined(USE_VERTEX_LIGHTING)
	light_specular_lobes = hvec3(specular_lobes);
#endif

	float roughness = roughness_highp;
	float metallic = metallic_highp;
	vec3 albedo = albedo_highp;
	float alpha = alpha_highp;
#ifdef NORMAL_USED
	vec3 normal = normal_highp;
#endif

#if defined(LIGHT_TRANSMITTANCE_USED) && !defined(SSS_MODE_WORLD_RADIUS)
	// With a radius in metres the strength is a length, not an amount: it leaves transmittance alone.
	transmittance_color.a *= sss_strength;
#endif

#ifdef LIGHT_VERTEX_USED
	vertex = light_vertex;
#ifdef USE_MULTIVIEW
	vec3 view = scene_view_vector(projection_matrix, vertex, eye_offset);
#else
	vec3 view = scene_view_vector(projection_matrix, vertex, vec3(0.0));
#endif //USE_MULTIVIEW
#else
	vec3 view = view_highp;
#endif //LIGHT_VERTEX_USED

#ifdef NORMAL_USED
	vec3 geo_normal = normalize(normal);
#endif // NORMAL_USED

#ifdef LIGHT_CLEARCOAT_NORMAL_USED
	clearcoat_normal = normalize(clearcoat_normal);
#elif defined(LIGHT_CLEARCOAT_USED) && defined(NORMAL_USED)
	vec3 clearcoat_normal = geo_normal;
#endif

#ifndef USE_SHADOW_TO_OPACITY

#ifdef ALPHA_SCISSOR_USED
#ifdef MODE_RENDER_MATERIAL
	if (alpha < alpha_scissor_threshold) {
		alpha = 0.0;
	} else {
		alpha = 1.0;
	}
#else
	if (alpha < alpha_scissor_threshold) {
		discard;
	}
#endif // MODE_RENDER_MATERIAL
#endif // ALPHA_SCISSOR_USED

#if defined(UV_USED) || defined(STREAMING_LOD_USED)
#if defined(TEXTURE_STREAMING)
#if !defined(MODE_RENDER_DEPTH)
	if (sc_material_feedback()) {
		// Instance has materials which require feedback.
#if !defined(STREAMING_LOD_USED)
		vec2 uv_ddx = dFdx(uv_interp);
		vec2 uv_ddy = dFdy(uv_interp);
#endif

		if (!gl_HelperInvocation) {
#if defined(STREAMING_LOD_USED)
			// The shader supplied the level itself.
			float footprint_sq = streaming_footprint_sq_from_lod(streaming_lod);
#else
			// Calculate the mip level needed for the current fragment based on UV derivatives.
			float footprint_sq = streaming_footprint_sq(uv_ddx, uv_ddy);
#endif

			// Bitwise NOT inverts the ordering so that smaller footprint_sq (higher quality)
			// maps to larger uint values, allowing atomicMax with a 0-cleared buffer.
			uint required_mip = ~floatBitsToUint(footprint_sq);

			// Reduce atomic contention using subgroup operations.
			// Find maximum inverted mip level across all invocations in the subgroup, then only
			// one invocation performs the atomic write.
			// Right now this assumes all invocations will have the same instance index.
			// If that is not true then probably need a subgroupAllEqual check first + fallback.
			uint subgroup_max_mip = subgroupMax(required_mip);
			if (subgroupElect()) {
				const uint material_feedback_index = instances.data[instance_index].material_feedback_index;
				atomicMax(material_feedback.data[material_feedback_index], subgroup_max_mip);
			}
		}
	}
#endif // MODE_RENDER_DEPTH
#endif // TEXTURE_STREAMING
#endif // UV_USED || STREAMING_LOD_USED

// alpha hash can be used in unison with alpha antialiasing
#ifdef ALPHA_HASH_USED
	vec3 object_pos = (inverse(read_model_matrix) * inv_view_matrix * vec4(vertex, 1.0)).xyz;
#ifdef MODE_RENDER_MATERIAL
	if (alpha < compute_alpha_hash_threshold(object_pos, alpha_hash_scale, scene_data.taa_jitter, scene_data.taa_frame_count)) {
		alpha = 0.0;
	} else {
		alpha = 1.0;
	}
#else
	if (alpha < compute_alpha_hash_threshold(object_pos, alpha_hash_scale, scene_data.taa_jitter, scene_data.taa_frame_count)) {
		discard;
	}
#endif // MODE_RENDER_MATERIAL
#endif // ALPHA_HASH_USED

// If we are not edge antialiasing, we need to remove the output alpha channel from scissor and hash
#if (defined(ALPHA_SCISSOR_USED) || defined(ALPHA_HASH_USED)) && !defined(ALPHA_ANTIALIASING_EDGE_USED) && !defined(MODE_RENDER_MATERIAL)
	alpha = 1.0;
#endif

#ifdef ALPHA_ANTIALIASING_EDGE_USED
// If alpha scissor is used, we must further the edge threshold, otherwise we won't get any edge feather
#ifdef ALPHA_SCISSOR_USED
	alpha_antialiasing_edge = clamp(alpha_scissor_threshold + alpha_antialiasing_edge, 0.0, 1.0);
#endif
	alpha = compute_alpha_antialiasing_edge(alpha, alpha_texture_coordinate, alpha_antialiasing_edge);
#ifdef TEMPORAL_CUTOUT
	// A temporal cut-out (see ShaderData::is_temporal_cutout()) is whole or not there. The cut is three quarters up the
	// soft edge: alpha to coverage also blends what it covers by its alpha, so what it draws is narrower than halfway,
	// and this keeps about that outline (measured on leaf and strand cards, board task 1166).
	if (bool(scene_data.flags & SCENE_DATA_FLAGS_HARD_CUTOUTS)) {
		if (alpha < 0.75) {
			discard;
		}
		alpha = 1.0;
	}
#endif // TEMPORAL_CUTOUT
#endif // ALPHA_ANTIALIASING_EDGE_USED

#ifdef MODE_RENDER_DEPTH
#if defined(USE_OPAQUE_PREPASS) || defined(ALPHA_ANTIALIASING_EDGE_USED)
	if (alpha < scene_data.opaque_prepass_threshold) {
		discard;
	}
#endif // USE_OPAQUE_PREPASS || ALPHA_ANTIALIASING_EDGE_USED
#endif // MODE_RENDER_DEPTH

#endif // !USE_SHADOW_TO_OPACITY

#if defined(NORMAL_MAP_USED)
	normal_map.xy = normal_map.xy * 2.0 - 1.0;
	normal_map.z = sqrt(max(0.0, 1.0 - dot(normal_map.xy, normal_map.xy))); //always ignore Z, as it can be RG packed, Z may be pos/neg, etc.

	// Tangent-space transformation is performed using unnormalized TBN vectors, per MikkTSpace.
	// See: http://www.mikktspace.com/
	normal = normalize(mix(normal, tangent * normal_map.x + binormal * normal_map.y + normal * normal_map.z, normal_map_depth));
#elif defined(NORMAL_USED)
	normal = geo_normal;
#endif // NORMAL_MAP_USED

#ifdef CLEARCOAT_NORMAL_MAP_USED
	{
		vec3 cc_map = vec3(clearcoat_normal_map.xy * 2.0 - 1.0, 0.0);
		cc_map.z = sqrt(max(0.0, 1.0 - dot(cc_map.xy, cc_map.xy)));
		clearcoat_normal = normalize(mix(clearcoat_normal, tangent * cc_map.x + binormal * cc_map.y + clearcoat_normal * cc_map.z, clearcoat_normal_map_depth));
	}
#endif // CLEARCOAT_NORMAL_MAP_USED

#ifdef BENT_NORMAL_MAP_USED
	bent_normal_map.xy = bent_normal_map.xy * 2.0 - 1.0;
	bent_normal_map.z = sqrt(max(0.0, 1.0 - dot(bent_normal_map.xy, bent_normal_map.xy)));

	bent_normal_vector = normalize(tangent * bent_normal_map.x + binormal * bent_normal_map.y + normal * bent_normal_map.z);
#endif

#ifdef LIGHT_ANISOTROPY_USED

	if (anisotropy > 0.01) {
		mat3 rot = mat3(normalize(tangent), normalize(binormal), normal);
		// Make local to space.
		tangent = normalize(rot * vec3(anisotropy_flow.x, anisotropy_flow.y, 0.0));
		binormal = normalize(rot * vec3(-anisotropy_flow.y, anisotropy_flow.x, 0.0));
	}

#endif

#ifdef ENABLE_CLIP_ALPHA
#ifdef MODE_RENDER_MATERIAL
	if (albedo.a < 0.99) {
		// Used for doublepass and shadowmapping.
		albedo.a = 0.0;
		alpha = 0.0;
	} else {
		albedo.a = 1.0;
		alpha = 1.0;
	}
#else
	if (albedo.a < 0.99) {
		//used for doublepass and shadowmapping
		discard;
	}
#endif // MODE_RENDER_MATERIAL
#endif

	/////////////////////// FOG //////////////////////
#ifndef MODE_RENDER_DEPTH

#ifndef FOG_DISABLED
#ifndef CUSTOM_FOG_USED
	// fog must be processed as early as possible and then packed.
	// to maximize VGPR usage
	// Draw "fixed" fog before volumetric fog to ensure volumetric fog can appear in front of the sky.

	if (bool(scene_data.flags & SCENE_DATA_FLAGS_USE_FOG)) {
		fog = fog_process(vertex);
		// Premultiply by opacity and convert opacity to transmittance to match volumetric fog.
		fog.rgb *= fog.a;
		fog.a = 1.0 - fog.a;
	}

	if (implementation_data.volumetric_fog_enabled) {
#ifdef USE_MULTIVIEW
		vec4 volumetric_fog = volumetric_fog_process(combined_uv, -vertex.z);
#else
		vec4 volumetric_fog = volumetric_fog_process(screen_uv, -vertex.z);
#endif
		vec4 res = vec4(0.0);
		if (bool(scene_data.flags & SCENE_DATA_FLAGS_USE_FOG)) {
			//must use the full blending equation here to blend fogs
			if (sc_fog_use_legacy_blending()) {
				res.a = mix(0.0, fog.a, volumetric_fog.a);
				res.rgb = mix(volumetric_fog.rgb, fog.rgb, volumetric_fog.a);
			} else {
				res.a = fog.a * volumetric_fog.a;
				res.rgb = fog.rgb * volumetric_fog.a + volumetric_fog.rgb;
			}
		} else {
			res = volumetric_fog;
			if (sc_fog_use_legacy_blending()) {
				res.rgb *= 1.0 - res.a;
			}
		}
		fog = res;
	}
#else
	// Premultiply by opacity and convert opacity to transmittance to match volumetric fog.
	fog.rgb *= fog.a;
	fog.a = 1.0 - fog.a;
#endif //!CUSTOM_FOG_USED

#if defined(ATMOSPHERE_ENABLED) && !defined(USE_MULTIVIEW)
	// The atmosphere is the farthest medium: every fog in front of it is seen through it.
	if (implementation_data.atmosphere_enabled) {
		vec4 aerial = atmosphere_aerial_process(screen_uv, -vertex.z);
		fog.rgb = fog.rgb * aerial.a + aerial.rgb;
		fog.a *= aerial.a;
	}
#endif

	uint fog_rg = packHalf2x16(fog.rg);
	uint fog_ba = packHalf2x16(fog.ba);

#endif //!FOG_DISABLED
#endif //!MODE_RENDER_DEPTH

	/////////////////////// DECALS ////////////////////////////////

#ifndef MODE_RENDER_DEPTH

#ifdef USE_MULTIVIEW
	uvec2 cluster_pos = uvec2(combined_uv.xy / scene_data.screen_pixel_size) >> implementation_data.cluster_shift;
#else
	uvec2 cluster_pos = uvec2(gl_FragCoord.xy) >> implementation_data.cluster_shift;
#endif
	uint cluster_offset = (implementation_data.cluster_width * cluster_pos.y + cluster_pos.x) * (implementation_data.max_cluster_element_count_div_32 + 32);

	uint cluster_z = uint(clamp((-vertex.z / scene_data.z_far) * 32.0, 0.0, 31.0));

	//used for interpolating anything cluster related
	vec3 vertex_ddx = dFdx(vertex);
	vec3 vertex_ddy = dFdy(vertex);

	{ // process decals

		uint cluster_decal_offset = cluster_offset + implementation_data.cluster_type_size * 3;

		uint item_min;
		uint item_max;
		uint item_from;
		uint item_to;

		cluster_get_item_range(cluster_decal_offset + implementation_data.max_cluster_element_count_div_32 + cluster_z, item_min, item_max, item_from, item_to);

#ifndef CLUSTER_RANGE_PER_INVOCATION // Set where this costs more than it saves, see render_forward_clustered.cpp.
		item_from = subgroupBroadcastFirst(subgroupMin(item_from));
		item_to = subgroupBroadcastFirst(subgroupMax(item_to));
#endif

		for (uint i = item_from; i < item_to; i++) {
			uint mask = cluster_buffer.data[cluster_decal_offset + i];
			mask &= cluster_get_range_clip_mask(i, item_min, item_max);

			uint merged_mask = subgroupBroadcastFirst(subgroupOr(mask));
			while (merged_mask != 0) {
				uint bit = findMSB(merged_mask);
				merged_mask &= ~(1u << bit);

				if (((1u << bit) & mask) == 0) { //do not process if not originally here
					continue;
				}

				uint decal_index = 32 * i + bit;

				if (!bool(decals.data[decal_index].mask & instances.data[instance_index].layer_mask)) {
					continue; //not masked
				}

#ifdef DECAL_VERTEX_USED
				vec3 uv_local = (decals.data[decal_index].xform * vec4(decal_vertex, 1.0)).xyz;
#else
				vec3 uv_local = (decals.data[decal_index].xform * vec4(vertex, 1.0)).xyz;
#endif // DECAL_VERTEX_USED
				if (any(lessThan(uv_local, vec3(0.0, -1.0, 0.0))) || any(greaterThan(uv_local, vec3(1.0)))) {
					continue; //out of decal
				}

				float fade = pow(1.0 - (uv_local.y > 0.0 ? uv_local.y : -uv_local.y), uv_local.y > 0.0 ? decals.data[decal_index].upper_fade : decals.data[decal_index].lower_fade);

				if (decals.data[decal_index].normal_fade > 0.0) {
					fade *= smoothstep(decals.data[decal_index].normal_fade, 1.0, dot(geo_normal, decals.data[decal_index].normal) * 0.5 + 0.5);
				}

				//we need ddx/ddy for mipmaps, so simulate them
				vec2 ddx = (decals.data[decal_index].xform * vec4(vertex_ddx, 0.0)).xz;
				vec2 ddy = (decals.data[decal_index].xform * vec4(vertex_ddy, 0.0)).xz;

				if (decals.data[decal_index].albedo_rect != vec4(0.0)) {
					//has albedo
					vec4 decal_albedo;
					if (sc_decal_use_mipmaps()) {
						decal_albedo = textureGrad(sampler2D(decal_atlas_srgb, decal_sampler), uv_local.xz * decals.data[decal_index].albedo_rect.zw + decals.data[decal_index].albedo_rect.xy, ddx * decals.data[decal_index].albedo_rect.zw, ddy * decals.data[decal_index].albedo_rect.zw);
					} else {
						decal_albedo = textureLod(sampler2D(decal_atlas_srgb, decal_sampler), uv_local.xz * decals.data[decal_index].albedo_rect.zw + decals.data[decal_index].albedo_rect.xy, 0.0);
					}
					decal_albedo *= decals.data[decal_index].modulate;
					decal_albedo.a *= fade;
					albedo = mix(albedo, decal_albedo.rgb, decal_albedo.a * decals.data[decal_index].albedo_mix);

					if (decals.data[decal_index].normal_rect != vec4(0.0)) {
						vec3 decal_normal;
						if (sc_decal_use_mipmaps()) {
							decal_normal = textureGrad(sampler2D(decal_atlas, decal_sampler), uv_local.xz * decals.data[decal_index].normal_rect.zw + decals.data[decal_index].normal_rect.xy, ddx * decals.data[decal_index].normal_rect.zw, ddy * decals.data[decal_index].normal_rect.zw).xyz;
						} else {
							decal_normal = textureLod(sampler2D(decal_atlas, decal_sampler), uv_local.xz * decals.data[decal_index].normal_rect.zw + decals.data[decal_index].normal_rect.xy, 0.0).xyz;
						}
						decal_normal.xy = decal_normal.xy * vec2(2.0, -2.0) - vec2(1.0, -1.0); //users prefer flipped y normal maps in most authoring software
						decal_normal.z = sqrt(max(0.0, 1.0 - dot(decal_normal.xy, decal_normal.xy)));
						//convert to view space, use xzy because y is up
						decal_normal = (decals.data[decal_index].normal_xform * decal_normal.xzy).xyz;

						normal = normalize(mix(normal, decal_normal, decal_albedo.a));
					}

					if (decals.data[decal_index].orm_rect != vec4(0.0)) {
						vec3 decal_orm;
						if (sc_decal_use_mipmaps()) {
							decal_orm = textureGrad(sampler2D(decal_atlas, decal_sampler), uv_local.xz * decals.data[decal_index].orm_rect.zw + decals.data[decal_index].orm_rect.xy, ddx * decals.data[decal_index].orm_rect.zw, ddy * decals.data[decal_index].orm_rect.zw).xyz;
						} else {
							decal_orm = textureLod(sampler2D(decal_atlas, decal_sampler), uv_local.xz * decals.data[decal_index].orm_rect.zw + decals.data[decal_index].orm_rect.xy, 0.0).xyz;
						}
						ao = mix(ao, decal_orm.r, decal_albedo.a);
						roughness = mix(roughness, decal_orm.g, decal_albedo.a);
						metallic = mix(metallic, decal_orm.b, decal_albedo.a);
					}
				}

				if (decals.data[decal_index].emission_rect != vec4(0.0)) {
					//emission is additive, so its independent from albedo
					if (sc_decal_use_mipmaps()) {
						emission += textureGrad(sampler2D(decal_atlas_srgb, decal_sampler), uv_local.xz * decals.data[decal_index].emission_rect.zw + decals.data[decal_index].emission_rect.xy, ddx * decals.data[decal_index].emission_rect.zw, ddy * decals.data[decal_index].emission_rect.zw).xyz * decals.data[decal_index].modulate.rgb * decals.data[decal_index].emission_energy * fade;
					} else {
						emission += textureLod(sampler2D(decal_atlas_srgb, decal_sampler), uv_local.xz * decals.data[decal_index].emission_rect.zw + decals.data[decal_index].emission_rect.xy, 0.0).xyz * decals.data[decal_index].modulate.rgb * decals.data[decal_index].emission_energy * fade;
					}
				}
			}
		}
	}

	//pack albedo until needed again, saves 2 VGPRs in the meantime

#endif //not render depth
	/////////////////////// WEATHER ///////////////////////////////

#if defined(WEATHER_ENABLED) && defined(NORMAL_USED) && !defined(WETNESS_DISABLED) && !defined(MODE_UNSHADED) && !defined(MODE_RENDER_MATERIAL) && !defined(MODE_RENDER_SDF) && (!defined(MODE_RENDER_DEPTH) || defined(MODE_RENDER_NORMAL_ROUGHNESS))
	// Wet surfaces. A uniform branch: with the weather off nothing here runs and nothing changes. An instance on one of
	// the dry layers is left alone, and so is most of an alpha-blended surface.
	if (implementation_data.weather_enabled && (instances.data[instance_index].layer_mask & implementation_data.weather_dry_layers) == 0u) {
		vec3 wet_albedo = albedo;
		float wet_roughness = roughness;
		float wet_metallic = metallic;
		float wet_specular = specular;
		vec3 wet_normal = normal;
		weather_apply(wet_albedo, wet_roughness, wet_metallic, wet_specular, wet_normal, geo_normal, vertex, inv_view_matrix, read_view_matrix);
		float wet_weight = smoothstep(0.9, 1.0, alpha);
		if (implementation_data.weather_volume_count > 0u) {
			wet_weight *= 1.0 - weather_dry_volume((inv_view_matrix * vec4(vertex, 1.0)).xyz);
		}
		albedo = mix(albedo, wet_albedo, wet_weight);
		roughness = mix(roughness, wet_roughness, wet_weight);
		metallic = mix(metallic, wet_metallic, wet_weight);
		specular = mix(specular, wet_specular, wet_weight);
		normal = normalize(mix(normal, wet_normal, wet_weight));
	}
#endif

	/////////////////////// LIGHTING //////////////////////////////

#ifdef NORMAL_USED
	if (bool(scene_data.flags & SCENE_DATA_FLAGS_USE_ROUGHNESS_LIMITER)) {
		//https://www.jp.square-enix.com/tech/library/pdf/ImprovedGeometricSpecularAA.pdf
		float roughness2 = roughness * roughness;
		vec3 dndu = dFdx(normal), dndv = dFdy(normal);
		float variance = scene_data.roughness_limiter_amount * (dot(dndu, dndu) + dot(dndv, dndv));
		float kernelRoughness2 = min(2.0 * variance, scene_data.roughness_limiter_limit); //limit effect
		float filteredRoughness2 = min(1.0, roughness2 + kernelRoughness2);
		roughness = sqrt(filteredRoughness2);

		// Reject very small roughness values. Lack of precision can collapse
		// roughness^4 to 0 in GGX specular equations and cause divisions by zero.
		if (roughness < 0.00000001) {
			roughness = 0.0;
		}
	}
#endif
	//apply energy conservation

	vec3 direct_specular_light = vec3(0.0, 0.0, 0.0);
	vec3 indirect_specular_light = vec3(0.0, 0.0, 0.0);
	vec3 diffuse_light = vec3(0.0, 0.0, 0.0);
	vec3 ambient_light = vec3(0.0, 0.0, 0.0);
#if defined(LIGHT_CLEARCOAT_LAYER_USED) && !defined(MODE_RENDER_DEPTH) && !defined(MODE_UNSHADED)
	cc_layer_absorption = pow(max(vec3(clearcoat_tint), vec3(1e-4)), vec3(max(clearcoat_thickness, 0.0)));
	{
		// A rough coat blurs what is under it: OpenPBR's roughening, r' = (r^4 + 2 r_coat^4)^(1/4). r_coat^4 is the
		// coat's GGX alpha squared, and its alpha here is the one its own lobe uses.
		float coat_alpha = mix(0.001, 0.1, clearcoat_roughness);
		float r2 = roughness * roughness;
		float widened = sqrt(sqrt(min(1.0, r2 * r2 + 2.0 * coat_alpha * coat_alpha)));
		roughness = mix(roughness, widened, clearcoat);
	}
#endif // LIGHT_CLEARCOAT_LAYER_USED
#if defined(LIGHT_SHEEN_USED) && !defined(MODE_RENDER_DEPTH) && !defined(MODE_UNSHADED)
	sheen_setup(sheen, sheen_color, sheen_roughness, clamp(dot(normal, view), 0.0, 1.0));
#endif
#if defined(LIGHT_IRIDESCENCE_USED) && !defined(MODE_RENDER_DEPTH) && !defined(MODE_UNSHADED)
	{
		vec3 irid_f0 = F0(metallic, specular, albedo);
#ifdef LIGHT_CLEARCOAT_USED
		irid_f0 = mix(irid_f0, f0_Clear_Coat_To_Surface(irid_f0), clearcoat);
#endif
		iridescence_setup(iridescence, iridescence_ior, iridescence_thickness, vec3(irid_f0), float(dot(normal, view)));
	}
#endif

#ifndef MODE_UNSHADED
	// Used in regular draw pass and when drawing SDFs for SDFGI and materials for VoxelGI.
	emission *= scene_data.emissive_exposure_normalization;
#endif

#if !defined(MODE_RENDER_DEPTH) && !defined(MODE_UNSHADED)

#ifndef AMBIENT_LIGHT_DISABLED
// Use bent normal for indirect lighting where possible
#ifdef BENT_NORMAL_MAP_USED
	vec3 indirect_normal = bent_normal_vector;
#else
	vec3 indirect_normal = normal;
#endif

	// Where the sky ambient is read from. With GTAO's bent normals (opaque surfaces only, whose depth they were made
	// from) it leans towards the open side; a material's own bent normal map is kept on top.
	vec3 ambient_normal = indirect_normal;
	bool use_screen_bent_normal = bool(ss_effects_flags & SCREEN_SPACE_EFFECTS_FLAGS_USE_BENT_NORMALS);
	if (use_screen_bent_normal) {
#ifdef USE_MULTIVIEW
		vec2 bent_encoded = textureLod(sampler2DArray(ao_buffer, SAMPLER_LINEAR_CLAMP), vec3(screen_uv, ViewIndex), 0.0).gb * 2.0 - 1.0;
#else
		vec2 bent_encoded = textureLod(sampler2D(ao_buffer, SAMPLER_LINEAR_CLAMP), screen_uv, 0.0).gb * 2.0 - 1.0;
#endif
		// Octahedral decode, as effects/gtao.glsl encodes it.
		vec3 screen_bent_normal = vec3(bent_encoded, 1.0 - abs(bent_encoded.x) - abs(bent_encoded.y));
		float unfold = max(-screen_bent_normal.z, 0.0);
		screen_bent_normal.xy += vec2(screen_bent_normal.x >= 0.0 ? -unfold : unfold, screen_bent_normal.y >= 0.0 ? -unfold : unfold);
		ambient_normal = normalize(indirect_normal + normalize(screen_bent_normal) - normal);
	}

	if (bool(scene_data.flags & SCENE_DATA_FLAGS_USE_REFLECTION_CUBEMAP)) {
#ifdef LIGHT_ANISOTROPY_USED
		// https://google.github.io/filament/Filament.html#lighting/imagebasedlights/anisotropy
		vec3 anisotropic_direction = anisotropy >= 0.0 ? binormal : tangent;
		vec3 anisotropic_tangent = cross(anisotropic_direction, view);
		vec3 anisotropic_normal = cross(anisotropic_tangent, anisotropic_direction);
		vec3 bent_normal = normalize(mix(normal, anisotropic_normal, abs(anisotropy) * clamp(5.0 * roughness, 0.0, 1.0)));
		vec3 ref_vec = reflect(-view, bent_normal);
		ref_vec = mix(ref_vec, bent_normal, roughness * roughness);
#else
		vec3 ref_vec = reflect(-view, normal);
		ref_vec = mix(ref_vec, normal, roughness * roughness);
#endif

		float horizon = min(1.0 + dot(ref_vec, normal), 1.0);
		ref_vec = scene_data.radiance_inverse_xform * ref_vec;

#ifdef USE_RADIANCE_OCTMAP_ARRAY

		float roughness_lod, blend;

		roughness_lod = floor(sqrt(roughness) * MAX_ROUGHNESS_LOD);
		blend = sqrt(roughness) * MAX_ROUGHNESS_LOD - roughness_lod;

		float ref_lod = vec3_to_oct_lod(dFdx(ref_vec), dFdy(ref_vec), scene_data_block.data.radiance_pixel_size);
		vec2 ref_uv = vec3_to_oct_with_border(ref_vec, vec2(scene_data_block.data.radiance_border_size, 1.0 - scene_data_block.data.radiance_border_size * 2.0));
		vec3 indirect_sample_a = textureLod(sampler2DArray(radiance_octmap, DEFAULT_SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP), vec3(ref_uv, roughness_lod), ref_lod).rgb;
		vec3 indirect_sample_b = textureLod(sampler2DArray(radiance_octmap, DEFAULT_SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP), vec3(ref_uv, roughness_lod + 1), ref_lod).rgb;
		indirect_specular_light = mix(indirect_sample_a, indirect_sample_b, blend);

#else
		float roughness_lod = sqrt(roughness) * MAX_ROUGHNESS_LOD;
		vec2 ref_uv = vec3_to_oct_with_border(ref_vec, vec2(scene_data_block.data.radiance_border_size, 1.0 - scene_data_block.data.radiance_border_size * 2.0));
		indirect_specular_light = textureLod(sampler2D(radiance_octmap, DEFAULT_SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP), ref_uv, roughness_lod).rgb;

#endif //USE_RADIANCE_OCTMAP_ARRAY
		indirect_specular_light *= scene_data.IBL_exposure_normalization;
		indirect_specular_light *= horizon * horizon;
		indirect_specular_light *= scene_data.ambient_light_color_energy.a;
	} else if (bool(scene_data.flags & SCENE_DATA_FLAGS_USE_REFLECTION_COLOR)) {
		indirect_specular_light = scene_data.reflection_color.rgb;
	}

#if defined(CUSTOM_RADIANCE_USED)
	indirect_specular_light = mix(indirect_specular_light, custom_radiance.rgb, custom_radiance.a);
#endif

#ifndef USE_LIGHTMAP
	//lightmap overrides everything
	if (bool(scene_data.flags & SCENE_DATA_FLAGS_USE_AMBIENT_LIGHT)) {
		ambient_light = scene_data.ambient_light_color_energy.rgb;

		if (bool(scene_data.flags & SCENE_DATA_FLAGS_USE_AMBIENT_CUBEMAP)) {
			vec3 ambient_dir = scene_data.radiance_inverse_xform * ambient_normal;
#ifdef USE_RADIANCE_OCTMAP_ARRAY
			float ambient_lod = vec3_to_oct_lod(dFdx(ambient_dir), dFdy(ambient_dir), scene_data_block.data.radiance_pixel_size);
			vec2 ambient_uv = vec3_to_oct_with_border(ambient_dir, vec2(scene_data_block.data.radiance_border_size, 1.0 - scene_data_block.data.radiance_border_size * 2.0));
			vec3 cubemap_ambient = textureLod(sampler2DArray(radiance_octmap, DEFAULT_SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP), vec3(ambient_uv, MAX_ROUGHNESS_LOD), ambient_lod).rgb;
#else
			float roughness_lod = MAX_ROUGHNESS_LOD;
			vec2 ambient_uv = vec3_to_oct_with_border(ambient_dir, vec2(scene_data_block.data.radiance_border_size, 1.0 - scene_data_block.data.radiance_border_size * 2.0));
			vec3 cubemap_ambient = textureLod(sampler2D(radiance_octmap, DEFAULT_SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP), ambient_uv, roughness_lod).rgb;
#endif //USE_RADIANCE_OCTMAP_ARRAY
			cubemap_ambient *= scene_data.IBL_exposure_normalization;
			ambient_light = mix(ambient_light, cubemap_ambient * scene_data.ambient_light_color_energy.a, scene_data.ambient_color_sky_mix);
		}
	}
#endif // USE_LIGHTMAP
#if defined(CUSTOM_IRRADIANCE_USED)
	ambient_light = mix(ambient_light, custom_irradiance.rgb, custom_irradiance.a);
#endif

#ifdef LIGHT_CLEARCOAT_USED
	vec3 cc_specular_light = vec3(0.0);
	vec3 cc_ref_vec = vec3(0.0);

	if (bool(scene_data.flags & SCENE_DATA_FLAGS_USE_REFLECTION_CUBEMAP)) {
		cc_ref_vec = reflect(-view, clearcoat_normal);
		cc_ref_vec = mix(cc_ref_vec, clearcoat_normal, mix(0.001, 0.1, clearcoat_roughness));

		vec3 cc_radiance_ref_vec = scene_data.radiance_inverse_xform * cc_ref_vec;
		float roughness_lod = sqrt(mix(0.001, 0.1, clearcoat_roughness)) * MAX_ROUGHNESS_LOD;
#ifdef USE_RADIANCE_OCTMAP_ARRAY

		float lod, blend;
		lod = floor(roughness_lod);
		blend = roughness_lod - lod;

		float ref_lod = vec3_to_oct_lod(dFdx(cc_radiance_ref_vec), dFdy(cc_radiance_ref_vec), scene_data_block.data.radiance_pixel_size);
		vec2 ref_uv = vec3_to_oct_with_border(cc_radiance_ref_vec, vec2(scene_data_block.data.radiance_border_size, 1.0 - scene_data_block.data.radiance_border_size * 2.0));
		vec3 clearcoat_sample_a = textureLod(sampler2DArray(radiance_octmap, DEFAULT_SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP), vec3(ref_uv, lod), ref_lod).rgb;
		vec3 clearcoat_sample_b = textureLod(sampler2DArray(radiance_octmap, DEFAULT_SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP), vec3(ref_uv, lod + 1), ref_lod).rgb;
		vec3 clearcoat_light = mix(clearcoat_sample_a, clearcoat_sample_b, blend);

#else
		vec2 ref_uv = vec3_to_oct_with_border(cc_radiance_ref_vec, vec2(scene_data_block.data.radiance_border_size, 1.0 - scene_data_block.data.radiance_border_size * 2.0));
		vec3 clearcoat_light = textureLod(sampler2D(radiance_octmap, DEFAULT_SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP), ref_uv, roughness_lod).rgb;

#endif //USE_RADIANCE_OCTMAP_ARRAY
		cc_specular_light += clearcoat_light * scene_data.IBL_exposure_normalization * scene_data.ambient_light_color_energy.a;
	} else if (bool(scene_data.flags & SCENE_DATA_FLAGS_USE_REFLECTION_COLOR)) {
		cc_specular_light = scene_data.reflection_color.rgb;
	}
#endif // LIGHT_CLEARCOAT_USED
#endif // !AMBIENT_LIGHT_DISABLED
#endif //!defined(MODE_RENDER_DEPTH) && !defined(MODE_UNSHADED)

	//radiance

#if !defined(MODE_RENDER_DEPTH) && !defined(MODE_UNSHADED)
	// Micro shadows read the material's own AO (texture and decals), not SSAO, as HDRP does in its forward path.
	// Declared outside the GI block: the directional light reads it under ambient_light_disabled too.
	float micro_shadow_ao = ao;
#endif

/// GI ///
#if !defined(MODE_RENDER_DEPTH) && !defined(MODE_UNSHADED)
#ifndef AMBIENT_LIGHT_DISABLED
#ifdef USE_LIGHTMAP

	//lightmap
	if (bool(instances.data[instance_index].flags & INSTANCE_FLAGS_USE_LIGHTMAP_CAPTURE)) { //has lightmap capture
		uint index = instances.data[instance_index].gi_offset;

		// The world normal.
		vec3 wnormal = mat3(inv_view_matrix) * indirect_normal;

		// The SH coefficients used for evaluating diffuse data from SH probes.
		const float c[5] = float[](
				0.886227, // l0 				sqrt(1.0/(4.0*PI)) 	* PI
				1.023327, // l1 				sqrt(3.0/(4.0*PI)) 	* PI*2.0/3.0
				0.858086, // l2n2, l2n1, l2p1	sqrt(15.0/(4.0*PI)) * PI*1.0/4.0
				0.247708, // l20 				sqrt(5.0/(16.0*PI)) * PI*1.0/4.0
				0.429043 // l2p2 				sqrt(15.0/(16.0*PI))* PI*1.0/4.0
		);

		ambient_light += (c[0] * lightmap_captures.data[index].sh[0].rgb +
				c[1] * lightmap_captures.data[index].sh[1].rgb * wnormal.y +
				c[1] * lightmap_captures.data[index].sh[2].rgb * wnormal.z +
				c[1] * lightmap_captures.data[index].sh[3].rgb * wnormal.x +
				c[2] * lightmap_captures.data[index].sh[4].rgb * wnormal.x * wnormal.y +
				c[2] * lightmap_captures.data[index].sh[5].rgb * wnormal.y * wnormal.z +
				c[3] * lightmap_captures.data[index].sh[6].rgb * (3.0 * wnormal.z * wnormal.z - 1.0) +
				c[2] * lightmap_captures.data[index].sh[7].rgb * wnormal.x * wnormal.z +
				c[4] * lightmap_captures.data[index].sh[8].rgb * (wnormal.x * wnormal.x - wnormal.y * wnormal.y));

	} else if (bool(instances.data[instance_index].flags & INSTANCE_FLAGS_USE_LIGHTMAP)) { // has actual lightmap
		bool uses_sh = bool(instances.data[instance_index].flags & INSTANCE_FLAGS_USE_SH_LIGHTMAP);
		uint ofs = instances.data[instance_index].gi_offset & 0xFFFF;
		uint slice = instances.data[instance_index].gi_offset >> 16;
		vec3 uvw;
		uvw.xy = uv2 * instances.data[instance_index].lightmap_uv_scale.zw + instances.data[instance_index].lightmap_uv_scale.xy;
		uvw.z = float(slice);

		if (uses_sh) {
			uvw.z *= 4.0; //SH textures use 4 times more data
			vec3 lm_light_l0;
			vec3 lm_light_l1n1;
			vec3 lm_light_l1_0;
			vec3 lm_light_l1p1;

			if (sc_use_lightmap_bicubic_filter()) {
				lm_light_l0 = texture_array_bicubic(lightmap_textures[ofs], uvw + vec3(0.0, 0.0, 0.0), lightmaps.data[ofs].light_texture_size).rgb;
				lm_light_l1n1 = (texture_array_bicubic(lightmap_textures[ofs], uvw + vec3(0.0, 0.0, 1.0), lightmaps.data[ofs].light_texture_size).rgb - vec3(0.5)) * 2.0;
				lm_light_l1_0 = (texture_array_bicubic(lightmap_textures[ofs], uvw + vec3(0.0, 0.0, 2.0), lightmaps.data[ofs].light_texture_size).rgb - vec3(0.5)) * 2.0;
				lm_light_l1p1 = (texture_array_bicubic(lightmap_textures[ofs], uvw + vec3(0.0, 0.0, 3.0), lightmaps.data[ofs].light_texture_size).rgb - vec3(0.5)) * 2.0;
			} else {
				lm_light_l0 = textureLod(sampler2DArray(lightmap_textures[ofs], SAMPLER_LINEAR_CLAMP), uvw + vec3(0.0, 0.0, 0.0), 0.0).rgb;
				lm_light_l1n1 = (textureLod(sampler2DArray(lightmap_textures[ofs], SAMPLER_LINEAR_CLAMP), uvw + vec3(0.0, 0.0, 1.0), 0.0).rgb - vec3(0.5)) * 2.0;
				lm_light_l1_0 = (textureLod(sampler2DArray(lightmap_textures[ofs], SAMPLER_LINEAR_CLAMP), uvw + vec3(0.0, 0.0, 2.0), 0.0).rgb - vec3(0.5)) * 2.0;
				lm_light_l1p1 = (textureLod(sampler2DArray(lightmap_textures[ofs], SAMPLER_LINEAR_CLAMP), uvw + vec3(0.0, 0.0, 3.0), 0.0).rgb - vec3(0.5)) * 2.0;
			}

			mat3 normal_xform = mat3(lightmaps.data[ofs].normal_xform_and_specular_intensity);
			vec3 n = normalize(normal_xform * indirect_normal);
			float en = lightmaps.data[ofs].exposure_normalization;

			vec3 sh_light = lm_light_l0;
			sh_light += lm_light_l0 * lm_light_l1n1 * n.y * 4.0;
			sh_light += lm_light_l0 * lm_light_l1_0 * n.z * 4.0;
			sh_light += lm_light_l0 * lm_light_l1p1 * n.x * 4.0;
			sh_light *= lightmaps.data[ofs].exposure_normalization;
			ambient_light += sh_light;

			if (sc_use_lightmap_specular()) {
				// fake specular light to create some direct light specular lobes for directional lightmaps.
				// https://media.contentapi.ea.com/content/dam/eacom/frostbite/files/gdc2018-precomputedgiobalilluminationinfrostbite.pdf (slides 66-71)
				const vec3 luminance_weights = vec3(0.2126, 0.7152, 0.0722);
				vec3 l1 = vec3(
						dot(lm_light_l0 * lm_light_l1p1, luminance_weights),
						dot(lm_light_l0 * lm_light_l1n1, luminance_weights),
						dot(lm_light_l0 * lm_light_l1_0, luminance_weights));
				float l1_len = length(l1);
				float l0_luminance = dot(lm_light_l0, luminance_weights);

				if (l1_len > 1e-5 && l0_luminance > 1e-5) {
					vec3 lightmap_direction = l1 / l1_len;
					vec3 L_view = normalize(lightmap_direction * normal_xform);
					float NdotL = max(dot(normal, L_view), 0.0);

					if (NdotL > 1e-4) {
						vec3 specular_lightmap_normal = normalize(normal_xform * normal);
						vec3 specular_irradiance = lm_light_l0;
						specular_irradiance += lm_light_l0 * lm_light_l1n1 * specular_lightmap_normal.y * 4.0;
						specular_irradiance += lm_light_l0 * lm_light_l1_0 * specular_lightmap_normal.z * 4.0;
						specular_irradiance += lm_light_l0 * lm_light_l1p1 * specular_lightmap_normal.x * 4.0;
						specular_irradiance *= lightmaps.data[ofs].exposure_normalization;
						vec3 specular_light_color = max(specular_irradiance, vec3(0.0)) / max(NdotL, 0.1);

						vec3 f0 = F0(metallic, specular, albedo);

						vec3 diffuse_light_discarded = diffuse_light;
						float directionality = clamp(l1_len / l0_luminance, 0.0, 1.0);
						float specular_intensity = directionality * lightmaps.data[ofs].normal_xform_and_specular_intensity[0][3] * 2.0;

						light_compute(normal, L_view, view, 0.0, specular_light_color, true, 1.0, f0, roughness, metallic, specular_intensity, albedo, alpha, screen_uv, energy_compensation,
#ifdef LIGHT_BACKLIGHT_USED
								backlight,
#endif
#ifdef LIGHT_TRANSMITTANCE_USED
								transmittance_color,
								transmittance_depth,
								transmittance_boost,
								0.0,
#endif
#ifdef LIGHT_RIM_USED
								rim, rim_tint,
#endif
#ifdef LIGHT_CLEARCOAT_USED
								clearcoat, clearcoat_roughness, clearcoat_normal,
#endif // LIGHT_CLEARCOAT_USED
#ifdef LIGHT_ANISOTROPY_USED
								binormal,
								tangent, anisotropy,
#endif
								diffuse_light_discarded,
								direct_specular_light);
					}
				}
			}

		} else {
			if (sc_use_lightmap_bicubic_filter()) {
				ambient_light += texture_array_bicubic(lightmap_textures[ofs], uvw, lightmaps.data[ofs].light_texture_size).rgb * lightmaps.data[ofs].exposure_normalization;
			} else {
				ambient_light += textureLod(sampler2DArray(lightmap_textures[ofs], SAMPLER_LINEAR_CLAMP), uvw, 0.0).rgb * lightmaps.data[ofs].exposure_normalization;
			}
		}
	}
#else

	if (sc_use_forward_gi() && bool(instances.data[instance_index].flags & INSTANCE_FLAGS_USE_SDFGI)) { //has lightmap capture

		//make vertex orientation the world one, but still align to camera
		vec3 cam_pos = mat3(inv_view_matrix) * vertex;
		vec3 cam_normal = mat3(inv_view_matrix) * indirect_normal;
		vec3 cam_reflection = mat3(inv_view_matrix) * reflect(-view, indirect_normal);

		//apply y-mult
		cam_pos.y *= sdfgi.y_mult;
		cam_normal.y *= sdfgi.y_mult;
		cam_normal = normalize(cam_normal);
		cam_reflection.y *= sdfgi.y_mult;
		cam_normal = normalize(cam_normal);
		cam_reflection = normalize(cam_reflection);

		vec4 light_accum = vec4(0.0);
		float weight_accum = 0.0;

		vec4 light_blend_accum = vec4(0.0);
		float weight_blend_accum = 0.0;

		float blend = -1.0;

		// helper constants, compute once

		uint cascade = 0xFFFFFFFF;
		vec3 cascade_pos;
		vec3 cascade_normal;

		for (uint i = 0; i < sdfgi.max_cascades; i++) {
			cascade_pos = (cam_pos - sdfgi.cascades[i].position) * sdfgi.cascades[i].to_probe;

			if (any(lessThan(cascade_pos, vec3(0.0))) || any(greaterThanEqual(cascade_pos, sdfgi.cascade_probe_size))) {
				continue; //skip cascade
			}

			cascade = i;
			break;
		}

		if (cascade < SDFGI_MAX_CASCADES) {
			bool use_specular = true;
			float blend;
			vec3 diffuse, specular;
			sdfgi_process(cascade, cascade_pos, cam_pos, cam_normal, cam_reflection, use_specular, roughness, diffuse, specular, blend);

			if (blend > 0.0) {
				//blend
				if (cascade == sdfgi.max_cascades - 1) {
					diffuse = mix(diffuse, ambient_light, blend);
					if (use_specular) {
						indirect_specular_light = mix(specular, indirect_specular_light, blend);
					}
				} else {
					vec3 diffuse2, specular2;
					float blend2;
					cascade_pos = (cam_pos - sdfgi.cascades[cascade + 1].position) * sdfgi.cascades[cascade + 1].to_probe;
					sdfgi_process(cascade + 1, cascade_pos, cam_pos, cam_normal, cam_reflection, use_specular, roughness, diffuse2, specular2, blend2);
					diffuse = mix(diffuse, diffuse2, blend);
					if (use_specular) {
						specular = mix(specular, specular2, blend);
					}
				}
			}

			ambient_light = diffuse;
			if (use_specular) {
				indirect_specular_light = specular;
			}
		}
	}

	if (sc_use_forward_gi() && bool(instances.data[instance_index].flags & INSTANCE_FLAGS_USE_VOXEL_GI)) { // process voxel_gi_instances
		uint index1 = instances.data[instance_index].gi_offset & 0xFFFF;
		// Make vertex orientation the world one, but still align to camera.
		vec3 cam_pos = mat3(inv_view_matrix) * vertex;
		vec3 cam_normal = mat3(inv_view_matrix) * indirect_normal;
		vec3 ref_vec = mat3(inv_view_matrix) * normalize(reflect(-view, indirect_normal));

		//find arbitrary tangent and bitangent, then build a matrix
		vec3 v0 = abs(cam_normal.z) < 0.999 ? vec3(0.0, 0.0, 1.0) : vec3(0.0, 1.0, 0.0);
		vec3 tangent = normalize(cross(v0, cam_normal));
		vec3 bitangent = normalize(cross(tangent, cam_normal));
		mat3 normal_mat = mat3(tangent, bitangent, cam_normal);

		vec4 amb_accum = vec4(0.0);
		vec4 spec_accum = vec4(0.0);
		voxel_gi_compute(index1, cam_pos, cam_normal, ref_vec, normal_mat, roughness * roughness, ambient_light, indirect_specular_light, spec_accum, amb_accum);

		uint index2 = instances.data[instance_index].gi_offset >> 16;

		if (index2 != 0xFFFF) {
			voxel_gi_compute(index2, cam_pos, cam_normal, ref_vec, normal_mat, roughness * roughness, ambient_light, indirect_specular_light, spec_accum, amb_accum);
		}

		// Outside every probe's volume nothing accumulates: the flat ambient and the sky reflection stay, as with
		// the GI buffers the opaque pass reads, rather than turning black.
		if (amb_accum.a > 0.0) {
			ambient_light = amb_accum.rgb / amb_accum.a;
		}

		if (spec_accum.a > 0.0) {
			indirect_specular_light = spec_accum.rgb / spec_accum.a;
		}
	}

	if (!sc_use_forward_gi() && bool(instances.data[instance_index].flags & INSTANCE_FLAGS_USE_GI_BUFFERS)) { //use GI buffers

		vec2 coord;

		if (implementation_data.gi_upscale_for_msaa) {
			vec2 base_coord = screen_uv;
			vec2 closest_coord = base_coord;
#ifdef USE_MULTIVIEW
			float closest_ang = dot(indirect_normal, normalize(textureLod(sampler2DArray(normal_roughness_buffer, SAMPLER_LINEAR_CLAMP), vec3(base_coord, ViewIndex), 0.0).xyz * 2.0 - 1.0));
#else // USE_MULTIVIEW
			float closest_ang = dot(indirect_normal, normalize(textureLod(sampler2D(normal_roughness_buffer, SAMPLER_LINEAR_CLAMP), base_coord, 0.0).xyz * 2.0 - 1.0));
#endif // USE_MULTIVIEW

			for (int i = 0; i < 4; i++) {
				const vec2 neighbors[4] = vec2[](vec2(-1, 0), vec2(1, 0), vec2(0, -1), vec2(0, 1));
				vec2 neighbour_coord = base_coord + neighbors[i] * scene_data.screen_pixel_size;
#ifdef USE_MULTIVIEW
				float neighbour_ang = dot(indirect_normal, normalize(textureLod(sampler2DArray(normal_roughness_buffer, SAMPLER_LINEAR_CLAMP), vec3(neighbour_coord, ViewIndex), 0.0).xyz * 2.0 - 1.0));
#else // USE_MULTIVIEW
				float neighbour_ang = dot(indirect_normal, normalize(textureLod(sampler2D(normal_roughness_buffer, SAMPLER_LINEAR_CLAMP), neighbour_coord, 0.0).xyz * 2.0 - 1.0));
#endif // USE_MULTIVIEW
				if (neighbour_ang > closest_ang) {
					closest_ang = neighbour_ang;
					closest_coord = neighbour_coord;
				}
			}

			coord = closest_coord;

		} else {
			coord = screen_uv;
		}

#ifdef USE_MULTIVIEW
		vec4 buffer_ambient = textureLod(sampler2DArray(ambient_buffer, SAMPLER_LINEAR_CLAMP), vec3(coord, ViewIndex), 0.0);
		vec4 buffer_reflection = textureLod(sampler2DArray(reflection_buffer, SAMPLER_LINEAR_CLAMP), vec3(coord, ViewIndex), 0.0);
#else // USE_MULTIVIEW
		vec4 buffer_ambient = textureLod(sampler2D(ambient_buffer, SAMPLER_LINEAR_CLAMP), coord, 0.0);
		vec4 buffer_reflection = textureLod(sampler2D(reflection_buffer, SAMPLER_LINEAR_CLAMP), coord, 0.0);
#endif // USE_MULTIVIEW

		ambient_light = mix(ambient_light, buffer_ambient.rgb, buffer_ambient.a);
		indirect_specular_light = mix(indirect_specular_light, buffer_reflection.rgb, buffer_reflection.a);
	}
#endif // !USE_LIGHTMAP

	if (bool(ss_effects_flags & SCREEN_SPACE_EFFECTS_FLAGS_USE_SSAO)) {
#ifdef USE_MULTIVIEW
		float ssao = texture(sampler2DArray(ao_buffer, SAMPLER_LINEAR_CLAMP), vec3(screen_uv, ViewIndex)).r;
#else
		float ssao = texture(sampler2D(ao_buffer, SAMPLER_LINEAR_CLAMP), screen_uv).r;
#endif
		ao = min(ao, ssao);
		ao_light_affect = mix(ao_light_affect, max(ao_light_affect, implementation_data.ssao_light_affect), implementation_data.ssao_ao_affect);
	}

	{ // process reflections

		vec4 reflection_accum = vec4(0.0, 0.0, 0.0, 0.0);
		vec4 ambient_accum = vec4(0.0, 0.0, 0.0, 0.0);
#ifdef LIGHT_CLEARCOAT_USED
		vec4 cc_reflection_accum = vec4(0.0, 0.0, 0.0, 0.0);
#endif

		uint cluster_reflection_offset = cluster_offset + implementation_data.cluster_type_size * 4;

		uint item_min;
		uint item_max;
		uint item_from;
		uint item_to;

		cluster_get_item_range(cluster_reflection_offset + implementation_data.max_cluster_element_count_div_32 + cluster_z, item_min, item_max, item_from, item_to);

#ifndef CLUSTER_RANGE_PER_INVOCATION // Set where this costs more than it saves, see render_forward_clustered.cpp.
		item_from = subgroupBroadcastFirst(subgroupMin(item_from));
		item_to = subgroupBroadcastFirst(subgroupMax(item_to));
#endif

#ifdef LIGHT_ANISOTROPY_USED
		// https://google.github.io/filament/Filament.html#lighting/imagebasedlights/anisotropy
		vec3 anisotropic_direction = anisotropy >= 0.0 ? binormal : tangent;
		vec3 anisotropic_tangent = cross(anisotropic_direction, view);
		vec3 anisotropic_normal = cross(anisotropic_tangent, anisotropic_direction);
		vec3 bent_normal = normalize(mix(normal, anisotropic_normal, abs(anisotropy) * clamp(5.0 * roughness, 0.0, 1.0)));
#else
		vec3 bent_normal = normal;
#endif
		vec3 ref_vec = normalize(reflect(-view, bent_normal));
		// Interpolate between mirror and rough reflection by using linear_roughness * linear_roughness.
		ref_vec = mix(ref_vec, bent_normal, roughness * roughness * roughness * roughness);

		for (uint i = item_from; i < item_to; i++) {
			uint mask = cluster_buffer.data[cluster_reflection_offset + i];
			mask &= cluster_get_range_clip_mask(i, item_min, item_max);

			uint merged_mask = subgroupBroadcastFirst(subgroupOr(mask));
			while (merged_mask != 0) {
				uint bit = findMSB(merged_mask);
				merged_mask &= ~(1u << bit);

				if (((1u << bit) & mask) == 0) { //do not process if not originally here
					continue;
				}

				uint reflection_index = 32 * i + bit;

				if (!bool(reflections.data[reflection_index].mask & instances.data[instance_index].layer_mask)) {
					continue; //not masked
				}

#ifndef LIGHT_CLEARCOAT_USED
				if (reflection_accum.a >= 1.0 && ambient_accum.a >= 1.0) {
					break;
				}
#else
				if (reflection_accum.a >= 1.0 && cc_reflection_accum.a >= 1.0 && ambient_accum.a >= 1.0) {
					break;
				}
#endif // LIGHT_CLEARCOAT_USED

				reflection_process(reflection_index, vertex, ref_vec, normal, roughness, ambient_light,
#ifdef LIGHT_CLEARCOAT_USED
						cc_ref_vec, mix(0.001, 0.1, clearcoat_roughness), cc_reflection_accum,
#endif
						ambient_accum, reflection_accum);
			}
		}

		if (ambient_accum.a < 1.0) {
			ambient_accum.rgb = ambient_light * (1.0 - ambient_accum.a) + ambient_accum.rgb;
		}

		if (reflection_accum.a < 1.0) {
			reflection_accum.rgb = indirect_specular_light * (1.0 - reflection_accum.a) + reflection_accum.rgb;
		}

#ifdef LIGHT_CLEARCOAT_USED
		if (cc_reflection_accum.a < 1.0) {
			cc_reflection_accum.rgb = cc_specular_light * (1.0 - cc_reflection_accum.a) + cc_reflection_accum.rgb;
		}
#endif

		if (reflection_accum.a > 0.0) {
			indirect_specular_light = reflection_accum.rgb;
		}

#ifdef LIGHT_CLEARCOAT_USED
		if (cc_reflection_accum.a > 0.0) {
			cc_specular_light = cc_reflection_accum.rgb;
		}
#endif

#if !defined(USE_LIGHTMAP)
		if (ambient_accum.a > 0.0) {
			ambient_light = ambient_accum.rgb;
		}
#endif
	}

	//finalize ambient light here
	{
#ifdef MULTI_BOUNCE_OCCLUSION_ENABLED
		// Apply multi-bounce ambient-occlusion approximation to ambient light:
		// https://blog.selfshadow.com/publications/s2016-shading-course/activision/s2016_pbs_activision_occlusion.pdf#page=78
		{
			vec3 a = vec3(2.0404) * albedo - vec3(0.3324);
			vec3 b = vec3(-4.7951) * albedo + vec3(0.6417);
			vec3 c = vec3(2.7552) * albedo + vec3(0.6903);
			vec3 x = vec3(ao);
			vec3 bounce_occlusion = max(x, ((x * a + b) * x + c) * x);
			ambient_light *= bounce_occlusion;
		}
#else // MULTI_BOUNCE_OCCLUSION_ENABLED
		ambient_light *= ao;
#endif // MULTI_BOUNCE_OCCLUSION_ENABLED
#ifndef SPECULAR_OCCLUSION_DISABLED
#ifdef BENT_NORMAL_MAP_USED
		indirect_specular_light *= cone_specular_occlusion(ao, roughness, use_screen_bent_normal ? ambient_normal : bent_normal_vector, reflect(-view, normal));
#else // BENT_NORMAL_MAP_USED
		float specular_occlusion = (ambient_light.r * 0.3 + ambient_light.g * 0.59 + ambient_light.b * 0.11) * 2.0; // Luminance of ambient light.
		specular_occlusion = min(specular_occlusion * 4.0, 1.0); // This multiplication preserves speculars on bright areas.

		float reflective_f = (1.0 - roughness) * metallic;
		// 10.0 is a magic number, it gives the intended effect in most scenarios.
		// Low enough for occlusion, high enough for reaction to lights and shadows.
		specular_occlusion = max(min(reflective_f * specular_occlusion * 10.0, 1.0), specular_occlusion);
		indirect_specular_light *= specular_occlusion;

		if (use_screen_bent_normal) {
			// Relative to the same cone with nothing in the way, so an unoccluded surface keeps its reflection.
			vec3 specular_dir = reflect(-view, normal);
			float open = cone_specular_occlusion(1.0, roughness, normal, specular_dir);
			indirect_specular_light *= min(cone_specular_occlusion(ao, roughness, ambient_normal, specular_dir) / max(open, 1e-4), 1.0);
		}
#endif // BENT_NORMAL_MAP_USED
#endif // SPECULAR_OCCLUSION_DISABLED
#ifdef LIGHT_SHEEN_USED
		sheen_irradiance = ambient_light;
#endif
		ambient_light *= albedo.rgb;

		if (bool(ss_effects_flags & SCREEN_SPACE_EFFECTS_FLAGS_USE_SSIL)) {
#ifdef USE_MULTIVIEW
			vec4 ssil = textureLod(sampler2DArray(ssil_buffer, SAMPLER_LINEAR_CLAMP), vec3(screen_uv, ViewIndex), 0.0);
#else
			vec4 ssil = textureLod(sampler2D(ssil_buffer, SAMPLER_LINEAR_CLAMP), screen_uv, 0.0);
#endif // USE_MULTIVIEW
			ambient_light *= 1.0 - ssil.a;
			ambient_light += ssil.rgb * albedo.rgb;
#ifdef LIGHT_SHEEN_USED
			sheen_irradiance = sheen_irradiance * (1.0 - ssil.a) + ssil.rgb;
#endif
		}

		//process ssr
		if (bool(ss_effects_flags & SCREEN_SPACE_EFFECTS_FLAGS_USE_SSR)) {
			bool resolve_ssr = bool(ss_effects_flags & SCREEN_SPACE_EFFECTS_FLAGS_RESOLVE_SSR);

			float ssr_mip_level = 0.0;
			if (resolve_ssr) {
#ifdef USE_MULTIVIEW
				ssr_mip_level = textureLod(sampler2DArray(ssr_mip_level_buffer, SAMPLER_NEAREST_CLAMP), vec3(screen_uv, ViewIndex), 0.0).x;
#else
				ssr_mip_level = textureLod(sampler2D(ssr_mip_level_buffer, SAMPLER_NEAREST_CLAMP), screen_uv, 0.0).x;
#endif // USE_MULTIVIEW

				ssr_mip_level *= 14.0;
			}

#ifdef USE_MULTIVIEW
			vec4 ssr = textureLod(sampler2DArray(ssr_buffer, SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP), vec3(screen_uv, ViewIndex), ssr_mip_level);
#else
			vec4 ssr = textureLod(sampler2D(ssr_buffer, SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP), screen_uv, ssr_mip_level);
#endif // USE_MULTIVIEW

			if (resolve_ssr) {
				const vec3 rec709_luminance_weights = vec3(0.2126, 0.7152, 0.0722);
				ssr.rgb /= 1.0 - dot(ssr.rgb, rec709_luminance_weights);
			}

			// Apply fade when approaching 0.7 roughness to smoothen the harsh cutoff in the main SSR trace pass.
			ssr *= smoothstep(0.0, 1.0, 1.0 - clamp((roughness - 0.6) / (0.7 - 0.6), 0.0, 1.0));

			// Alpha is premultiplied.
			indirect_specular_light = indirect_specular_light * (1.0 - ssr.a) + ssr.rgb;
		}
	}
#endif // AMBIENT_LIGHT_DISABLED

	// convert ao to direct light ao
	ao = mix(1.0, ao, ao_light_affect);

	//this saves some VGPRs
	vec3 f0 = F0(metallic, specular, albedo);

#ifdef LIGHT_CLEARCOAT_USED
	// The base layer's f0 is computed assuming an interface from air to an IOR
	// of 1.5, but the clear coat layer forms an interface from IOR 1.5 to IOR
	// 1.5. We recompute f0 by first computing its IOR, then reconverting to f0
	// by using the correct interface
	f0 = mix(f0, f0_Clear_Coat_To_Surface(f0), clearcoat);
#endif

#if defined(DIFFUSE_ENERGY_PRESERVATION) && !defined(DIFFUSE_TOON)
	// Diffuse energy preservation: what the specular lobe reflects is not there for the diffuse one, so both diffuse parts
	// are scaled by 1 - E_spec. E_spec is the directional albedo of the dielectric's specular lobe for this view, computed as
	// the reflections are: the split sum's two terms (Karis, "Real Shading in Unreal Engine 4", SIGGRAPH 2013 course), times
	// the multiple scattering compensation (Filament documentation, "Energy loss in specular reflectance"). Metals have no
	// diffuse part, so the dielectric's F0 alone is what counts.
	float diffuse_energy;
	{
		float dielectric_f0 = 0.16 * specular * specular;
#ifdef LIGHT_CLEARCOAT_USED
		dielectric_f0 = mix(dielectric_f0, f0_Clear_Coat_To_Surface(vec3(dielectric_f0)).x, clearcoat);
#endif
		vec2 split_sum = prefiltered_dfg(roughness, clamp(dot(normal, view), 0.0001, 1.0));
		float f90 = clamp(50.0 * dielectric_f0, 0.0, 1.0);
		float e_spec = get_energy_compensation(vec3(dielectric_f0), split_sum.y).x * ((f90 - dielectric_f0) * split_sum.x + dielectric_f0 * split_sum.y);
		diffuse_energy = 1.0 - clamp(e_spec, 0.0, 1.0);
#ifdef LIGHT_IRIDESCENCE_USED
		diffuse_energy = mix(diffuse_energy, 1.0, iridescence_amount); // iridescence_base_scale() takes its place.
#endif
	}
#endif

#ifndef AMBIENT_LIGHT_DISABLED
	{
#if defined(DIFFUSE_TOON)
		//simplify for toon, as
		indirect_specular_light *= specular * metallic * albedo * 2.0;
#else
		// Base Layer
		float NdotV = clamp(dot(normal, view), 0.0001, 1.0);
		vec2 envBRDF = prefiltered_dfg(roughness, NdotV);
		// Multiscattering
#ifdef LIGHT_IRIDESCENCE_USED
		energy_compensation = get_energy_compensation(mix(f0, iridescence_fresnel, iridescence_amount), envBRDF.y);
#else
		energy_compensation = get_energy_compensation(f0, envBRDF.y);
#endif

		// cheap luminance approximation
		float f90 = clamp(50.0 * f0.g, metallic, 1.0);
#ifdef LIGHT_IRIDESCENCE_USED
		// The film's term stands for both F0 and F90, so the split sum's total is what reflects it.
		indirect_specular_light *= energy_compensation * mix((f90 - f0) * envBRDF.x + f0 * envBRDF.y, iridescence_fresnel * envBRDF.y, iridescence_amount);
#else
		indirect_specular_light *= energy_compensation * ((f90 - f0) * envBRDF.x + f0 * envBRDF.y);
#endif

#ifdef LIGHT_CLEARCOAT_USED
		float geo_NdotV = max(dot(clearcoat_normal, view), 0.0001); // We want to use geometric normal, not normal_map
		// The clearcoat layer assumes an IOR of 1.5 (4% reflectance).
		// Attenuate underlying diffuse/specular by clearcoat fresnel (ONLY fresnel, hence we don't just invert the BRDF below).
		float NdotV5 = SchlickFresnel(geo_NdotV);
		float F = mix(0.04, 1.0, NdotV5) * clearcoat;
		float cc_attenuation = 1.0 - F;

#ifdef LIGHT_CLEARCOAT_LAYER_USED
		{
			// In and out: the reflection goes in along the mirror of the view, sky light from all around.
			float cc_path = cc_layer_path(geo_NdotV);
			ambient_light *= cc_attenuation * CC_LAYER_DIFFUSE_ENTRY(clearcoat) * cc_layer_tint(cc_path + CC_LAYER_DIFFUSE_PATH, clearcoat);
			indirect_specular_light *= cc_attenuation * cc_attenuation * cc_layer_tint(2.0 * cc_path, clearcoat);
		}
#else
		ambient_light *= cc_attenuation;
		indirect_specular_light *= cc_attenuation;
#endif // LIGHT_CLEARCOAT_LAYER_USED
#ifdef LIGHT_SHEEN_USED
		sheen_coat_attenuation = cc_attenuation; // The coat lies over the sheen too.
#endif

		// Clearcoat Layer
		// We don't need DFG for clearcoat, so we can use the fresnel directly.
		indirect_specular_light += cc_specular_light * F;
#ifdef LIGHT_SHEEN_USED
		sheen_coat_ambient = cc_specular_light * F;
#endif
#endif

#endif // DIFFUSE_TOON
	}

#endif // !AMBIENT_LIGHT_DISABLED
#endif //GI !defined(MODE_RENDER_DEPTH) && !defined(MODE_UNSHADED)

// LIGHTING
#if !defined(MODE_RENDER_DEPTH) && !defined(MODE_UNSHADED)

#ifdef USE_VERTEX_LIGHTING
	diffuse_light += diffuse_light_interp.rgb;
#ifdef LIGHT_IRIDESCENCE_USED
	direct_specular_light += specular_light_interp.rgb * mix(f0, iridescence_fresnel, iridescence_amount);
#else
	direct_specular_light += specular_light_interp.rgb * f0;
#endif
#endif

	{ // Directional light.

		// Do shadow and lighting in two passes to reduce register pressure.
#ifndef SHADOWS_DISABLED
		uint shadow0 = 0;
		uint shadow1 = 0;

		float shadowmask = 1.0;

#ifdef USE_LIGHTMAP
		uint shadowmask_mode = LIGHTMAP_SHADOWMASK_MODE_NONE;

		if (bool(instances.data[instance_index].flags & INSTANCE_FLAGS_USE_LIGHTMAP)) {
			const uint ofs = instances.data[instance_index].gi_offset & 0xFFFF;
			shadowmask_mode = lightmaps.data[ofs].flags;

			if (shadowmask_mode != LIGHTMAP_SHADOWMASK_MODE_NONE) {
				const uint slice = instances.data[instance_index].gi_offset >> 16;
				const vec2 scaled_uv = uv2 * instances.data[instance_index].lightmap_uv_scale.zw + instances.data[instance_index].lightmap_uv_scale.xy;
				const vec3 uvw = vec3(scaled_uv, float(slice));

				if (sc_use_lightmap_bicubic_filter()) {
					shadowmask = texture_array_bicubic(lightmap_textures[MAX_LIGHTMAP_TEXTURES + ofs], uvw, lightmaps.data[ofs].light_texture_size).x;
				} else {
					shadowmask = textureLod(sampler2DArray(lightmap_textures[MAX_LIGHTMAP_TEXTURES + ofs], SAMPLER_LINEAR_CLAMP), uvw, 0.0).x;
				}
			}
		}

		if (shadowmask_mode != LIGHTMAP_SHADOWMASK_MODE_ONLY) {
#endif // USE_LIGHTMAP

#ifdef USE_VERTEX_LIGHTING
			// Only process the first light's shadow for vertex lighting.
			for (uint i = 0; i < 1; i++) {
#else
		for (uint i = 0; i < 8; i++) {
			if (i >= scene_data.directional_light_count) {
				break;
			}
#endif

				if (!bool(directional_lights.data[i].mask & instances.data[instance_index].layer_mask)) {
					continue; //not masked
				}

				if (directional_lights.data[i].bake_mode == LIGHT_BAKE_STATIC && bool(instances.data[instance_index].flags & INSTANCE_FLAGS_USE_LIGHTMAP)) {
					continue; // Statically baked light and object uses lightmap, skip
				}

				float shadow = 1.0;

				if (directional_lights.data[i].shadow_opacity > 0.001) {
					float depth_z = -vertex.z;
					vec3 light_dir = directional_lights.data[i].direction;
					vec3 base_normal_bias = geo_normal * (1.0 - max(0.0, dot(light_dir, -geo_normal)));

#define BIAS_FUNC(m_var, m_idx) \
	m_var.xyz += light_dir * directional_lights.data[i].shadow_bias[m_idx]; \
	vec3 normal_bias = base_normal_bias * directional_lights.data[i].shadow_normal_bias[m_idx]; \
	normal_bias -= light_dir * dot(light_dir, normal_bias); \
	m_var.xyz += normal_bias;

#ifdef SHADOW_CLIPMAP_ENABLED
					if ((directional_lights.data[i].rt_shadow & 2u) != 0u) {
						shadow = shadow_clipmap_sample(vertex, geo_normal, light_dir, directional_lights.data[i].soft_shadow_scale, directional_lights.data[i].softshadow_angle * directional_lights.data[i].soft_shadow_scale);
					} else
#endif
						//version with soft shadows, more expensive
						if (sc_use_directional_soft_shadows() && directional_lights.data[i].softshadow_angle > 0) {
							uint blend_count = 0;
							const uint blend_max = directional_lights.data[i].blend_splits ? 2 : 1;

							if (depth_z < directional_lights.data[i].shadow_split_offsets.x) {
								vec4 v = vec4(vertex, 1.0);

								BIAS_FUNC(v, 0)

								vec4 pssm_coord = (directional_lights.data[i].shadow_matrix1 * v);
								pssm_coord /= pssm_coord.w;

								shadow = sample_directional_soft_shadow(directional_shadow_atlas, directional_lights.data[i].shadow_matrix1, pssm_coord.xyz, geo_normal, light_dir, directional_lights.data[i].softshadow_angle * directional_lights.data[i].soft_shadow_scale, scene_data.taa_frame_count);
								blend_count++;
							}

							if (blend_count < blend_max && depth_z < directional_lights.data[i].shadow_split_offsets.y) {
								vec4 v = vec4(vertex, 1.0);

								BIAS_FUNC(v, 1)

								vec4 pssm_coord = (directional_lights.data[i].shadow_matrix2 * v);
								pssm_coord /= pssm_coord.w;

								float s = sample_directional_soft_shadow(directional_shadow_atlas, directional_lights.data[i].shadow_matrix2, pssm_coord.xyz, geo_normal, light_dir, directional_lights.data[i].softshadow_angle * directional_lights.data[i].soft_shadow_scale, scene_data.taa_frame_count);

								if (blend_count == 0) {
									shadow = s;
								} else {
									//blend
									float blend = smoothstep(0.0, directional_lights.data[i].shadow_split_offsets.x, depth_z);
									shadow = mix(shadow, s, blend);
								}

								blend_count++;
							}

							if (blend_count < blend_max && depth_z < directional_lights.data[i].shadow_split_offsets.z) {
								vec4 v = vec4(vertex, 1.0);

								BIAS_FUNC(v, 2)

								vec4 pssm_coord = (directional_lights.data[i].shadow_matrix3 * v);
								pssm_coord /= pssm_coord.w;

								float s = sample_directional_soft_shadow(directional_shadow_atlas, directional_lights.data[i].shadow_matrix3, pssm_coord.xyz, geo_normal, light_dir, directional_lights.data[i].softshadow_angle * directional_lights.data[i].soft_shadow_scale, scene_data.taa_frame_count);

								if (blend_count == 0) {
									shadow = s;
								} else {
									//blend
									float blend = smoothstep(directional_lights.data[i].shadow_split_offsets.x, directional_lights.data[i].shadow_split_offsets.y, depth_z);
									shadow = mix(shadow, s, blend);
								}

								blend_count++;
							}

							if (blend_count < blend_max && depth_z < directional_lights.data[i].shadow_split_offsets.w) {
								vec4 v = vec4(vertex, 1.0);

								BIAS_FUNC(v, 3)

								vec4 pssm_coord = (directional_lights.data[i].shadow_matrix4 * v);
								pssm_coord /= pssm_coord.w;

								float s = sample_directional_soft_shadow(directional_shadow_atlas, directional_lights.data[i].shadow_matrix4, pssm_coord.xyz, geo_normal, light_dir, directional_lights.data[i].softshadow_angle * directional_lights.data[i].soft_shadow_scale, scene_data.taa_frame_count);

								if (blend_count == 0) {
									shadow = s;
								} else {
									//blend
									float blend = smoothstep(directional_lights.data[i].shadow_split_offsets.y, directional_lights.data[i].shadow_split_offsets.z, depth_z);
									shadow = mix(shadow, s, blend);
								}
							}

						} else { //no soft shadows

							vec4 pssm_coord;
							float blur_factor;

							if (depth_z < directional_lights.data[i].shadow_split_offsets.x) {
								vec4 v = vec4(vertex, 1.0);

								BIAS_FUNC(v, 0)

								pssm_coord = (directional_lights.data[i].shadow_matrix1 * v);
								blur_factor = 1.0;
							} else if (depth_z < directional_lights.data[i].shadow_split_offsets.y) {
								vec4 v = vec4(vertex, 1.0);

								BIAS_FUNC(v, 1)

								pssm_coord = (directional_lights.data[i].shadow_matrix2 * v);
								// Adjust shadow blur with reference to the first split to reduce discrepancy between shadow splits.
								blur_factor = directional_lights.data[i].shadow_split_offsets.x / directional_lights.data[i].shadow_split_offsets.y;
							} else if (depth_z < directional_lights.data[i].shadow_split_offsets.z) {
								vec4 v = vec4(vertex, 1.0);

								BIAS_FUNC(v, 2)

								pssm_coord = (directional_lights.data[i].shadow_matrix3 * v);
								// Adjust shadow blur with reference to the first split to reduce discrepancy between shadow splits.
								blur_factor = directional_lights.data[i].shadow_split_offsets.x / directional_lights.data[i].shadow_split_offsets.z;
							} else {
								vec4 v = vec4(vertex, 1.0);

								BIAS_FUNC(v, 3)

								pssm_coord = (directional_lights.data[i].shadow_matrix4 * v);
								// Adjust shadow blur with reference to the first split to reduce discrepancy between shadow splits.
								blur_factor = directional_lights.data[i].shadow_split_offsets.x / directional_lights.data[i].shadow_split_offsets.w;
							}

							pssm_coord /= pssm_coord.w;

							shadow = sample_directional_pcf_shadow(directional_shadow_atlas, scene_data.directional_shadow_pixel_size * directional_lights.data[i].soft_shadow_scale * (blur_factor + (1.0 - blur_factor) * float(directional_lights.data[i].blend_splits)), pssm_coord, scene_data.taa_frame_count);

							if (directional_lights.data[i].blend_splits) {
								float pssm_blend;
								float blur_factor2;

								if (depth_z < directional_lights.data[i].shadow_split_offsets.x) {
									vec4 v = vec4(vertex, 1.0);
									BIAS_FUNC(v, 1)
									pssm_coord = (directional_lights.data[i].shadow_matrix2 * v);
									pssm_blend = smoothstep(directional_lights.data[i].shadow_split_offsets.x * 0.9, directional_lights.data[i].shadow_split_offsets.x, depth_z);
									// Adjust shadow blur with reference to the first split to reduce discrepancy between shadow splits.
									blur_factor2 = directional_lights.data[i].shadow_split_offsets.x / directional_lights.data[i].shadow_split_offsets.y;
								} else if (depth_z < directional_lights.data[i].shadow_split_offsets.y) {
									vec4 v = vec4(vertex, 1.0);
									BIAS_FUNC(v, 2)
									pssm_coord = (directional_lights.data[i].shadow_matrix3 * v);
									pssm_blend = smoothstep(directional_lights.data[i].shadow_split_offsets.y * 0.9, directional_lights.data[i].shadow_split_offsets.y, depth_z);
									// Adjust shadow blur with reference to the first split to reduce discrepancy between shadow splits.
									blur_factor2 = directional_lights.data[i].shadow_split_offsets.x / directional_lights.data[i].shadow_split_offsets.z;
								} else if (depth_z < directional_lights.data[i].shadow_split_offsets.z) {
									vec4 v = vec4(vertex, 1.0);
									BIAS_FUNC(v, 3)
									pssm_coord = (directional_lights.data[i].shadow_matrix4 * v);
									pssm_blend = smoothstep(directional_lights.data[i].shadow_split_offsets.z * 0.9, directional_lights.data[i].shadow_split_offsets.z, depth_z);
									// Adjust shadow blur with reference to the first split to reduce discrepancy between shadow splits.
									blur_factor2 = directional_lights.data[i].shadow_split_offsets.x / directional_lights.data[i].shadow_split_offsets.w;
								} else {
									pssm_blend = 0.0; //if no blend, same coord will be used (divide by z will result in same value, and already cached)
									blur_factor2 = 1.0;
								}

								pssm_coord /= pssm_coord.w;

								float shadow2 = sample_directional_pcf_shadow(directional_shadow_atlas, scene_data.directional_shadow_pixel_size * directional_lights.data[i].soft_shadow_scale * (blur_factor2 + (1.0 - blur_factor2) * float(directional_lights.data[i].blend_splits)), pssm_coord, scene_data.taa_frame_count);
								shadow = mix(shadow, shadow2, pssm_blend);
							}
						}

#ifdef USE_LIGHTMAP
					if (shadowmask_mode == LIGHTMAP_SHADOWMASK_MODE_REPLACE) {
						shadow = mix(shadow, shadowmask, smoothstep(directional_lights.data[i].fade_from, directional_lights.data[i].fade_to, vertex.z)); //done with negative values for performance
					} else if (shadowmask_mode == LIGHTMAP_SHADOWMASK_MODE_OVERLAY) {
						shadow = shadowmask * mix(shadow, 1.0, smoothstep(directional_lights.data[i].fade_from, directional_lights.data[i].fade_to, vertex.z)); //done with negative values for performance
					} else {
#endif
						shadow = mix(shadow, 1.0, smoothstep(directional_lights.data[i].fade_from, directional_lights.data[i].fade_to, vertex.z)); //done with negative values for performance
#ifdef USE_LIGHTMAP
					}
#endif

#ifdef USE_VERTEX_LIGHTING
					diffuse_light *= mix(1.0, shadow, diffuse_light_interp.a);
					direct_specular_light *= mix(1.0, shadow, specular_light_interp.a);
#endif

#undef BIAS_FUNC

					//process sscs
					if (bool(ss_effects_flags & SCREEN_SPACE_EFFECTS_FLAGS_USE_SSCS) && directional_lights.data[i].sscs_index != 0xFFFFFFFF) {
#ifdef USE_MULTIVIEW
						float sscs_layer = float(directional_lights.data[i].sscs_index * 2u + uint(ViewIndex));
#else
					float sscs_layer = float(directional_lights.data[i].sscs_index);
#endif // USE_MULTIVIEW
						float sscs_shadow = textureLod(sampler2DArray(sscs_buffer, SAMPLER_LINEAR_CLAMP), vec3(screen_uv, sscs_layer), 0.0).r;

#ifdef RT_SHADOWS_SUPPORTED
						if ((directional_lights.data[i].rt_shadow & 1u) != 0u) {
							// A ray traced shadow replaces the shadow map's, fading out with it.
							shadow = mix(sscs_shadow, 1.0, smoothstep(directional_lights.data[i].fade_from, directional_lights.data[i].fade_to, vertex.z));
						} else
#endif
						{
							shadow = min(shadow, sscs_shadow);
						}
					}
				} // shadows

#if defined(CLOUD_SHADOW_ENABLED) && !defined(USE_MULTIVIEW)
				if (implementation_data.cloud_shadow_enabled) {
					// The sun's own light only: the directional light that points where the clouds' map was made for.
					vec3 light_world = vec3(dot(scene_data.inv_view_matrix[0].xyz, directional_lights.data[i].direction), dot(scene_data.inv_view_matrix[1].xyz, directional_lights.data[i].direction), dot(scene_data.inv_view_matrix[2].xyz, directional_lights.data[i].direction));
					if (dot(light_world, implementation_data.cloud_shadow_sun) > 0.9995) {
						vec3 position_rel = vec3(dot(scene_data.inv_view_matrix[0].xyz, vertex), dot(scene_data.inv_view_matrix[1].xyz, vertex), dot(scene_data.inv_view_matrix[2].xyz, vertex));
						shadow *= cloud_shadow_process(position_rel, scene_data.inv_view_matrix[1].w + position_rel.y);
					}
				}
#endif

				if (i < 4) {
					shadow0 |= uint(clamp(shadow * 255.0, 0.0, 255.0)) << (i * 8);
				} else {
					shadow1 |= uint(clamp(shadow * 255.0, 0.0, 255.0)) << ((i - 4) * 8);
				}
			}

#ifdef USE_LIGHTMAP
		} else { // shadowmask_mode == LIGHTMAP_SHADOWMASK_MODE_ONLY

#ifdef USE_VERTEX_LIGHTING
			diffuse_light *= mix(1.0, shadowmask, diffuse_light_interp.a);
			direct_specular_light *= mix(1.0, shadowmask, specular_light_interp.a);
#endif

			shadow0 |= uint(clamp(shadowmask * 255.0, 0.0, 255.0));
		}
#endif // USE_LIGHTMAP

#endif // SHADOWS_DISABLED

#ifndef USE_VERTEX_LIGHTING

		for (uint i = 0; i < 8; i++) {
			if (i >= scene_data.directional_light_count) {
				break;
			}

			if (!bool(directional_lights.data[i].mask & instances.data[instance_index].layer_mask)) {
				continue; //not masked
			}

			if (directional_lights.data[i].bake_mode == LIGHT_BAKE_STATIC && bool(instances.data[instance_index].flags & INSTANCE_FLAGS_USE_LIGHTMAP)) {
				continue; // Statically baked light and object uses lightmap, skip
			}

#ifdef LIGHT_TRANSMITTANCE_USED
			float transmittance_z = transmittance_depth;
#ifndef SHADOWS_DISABLED
#ifdef SHADOW_CLIPMAP_ENABLED
			if (directional_lights.data[i].shadow_opacity > 0.001 && (directional_lights.data[i].rt_shadow & 2u) != 0u) {
				transmittance_z = shadow_clipmap_thickness(vertex, geo_normal, transmittance_depth);
			} else
#endif
					if (directional_lights.data[i].shadow_opacity > 0.001) {
				float depth_z = -vertex.z;

				if (depth_z < directional_lights.data[i].shadow_split_offsets.x) {
					vec4 trans_vertex = vec4(shadow_transmittance_point(vertex, geo_normal, -directional_lights.data[i].direction, directional_lights.data[i].shadow_transmittance_bias.x), 1.0);
					vec4 trans_coord = directional_lights.data[i].shadow_matrix1 * trans_vertex;
					trans_coord /= trans_coord.w;

					float shadow_z = textureLod_linear_depth(directional_shadow_atlas, trans_coord.xy);
					shadow_z *= directional_lights.data[i].shadow_z_range.x;
					float z = trans_coord.z * directional_lights.data[i].shadow_z_range.x;

					transmittance_z = z - shadow_z;
				} else if (depth_z < directional_lights.data[i].shadow_split_offsets.y) {
					vec4 trans_vertex = vec4(shadow_transmittance_point(vertex, geo_normal, -directional_lights.data[i].direction, directional_lights.data[i].shadow_transmittance_bias.y), 1.0);
					vec4 trans_coord = directional_lights.data[i].shadow_matrix2 * trans_vertex;
					trans_coord /= trans_coord.w;

					float shadow_z = textureLod_linear_depth(directional_shadow_atlas, trans_coord.xy);
					shadow_z *= directional_lights.data[i].shadow_z_range.y;
					float z = trans_coord.z * directional_lights.data[i].shadow_z_range.y;

					transmittance_z = z - shadow_z;
				} else if (depth_z < directional_lights.data[i].shadow_split_offsets.z) {
					vec4 trans_vertex = vec4(shadow_transmittance_point(vertex, geo_normal, -directional_lights.data[i].direction, directional_lights.data[i].shadow_transmittance_bias.z), 1.0);
					vec4 trans_coord = directional_lights.data[i].shadow_matrix3 * trans_vertex;
					trans_coord /= trans_coord.w;

					float shadow_z = textureLod_linear_depth(directional_shadow_atlas, trans_coord.xy);
					shadow_z *= directional_lights.data[i].shadow_z_range.z;
					float z = trans_coord.z * directional_lights.data[i].shadow_z_range.z;

					transmittance_z = z - shadow_z;
				} else {
					vec4 trans_vertex = vec4(shadow_transmittance_point(vertex, geo_normal, -directional_lights.data[i].direction, directional_lights.data[i].shadow_transmittance_bias.w), 1.0);
					vec4 trans_coord = directional_lights.data[i].shadow_matrix4 * trans_vertex;
					trans_coord /= trans_coord.w;

					float shadow_z = textureLod_linear_depth(directional_shadow_atlas, trans_coord.xy);
					shadow_z *= directional_lights.data[i].shadow_z_range.w;
					float z = trans_coord.z * directional_lights.data[i].shadow_z_range.w;

					transmittance_z = z - shadow_z;
				}
			}
#endif // !SHADOWS_DISABLED
#endif // LIGHT_TRANSMITTANCE_USED

			float shadow = 1.0;
#ifndef SHADOWS_DISABLED
			if (i < 4) {
				shadow = float(shadow0 >> (i * 8u) & 0xFFu) / 255.0;
			} else {
				shadow = float(shadow1 >> ((i - 4u) * 8u) & 0xFFu) / 255.0;
			}

			shadow = mix(1.0, shadow, directional_lights.data[i].shadow_opacity);
#endif

#ifdef MAIN_LIGHT_VISIBILITY_USED
			if (i == 0) {
				shadow *= main_light_visibility;
			}
#endif // MAIN_LIGHT_VISIBILITY_USED

			blur_shadow(shadow);

			if (scene_data.micro_shadow_opacity > 0.0) {
				shadow *= micro_shadow(micro_shadow_ao, dot(normal, directional_lights.data[i].direction), scene_data.micro_shadow_opacity);
			}

#ifdef DEBUG_DRAW_PSSM_SPLITS
			vec3 tint = vec3(1.0);
			if (-vertex.z < directional_lights.data[i].shadow_split_offsets.x) {
				tint = vec3(1.0, 0.0, 0.0);
			} else if (-vertex.z < directional_lights.data[i].shadow_split_offsets.y) {
				tint = vec3(0.0, 1.0, 0.0);
			} else if (-vertex.z < directional_lights.data[i].shadow_split_offsets.z) {
				tint = vec3(0.0, 0.0, 1.0);
			} else {
				tint = vec3(1.0, 1.0, 0.0);
			}
			tint = mix(tint, vec3(1.0), shadow);
			shadow = 1.0;
#endif

			float size_A = sc_use_directional_soft_shadows() ? directional_lights.data[i].size : 0.0;

			light_compute(normal, directional_lights.data[i].direction, normalize(view), size_A,
#ifndef DEBUG_DRAW_PSSM_SPLITS
					directional_lights.data[i].color * directional_lights.data[i].energy,
#else
					directional_lights.data[i].color * directional_lights.data[i].energy * tint,
#endif
					true, shadow, f0, roughness, metallic, directional_lights.data[i].specular, albedo, alpha, screen_uv, energy_compensation,
#ifdef LIGHT_BACKLIGHT_USED
					backlight,
#endif
#ifdef LIGHT_TRANSMITTANCE_USED
					transmittance_color,
					transmittance_depth,
					transmittance_boost,
					transmittance_z,
#endif
#ifdef LIGHT_RIM_USED
					rim, rim_tint,
#endif
#ifdef LIGHT_CLEARCOAT_USED
					clearcoat, clearcoat_roughness, clearcoat_normal,
#endif // LIGHT_CLEARCOAT_USED
#ifdef LIGHT_ANISOTROPY_USED
					binormal,
					tangent, anisotropy,
#endif
					diffuse_light,
					direct_specular_light);
		}
#endif // USE_VERTEX_LIGHTING
	}

#ifndef USE_VERTEX_LIGHTING
	{ //omni lights

		uint cluster_omni_offset = cluster_offset;

		uint item_min;
		uint item_max;
		uint item_from;
		uint item_to;

		cluster_get_item_range(cluster_omni_offset + implementation_data.max_cluster_element_count_div_32 + cluster_z, item_min, item_max, item_from, item_to);

#ifndef CLUSTER_RANGE_PER_INVOCATION // Set where this costs more than it saves, see render_forward_clustered.cpp.
		item_from = subgroupBroadcastFirst(subgroupMin(item_from));
		item_to = subgroupBroadcastFirst(subgroupMax(item_to));
#endif

		for (uint i = item_from; i < item_to; i++) {
			uint mask = cluster_buffer.data[cluster_omni_offset + i];
			mask &= cluster_get_range_clip_mask(i, item_min, item_max);

			uint merged_mask = subgroupBroadcastFirst(subgroupOr(mask));
			while (merged_mask != 0) {
				uint bit = findMSB(merged_mask);
				merged_mask &= ~(1u << bit);

				if (((1u << bit) & mask) == 0) { //do not process if not originally here
					continue;
				}

				uint light_index = 32 * i + bit;

				if (!bool(omni_lights.data[light_index].mask & instances.data[instance_index].layer_mask)) {
					continue; //not masked
				}

				if (omni_lights.data[light_index].bake_mode == LIGHT_BAKE_STATIC && bool(instances.data[instance_index].flags & INSTANCE_FLAGS_USE_LIGHTMAP)) {
					continue; // Statically baked light and object uses lightmap, skip
				}

				light_process_omni(light_index, vertex, view, normal, vertex_ddx, vertex_ddy, f0, roughness, metallic, scene_data.taa_frame_count, albedo, alpha, screen_uv, energy_compensation,
#ifdef LIGHT_BACKLIGHT_USED
						backlight,
#endif
#ifdef LIGHT_TRANSMITTANCE_USED
						transmittance_color,
						transmittance_depth,
						transmittance_boost,
#endif
#ifdef LIGHT_RIM_USED
						rim,
						rim_tint,
#endif
#ifdef LIGHT_CLEARCOAT_USED
						clearcoat, clearcoat_roughness, clearcoat_normal,
#endif // LIGHT_CLEARCOAT_USED
#ifdef LIGHT_ANISOTROPY_USED
						binormal, tangent, anisotropy,
#endif
						diffuse_light, direct_specular_light);
			}
		}
	}

	{ //spot lights

		uint cluster_spot_offset = cluster_offset + implementation_data.cluster_type_size;

		uint item_min;
		uint item_max;
		uint item_from;
		uint item_to;

		cluster_get_item_range(cluster_spot_offset + implementation_data.max_cluster_element_count_div_32 + cluster_z, item_min, item_max, item_from, item_to);

#ifndef CLUSTER_RANGE_PER_INVOCATION // Set where this costs more than it saves, see render_forward_clustered.cpp.
		item_from = subgroupBroadcastFirst(subgroupMin(item_from));
		item_to = subgroupBroadcastFirst(subgroupMax(item_to));
#endif

		for (uint i = item_from; i < item_to; i++) {
			uint mask = cluster_buffer.data[cluster_spot_offset + i];
			mask &= cluster_get_range_clip_mask(i, item_min, item_max);

			uint merged_mask = subgroupBroadcastFirst(subgroupOr(mask));
			while (merged_mask != 0) {
				uint bit = findMSB(merged_mask);
				merged_mask &= ~(1u << bit);

				if (((1u << bit) & mask) == 0) { //do not process if not originally here
					continue;
				}

				uint light_index = 32 * i + bit;

				if (!bool(spot_lights.data[light_index].mask & instances.data[instance_index].layer_mask)) {
					continue; //not masked
				}

				if (spot_lights.data[light_index].bake_mode == LIGHT_BAKE_STATIC && bool(instances.data[instance_index].flags & INSTANCE_FLAGS_USE_LIGHTMAP)) {
					continue; // Statically baked light and object uses lightmap, skip
				}

				light_process_spot(light_index, vertex, view, normal, vertex_ddx, vertex_ddy, f0, roughness, metallic, scene_data.taa_frame_count, albedo, alpha, screen_uv, energy_compensation,
#ifdef LIGHT_BACKLIGHT_USED
						backlight,
#endif
#ifdef LIGHT_TRANSMITTANCE_USED
						transmittance_color,
						transmittance_depth,
						transmittance_boost,
#endif
#ifdef LIGHT_RIM_USED
						rim,
						rim_tint,
#endif
#ifdef LIGHT_CLEARCOAT_USED
						clearcoat, clearcoat_roughness, clearcoat_normal,
#endif // LIGHT_CLEARCOAT_USED
#ifdef LIGHT_ANISOTROPY_USED
						binormal, tangent, anisotropy,
#endif
						diffuse_light, direct_specular_light);
			}
		}
	}

	if (sc_cluster_has_area_light()) { // area lights

		uint cluster_area_offset = cluster_offset + implementation_data.cluster_type_size * 2;

		uint item_min;
		uint item_max;
		uint item_from;
		uint item_to;

		cluster_get_item_range(cluster_area_offset + implementation_data.max_cluster_element_count_div_32 + cluster_z, item_min, item_max, item_from, item_to);

#ifndef CLUSTER_RANGE_PER_INVOCATION // Set where this costs more than it saves, see render_forward_clustered.cpp.
		item_from = subgroupBroadcastFirst(subgroupMin(item_from));
		item_to = subgroupBroadcastFirst(subgroupMax(item_to));
#endif

		for (uint i = item_from; i < item_to; i++) {
			uint mask = cluster_buffer.data[cluster_area_offset + i];
			mask &= cluster_get_range_clip_mask(i, item_min, item_max);

			uint merged_mask = subgroupBroadcastFirst(subgroupOr(mask));
			while (merged_mask != 0) {
				uint bit = findMSB(merged_mask);
				merged_mask &= ~(1u << bit);

				if (((1u << bit) & mask) == 0) { //do not process if not originally here
					continue;
				}

				uint light_index = 32 * i + bit;

				if (!bool(area_lights.data[light_index].mask & instances.data[instance_index].layer_mask)) {
					continue; //not masked
				}

				if (area_lights.data[light_index].bake_mode == LIGHT_BAKE_STATIC && bool(instances.data[instance_index].flags & INSTANCE_FLAGS_USE_LIGHTMAP)) {
					continue; // Statically baked light and object uses lightmap, skip
				}

				light_process_area(light_index, vertex, view, normal, vertex_ddx, vertex_ddy, f0, roughness, metallic, scene_data.taa_frame_count, albedo, alpha, screen_uv, energy_compensation,
#ifdef LIGHT_BACKLIGHT_USED
						backlight,
#endif
#ifdef LIGHT_TRANSMITTANCE_USED
						transmittance_color,
						transmittance_depth,
						transmittance_boost,
#endif
#ifdef LIGHT_RIM_USED
						rim,
						rim_tint,
#endif
#ifdef LIGHT_CLEARCOAT_USED
						clearcoat, clearcoat_roughness, clearcoat_normal,
#endif
#ifdef LIGHT_ANISOTROPY_USED
						binormal, tangent, anisotropy,
#endif
						diffuse_light, direct_specular_light);
			}
		}
	}
#endif // !USE_VERTEX_LIGHTING
#endif //!defined(MODE_RENDER_DEPTH) && !defined(MODE_UNSHADED)

#ifdef USE_SHADOW_TO_OPACITY
#ifndef MODE_RENDER_DEPTH
	alpha = min(alpha, clamp(length(ambient_light), 0.0, 1.0));

#if defined(ALPHA_SCISSOR_USED)
#ifdef MODE_RENDER_MATERIAL
	if (alpha < alpha_scissor_threshold) {
		alpha = 0.0;
	} else {
		alpha = 1.0;
	}
#else
	if (alpha < alpha_scissor_threshold) {
		discard;
	}
#endif // MODE_RENDER_MATERIAL
#endif // ALPHA_SCISSOR_USED

#endif // !MODE_RENDER_DEPTH
#endif // USE_SHADOW_TO_OPACITY

#ifdef MODE_RENDER_DEPTH

#ifdef MODE_RENDER_SDF

#ifdef NEEDS_DUMMY_COLOR_ATTACHMENT
	dummy_color_attachment = vec4(0.0);
#endif

	{
		vec3 local_pos = (implementation_data.sdf_to_bounds * vec4(vertex, 1.0)).xyz;
		ivec3 local_voxel = ivec3(local_pos * vec3(implementation_data.sdf_size));
		if (implementation_data.sdf_stable_voxels) {
			// A wall often lies exactly on the boundary between two voxels, and float rounding, which changes with the
			// region being voxelised, then picked the one it filled. A hundredth of a voxel of bias picks the upper one
			// every time, without moving the wall.
			local_voxel = ivec3(floor(local_pos * vec3(implementation_data.sdf_size) + 0.01));
			if (any(lessThan(local_voxel, ivec3(0))) || any(greaterThanEqual(local_voxel, implementation_data.sdf_size))) {
				discard; // The neighbouring region's voxel.
			}
		}
		ivec3 grid_pos = implementation_data.sdf_offset + local_voxel;

		uint albedo16 = 0x1; //solid flag
		albedo16 |= clamp(uint(albedo.r * 31.0), 0, 31) << 11;
		albedo16 |= clamp(uint(albedo.g * 31.0), 0, 31) << 6;
		albedo16 |= clamp(uint(albedo.b * 31.0), 0, 31) << 1;

		imageStore(albedo_volume_grid, grid_pos, uvec4(albedo16));

		uint facing_bits = 0;
		const vec3 aniso_dir[6] = vec3[](
				vec3(1, 0, 0),
				vec3(0, 1, 0),
				vec3(0, 0, 1),
				vec3(-1, 0, 0),
				vec3(0, -1, 0),
				vec3(0, 0, -1));

		vec3 cam_normal = mat3(inv_view_matrix) * normalize(normal_interp);

		float closest_dist = -1e6;

		for (uint i = 0; i < 6; i++) {
			float d = dot(cam_normal, aniso_dir[i]);
			if (d > closest_dist) {
				closest_dist = d;
				facing_bits = (1 << i);
			}
		}

#ifdef NO_IMAGE_ATOMICS
		// Two surfaces in one voxel write here at once, so a load, OR and store loses bits, a different set each run.
		// Each direction gets its own texel instead (the image is six times as wide), which SDFGI's preprocess
		// shader gathers back into bits (MODE_RESOLVE_FACING).
		imageStore(geom_facing_grid, ivec3(grid_pos.x * 6 + findMSB(facing_bits), grid_pos.yz), uvec4(1));
#else
		imageAtomicOr(geom_facing_grid, grid_pos, facing_bits); //store facing bits
#endif

		if (length(emission) > 0.001) {
			float lumas[6];
			vec3 light_total = vec3(0);

			for (int i = 0; i < 6; i++) {
				float strength = max(0.0, dot(cam_normal, aniso_dir[i]));
				vec3 light = emission * strength;
				light_total += light;
				lumas[i] = max(light.r, max(light.g, light.b));
			}

			float luma_total = max(light_total.r, max(light_total.g, light_total.b));

			uint light_aniso = 0;

			for (int i = 0; i < 6; i++) {
				light_aniso |= min(31, uint((lumas[i] / luma_total) * 31.0)) << (i * 5);
			}

			//compress to RGBE9995 to save space

			const float pow2to9 = 512.0f;
			const float B = 15.0f;
			const float N = 9.0f;
			const float LN2 = 0.6931471805599453094172321215;

			float cRed = clamp(light_total.r, 0.0, 65408.0);
			float cGreen = clamp(light_total.g, 0.0, 65408.0);
			float cBlue = clamp(light_total.b, 0.0, 65408.0);

			float cMax = max(cRed, max(cGreen, cBlue));

			float expp = max(-B - 1.0f, floor(log(cMax) / LN2)) + 1.0f + B;

			float sMax = floor((cMax / pow(2.0f, expp - B - N)) + 0.5f);

			float exps = expp + 1.0f;

			if (0.0 <= sMax && sMax < pow2to9) {
				exps = expp;
			}

			float sRed = floor((cRed / pow(2.0f, exps - B - N)) + 0.5f);
			float sGreen = floor((cGreen / pow(2.0f, exps - B - N)) + 0.5f);
			float sBlue = floor((cBlue / pow(2.0f, exps - B - N)) + 0.5f);
			//store as 8985 to have 2 extra neighbor bits
			uint light_rgbe = ((uint(sRed) & 0x1FFu) >> 1) | ((uint(sGreen) & 0x1FFu) << 8) | (((uint(sBlue) & 0x1FFu) >> 1) << 17) | ((uint(exps) & 0x1Fu) << 25);

			imageStore(emission_grid, grid_pos, uvec4(light_rgbe));
			imageStore(emission_aniso_grid, grid_pos, uvec4(light_aniso));
		}
	}

#endif

#ifdef MODE_RENDER_MATERIAL

	albedo_output_buffer.rgb = albedo;
	albedo_output_buffer.a = alpha;

	normal_output_buffer.rgb = encode24(normal) * 0.5 + 0.5;
	normal_output_buffer.a = 0.0;
	depth_output_buffer.r = -vertex.z;

	orm_output_buffer.r = ao;
	orm_output_buffer.g = roughness;
	orm_output_buffer.b = metallic;
	orm_output_buffer.a = sss_strength;

	emission_output_buffer.rgb = emission;
	emission_output_buffer.a = 0.0;
#endif

#ifdef MODE_RENDER_NORMAL_ROUGHNESS
	normal_roughness_output_buffer = vec4(encode24(normal) * 0.5 + 0.5, roughness);

	// We encode the dynamic static into roughness.
	// Values over 0.5 are dynamic, under 0.5 are static.
	normal_roughness_output_buffer.w = normal_roughness_output_buffer.w * (127.0 / 255.0);
	if (bool(instances.data[instance_index].flags & INSTANCE_FLAGS_DYNAMIC)) {
		normal_roughness_output_buffer.w = 1.0 - normal_roughness_output_buffer.w;
	}
	normal_roughness_output_buffer.w = normal_roughness_output_buffer.w;

#ifdef MODE_RENDER_VOXEL_GI
	if (bool(instances.data[instance_index].flags & INSTANCE_FLAGS_USE_VOXEL_GI)) { // process voxel_gi_instances
		uint index1 = instances.data[instance_index].gi_offset & 0xFFFF;
		uint index2 = instances.data[instance_index].gi_offset >> 16;
		voxel_gi_buffer.x = index1 & 0xFFu;
		voxel_gi_buffer.y = index2 & 0xFFu;
	} else {
		voxel_gi_buffer.x = 0xFF;
		voxel_gi_buffer.y = 0xFF;
	}
#endif

#ifdef MODE_RENDER_RR_GUIDE
	{
		// Diffuse albedo: what the surface scatters. Specular albedo: the average reflectance seen from this angle (the split
		// sum environment term, Karis's analytic fit), which is what makes a reflection's colour and strength a guide.
		float rr_metallic = clamp(metallic, 0.0, 1.0);
		vec3 rr_f0 = mix(vec3(0.16 * specular * specular), albedo, rr_metallic);
		float rr_n_dot_v = clamp(abs(dot(normal, view)), 0.0001, 1.0);
		const vec4 rr_c0 = vec4(-1.0, -0.0275, -0.572, 0.022);
		const vec4 rr_c1 = vec4(1.0, 0.0425, 1.04, -0.04);
		vec4 rr_r = clamp(roughness, 0.0, 1.0) * rr_c0 + rr_c1;
		float rr_a004 = min(rr_r.x * rr_r.x, exp2(-9.28 * rr_n_dot_v)) * rr_r.x + rr_r.y;
		vec2 rr_ab = vec2(-1.04, 1.04) * rr_a004 + rr_r.zw;
		rr_diffuse_albedo_buffer = vec4(albedo * (1.0 - rr_metallic), 1.0);
		rr_specular_albedo_buffer = vec4(rr_f0 * rr_ab.x + rr_ab.y * clamp(50.0 * rr_f0.g, 0.0, 1.0), 1.0);
	}
#endif

#endif //MODE_RENDER_NORMAL_ROUGHNESS

//nothing happens, so a tree-ssa optimizer will result in no fragment shader :)
#else

	// multiply by albedo
	diffuse_light *= albedo; // ambient must be multiplied by albedo at the end

	// apply direct light AO
	diffuse_light *= ao;
	direct_specular_light *= ao;

	// apply metallic
	diffuse_light *= 1.0 - metallic;
	ambient_light *= 1.0 - metallic;

#if defined(DIFFUSE_OREN_NAYAR) && !defined(MODE_UNSHADED)
	// Sky and indirect light by the model's directional albedo rather than Lambert's (the albedo is in it already).
	ambient_light *= eon_ambient_albedo(albedo.rgb, clamp(dot(normal, view), float(0.0), float(1.0)), roughness);
#endif

#if defined(DIFFUSE_ENERGY_PRESERVATION) && !defined(DIFFUSE_TOON) && !defined(MODE_UNSHADED)
	ambient_light *= diffuse_energy;
// A light() function writes what it wants; without a specular highlight there is nothing to take from.
#if !defined(LIGHT_CODE_USED) && !defined(SPECULAR_DISABLED) && !defined(SPECULAR_TOON)
	diffuse_light *= diffuse_energy;
#endif
#endif

#if defined(LIGHT_IRIDESCENCE_USED) && !defined(MODE_UNSHADED)
	diffuse_light *= iridescence_base_scale();
	ambient_light *= iridescence_base_scale();
#endif

#if defined(LIGHT_SHEEN_USED) && !defined(MODE_UNSHADED)
	sheen_layer(ao, diffuse_light, ambient_light, direct_specular_light, indirect_specular_light);
#endif

#ifndef FOG_DISABLED
	//restore fog
	fog = vec4(unpackHalf2x16(fog_rg), unpackHalf2x16(fog_ba));
#endif //!FOG_DISABLED

#ifdef MODE_SEPARATE_SPECULAR

#ifdef SSS_MODE_WORLD_RADIUS
	sss_albedo_buffer = vec4(albedo.rgb, 1.0);
#endif

#ifdef MODE_UNSHADED
	diffuse_buffer = vec4(albedo.rgb, 0.0);
	specular_buffer = vec4(0.0);

#else

#ifdef SSS_MODE_WORLD_RADIUS
	// Stored in micrometres, which the scattering pass tells from a strength by its size. Without the pass, nothing.
	if (bool(implementation_data.ss_effects_flags & SCREEN_SPACE_EFFECTS_FLAGS_USE_SSS) && sss_strength > 2e-6) {
		sss_strength = min(sss_strength, 0.06) * 1e6;
	} else {
		sss_strength = 0.0;
	}
#endif
#ifdef SSS_MODE_SKIN
	sss_strength = -sss_strength;
#endif
	diffuse_buffer = vec4(emission + diffuse_light + ambient_light, sss_strength);
	specular_buffer = vec4(direct_specular_light + indirect_specular_light, metallic);
#endif

#ifndef FOG_DISABLED
	diffuse_buffer.rgb = diffuse_buffer.rgb * fog.a + fog.rgb;
	specular_buffer.rgb = specular_buffer.rgb * fog.a;
#endif //!FOG_DISABLED

#else //MODE_SEPARATE_SPECULAR

	alpha *= scene_data.pass_alpha_multiplier;

#ifdef MODE_UNSHADED
	frag_color = vec4(albedo, alpha);
#else
	frag_color = vec4(emission + ambient_light + diffuse_light + direct_specular_light + indirect_specular_light, alpha);
//frag_color = vec4(1.0);
#endif //USE_NO_SHADING

#ifndef FOG_DISABLED
	frag_color.rgb = frag_color.rgb * fog.a + fog.rgb;
#endif //!FOG_DISABLED

#if defined(PREMUL_ALPHA_USED) && !defined(MODE_RENDER_DEPTH)
	frag_color.rgb *= premul_alpha;
#endif //PREMUL_ALPHA_USED

#endif //MODE_SEPARATE_SPECULAR

#endif //MODE_RENDER_DEPTH
#ifdef MOTION_VECTORS
	vec2 position_clip = (screen_position.xy / screen_position.w) - scene_data.taa_jitter;
	vec2 prev_position_clip = (prev_screen_position.xy / prev_screen_position.w) - scene_data_block.prev_data.taa_jitter;

	vec2 position_uv = position_clip * vec2(0.5, 0.5);
	vec2 prev_position_uv = prev_position_clip * vec2(0.5, 0.5);

	motion_vector = prev_position_uv - position_uv;
#endif
}

void main() {
#ifdef UBERSHADER
	bool front_facing = gl_FrontFacing;
	if (uc_cull_mode() == POLYGON_CULL_BACK && !front_facing) {
		discard;
	} else if (uc_cull_mode() == POLYGON_CULL_FRONT && front_facing) {
		discard;
	}
#endif
#ifdef MODE_DUAL_PARABOLOID

	if (dp_clip > 0.0) {
		discard;
	}
#ifdef DUAL_PARABOLOID_DEPTH
	// The distance along this texel's own ray to the triangle's plane. The ray is the paraboloid undone on the
	// interpolated xy; the interpolated position lies on the plane, but not on the ray.
	float dp_r2 = dot(vertex_interp.xy, vertex_interp.xy);
	vec3 dp_ray = vec3(2.0 * vertex_interp.xy, dp_r2 - 1.0) / (dp_r2 + 1.0);
	vec3 dp_plane = cross(dFdx(dp_position_clip.xyz), dFdy(dp_position_clip.xyz));
	float dp_facing = dot(dp_plane, dp_ray);
	float dp_distance = abs(dp_facing) > 1e-4 * length(dp_plane) ? dot(dp_plane, dp_position_clip.xyz) / dp_facing : 0.0; // Edge on.
	// Triangle edges are straight in the map and curved in truth, so a texel on an edge can lie outside the triangle,
	// where its plane can pass nearer than anything there is. Never nearer than the interpolated position.
	dp_distance = max(dp_distance, length(dp_position_clip.xyz));
	// Reversed depth, as the vertex shader's.
	gl_FragDepth = 1.0 - min(dp_distance / scene_data_block.data.z_far, 1.0);
#endif
#endif

	fragment_shader(scene_data_block.data);
}
