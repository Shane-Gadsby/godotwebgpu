#[vertex]

#version 450

#VERSION_DEFINES

// Debug view for virtualized geometry: draws the clusters the cull pass chose with a flat colour per cluster or per
// level of detail. The cull pass writes the cluster's index as the draw's firstInstance in this mode.

struct Cluster {
	vec4 bounds;
	vec4 lod;
	vec4 parent;
	float self_error;
	float parent_error;
	uint data_offset;
	uint info; // Triangle count in the low 8 bits, vertex count in the next 8, level in the high 16
	uint page;
	uint child_page;
	uint reserved0;
	uint reserved1;
};

layout(location = 0) in vec3 vertex_attrib;

layout(set = 0, binding = 0, std430) restrict readonly buffer Clusters {
	Cluster data[];
}
clusters;

layout(push_constant, std430) uniform Params {
	mat4 projection; // Depth corrected, with the camera's view.
	vec4 xform_x; // Object to world, rows.
	vec4 xform_y;
	vec4 xform_z;
	uint mode; // 0: colour per cluster, 1: colour per level, 2: colour per page
	uint level_count;
	uint pad0;
	uint pad1;
}
params;

layout(location = 0) out flat uint cluster_id_interp;
layout(location = 1) out flat uint level_interp;
layout(location = 2) out vec3 world_interp;
layout(location = 3) out flat uint page_interp;

void main() {
	vec3 world = vec3(dot(params.xform_x.xyz, vertex_attrib) + params.xform_x.w, dot(params.xform_y.xyz, vertex_attrib) + params.xform_y.w, dot(params.xform_z.xyz, vertex_attrib) + params.xform_z.w);
	uint id = uint(gl_InstanceIndex);
	cluster_id_interp = id;
	level_interp = clusters.data[id].info >> 16;
	page_interp = clusters.data[id].page;
	world_interp = world;
	gl_Position = params.projection * vec4(world, 1.0);
}

#[fragment]

#version 450

#VERSION_DEFINES

layout(push_constant, std430) uniform Params {
	mat4 projection;
	vec4 xform_x;
	vec4 xform_y;
	vec4 xform_z;
	uint mode;
	uint level_count;
	uint pad0;
	uint pad1;
}
params;

layout(location = 0) in flat uint cluster_id_interp;
layout(location = 1) in flat uint level_interp;
layout(location = 2) in vec3 world_interp;
layout(location = 3) in flat uint page_interp;

layout(location = 0) out vec4 frag_color;

uint pcg(uint v) {
	uint state = v * 747796405u + 2891336453u;
	uint word = ((state >> ((state >> 28u) + 4u)) ^ state) * 277803737u;
	return (word >> 22u) ^ word;
}

vec3 hsv(float h, float s, float v) {
	vec3 k = clamp(abs(fract(h + vec3(0.0, 2.0 / 3.0, 1.0 / 3.0)) * 6.0 - 3.0) - 1.0, 0.0, 1.0);
	return v * mix(vec3(1.0), k, s);
}

void main() {
	vec3 albedo;
	if (params.mode == 0u) {
		float h = float(pcg(cluster_id_interp) & 0xffffu) / 65536.0;
		albedo = hsv(h, 0.6, 0.9);
	} else if (params.mode == 2u) {
		float h = float(pcg(page_interp * 7919u + 13u) & 0xffffu) / 65536.0;
		albedo = hsv(h, 0.7, 0.9);
	} else {
		float t = float(level_interp) / float(max(params.level_count - 1u, 1u));
		albedo = hsv(0.66 * (1.0 - t), 0.85, 0.95);
	}
	// Flat shading from the screen derivatives, so the shape stays readable under the colors.
	vec3 n = normalize(cross(dFdx(world_interp), dFdy(world_interp)));
	float shade = 0.45 + 0.55 * abs(dot(n, normalize(vec3(0.4, 0.8, 0.45))));
	frag_color = vec4(albedo * shade, 1.0);
}
