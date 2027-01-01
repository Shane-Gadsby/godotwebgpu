/* clang-format off */
#[modes]

mode_default =

#[specializations]

#[vertex]

#define FOG_VERTEX_SHADER
#include "volumetric_fog_inc.glsl"

// One quad for every depth slice the volume reaches (one instance each), over the cells it can cover.
uniform highp vec3 froxel_min;
uniform highp vec3 froxel_max;

/* clang-format on */

void main() {
	int slice = int(froxel_min.z) + gl_InstanceID;
	int cols = int(fog_params.fog_grid.w);
	vec2 cells = fog_params.fog_grid.xy;
	vec2 atlas = cells * vec2(float(cols), float((int(fog_params.fog_grid.z) + cols - 1) / cols));
	vec2 corner = vec2(float(gl_VertexID == 1 || gl_VertexID == 2 || gl_VertexID == 4), float(gl_VertexID >= 2 && gl_VertexID != 3));
	vec2 pos = mix(froxel_min.xy, froxel_max.xy, corner) + vec2(float(slice % cols), float(slice / cols)) * cells;
	gl_Position = vec4(pos / atlas * 2.0 - 1.0, 0.0, 1.0);
}

/* clang-format off */
#[fragment]
/* clang-format on */

#include "srgb_inc.glsl"
#include "stdlib_inc.glsl"
#include "volumetric_fog_inc.glsl"

#define M_PI 3.14159265359

// The material of a FogVolume (shader_type fog), written per froxel as in Forward+'s volumetric_fog.glsl: how much fog the
// volume adds, what it scatters and what it gives off. The volumes are blended additively.

uniform highp sampler2D global_shader_parameters_texture; //texunit:-1
#define GLOBAL_SHADER_UNIFORM_TEXTURE_WIDTH_MASK ((1 << GLOBAL_SHADER_UNIFORM_TEXTURE_WIDTH_SHIFT) - 1)
#define global_shader_uniforms(m_index) texelFetch(global_shader_parameters_texture, ivec2(int(m_index) & GLOBAL_SHADER_UNIFORM_TEXTURE_WIDTH_MASK, int(m_index) >> GLOBAL_SHADER_UNIFORM_TEXTURE_WIDTH_SHIFT), 0)

uniform highp mat4 volume_from_world;
uniform highp vec3 volume_position;
uniform highp vec3 volume_size;
uniform highp int volume_shape;
uniform highp float scene_time;
uniform highp uint source_color_mask;

// What a sample of a source_color texture is wrapped in by the shader compiler.
vec4 source_color_decode(vec4 p_color, bool p_decode) {
	return p_decode ? vec4(srgb_to_linear(p_color.rgb), p_color.a) : p_color;
}

/* clang-format off */
#ifdef MATERIAL_UNIFORMS_USED
layout(std140) uniform MaterialUniforms { // ubo:3

#MATERIAL_UNIFORMS

};
#endif
/* clang-format on */

#include "matrix_store_inc.glsl"
#GLOBALS

layout(location = 0) out highp vec4 frag_scattering;
layout(location = 1) out highp vec4 frag_emission;

void main() {
	ivec3 cell;
	if (!fog_fragment_cell(cell)) {
		discard;
	}
	vec3 prev;
	bool reproject;
	vec3 view_pos = fog_cell_view_pos(cell, prev, reproject);
	vec3 world_position = (fog_params.cam_transform * vec4(view_pos, 1.0)).xyz;
	vec3 local_pos = (volume_from_world * vec4(world_position, 1.0)).xyz;

	float density = 0.0;
	vec3 emission = vec3(0.0);
	vec3 albedo = vec3(0.0);

	vec3 uvw = (vec3(cell) + 0.5) / fog_params.fog_grid.xyz;
	vec3 half_size = volume_size / 2.0;
	float sdf = -1.0;
	if (volume_shape == 0) { // Ellipsoid.
		float k0 = length(local_pos / half_size);
		float k1 = length(local_pos / (half_size * half_size));
		sdf = k0 * (k0 - 1.0) / k1;
	} else if (volume_shape == 1) { // Cone, its angle fitted to the volume's size.
		float inv_height = 1.0 / max(0.001, half_size.y);
		float radius = 1.0 / max(0.001, (min(half_size.x, half_size.z) * 0.5));
		float hypotenuse = sqrt(radius * radius + inv_height * inv_height);
		vec2 c = vec2(radius / hypotenuse, inv_height / hypotenuse);
		float q = length(local_pos.xz);
		sdf = max(dot(c, vec2(q, local_pos.y - half_size.y)), -half_size.y - local_pos.y);
	} else if (volume_shape == 2) { // Cylinder.
		vec2 d = abs(vec2(length(local_pos.xz), local_pos.y)) - vec2(min(half_size.x, half_size.z), half_size.y);
		sdf = min(max(d.x, d.y), 0.0) + length(max(d, 0.0));
	} else if (volume_shape == 3) { // Box.
		vec3 q = abs(local_pos) - half_size;
		sdf = length(max(q, 0.0)) + min(max(q.x, max(q.y, q.z)), 0.0);
	}

	float cull_mask = 1.0;
	if (volume_shape <= 3) {
#ifndef SDF_USED
		cull_mask = 1.0 - smoothstep(-0.1, 0.0, sdf);
#endif
		uvw = clamp((local_pos + half_size) / volume_size, 0.0, 1.0);
	}
	if (cull_mask <= 0.0) {
		discard;
	}

	{
#CODE : FOG
	}

#ifdef DENSITY_USED
	density *= cull_mask;
	if (abs(density) <= 0.001) {
		discard;
	}
	float amount = clamp(density, 0.0, 1.0);
	vec3 scattering = vec3(0.0);
	vec3 given_off = vec3(0.0);
#ifdef ALBEDO_USED
	scattering = clamp(albedo * amount, vec3(0.0), vec3(1.0));
#endif
#ifdef EMISSION_USED
	given_off = clamp(emission * amount, vec3(0.0), vec3(4.0));
#endif
	frag_scattering = vec4(scattering, density);
	frag_emission = vec4(given_off, 0.0);
#else
	discard;
#endif // DENSITY_USED
}
