#[compute]

#version 450

#VERSION_DEFINES

// The sea's shore data: where the ground is under and beside the water, the waves that rise and break on it, and the
// water's reach up the beach. Two passes, both over a square window of the world that is centred on the camera.
//
// MODE_GATHER turns the depth buffer of a top down orthographic capture of the scene into a ground map: R the height
// of the ground, GB its slope (uphill), A 1 where there is ground.
//
// MODE_SIM runs every frame on that window. It writes two maps:
//   wave  R height of the shore wave (m, added to the sea), GB how far the crest leans towards the land (m), A foam
//         that the breaking waves leave behind and that fades.
//   swash R the highest water that has been over this spot lately (m above the sea's level, falling as the ground
//         dries), G the water's height now, B 1 where the swash has just left (for foam residue), A unused.
// The waves follow the isobaths: the phase is a function of the water's depth and the beach's slope only, so a crest
// lies along the shore however the beach bends. See webgpu_notes/TASKS.md section 2.83.

#define PI 3.14159265359
#define GRAVITY 9.81

layout(local_size_x = 8, local_size_y = 8, local_size_z = 1) in;

#ifdef MODE_GATHER

layout(set = 0, binding = 0) uniform sampler2D depth_tex;
layout(set = 0, binding = 1, rgba32f) uniform restrict writeonly image2D ground_tex;

layout(push_constant, std430) uniform Params {
	mat4 inv_proj;
	float cam_y;
	float near_d;
	float far_d;
	float texel;
	int size;
	int pad0;
	int pad1;
	int pad2;
}
params;

// Height of the ground at a texel of the capture, or -1e4 where the capture saw nothing.
float ground_at(ivec2 p) {
	p = clamp(p, ivec2(0), ivec2(params.size - 1));
	float d = texelFetch(depth_tex, p, 0).r;
	vec4 v = params.inv_proj * vec4(0.0, 0.0, d, 1.0);
	float dist = -(v.z / v.w);
	if (dist <= params.near_d + 0.01 || dist >= params.far_d - 0.01) {
		return -1.0e4;
	}
	return params.cam_y - dist;
}

void main() {
	ivec2 p = ivec2(gl_GlobalInvocationID.xy);
	if (p.x >= params.size || p.y >= params.size) {
		return;
	}
	float h = ground_at(p);
	if (h < -9000.0) {
		imageStore(ground_tex, p, vec4(-1.0e4, 0.0, 0.0, 0.0));
		return;
	}
	// The slope over a few texels, so a bumpy terrain does not make the waves' phase wobble.
	float sx = 0.0;
	float sz = 0.0;
	float wsum = 0.0;
	for (int k = 1; k <= 3; k++) {
		float xa = ground_at(p + ivec2(k, 0));
		float xb = ground_at(p - ivec2(k, 0));
		float za = ground_at(p + ivec2(0, k));
		float zb = ground_at(p - ivec2(0, k));
		if (xa > -9000.0 && xb > -9000.0 && za > -9000.0 && zb > -9000.0) {
			sx += (xa - xb) / (2.0 * float(k) * params.texel);
			sz += (za - zb) / (2.0 * float(k) * params.texel);
			wsum += 1.0;
		}
	}
	if (wsum > 0.0) {
		sx /= wsum;
		sz /= wsum;
	}
	imageStore(ground_tex, p, vec4(h, sx, sz, 1.0));
}

#endif // MODE_GATHER

#ifdef MODE_SIM

layout(set = 0, binding = 0) uniform sampler2DArray disp_tex;
layout(set = 0, binding = 1, rgba32f) uniform restrict readonly image2D ground_tex;
layout(set = 0, binding = 2, rgba16f) uniform restrict image2D wave_tex;
layout(set = 0, binding = 3, rgba16f) uniform restrict image2D swash_tex;
layout(set = 0, binding = 4) uniform sampler2D prev_wave;
layout(set = 0, binding = 5) uniform sampler2D prev_swash;

layout(push_constant, std430) uniform Params {
	vec4 cascade_len;
	vec2 origin; // World xz of the window's corner.
	vec2 prev_origin; // The same before the window moved.
	float texel; // Meters.
	float level; // The sea's rest height.
	float time;
	float dt;
	float wave_height; // Offshore, crest to trough.
	float period; // Seconds.
	float gamma; // Breaker index: the waves break when height / depth gets to this.
	float dry_rate; // m/s the wet line falls once the water has left.
	float foam_decay; // Per second.
	float shore_amount;
	float fft_floor; // What is left of the sea's own waves where the ground meets the water.
	int size;
	int reanchor; // 1 on the frame the window moved: the old maps are read at the shifted position.
	int cascades;
	int pad0;
}
params;

float hash(vec2 p) {
	vec3 p3 = fract(vec3(p.xyx) * 0.1031);
	p3 += dot(p3, p3.yzx + 33.33);
	return fract((p3.x + p3.y) * p3.z);
}

float vnoise(vec2 p) {
	vec2 i = floor(p);
	vec2 f = fract(p);
	f = f * f * (3.0 - 2.0 * f);
	return mix(mix(hash(i), hash(i + vec2(1.0, 0.0)), f.x), mix(hash(i + vec2(0.0, 1.0)), hash(i + vec2(1.0, 1.0)), f.x), f.y);
}

// The integral of k over the depth, for the water waves' dispersion relation with Eckart's k = k0 / sqrt(tanh(k0 d)):
// 2 sqrt(u) where the water is shallow, u plus a constant where it is deep.
float phase_integral(float u) {
	return sqrt(u * u + 4.0 * u);
}

// Height of the sea's own waves at xz, from the long cascades.
float sea_height(vec2 xz) {
	float h = 0.0;
	for (int c = 0; c < min(params.cascades, 2); c++) {
		h += textureLod(disp_tex, vec3(xz / params.cascade_len[c] + vec2(0.37, 0.61) * float(c), float(c)), 0.0).y;
	}
	return h;
}

// 1 where the sea's own waves keep their size, falling to fft_floor where the ground meets the water.
float sea_weight(float depth) {
	return mix(params.fft_floor, 1.0, smoothstep(0.3, 5.0, depth));
}

void main() {
	ivec2 p = ivec2(gl_GlobalInvocationID.xy);
	if (p.x >= params.size || p.y >= params.size) {
		return;
	}
	vec2 xz = params.origin + (vec2(p) + 0.5) * params.texel;
	vec4 g = imageLoad(ground_tex, p);
	bool valid = g.a > 0.5;

	vec4 wave_old = vec4(0.0);
	vec4 swash_old = vec4(0.0, 0.0, 0.0, 0.0);
	bool had_old = true;
	if (params.reanchor != 0) {
		vec2 uv = (xz - params.prev_origin) / (float(params.size) * params.texel);
		had_old = all(greaterThan(uv, vec2(0.0))) && all(lessThan(uv, vec2(1.0)));
		if (had_old) {
			wave_old = textureLod(prev_wave, uv, 0.0);
			swash_old = textureLod(prev_swash, uv, 0.0);
		}
	} else {
		wave_old = imageLoad(wave_tex, p);
		swash_old = imageLoad(swash_tex, p);
	}

	float sea = sea_height(xz);
	if (!valid) {
		// No ground seen: open water as far as this goes. Keep a little of the old swash.
		imageStore(wave_tex, p, vec4(0.0, 0.0, 0.0, wave_old.a * exp(-params.dt * params.foam_decay)));
		imageStore(swash_tex, p, vec4(max(swash_old.r - params.dry_rate * params.dt, sea), sea, 0.0, 0.0));
		return;
	}

	float ground = g.r;
	float depth = params.level - ground;
	vec2 grad = g.gb; // The ground's slope, uphill.
	float slope = clamp(length(grad), 0.02, 0.35);
	vec2 shoreward = length(grad) > 1.0e-4 ? normalize(grad) : vec2(1.0, 0.0);

	// The sea's own waves lose their height in the shallows; the shore waves take over.
	float sea_h = sea * sea_weight(depth);

	// Shore waves. The deep water wave number and the wave's local speed follow from the period.
	float omega = 2.0 * PI / params.period;
	float k0 = omega * omega / GRAVITY;
	float d_eff = max(depth, 0.03);
	float h0 = params.wave_height;
	// Green's law until the wave breaks (a wave of period T has the energy flux of k0's deep wave at half its length).
	float d_deep = PI / k0;
	float shoal = d_eff < d_deep ? pow(d_deep / d_eff, 0.25) : 1.0;
	float h_free = min(h0 * shoal, 1.8 * h0);
	float h_break = params.gamma * d_eff;
	// Close to the waterline the surf stops getting smaller: what arrives is a bore that runs up the beach.
	float h_swash = 0.7 * h0 * (1.0 - smoothstep(0.0, 1.2, depth));
	float h = max(min(h_free, h_break), h_swash);
	float breaking = smoothstep(0.55, 1.0, h_free / max(h_break, 1.0e-3));

	// Phase: the integral of the wave number along the way to shore, minus the wave's own time.
	float theta = -phase_integral(k0 * d_eff) / slope - omega * params.time;
	// The waves along a coast are never a single straight line.
	vec2 along = vec2(-shoreward.y, shoreward.x);
	float a = dot(xz, along);
	theta += 2.4 * (vnoise(vec2(a * 0.045, params.time * 0.05)) - 0.5) + 1.2 * (vnoise(vec2(a * 0.13 + 7.0, params.time * 0.11)) - 0.5);
	float amp_var = 0.75 + 0.5 * vnoise(vec2(a * 0.03 + 3.0, params.time * 0.04));

	// Up the beach: the bore carries on as a thin sheet that loses height and travels slowly.
	float up = max(-depth, 0.0);
	theta += (up / slope) * (2.0 * PI / 6.0);
	float beach_fade = exp(-up / max(0.75 * h, 0.05));

	// A breaking wave leans forward: its crest is steep at the front and long at the back.
	float steep = clamp(breaking * 0.9 + 0.1 * (shoal - 1.0), 0.0, 1.0);
	float warp = theta + steep * 0.9 * sin(theta);
	float crest = 0.5 + 0.5 * cos(warp);
	float prof = 2.0 * pow(crest, 1.0 + 2.5 * steep) - 1.0;
	// Amplitude is half the wave height; a swash tongue never goes below the still level much.
	float amp = 0.5 * h * amp_var * beach_fade;
	float eta_s = amp * prof * params.shore_amount;
	// Only the wave train that has formed counts: nothing in water too deep for the shore to matter.
	float presence = 1.0 - smoothstep(max(2.0 * h0, 3.0), max(4.0 * h0, 7.0), depth);
	eta_s *= presence;
	vec2 lean = shoreward * (max(eta_s, 0.0) * breaking * 0.9);

	// Foam: the crest of a breaking wave, then the trail it leaves.
	float crest_mask = smoothstep(0.35, 0.95, prof * 0.5 + 0.5) * breaking * presence * beach_fade;
	float foam = max(wave_old.a * exp(-params.dt * params.foam_decay), crest_mask * params.shore_amount);

	// The reach of the water: the highest water that was over this spot lately.
	float eta_total = sea_h + eta_s;
	float water_now = eta_total;
	float peak = max(swash_old.r - params.dry_rate * params.dt, eta_total);
	// Water that was over the ground (peak above the ground) and has gone: where the lace of foam is left.
	float above_ground = (params.level + water_now) - ground;
	float left = (params.level + peak) - ground > 0.0 && above_ground < 0.0 ? 1.0 : 0.0;

	imageStore(wave_tex, p, vec4(eta_s, lean, foam));
	imageStore(swash_tex, p, vec4(peak, water_now, left, 0.0));
}

#endif // MODE_SIM
