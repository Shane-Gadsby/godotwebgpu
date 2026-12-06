#[compute]

#version 450

#VERSION_DEFINES

// Virtualized geometry: picks which clusters of each instance to draw.
//
// One thread per (cluster, instance). A cluster is drawn when it is inside the view and its own error, projected to
// pixels, is within the threshold while its parent's is not (so exactly one cluster of every region of the surface
// is drawn). Survivors append an indexed draw command to the instance's own region of the command buffer, and the
// instance's count is what the draw call reads from the count buffer.
//
// Each instance names the view it is drawn in (the camera, or one shadow map's light), so one dispatch can serve the
// camera and every shadow view of a frame.

layout(local_size_x = 64, local_size_y = 1, local_size_z = 1) in;

struct Cluster {
	vec4 bounds; // xyz center, w radius
	vec4 lod; // the group that made it
	vec4 parent; // the group that consumes it
	float self_error;
	float parent_error;
	uint first_index;
	uint triangle_count_and_level;
};

struct Instance {
	vec4 xform_x; // object to world, rows
	vec4 xform_y;
	vec4 xform_z;
	float max_scale;
	uint base_index; // index into the scene's instance data: goes out as the draw's firstInstance
	uint region_offset; // first command of this instance's region
	uint region_capacity;
	uint count_slot;
	uint view_index;
	uint pad1;
	uint pad2;
};

struct View {
	vec4 planes[6]; // outward normals: a point is outside when dot(n, p) + d > 0
	vec4 camera_near; // xyz position, w near plane distance
	vec4 params; // x pixels per unit at distance 1 (or per unit when orthographic), y error threshold in pixels, z 1 when orthographic
	mat4 prev_viewproj; // last frame's view and projection, to look up where things were in its depth
	vec4 hzb; // x 1 when there is a depth pyramid from last frame, y its mip count, zw its size
};

layout(set = 0, binding = 0, std430) restrict readonly buffer Clusters {
	Cluster data[];
}
clusters;

layout(set = 0, binding = 1, std430) restrict readonly buffer Instances {
	Instance data[];
}
instances;

layout(set = 0, binding = 2, std430) restrict writeonly buffer Commands {
	uint data[]; // 5 uints each: index count, instance count, first index, base vertex, first instance
}
commands;

layout(set = 0, binding = 3, std430) restrict buffer Counts {
	uint data[];
}
counts;

layout(set = 0, binding = 4, std430) restrict readonly buffer Views {
	View data[];
}
views;

// The view of the instance this thread works on (set first thing in main()).
View view;

layout(set = 0, binding = 6) uniform sampler2D hzb;

layout(set = 0, binding = 5, std430) restrict buffer Stats {
	uint data[]; // 0: unused, 1: clusters drawn, 2: triangles drawn, 3: clusters that did not fit their instance's region
}
stats;

layout(push_constant, std430) uniform Params {
	uint instance_first;
	uint instance_count;
	uint cluster_count;
	uint debug; // 1: write the cluster index as the draw's firstInstance (the debug view draws with it)
}
params;

float projected_error(vec4 sphere, float error, vec3 world_center, float scale) {
	if (view.params.z > 0.5) {
		return error * scale * view.params.x;
	}
	float radius = sphere.w * scale;
	float dist = max(length(world_center - view.camera_near.xyz) - radius, view.camera_near.w);
	return error * scale * view.params.x / dist;
}

// Whether a sphere was entirely behind what last frame's depth showed. Looks at the farthest depth of every pixel the
// sphere's bounding box covers; a sphere that touches or crosses the camera plane is never culled.
bool occluded(vec3 center, float radius) {
	vec2 lo = vec2(1e9);
	vec2 hi = vec2(-1e9);
	float nearest = -1e9;
	for (int i = 0; i < 8; i++) {
		vec3 corner = center + radius * vec3(float(i & 1) * 2.0 - 1.0, float((i >> 1) & 1) * 2.0 - 1.0, float((i >> 2) & 1) * 2.0 - 1.0);
		vec4 clip = view.prev_viewproj * vec4(corner, 1.0);
		if (clip.w <= 0.0001) {
			return false;
		}
		vec3 ndc = clip.xyz / clip.w;
		lo = min(lo, ndc.xy);
		hi = max(hi, ndc.xy);
		nearest = max(nearest, ndc.z);
	}
	vec2 uv_lo = clamp(lo * 0.5 + 0.5, vec2(0.0), vec2(1.0));
	vec2 uv_hi = clamp(hi * 0.5 + 0.5, vec2(0.0), vec2(1.0));
	if (uv_hi.x <= uv_lo.x || uv_hi.y <= uv_lo.y) {
		return false; // Off screen last frame: nothing to say.
	}
	// A texel of margin each way, for the jitter of anti-aliasing and rounding.
	vec2 extent = (uv_hi - uv_lo) * view.hzb.zw + 2.0;
	float mip = clamp(ceil(log2(max(extent.x, extent.y))), 0.0, view.hzb.y - 1.0);
	float farthest = min(min(textureLod(hzb, uv_lo, mip).x, textureLod(hzb, vec2(uv_hi.x, uv_lo.y), mip).x), min(textureLod(hzb, vec2(uv_lo.x, uv_hi.y), mip).x, textureLod(hzb, uv_hi, mip).x));
	return nearest * 1.002 < farthest;
}

void main() {
	uint cluster_index = gl_GlobalInvocationID.x;
	uint instance_local = gl_GlobalInvocationID.y;
	if (cluster_index >= params.cluster_count || instance_local >= params.instance_count) {
		return;
	}

	Instance inst = instances.data[params.instance_first + instance_local];
	Cluster c = clusters.data[cluster_index];
	view = views.data[inst.view_index];

	float scale = inst.max_scale;

	vec3 center = c.bounds.xyz;
	vec3 world_center = vec3(dot(inst.xform_x.xyz, center) + inst.xform_x.w, dot(inst.xform_y.xyz, center) + inst.xform_y.w, dot(inst.xform_z.xyz, center) + inst.xform_z.w);
	float radius = c.bounds.w * scale;

	// The view.
	for (int i = 0; i < 6; i++) {
		if (dot(view.planes[i].xyz, world_center) + view.planes[i].w > radius) {
			return;
		}
	}

	// Detail: this cluster must be fine enough, and the one that replaces it not.
	vec3 lod_center = c.lod.xyz;
	vec3 lod_world = vec3(dot(inst.xform_x.xyz, lod_center) + inst.xform_x.w, dot(inst.xform_y.xyz, lod_center) + inst.xform_y.w, dot(inst.xform_z.xyz, lod_center) + inst.xform_z.w);
	float self_px = projected_error(c.lod, c.self_error, lod_world, scale);
	if (self_px > view.params.y) {
		return;
	}

	vec3 parent_center = c.parent.xyz;
	vec3 parent_world = vec3(dot(inst.xform_x.xyz, parent_center) + inst.xform_x.w, dot(inst.xform_y.xyz, parent_center) + inst.xform_y.w, dot(inst.xform_z.xyz, parent_center) + inst.xform_z.w);
	float parent_px = projected_error(c.parent, c.parent_error, parent_world, scale);
	if (parent_px <= view.params.y) {
		return;
	}

	if (view.hzb.x > 0.5 && occluded(world_center, radius)) {
		return;
	}

	uint slot = atomicAdd(counts.data[inst.count_slot], 1u);
	if (slot < inst.region_capacity) {
		uint at = (inst.region_offset + slot) * 5u;
		commands.data[at + 0u] = (c.triangle_count_and_level & 0xffffu) * 3u;
		commands.data[at + 1u] = 1u;
		commands.data[at + 2u] = c.first_index;
		commands.data[at + 3u] = 0u;
		commands.data[at + 4u] = params.debug == 1u ? cluster_index : inst.base_index;
		atomicAdd(stats.data[1], 1u);
		atomicAdd(stats.data[2], c.triangle_count_and_level & 0xffffu);
	} else {
		atomicAdd(stats.data[3], 1u);
	}
}
