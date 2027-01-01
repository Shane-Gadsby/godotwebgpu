// The Compatibility renderer's froxel grid (GLES3::VolumetricFog). The cells of each depth slice are a tile of a 2D
// atlas, cols tiles to a row: WebGL 2 has neither compute shaders nor layered rendering worth a draw per slice.

#define MAX_FOG_DIRECTIONAL_LIGHTS 8

layout(std140) uniform VolumetricFogParams { // ubo:19
	highp mat4 to_prev_view;
	highp mat4 cam_transform; // View to world.
	highp mat4 radiance_basis; // View to the sky's radiance.
	highp vec4 fog_frustum; // Half extents at the camera (xy) and at the fog's end (zw).
	highp vec4 fog_grid; // Cells: width, height, depth, and tiles to a row.
	highp vec4 fog_z; // The fog's length, the detail spread, the history's share and the anisotropy.
	highp vec4 fog_jitter; // Within a cell, for temporal reprojection.
	highp vec4 base_emission_density;
	highp vec4 base_scattering_ambient; // And how much ambient light is injected.
	highp vec4 ambient_color_sky; // And the sky's share of it.
	highp uvec4 light_counts; // Omni, spot, directional, and flags (1: history is valid).
	highp vec4 fog_frustum_center; // Off the view's axis at the camera (xy) and at the fog's end (zw).
	highp uvec4 area_light_count; // In x.
}
fog_params;

vec2 fog_extent(float p_unit_z) {
	return mix(fog_params.fog_frustum.xy, fog_params.fog_frustum.zw, vec2(p_unit_z));
}

vec2 fog_center(float p_unit_z) {
	return mix(fog_params.fog_frustum_center.xy, fog_params.fog_frustum_center.zw, vec2(p_unit_z));
}

// From a position in the grid (0 to 1, z before the detail spread) to view space.
vec3 fog_view_pos(vec3 p_unit) {
	float z = pow(p_unit.z, fog_params.fog_z.y);
	return vec3((p_unit.xy * 2.0 - 1.0) * fog_extent(z) + fog_center(z), -fog_params.fog_z.x * z);
}

// And back. Outside 0 to 1 is outside the grid.
vec3 fog_grid_pos(vec3 p_view) {
	float z = -p_view.z / fog_params.fog_z.x;
	vec3 unit = vec3((p_view.xy - fog_center(z)) / fog_extent(z) * 0.5 + 0.5, z);
	unit.z = pow(max(z, 0.0), 1.0 / fog_params.fog_z.y);
	return unit;
}

#ifndef FOG_VERTEX_SHADER
// The cell the fragment fills, or false for the atlas's spare tiles.
bool fog_fragment_cell(out ivec3 r_cell) {
	ivec2 size = ivec2(fog_params.fog_grid.xy);
	ivec2 pixel = ivec2(gl_FragCoord.xy);
	ivec2 tile = pixel / size;
	r_cell = ivec3(pixel - tile * size, tile.y * int(fog_params.fog_grid.w) + tile.x);
	return r_cell.z < int(fog_params.fog_grid.z);
}
#endif

ivec2 fog_cell_texel(ivec3 p_cell) {
	int cols = int(fog_params.fog_grid.w);
	return p_cell.xy + ivec2(p_cell.z % cols, p_cell.z / cols) * ivec2(fog_params.fog_grid.xy);
}

// The point of its cell the fragment stands for: the centre, or with temporal reprojection a jittered one, wherever the
// centre was in the last frame's grid. r_prev is that place, and r_reproject is false where there is none.
vec3 fog_cell_view_pos(ivec3 p_cell, out vec3 r_prev, out bool r_reproject) {
	vec3 cell_size = 1.0 / fog_params.fog_grid.xyz;
	vec3 view_pos = fog_view_pos((vec3(p_cell) + 0.5) * cell_size);
	r_prev = vec3(0.0);
	r_reproject = false;
	if ((fog_params.light_counts.w & 1u) != 0u) {
		r_prev = fog_grid_pos((fog_params.to_prev_view * vec4(view_pos, 1.0)).xyz);
		r_reproject = all(greaterThan(r_prev, vec3(0.0))) && all(lessThan(r_prev, vec3(1.0)));
		if (r_reproject) {
			// Only where history can average the jitter out again.
			view_pos = fog_view_pos((vec3(p_cell) + fog_params.fog_jitter.xyz) * cell_size);
		}
	}
	return view_pos;
}

// Trilinear over the atlas: two filtered reads, clamped to their tiles.
vec4 fog_atlas_sample(sampler2D p_atlas, vec3 p_unit) {
	vec3 grid = fog_params.fog_grid.xyz;
	int cols = int(fog_params.fog_grid.w);
	float z = clamp(p_unit.z * grid.z - 0.5, 0.0, grid.z - 1.0);
	int z0 = int(z);
	int z1 = min(z0 + 1, int(grid.z) - 1);
	vec2 cell = clamp(p_unit.xy * grid.xy, vec2(0.5), grid.xy - 0.5);
	vec2 texel_size = 1.0 / vec2(textureSize(p_atlas, 0));
	vec2 uv0 = (cell + vec2(z0 % cols, z0 / cols) * grid.xy) * texel_size;
	vec2 uv1 = (cell + vec2(z1 % cols, z1 / cols) * grid.xy) * texel_size;
	return mix(textureLod(p_atlas, uv0, 0.0), textureLod(p_atlas, uv1, 0.0), z - float(z0));
}
