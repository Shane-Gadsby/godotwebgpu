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

// Lays the resolved clouds (environment/clouds.glsl) over the frame, by the frame's own depth: blended into the colour as
// colour * transmittance + light, so it works on a multisampled target as well.

layout(location = 0) in vec2 uv_interp;

layout(set = 0, binding = 0) uniform sampler2D cloud_color;
layout(set = 0, binding = 1) uniform sampler2D cloud_dist;
layout(set = 0, binding = 2) uniform sampler2D scene_depth;

layout(push_constant, std430) uniform Params {
	mat4 view_inv_projection;
	vec4 params; // x: how far past the cloud's distance a surface must be to be fully behind it, in the cloud's distance.
}
params;

layout(location = 0) out vec4 frag_color;

void main() {
	vec2 size = vec2(textureSize(scene_depth, 0));
	vec2 uv = gl_FragCoord.xy / size;

	vec4 cloud = textureLod(cloud_color, uv, 0.0);
	float opacity = 1.0 - cloud.a;
	if (opacity <= 0.0005 && dot(cloud.rgb, cloud.rgb) <= 1e-12) {
		discard;
	}

	float depth = texelFetch(scene_depth, ivec2(gl_FragCoord.xy), 0).r;
	float visible = 1.0;
	if (depth > 0.0) {
		// Reverse Z: the sky is at depth 0, anything nearer than the cloud's body hides it.
		vec4 view = params.view_inv_projection * vec4(uv * 2.0 - 1.0, depth, 1.0);
		float scene_distance = length(view.xyz / view.w);
		float cloud_distance = 1000.0 * textureLod(cloud_dist, uv, 0.0).x / max(opacity, 1e-4);
		float margin = 0.03 * cloud_distance + 20.0;
		visible = clamp((scene_distance - cloud_distance + margin) / (2.0 * margin), 0.0, 1.0);
	}

	// What is drawn: colour * transmittance + light, with transmittance in alpha and the light premultiplied.
	frag_color = vec4(cloud.rgb * visible, 1.0 - opacity * visible);
}
