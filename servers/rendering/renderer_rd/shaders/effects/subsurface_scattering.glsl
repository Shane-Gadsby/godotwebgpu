#[compute]

#version 450

#VERSION_DEFINES

layout(local_size_x = 8, local_size_y = 8, local_size_z = 1) in;

#ifdef USE_25_SAMPLES
const int kernel_size = 13;

const vec2 kernel[kernel_size] = vec2[](
		vec2(0.530605, 0.0),
		vec2(0.0211412, 0.0208333),
		vec2(0.0402784, 0.0833333),
		vec2(0.0493588, 0.1875),
		vec2(0.0410172, 0.333333),
		vec2(0.0263642, 0.520833),
		vec2(0.017924, 0.75),
		vec2(0.0128496, 1.02083),
		vec2(0.0094389, 1.33333),
		vec2(0.00700976, 1.6875),
		vec2(0.00500364, 2.08333),
		vec2(0.00333804, 2.52083),
		vec2(0.000973794, 3.0));

const vec4 skin_kernel[kernel_size] = vec4[](
		vec4(0.530605, 0.613514, 0.739601, 0),
		vec4(0.0211412, 0.0459286, 0.0378196, 0.0208333),
		vec4(0.0402784, 0.0657244, 0.04631, 0.0833333),
		vec4(0.0493588, 0.0367726, 0.0219485, 0.1875),
		vec4(0.0410172, 0.0199899, 0.0118481, 0.333333),
		vec4(0.0263642, 0.0119715, 0.00684598, 0.520833),
		vec4(0.017924, 0.00711691, 0.00347194, 0.75),
		vec4(0.0128496, 0.00356329, 0.00132016, 1.02083),
		vec4(0.0094389, 0.00139119, 0.000416598, 1.33333),
		vec4(0.00700976, 0.00049366, 0.000151938, 1.6875),
		vec4(0.00500364, 0.00020094, 5.28848e-005, 2.08333),
		vec4(0.00333804, 7.85443e-005, 1.2945e-005, 2.52083),
		vec4(0.000973794, 1.11862e-005, 9.43437e-007, 3));

#endif //USE_25_SAMPLES

#ifdef USE_17_SAMPLES
const int kernel_size = 9;
const vec2 kernel[kernel_size] = vec2[](
		vec2(0.536343, 0.0),
		vec2(0.0324462, 0.03125),
		vec2(0.0582416, 0.125),
		vec2(0.0571056, 0.28125),
		vec2(0.0347317, 0.5),
		vec2(0.0216301, 0.78125),
		vec2(0.0144609, 1.125),
		vec2(0.0100386, 1.53125),
		vec2(0.00317394, 2.0));

const vec4 skin_kernel[kernel_size] = vec4[](
		vec4(0.536343, 0.624624, 0.748867, 0),
		vec4(0.0324462, 0.0656718, 0.0532821, 0.03125),
		vec4(0.0582416, 0.0659959, 0.0411329, 0.125),
		vec4(0.0571056, 0.0287432, 0.0172844, 0.28125),
		vec4(0.0347317, 0.0151085, 0.00871983, 0.5),
		vec4(0.0216301, 0.00794618, 0.00376991, 0.78125),
		vec4(0.0144609, 0.00317269, 0.00106399, 1.125),
		vec4(0.0100386, 0.000914679, 0.000275702, 1.53125),
		vec4(0.00317394, 0.000134823, 3.77269e-005, 2));
#endif //USE_17_SAMPLES

#ifdef USE_11_SAMPLES
const int kernel_size = 6;
const vec2 kernel[kernel_size] = vec2[](
		vec2(0.560479, 0.0),
		vec2(0.0771802, 0.08),
		vec2(0.0821904, 0.32),
		vec2(0.03639, 0.72),
		vec2(0.0192831, 1.28),
		vec2(0.00471691, 2.0));

const vec4 skin_kernel[kernel_size] = vec4[](

		vec4(0.560479, 0.669086, 0.784728, 0),
		vec4(0.0771802, 0.113491, 0.0793803, 0.08),
		vec4(0.0821904, 0.0358608, 0.0209261, 0.32),
		vec4(0.03639, 0.0130999, 0.00643685, 0.72),
		vec4(0.0192831, 0.00282018, 0.00084214, 1.28),
		vec4(0.00471691, 0.000184771, 5.07565e-005, 2));

#endif //USE_11_SAMPLES

layout(push_constant, std430) uniform Params {
	ivec2 screen_size;
	float camera_z_far;
	float camera_z_near;

	bool vertical;
	bool orthogonal;
	float unit_size;
	float scale;

	float depth_scale;
	// Height of the projection over its width (P11 / P00): what makes the kernel round on screen.
	float aspect;
	// Set when source_albedo holds the frame's base colour, which sss_world_radius pixels keep out of the blur.
	bool use_albedo;
	// Skin with a radius in metres takes its taps from burley_kernel instead of skin_kernel.
	bool use_burley;
}
params;

layout(set = 0, binding = 0) uniform sampler2D source_image;
layout(rgba16f, set = 1, binding = 0) uniform restrict writeonly image2D dest_image;
layout(set = 2, binding = 0) uniform sampler2D source_depth;
layout(set = 2, binding = 1) uniform sampler2D source_albedo;

// Burley's profile (SSEffects::sss_update_burley_kernel()): rgb is the weight of a tap, a its distance as a share
// of the material's radius. Its width shows a grid with fewer taps, so it has 13 at every quality.
#define BURLEY_TAPS 13
layout(set = 2, binding = 2, std140) uniform BurleyKernel {
	vec4 tap[BURLEY_TAPS];
}
burley_kernel;

// A material with render_mode sss_world_radius stores its radius in micrometres, so any alpha above this is one.
// Strengths of other materials stay within it.
#define WORLD_RADIUS_THRESHOLD 2.0

float linear_depth(vec2 p_uv) {
	float depth = texture(source_depth, p_uv).r * 2.0 - 1.0;
	if (params.orthogonal) {
		return -(depth * (params.camera_z_far - params.camera_z_near) - (params.camera_z_far + params.camera_z_near)) / 2.0;
	}
	return 2.0 * params.camera_z_near * params.camera_z_far / (params.camera_z_far + params.camera_z_near + depth * (params.camera_z_far - params.camera_z_near));
}

// The base colour of a sss_world_radius pixel: what the blur divides out, and multiplies back afterwards, so only the
// light scatters and freckles stay sharp. The floor keeps a near black pixel's fog or emission from being blown up.
vec3 albedo_at(vec2 p_uv) {
	return params.use_albedo ? max(textureLod(source_albedo, p_uv, 0.0).rgb, vec3(0.02)) : vec3(1.0);
}

// p_world_radius is the radius in metres of a sss_world_radius pixel, 0 for any other.
void do_filter(inout vec3 color_accum, inout vec3 divisor, vec2 uv, vec2 step, bool p_skin, float p_world_radius, float p_depth) {
	bool burley = params.use_burley && p_skin && p_world_radius > 0.0;
	int taps = burley ? BURLEY_TAPS : kernel_size;
	// Accumulate the other samples:
	for (int i = 1; i < taps; i++) {
		// A step is a third of the radius. Not a ?: here: kernel may have fewer taps, and both sides of one can be read.
		float reach;
		if (burley) {
			reach = burley_kernel.tap[i].a * 3.0;
		} else {
			reach = kernel[i].y;
		}
		// Fetch color and depth for current sample:
		vec2 offset = uv + reach * step;
		vec4 color = texture(source_image, offset);

		if (p_world_radius > 0.0) {
			// Skin only takes light from skin near it in depth: not the background, or a hand in front of a face.
			// Nor from sss_world_radius pixels of the other mode (negative alpha is skin): teeth scattering
			// behind a lip would otherwise brighten the lip's edge.
			if (abs(color.a) <= WORLD_RADIUS_THRESHOLD || (color.a < 0.0) != p_skin || abs(linear_depth(offset) - p_depth) > 2.0 * p_world_radius) {
				continue;
			}
			color.rgb /= albedo_at(offset);
		} else if (abs(color.a) < 0.00001) {
			break; //mix no more
		}

		vec3 w;
		if (burley) {
			w = burley_kernel.tap[i].rgb;
		} else if (p_skin) {
			//skin
			w = skin_kernel[i].rgb;
		} else {
			w = vec3(kernel[i].x);
		}

		color_accum += color.rgb * w;
		divisor += w;
	}
}

void main() {
	// Pixel being shaded
	ivec2 ssC = ivec2(gl_GlobalInvocationID.xy);

	if (any(greaterThanEqual(ssC, params.screen_size))) { //too large, do nothing
		return;
	}

	vec2 uv = (vec2(ssC) + 0.5) / vec2(params.screen_size);

	// Fetch color of current pixel:
	vec4 base_color = texture(source_image, uv);
	float strength = abs(base_color.a);

	if (strength > 0.0) {
		vec2 dir = params.vertical ? vec2(0.0, 1.0) : vec2(1.0, 0.0);

		float depth = linear_depth(uv);
		// UV across the screen covered by one metre at this depth.
		float uv_per_metre = params.orthogonal ? params.unit_size * 0.5 : params.unit_size * 0.5 / depth;

		float world_radius = strength > WORLD_RADIUS_THRESHOLD ? strength * 1e-6 : 0.0;

		// Calculate the final step to fetch the surrounding pixels:
		vec2 step = dir;
		if (world_radius > 0.0) {
			// The widest kernel ends 3 steps out: that is the radius.
			step *= world_radius * uv_per_metre / 3.0;
		} else {
			float depth_scale = params.orthogonal ? params.unit_size : params.unit_size / depth;
			step *= mix(params.scale, depth_scale, params.depth_scale) * strength / 3.0;
		}
		// The same length on screen downwards as across.
		step.y *= params.aspect;

		// Accumulate the center sample:

		vec3 divisor;
		bool skin = bool(base_color.a < 0.0);

		if (skin && params.use_burley && world_radius > 0.0) {
			divisor = burley_kernel.tap[0].rgb;
		} else if (skin) {
			//skin
			divisor = skin_kernel[0].rgb;
		} else {
			divisor = vec3(kernel[0].x);
		}

		vec3 albedo = world_radius > 0.0 ? albedo_at(uv) : vec3(1.0);
		vec3 color = base_color.rgb / albedo * divisor;

		do_filter(color, divisor, uv, step, skin, world_radius, depth);
		do_filter(color, divisor, uv, -step, skin, world_radius, depth);

		base_color.rgb = color / divisor * albedo;
		if (world_radius > 0.0 && params.vertical) {
			// The radius has done its work: leave an alpha of ordinary size in the colour buffer.
			base_color.a = sign(base_color.a) * world_radius;
		}
	}

	imageStore(dest_image, ssC, base_color);
}
