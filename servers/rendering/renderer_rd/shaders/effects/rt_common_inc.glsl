// Shared by every hardware ray tracing pass (rt_*.glsl). Native Vulkan only: this needs VK_KHR_ray_query.

// Per-frame data, set 0 binding 0. Matrices follow the SSR passes: `projection` includes the depth correction, so a
// depth buffer value (reverse Z, 0 is the far plane) and uv in [0, 1] go straight through `inv_projection`.
layout(set = 0, binding = 0, std140) uniform RTSceneData {
	mat4 projection;
	mat4 inv_projection;
	mat4 view_to_world;
	mat4 world_to_view;
	mat4 prev_world_to_clip; // World space to the previous frame's corrected clip space, for temporal reprojection.
	mat4 prev_world_to_view;
	vec4 camera_world; // xyz: camera position in world space, w: frame counter.
	vec4 prev_camera_world;
	vec4 size; // xy: size of the internal render in pixels, zw: 1 / size.
}
rt_scene;

float rt_luminance(vec3 p_color) {
	return dot(p_color, vec3(0.2126, 0.7152, 0.0722));
}

uint rt_pcg(uint p_v) {
	uint state = p_v * 747796405u + 2891336453u;
	uint word = ((state >> ((state >> 28u) + 4u)) ^ state) * 277803737u;
	return (word >> 22u) ^ word;
}

// Two uniform random numbers in [0, 1) for this pixel, frame and sample.
vec2 rt_random2(ivec2 p_pixel, uint p_frame, uint p_sample) {
	uint seed = rt_pcg(uint(p_pixel.x) + rt_pcg(uint(p_pixel.y) + rt_pcg(p_frame * 16u + p_sample)));
	uint a = rt_pcg(seed);
	uint b = rt_pcg(a ^ 0x9e3779b9u);
	return vec2(float(a) * (1.0 / 4294967296.0), float(b) * (1.0 / 4294967296.0));
}

// Interleaved tracing: with p_interleave of 2 or 4 a pixel is traced only every 2nd or 4th frame (a checkerboard, or a
// 2x2 block in turn) and the denoiser carries the history of the others forward. 1 traces every pixel every frame.
bool rt_pixel_traced(ivec2 p_pixel, uint p_frame, uint p_interleave) {
	if (p_interleave == 2u) {
		return uint((p_pixel.x + p_pixel.y) & 1) == (p_frame & 1u);
	} else if (p_interleave >= 4u) {
		return uint((p_pixel.x & 1) + 2 * (p_pixel.y & 1)) == ((p_frame * 3u) & 3u);
	}
	return true;
}

// Bit set in a trace pass's interleave when its dispatch covers only the traced pixels (RaytracingEffects::
// trace_dispatch_size()): a quarter or half of the threads, each mapped onto the pixel rt_pixel_traced() picks in its
// 2x2 block or row pair. Without it every pixel gets a thread and the untraced ones return at once, which leaves three
// lanes in four of every warp idle at an interleave of 4 while the fourth traces.
#define RT_INTERLEAVE_COMPACT 0x100u

// The pixel a trace pass's thread works on, and whether it traces it this frame (the same pixels either way).
bool rt_trace_pixel(uvec2 p_thread, uint p_frame, uint p_interleave, out ivec2 r_pixel) {
	uint interleave = p_interleave & 0xFFu;
	if ((p_interleave & RT_INTERLEAVE_COMPACT) == 0u || interleave < 2u) {
		r_pixel = ivec2(p_thread);
		return rt_pixel_traced(r_pixel, p_frame, interleave);
	}
	if (interleave == 2u) {
		// One pixel of each horizontal pair, alternating by row and frame: the checkerboard of rt_pixel_traced().
		r_pixel = ivec2(int(p_thread.x * 2u + ((p_thread.y + p_frame) & 1u)), int(p_thread.y));
	} else {
		uint k = (p_frame * 3u) & 3u;
		r_pixel = ivec2(p_thread * 2u + uvec2(k & 1u, k >> 1u));
	}
	return true;
}

vec3 rt_view_position(vec2 p_uv, float p_depth) {
	vec4 p = rt_scene.inv_projection * vec4(p_uv * 2.0 - 1.0, p_depth, 1.0);
	return p.xyz / p.w;
}

// Roughness as the normal and roughness buffer stores it (see screen_space_reflection.glsl).
float rt_decode_roughness(float p_stored) {
	float r = p_stored;
	if (r > 0.5) {
		r = 1.0 - r;
	}
	return r / (127.0 / 255.0);
}

mat3 rt_basis(vec3 p_n) {
	vec3 up = abs(p_n.z) < 0.999 ? vec3(0.0, 0.0, 1.0) : vec3(1.0, 0.0, 0.0);
	vec3 t = normalize(cross(up, p_n));
	vec3 b = cross(p_n, t);
	return mat3(t, b, p_n);
}

vec3 rt_cosine_hemisphere(vec2 p_xi) {
	float r = sqrt(p_xi.x);
	float phi = 6.28318530718 * p_xi.y;
	return vec3(r * cos(phi), r * sin(phi), sqrt(max(0.0, 1.0 - p_xi.x)));
}

vec2 rt_disk(vec2 p_xi) {
	float r = sqrt(p_xi.x);
	float phi = 6.28318530718 * p_xi.y;
	return vec2(r * cos(phi), r * sin(phi));
}

// Uniform direction inside a cone around +Z; p_tan_half is the tangent of the half angle.
vec3 rt_cone_direction(vec2 p_xi, float p_tan_half) {
	float r = p_tan_half * sqrt(p_xi.x);
	float phi = 6.28318530718 * p_xi.y;
	return normalize(vec3(r * cos(phi), r * sin(phi), 1.0));
}

// Distance from the camera, along the view direction, of a view space position.
float rt_view_depth(vec3 p_view_pos) {
	return -p_view_pos.z;
}
