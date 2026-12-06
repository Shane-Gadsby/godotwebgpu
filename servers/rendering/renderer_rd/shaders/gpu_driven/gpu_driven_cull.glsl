#[compute]

#version 450

#VERSION_DEFINES

// GPU-driven rendering: decides which instances of the scene renderer's draws are drawn.
//
// The CPU still builds the render list and sorts it, so every draw keeps its material, its pipeline and its place in
// the batching order. What moves to the GPU is the choice of which instances of a draw survive. Three kernels:
//
// MODE_TEST: one thread per element of a run of mesh instances (the renderer draws a run of equal elements as one
//   instanced draw whose instance number picks the element's instance data). Tests the element's bounds, which the CPU
//   supplies in world space, and records whether it is drawn.
// MODE_BUILD: turns the flags into commands. Every streak of drawn elements next to each other becomes one indexed
//   indirect command (instance count = the streak, first instance = where it starts; the scene shader adds the first
//   instance to the push constant's base index), so a run that is drawn whole stays one instanced draw, and the draw
//   reads how many commands there are from a count (multi draw indirect count).
// MODE_MULTIMESH: one thread per instance of one MultiMesh. Works the bounds out from the transform in the MultiMesh's
//   own buffer (which no CPU code looks at), and copies the survivors' data to the front of another buffer the draw uses
//   in its place, with the survivor count as the draw's instance count: one instanced draw however many survive.
//
// A view is the camera (frustum, a pyramid of last frame's depth, a smallest size in pixels) or the light of one shadow
// map (frustum only), so one dispatch per kernel serves every view of a frame.

layout(local_size_x = 64, local_size_y = 1, local_size_z = 1) in;

struct View {
	vec4 planes[6]; // outward normals: a point is outside when dot(n, p) + d > 0
	vec4 camera_near; // xyz position, w near plane distance
	vec4 params; // x smallest size in pixels that is drawn (0: no size test), y pixels per unit at distance 1, z 1 when orthographic
	mat4 prev_viewproj; // last frame's view and projection, to look up where things were in its depth
	mat4 viewproj; // this frame's, to tell how far the view moved since
	vec4 hzb; // x 1 when there is a depth pyramid from last frame, y its mip count, zw its size
};

layout(set = 0, binding = 0, std430) restrict readonly buffer Views {
	View data[];
}
views;

layout(set = 0, binding = 1, std430) restrict buffer Counts {
	uint data[];
}
counts;

layout(set = 0, binding = 2, std430) restrict buffer Commands {
	uint data[]; // 5 uints each: index count, instance count, first index, base vertex, first instance
}
commands;

layout(set = 0, binding = 3, std430) restrict buffer Stats {
	uint data[]; // 0: tested, 1: outside the view, 2: occluded, 3: too small, 4: drawn
}
stats;

layout(set = 0, binding = 4) uniform sampler2D hzb;

#ifdef MODE_MULTIMESH

layout(set = 1, binding = 0, std430) restrict readonly buffer Source {
	float data[];
}
source;

layout(set = 1, binding = 1, std430) restrict writeonly buffer Destination {
	float data[];
}
destination;

layout(push_constant, std430) uniform Params {
	vec4 owner_x; // the MultiMesh node's transform to world, rows
	vec4 owner_y;
	vec4 owner_z;
	vec4 aabb_center; // of one mesh surface, in its own space
	vec4 aabb_half;
	uint instance_count;
	uint stride; // floats per instance
	uint first_float; // of instance 0 (the interpolated MultiMesh keeps two copies)
	uint prev_float; // of instance 0 in the previous frame's copy; the same as first_float when there is none
	uint command_slot; // the draw's command
	uint view_index;
	uint pad0;
	uint pad1;
}
params;

#else

struct Item {
	vec3 aabb_min;
	uint run;
	vec3 aabb_max;
	uint first_instance; // the element's position in its run
};

struct Run {
	uint index_count;
	uint region_offset; // first command of this draw's region
	uint count_slot;
	uint view_index;
	uint item_count;
	uint pad0;
	uint pad1;
	uint pad2;
};

layout(set = 0, binding = 5, std430) restrict readonly buffer Items {
	Item data[];
}
items;

layout(set = 0, binding = 6, std430) restrict readonly buffer Runs {
	Run data[];
}
runs;

layout(set = 0, binding = 7, std430) restrict buffer Visible {
	uint data[]; // 1 when the item is drawn
}
visible;

layout(push_constant, std430) uniform Params {
	uint item_count;
	uint pad0;
	uint pad1;
	uint pad2;
}
params;

#endif

// What the box is for the view: 0 drawn, 1 outside the frustum, 2 occluded, 3 too small.
uint classify(View view, vec3 center, vec3 half_extent) {
	for (int i = 0; i < 6; i++) {
		vec3 n = view.planes[i].xyz;
		if (dot(n, center) + view.planes[i].w > dot(abs(n), half_extent)) {
			return 1u;
		}
	}

	if (view.params.x > 0.0) {
		// Sphere around the box: the size on screen of the whole of it.
		float radius = length(half_extent);
		float dist = max(view.params.z > 0.5 ? 1.0 : length(center - view.camera_near.xyz) - radius, view.camera_near.w);
		float size_px = 2.0 * radius * view.params.y / (view.params.z > 0.5 ? 1.0 : dist);
		if (size_px < view.params.x) {
			return 3u;
		}
	}

	if (view.hzb.x > 0.5) {
		vec2 lo = vec2(1e9);
		vec2 hi = vec2(-1e9);
		float nearest = -1e9;
		// How far the box's centre moved across the screen since last frame. What the move uncovers is next to what was
		// hidden then, so the area looked up grows by it: an instance just coming out from behind something stays.
		vec4 clip_now = view.viewproj * vec4(center, 1.0);
		vec4 clip_then = view.prev_viewproj * vec4(center, 1.0);
		if (clip_now.w <= 0.0001 || clip_then.w <= 0.0001) {
			return 0u;
		}
		vec2 moved = abs(clip_now.xy / clip_now.w - clip_then.xy / clip_then.w) * 0.5;
		for (int i = 0; i < 8; i++) {
			vec3 corner = center + half_extent * vec3(float(i & 1) * 2.0 - 1.0, float((i >> 1) & 1) * 2.0 - 1.0, float((i >> 2) & 1) * 2.0 - 1.0);
			vec4 clip = view.prev_viewproj * vec4(corner, 1.0);
			if (clip.w <= 0.0001) {
				return 0u; // It touches or crosses the camera plane: never culled.
			}
			vec3 ndc = clip.xyz / clip.w;
			lo = min(lo, ndc.xy);
			hi = max(hi, ndc.xy);
			nearest = max(nearest, ndc.z);
		}
		vec2 uv_lo = clamp(lo * 0.5 + 0.5 - moved * 1.5, vec2(0.0), vec2(1.0));
		vec2 uv_hi = clamp(hi * 0.5 + 0.5 + moved * 1.5, vec2(0.0), vec2(1.0));
		if (uv_hi.x > uv_lo.x && uv_hi.y > uv_lo.y) {
			// A texel of margin each way, for the jitter of anti-aliasing and rounding.
			vec2 extent = (uv_hi - uv_lo) * view.hzb.zw + 2.0;
			float mip = clamp(ceil(log2(max(extent.x, extent.y))), 0.0, view.hzb.y - 1.0);
			float farthest = min(min(textureLod(hzb, uv_lo, mip).x, textureLod(hzb, vec2(uv_hi.x, uv_lo.y), mip).x), min(textureLod(hzb, vec2(uv_lo.x, uv_hi.y), mip).x, textureLod(hzb, uv_hi, mip).x));
			if (nearest * 1.002 < farthest) {
				return 2u;
			}
		}
	}
	return 0u;
}

void main() {
	uint thread = gl_GlobalInvocationID.x;

#if defined(MODE_MULTIMESH)
	if (thread >= params.instance_count) {
		return;
	}
	View view = views.data[params.view_index];

	uint at = params.first_float + thread * params.stride;
	// Rows of the instance's own transform (x basis row with origin x, ...).
	vec4 lx = vec4(source.data[at + 0u], source.data[at + 1u], source.data[at + 2u], source.data[at + 3u]);
	vec4 ly = vec4(source.data[at + 4u], source.data[at + 5u], source.data[at + 6u], source.data[at + 7u]);
	vec4 lz = vec4(source.data[at + 8u], source.data[at + 9u], source.data[at + 10u], source.data[at + 11u]);

	// world = owner * local: rows of the product.
	vec3 lo = vec3(lx.w, ly.w, lz.w);
	vec4 wx = vec4(dot(params.owner_x.xyz, vec3(lx.x, ly.x, lz.x)), dot(params.owner_x.xyz, vec3(lx.y, ly.y, lz.y)), dot(params.owner_x.xyz, vec3(lx.z, ly.z, lz.z)), dot(params.owner_x.xyz, lo) + params.owner_x.w);
	vec4 wy = vec4(dot(params.owner_y.xyz, vec3(lx.x, ly.x, lz.x)), dot(params.owner_y.xyz, vec3(lx.y, ly.y, lz.y)), dot(params.owner_y.xyz, vec3(lx.z, ly.z, lz.z)), dot(params.owner_y.xyz, lo) + params.owner_y.w);
	vec4 wz = vec4(dot(params.owner_z.xyz, vec3(lx.x, ly.x, lz.x)), dot(params.owner_z.xyz, vec3(lx.y, ly.y, lz.y)), dot(params.owner_z.xyz, vec3(lx.z, ly.z, lz.z)), dot(params.owner_z.xyz, lo) + params.owner_z.w);

	vec3 c = params.aabb_center.xyz;
	vec3 e = params.aabb_half.xyz;
	vec3 center = vec3(dot(wx.xyz, c) + wx.w, dot(wy.xyz, c) + wy.w, dot(wz.xyz, c) + wz.w);
	vec3 half_extent = vec3(dot(abs(wx.xyz), e), dot(abs(wy.xyz), e), dot(abs(wz.xyz), e));

	uint result = classify(view, center, half_extent);
	atomicAdd(stats.data[0], 1u);
	if (result != 0u) {
		atomicAdd(stats.data[result], 1u);
		return;
	}
	// The command's instance count is the number of survivors, and a survivor's place among them.
	uint slot = atomicAdd(commands.data[params.command_slot * 5u + 1u], 1u);
	for (uint f = 0u; f < params.stride; f++) {
		destination.data[params.first_float + slot * params.stride + f] = source.data[at + f];
	}
	if (params.prev_float != params.first_float) {
		uint from = params.prev_float + thread * params.stride;
		for (uint f = 0u; f < params.stride; f++) {
			destination.data[params.prev_float + slot * params.stride + f] = source.data[from + f];
		}
	}
	atomicAdd(stats.data[4], 1u);
	if (thread == 0xFFFFFFFFu) {
		counts.data[0] = 0u; // Never taken: every mode binds the same buffers, so every mode has to use them.
	}

#elif defined(MODE_BUILD)
	if (thread >= params.item_count) {
		return;
	}
	Item item = items.data[thread];
	if (visible.data[thread] == 0u || (item.first_instance > 0u && visible.data[thread - 1u] != 0u)) {
		return; // Not drawn, or the streak it is in started before it.
	}
	Run run = runs.data[item.run];
	uint length = 1u;
	while (item.first_instance + length < run.item_count && visible.data[thread + length] != 0u) {
		length++;
	}
	uint slot = atomicAdd(counts.data[run.count_slot], 1u);
	uint out_at = (run.region_offset + slot) * 5u;
	commands.data[out_at + 0u] = run.index_count;
	commands.data[out_at + 1u] = length;
	commands.data[out_at + 2u] = 0u;
	commands.data[out_at + 3u] = 0u;
	commands.data[out_at + 4u] = item.first_instance;
	if (thread == 0xFFFFFFFFu) {
		stats.data[0] = uint(views.data[0].params.x + textureLod(hzb, vec2(0.0), 0.0).x); // Never taken, see MODE_MULTIMESH.
	}

#else // MODE_TEST
	if (thread >= params.item_count) {
		return;
	}
	Item item = items.data[thread];
	Run run = runs.data[item.run];
	View view = views.data[run.view_index];

	vec3 center = (item.aabb_min + item.aabb_max) * 0.5;
	vec3 half_extent = (item.aabb_max - item.aabb_min) * 0.5;
	uint result = classify(view, center, half_extent);
	atomicAdd(stats.data[0], 1u);
	visible.data[thread] = result == 0u ? 1u : 0u;
	if (result != 0u) {
		atomicAdd(stats.data[result], 1u);
	} else {
		atomicAdd(stats.data[4], 1u);
	}
	if (thread == 0xFFFFFFFFu) {
		counts.data[0] = commands.data[0]; // Never taken, see MODE_MULTIMESH.
	}
#endif
}
