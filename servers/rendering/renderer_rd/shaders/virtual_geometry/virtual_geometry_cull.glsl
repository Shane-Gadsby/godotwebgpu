#[compute]

#version 450

#VERSION_DEFINES

// Virtualized geometry: picks which clusters of each instance to draw.
//
// A cluster is drawn when it is inside the view and its own error, projected to pixels, is within the threshold while
// its parent's is not (so exactly one cluster of every region of the surface is drawn). Survivors append an indexed
// draw command to the instance's own region of the command buffer, and the instance's count is what the draw call
// reads from the count buffer.
//
// The clusters are gathered into "tasks" of up to 64 neighbouring clusters, each with a sphere around them and the least
// self error and most parent error among them. Two passes:
//   mode 0, one thread per task of each instance: tests the task as a whole (in view, not too coarse everywhere, not
//   too fine everywhere, not hidden) and lists the ones that pass;
//   mode 1, a workgroup per listed task (an indirect dispatch sized by the first pass): a lane per cluster, which tests
//   its cluster and appends the ones that are drawn.
// A task that fails costs one thread's test in the first pass, nothing in the second, so the work follows the tasks (a
// 64th of the clusters) and what is in view, not every cluster of every instance. Mode 2 skips the tasks and tests
// every cluster of the instance's run, one thread each (the way it was before the tasks: a comparison and a fallback).
//
// Each instance names the view it is drawn in (the camera, or one shadow map's light), so one dispatch can serve the
// camera and every shadow view of a frame.

layout(local_size_x = 64, local_size_y = 1, local_size_z = 1) in;

const uint PAGE_WORDS = 8192u; // The most words a page of the payload has
const uint NO_PAGE = 0xffffffffu;
const uint NO_SLOT = 0xffffffffu;

struct Cluster {
	vec4 bounds; // xyz center, w radius
	vec4 lod; // the group that made it
	vec4 parent; // the group that consumes it
	float self_error;
	float parent_error;
	uint data_offset; // Where its vertex table starts, in words from the start of its page
	uint info; // Triangle count in the low 8 bits, vertex count in the next 8, level in the high 16
	uint page;
	uint child_page;
	uint reserved0;
	uint reserved1;
};

struct Task {
	vec4 sphere; // Around every sphere of the clusters in it
	float min_self_error;
	float max_parent_error;
	uint first; // The task's clusters are consecutive from here
	uint count;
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
	uint cluster_first; // flat mode: the clusters this instance tests, the levels that can be drawn in its view
	uint cluster_count;
	float margin; // deformed (skinned or blend shaped) instances: how much nearer than its bind pose a cluster may be, in world units
	uint flags; // 1: deformed. The clusters' bounds are the bind pose's, so no frustum or depth pyramid test of them, and the margin
	float error_scale; // the view's error threshold is this many times bigger for this instance: one whose cut outgrew the ceiling of its region draws coarser
	uint pad1;
};

const uint INSTANCE_FLAG_DEFORMED = 1u;

struct View {
	vec4 planes[6]; // outward normals: a point is outside when dot(n, p) + d > 0
	vec4 camera_near; // xyz position, w near plane distance
	vec4 params; // x pixels per unit at distance 1 (or per unit when orthographic), y error threshold in pixels, z 1 when orthographic, w measurement only: drop clusters whose triangles average under this many square pixels (0: none)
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
	uint data[]; // 0: tasks and clusters tested, 1: clusters drawn, 2: triangles drawn, 3: clusters that did not fit (their instance's region or the index buffer), 4: indices wanted (the cursor in the index buffer)
}
stats;

layout(set = 0, binding = 7, std430) restrict readonly buffer Tasks {
	Task data[];
}
tasks;

layout(set = 0, binding = 8, std430) restrict buffer Work {
	uvec2 data[]; // Tasks that passed the first pass: instance index, task index
}
work;

layout(set = 0, binding = 9, std430) restrict buffer Args {
	uint data[]; // 4 uints per dispatch: the indirect dispatch of the second pass (x counts the listed tasks), then padding
}
args;

layout(set = 0, binding = 10, std430) restrict readonly buffer Pool {
	uint data[]; // The slots of the pool, each a page: its vertex list, then the clusters' vertex tables and triangles
}
pool;

layout(set = 0, binding = 12, std430) restrict readonly buffer PageTable {
	uint data[]; // Per page of this surface, four words: the slot of the pool it is in (or NO_SLOT), where its vertices start in the vertex pool (in vertices), where its page starts in the page buffer (in words, less the words that are not stored: add a cluster's data_offset to it), and padding
}
page_table;

layout(set = 0, binding = 13, std430) restrict buffer Feedback {
	uint data[]; // Per page: the frame the cull last wanted a cluster of it that was not here, then (from page_count on) the frame it last drew from it
}
feedback;

layout(set = 0, binding = 11, std430) restrict writeonly buffer IndexOut {
	uint data[]; // The index buffer the draws read: the 32-bit indices of the clusters drawn this frame
}
index_out;

layout(push_constant, std430) uniform Params {
	uint instance_first;
	uint instance_count;
	uint task_first; // The first task this dispatch covers, and how many tasks the surface has in all
	uint task_total;
	uint debug; // 1: write the cluster index as the draw's firstInstance (the debug view draws with it)
	uint mode;
	uint work_offset; // Where this dispatch's list of tasks starts in `work`, and which `args` entry counts them
	uint args_index;
	uint index_capacity; // The size of `index_out`, in indices
	uint frame; // A frame stamp for the feedback (never 0)
	uint partial; // 1 when some pages of this surface are not resident
	uint page_count;
	uint pooled_vertices; // 1 when the vertices of each resident page are in the vertex pool, at the base its page table entry gives, so the indices point there
	uint histogram; // 1: count the drawn triangles by their estimated size in pixels (stats words 8 to 16)
	uint pad1;
	uint pad2;
}
params;

float projected_error(vec4 sphere, float error, vec3 world_center, float scale, float margin) {
	if (view.params.z > 0.5) {
		return error * scale * view.params.x;
	}
	float radius = sphere.w * scale;
	float dist = max(length(world_center - view.camera_near.xyz) - radius - margin, view.camera_near.w);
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

// What a triangle of the cluster covers on the screen, in square pixels, estimated from the cluster's sphere (half of its
// disc, shared among the triangles). A measurement of how small the triangles are, not a bound.
float estimated_triangle_area(Instance inst, Cluster c) {
	vec3 center = c.bounds.xyz;
	vec3 world_center = vec3(dot(inst.xform_x.xyz, center) + inst.xform_x.w, dot(inst.xform_y.xyz, center) + inst.xform_y.w, dot(inst.xform_z.xyz, center) + inst.xform_z.w);
	float radius = c.bounds.w * inst.max_scale;
	float r_px = view.params.z > 0.5 ? radius * view.params.x : radius * view.params.x / max(length(world_center - view.camera_near.xyz), view.camera_near.w);
	return 1.5707963 * r_px * r_px / float(max(c.info & 0xffu, 1u));
}

// Whether the cluster is drawn in the instance's view.
bool cluster_drawn(Instance inst, Cluster c) {
	float scale = inst.max_scale;

	vec3 center = c.bounds.xyz;
	vec3 world_center = vec3(dot(inst.xform_x.xyz, center) + inst.xform_x.w, dot(inst.xform_y.xyz, center) + inst.xform_y.w, dot(inst.xform_z.xyz, center) + inst.xform_z.w);
	float radius = c.bounds.w * scale;

	// The view. (A deformed instance's clusters are not where their bind pose bounds say: the scene's own visibility test of the
	// posed instance has already passed, and that is all the frustum there is.)
	bool deformed = (inst.flags & INSTANCE_FLAG_DEFORMED) != 0u;
	float margin = deformed ? inst.margin : 0.0;
	if (!deformed) {
		for (int i = 0; i < 6; i++) {
			if (dot(view.planes[i].xyz, world_center) + view.planes[i].w > radius) {
				return false;
			}
		}
	}

	// Detail: this cluster must be fine enough, and the one that replaces it not.
	vec3 lod_center = c.lod.xyz;
	vec3 lod_world = vec3(dot(inst.xform_x.xyz, lod_center) + inst.xform_x.w, dot(inst.xform_y.xyz, lod_center) + inst.xform_y.w, dot(inst.xform_z.xyz, lod_center) + inst.xform_z.w);
	float self_px = projected_error(c.lod, c.self_error, lod_world, scale, margin);

	vec3 parent_center = c.parent.xyz;
	vec3 parent_world = vec3(dot(inst.xform_x.xyz, parent_center) + inst.xform_x.w, dot(inst.xform_y.xyz, parent_center) + inst.xform_y.w, dot(inst.xform_z.xyz, parent_center) + inst.xform_z.w);
	float parent_px = projected_error(c.parent, c.parent_error, parent_world, scale, margin);
	if (parent_px <= view.params.y) {
		return false;
	}

	// The one that replaces it is not fine enough, so this is the cluster for the view, if its page is here. When the page
	// of the clusters that would replace a too coarse one is not here, the too coarse one stands in until it arrives.
	bool resident = page_table.data[c.page * 4u] != NO_SLOT;
	bool wanted_missing = false;
	if (self_px <= view.params.y) {
		wanted_missing = !resident;
	} else if (!resident || c.child_page == NO_PAGE || page_table.data[c.child_page * 4u] != NO_SLOT) {
		return false;
	}

	if (!deformed && view.hzb.x > 0.5 && occluded(world_center, radius)) {
		return false;
	}
	if (params.partial != 0u) {
		if (wanted_missing) {
			feedback.data[c.page] = params.frame;
		} else {
			feedback.data[params.page_count + c.page] = params.frame;
		}
	}
	return !wanted_missing;
}

// Writes the 32-bit indices of a cluster into the index buffer from its compact payload: the lanes of a workgroup that
// share the work start at `lane` and step by `stride`. A triangle's corner is a position in the cluster's table, which
// holds a position in the page's vertex list (16 bits); that is the vertex's place in the page's run of the vertex pool (it starts at vertex_base),
// or, without the vertex pool, where the list holds its index in the surface's vertex buffer.
void expand_cluster(Cluster c, uint first, uint lane, uint stride) {
	uint triangles = c.info & 0xffu;
	uint vertices = (c.info >> 8) & 0xffu;
	uint vertex_base = page_table.data[c.page * 4u + 1u];
	uint page_base = page_table.data[c.page * 4u + 2u];
	uint table = page_base + c.data_offset;
	uint byte_base = (table + (vertices + 1u) / 2u) * 4u;
	for (uint i = lane; i < triangles * 3u; i += stride) {
		uint byte_at = byte_base + i;
		uint local = (pool.data[byte_at >> 2u] >> ((byte_at & 3u) * 8u)) & 0xffu;
		uint position = (pool.data[table + (local >> 1u)] >> ((local & 1u) * 16u)) & 0xffffu;
		index_out.data[first + i] = params.pooled_vertices != 0u ? vertex_base + position : pool.data[page_base + position];
	}
}

// Writes a draw command: the cluster's indices are at `first` in the index buffer. A cluster that does not fit gets an
// empty command (the count slot is already taken).
void write_command(Instance inst, uint slot, uint cluster_index, uint triangles, uint first, bool fits) {
	uint at = (inst.region_offset + slot) * 5u;
	commands.data[at + 0u] = fits ? triangles * 3u : 0u;
	commands.data[at + 1u] = 1u;
	commands.data[at + 2u] = first;
	commands.data[at + 3u] = 0u;
	commands.data[at + 4u] = params.debug == 1u ? cluster_index : inst.base_index;
}

// Adds a cluster that is drawn to its instance's region, on its own (the mode without tasks).
void append(Instance inst, Cluster c, uint cluster_index) {
	uint triangles = c.info & 0xffu;
	uint slot = atomicAdd(counts.data[inst.count_slot], 1u);
	uint first = atomicAdd(stats.data[4], triangles * 3u);
	bool fits = first + triangles * 3u <= params.index_capacity;
	if (slot < inst.region_capacity) {
		write_command(inst, slot, cluster_index, triangles, first, fits);
		if (fits) {
			expand_cluster(c, first, 0u, 1u);
			atomicAdd(stats.data[1], 1u);
			atomicAdd(stats.data[2], triangles);
		} else {
			atomicAdd(stats.data[3], 1u);
		}
	} else {
		atomicAdd(stats.data[3], 1u);
	}
}

// Whether any cluster of the task can be drawn in the instance's view. Every test is a bound on the clusters' own: a
// task is dropped only when each of its clusters would be.
bool task_visible(Instance inst, Task t) {
	float scale = inst.max_scale;
	vec3 center = t.sphere.xyz;
	vec3 world_center = vec3(dot(inst.xform_x.xyz, center) + inst.xform_x.w, dot(inst.xform_y.xyz, center) + inst.xform_y.w, dot(inst.xform_z.xyz, center) + inst.xform_z.w);
	float radius = t.sphere.w * scale;
	bool deformed = (inst.flags & INSTANCE_FLAG_DEFORMED) != 0u;
	float margin = deformed ? inst.margin : 0.0;

	if (!deformed) {
		for (int i = 0; i < 6; i++) {
			if (dot(view.planes[i].xyz, world_center) + view.planes[i].w > radius) {
				return false;
			}
		}
	}

	float self_px;
	float parent_px;
	if (view.params.z > 0.5) {
		self_px = t.min_self_error * scale * view.params.x;
		parent_px = t.max_parent_error * scale * view.params.x;
	} else {
		float d = length(world_center - view.camera_near.xyz);
		float far_d = d + radius + margin;
		float near_d = max(d - radius - margin, view.camera_near.w);
		self_px = t.min_self_error * scale * view.params.x / far_d;
		parent_px = t.max_parent_error * scale * view.params.x / near_d;
	}
	// Every cluster is too coarse (its own error is over the threshold)... (not while pages are missing: a coarse cluster
	// stands in for finer ones that have not arrived)
	if (params.partial == 0u && self_px > view.params.y * 1.002) {
		return false;
	}
	// ...or every one is replaced by something coarser already.
	if (parent_px <= view.params.y * 0.998) {
		return false;
	}

	if (!deformed && view.hzb.x > 0.5 && occluded(world_center, radius)) {
		return false;
	}
	return true;
}

shared uint wg_count;
shared uint wg_base;
shared uint wg_survivors;
shared uint wg_indices;
shared uint wg_slot_base;
shared uint wg_index_base;
shared uint wg_written;
shared uint written_cluster[64];
shared uint written_first[64];

void main() {
	if (params.mode == 2u) {
		uint instance_local = gl_GlobalInvocationID.y;
		if (instance_local >= params.instance_count) {
			return;
		}
		Instance inst = instances.data[params.instance_first + instance_local];
		view = views.data[inst.view_index];
		view.params.y *= inst.error_scale;
		uint item = gl_GlobalInvocationID.x;
		if (item < inst.cluster_count) {
			uint ci = inst.cluster_first + item;
			Cluster c = clusters.data[ci];
			if (cluster_drawn(inst, c)) {
				append(inst, c, ci);
			}
			atomicAdd(stats.data[0], 1u);
		}
		return;
	}

	if (params.mode == 0u) {
		if (gl_LocalInvocationIndex == 0u) {
			wg_count = 0u;
		}
		barrier();
		uint task_index = params.task_first + gl_GlobalInvocationID.x;
		uint instance_local = gl_GlobalInvocationID.y;
		bool passed = false;
		uint slot = 0u;
		if (instance_local < params.instance_count && task_index < params.task_total) {
			Instance inst = instances.data[params.instance_first + instance_local];
			view = views.data[inst.view_index];
			view.params.y *= inst.error_scale;
			passed = task_visible(inst, tasks.data[task_index]);
			if (passed) {
				slot = atomicAdd(wg_count, 1u);
			}
		}
		barrier();
		if (gl_LocalInvocationIndex == 0u && wg_count > 0u) {
			wg_base = atomicAdd(args.data[params.args_index * 4u], wg_count);
		}
		barrier();
		if (passed) {
			work.data[params.work_offset + wg_base + slot] = uvec2(params.instance_first + instance_local, task_index);
		}
		return;
	}

	// Mode 1: this workgroup's task. The lanes test a cluster each; the ones drawn take their places in the instance's
	// region and in the index buffer through shared counters, so the global atomics are touched once per workgroup, and
	// then all the lanes write the indices of each drawn cluster in turn.
	uvec2 listed = work.data[params.work_offset + gl_WorkGroupID.x];
	Instance inst = instances.data[listed.x];
	view = views.data[inst.view_index];
	view.params.y *= inst.error_scale;
	Task t = tasks.data[listed.y];
	uint lane = gl_LocalInvocationIndex;
	if (lane == 0u) {
		wg_survivors = 0u;
		wg_indices = 0u;
		wg_written = 0u;
	}
	barrier();

	uint ci = t.first + lane;
	Cluster c;
	bool drawn = false;
	uint slot = 0u;
	uint index_offset = 0u;
	if (lane < t.count) {
		c = clusters.data[ci];
		drawn = cluster_drawn(inst, c);
		if (drawn && (params.histogram != 0u || view.params.w > 0.0)) {
			float area = estimated_triangle_area(inst, c);
			if (view.params.w > 0.0 && area < view.params.w) {
				drawn = false;
			} else if (params.histogram != 0u) {
				uint bin = area < 0.25 ? 0u : (area < 0.5 ? 1u : (area < 1.0 ? 2u : (area < 2.0 ? 3u : (area < 4.0 ? 4u : (area < 8.0 ? 5u : (area < 16.0 ? 6u : (area < 32.0 ? 7u : 8u)))))));
				atomicAdd(stats.data[8u + bin], c.info & 0xffu);
			}
		}
		if (drawn) {
			slot = atomicAdd(wg_survivors, 1u);
			index_offset = atomicAdd(wg_indices, (c.info & 0xffu) * 3u);
		}
	}
	barrier();
	if (lane == 0u) {
		if (wg_survivors > 0u) {
			wg_slot_base = atomicAdd(counts.data[inst.count_slot], wg_survivors);
			wg_index_base = atomicAdd(stats.data[4], wg_indices);
		}
		atomicAdd(stats.data[0], t.count);
	}
	barrier();

	if (drawn) {
		uint triangles = c.info & 0xffu;
		uint s = wg_slot_base + slot;
		uint first = wg_index_base + index_offset;
		bool fits = first + triangles * 3u <= params.index_capacity;
		if (s < inst.region_capacity) {
			write_command(inst, s, ci, triangles, first, fits);
		}
		if (s < inst.region_capacity && fits) {
			uint w = atomicAdd(wg_written, 1u);
			written_cluster[w] = ci;
			written_first[w] = first;
			atomicAdd(stats.data[1], 1u);
			atomicAdd(stats.data[2], triangles);
		} else {
			atomicAdd(stats.data[3], 1u);
		}
	}
	barrier();

	for (uint k = 0u; k < wg_written; k++) {
		expand_cluster(clusters.data[written_cluster[k]], written_first[k], lane, 64u);
	}
}
