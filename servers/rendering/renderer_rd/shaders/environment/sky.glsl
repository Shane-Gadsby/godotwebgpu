#[vertex]

#version 450

#VERSION_DEFINES

layout(location = 0) out vec2 uv_interp;

layout(push_constant, std430) uniform Params {
	mat3 orientation;
	vec4 projection; // only applicable if not multiview
	vec3 position;
	float time;
	vec2 pad;
	float luminance_multiplier;
	float brightness_multiplier;
	float debanding_strength; // 0 when the tonemapper adds the noise after the exposure instead.
	float pad0;
	float pad1;
	float pad2;
}
params;

void main() {
	vec2 base_arr[3] = vec2[](vec2(-1.0, -3.0), vec2(-1.0, 1.0), vec2(3.0, 1.0));
	uv_interp = base_arr[gl_VertexIndex];
	gl_Position = vec4(uv_interp, 0.0, 1.0);
}

#[fragment]

#version 450

#VERSION_DEFINES

#include "../oct_inc.glsl"

#ifdef USE_MULTIVIEW
#extension GL_EXT_multiview : enable
#define ViewIndex gl_ViewIndex
#endif

#define M_PI 3.14159265359

layout(location = 0) in vec2 uv_interp;

layout(push_constant, std430) uniform Params {
	mat3 orientation;
	vec4 projection; // only applicable if not multiview
	vec3 position;
	float time;
	vec2 border_size;
	float luminance_multiplier;
	float brightness_multiplier;
	float debanding_strength; // 0 when the tonemapper adds the noise after the exposure instead.
	float pad0;
	float pad1;
	float pad2;
}
params;

#include "../samplers_inc.glsl"

layout(set = 0, binding = 1, std430) restrict readonly buffer GlobalShaderUniformData {
	vec4 data[];
}
global_shader_uniforms;

layout(set = 0, binding = 2, std140) uniform SkySceneData {
	mat4 combined_reprojection[2];
	mat4 view_inv_projections[2];
	vec4 view_eye_offsets[2];

	bool volumetric_fog_enabled; // 4 - 4
	float volumetric_fog_inv_length; // 4 - 8
	float volumetric_fog_detail_spread; // 4 - 12
	float volumetric_fog_sky_affect; // 4 - 16

	bool fog_enabled; // 4 - 20
	float fog_sky_affect; // 4 - 24
	float fog_density; // 4 - 28
	float fog_sun_scatter; // 4 - 32

	vec3 fog_light_color; // 12 - 44
	float fog_aerial_perspective; // 4 - 48

	float z_far; // 4 - 52
	uint directional_light_count; // 4 - 56
	bool fog_use_legacy_blending; // 4 - 60
	uint pad1; // 4 - 64

#ifdef ATMOSPHERE_ENABLED
	bool atmosphere_enabled;
	float atmosphere_bottom_radius;
	float atmosphere_camera_radius;
	float atmosphere_intensity;

	vec3 atmosphere_sun_direction;
	float atmosphere_sun_radius;

	vec3 atmosphere_illumination;
	float atmosphere_pad0;

	vec3 atmosphere_disc_radiance; // The sun's illumination times the disc intensity, before the air in front of it.
	float atmosphere_pad1;

	vec4 atmosphere_sun_look; // x: limb darkening, y: corona, z: corona size in sun radii, w: the atmosphere's top radius.
	vec3 atmosphere_moon_direction;
	float atmosphere_moon_radius;
	vec3 atmosphere_moon_illumination; // The moon's colour times its energy, before the air in front of it.
	float atmosphere_moon_enabled;
	vec4 atmosphere_night; // x: stars, y: Milky Way, z: the moon disc's intensity.
	vec4 atmosphere_star_rotation[3]; // The celestial sphere's rotation, the rows of a mat3.
	vec4 atmosphere_overcast; // rgb: the overcast dome's zenith radiance, a: how much of the sky it is.
	vec4 atmosphere_overcast_ground; // rgb: the ground's radiance under it.
#endif
}
sky_scene_data;

struct DirectionalLightData {
	vec4 direction_energy;
	vec4 color_size;
	bool enabled;
};

layout(set = 0, binding = 3, std140) uniform DirectionalLights {
	DirectionalLightData data[MAX_DIRECTIONAL_LIGHT_DATA_STRUCTS];
}
directional_lights;

#ifdef MATERIAL_UNIFORMS_USED
/* clang-format off */
layout(set = 1, binding = 0, std140) uniform MaterialUniforms {
#MATERIAL_UNIFORMS
} material;
/* clang-format on */
#endif

layout(set = 2, binding = 0) uniform texture2D radiance;
#ifdef USE_CUBEMAP_PASS
layout(set = 2, binding = 1) uniform texture2D half_res;
layout(set = 2, binding = 2) uniform texture2D quarter_res;
#elif defined(USE_MULTIVIEW)
layout(set = 2, binding = 1) uniform texture2DArray half_res;
layout(set = 2, binding = 2) uniform texture2DArray quarter_res;
#else
layout(set = 2, binding = 1) uniform texture2D half_res;
layout(set = 2, binding = 2) uniform texture2D quarter_res;
#endif

layout(set = 3, binding = 0) uniform texture3D volumetric_fog_texture;

#ifdef ATMOSPHERE_ENABLED
// The physically based atmosphere's sky-view LUT (environment/atmosphere.cpp, shaders/environment/atmosphere.glsl): the
// light scattered toward the camera per unit of sun illumination, and in alpha how much of space shows through.
layout(set = 0, binding = 16) uniform texture2D atmosphere_sky_view;
layout(set = 0, binding = 17) uniform texture2D atmosphere_transmittance;
// The same, for the moon's light, when there is one.
layout(set = 0, binding = 18) uniform texture2D atmosphere_sky_view_moon;
#endif

#ifdef USE_CUBEMAP_PASS
#define AT_CUBEMAP_PASS true
#else
#define AT_CUBEMAP_PASS false
#endif

#ifdef USE_HALF_RES_PASS
#define AT_HALF_RES_PASS true
#else
#define AT_HALF_RES_PASS false
#endif

#ifdef USE_QUARTER_RES_PASS
#define AT_QUARTER_RES_PASS true
#else
#define AT_QUARTER_RES_PASS false
#endif

#GLOBALS

layout(location = 0) out vec4 frag_color;

#ifdef USE_DEBANDING
// https://www.iryoku.com/next-generation-post-processing-in-call-of-duty-advanced-warfare
vec3 interleaved_gradient_noise(vec2 pos) {
	const vec3 magic = vec3(0.06711056f, 0.00583715f, 52.9829189f);
	float res = fract(magic.z * fract(dot(pos, magic.xy))) * 2.0 - 1.0;
	return vec3(res, -res, res) / 255.0;
}
#endif

vec4 volumetric_fog_process(vec2 screen_uv) {
#ifdef USE_MULTIVIEW
	vec4 reprojected = sky_scene_data.combined_reprojection[ViewIndex] * vec4(screen_uv * 2.0 - 1.0, 0.0, 1.0); // Unproject at the far plane
	vec3 fog_pos = vec3(reprojected.xy / reprojected.w, 1.0) * 0.5 + 0.5;
#else
	vec3 fog_pos = vec3(screen_uv, 1.0);
#endif

	return texture(sampler3D(volumetric_fog_texture, SAMPLER_LINEAR_CLAMP), fog_pos);
}

vec4 fog_process(vec3 view, vec3 sky_color) {
	vec3 fog_color = mix(sky_scene_data.fog_light_color, sky_color, sky_scene_data.fog_aerial_perspective);

	if (sky_scene_data.fog_sun_scatter > 0.001) {
		vec4 sun_scatter = vec4(0.0);
		float sun_total = 0.0;
		for (uint i = 0; i < sky_scene_data.directional_light_count; i++) {
			vec3 light_color = directional_lights.data[i].color_size.xyz * directional_lights.data[i].direction_energy.w;
			float light_amount = pow(max(dot(view, directional_lights.data[i].direction_energy.xyz), 0.0), 8.0) * M_PI;
			fog_color += light_color * light_amount * sky_scene_data.fog_sun_scatter;
		}
	}

	return vec4(fog_color, 1.0);
}

// Eberly approximation from https://seblagarde.wordpress.com/2014/12/01/inverse-trigonometric-functions-gpu-optimization-for-amd-gcn-architecture/.
// input [-1, 1] and output [0, PI]
float acos_approx(float p_x) {
	float x = abs(p_x);
	float res = -0.156583f * x + (M_PI / 2.0);
	res *= sqrt(1.0f - x);
	return (p_x >= 0.0) ? res : M_PI - res;
}

// Based on https://math.stackexchange.com/questions/1098487/atan2-faster-approximation
// but using the Eberly coefficients from https://seblagarde.wordpress.com/2014/12/01/inverse-trigonometric-functions-gpu-optimization-for-amd-gcn-architecture/.
float atan2_approx(float y, float x) {
	float a = min(abs(x), abs(y)) / max(abs(x), abs(y));
	float s = a * a;
	float poly = 0.0872929f;
	poly = -0.301895f + poly * s;
	poly = 1.0f + poly * s;
	poly = poly * a;

	float r = abs(y) > abs(x) ? (M_PI / 2.0) - poly : poly;
	r = x < 0.0 ? M_PI - r : r;
	r = y < 0.0 ? -r : r;

	return r;
}

#ifdef ATMOSPHERE_ENABLED
vec4 atmosphere_sky(texture2D p_view_lut, vec3 dir, vec3 sun) {
	float r = sky_scene_data.atmosphere_camera_radius;
	float bottom = sky_scene_data.atmosphere_bottom_radius;

	// The LUT's frame: the azimuth is measured from the sun's.
	vec2 sun_h = sun.xz;
	float sun_h_length = length(sun_h);
	sun_h = sun_h_length > 1e-4 ? sun_h / sun_h_length : vec2(1.0, 0.0);
	vec2 view_h = dir.xz;
	float view_h_length = length(view_h);
	view_h = view_h_length > 1e-4 ? view_h / view_h_length : sun_h;
	float light_view_cos = clamp(dot(view_h, sun_h), -1.0, 1.0);

	// Hillaire's non-linear mapping, dense around the horizon whose angle depends on the camera's height.
	float beta = acos(sqrt(max(r * r - bottom * bottom, 0.0)) / r);
	float zenith_horizon_angle = M_PI - beta;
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

	return textureLod(sampler2D(p_view_lut, SAMPLER_LINEAR_CLAMP), lut_uv, 0.0);
}

// The light that survives a straight path from the camera along a direction whose cosine to the zenith is mu: the
// transmittance LUT of environment/atmosphere.glsl, looked up the same way.
vec3 atmosphere_transmittance_at(float mu) {
	float bottom = sky_scene_data.atmosphere_bottom_radius;
	float top = sky_scene_data.atmosphere_sun_look.w;
	float r = clamp(sky_scene_data.atmosphere_camera_radius, bottom, top);
	float h = sqrt(top * top - bottom * bottom);
	float rho = sqrt(max(0.0, r * r - bottom * bottom));
	float disc = r * r * (mu * mu - 1.0) + top * top;
	float d = max(0.0, -r * mu + sqrt(max(0.0, disc)));
	float d_min = top - r;
	float d_max = rho + h;
	vec2 uv = vec2((d - d_min) / max(d_max - d_min, 1e-6), rho / h);
	return textureLod(sampler2D(atmosphere_transmittance, SAMPLER_LINEAR_CLAMP), uv, 0.0).rgb;
}

// 1 above the planet's horizon as the camera sees it, 0 below: a sun or a moon sets behind the curve of the planet.
float atmosphere_above_horizon(float mu, float soft) {
	float r = sky_scene_data.atmosphere_camera_radius;
	float bottom = sky_scene_data.atmosphere_bottom_radius;
	float horizon_mu = -sqrt(max(1.0 - (bottom * bottom) / (r * r), 0.0));
	return smoothstep(horizon_mu - soft, horizon_mu + soft, mu);
}

float atmosphere_hash13(vec3 p) {
	p = fract(p * 0.1031);
	p += dot(p, p.zyx + 31.32);
	return fract((p.x + p.y) * p.z);
}

vec3 atmosphere_hash33(vec3 p) {
	vec3 q = fract(p * vec3(0.1031, 0.1030, 0.0973));
	q += dot(q, q.yxz + 33.33);
	return fract((q.xxy + q.yxx) * q.zyx);
}

float atmosphere_value_noise(vec3 p) {
	vec3 i = floor(p);
	vec3 f = fract(p);
	f = f * f * (3.0 - 2.0 * f);
	float n000 = atmosphere_hash13(i);
	float n100 = atmosphere_hash13(i + vec3(1, 0, 0));
	float n010 = atmosphere_hash13(i + vec3(0, 1, 0));
	float n110 = atmosphere_hash13(i + vec3(1, 1, 0));
	float n001 = atmosphere_hash13(i + vec3(0, 0, 1));
	float n101 = atmosphere_hash13(i + vec3(1, 0, 1));
	float n011 = atmosphere_hash13(i + vec3(0, 1, 1));
	float n111 = atmosphere_hash13(i + vec3(1, 1, 1));
	return mix(mix(mix(n000, n100, f.x), mix(n010, n110, f.x), f.y), mix(mix(n001, n101, f.x), mix(n011, n111, f.x), f.y), f.z);
}

float atmosphere_fbm(vec3 p) {
	float a = 0.5;
	float sum = 0.0;
	for (int i = 0; i < 3; i++) {
		sum += a * atmosphere_value_noise(p);
		p = p * 2.03 + vec3(11.7, 3.1, 7.3);
		a *= 0.5;
	}
	return sum / 0.875;
}

// The stars and the Milky Way seen from outside the air, in the celestial frame: +Y is the celestial pole, the
// rotation the Environment gives (the time of day helper sets it) carries the frame into the world.
vec3 atmosphere_night_sky(vec3 dir) {
	vec3 d = vec3(dot(sky_scene_data.atmosphere_star_rotation[0].xyz, dir), dot(sky_scene_data.atmosphere_star_rotation[1].xyz, dir), dot(sky_scene_data.atmosphere_star_rotation[2].xyz, dir));
	vec3 result = vec3(0.0);

	if (sky_scene_data.atmosphere_night.x > 0.0) {
		// One star at most per cell of a grid on the unit sphere, jittered away from the cell's edges so it never crosses one.
		const float CELLS = 70.0;
		vec3 p = d * CELLS;
		vec3 cell = floor(p);
		vec3 rnd = atmosphere_hash33(cell);
		if (rnd.x < 0.16) {
			vec3 rnd2 = atmosphere_hash33(cell + 17.0);
			vec3 centre = cell + 0.3 + 0.4 * rnd2;
			// How bright it is: the few bright ones out of many faint ones.
			float mag = pow(rnd.y, 5.0);
			float sigma = 0.07 + 0.06 * mag;
			vec3 off = p - centre;
			float profile = exp(-dot(off, off) / (2.0 * sigma * sigma));
			vec3 tint = mix(vec3(1.0, 0.72, 0.5), vec3(0.62, 0.78, 1.0), rnd2.z);
			tint = mix(vec3(1.0), tint, 0.65);
			result += tint * profile * (0.04 + 4.0 * mag) * sky_scene_data.atmosphere_night.x;
		}
	}

	if (sky_scene_data.atmosphere_night.y > 0.0 && abs(dot(d, vec3(-0.8676, 0.4560, 0.1980))) < 0.55) {
		// The galactic plane: the pole at RA 192.86, Dec +27.13 and the centre at RA 266.40, Dec -28.94, in the frame's axes.
		const vec3 GALACTIC_POLE = vec3(-0.8676, 0.4560, 0.1980);
		const vec3 GALACTIC_CENTRE = vec3(-0.0549, -0.4849, 0.8727);
		vec3 e_perp = cross(GALACTIC_POLE, GALACTIC_CENTRE);
		float b = dot(d, GALACTIC_POLE);
		float l = atan(dot(d, e_perp), dot(d, GALACTIC_CENTRE));
		float patch_noise = atmosphere_fbm(d * 7.0);
		float fine_noise = atmosphere_fbm(d * 26.0 + 5.0);
		float width = 0.20 + 0.10 * exp(-l * l * 0.9);
		float band = exp(-(b * b) / (width * width * 0.5)) * (0.45 + 0.9 * patch_noise);
		float bulge = exp(-l * l * 1.2) * exp(-(b * b) / 0.045);
		float lane = abs(b) < 0.12 ? smoothstep(0.25, 0.75, atmosphere_fbm(vec3(d.xz * 9.0, b * 40.0) + 2.0)) * exp(-(b * b) / 0.004) : 0.0;
		float lum = (band + 1.2 * bulge) * (0.6 + 0.8 * fine_noise) * (1.0 - 0.8 * lane);
		vec3 colour = mix(vec3(0.62, 0.7, 0.95), vec3(1.0, 0.85, 0.6), clamp(bulge * 1.6, 0.0, 1.0));
		result += colour * lum * 0.045 * sky_scene_data.atmosphere_night.y;
	}
	return result;
}

// What the light shows of the moon's disc at one pixel: Lommel-Seeliger shading of a sphere lit from where the sun is,
// so the phase follows the sun and the moon's places.
vec3 atmosphere_moon_disc(vec3 dir, float s, vec3 moon_dir, vec3 sun_dir) {
	vec3 tangent = dir - moon_dir * dot(dir, moon_dir);
	float tangent_length = length(tangent);
	tangent = tangent_length > 1e-9 ? tangent / tangent_length : vec3(0.0);
	float facing = sqrt(max(1.0 - s * s, 0.0));
	vec3 n = tangent * s - moon_dir * facing;
	float cos_i = max(dot(n, sun_dir), 0.0);
	float shade = 2.0 * cos_i / (cos_i + facing + 1e-3);
	// Maria: the moon keeps one face to the camera, so the pattern lives in a frame that only turns with the moon's direction.
	vec3 axis_x = normalize(cross(vec3(0.0, 1.0, 0.0), moon_dir) + vec3(1e-6, 0.0, 0.0));
	vec3 axis_y = cross(moon_dir, axis_x);
	vec3 local = vec3(dot(n, axis_x), dot(n, axis_y), facing);
	float maria = smoothstep(0.42, 0.58, atmosphere_fbm(local * 2.6 + 3.0));
	float albedo = mix(1.0, 0.55, maria * 0.8);
	return vec3(1.0, 0.97, 0.9) * albedo * shade;
}
#endif // ATMOSPHERE_ENABLED

void main() {
	vec2 uv = uv_interp * 0.5 + 0.5;
	vec3 cube_normal;
#ifdef USE_CUBEMAP_PASS
	cube_normal = oct_to_vec3_with_border(uv, params.border_size.y);
#else
#ifdef USE_MULTIVIEW
	// In multiview our projection matrices will contain positional and rotational offsets that we need to properly unproject.
	vec4 unproject = vec4(uv_interp.x, uv_interp.y, 0.0, 1.0); // unproject at the far plane
	vec4 unprojected = sky_scene_data.view_inv_projections[ViewIndex] * unproject;
	cube_normal = unprojected.xyz / unprojected.w;

	// Unproject will give us the position between the eyes, need to re-offset
	cube_normal += sky_scene_data.view_eye_offsets[ViewIndex].xyz;
#else
	cube_normal.z = -1.0;
	cube_normal.x = (uv_interp.x + params.projection.x) / params.projection.y;
	cube_normal.y = (uv_interp.y + params.projection.z) / params.projection.w;
#endif
	cube_normal = mat3(params.orientation) * cube_normal;
	cube_normal = normalize(cube_normal);
#endif

	vec2 panorama_coords = vec2(atan2_approx(cube_normal.x, -cube_normal.z), acos_approx(cube_normal.y));

	if (panorama_coords.x < 0.0) {
		panorama_coords.x += M_PI * 2.0;
	}

	panorama_coords /= vec2(M_PI * 2.0, M_PI);

	vec3 color = vec3(0.0, 0.0, 0.0);
	float alpha = 1.0; // Only available to subpasses
	vec4 half_res_color = vec4(1.0);
	vec4 quarter_res_color = vec4(1.0);
	vec4 custom_fog = vec4(0.0);

#ifdef USE_CUBEMAP_PASS

#ifdef USES_HALF_RES_COLOR
	half_res_color = texture(sampler2D(half_res, SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP), vec3_to_oct_with_border(cube_normal, params.border_size)) / params.luminance_multiplier;
#endif
#ifdef USES_QUARTER_RES_COLOR
	quarter_res_color = texture(sampler2D(quarter_res, SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP), vec3_to_oct_with_border(cube_normal, params.border_size)) / params.luminance_multiplier;
#endif

#else

#ifdef USES_HALF_RES_COLOR
#ifdef USE_MULTIVIEW
	half_res_color = textureLod(sampler2DArray(half_res, SAMPLER_LINEAR_CLAMP), vec3(uv, ViewIndex), 0.0) / params.luminance_multiplier;
#else
	half_res_color = textureLod(sampler2D(half_res, SAMPLER_LINEAR_CLAMP), uv, 0.0) / params.luminance_multiplier;
#endif // USE_MULTIVIEW
#endif // USES_HALF_RES_COLOR

#ifdef USES_QUARTER_RES_COLOR
#ifdef USE_MULTIVIEW
	quarter_res_color = textureLod(sampler2DArray(quarter_res, SAMPLER_LINEAR_CLAMP), vec3(uv, ViewIndex), 0.0) / params.luminance_multiplier;
#else
	quarter_res_color = textureLod(sampler2D(quarter_res, SAMPLER_LINEAR_CLAMP), uv, 0.0) / params.luminance_multiplier;
#endif // USE_MULTIVIEW
#endif // USES_QUARTER_RES_COLOR

#endif //USE_CUBEMAP_PASS

	{
#CODE : SKY
	}

#ifdef ATMOSPHERE_ENABLED
	if (sky_scene_data.atmosphere_enabled && !AT_HALF_RES_PASS && !AT_QUARTER_RES_PASS) {
		// What the sky shader drew is what lies beyond the atmosphere (stars, say): seen through it, with its light on top.
		vec3 sun_dir = sky_scene_data.atmosphere_sun_direction;
		vec4 atmosphere = atmosphere_sky(atmosphere_sky_view, cube_normal, sun_dir);
		vec3 scattered = atmosphere.rgb * sky_scene_data.atmosphere_illumination;
		color = color * atmosphere.a + scattered * sky_scene_data.atmosphere_intensity;

		const bool moon_enabled = sky_scene_data.atmosphere_moon_enabled > 0.5;
		vec3 moon_dir = sky_scene_data.atmosphere_moon_direction;
		if (moon_enabled) {
			// The moon's own light scattered by the air, from its own look-up texture.
			vec4 moon_atmosphere = atmosphere_sky(atmosphere_sky_view_moon, cube_normal, moon_dir);
			vec3 moon_scattered = moon_atmosphere.rgb * sky_scene_data.atmosphere_moon_illumination;
			color += moon_scattered * sky_scene_data.atmosphere_intensity;
			scattered += moon_scattered;
		}

		// Stars and the Milky Way: behind the air, and washed out by the sky's own light (twilight and day hide them).
		if (sky_scene_data.atmosphere_night.x > 0.0 || sky_scene_data.atmosphere_night.y > 0.0) {
			float sky_luminance = dot(scattered, vec3(0.2126, 0.7152, 0.0722));
			float visibility = exp(-sky_luminance * 40.0) * atmosphere.a;
			if (visibility > 0.001) {
				color += atmosphere_night_sky(cube_normal) * visibility;
			}
		}

		// The sun and the moon: the light a pixel of the disc sends, through the air along that pixel's own direction,
		// cut by the planet's horizon.
		vec3 transmittance = atmosphere_transmittance_at(cube_normal.y);
		{
			float radius = sky_scene_data.atmosphere_sun_radius;
			float s = acos(clamp(dot(cube_normal, sun_dir), -1.0, 1.0)) / max(radius, 1e-6);
			float limb_amount = sky_scene_data.atmosphere_sun_look.x;
			float corona = sky_scene_data.atmosphere_sun_look.y;
			float corona_size = sky_scene_data.atmosphere_sun_look.z;
			if (s < max(corona_size, 1.05) && any(greaterThan(sky_scene_data.atmosphere_disc_radiance, vec3(0.0)))) {
				float visible = atmosphere_above_horizon(cube_normal.y, 0.15 * radius);
				vec3 radiance = sky_scene_data.atmosphere_disc_radiance * transmittance * visible;
				float disc = 1.0 - smoothstep(0.96, 1.04, s);
				// Limb darkening: dimmer toward the edge, more so in blue, normalised so the disc's total light is unchanged.
				float mu_l = sqrt(max(1.0 - min(s, 1.0) * min(s, 1.0), 0.0));
				vec3 u = limb_amount * vec3(0.45, 0.6, 0.75);
				vec3 limb = (vec3(1.0) - u * (1.0 - mu_l)) / (vec3(1.0) - u / 3.0);
				color += radiance * limb * disc;
				if (corona > 0.0 && s > 0.9) {
					// A glow around the disc that falls off as 1 / s^2.5 and ends at the corona's size.
					float glow = corona * 0.02 * pow(max(s, 1.0), -2.5) * (1.0 - smoothstep(0.5 * corona_size, corona_size, s));
					color += radiance * glow * (1.0 - disc);
				}
			}
		}
		if (moon_enabled) {
			float radius = sky_scene_data.atmosphere_moon_radius;
			float s = acos(clamp(dot(cube_normal, moon_dir), -1.0, 1.0)) / max(radius, 1e-6);
			if (s < 1.05) {
				float visible = atmosphere_above_horizon(cube_normal.y, 0.15 * radius);
				vec3 radiance = sky_scene_data.atmosphere_moon_illumination * sky_scene_data.atmosphere_night.z * transmittance * visible;
				float disc = 1.0 - smoothstep(0.96, 1.04, s);
				color += radiance * atmosphere_moon_disc(cube_normal, min(s, 1.0), moon_dir, sun_dir) * disc;
			}
		}

		// Overcast: a grey dome (CIE's, brightest overhead) over all of it, the sun, the moon and the stars included.
		float overcast = sky_scene_data.atmosphere_overcast.a;
		if (overcast > 0.0) {
			vec3 dome = sky_scene_data.atmosphere_overcast.rgb * (1.0 + 2.0 * max(cube_normal.y, 0.0)) / 3.0;
			dome = mix(dome, sky_scene_data.atmosphere_overcast_ground.rgb, smoothstep(0.0, 0.06, -cube_normal.y));
			color = mix(color, dome, overcast);
		}
	}
#endif

	frag_color.rgb = color;
	frag_color.a = alpha;

	// Apply environment 'brightness' setting separately before fog to ensure consistent luminance.
	frag_color.rgb = frag_color.rgb * params.brightness_multiplier;

#if !defined(DISABLE_FOG)

	// Draw "fixed" fog before volumetric fog to ensure volumetric fog can appear in front of the sky.
	if (sky_scene_data.fog_enabled) {
		vec4 fog = fog_process(cube_normal, frag_color.rgb);
		frag_color.rgb = mix(frag_color.rgb, fog.rgb, fog.a * sky_scene_data.fog_sky_affect);
	}

#if !defined(USE_CUBEMAP_PASS)
	if (sky_scene_data.volumetric_fog_enabled) {
		vec4 fog = volumetric_fog_process(uv);
		if (sky_scene_data.fog_use_legacy_blending) {
			frag_color.rgb = mix(frag_color.rgb, fog.rgb, (1.0 - fog.a) * sky_scene_data.volumetric_fog_sky_affect);
		} else {
			fog.rgb = frag_color.rgb * fog.a + fog.rgb;
			frag_color.rgb = mix(frag_color.rgb, fog.rgb, sky_scene_data.volumetric_fog_sky_affect);
		}
	}
#endif // USE_CUBEMAP_PASS

	if (custom_fog.a > 0.0) {
		frag_color.rgb = mix(frag_color.rgb, custom_fog.rgb, custom_fog.a);
	}

#endif // DISABLE_FOG

	// For mobile renderer we're multiplying by 0.5 as we're using a UNORM buffer.
	// For both mobile and clustered, we also bake in the exposure value for the environment and camera.
	frag_color.rgb = frag_color.rgb * params.luminance_multiplier;

	// Blending is disabled for Sky, so alpha doesn't blend.
	// Alpha is used for subsurface scattering so make sure it doesn't get applied to Sky.
	if (!AT_CUBEMAP_PASS && !AT_HALF_RES_PASS && !AT_QUARTER_RES_PASS) {
		frag_color.a = 0.0;
	}

#ifdef USE_DEBANDING
	frag_color.rgb += interleaved_gradient_noise(gl_FragCoord.xy) * params.luminance_multiplier * params.debanding_strength;
#endif
}
