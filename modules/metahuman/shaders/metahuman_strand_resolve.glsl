#[compute]

#version 450

#VERSION_DEFINES

// Shades the strands the raster runs found, up to four samples a pixel (one a depth slice, front to back),
// into the hair's color (premultiplied, alpha = 1 - exp(-coverage)) and its surface (motion vector and depth),
// which the renderer composites over the scene.
//
// The hair model is written from the published papers:
//   Marschner et al., "Light Scattering from Human Hair Fibers", SIGGRAPH 2003: the factored R, TT and TRT
//     lobes, their longitudinal shifts and widths (table 1) and equations 1 and 8.
//   d'Eon et al., "An Energy-Conserving Hair Reflectance Model", EGSR 2011: background on the lobes'
//     attenuations per scattering event (A_p); M_p here stays a plain Gaussian.
//   Karis, "Physically Based Hair Shading in Unreal", SIGGRAPH 2016 course notes: the closed form
//     azimuthal terms.
//   Zinke et al., "Dual Scattering Approximation for Fast Multiple Scattering in Hair", SIGGRAPH 2008:
//     multiple scattering as a forward part, from the number of hairs the light has crossed, and a local
//     backscattering part.
// The hair count towards a light comes from a march through the groom's density grid, which also holds the
// head, so nothing here reads a shadow map.

#include "metahuman_strand_inc.glsl"

layout(local_size_x = 8, local_size_y = 8, local_size_z = 1) in;

#define PI 3.14159265359
#define MARCH_STEPS 10
#define MARCH_FIRST_STEP 0.004
#define MARCH_GROWTH 1.3
// Zinke's forward and backward scattering density factors.
#define DENSITY_FORWARD 0.7
#define DENSITY_BACKWARD 0.7

struct Light {
	vec4 position_inv_range;
	vec4 direction_type; // Towards a directional light, a spot's axis; w: 0 directional, 1 omni, 2 spot.
	vec4 color_decay; // Linear, energy included.
	vec4 spot; // Cosine of the cone angle, cone attenuation.
};

layout(set = 0, binding = 0, std430) restrict readonly buffer Points {
	vec4 data[];
}
points;
layout(set = 0, binding = 1, std430) restrict readonly buffer Attributes {
	uint data[];
}
attributes;
layout(set = 0, binding = 2, std430) restrict readonly buffer Instances {
	Instance data[];
}
instances;
layout(set = 0, binding = 3, std430) restrict readonly buffer Front {
	uint data[];
}
front;
layout(set = 0, binding = 4, std430) restrict readonly buffer Layers {
	uint data[];
}
layers;
layout(set = 0, binding = 5, std430) restrict readonly buffer Lights {
	Light data[];
}
lights;
layout(set = 0, binding = 6, rgba16f) uniform restrict writeonly image2D color_image;
layout(set = 0, binding = 7) uniform sampler3D density_atlas;
layout(set = 0, binding = 8, rgba32f) uniform restrict writeonly image2D surface_image;

layout(push_constant, std430) uniform Params {
	mat4 world_from_clip;
	vec4 camera_position;
	vec4 ambient; // Linear.
	ivec2 size;
	uint instance_count;
	uint light_count;
	vec2 depth_ab; // Scene depth d to 1 / w: (d + a) / b.
}
params;

// Hairs crossed from obj_pos towards obj_dir, at most max_distance away.
float hair_count(Instance inst, vec3 obj_pos, vec3 obj_dir, float max_distance, float jitter) {
	float count = 0.0;
	float step_length = MARCH_FIRST_STEP;
	float t = step_length * (0.75 + jitter);
	for (int i = 0; i < MARCH_STEPS && t < max_distance; i++) {
		vec3 local = obj_pos + obj_dir * t - inst.grid_origin.xyz;
		if (any(lessThan(local, vec3(0.0))) || any(greaterThan(local, inst.grid_extent.xyz))) {
			break;
		}
		count += textureLod(density_atlas, inst.atlas_offset.xyz + local * inst.atlas_scale.xyz, 0.0).r * step_length;
		t += step_length;
		step_length *= MARCH_GROWTH;
	}
	return count;
}

float gaussian(float x, float width) {
	float u = x / width;
	return exp(-0.5 * u * u) / (width * sqrt(2.0 * PI));
}

// Schlick's Fresnel for an index of refraction of 1.55.
float fresnel(float cosine) {
	const float f0 = 0.04652;
	float m = 1.0 - clamp(cosine, 0.0, 1.0);
	return f0 + (1.0 - f0) * m * m * m * m * m;
}

// What one light from direction l adds, towards v, for a strand along u (root to tip) with n hairs between
// it and the light.
vec3 hair_light(vec3 u, vec3 l, vec3 v, vec3 color, float roughness, float scatter, float n) {
	float sin_i = clamp(dot(u, l), -1.0, 1.0);
	float sin_r = clamp(dot(u, v), -1.0, 1.0);
	float theta_i = asin(sin_i);
	float theta_r = asin(sin_r);
	float theta_h = 0.5 * (theta_i + theta_r);
	float cos_d = max(cos(0.5 * (theta_r - theta_i)), 0.1);
	// The relative azimuth, from both directions projected on the normal plane.
	vec3 across_i = l - sin_i * u;
	vec3 across_r = v - sin_r * u;
	float cos_phi = clamp(dot(across_i, across_r) / sqrt(max(dot(across_i, across_i) * dot(across_r, across_r), 1e-6)), -1.0, 1.0);
	float cos_half_phi = sqrt(0.5 + 0.5 * cos_phi);

	// Azimuthal terms (Karis).
	float n_r = 0.25 * cos_half_phi * fresnel(sqrt(clamp(0.5 + 0.5 * dot(l, v), 0.0, 1.0)));
	float eta_prime = 1.19 / cos_d + 0.36 * cos_d;
	float a = 1.0 / eta_prime;
	float h_tt = (1.0 + a * (0.6 - 0.8 * cos_phi)) * cos_half_phi;
	float f_tt = fresnel(cos_d * sqrt(clamp(1.0 - h_tt * h_tt, 0.0, 1.0)));
	vec3 t_tt = pow(color, vec3(sqrt(clamp(1.0 - h_tt * h_tt * a * a, 0.0, 1.0)) / (2.0 * cos_d)));
	vec3 n_tt = (1.0 - f_tt) * (1.0 - f_tt) * exp(-3.65 * cos_phi - 3.98) * t_tt;
	const float h_trt = 0.8660254;
	float f_trt = fresnel(cos_d * sqrt(1.0 - h_trt * h_trt));
	vec3 n_trt = (1.0 - f_trt) * (1.0 - f_trt) * f_trt * exp(17.0 * cos_phi - 16.78) * pow(color, vec3(0.8 / cos_d));

	// Longitudinal shifts and widths (Marschner, table 1).
	float shift = radians(-7.5);
	float width = radians(mix(5.0, 10.0, clamp(roughness, 0.0, 1.0)));
	// Marschner's equations 1 and 8: the lobes over cos^2 theta_d, under the light's cos theta_i.
	float projected = cos(theta_i) / (cos_d * cos_d);

	// Dual scattering (Zinke): the average attenuation of one forward (TT) and one backward (R and TRT)
	// scattering event, at this difference angle.
	float f_d = fresnel(cos_d);
	vec3 forward_attenuation = min((1.0 - f_d) * (1.0 - f_d) * pow(color, vec3(0.5 / cos_d)), vec3(0.98));
	vec3 backward_attenuation = vec3(f_d) + (1.0 - f_d) * (1.0 - f_d) * f_d * pow(color, vec3(1.6 / cos_d));

	float unshadowed = exp(-n);
	vec3 single_direct = (gaussian(theta_h - shift, width) * n_r + gaussian(theta_h + 0.5 * shift, 0.5 * width) * n_tt + gaussian(theta_h + 1.5 * shift, 2.0 * width) * n_trt) * projected;
	// Light that came through n hairs keeps the average attenuation of each and spreads by their widths.
	vec3 through = vec3(0.0);
	vec3 scattered = vec3(0.0);
	if (n > 0.01) {
		through = DENSITY_FORWARD * pow(forward_attenuation, vec3(n));
		float spread = n * 0.25 * width * width;
		scattered = (gaussian(theta_h - shift, sqrt(width * width + spread)) * n_r +
							gaussian(theta_h + 0.5 * shift, sqrt(0.25 * width * width + spread)) * n_tt +
							gaussian(theta_h + 1.5 * shift, sqrt(4.0 * width * width + spread)) * n_trt) *
				projected;
	}
	vec3 direct = unshadowed * single_direct + (1.0 - unshadowed) * through * scattered;

	// Local backscattering: one or three backward events among the neighbours (Zinke, A_b).
	vec3 f2 = forward_attenuation * forward_attenuation;
	vec3 rest = max(vec3(1.0) - f2, vec3(0.05));
	vec3 backscatter = backward_attenuation * f2 / rest + backward_attenuation * backward_attenuation * backward_attenuation * f2 / (rest * rest * rest);
	vec3 multiple = DENSITY_BACKWARD * backscatter * (2.0 / PI) * gaussian(theta_h, 2.0 * width) * projected *
			(unshadowed + (1.0 - unshadowed) * through) * (scatter / 0.35);

	return max(direct + multiple, vec3(0.0));
}

float omni_attenuation(float distance, float inv_range, float decay) {
	// The curve the engine's own lights use.
	float nd = distance * inv_range;
	nd *= nd;
	nd *= nd;
	nd = max(1.0 - nd, 0.0);
	nd *= nd;
	return nd * pow(max(distance, 0.0001), -decay);
}

void main() {
	ivec2 pix = ivec2(gl_GlobalInvocationID.xy);
	if (pix.x >= params.size.x || pix.y >= params.size.y) {
		return;
	}
	uint pixel = uint(pix.y * params.size.x + pix.x);
	// The front run walks half the strands: a pixel may hold others only, all in the first slice.
	if (front.data[pixel] == 0u && layers.data[pixel * uint(SLICES * 2)] == 0u) {
		imageStore(color_image, pix, vec4(0.0));
		return;
	}
	vec2 ndc = vec2((float(pix.x) + 0.5) / float(params.size.x) * 2.0 - 1.0, 1.0 - (float(pix.y) + 0.5) / float(params.size.y) * 2.0);
	vec4 unprojected = params.world_from_clip * vec4(ndc, 0.5, 1.0);
	vec3 camera = params.camera_position.xyz;
	vec3 ray = normalize(unprojected.xyz / unprojected.w - camera);
	float jitter = 0.25 * fract(52.9829189 * fract(dot(vec2(pix), vec2(0.06711056, 0.00583715))));

	vec3 sum = vec3(0.0);
	float transmittance = 1.0;
	// Where the frontmost hair was last frame, and its nearness.
	vec2 motion = vec2(0.0);
	float nearness = uintBitsToFloat(front.data[pixel]);
	bool surface_found = false;
	for (int k = 0; k < SLICES; k++) {
		uint base = (pixel * uint(SLICES) + uint(k)) * 2u;
		float coverage = float(layers.data[base]) / 4096.0;
		if (coverage <= 0.0) {
			continue;
		}
		float alpha = 1.0 - exp(-coverage);
		uint id = layers.data[base + 1u] & 0xffffffu;
		// Segment ids are handed out instance by instance, in order.
		uint low = 0u;
		uint high = params.instance_count - 1u;
		while (low < high) {
			uint middle = (low + high + 1u) / 2u;
			if (instances.data[middle].ids.y <= id) {
				low = middle;
			} else {
				high = middle - 1u;
			}
		}
		Instance inst = instances.data[low];
		uint j = inst.ids.x + (id - inst.ids.y);
		vec3 a = points.data[j].xyz;
		vec3 b = points.data[j + 1u].xyz;
		vec3 world_a = (inst.world_from_object * vec4(a, 1.0)).xyz;
		vec3 world_b = (inst.world_from_object * vec4(b, 1.0)).xyz;
		// The point of the segment nearest the view ray.
		vec3 segment = world_b - world_a;
		vec3 to_a = world_a - camera;
		float along_ray = dot(segment, ray);
		float length_squared = dot(segment, segment);
		float denominator = length_squared - along_ray * along_ray;
		float s = denominator > 1e-12 ? clamp((along_ray * dot(to_a, ray) - dot(segment, to_a)) / denominator, 0.0, 1.0) : 0.5;
		vec3 world = world_a + segment * s;
		vec3 obj_pos = mix(a, b, s);
		if (!surface_found) {
			surface_found = true;
			vec4 now = inst.motion_from_object * vec4(obj_pos, 1.0);
			vec4 before = inst.previous_motion_from_object * vec4(obj_pos, 1.0);
			motion = (before.xy / before.w - now.xy / now.w) * vec2(0.5, -0.5);
			if (nearness <= 0.0) {
				nearness = 1.0 / (inst.clip_from_object * vec4(obj_pos, 1.0)).w;
			}
		}
		uint a0 = attributes.data[j];
		float t = mix(float(a0 & 0xfffu), float(attributes.data[j + 1u] & 0xfffu), s) / 4095.0;
		float seed = float((a0 >> 12u) & 1023u) / 1023.0;

		vec3 color = mix(inst.root_color.rgb, inst.tip_color.rgb, t) + mix(inst.variation_a.rgb, inst.variation_b.rgb, seed) - inst.hair_color.rgb;
		// A second random per strand, so greying does not follow the variation ramp.
		if (fract(seed * 617.0 + 0.37) < inst.head_center.w) {
			color = inst.white_color.rgb;
		}
		color = max(color, vec3(1e-5));
		float root_light = mix(inst.atlas_offset.w, 1.0, smoothstep(0.0, 0.35, t));
		vec3 tangent = length_squared > 1e-14 ? segment * inversesqrt(length_squared) : vec3(0.0, -1.0, 0.0);
		mat3 object_from_world = transpose(mat3(inst.world_from_object));
		float scatter = inst.atlas_scale.w;

		// Ambient light, dimmed by the hair between the point and the outside of the head.
		vec3 outward = obj_pos - inst.head_center.xyz;
		outward = dot(outward, outward) > 1e-10 ? normalize(outward) : vec3(0.0, 1.0, 0.0);
		float occlusion = exp(-0.25 * hair_count(inst, obj_pos, outward, 1.0, jitter));
		vec3 lit = sqrt(color) * scatter * params.ambient.rgb * occlusion * root_light;

		for (uint l = 0u; l < params.light_count; l++) {
			Light light = lights.data[l];
			vec3 to_light = light.direction_type.xyz;
			vec3 energy = light.color_decay.rgb;
			float distance = 1.0;
			if (light.direction_type.w > 0.5) {
				vec3 relative = light.position_inv_range.xyz - world;
				distance = max(length(relative), 1e-4);
				to_light = relative / distance;
				energy *= omni_attenuation(distance, light.position_inv_range.w, light.color_decay.w);
				if (light.direction_type.w > 1.5) {
					float cone = max(dot(-to_light, light.direction_type.xyz), light.spot.x);
					energy *= 1.0 - pow(max(1e-4, (1.0 - cone) / (1.0 - light.spot.x)), light.spot.y);
				}
			}
			if (max(energy.r, max(energy.g, energy.b)) <= 1e-4) {
				continue;
			}
			vec3 obj_light = normalize(object_from_world * to_light);
			float n = hair_count(inst, obj_pos, obj_light, light.direction_type.w > 0.5 ? distance : 1.0, jitter);
			lit += hair_light(tangent, to_light, -ray, color, inst.grid_origin.w, scatter, n) * energy * mix(1.0, root_light, 1.0 - exp(-n));
		}

		sum += transmittance * alpha * lit;
		transmittance *= 1.0 - alpha;
		if (transmittance < 0.004) {
			transmittance = 0.0;
			break;
		}
	}
	imageStore(color_image, pix, vec4(sum, 1.0 - transmittance));
	imageStore(surface_image, pix, vec4(motion, nearness * params.depth_ab.y - params.depth_ab.x, 0.0));
}
