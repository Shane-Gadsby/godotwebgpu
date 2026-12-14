#[vertex]

#version 450

#VERSION_DEFINES

layout(location = 0) out vec2 uv_interp;

void main() {
	vec2 base_arr[3] = vec2[](vec2(-1.0, -1.0), vec2(-1.0, 3.0), vec2(3.0, -1.0));
	gl_Position = vec4(base_arr[gl_VertexIndex], 0.0, 1.0);
	uv_interp = clamp(gl_Position.xy, vec2(0.0, 0.0), vec2(1.0, 1.0)) * 2.0; // saturate(x) * 2.0
}

#[fragment]

#version 450

#VERSION_DEFINES

// Lays the resolved clouds (environment/clouds.glsl) over the frame, blended into the colour as colour * transmittance +
// light, so it works on a multisampled target as well. The clouds are traced smaller than the frame, each ray stopped at the
// nearest surface in its texel: a pixel takes the four nearest texels bilinearly, weighted by how well the surface each one
// stopped at matches its own, so a tower in the layer gets the cloud traced to the tower and the sky beside it the sky's.

layout(location = 0) in vec2 uv_interp;

layout(set = 0, binding = 0) uniform sampler2D cloud_color;
layout(set = 0, binding = 1) uniform sampler2D cloud_dist;
layout(set = 0, binding = 2) uniform sampler2D scene_depth;

layout(push_constant, std430) uniform Params {
	mat4 view_inv_projection;
	vec4 params; // Unused.
}
params;

layout(location = 0) out vec4 frag_color;

// As the trace stores a ray that nothing stopped (km).
#define CLIP_SKY 6.0e4

// 1 for a texel whose ray stopped at this pixel's own surface (or both at none), falling toward 0 with the difference.
float depth_match(float pixel_km, float clip_km) {
	float mismatch = abs(pixel_km - clip_km) / max(min(pixel_km, clip_km), 1e-3);
	return 1.0 / (1.0 + 400.0 * mismatch * mismatch);
}

void main() {
	vec2 size = vec2(textureSize(scene_depth, 0));
	vec2 uv = gl_FragCoord.xy / size;

	float depth = texelFetch(scene_depth, ivec2(gl_FragCoord.xy), 0).r;
	float pixel_km = CLIP_SKY;
	if (depth > 0.0) {
		// Reverse Z: the sky is at depth 0.
		vec4 view = params.view_inv_projection * vec4(uv * 2.0 - 1.0, depth, 1.0);
		pixel_km = min(0.001 * length(view.xyz / view.w), CLIP_SKY);
	}

	ivec2 isize = textureSize(cloud_color, 0);
	vec2 f = uv * vec2(isize) - 0.5;
	ivec2 base = ivec2(floor(f));
	vec2 w = f - vec2(base);
	vec4 cloud = vec4(0.0);
	float weight = 0.0;
	float best_match = 0.0;
	for (int i = 0; i < 4; i++) {
		ivec2 o = ivec2(i & 1, i >> 1);
		ivec2 q = clamp(base + o, ivec2(0), isize - 1);
		float match = depth_match(pixel_km, texelFetch(cloud_dist, q, 0).y);
		float bw = (o.x == 1 ? w.x : 1.0 - w.x) * (o.y == 1 ? w.y : 1.0 - w.y);
		bw = max(bw, 1e-3) * match;
		cloud += texelFetch(cloud_color, q, 0) * bw;
		weight += bw;
		best_match = max(best_match, match);
	}
	cloud /= weight;
	if (best_match < 0.5) {
		// None of the four stopped at this pixel's surface: a texel's ray stops at the nearest surface of its footprint, so
		// beside a silhouette the sky's nearest texels can all be the tower's. The best match of the 3 x 3 around the texel
		// the pixel is in is the right one.
		ivec2 center = clamp(ivec2(uv * vec2(isize)), ivec2(0), isize - 1);
		for (int y = -1; y <= 1; y++) {
			for (int x = -1; x <= 1; x++) {
				ivec2 q = clamp(center + ivec2(x, y), ivec2(0), isize - 1);
				float match = depth_match(pixel_km, texelFetch(cloud_dist, q, 0).y);
				if (match > best_match) {
					best_match = match;
					cloud = texelFetch(cloud_color, q, 0);
				}
			}
		}
	}

	float opacity = 1.0 - cloud.a;
	if (opacity <= 0.0005 && dot(cloud.rgb, cloud.rgb) <= 1e-12) {
		discard;
	}
	// What is drawn: colour * transmittance + light, with transmittance in alpha and the light premultiplied.
	frag_color = vec4(cloud.rgb, cloud.a);
}
