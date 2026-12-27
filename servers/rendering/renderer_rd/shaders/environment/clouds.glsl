#[compute]

#version 450

#VERSION_DEFINES

// Volumetric clouds: one raymarched shell above the planet the atmosphere describes (environment/atmosphere.glsl), lit by
// the atmosphere's own sun transmittance and sky, and the passes around it. One pass per define:
//
//   MODE_NOISE_WEATHER, MODE_NOISE_SHAPE, MODE_NOISE_DETAIL: the tileable noise textures, baked once.
//   MODE_TRACE:   one jittered ray per pixel of a small image, the cloud's light, transmittance and distance.
//   MODE_RESOLVE: reprojects last frame's result and blends this frame's trace into it.
//   MODE_SHADOW:  the sun's transmittance through the layer, in a frame perpendicular to the sun, for the scene shaders.
//
// See environment/clouds.cpp and webgpu_notes/TASKS.md section 2.80. Distances along rays are kilometers (as the
// atmosphere's), noise is sampled in meters, and a luminance is per unit of sun illuminance until the very end.

#define PI 3.14159265359

#if defined(MODE_NOISE_WEATHER) || defined(MODE_NOISE_SHAPE) || defined(MODE_NOISE_DETAIL)
#define MODE_NOISE
#endif

#ifdef MODE_NOISE
layout(local_size_x = 4, local_size_y = 4, local_size_z = 4) in;
#else
layout(local_size_x = 8, local_size_y = 8, local_size_z = 1) in;
#endif

#ifndef MODE_NOISE

layout(set = 0, binding = 0, std140) uniform CloudData {
	vec4 cam_right; // xyz: the camera's x axis in the world, w: the jitter of this frame's rays, x, in pixels.
	vec4 cam_up; // xyz, w: the jitter, y.
	vec4 cam_back; // xyz, w: the frame counter.
	vec4 cam_delta; // xyz: the camera's move since the last resolved frame (m), w: 1 if that frame is a usable history.
	vec4 sun; // xyz: the direction toward the sun, w: 1 if the shadow map is wanted.
	vec4 illum; // rgb: the sun's illuminance through the atmosphere's intensity, a: the cloud brightness.
	vec4 planet; // x: the camera's distance from the planet's center (km), y: the layer's inner radius, z: its outer, w: the ground's.
	vec4 shell; // x: r^2 - inner^2 (km^2), y: r^2 - outer^2, z: r^2 - ground^2, w: the layer's thickness (km).
	vec4 atm; // x: the atmosphere's bottom radius, y: its top radius, z: the camera's radius, w: how much aerial perspective to apply.
	vec4 ground; // rgb: the ground albedo (linear), a: the aerial volume's inverse length (1 / m).
	vec4 look0; // x: coverage, y: extinction at density 1 (1 / m), z: cloud type, w: the farthest distance drawn (km).
	vec4 look1; // x: the aerial volume's depth exponent, y: the shadow map's extent (m), z: shadow map size in texels, w: shadow steps.
	vec4 weather; // xy: the weather texture's origin in tiles, z: its inverse tile size (1 / m).
	vec4 shape; // xyz: the shape volume's origin in tiles, w: its inverse tile size.
	vec4 detail; // xyz: the detail volume's origin in tiles, w: its inverse tile size.
	vec4 quality; // x: steps through the layer's thickness, y: the most steps, z: light steps, w: 1 for the detail erosion.
	vec4 sizes; // xy: the trace image's size in pixels, zw: the frame's (its depth buffer's).
	vec4 shadow_right; // xyz: the shadow map's x axis, w: the camera's offset from the map's grid in x (m).
	vec4 shadow_up; // xyz: the shadow map's y axis, w: the offset in y.
	vec4 tint; // rgb: the clouds' albedo, a: the sun's energy multiplier.
	vec4 ambient; // rgb: the flat ambient light (color times energy), a: 1 if that is used and not the atmosphere's sky.
	vec4 aerial_hue; // rgb: Environment.atmosphere_aerial_color, a: how far the haze is mixed towards it.
	vec4 trace2; // x: a march toward the sun at every n-th sample, y: the transmittance below which a ray stops.
	vec4 overcast; // rgb: the overcast dome's zenith radiance, a: how far the clouds take its light (Environment.atmosphere_overcast).
	mat4 view_inv_projection;
	mat4 reproject; // A camera-relative world position to the previous frame's clip space.
}
cd;

// What a ray's clip distance is stored as when nothing stops it (km, below half float's largest).
#define CLIP_SKY 6.0e4

// How far apart two clip distances are, relative to the nearer: 0 for the same surface (or both sky).
float clip_mismatch(float a, float b) {
	return abs(a - b) / max(min(a, b), 1e-3);
}

#endif // not MODE_NOISE

/* Noise */

uint hash_u(uint x) {
	x ^= x >> 16;
	x *= 0x7feb352du;
	x ^= x >> 15;
	x *= 0x846ca68bu;
	x ^= x >> 16;
	return x;
}

vec3 hash3(ivec3 p, uint seed) {
	uint h = hash_u(uint(p.x) * 73856093u ^ uint(p.y) * 19349663u ^ uint(p.z) * 83492791u ^ seed * 2654435761u);
	uint h2 = hash_u(h ^ 0x9e3779b9u);
	uint h3 = hash_u(h2 ^ 0x85ebca6bu);
	return vec3(float(h & 0xffffffu), float(h2 & 0xffffffu), float(h3 & 0xffffffu)) * (1.0 / 16777216.0);
}

int wrap_cell(int c, int f) {
	return ((c % f) + f) % f;
}

// Inverted, tileable Worley noise: 1 at a feature point, 0 a cell away. p is in tiles.
float worley3(vec3 p, int freq, uint seed) {
	vec3 q = p * float(freq);
	ivec3 ic = ivec3(floor(q));
	vec3 f = q - vec3(ic);
	float d = 1e9;
	for (int k = -1; k <= 1; k++) {
		for (int j = -1; j <= 1; j++) {
			for (int i = -1; i <= 1; i++) {
				ivec3 cell = ic + ivec3(i, j, k);
				vec3 r = hash3(ivec3(wrap_cell(cell.x, freq), wrap_cell(cell.y, freq), wrap_cell(cell.z, freq)), seed);
				vec3 diff = vec3(i, j, k) + r - f;
				d = min(d, dot(diff, diff));
			}
		}
	}
	return 1.0 - clamp(sqrt(d), 0.0, 1.0);
}

float worley_fbm(vec3 p, int freq, uint seed) {
	return worley3(p, freq, seed) * 0.625 + worley3(p, freq * 2, seed + 1u) * 0.25 + worley3(p, freq * 4, seed + 2u) * 0.125;
}

// Tileable gradient noise in [0, 1].
float perlin3(vec3 p, int freq, uint seed) {
	vec3 q = p * float(freq);
	ivec3 ic = ivec3(floor(q));
	vec3 f = q - vec3(ic);
	vec3 u = f * f * f * (f * (f * 6.0 - 15.0) + 10.0);
	float v[8];
	for (int n = 0; n < 8; n++) {
		ivec3 o = ivec3(n & 1, (n >> 1) & 1, (n >> 2) & 1);
		ivec3 cell = ic + o;
		vec3 g = normalize(hash3(ivec3(wrap_cell(cell.x, freq), wrap_cell(cell.y, freq), wrap_cell(cell.z, freq)), seed) * 2.0 - 1.0 + vec3(1e-4));
		v[n] = dot(g, f - vec3(o));
	}
	float x0 = mix(mix(v[0], v[1], u.x), mix(v[2], v[3], u.x), u.y);
	float x1 = mix(mix(v[4], v[5], u.x), mix(v[6], v[7], u.x), u.y);
	return clamp(mix(x0, x1, u.z) * 0.9 + 0.5, 0.0, 1.0);
}

float perlin_fbm(vec3 p, int freq, int octaves, uint seed) {
	float a = 0.5;
	float sum = 0.0;
	float norm = 0.0;
	for (int i = 0; i < octaves; i++) {
		sum += perlin3(p, freq, seed + uint(i)) * a;
		norm += a;
		a *= 0.5;
		freq *= 2;
	}
	return sum / norm;
}

#ifdef MODE_NOISE_WEATHER
layout(set = 1, binding = 0, rgba8) uniform restrict writeonly image2D dest_weather;

void main() {
	ivec2 size = imageSize(dest_weather);
	if (any(greaterThanEqual(gl_GlobalInvocationID.xy, uvec2(size))) || gl_GlobalInvocationID.z != 0u) {
		return;
	}
	vec3 p = vec3((vec2(gl_GlobalInvocationID.xy) + 0.5) / vec2(size), 0.37);
	// The lattice of a gradient noise is axis aligned and shows as rectangles in the big shapes: the lookup is warped by a
	// low frequency noise of its own first. The warp is periodic, so the map still tiles.
	vec3 warp = vec3(perlin_fbm(p, 3, 3, 91u) - 0.5, perlin_fbm(p, 3, 3, 92u) - 0.5, 0.0) * 0.22;
	vec3 pw = p + warp;
	float coverage = perlin_fbm(pw, 5, 5, 11u) * 0.6 + worley_fbm(pw, 4, 21u) * 0.4;
	float type = perlin_fbm(pw, 3, 3, 31u);
	float wet = perlin_fbm(p, 10, 4, 41u);
	// Each cloud's own height: a tall one next to a squat one is what makes a sky of cumulus not a sky of slabs.
	float height = perlin_fbm(pw, 7, 3, 95u);
	coverage = clamp((coverage - 0.5) * 1.7 + 0.5, 0.0, 1.0);
	height = clamp((height - 0.5) * 2.2 + 0.5, 0.0, 1.0);
	imageStore(dest_weather, ivec2(gl_GlobalInvocationID.xy), vec4(coverage, type, wet, height));
}
#endif

#ifdef MODE_NOISE_SHAPE
layout(set = 1, binding = 0, rgba8) uniform restrict writeonly image3D dest_volume;

void main() {
	ivec3 size = imageSize(dest_volume);
	if (any(greaterThanEqual(gl_GlobalInvocationID, uvec3(size)))) {
		return;
	}
	vec3 p = (vec3(gl_GlobalInvocationID) + 0.5) / vec3(size);
	float perlin = perlin_fbm(p, 4, 4, 51u);
	float worley = worley_fbm(p, 4, 61u);
	// Perlin-Worley: the Worley billows with the Perlin's low frequency lumps filling between them.
	float pw = mix(worley, 1.0, perlin);
	pw = clamp((pw - 0.35) * 1.5, 0.0, 1.0);
	float g = worley3(p, 4, 71u);
	float b = worley3(p, 8, 72u);
	float a = worley3(p, 16, 73u);
	imageStore(dest_volume, ivec3(gl_GlobalInvocationID), vec4(pw, g, b, a));
}
#endif

#ifdef MODE_NOISE_DETAIL
layout(set = 1, binding = 0, rgba8) uniform restrict writeonly image3D dest_volume;

// A vector potential's curl: divergence free, so a lookup pushed along it swirls the clouds without bunching or tearing them.
vec3 potential(vec3 p) {
	return vec3(perlin_fbm(p, 3, 2, 101u), perlin_fbm(p, 3, 2, 102u), perlin_fbm(p, 3, 2, 103u)) - 0.5;
}

void main() {
	ivec3 size = imageSize(dest_volume);
	if (any(greaterThanEqual(gl_GlobalInvocationID, uvec3(size)))) {
		return;
	}
	vec3 p = (vec3(gl_GlobalInvocationID) + 0.5) / vec3(size);
	// R: the erosion, three Worley octaves already summed (it is only ever read that way). GBA: the curl.
	float fbm = worley3(p, 4, 81u) * 0.625 + worley3(p, 8, 82u) * 0.25 + worley3(p, 12, 83u) * 0.125;
	float e = 1.0 / float(size.x);
	vec3 dx = (potential(p + vec3(e, 0.0, 0.0)) - potential(p - vec3(e, 0.0, 0.0))) / (2.0 * e);
	vec3 dy = (potential(p + vec3(0.0, e, 0.0)) - potential(p - vec3(0.0, e, 0.0))) / (2.0 * e);
	vec3 dz = (potential(p + vec3(0.0, 0.0, e)) - potential(p - vec3(0.0, 0.0, e))) / (2.0 * e);
	vec3 curl = vec3(dy.z - dz.y, dz.x - dx.z, dx.y - dy.x);
	imageStore(dest_volume, ivec3(gl_GlobalInvocationID), vec4(fbm, clamp(curl * 0.12 + 0.5, 0.0, 1.0)));
}
#endif

#if defined(MODE_TRACE) || defined(MODE_SHADOW)

layout(set = 2, binding = 0) uniform sampler2D weather_tex;
layout(set = 2, binding = 1) uniform sampler3D shape_tex;
layout(set = 2, binding = 2) uniform sampler3D detail_tex;

/* The density field */

// Where the clouds' own height comes from. A cloud type runs from a stratus (0, low and flat) through a cumulus (0.5, a flat
// base and a rounded, billowing top) to a cumulonimbus (1, tall, with an anvil spread under the top of the layer), and each
// cloud has a height of its own (the weather map's alpha) that is lower toward its edges, so a cloud is a dome and not a slab.
float cloud_top_height(float type, float tall, float dome) {
	float top = type < 0.5 ? mix(0.3, 0.62, type * 2.0) : mix(0.62, 1.0, (type - 0.5) * 2.0);
	float variation = mix(0.2, 0.55, smoothstep(0.1, 0.6, type));
	return top * (1.0 - variation * (1.0 - tall)) * mix(0.45, 1.0, dome);
}

// The profile of a cloud over its height (0 at its base, 1 at the top of the layer): h is the height as a fraction of this
// cloud's own top. A flat base (soft in a stratus), a quarter ellipse for the top, and a flat anvil roof for a tall one.
float height_profile(float hf, float h, float type) {
	float bottom = smoothstep(0.0, mix(0.1, 0.025, smoothstep(0.0, 0.5, type)), hf);
	float rounded = sqrt(clamp(1.0 - h * h * h, 0.0, 1.0));
	float anvil = smoothstep(0.6, 0.95, type);
	float flat_roof = 1.0 - smoothstep(0.9, 1.0, h);
	return bottom * mix(rounded, flat_roof, anvil * smoothstep(0.55, 0.85, h));
}

// The cloud's density in [0, 1] at pm: x and z in meters from the camera, y in meters above the layer's base.
// detail_amount in [0, 1] is how much of the fine erosion applies: none far away, where it would only alias.
// far_amount in [0, 1] is how far from the camera the sample is, on a scale where 1 is far enough to drop the fine octaves.
// lite skips the curl noise (the light's march through the cloud does not need the edges), which costs a lookup and moves the
// shape by a few hundred meters at most.
#define OVERCAST_LIFT 0.35
#define OVERCAST_DROP 0.3
#define OVERCAST_THIN 0.6

float cloud_density(vec3 pm, float hf, float detail_amount, float far_amount, bool lite) {
	vec2 u = cd.weather.xy + pm.xz * cd.weather.z;
	vec4 w = textureLod(weather_tex, u, 0.0);
	float c = cd.look0.x;
	// The weather map says where clouds can be: the coverage is how much of it counts, and how solid they are there.
	float threshold = 1.0 - c * 1.3;
	float area = smoothstep(threshold - 0.12, threshold + 0.12, w.r);
	if (area <= 0.002) {
		return 0.0;
	}
	float type = clamp(cd.look0.z + (w.g - 0.5) * 0.7, 0.0, 1.0);
	float top = cloud_top_height(type, w.a, sqrt(area));
	float h = hf / max(top, 0.02);
	if (h >= 1.0) {
		return 0.0;
	}
	float profile = height_profile(hf, h, type);
	// A cumulonimbus spreads out under its roof: the coverage grows there.
	float spread = smoothstep(0.6, 0.95, type) * smoothstep(0.55, 0.9, h);
	float cov = clamp(area * (0.35 + 0.65 * c) + spread * 0.3 * area, 0.0, 1.0);
	if (profile <= 0.0 || cov <= 0.002) {
		return 0.0;
	}

	// One lookup of the curl noise, at 1/12 of the weather map's tile, pushes the shape lookup and the erosion along: no edge
	// keeps the straight lines of the noise lattices.
	vec3 curl = vec3(0.0);
	vec3 warp = vec3(0.0);
	if (!lite && far_amount < 0.65) {
		vec4 cv = textureLod(detail_tex, vec3(u.x * 12.0, pm.y * cd.detail.w * 0.3, u.y * 12.0), 0.0);
		curl = cv.gba - 0.5;
		// Fades out with the distance, where the weather map's own warp is all a cloud's edge needs.
		warp = curl * vec3(0.006, 0.0025, 0.006) / cd.weather.z * (1.0 - far_amount / 0.65);
	}
	vec4 s = textureLod(shape_tex, cd.shape.xyz + (pm + warp) * cd.shape.w, 0.0);
	float fbm = s.g * 0.625 + s.b * 0.25 + s.a * 0.125;
	// Far away the finer octaves would alias (a step there is longer than their cells): only the first, smooth one is used.
	float base = mix(clamp((s.r - fbm + 1.0) / (2.0 - fbm), 0.0, 1.0), s.r, far_amount);
	float d = clamp((base * profile - (1.0 - cov)) / max(cov, 0.002), 0.0, 1.0);
	// An overcast is one solid deck, and on its own a flat ceiling from below. The shape's first octave lifts its base and
	// lowers its top in rolls a few kilometres across: thinner, lighter cells between thicker, darker ones, as a stratocumulus
	// deck has. No lookup of its own; nothing changes below about 80 % coverage.
	float overcast = smoothstep(0.78, 0.98, cov);
	if (overcast > 0.0) {
		float roll = 1.0 - s.r;
		// Never so far that the deck opens: the base rises at most a third of this cloud's height, the top drops less.
		float lift = overcast * min(OVERCAST_LIFT * roll * roll, 0.33 * top);
		float drop = overcast * OVERCAST_DROP * smoothstep(0.25, 0.85, roll + 0.3 * (fbm - 0.5));
		// The thin cells are thinner in density too, so the sun gets through them: lighter patches from below.
		d *= smoothstep(lift, lift + 0.08, hf) * (1.0 - smoothstep(0.85 - drop, 1.0 - drop, h)) * (1.0 - overcast * OVERCAST_THIN * roll);
	}

	if (detail_amount > 0.0 && d > 0.0) {
		// The erosion, pushed along the curl as well: wisps and billows at the edges, billows more toward the top.
		float df = textureLod(detail_tex, cd.detail.xyz + pm * cd.detail.w + curl * 0.15, 0.0).r;
		float dm = mix(df, 1.0 - df, clamp(hf * 6.0, 0.0, 1.0)) * 0.55 * detail_amount;
		d = clamp((d - dm) / (1.0 - dm), 0.0, 1.0);
	}
	return d;
}

/* The layer's geometry: the camera's up is +Y and sits r km from the planet's center, so a position p (km from the
   camera) is at height |(0, r, 0) + p| - radius, found without ever forming the two huge numbers. */

float radius_squared_minus(float c, vec3 p) {
	// |o + p|^2 - R^2 with c = r^2 - R^2 given.
	return c + 2.0 * cd.planet.x * p.y + dot(p, p);
}

// The height above the layer's inner radius (km).
float height_above_base(vec3 p_km) {
	float n2 = radius_squared_minus(cd.shell.x, p_km);
	return n2 / (sqrt(max(n2 + cd.planet.y * cd.planet.y, 1.0)) + cd.planet.y);
}

// The two roots of |o + t d| = R for the origin (0, r, 0), c = r^2 - R^2. False when the ray misses the sphere.
bool sphere_roots(float dy, float c, out float t0, out float t1) {
	float b = cd.planet.x * dy;
	float disc = b * b - c;
	if (disc < 0.0) {
		t0 = 0.0;
		t1 = 0.0;
		return false;
	}
	float s = sqrt(disc);
	// The root of larger magnitude, and the other from the product of the two (c), so the small one does not cancel.
	float q = b >= 0.0 ? -b - s : -b + s;
	float other = q != 0.0 ? c / q : q;
	t0 = min(q, other);
	t1 = max(q, other);
	return true;
}

/* The atmosphere's look-up tables (environment/atmosphere.glsl) */

layout(set = 2, binding = 3) uniform sampler2D transmittance_lut;
layout(set = 2, binding = 4) uniform sampler2D sky_view_lut;
layout(set = 2, binding = 5) uniform sampler3D aerial_lut;

vec3 sample_transmittance(float r, float mu) {
	float bottom = cd.atm.x;
	float top = cd.atm.y;
	r = clamp(r, bottom, top);
	float h = sqrt(top * top - bottom * bottom);
	float rho = sqrt(max(0.0, r * r - bottom * bottom));
	float disc = r * r * (mu * mu - 1.0) + top * top;
	float d = max(0.0, -r * mu + sqrt(max(0.0, disc)));
	float d_min = top - r;
	float d_max = rho + h;
	vec2 uv = vec2((d - d_min) / max(d_max - d_min, 1e-6), rho / h);
	return textureLod(transmittance_lut, uv, 0.0).rgb;
}

// The sky-view LUT in a direction, per unit of sun illuminance (as sky.glsl reads it).
vec3 atmosphere_sky(vec3 dir) {
	float r = cd.atm.z;
	float bottom = cd.atm.x;
	vec3 sun_dir = cd.sun.xyz;
	vec2 sun_h = sun_dir.xz;
	float sun_h_length = length(sun_h);
	sun_h = sun_h_length > 1e-4 ? sun_h / sun_h_length : vec2(1.0, 0.0);
	vec2 view_h = dir.xz;
	float view_h_length = length(view_h);
	view_h = view_h_length > 1e-4 ? view_h / view_h_length : sun_h;
	float light_view_cos = clamp(dot(view_h, sun_h), -1.0, 1.0);

	float beta = acos(sqrt(max(r * r - bottom * bottom, 0.0)) / r);
	float zenith_horizon_angle = PI - beta;
	float view_zenith_angle = acos(clamp(dir.y, -1.0, 1.0));
	vec2 lut_uv;
	if (view_zenith_angle <= zenith_horizon_angle) {
		float coord = 1.0 - view_zenith_angle / zenith_horizon_angle;
		lut_uv.y = (1.0 - sqrt(coord)) * 0.5;
	} else {
		float coord = (view_zenith_angle - zenith_horizon_angle) / beta;
		lut_uv.y = sqrt(coord) * 0.5 + 0.5;
	}
	lut_uv.x = sqrt(0.5 - 0.5 * light_view_cos);
	return textureLod(sky_view_lut, lut_uv, 0.0).rgb;
}

// The sun's light that reaches a point p_km (from the camera): the atmosphere's transmittance along the way and the
// planet's shadow, per color channel.
vec3 sun_through_atmosphere(vec3 p_km) {
	float n2 = radius_squared_minus(cd.shell.x, p_km);
	float rb = cd.planet.y;
	float r_p = sqrt(max(n2 + rb * rb, 1.0));
	float mu = (cd.planet.x * cd.sun.y + dot(p_km, cd.sun.xyz)) / r_p;
	float horizon_mu = -sqrt(max(0.0, 1.0 - (cd.atm.x * cd.atm.x) / (r_p * r_p)));
	float lit = smoothstep(horizon_mu - 0.0047, horizon_mu + 0.0047, mu);
	return sample_transmittance(r_p, mu) * lit;
}

/* Lighting */

float hg(float c, float g) {
	float g2 = g * g;
	return (1.0 - g2) / (4.0 * PI * pow(max(1.0 + g2 - 2.0 * g * c, 1e-4), 1.5));
}

// The two lobes of a cloud droplet's phase function: the forward lobe's silver lining and a weaker back scatter.
float cloud_phase(float c, float k) {
	return mix(hg(c, 0.7 * k), hg(c, -0.3 * k), 0.22);
}

// A single scattering phase function integrates to one, but a real cloud top is a white Lambertian surface: the
// many orders of scattering that make it so are not marched, so the sun term is scaled up to stand for them.
#define MS_BOOST 2.2

float interleaved_noise(vec2 p, float frame) {
	float n = fract(52.9829189 * fract(dot(p, vec2(0.06711056, 0.00583715))));
	return fract(n + frame * 0.6180339887);
}

#endif // MODE_TRACE || MODE_SHADOW

#ifdef MODE_TRACE

layout(set = 1, binding = 0, rgba16f) uniform restrict writeonly image2D dest_color;
layout(set = 1, binding = 1, rgba16f) uniform restrict writeonly image2D dest_dist;

// The frame's depth (reverse Z, 0 for the sky): a ray ends at the nearest surface in its texel's footprint, so a tower that
// stands in the layer has the cloud in front of it and none of the cloud behind it.
layout(set = 2, binding = 6) uniform sampler2D scene_depth;

// The distance (km) to the nearest surface in the frame's pixels that the trace texel px covers, or CLIP_SKY.
float footprint_clip_distance(ivec2 px) {
	vec2 frame_size = cd.sizes.zw;
	vec2 ratio = frame_size / cd.sizes.xy;
	ivec2 lo = ivec2(floor(vec2(px) * ratio));
	ivec2 hi = min(ivec2(ceil(vec2(px + 1) * ratio)) - 1, ivec2(frame_size) - 1);
	// At most 4 x 4 pixels: the smallest trace is a quarter of the frame per axis.
	hi = min(hi, lo + 3);
	// Reverse Z: the largest depth is the nearest surface, 0 the sky.
	float nearest_depth = 0.0;
	ivec2 nearest_px = lo;
	for (int y = lo.y; y <= hi.y; y++) {
		for (int x = lo.x; x <= hi.x; x++) {
			float depth = texelFetch(scene_depth, ivec2(x, y), 0).r;
			if (depth > nearest_depth) {
				nearest_depth = depth;
				nearest_px = ivec2(x, y);
			}
		}
	}
	if (nearest_depth <= 0.0) {
		return CLIP_SKY;
	}
	vec2 fuv = (vec2(nearest_px) + 0.5) / frame_size;
	vec4 view = cd.view_inv_projection * vec4(fuv * 2.0 - 1.0, nearest_depth, 1.0);
	return min(0.001 * length(view.xyz / view.w), CLIP_SKY);
}

// The sun's light reaching a sample through the cloud itself, with Wrenninge's multiple scattering: each octave is
// dimmer, flatter in its phase and attenuated less.
float sun_energy(vec3 pm, vec3 sun_dir, float thickness_m, float cos_theta, float noise) {
	int light_steps = int(cd.quality.z);
	float optical_depth = 0.0;
	float len = thickness_m * 0.035;
	float t = 0.0;
	for (int i = 0; i < light_steps; i++) {
		float step_len = len * (1.0 + (noise - 0.5) * 0.5);
		vec3 p = pm + sun_dir * (t + 0.5 * step_len);
		float hf = p.y / thickness_m;
		if (hf > 1.0 && sun_dir.y > 0.0) {
			break;
		}
		if (hf >= 0.0 && hf <= 1.0) {
			optical_depth += cloud_density(p, hf, 0.0, 0.0, true) * cd.look0.y * step_len;
		}
		t += len;
		len *= 2.0;
	}
	float result = 0.0;
	float a = 1.0;
	for (int n = 0; n < 3; n++) {
		result += a * cloud_phase(cos_theta, a) * exp(-optical_depth * a);
		a *= 0.5;
	}
	return result;
}

void main() {
	ivec2 px = ivec2(gl_GlobalInvocationID.xy);
	vec2 size = cd.sizes.xy;
	if (any(greaterThanEqual(vec2(px), size))) {
		return;
	}

	vec2 uv = (vec2(px) + 0.5 + vec2(cd.cam_right.w, cd.cam_up.w)) / size;
	vec4 unprojected = cd.view_inv_projection * vec4(uv * 2.0 - 1.0, 0.0, 1.0);
	vec3 view_dir = normalize(unprojected.xyz / unprojected.w);
	vec3 dir = normalize(view_dir.x * cd.cam_right.xyz + view_dir.y * cd.cam_up.xyz + view_dir.z * cd.cam_back.xyz);
	float frame = cd.cam_back.w;

	// The segment of the ray inside the shell.
	float o0, o1, i0, i1, g0, g1;
	bool hit_outer = sphere_roots(dir.y, cd.shell.y, o0, o1);
	bool hit_inner = sphere_roots(dir.y, cd.shell.x, i0, i1);
	bool hit_ground = sphere_roots(dir.y, cd.shell.z, g0, g1);
	float t_ground = (hit_ground && cd.shell.z > 0.0 && g0 > 0.0) ? g0 : 1e9;

	float t_in = 0.0;
	float t_out = 0.0;
	if (cd.shell.x < 0.0) {
		// Below the layer: it starts where the ray leaves the inner sphere.
		t_in = i1;
		t_out = o1;
	} else if (cd.shell.y < 0.0) {
		// In it.
		t_in = 0.0;
		t_out = o1;
		if (hit_inner && i0 > 0.0) {
			t_out = min(t_out, i0);
		}
	} else if (hit_outer && o1 > 0.0) {
		// Above it: down through the top, out of the inner sphere's top again.
		t_in = max(o0, 0.0);
		t_out = (hit_inner && i0 > 0.0) ? i0 : o1;
		if (o0 < 0.0) {
			t_out = t_in;
		}
	}
	float max_distance = cd.look0.w;
	float clip_km = footprint_clip_distance(px);
	t_out = min(min(min(t_out, t_ground), max_distance), clip_km);

	vec3 radiance = vec3(0.0); // The sun's part.
	vec3 ambient_radiance = vec3(0.0); // The sky's, or the flat ambient's.
	float transmittance = 1.0;
	float weight_sum = 0.0;
	float distance_sum = 0.0;
	float shade_sum = 0.0; // For the overcast: denser cloud is darker.

	if (t_out > t_in && cd.look0.x > 0.001) {
		float thickness_km = cd.shell.w;
		float thickness_m = thickness_km * 1000.0;
		float length_km = t_out - t_in;
		int steps = clamp(int(ceil(cd.quality.x * length_km / thickness_km)), int(cd.quality.x), int(cd.quality.y));
		float noise = interleaved_noise(vec2(px), frame);

		float cos_theta = dot(dir, cd.sun.xyz);
		vec3 sun_dir_m = cd.sun.xyz;

		// The ambient light: the sky above and to the sides, and the ground's bounce for the underside of a cloud.
		vec3 side = normalize(cross(cd.sun.xyz, vec3(0.0, 1.0, 0.0)) + vec3(1e-4, 0.0, 0.0));
		vec3 ambient_top = vec3(1.0);
		vec3 ambient_bottom = vec3(0.65);
		if (cd.ambient.a < 0.5) {
			vec3 sky_up = atmosphere_sky(vec3(0.0, 1.0, 0.0));
			vec3 sky_side = 0.5 * (atmosphere_sky(normalize(vec3(side.x, 0.35, side.z))) + atmosphere_sky(normalize(vec3(-side.x, 0.35, -side.z))));
			ambient_top = 0.55 * sky_up + 0.45 * sky_side;
			vec3 bounce = cd.ground.rgb * sample_transmittance(cd.atm.x + 0.001, max(cd.sun.y, 0.001)) * max(cd.sun.y, 0.0) / PI;
			ambient_bottom = 0.5 * sky_side + bounce;
		}

		const float DISTRIBUTION = 1.35;
		float last_sun = 0.0;
		bool have_sun = false;
		float sigma = cd.look0.y;
		for (int i = 0; i < steps; i++) {
			float u0 = float(i) / float(steps);
			float u1 = float(i + 1) / float(steps);
			float ta = t_in + length_km * pow(u0, DISTRIBUTION);
			float tb = t_in + length_km * pow(u1, DISTRIBUTION);
			float dt_km = tb - ta;
			float t = ta + dt_km * noise;
			vec3 p_km = dir * t;
			float h_km = height_above_base(p_km);
			float hf = h_km / thickness_km;
			if (hf <= 0.0 || hf >= 1.0) {
				continue;
			}
			vec3 pm = vec3(p_km.x * 1000.0, h_km * 1000.0, p_km.z * 1000.0);
			float density = cloud_density(pm, hf, cd.quality.w * (1.0 - smoothstep(6.0, 26.0, t)), smoothstep(10.0, 32.0, t), false);
			// The far edge of the layer fades out instead of ending.
			density *= 1.0 - smoothstep(0.65 * max_distance, max_distance, t);
			if (density <= 0.002) {
				continue;
			}

			float extinction = density * sigma;
			float step_transmittance = exp(-extinction * dt_km * 1000.0);

			float absorbed = transmittance * (1.0 - step_transmittance);
			// A sample that adds little to the pixel (a thin edge) takes the light of the last one that added more: the march
			// toward the sun is the costly part, and an edge has many samples.
			// Which samples march is the same for every pixel of the frame (offset by the frame, so the resolve averages the
			// holds): a per-pixel choice leaves some lane of the 8 x 8 group marching at every step, and saves nothing.
			if (!have_sun || (absorbed > 0.04 && (i + int(frame)) % int(cd.trace2.x) == 0)) {
				last_sun = sun_energy(pm, sun_dir_m, thickness_m, cos_theta, noise);
				have_sun = true;
			}
			vec3 sun_light = MS_BOOST * sun_through_atmosphere(p_km) * last_sun;
			vec3 ambient = mix(ambient_bottom, ambient_top, smoothstep(0.0, 1.0, hf));

			radiance += absorbed * sun_light;
			ambient_radiance += absorbed * ambient;
			weight_sum += absorbed;
			shade_sum += absorbed * (1.2 - 0.6 * clamp(density, 0.0, 1.0));
			distance_sum += absorbed * t;
			transmittance *= step_transmittance;
			if (transmittance < cd.trace2.y) {
				transmittance = 0.0;
				break;
			}
		}
	}

	// The atmosphere's sky is per unit of the sun's illuminance, a flat ambient is not.
	vec3 ambient_scale = cd.ambient.a > 0.5 ? cd.ambient.rgb : cd.illum.rgb;
	vec3 light = (radiance * cd.illum.rgb * cd.tint.a + ambient_radiance * ambient_scale) * cd.illum.a * cd.tint.rgb;
	float opacity = 1.0 - transmittance;

	if (cd.atm.w > 0.0 && weight_sum > 1e-4) {
		// The air between the camera and the cloud's body.
		float distance_m = 1000.0 * distance_sum / weight_sum;
		float z = distance_m * max(-view_dir.z, 1e-3);
		float w = pow(max(z, 0.0) * cd.ground.a, cd.look1.x);
		float slices = float(textureSize(aerial_lut, 0).z);
		vec4 aerial = textureLod(aerial_lut, vec3(clamp(uv, vec2(0.0), vec2(1.0)), min(w, 1.0)), 0.0);
		float fade = clamp(w * 2.0 * slices, 0.0, 1.0);
		aerial.rgb *= fade * cd.atm.w * cd.illum.rgb;
		// An art-directed hue for the haze, as the scene shaders do it, so the clouds and the terrain haze to one colour.
		aerial.rgb = mix(aerial.rgb, cd.aerial_hue.rgb * dot(aerial.rgb, vec3(0.2126, 0.7152, 0.0722)), cd.aerial_hue.a);
		aerial.a = mix(1.0, aerial.a, fade * cd.atm.w);
		light = light * aerial.a + aerial.rgb * opacity;
	}

	// Overcast: the clouds take the grey dome's light, so they and the sky behind them are one deck.
	if (cd.overcast.a > 0.0 && weight_sum > 1e-4) {
		vec3 dome = cd.overcast.rgb * (1.0 + 2.0 * max(dir.y, 0.0)) / 3.0;
		light = mix(light, dome * (shade_sum / weight_sum) * cd.tint.rgb * opacity, cd.overcast.a);
	}

	imageStore(dest_color, px, vec4(light, transmittance));
	// The distance, weighted by how much cloud it belongs to, so it filters and blends like the colour does, and where the
	// ray was stopped, which the resolve and the compose match against the frame's depth.
	imageStore(dest_dist, px, vec4(distance_sum, clip_km, 0.0, 0.0));
}

#endif // MODE_TRACE

#ifdef MODE_RESOLVE

layout(set = 1, binding = 0, rgba16f) uniform restrict writeonly image2D dest_color;
layout(set = 1, binding = 1, rgba16f) uniform restrict writeonly image2D dest_dist;

layout(set = 2, binding = 0) uniform sampler2D cur_color;
layout(set = 2, binding = 1) uniform sampler2D cur_dist;
layout(set = 2, binding = 2) uniform sampler2D hist_color;
layout(set = 2, binding = 3) uniform sampler2D hist_dist;

void main() {
	ivec2 px = ivec2(gl_GlobalInvocationID.xy);
	ivec2 isize = ivec2(cd.sizes.xy);
	if (any(greaterThanEqual(px, isize))) {
		return;
	}
	vec2 size = cd.sizes.xy;

	vec4 cur = texelFetch(cur_color, px, 0);
	vec2 cur_dc = texelFetch(cur_dist, px, 0).xy;
	float cur_d = cur_dc.x;
	float cur_clip = cur_dc.y;

	// This frame's 3x3 neighbourhood, of the texels whose rays stopped at the same surface (or none): across a silhouette the
	// other side's cloud is another cloud, and would open the clamp to it and blur it in.
	vec4 m1 = vec4(0.0);
	vec4 m2 = vec4(0.0);
	float count = 0.0;
	for (int y = -1; y <= 1; y++) {
		for (int x = -1; x <= 1; x++) {
			ivec2 q = clamp(px + ivec2(x, y), ivec2(0), isize - 1);
			if (clip_mismatch(texelFetch(cur_dist, q, 0).y, cur_clip) > 0.08) {
				continue;
			}
			vec4 c = texelFetch(cur_color, q, 0);
			m1 += c;
			m2 += c * c;
			count += 1.0;
		}
	}
	// The texel itself always counts.
	vec4 mean = m1 / count;
	vec4 sigma = sqrt(max(m2 / count - mean * mean, vec4(0.0)));
	vec4 lo = mean - 2.6 * sigma;
	vec4 hi = mean + 2.6 * sigma;
	// The trace is dithered, and a ray has few steps through a far, thin slab of cloud: half of the neighbourhood's
	// average goes into this frame's colour, which takes the grain out at the price of a little sharpness.
	// A near cloud has the detail back and is traced with steps short enough for it, so it keeps its sharpness: the blur
	// fades in with the cloud's distance.
	float near_opacity = 1.0 - cur.a;
	float near_km = near_opacity > 0.002 ? cur_d / near_opacity : 1e3;
	cur = mix(cur, mean, 0.5 * smoothstep(4.0, 16.0, near_km));

	// Where this pixel's cloud was last frame: the cloud is a point at its distance along the ray.
	vec2 uv = (vec2(px) + 0.5) / size;
	vec4 unprojected = cd.view_inv_projection * vec4(uv * 2.0 - 1.0, 0.0, 1.0);
	vec3 view_dir = normalize(unprojected.xyz / unprojected.w);
	vec3 dir = normalize(view_dir.x * cd.cam_right.xyz + view_dir.y * cd.cam_up.xyz + view_dir.z * cd.cam_back.xyz);
	float opacity = 1.0 - cur.a;
	float distance_m = opacity > 0.002 ? min(1000.0 * cur_d / opacity, 4.0e5) : 4.0e5;
	vec3 rel_prev = dir * distance_m + cd.cam_delta.xyz;
	vec4 clip = cd.reproject * vec4(rel_prev, 1.0);

	float alpha = 1.0;
	vec4 result = cur;
	float result_d = cur_d;
	if (cd.cam_delta.w > 0.5 && clip.w > 1e-4) {
		vec2 prev_uv = clip.xy / clip.w * 0.5 + 0.5;
		if (all(greaterThanEqual(prev_uv, vec2(0.0))) && all(lessThanEqual(prev_uv, vec2(1.0)))) {
			// The history's four nearest texels, bilinearly, but only those whose rays stopped at this texel's surface:
			// filtered across a silhouette, the other side's cloud would bleed into this one as a halo.
			vec2 f = prev_uv * size - 0.5;
			ivec2 base = ivec2(floor(f));
			vec2 w = f - vec2(base);
			vec4 hist = vec4(0.0);
			float hist_d = 0.0;
			float weight = 0.0;
			for (int i = 0; i < 4; i++) {
				ivec2 o = ivec2(i & 1, i >> 1);
				ivec2 q = clamp(base + o, ivec2(0), isize - 1);
				vec2 dc = texelFetch(hist_dist, q, 0).xy;
				float bw = (o.x == 1 ? w.x : 1.0 - w.x) * (o.y == 1 ? w.y : 1.0 - w.y);
				bw *= 1.0 - smoothstep(0.04, 0.12, clip_mismatch(dc.y, cur_clip));
				hist += texelFetch(hist_color, q, 0) * bw;
				hist_d += dc.x * bw;
				weight += bw;
			}
			if (weight > 0.01) {
				hist /= weight;
				hist_d /= weight;
				vec4 clipped = clamp(hist, lo, hi);
				// A history the neighbourhood rejects is trusted less.
				float rejected = clamp(length(clipped - hist) / (length(hist) + 0.05), 0.0, 1.0);
				alpha = mix(0.06, 0.5, rejected);
				result = mix(clipped, cur, alpha);
				result_d = mix(hist_d, cur_d, alpha);
			}
		}
	}
	imageStore(dest_color, px, result);
	imageStore(dest_dist, px, vec4(result_d, cur_clip, 0.0, 0.0));
}

#endif // MODE_RESOLVE

#ifdef MODE_SHADOW

layout(set = 1, binding = 0, rgba16f) uniform restrict writeonly image2D dest_shadow;

void main() {
	ivec2 px = ivec2(gl_GlobalInvocationID.xy);
	int map_size = int(cd.look1.z);
	if (any(greaterThanEqual(px, ivec2(map_size)))) {
		return;
	}

	float extent = cd.look1.y;
	vec2 ab = ((vec2(px) + 0.5) / float(map_size) * 2.0 - 1.0) * extent;
	// The line toward the sun through this texel, in the plane through the camera that the map covers.
	vec3 q_m = cd.shadow_right.xyz * (ab.x - cd.shadow_right.w) + cd.shadow_up.xyz * (ab.y - cd.shadow_up.w);
	vec3 q = q_m * 0.001;

	vec3 sun_dir = cd.sun.xyz;
	float r = cd.planet.x;
	// |o + q + s t|^2 - R^2 = t^2 + 2 t (b) + c, with b = (o + q) . s and c from the camera's c plus q.
	float b = r * sun_dir.y + dot(q, sun_dir);
	float c_out = cd.shell.y + 2.0 * r * q.y + dot(q, q);
	float c_in = cd.shell.x + 2.0 * r * q.y + dot(q, q);
	float disc_out = b * b - c_out;
	float disc_in = b * b - c_in;

	float transmittance = 1.0;
	if (disc_out > 0.0) {
		float so = sqrt(disc_out);
		float s0 = -b - so;
		float s1 = -b + so;
		if (disc_in > 0.0) {
			// The segment above the planet's side that faces the sun.
			s0 = -b + sqrt(disc_in);
		}
		float max_distance = cd.look0.w;
		float thickness_km = cd.shell.w;
		float thickness_m = thickness_km * 1000.0;
		int steps = int(cd.look1.w);
		float length_km = s1 - s0;
		if (length_km > 0.0) {
			float optical_depth = 0.0;
			float dt = length_km / float(steps);
			for (int i = 0; i < steps; i++) {
				float t = s0 + (float(i) + 0.5) * dt;
				vec3 p_km = q + sun_dir * t;
				float h_km = height_above_base(p_km);
				float hf = h_km / thickness_km;
				if (hf <= 0.0 || hf >= 1.0) {
					continue;
				}
				float dist_from_camera = length(p_km);
				float fade = 1.0 - smoothstep(0.65 * max_distance, max_distance, dist_from_camera);
				if (fade <= 0.0) {
					continue;
				}
				vec3 pm = vec3(p_km.x * 1000.0, h_km * 1000.0, p_km.z * 1000.0);
				optical_depth += cloud_density(pm, hf, 0.0, 0.0, false) * fade * cd.look0.y * dt * 1000.0;
			}
			// A thick cloud still passes some light, scattered many times and no longer a shadow with an edge: a floor.
			transmittance = 0.12 + 0.88 * exp(-optical_depth);
		}
	}
	imageStore(dest_shadow, px, vec4(transmittance, 0.0, 0.0, 1.0));
}

#endif // MODE_SHADOW
