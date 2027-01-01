// Functions related to lighting

#extension GL_EXT_control_flow_attributes : require

#include "area_lights_inc.glsl"

// A linearly filtered value read of a depth texture (blocker searches,
// transmittance), without a linear sampler: WebGPU cannot filter a depth
// texture through a non-comparison sampler, so SAMPLER_LINEAR_CLAMP reads of
// the shadow atlases fail pipeline validation there. Gathering the 2x2
// footprint through the point sampler and blending it with the weights the
// filter would use gives the linear result on every backend.
float textureLod_linear_depth(texture2D p_tex, vec2 p_uv) {
	vec2 size = vec2(textureSize(sampler2D(p_tex, SAMPLER_NEAREST_CLAMP), 0));
	vec2 f = fract(p_uv * size - 0.5);
	// Components: x = (u0, v1), y = (u1, v1), z = (u1, v0), w = (u0, v0).
	vec4 g = textureGather(sampler2D(p_tex, SAMPLER_NEAREST_CLAMP), p_uv, 0);
	return mix(mix(g.w, g.z, f.x), mix(g.x, g.y, f.x), f.y);
}

// This annotation macro must be placed before any loops that rely on specialization constants as their upper bound.
// Drivers may choose to unroll these loops based on the possible range of the value that can be deduced from the
// spec constant, which can lead to their code generation taking a much longer time than desired.
#ifdef UBERSHADER
// Prefer to not unroll loops on the ubershader to reduce code size as much as possible.
#define SPEC_CONSTANT_LOOP_ANNOTATION [[dont_unroll]]
#else
// Don't make an explicit hint on specialized shaders.
#define SPEC_CONSTANT_LOOP_ANNOTATION
#endif

half D_GGX(half NoH, half roughness, hvec3 n, hvec3 h) {
	half a = NoH * roughness;
#ifdef EXPLICIT_FP16
	hvec3 NxH = cross(n, h);
	half k = roughness / (dot(NxH, NxH) + a * a);
#else
	float k = roughness / (1.0 - NoH * NoH + a * a);
#endif
	half d = k * k * half(1.0 / M_PI);
	return saturateHalf(d);
}

#ifdef LIGHT_TRANSMITTANCE_USED
// Where to read the shadow map for the light through a thin part (subsurface transmittance): the lookup moves inward
// along the normal by the light's transmittance bias, so that it lands on the object at its outline, and the depth
// compared is that of the receiver's own plane along the ray to that point (board task 1165; the shadow clipmap does
// the same in shadow_clipmap_level_thickness()). Taking the moved point's depth instead shortens every thickness by
// the bias, some 5 cm with a sun's cascades. p_ray is the direction the light travels through that point; all in one
// space where the surface is at p_vertex with the unit normal p_normal.
vec3 shadow_transmittance_point(vec3 p_vertex, vec3 p_normal, vec3 p_ray, float p_bias) {
	float c = dot(p_normal, p_ray);
	// Kept off zero where the surface is seen edge on by the light.
	c = (c < 0.0 ? -1.0 : 1.0) * max(abs(c), 0.1);
	return p_vertex - p_normal * p_bias + p_ray * (p_bias / c);
}

// How far the sun's light travelled through the part to reach p_vertex (view space, unit normal p_normal), read from
// the cascade that holds it. Forward+ and Forward Mobile both call this.
float directional_shadow_thickness(uint p_light, vec3 p_vertex, vec3 p_normal) {
	float depth_z = -p_vertex.z;
	mat4 shadow_matrix;
	float bias;
	float z_range;

	if (depth_z < directional_lights.data[p_light].shadow_split_offsets.x) {
		shadow_matrix = directional_lights.data[p_light].shadow_matrix1;
		bias = directional_lights.data[p_light].shadow_transmittance_bias.x;
		z_range = directional_lights.data[p_light].shadow_z_range.x;
	} else if (depth_z < directional_lights.data[p_light].shadow_split_offsets.y) {
		shadow_matrix = directional_lights.data[p_light].shadow_matrix2;
		bias = directional_lights.data[p_light].shadow_transmittance_bias.y;
		z_range = directional_lights.data[p_light].shadow_z_range.y;
	} else if (depth_z < directional_lights.data[p_light].shadow_split_offsets.z) {
		shadow_matrix = directional_lights.data[p_light].shadow_matrix3;
		bias = directional_lights.data[p_light].shadow_transmittance_bias.z;
		z_range = directional_lights.data[p_light].shadow_z_range.z;
	} else {
		shadow_matrix = directional_lights.data[p_light].shadow_matrix4;
		bias = directional_lights.data[p_light].shadow_transmittance_bias.w;
		z_range = directional_lights.data[p_light].shadow_z_range.w;
	}

	vec4 trans_coord = shadow_matrix * vec4(shadow_transmittance_point(p_vertex, p_normal, -directional_lights.data[p_light].direction, bias), 1.0);
	trans_coord /= trans_coord.w;

	float shadow_z = textureLod_linear_depth(directional_shadow_atlas, trans_coord.xy);

	return (trans_coord.z - shadow_z) * z_range;
}

#ifdef SSS_MODE_SKIN
hvec3 SSS_skin(half NdotL, half transmittance_depth, half transmittance_z, half transmittance_boost, hvec4 transmittance_color, hvec3 light_color) {
	half scale = half(8.25) / transmittance_depth;
	half d = scale * abs(transmittance_z);
	float dd = float(-d * d);
	hvec3 profile = hvec3(vec3(0.233, 0.455, 0.649) * exp(dd / 0.0064) +
			vec3(0.1, 0.336, 0.344) * exp(dd / 0.0484) +
			vec3(0.118, 0.198, 0.0) * exp(dd / 0.187) +
			vec3(0.113, 0.007, 0.007) * exp(dd / 0.567) +
			vec3(0.358, 0.004, 0.0) * exp(dd / 1.99) +
			vec3(0.078, 0.0, 0.0) * exp(dd / 7.41));

	return profile * transmittance_color.a * light_color * clamp(transmittance_boost - NdotL, half(0.0), half(1.0)) * half(1.0 / M_PI);
}
#else
hvec3 SSS(half NdotL, half transmittance_depth, half transmittance_z, half transmittance_boost, hvec4 transmittance_color, hvec3 light_color) {
	half scale = half(8.25) / transmittance_depth;
	half d = scale * abs(transmittance_z);
	half dd = -d * d;
	return exp(dd) * transmittance_color.rgb * transmittance_color.a * light_color * clamp(transmittance_boost - NdotL, half(0.0), half(1.0)) * half(1.0 / M_PI);
}
#endif
#endif

// From Earl Hammon, Jr. "PBR Diffuse Lighting for GGX+Smith Microsurfaces" https://www.gdcvault.com/play/1024478/PBR-Diffuse-Lighting-for-GGX
half V_GGX(half NdotL, half NdotV, half alpha) {
	half v = half(0.5) / mix(half(2.0) * NdotL * NdotV, NdotL + NdotV, alpha);
	return saturateHalf(v);
}

half D_GGX_anisotropic(half cos_theta_m, half alpha_x, half alpha_y, half cos_phi, half sin_phi) {
	half alpha2 = alpha_x * alpha_y;
	vec3 v = vec3(alpha_y * cos_phi, alpha_x * sin_phi, alpha2 * cos_theta_m);
	float v2 = dot(v, v);
	half w2 = half(float(alpha2) / v2);
	return alpha2 * w2 * w2 * half(1.0 / M_PI);
}

half V_GGX_anisotropic(half alpha_x, half alpha_y, half TdotV, half TdotL, half BdotV, half BdotL, half NdotV, half NdotL) {
	half Lambda_V = NdotL * length(hvec3(alpha_x * TdotV, alpha_y * BdotV, NdotV));
	half Lambda_L = NdotV * length(hvec3(alpha_x * TdotL, alpha_y * BdotL, NdotL));
	half v = half(0.5) / (Lambda_V + Lambda_L);
	return saturateHalf(v);
}

half SchlickFresnel(half u) {
	half m = half(1.0) - u;
	half m2 = m * m;
	return m2 * m2 * m; // pow(m,5)
}

hvec3 F0(half metallic, half specular, hvec3 albedo) {
	half dielectric = half(0.16) * specular * specular;
	// use albedo * metallic as colored specular reflectance at 0 angle for metallic materials;
	// see https://google.github.io/filament/Filament.md.html
	return mix(hvec3(dielectric), albedo, hvec3(metallic));
}

half V_Kelemen(half LdotH) {
	// Kelemen 2001, "A Microfacet Based Coupled Specular-Matte BRDF Model with Importance Sampling"
	return saturateHalf(half(0.25) / (LdotH * LdotH + half(1e-4)));
}

hvec3 f0_Clear_Coat_To_Surface(hvec3 f0) {
	// Approximation of iorTof0(f0ToIor(f0), 1.5)
	// This assumes that the clear coat layer has an IOR of 1.5
	// see https://github.com/google/filament/blob/837b2715a05f4656d4f524bce50d1b23ff8f84c9/shaders/src/surface_material.fs#L54-L62
	return clamp(f0 * (f0 * (half(0.941892) - half(0.263008) * f0) + half(0.346479)) - half(0.0285998), half(0.0), half(1.0));
}

#ifdef DIFFUSE_OREN_NAYAR
// EON, the energy preserving Oren-Nayar model: J. Portsmouth, P. Kutz and S. Hill, "EON: A Practical Energy-Preserving
// Rough Diffuse BRDF", Journal of Computer Graphics Techniques 14(1), 2025 (http://jcgt.org/published/0014/01/06/).
// Written from the paper's equations; r is the material's roughness.

// Directional albedo of the single scattering lobe at albedo 1 (equation 12), with G_F from the fit of equation 14.
// 0.2877934 is 1/2 - 2/(3 pi) of A_F = 1 / (1 + (1/2 - 2/(3 pi)) r) (equation 11).
half eon_single_albedo(half mu, half r) {
	half m = half(1.0) - mu;
	half g_over_pi = m * (half(0.0571085289) + m * (half(0.491881867) + m * (half(-0.332181442) + m * half(0.0714429953))));
	return (half(1.0) + r * g_over_pi) / (half(1.0) + half(0.2877934) * r);
}

// Its average over the view angle (equation 15): 0.0724882 is 2/3 - 28/(15 pi).
half eon_average_albedo(half r) {
	return (half(1.0) + half(0.0724882) * r) / (half(1.0) + half(0.2877934) * r);
}

// Albedo of the multiple scattering lobe (equations 18 and 19), divided by the surface's albedo, which the shader
// multiplies the diffuse light by at the end.
hvec3 eon_multiple_albedo(hvec3 albedo, half average) {
	hvec3 rho = clamp(albedo, hvec3(0.0), hvec3(1.0));
	return rho * average / (hvec3(1.0) - rho * (half(1.0) - average));
}

// What a uniform sky is reflected by, divided by the albedo: the two lobes' directional albedos (equations 12 and 20).
// For a white surface it is 1 at every angle.
hvec3 eon_ambient_albedo(hvec3 albedo, half ndotv, half r) {
	half single_albedo = eon_single_albedo(ndotv, r);
	return hvec3(single_albedo) + eon_multiple_albedo(albedo, eon_average_albedo(r)) * (half(1.0) - single_albedo);
}

// BRDF (equations 10, 11 and 19) times N.L, divided by the albedo.
hvec3 eon_brdf_NL(hvec3 albedo, half r, half ndotl, half ndotv, half ldotv) {
	half s = ldotv - ndotl * ndotv;
	half s_over_t = s > half(0.0) ? s / max(ndotl, ndotv) : s;
	half single_lobe = (half(1.0) + r * s_over_t) / (half(1.0) + half(0.2877934) * r);
	half average = eon_average_albedo(r);
	half missed = max(half(0.0), half(1.0) - eon_single_albedo(ndotl, r)) * max(half(0.0), half(1.0) - eon_single_albedo(ndotv, r));
	hvec3 multiple_lobe = eon_multiple_albedo(albedo, average) * (missed / max(half(1.0) - average, half(1e-4)));
	return (hvec3(single_lobe) + multiple_lobe) * (ndotl * half(1.0 / M_PI));
}
#endif // DIFFUSE_OREN_NAYAR

// Added to the GGX alpha of the next light_compute() call: an omni or spot light with a specular size (meters) seen from
// a distance widens its highlight to about that angular size, roughness widening as in Karis 2013 (alpha + size / 2d).
// GGX's own normalization lowers the peak as the lobe widens, so a near-mirror no longer shows a clipped point.
half light_specular_alpha_widen = half(0.0);

#ifdef SPECULAR_LOBES_USED
// SPECULAR_LOBES: two GGX lobes instead of one, at ROUGHNESS times x and times y, z being how much of the second.
hvec3 light_specular_lobes = hvec3(1.0, 1.0, 0.0);
#endif

// A light flickering on AC mains, seen by the row of a rolling shutter that exposes from p_time for p_exposure seconds:
// 1 + depth * cos(2 pi * pulse * t + phase) averaged over the exposure, as RendererLightStorage::light_flicker_factor().
float light_flicker_row(float p_pulse_frequency, float p_depth, float p_phase, float p_time, float p_exposure) {
	float omega = 6.28318530718 * p_pulse_frequency;
	float wave = p_exposure * omega < 1e-4
			? cos(omega * p_time + p_phase)
			: (sin(omega * (p_time + p_exposure) + p_phase) - sin(omega * p_time + p_phase)) / (omega * p_exposure);
	return max(0.0, 1.0 + p_depth * wave);
}

// The row's time: the frame's, shifted by where the row is read out (as the rolling shutter effect: (y / H - 0.5)).
float light_flicker_row_time(vec2 p_screen_uv) {
	return scene_data_block.data.flicker_timing.x + scene_data_block.data.flicker_timing.z * (p_screen_uv.y - 0.5);
}

#ifdef LIGHT_CLEARCOAT_LAYER_USED
// Clear coat as a layer over the base (task 1104): tint, thickness, and Fresnel on the way in and on the way out. After
// the coat of OpenPBR (Academy Software Foundation, "OpenPBR Surface" specification 1.1) and of Autodesk Standard
// Surface: Beer-Lambert along both refracted paths, the tint being what a round trip at normal incidence keeps at a
// thickness of 1. Total internal reflection under the coat is left out.
hvec3 cc_layer_absorption = hvec3(1.0); // tint ^ thickness.

// One over the cosine of the ray inside the coat (Snell's law, IOR 1.5).
half cc_layer_path(half mu) {
	return inversesqrt(half(1.0) - (half(1.0) - mu * mu) / half(2.25));
}

// What passes the coat's surface once (Schlick's Fresnel, F0 0.04).
half cc_layer_entry(half mu, half amount) {
	return half(1.0) - mix(half(0.04), half(1.0), SchlickFresnel(mu)) * amount;
}

// What the coat's colour leaves of light that crossed it along paths of this total length, in coat thicknesses times 2.
hvec3 cc_layer_tint(half paths, half amount) {
	return mix(hvec3(1.0), pow(cc_layer_absorption, hvec3(half(0.5) * paths)), amount);
}

// The mean of cc_layer_path() and of cc_layer_entry() for light from all around: 1.146, and 1 - 0.086 * amount (the
// hemisphere's cosine weighted averages).
#define CC_LAYER_DIFFUSE_PATH half(1.146)
#define CC_LAYER_DIFFUSE_ENTRY(m_amount) (half(1.0) - half(0.086) * (m_amount))
#endif // LIGHT_CLEARCOAT_LAYER_USED

#ifdef LIGHT_IRIDESCENCE_USED
// Thin film iridescence: the Fresnel term of glTF's KHR_materials_iridescence specification, which approximates L. Belcour and
// P. Barla, "A Practical Extension to Microfacet Theory for the Modeling of Varying Iridescence", 2017. The interference is
// integrated over the spectrum analytically and the result is in linear Rec. 709. Thickness is in nanometres.
vec3 iridescence_sensitivity(float opd, vec3 shift) {
	float phase = 2.0 * M_PI * opd * 1.0e-9;
	const vec3 val = vec3(5.4856e-13, 4.4201e-13, 5.2481e-13);
	const vec3 pos = vec3(1.6810e+06, 1.7953e+06, 2.2084e+06);
	const vec3 var = vec3(4.3278e+09, 9.3046e+09, 6.6121e+09);
	vec3 xyz = val * sqrt(2.0 * M_PI * var) * cos(pos * phase + shift) * exp(-phase * phase * var);
	xyz.x += 9.7470e-14 * sqrt(2.0 * M_PI * 4.5282e+09) * cos(2.2399e+06 * phase + shift.x) * exp(-4.5282e+09 * phase * phase);
	xyz /= 1.0685e-7;
	const mat3 xyz_to_rec709 = mat3(
			3.2404542, -0.9692660, 0.0556434,
			-1.5371385, 1.8760108, -0.2040259,
			-0.4985314, 0.0415560, 1.0572252);
	return xyz_to_rec709 * xyz;
}

// A film of the given index in air over a base that reflects base_f0 head on, seen at cos_theta.
vec3 iridescence_thin_film(float film_ior, float thickness, vec3 base_f0, float cos_theta) {
	float cos2_sq = 1.0 - (1.0 - cos_theta * cos_theta) / (film_ior * film_ior);
	if (cos2_sq < 0.0) {
		return vec3(1.0); // Total internal reflection.
	}
	float cos2 = sqrt(cos2_sq);

	float r0 = (film_ior - 1.0) / (film_ior + 1.0);
	float r12 = mix(r0 * r0, 1.0, pow(1.0 - cos_theta, 5.0));
	float t121 = 1.0 - r12;

	vec3 sqrt_f0 = sqrt(clamp(base_f0, vec3(0.0), vec3(0.999)) + 0.0001);
	vec3 base_ior = (1.0 + sqrt_f0) / (1.0 - sqrt_f0);
	vec3 r1 = (base_ior - film_ior) / (base_ior + film_ior);
	vec3 r23 = mix(r1 * r1, vec3(1.0), pow(1.0 - cos2, 5.0));

	// Base phases: pi where the ray meets a lower index, 0 elsewhere. Air is never denser than the film.
	vec3 phi = vec3(M_PI) + mix(vec3(0.0), vec3(M_PI), lessThan(base_ior, vec3(film_ior)));
	float opd = 2.0 * film_ior * thickness * cos2;

	vec3 r123_sq = clamp(r12 * r23, 1e-5, 0.9999);
	vec3 r123 = sqrt(r123_sq);
	vec3 rs = t121 * t121 * r23 / (1.0 - r123_sq);

	vec3 result = r12 + rs; // The term without interference.
	vec3 cm = rs - t121;
	for (int m = 1; m <= 2; m++) {
		cm *= r123;
		result += cm * 2.0 * iridescence_sensitivity(float(m) * opd, float(m) * phi);
	}
	return clamp(result, vec3(0.0), vec3(1.0));
}

// Set by iridescence_setup() before any light is computed. The film's Fresnel term is evaluated once, at the view angle, and
// stands for the Fresnel term of the direct lights and of everything reflected (sky, probes, screen space and traced).
hvec3 iridescence_fresnel = hvec3(0.0);
half iridescence_amount = half(0.0);

void iridescence_setup(float amount, float film_ior, float thickness, vec3 f0, float NdotV) {
	iridescence_amount = half(thickness > 0.0 ? clamp(amount, 0.0, 1.0) : 0.0);
	iridescence_fresnel = hvec3(iridescence_thin_film(max(film_ior, 1.0), thickness, f0, clamp(NdotV, 1e-4, 1.0)));
}

// The diffuse parts keep what the film does not reflect (the specification's rgb_mix()).
half iridescence_base_scale() {
	return half(1.0) - iridescence_amount * max(iridescence_fresnel.r, max(iridescence_fresnel.g, iridescence_fresnel.b));
}
#endif // LIGHT_IRIDESCENCE_USED

#ifdef LIGHT_SHEEN_USED
// The sheen lobe of glTF's KHR_materials_sheen specification: the "Charlie" distribution of A. Conty Estevez and C. Kulla,
// "Production Friendly Microfacet Sheen BRDF", 2017, with the visibility term of D. Neubelt and M. Pettineo, "Crafting a
// Next-Gen Material Pipeline for The Order: 1886", 2013 (the specification's cheaper option). Already multiplied by N.L.
float sheen_brdf_NL(float alpha, float NdotH, float NdotL, float NdotV) {
	float inv_alpha = 1.0 / alpha;
	float sin2h = max(1.0 - NdotH * NdotH, 1e-6);
	float D = (2.0 + inv_alpha) * pow(sin2h, 0.5 * inv_alpha) / (2.0 * M_PI);
	return D * NdotL / (4.0 * max(NdotL + NdotV - NdotL * NdotV, 1e-4));
}

// Directional albedo of that lobe at colour 1 (what it reflects of light from all around towards a view at cosine mu),
// r being SHEEN_ROUGHNESS. A fit to the numerical integral; webgpu_tests/furnace/sheen_albedo_fit.py checks it.
float sheen_directional_albedo(float mu, float r) {
	float x = 1.0 / r;
	float a = -1.78380783 + r * (-1.09741658 + r * (1.38023980 + r * -0.68191584)) + x * 0.04463719;
	float b = 3.77433203 + r * (-2.79205384 + r * 1.54103569) + x * (-0.46531075 + x * -0.02144501);
	float c = -0.86357606 + r * (0.80775946 + r * -0.67934890) + x * (-1.42364231 + x * -0.02311779);
	float d = -0.01040746 + r * (-0.31207890 + r * 0.15664922);
	float e = 0.16450760 + x * 0.33878529;
	// The last term is the margin that keeps the fit from reading below the integral.
	return exp(a + mu * (b + mu * (c + mu * e))) / (mu + abs(d) + 0.02) + 0.01;
}

// Set by sheen_setup() before any light is computed.
hvec3 sheen_reflectance = hvec3(0.0); // SHEEN * SHEEN_COLOR.
float sheen_alpha = 0.25;
half sheen_view_albedo = half(0.0); // The lobe's directional albedo for this view, at most 1.
float sheen_norm = 1.0; // Brings the lobe back to 1 where it would reflect more than it receives.
// What the lights and the sky or other ambient light give the sheen, and the coat above it lets through of the latter.
hvec3 sheen_light = hvec3(0.0);
hvec3 sheen_irradiance = hvec3(0.0);
half sheen_coat_attenuation = half(1.0);
// The clear coat's own reflections, which lie over the sheen and so are not dimmed by it.
hvec3 sheen_coat_light = hvec3(0.0);
hvec3 sheen_coat_ambient = hvec3(0.0);

void sheen_setup(half sheen, hvec3 sheen_color, half sheen_roughness, half NdotV) {
	sheen_reflectance = clamp(sheen_color * sheen, hvec3(0.0), hvec3(1.0));
	float r = clamp(float(sheen_roughness), 0.07, 1.0);
	sheen_alpha = r * r;
	float albedo = sheen_directional_albedo(clamp(float(NdotV), 1e-4, 1.0), r);
	sheen_norm = min(1.0, 1.0 / albedo);
	sheen_view_albedo = half(min(albedo, 1.0));
}

// Layers the sheen over the finished base: the base keeps what the sheen does not reflect (the specification's albedo
// scaling, by the view angle alone), and the sheen's own light is added. Ambient light reaches it as irradiance, which is
// close for a lobe this wide.
void sheen_layer(half ao, inout hvec3 diffuse_light, inout hvec3 ambient_light, inout hvec3 direct_specular_light, inout hvec3 indirect_specular_light) {
	half base = half(1.0) - max(sheen_reflectance.r, max(sheen_reflectance.g, sheen_reflectance.b)) * sheen_view_albedo;
	diffuse_light *= base;
	ambient_light = ambient_light * base + sheen_irradiance * sheen_reflectance * sheen_view_albedo * sheen_coat_attenuation;
	direct_specular_light = (direct_specular_light - sheen_coat_light * ao) * base + (sheen_light + sheen_coat_light) * ao;
	indirect_specular_light = (indirect_specular_light - sheen_coat_ambient) * base + sheen_coat_ambient;
}
#endif // LIGHT_SHEEN_USED

void light_compute(hvec3 N, hvec3 L, hvec3 V, half A, hvec3 light_color, bool is_directional, half attenuation, hvec3 f0, half roughness, half metallic, half specular_amount, hvec3 albedo, inout half alpha, vec2 screen_uv, hvec3 energy_compensation,
#ifdef LIGHT_BACKLIGHT_USED
		hvec3 backlight,
#endif
#ifdef LIGHT_TRANSMITTANCE_USED
		hvec4 transmittance_color,
		half transmittance_depth,
		half transmittance_boost,
		half transmittance_z,
#endif
#ifdef LIGHT_RIM_USED
		half rim, half rim_tint,
#endif
#ifdef LIGHT_CLEARCOAT_USED
		half clearcoat, half clearcoat_roughness, hvec3 vertex_normal,
#endif
#ifdef LIGHT_ANISOTROPY_USED
		hvec3 B, hvec3 T, half anisotropy,
#endif
		inout hvec3 diffuse_light, inout hvec3 specular_light) {
#if defined(LIGHT_CODE_USED)
	// Light is written by the user shader.
	mat4 inv_view_matrix = transpose(mat4(scene_data_block.data.inv_view_matrix[0],
			scene_data_block.data.inv_view_matrix[1],
			scene_data_block.data.inv_view_matrix[2],
			vec4(0.0, 0.0, 0.0, 1.0)));
	mat4 read_view_matrix = transpose(mat4(scene_data_block.data.view_matrix[0],
			scene_data_block.data.view_matrix[1],
			scene_data_block.data.view_matrix[2],
			vec4(0.0, 0.0, 0.0, 1.0)));

#ifdef USING_MOBILE_RENDERER
	uint instance_index = draw_call.instance_index;
#else
	uint instance_index = instance_index_interp;
#endif

	mat4 read_model_matrix = transpose(mat4(instances.data[instance_index].transform[0],
			instances.data[instance_index].transform[1],
			instances.data[instance_index].transform[2],
			vec4(0.0, 0.0, 0.0, 1.0)));

#undef projection_matrix
#define projection_matrix scene_data_block.data.projection_matrix
#undef inv_projection_matrix
#define inv_projection_matrix scene_data_block.data.inv_projection_matrix

	vec2 read_viewport_size = scene_data_block.data.viewport_size;

#ifdef LIGHT_BACKLIGHT_USED
	vec3 backlight_highp = vec3(backlight);
#endif
	float roughness_highp = float(roughness);
	float metallic_highp = float(metallic);
	vec3 albedo_highp = vec3(albedo);
	float alpha_highp = float(alpha);
	vec3 normal_highp = vec3(N);
	vec3 light_highp = vec3(L);
	vec3 view_highp = vec3(V);
	float specular_amount_highp = float(specular_amount);
	vec3 light_color_highp = vec3(light_color);
	float attenuation_highp = float(attenuation);
	vec3 diffuse_light_highp = vec3(diffuse_light);
	vec3 specular_light_highp = vec3(specular_light);
	float specular_alpha_widening = is_directional ? 0.0 : float(light_specular_alpha_widen);
	bool is_area = false;
	vec3 area_diffuse = vec3(1.0);
	vec3 area_specular = vec3(1.0);
	vec3 area_diffuse_tex_color = vec3(1.0);
	vec3 area_specular_tex_color = vec3(1.0);
	vec3 area_vector = vec3(0.0);
	vec3 area_color = vec3(1.0);

#CODE : LIGHT

	alpha = half(alpha_highp);
	diffuse_light = hvec3(diffuse_light_highp);
	specular_light = hvec3(specular_light_highp);
#else // !LIGHT_CODE_USED
	half NdotL = min(A + dot(N, L), half(1.0));
	half cNdotV = max(dot(N, V), half(1e-4));

#ifdef LIGHT_TRANSMITTANCE_USED
	{
#ifdef SSS_MODE_SKIN
		diffuse_light += SSS_skin(NdotL, transmittance_depth, transmittance_z, transmittance_boost, transmittance_color, light_color);
#else
		diffuse_light += SSS(NdotL, transmittance_depth, transmittance_z, transmittance_boost, transmittance_color, light_color);
#endif
	}
#endif //LIGHT_TRANSMITTANCE_USED

#if defined(LIGHT_RIM_USED)
	// Epsilon min to prevent pow(0, 0) singularity which results in undefined behavior.
	half rim_light = pow(max(half(1e-4), half(1.0) - cNdotV), max(half(0.0), (half(1.0) - roughness) * half(16.0)));
	diffuse_light += rim_light * rim * mix(hvec3(1.0), albedo, rim_tint) * light_color;
#endif

#ifdef LIGHT_CLEARCOAT_LAYER_USED
	hvec3 cc_attenuation = hvec3(1.0); // What the base gets and gives through the coat.
#else
	half cc_attenuation = half(1.0);
#endif

	// We skip checking on attenuation on directional lights to avoid a branch that is not as beneficial for directional lights as the other ones.
	if (is_directional || attenuation > HALF_FLT_MIN) {
		half cNdotL = max(NdotL, half(0.0));
#if defined(DIFFUSE_BURLEY) || defined(SPECULAR_SCHLICK_GGX) || defined(LIGHT_CLEARCOAT_USED) || defined(LIGHT_SHEEN_USED)
		hvec3 H = normalize(V + L);
		half cLdotH = clamp(A + dot(L, H), half(0.0), half(1.0));
#endif

#if defined(LIGHT_CLEARCOAT_USED)
		// Clearcoat ignores normal_map, use vertex normal instead
		half ccNdotL = clamp(A + dot(vertex_normal, L), half(0.0), half(1.0));
		half ccNdotH = clamp(A + dot(vertex_normal, H), half(0.0), half(1.0));
		half cLdotH5 = SchlickFresnel(cLdotH);

		half Dr = D_GGX(ccNdotH, half(mix(half(0.001), half(0.1), clearcoat_roughness)), vertex_normal, H);
		half Gr = V_Kelemen(cLdotH);
		half Fr = mix(half(0.04), half(1.0), cLdotH5) * clearcoat;
#ifdef LIGHT_CLEARCOAT_LAYER_USED
		{
			// The base's light goes in through the coat and comes out again. abs(): a backlight comes in from behind.
			half cc_in = clamp(abs(dot(vertex_normal, L)), half(1e-4), half(1.0));
			half cc_out = clamp(dot(vertex_normal, V), half(1e-4), half(1.0));
			cc_attenuation = cc_layer_entry(cc_in, clearcoat) * cc_layer_entry(cc_out, clearcoat) *
					cc_layer_tint(cc_layer_path(cc_in) + cc_layer_path(cc_out), clearcoat);
		}
#else
		cc_attenuation = half(1.0) - Fr;
#endif
		half clearcoat_specular_brdf_NL = Dr * Gr * Fr * ccNdotL;
		specular_light += clearcoat_specular_brdf_NL * light_color * attenuation * specular_amount;
#ifdef LIGHT_SHEEN_USED
		sheen_coat_light += clearcoat_specular_brdf_NL * light_color * attenuation * specular_amount;
#endif
#endif // LIGHT_CLEARCOAT_USED

#ifdef LIGHT_SHEEN_USED
		{
			float sheen_NdotH = clamp(float(A) + dot(vec3(N), vec3(H)), 0.0, 1.0);
			half sheen_brdf = half(sheen_brdf_NL(sheen_alpha, sheen_NdotH, float(cNdotL), float(cNdotV)) * sheen_norm);
			sheen_light += sheen_reflectance * sheen_brdf * light_color * attenuation * cc_attenuation * specular_amount;
		}
#endif // LIGHT_SHEEN_USED

		if (metallic < half(1.0)) {
#if defined(DIFFUSE_OREN_NAYAR)
			hvec3 diffuse_brdf_NL; // BRDF times N.L for calculating diffuse radiance, per channel
#else
			half diffuse_brdf_NL; // BRDF times N.L for calculating diffuse radiance
#endif

#if defined(DIFFUSE_LAMBERT_WRAP)
			// Energy conserving lambert wrap shader.
			// https://web.archive.org/web/20210228210901/http://blog.stevemcauley.com/2011/12/03/energy-conserving-wrapped-diffuse/
			half op_roughness = half(1.0) + roughness;
			diffuse_brdf_NL = max(half(0.0), (NdotL + roughness) / (op_roughness * op_roughness)) * half(1.0 / M_PI);
#elif defined(DIFFUSE_OREN_NAYAR)
			diffuse_brdf_NL = eon_brdf_NL(albedo, roughness, cNdotL, cNdotV, dot(L, V));
#elif defined(DIFFUSE_TOON)

			diffuse_brdf_NL = smoothstep(-roughness, max(roughness, half(0.01)), NdotL) * half(1.0 / M_PI);

#elif defined(DIFFUSE_BURLEY)
			{
				half FD90_minus_1 = half(2.0) * cLdotH * cLdotH * roughness - half(0.5);
				half FdV = half(1.0) + FD90_minus_1 * SchlickFresnel(cNdotV);
				half FdL = half(1.0) + FD90_minus_1 * SchlickFresnel(cNdotL);
				diffuse_brdf_NL = half(1.0 / M_PI) * FdV * FdL * cNdotL;
			}
#else
			// lambert
			diffuse_brdf_NL = cNdotL * half(1.0 / M_PI);
#endif

			diffuse_light += light_color * diffuse_brdf_NL * attenuation * cc_attenuation;

#if defined(LIGHT_BACKLIGHT_USED)
			diffuse_light += light_color * (hvec3(1.0 / M_PI) - diffuse_brdf_NL) * backlight * attenuation;
#endif
		}

		// Clamp roughness to avoid NaNs.
		roughness = clamp(roughness, ROUGHNESS_MIN, half(1.0));
#if defined(SPECULAR_SCHLICK_GGX)
		half cNdotH = clamp(A + dot(N, H), half(0.0), half(1.0));
#endif
		// Apply specular light.
#if defined(SPECULAR_TOON)
		hvec3 R = normalize(-reflect(L, N));
		half RdotV = dot(R, V);
		half mid = half(1.0) - roughness;
		mid *= mid;
		half intensity = smoothstep(mid - roughness * half(0.5), mid + roughness * half(0.5), RdotV) * mid;
		diffuse_light += light_color * intensity * attenuation * specular_amount; // write to diffuse_light, as in toon shading you generally want no reflection

#elif defined(SPECULAR_DISABLED)
		// Do nothing.

#elif defined(SPECULAR_SCHLICK_GGX)
		// shlick+ggx as default
		half alpha_ggx = min(roughness * roughness + light_specular_alpha_widen, half(1.0));
#if defined(LIGHT_ANISOTROPY_USED)
		half aspect = sqrt(half(1.0) - anisotropy * half(0.9));
		half ax = alpha_ggx / aspect;
		half ay = alpha_ggx * aspect;
		half XdotH = dot(T, H);
		half YdotH = dot(B, H);
		half D = D_GGX_anisotropic(cNdotH, ax, ay, XdotH, YdotH);
		half G = V_GGX_anisotropic(ax, ay, dot(T, V), dot(T, L), dot(B, V), dot(B, L), cNdotV, cNdotL);
#else // LIGHT_ANISOTROPY_USED
#ifdef SPECULAR_LOBES_USED
		hvec2 lobe_roughness = clamp(roughness * light_specular_lobes.xy, hvec2(0.02), hvec2(1.0));
		hvec2 lobe_alpha = min(lobe_roughness * lobe_roughness + hvec2(light_specular_alpha_widen), hvec2(1.0));
		half D = mix(D_GGX(cNdotH, lobe_alpha.x, N, H), D_GGX(cNdotH, lobe_alpha.y, N, H), light_specular_lobes.z);
		// One visibility term, at the mean roughness, is close enough for both.
		half mean_roughness = mix(lobe_roughness.x, lobe_roughness.y, light_specular_lobes.z);
		half G = V_GGX(cNdotL, cNdotV, mean_roughness * mean_roughness);
#else
		half D = D_GGX(cNdotH, alpha_ggx, N, H);
		half G = V_GGX(cNdotL, cNdotV, alpha_ggx);
#endif // SPECULAR_LOBES_USED
#endif // LIGHT_ANISOTROPY_USED
	   // F
#if !defined(LIGHT_CLEARCOAT_USED)
		half cLdotH5 = SchlickFresnel(cLdotH);
#endif
		// Calculate Fresnel using specular occlusion term from Filament:
		// https://google.github.io/filament/Filament.html#lighting/occlusion/specularocclusion
		half f90 = clamp(dot(f0, hvec3(50.0 * 0.33)), metallic, half(1.0));
		hvec3 F = f0 + (f90 - f0) * cLdotH5;
#ifdef LIGHT_IRIDESCENCE_USED
		F = mix(F, iridescence_fresnel, iridescence_amount);
#endif
		hvec3 specular_brdf_NL = energy_compensation * cNdotL * D * F * G;
		specular_light += specular_brdf_NL * light_color * attenuation * cc_attenuation * specular_amount;
#endif

#ifdef USE_SHADOW_TO_OPACITY
		alpha = min(alpha, clamp(half(1.0 - attenuation), half(0.0), half(1.0)));
#endif
	}
#endif // LIGHT_CODE_USED
}

#ifndef SHADOWS_DISABLED

// Interleaved Gradient Noise
// https://www.iryoku.com/next-generation-post-processing-in-call-of-duty-advanced-warfare
float quick_hash(vec2 pos) {
	const vec3 magic = vec3(0.06711056f, 0.00583715f, 52.9829189f);
	return fract(magic.z * fract(dot(pos, magic.xy)));
}

half sample_directional_pcf_shadow(texture2D shadow, vec2 shadow_pixel_size, vec4 coord, float taa_frame_count) {
	vec2 pos = coord.xy;
	float depth = coord.z;

	//if only one sample is taken, take it from the center
	if (sc_directional_soft_shadow_samples() == 0) {
		return half(textureProj(sampler2DShadow(shadow, shadow_sampler), vec4(pos, depth, 1.0)));
	}

	mat2 disk_rotation;
	{
		float r = quick_hash(gl_FragCoord.xy + vec2(taa_frame_count * 5.588238)) * 2.0 * M_PI;
		float sr = sin(r);
		float cr = cos(r);
		disk_rotation = mat2(vec2(cr, -sr), vec2(sr, cr));
	}

	float avg = 0.0;

	SPEC_CONSTANT_LOOP_ANNOTATION
	for (uint i = 0; i < sc_directional_soft_shadow_samples(); i++) {
		avg += textureProj(sampler2DShadow(shadow, shadow_sampler), vec4(pos + shadow_pixel_size * (disk_rotation * scene_data_block.data.directional_soft_shadow_kernel[i].xy), depth, 1.0));
	}

	return half(avg * (1.0 / float(sc_directional_soft_shadow_samples())));
}

half sample_pcf_shadow(texture2D shadow, vec2 shadow_pixel_size, vec3 coord, float taa_frame_count) {
	vec2 pos = coord.xy;
	float depth = coord.z;

	//if only one sample is taken, take it from the center
	if (sc_soft_shadow_samples() == 0) {
		return half(textureProj(sampler2DShadow(shadow, shadow_sampler), vec4(pos, depth, 1.0)));
	}

	mat2 disk_rotation;
	{
		float r = quick_hash(gl_FragCoord.xy + vec2(taa_frame_count * 5.588238)) * 2.0 * M_PI;
		float sr = sin(r);
		float cr = cos(r);
		disk_rotation = mat2(vec2(cr, -sr), vec2(sr, cr));
	}

	float avg = 0.0;

	SPEC_CONSTANT_LOOP_ANNOTATION
	for (uint i = 0; i < sc_soft_shadow_samples(); i++) {
		avg += textureProj(sampler2DShadow(shadow, shadow_sampler), vec4(pos + shadow_pixel_size * (disk_rotation * scene_data_block.data.soft_shadow_kernel[i].xy), depth, 1.0));
	}

	return half(avg * (1.0 / float(sc_soft_shadow_samples())));
}

half sample_omni_pcf_shadow(texture2D shadow, float blur_scale, vec2 coord, vec4 uv_rect, vec2 flip_offset, float depth, float taa_frame_count) {
	//if only one sample is taken, take it from the center
	if (sc_soft_shadow_samples() == 0) {
		vec2 pos = coord * 0.5 + 0.5;
		pos = uv_rect.xy + pos * uv_rect.zw;
		return half(textureProj(sampler2DShadow(shadow, shadow_sampler), vec4(pos, depth, 1.0)));
	}

	mat2 disk_rotation;
	{
		float r = quick_hash(gl_FragCoord.xy + vec2(taa_frame_count * 5.588238)) * 2.0 * M_PI;
		float sr = sin(r);
		float cr = cos(r);
		disk_rotation = mat2(vec2(cr, -sr), vec2(sr, cr));
	}

	float avg = 0.0;
	vec2 offset_scale = blur_scale * 2.0 * scene_data_block.data.shadow_atlas_pixel_size / uv_rect.zw;

	SPEC_CONSTANT_LOOP_ANNOTATION
	for (uint i = 0; i < sc_soft_shadow_samples(); i++) {
		vec2 offset = offset_scale * (disk_rotation * scene_data_block.data.soft_shadow_kernel[i].xy);
		vec2 sample_coord = coord + offset;

		float sample_coord_length_squared = dot(sample_coord, sample_coord);
		bool do_flip = sample_coord_length_squared > 1.0;

		if (do_flip) {
			float len = sqrt(sample_coord_length_squared);
			sample_coord = sample_coord * (2.0 / len - 1.0);
		}

		sample_coord = sample_coord * 0.5 + 0.5;
		sample_coord = uv_rect.xy + sample_coord * uv_rect.zw;

		if (do_flip) {
			sample_coord += flip_offset;
		}
		avg += textureProj(sampler2DShadow(shadow, shadow_sampler), vec4(sample_coord, depth, 1.0));
	}

	return half(avg * (1.0 / float(sc_soft_shadow_samples())));
}

// How the depth of the receiver's own plane changes per unit of the shadow map's uv, for a sun's orthographic map
// (receiver plane depth bias, Isidoro, "Shadow Mapping: GPU-based Tips and Techniques", GDC 2006). p_matrix takes view
// space to the map's uv and depth; p_normal is the surface's own, not the normal map's.
vec2 directional_receiver_gradient(mat4 p_matrix, vec3 p_normal, vec3 p_light_dir) {
	if (dot(p_normal, p_light_dir) < 0.1) {
		return vec2(0.0); // Nearer to edge on than that (or facing away), the plane says nothing.
	}
	vec3 tangent = normalize(cross(p_normal, abs(p_normal.y) < 0.99 ? vec3(0.0, 1.0, 0.0) : vec3(1.0, 0.0, 0.0)));
	vec3 a = (p_matrix * vec4(tangent, 0.0)).xyz;
	vec3 b = (p_matrix * vec4(cross(p_normal, tangent), 0.0)).xyz;
	float det = a.x * b.y - a.y * b.x;
	if (det == 0.0) {
		return vec2(0.0);
	}
	return vec2(a.z * b.y - a.y * b.z, a.x * b.z - a.z * b.x) / det;
}

// A ray's test against the map allows for what the caster's own surface changes across a texel, which the 2x2 texels
// around the point say: their spread, of those that are over the receiver (the ones that are not are past the caster's
// edge). Without it a sun low over a thin caster, a roof seen at a slant, leaks through: a tenth of the little way up to
// it is less than the depth changes from one texel to the next. Depths are reversed, more is nearer to the light; no
// reference ends below the receiver's own, which is what a sun without a size compares with.
float shadow_trace_reference(vec4 p_depths, float p_receiver, float p_ref) {
	float nearest = max(max(p_depths.x, p_depths.y), max(p_depths.z, p_depths.w));
	vec4 over = mix(vec4(nearest), p_depths, greaterThan(p_depths, vec4(p_receiver)));
	float spread = max(nearest - min(min(over.x, over.y), min(over.z, over.w)), 0.0);
	return max(p_ref - spread, p_receiver);
}

// Contact hardening (the sun has an angular size): the shadow map is traced as a height field towards points on the
// sun's disc. Seen from the light, a ray from the receiver towards one of them climbs one metre for every metre of t
// while it moves tan(size) * d metres sideways (d: the point on the unit disc), so it moves along the map very slowly.
// A sample of the map along that way that lies over the receiver gives a height h. If that surface is what the ray meets,
// it meets it at t = h, so the map is read once more exactly there, with an ordinary shadow comparison. This is the
// iteration of relief and parallax mapping (Policarpo, Oliveira and Comba, "Real-Time Relief Mapping on Arbitrary
// Polygonal Surfaces", I3D 2005; Premecz, "Iterative Parallax Mapping with Slope Information", CESCG 2006) applied to
// an area light: exact for a surface facing the sun, and close for a sloped one because the way along the map is so
// slow. Each ray keeps its own occluder distance, so the penumbra is not an average over several casters, as with the
// percentage-closer soft shadows (Fernando 2005) this replaces.
//
// The map's first surface is all there is to know: what lies behind it is not stored. A ray that passes under a floating
// caster is let through by the second read (nothing is there at its height); a caster thinner than the gaps between the
// samples' rays can be missed.
// Two traces, picked by the soft shadow filter quality: up to Soft Medium (the default is Soft Low) the cheaper one, and
// under Soft High and Soft Ultra the finer one, which takes a sample more a ray, sends a ray more before it gives up on
// a point with nothing over it, and in a shadow clipmap does not end its rays at the casters' height. The sample count
// is a specialization constant (16 and 32 for High and Ultra), so only the ubershader branches on it.
bool shadow_trace_finer() {
	return sc_directional_soft_shadow_samples() >= 16u;
}
#define SHADOW_TRACE_STEPS (shadow_trace_finer() ? 4 : 3) // Samples a ray.
#define SHADOW_TRACE_LEAST_RAYS (shadow_trace_finer() ? 4u : 3u) // Rays that have to find nothing for the way out.
#define SHADOW_TRACE_NEAREST 0.05 // Meters up the light where the first sample along a ray is.
#define SHADOW_TRACE_WIDEST 1.5 // The radius in meters a penumbra can grow to.

struct ShadowTrace {
	uint rays;
	float turn;
	float shift;
};

// With a temporal filter a few rays average out over frames; without one there have to be enough in this frame, and the
// pattern is the soft shadow filters' own: one disc of points, turned from pixel to pixel.
ShadowTrace shadow_trace_setup(uint p_quality_samples, float p_taa_frame_count) {
	bool temporal = any(notEqual(scene_data_block.data.taa_jitter, vec2(0.0)));
	ShadowTrace trace;
	trace.rays = temporal ? (p_quality_samples <= 4u ? 1u : (p_quality_samples <= 8u ? 2u : (p_quality_samples <= 16u ? 3u : 4u))) : clamp(p_quality_samples * 2u, 4u, 16u);
	vec2 seed = gl_FragCoord.xy + vec2(p_taa_frame_count * 5.588238);
	trace.turn = quick_hash(seed) * 2.0 * M_PI;
	trace.shift = temporal ? quick_hash(seed.yx + vec2(47.0, 17.0)) : 0.5;
	return trace;
}

// The point of the unit disc ray p_ray aims at. Golden ratio steps: any run of rays is spread over the disc.
vec2 shadow_trace_way(ShadowTrace p_trace, uint p_ray) {
	float angle = p_trace.turn + float(p_ray) * 2.399963;
	return vec2(cos(angle), sin(angle)) * sqrt(fract(p_trace.shift + float(p_ray) * 0.618034));
}

// How far up the light sample p_step of ray p_ray is, between SHADOW_TRACE_NEAREST and p_furthest, more of them near.
float shadow_trace_distance(ShadowTrace p_trace, uint p_ray, int p_step, float p_furthest) {
	float along = (float(p_step) + fract(p_trace.shift + float(p_ray) * 0.754878)) / float(SHADOW_TRACE_STEPS);
	return SHADOW_TRACE_NEAREST * pow(p_furthest / SHADOW_TRACE_NEAREST, along);
}

// One ray's test in a cascade, 0 or 1 from the texel under p_uv as the shadow sampler compares (nearest), with
// shadow_trace_reference() over the same fetch.
float shadow_trace_tap(texture2D p_shadow, vec2 p_uv, float p_receiver, float p_ref) {
	vec2 size = vec2(textureSize(sampler2D(p_shadow, SAMPLER_NEAREST_CLAMP), 0));
	vec2 second = step(vec2(0.5), fract(p_uv * size - 0.5));
	// Components: x = (u0, v1), y = (u1, v1), z = (u1, v0), w = (u0, v0).
	vec4 g = textureGather(sampler2D(p_shadow, SAMPLER_NEAREST_CLAMP), p_uv, 0);
	float depth = mix(mix(g.w, g.z, second.x), mix(g.x, g.y, second.x), second.y);
	return shadow_trace_reference(g, p_receiver, p_ref) > depth ? 1.0 : 0.0;
}

// The trace in a cascade. p_coord is the biased receiver in the map (uv and reversed depth), p_size the tangent of the
// sun's angular size (scaled by the light's shadow_blur), p_normal the surface's own.
half sample_directional_soft_shadow(texture2D shadow, mat4 p_matrix, vec3 p_coord, vec3 p_normal, vec3 p_light_dir, float p_size, float taa_frame_count) {
	vec3 side = normalize(cross(p_light_dir, abs(p_light_dir.y) < 0.99 ? vec3(0.0, 1.0, 0.0) : vec3(1.0, 0.0, 0.0)));
	// uv and depth per meter across the light (two axes) and towards it.
	vec2 across_x = (p_matrix * vec4(side, 0.0)).xy;
	vec2 across_y = (p_matrix * vec4(cross(p_light_dir, side), 0.0)).xy;
	float up = max((p_matrix * vec4(p_light_dir, 0.0)).z, 0.000001);
	vec2 gradient = directional_receiver_gradient(p_matrix, p_normal, p_light_dir);

	ShadowTrace trace = shadow_trace_setup(sc_directional_soft_shadow_samples(), taa_frame_count);
	// Nothing is nearer to the light than the near plane (casters beyond it are flattened onto it).
	float furthest = clamp(SHADOW_TRACE_WIDEST / p_size, 8.0, 200.0);
	furthest = max(min(furthest, (1.0 - p_coord.z) / up), SHADOW_TRACE_NEAREST * 2.0);

	// Straight up from the receiver: what touches it, shared by every ray.
	float above = textureLod_linear_depth(shadow, p_coord.xy) - p_coord.z;

	float lit = 0.0;
	bool seen = above > 0.0;
	SPEC_CONSTANT_LOOP_ANNOTATION
	for (uint i = 0u; i < trace.rays; i++) {
		if (i == SHADOW_TRACE_LEAST_RAYS && !seen) {
			return half(1.0); // The first rays found nothing over the receiver anywhere along their way.
		}
		vec2 way = shadow_trace_way(trace, i) * p_size;
		vec2 rate = across_x * way.x + across_y * way.y; // uv per meter up the ray.
		float ray = 1.0;
		float tried = 0.0; // The height last looked up, not to read the same again.
		SPEC_CONSTANT_LOOP_ANNOTATION
		for (int k = -1; k < SHADOW_TRACE_STEPS; k++) {
			float over = above;
			float plane = 0.0; // What of the depth over the receiver is the receiver's own plane, where it rises.
			if (k >= 0) {
				vec2 off = rate * shadow_trace_distance(trace, i, k, furthest);
				over = textureLod_linear_depth(shadow, p_coord.xy + off) - p_coord.z;
				plane = max(dot(gradient, off), 0.0);
			}
			if (over <= plane || abs(over - tried) <= 0.05 * over) {
				continue;
			}
			seen = true;
			tried = over;
			float t = over / up;
			// A tenth under, so that the depth's own steps still count; shadow_trace_tap() allows for the caster's slope.
			ray = min(ray, shadow_trace_tap(shadow, p_coord.xy + rate * t, p_coord.z, p_coord.z + over * 0.9));
			if (ray <= 0.0) {
				break;
			}
		}
		lit += ray;
	}
	return half(lit / float(trace.rays));
}

#endif // SHADOWS_DISABLED

half get_omni_attenuation(float distance, float inv_range, float decay) {
	float nd = distance * inv_range;
	nd *= nd;
	nd *= nd; // nd^4
	nd = max(1.0 - nd, 0.0);
	nd *= nd; // nd^2
	return half(nd * pow(max(distance, 0.0001), -decay));
}

// The screen space contact shadow of an omni, spot or area light, over its shadow map's shadow. Forward+ only.
#ifndef USING_MOBILE_RENDERER
half positional_contact_shadow(half p_shadow, uint p_sscs_index, half p_shadow_opacity, vec2 p_screen_uv) {
	if (p_sscs_index == 0xFFFFFFFFu || !bool(implementation_data.ss_effects_flags & SCREEN_SPACE_EFFECTS_FLAGS_USE_SSCS)) {
		return p_shadow;
	}
#ifdef USE_MULTIVIEW
	float layer = float(p_sscs_index * 2u + uint(ViewIndex));
#else
	float layer = float(p_sscs_index);
#endif
	half contact = half(textureLod(sampler2DArray(sscs_buffer, SAMPLER_LINEAR_CLAMP), vec3(p_screen_uv, layer), 0.0).r);
	return min(p_shadow, mix(half(1.0), contact, p_shadow_opacity));
}
#endif // !USING_MOBILE_RENDERER

// Receiver plane depth for the soft shadow samples of the paraboloid maps (Isidoro, "Shadow Mapping: GPU-based Tips
// and Techniques", GDC 2006): a sample off the centre ray sees the receiver itself at another distance, so comparing
// it with the centre's distance makes a surface that the light grazes shadow itself. The sample's ray is met with the
// receiver's plane (from the screen derivatives of the position, so normal maps do not tilt it). The distance is only
// ever moved towards the light, which is where self-shadowing comes from, so no sample sees more occluders than
// without it. There is no limit on how far: with a light just over a floor the plane falls away by many times the
// sample's offset, and a limit of ten times it brought the stripes back.
float receiver_plane_distance(vec3 p_plane, vec3 p_receiver, float p_distance, vec3 p_dir) {
	float facing = dot(p_plane, p_dir);
	float height = dot(p_plane, p_receiver);
	if (facing * height <= 0.0) {
		return p_distance; // The ray runs along the plane or away from it.
	}
	return min(height / facing, p_distance);
}

void light_process_omni(uint idx, vec3 vertex, hvec3 eye_vec, hvec3 normal, vec3 vertex_ddx, vec3 vertex_ddy, hvec3 f0, half roughness, half metallic, float taa_frame_count, hvec3 albedo, inout half alpha, vec2 screen_uv, hvec3 energy_compensation,
#ifdef LIGHT_BACKLIGHT_USED
		hvec3 backlight,
#endif
#ifdef LIGHT_TRANSMITTANCE_USED
		hvec4 transmittance_color,
		half transmittance_depth,
		half transmittance_boost,
#endif
#ifdef LIGHT_RIM_USED
		half rim, half rim_tint,
#endif
#ifdef LIGHT_CLEARCOAT_USED
		half clearcoat, half clearcoat_roughness, hvec3 vertex_normal,
#endif
#ifdef LIGHT_ANISOTROPY_USED
		hvec3 binormal, hvec3 tangent, half anisotropy,
#endif
		inout hvec3 diffuse_light, inout hvec3 specular_light) {

	// Omni light attenuation.
	vec3 light_rel_vec = omni_lights.data[idx].position - vertex;
	float light_length = length(light_rel_vec);
	half omni_attenuation = get_omni_attenuation(light_length, omni_lights.data[idx].inv_radius, omni_lights.data[idx].attenuation);

	// Compute size.
	half size = half(0.0);
	if (sc_use_light_soft_shadows() && omni_lights.data[idx].size > 0.0) {
		half t = half(omni_lights.data[idx].size / max(0.001, light_length));
		size = half(1.0) / sqrt(half(1.0) + t * t);
		size = max(half(1.0) - size, half(0.0));
	}

	half shadow = half(1.0);
#ifndef SHADOWS_DISABLED
#ifdef RT_POSITIONAL_SHADOWS
	bool rt_shadow = omni_lights.data[idx].rt_shadow_index != 0xFFFFFFFFu && bool(implementation_data.ss_effects_flags & SCREEN_SPACE_EFFECTS_FLAGS_USE_SSCS);
#else
	const bool rt_shadow = false;
#endif
	// Omni light shadow.
	if (omni_attenuation > HALF_FLT_MIN && omni_lights.data[idx].shadow_opacity > 0.001 && !rt_shadow) {
		// there is a shadowmap
		vec2 texel_size = scene_data_block.data.shadow_atlas_pixel_size;
		vec4 base_uv_rect = omni_lights.data[idx].atlas_rect;
		base_uv_rect.xy += texel_size;
		base_uv_rect.zw -= texel_size * 2.0;

		// Omni lights use direction.xy to store to store the offset between the two paraboloid regions
		vec2 flip_offset = omni_lights.data[idx].direction.xy;

		vec3 local_vert = (omni_lights.data[idx].shadow_matrix * vec4(vertex, 1.0)).xyz;

		float shadow_len = length(local_vert); //need to remember shadow len from here
		vec3 shadow_dir = normalize(local_vert);

		vec3 local_normal = normalize(mat3(omni_lights.data[idx].shadow_matrix) * vec3(normal));
		vec3 normal_bias = local_normal * omni_lights.data[idx].shadow_normal_bias * (1.0 - abs(dot(local_normal, shadow_dir)));

		if (sc_use_light_soft_shadows() && omni_lights.data[idx].soft_shadow_size > 0.0) {
			//soft shadow

			//find blocker

			float blocker_count = 0.0;
			float blocker_average = 0.0;

			mat2 disk_rotation;
			{
				float r = quick_hash(gl_FragCoord.xy + vec2(taa_frame_count * 5.588238)) * 2.0 * M_PI;
				float sr = sin(r);
				float cr = cos(r);
				disk_rotation = mat2(vec2(cr, -sr), vec2(sr, cr));
			}

			vec3 basis_normal = shadow_dir;
			vec3 v0 = abs(basis_normal.z) < 0.999 ? vec3(0.0, 0.0, 1.0) : vec3(0.0, 1.0, 0.0);
			vec3 tangent = normalize(cross(v0, basis_normal));
			vec3 bitangent = normalize(cross(tangent, basis_normal));
			float z_norm = 1.0 - shadow_len * omni_lights.data[idx].inv_radius;

			// The receiver's plane, in the shadow's space.
			vec3 receiver_plane = mat3(omni_lights.data[idx].shadow_matrix) * cross(vertex_ddx, vertex_ddy);

			tangent *= omni_lights.data[idx].soft_shadow_size * omni_lights.data[idx].soft_shadow_scale;
			bitangent *= omni_lights.data[idx].soft_shadow_size * omni_lights.data[idx].soft_shadow_scale;

			SPEC_CONSTANT_LOOP_ANNOTATION
			for (uint i = 0; i < sc_penumbra_shadow_samples(); i++) {
				vec2 disk = disk_rotation * scene_data_block.data.penumbra_shadow_kernel[i].xy;

				vec3 offset = tangent * disk.x + bitangent * disk.y;
				vec3 pos = normalize(local_vert + offset);
				float receiver = receiver_plane_distance(receiver_plane, local_vert, shadow_len, pos);
				// The bias the filter below has too: without it the receiver counts as its own blocker.
				float receiver_z = 1.0 - (receiver - omni_lights.data[idx].shadow_bias) * omni_lights.data[idx].inv_radius;

				vec4 uv_rect = base_uv_rect;

				if (pos.z >= 0.0) {
					uv_rect.xy += flip_offset;
				}

				pos.z = 1.0 + abs(pos.z);
				pos.xy /= pos.z;

				pos.xy = pos.xy * 0.5 + 0.5;
				pos.xy = uv_rect.xy + pos.xy * uv_rect.zw;

				float d = textureLod_linear_depth(shadow_atlas, pos.xy);
				if (d > receiver_z) {
					blocker_average += d;
					blocker_count += 1.0;
				}
			}

			if (blocker_count > 0.0) {
				//blockers found, do soft shadow
				blocker_average /= blocker_count;
				float penumbra = (-z_norm + blocker_average) / (1.0 - blocker_average);
				tangent *= penumbra;
				bitangent *= penumbra;

				shadow = half(0.0);

				SPEC_CONSTANT_LOOP_ANNOTATION
				for (uint i = 0; i < sc_penumbra_shadow_samples(); i++) {
					vec2 disk = disk_rotation * scene_data_block.data.penumbra_shadow_kernel[i].xy;
					vec3 offset = tangent * disk.x + bitangent * disk.y;
					vec3 pos = normalize(local_vert + offset);
					float receiver = receiver_plane_distance(receiver_plane, local_vert, shadow_len, pos);
					float receiver_z = 1.0 - (receiver - omni_lights.data[idx].shadow_bias) * omni_lights.data[idx].inv_radius;
					pos = normalize(pos + normal_bias);

					vec4 uv_rect = base_uv_rect;

					if (pos.z >= 0.0) {
						uv_rect.xy += flip_offset;
					}

					pos.z = 1.0 + abs(pos.z);
					pos.xy /= pos.z;

					pos.xy = pos.xy * 0.5 + 0.5;
					pos.xy = uv_rect.xy + pos.xy * uv_rect.zw;
					shadow += half(textureProj(sampler2DShadow(shadow_atlas, shadow_sampler), vec4(pos.xy, receiver_z, 1.0)));
				}

				shadow /= half(sc_penumbra_shadow_samples());
				shadow = mix(half(1.0), shadow, half(omni_lights.data[idx].shadow_opacity));

			} else {
				//no blockers found, so no shadow
				shadow = half(1.0);
			}
		} else {
			vec4 uv_rect = base_uv_rect;

			vec3 shadow_sample = normalize(shadow_dir + normal_bias);
			if (shadow_sample.z >= 0.0) {
				uv_rect.xy += flip_offset;
				flip_offset *= -1.0;
			}

			shadow_sample.z = 1.0 + abs(shadow_sample.z);
			vec2 pos = shadow_sample.xy / shadow_sample.z;
			float depth = shadow_len - omni_lights.data[idx].shadow_bias;
			depth *= omni_lights.data[idx].inv_radius;
			depth = 1.0 - depth;
			shadow = mix(half(1.0), sample_omni_pcf_shadow(shadow_atlas, omni_lights.data[idx].soft_shadow_scale / shadow_sample.z, pos, uv_rect, flip_offset, depth, taa_frame_count), half(omni_lights.data[idx].shadow_opacity));
		}
	}
#ifdef RT_POSITIONAL_SHADOWS
	if (rt_shadow && omni_attenuation > HALF_FLT_MIN && omni_lights.data[idx].shadow_opacity > 0.001) {
		// A ray traced shadow, in place of the shadow map's.
		half rt_value = half(textureLod(sampler2DArray(sscs_buffer, SAMPLER_LINEAR_CLAMP), vec3(screen_uv, float(omni_lights.data[idx].rt_shadow_index)), 0.0).r);
		shadow = mix(half(1.0), rt_value, half(omni_lights.data[idx].shadow_opacity));
	}
#endif
#ifndef USING_MOBILE_RENDERER
	if (sc_positional_contact_shadows() && omni_attenuation > HALF_FLT_MIN) {
		shadow = positional_contact_shadow(shadow, omni_lights.data[idx].sscs_index, half(omni_lights.data[idx].shadow_opacity), screen_uv);
	}
#endif
#endif

	vec3 color = omni_lights.data[idx].color;

#ifdef LIGHT_TRANSMITTANCE_USED
	half transmittance_z = transmittance_depth; //no transmittance by default
	transmittance_color.a *= omni_attenuation;
#ifndef SHADOWS_DISABLED
	if (omni_lights.data[idx].shadow_opacity > 0.001) {
		// Redo shadowmapping, but shrink the model a bit to avoid artifacts.
		vec2 texel_size = scene_data_block.data.shadow_atlas_pixel_size;
		vec4 uv_rect = omni_lights.data[idx].atlas_rect;
		uv_rect.xy += texel_size;
		uv_rect.zw -= texel_size * 2.0;

		// Omni lights use direction.xy to store to store the offset between the two paraboloid regions
		vec2 flip_offset = omni_lights.data[idx].direction.xy;

		// In the light's space, where it sits at the origin.
		vec3 trans_vertex = (omni_lights.data[idx].shadow_matrix * vec4(vertex, 1.0)).xyz;
		vec3 trans_normal = mat3(omni_lights.data[idx].shadow_matrix) * vec3(normal);
		vec3 local_vert = shadow_transmittance_point(trans_vertex, trans_normal, normalize(trans_vertex - trans_normal * omni_lights.data[idx].transmittance_bias), omni_lights.data[idx].transmittance_bias);

		float shadow_len = length(local_vert); //need to remember shadow len from here
		vec3 shadow_sample = normalize(local_vert);

		if (shadow_sample.z >= 0.0) {
			uv_rect.xy += flip_offset;
			flip_offset *= -1.0;
		}

		shadow_sample.z = 1.0 + abs(shadow_sample.z);
		vec2 pos = shadow_sample.xy / shadow_sample.z;
		float depth = shadow_len * omni_lights.data[idx].inv_radius;
		depth = 1.0 - depth;

		pos = pos * 0.5 + 0.5;
		pos = uv_rect.xy + pos * uv_rect.zw;
		float shadow_z = textureLod_linear_depth(shadow_atlas, pos);
		transmittance_z = half((depth - shadow_z) / omni_lights.data[idx].inv_radius);
	}
#endif // !SHADOWS_DISABLED
#endif // LIGHT_TRANSMITTANCE_USED

	if (sc_use_light_projector() && omni_lights.data[idx].projector_rect != vec4(0.0)) {
		vec3 local_v = (omni_lights.data[idx].shadow_matrix * vec4(vertex, 1.0)).xyz;
		local_v = normalize(local_v);

		vec4 atlas_rect = omni_lights.data[idx].projector_rect;

		if (local_v.z >= 0.0) {
			atlas_rect.y += atlas_rect.w;
		}

		local_v.z = 1.0 + abs(local_v.z);

		local_v.xy /= local_v.z;
		local_v.xy = local_v.xy * 0.5 + 0.5;
		vec2 proj_uv = local_v.xy * atlas_rect.zw;

		// Clamp the uv coordinates to prevent bleeding from neighboring decals.
		vec2 texel_size = 1.0 / vec2(textureSize(sampler2D(decal_atlas_srgb, light_projector_sampler), 0));
		proj_uv = clamp(proj_uv, texel_size * 0.5, atlas_rect.zw - texel_size * 0.5);

		if (sc_projector_use_mipmaps()) {
			vec2 proj_uv_ddx;
			vec2 proj_uv_ddy;
			{
				vec3 local_v_ddx = (omni_lights.data[idx].shadow_matrix * vec4(vertex + vertex_ddx, 1.0)).xyz;
				local_v_ddx = normalize(local_v_ddx);

				if (local_v_ddx.z >= 0.0) {
					local_v_ddx.z += 1.0;
				} else {
					local_v_ddx.z = 1.0 - local_v_ddx.z;
				}

				local_v_ddx.xy /= local_v_ddx.z;
				local_v_ddx.xy = local_v_ddx.xy * 0.5 + 0.5;

				proj_uv_ddx = local_v_ddx.xy * atlas_rect.zw - proj_uv;

				vec3 local_v_ddy = (omni_lights.data[idx].shadow_matrix * vec4(vertex + vertex_ddy, 1.0)).xyz;
				local_v_ddy = normalize(local_v_ddy);

				if (local_v_ddy.z >= 0.0) {
					local_v_ddy.z += 1.0;
				} else {
					local_v_ddy.z = 1.0 - local_v_ddy.z;
				}

				local_v_ddy.xy /= local_v_ddy.z;
				local_v_ddy.xy = local_v_ddy.xy * 0.5 + 0.5;

				proj_uv_ddy = local_v_ddy.xy * atlas_rect.zw - proj_uv;
			}

			vec4 proj = textureGrad(sampler2D(decal_atlas_srgb, light_projector_sampler), proj_uv + atlas_rect.xy, proj_uv_ddx, proj_uv_ddy);
			color *= proj.rgb * proj.a;
		} else {
			vec4 proj = textureLod(sampler2D(decal_atlas_srgb, light_projector_sampler), proj_uv + atlas_rect.xy, 0.0);
			color *= proj.rgb * proj.a;
		}
	}

	vec3 light_rel_vec_norm = light_rel_vec / light_length;
	// Assigned on both paths, so the value is never carried from one light to the next (Mali spends registers on that).
	light_specular_alpha_widen = half(0.0);
	if (sc_light_extras()) {
		light_specular_alpha_widen = half(omni_lights.data[idx].specular_size / (2.0 * max(light_length, 0.001)));
		if (omni_lights.data[idx].flicker_pulse_frequency > 0.0) {
			color *= light_flicker_row(omni_lights.data[idx].flicker_pulse_frequency, omni_lights.data[idx].flicker_depth, omni_lights.data[idx].flicker_phase, light_flicker_row_time(screen_uv), scene_data_block.data.flicker_timing.y);
		}
	}
	light_compute(normal, hvec3(light_rel_vec_norm), eye_vec, size, hvec3(color), false, omni_attenuation * shadow, f0, roughness, metallic, half(omni_lights.data[idx].specular_amount), albedo, alpha, screen_uv, energy_compensation,
#ifdef LIGHT_BACKLIGHT_USED
			backlight,
#endif
#ifdef LIGHT_TRANSMITTANCE_USED
			transmittance_color,
			transmittance_depth,
			transmittance_boost,
			transmittance_z,
#endif
#ifdef LIGHT_RIM_USED
			rim * omni_attenuation, rim_tint,
#endif
#ifdef LIGHT_CLEARCOAT_USED
			clearcoat, clearcoat_roughness, vertex_normal,
#endif
#ifdef LIGHT_ANISOTROPY_USED
			binormal, tangent, anisotropy,
#endif
			diffuse_light,
			specular_light);
}

vec2 normal_to_panorama(vec3 n) {
	n = normalize(n);
	vec2 panorama_coords = vec2(atan(n.x, n.z), acos(-n.y));

	if (panorama_coords.x < 0.0) {
		panorama_coords.x += M_PI * 2.0;
	}

	panorama_coords /= vec2(M_PI * 2.0, M_PI);
	return panorama_coords;
}

void light_process_spot(uint idx, vec3 vertex, hvec3 eye_vec, hvec3 normal, vec3 vertex_ddx, vec3 vertex_ddy, hvec3 f0, half roughness, half metallic, float taa_frame_count, hvec3 albedo, inout half alpha, vec2 screen_uv, hvec3 energy_compensation,
#ifdef LIGHT_BACKLIGHT_USED
		hvec3 backlight,
#endif
#ifdef LIGHT_TRANSMITTANCE_USED
		hvec4 transmittance_color,
		half transmittance_depth,
		half transmittance_boost,
#endif
#ifdef LIGHT_RIM_USED
		half rim, half rim_tint,
#endif
#ifdef LIGHT_CLEARCOAT_USED
		half clearcoat, half clearcoat_roughness, hvec3 vertex_normal,
#endif
#ifdef LIGHT_ANISOTROPY_USED
		hvec3 binormal, hvec3 tangent, half anisotropy,
#endif
		inout hvec3 diffuse_light,
		inout hvec3 specular_light) {

	// Spot light attenuation.
	vec3 light_rel_vec = spot_lights.data[idx].position - vertex;
	float light_length = length(light_rel_vec);
	hvec3 light_rel_vec_norm = hvec3(light_rel_vec / light_length);
	half spot_attenuation = get_omni_attenuation(light_length, spot_lights.data[idx].inv_radius, spot_lights.data[idx].attenuation);
	vec3 spot_dir = spot_lights.data[idx].direction;
	float cone_angle = spot_lights.data[idx].cone_angle;
	float scos = max(dot(-vec3(light_rel_vec_norm), spot_dir), cone_angle);

	// This conversion to a highp float is crucial to prevent light leaking due to precision errors.
	float spot_rim = max(1e-4, (1.0 - scos) / (1.0 - cone_angle));
	spot_attenuation *= half(1.0 - pow(spot_rim, spot_lights.data[idx].cone_attenuation));

	// Compute size.
	half size = half(0.0);
	if (sc_use_light_soft_shadows() && spot_lights.data[idx].size > 0.0) {
		half t = half(spot_lights.data[idx].size / max(0.001, light_length));
		size = half(1.0) / sqrt(half(1.0) + t * t);
		size = max(half(1.0) - size, half(0.0));
	}

	half shadow = half(1.0);
#ifndef SHADOWS_DISABLED
#ifdef RT_POSITIONAL_SHADOWS
	bool rt_shadow = spot_lights.data[idx].rt_shadow_index != 0xFFFFFFFFu && bool(implementation_data.ss_effects_flags & SCREEN_SPACE_EFFECTS_FLAGS_USE_SSCS);
#else
	const bool rt_shadow = false;
#endif
	// Spot light shadow.
	if (spot_attenuation > HALF_FLT_MIN && spot_lights.data[idx].shadow_opacity > 0.001 && !rt_shadow) {
		vec3 normal_bias = vec3(normal) * light_length * spot_lights.data[idx].shadow_normal_bias * (1.0 - abs(dot(normal, light_rel_vec_norm)));

		//there is a shadowmap
		vec4 v = vec4(vertex + normal_bias, 1.0);

		vec4 splane = (spot_lights.data[idx].shadow_matrix * v);
		splane.z += spot_lights.data[idx].shadow_bias;
		splane /= splane.w;

		if (sc_use_light_soft_shadows() && spot_lights.data[idx].soft_shadow_size > 0.0) {
			//soft shadow

			//find blocker
			float z_norm = dot(spot_dir, -light_rel_vec) * spot_lights.data[idx].inv_radius;

			vec2 shadow_uv = splane.xy * spot_lights.data[idx].atlas_rect.zw + spot_lights.data[idx].atlas_rect.xy;

			float blocker_count = 0.0;
			float blocker_average = 0.0;

			mat2 disk_rotation;
			{
				float r = quick_hash(gl_FragCoord.xy + vec2(taa_frame_count * 5.588238)) * 2.0 * M_PI;
				float sr = sin(r);
				float cr = cos(r);
				disk_rotation = mat2(vec2(cr, -sr), vec2(sr, cr));
			}

			float uv_size = spot_lights.data[idx].soft_shadow_size * z_norm * spot_lights.data[idx].soft_shadow_scale;
			vec2 clamp_max = spot_lights.data[idx].atlas_rect.xy + spot_lights.data[idx].atlas_rect.zw;

			SPEC_CONSTANT_LOOP_ANNOTATION
			for (uint i = 0; i < sc_penumbra_shadow_samples(); i++) {
				vec2 suv = shadow_uv + (disk_rotation * scene_data_block.data.penumbra_shadow_kernel[i].xy) * uv_size;
				suv = clamp(suv, spot_lights.data[idx].atlas_rect.xy, clamp_max);
				float d = textureLod_linear_depth(shadow_atlas, suv);
				if (d > splane.z) {
					blocker_average += d;
					blocker_count += 1.0;
				}
			}

			if (blocker_count > 0.0) {
				//blockers found, do soft shadow
				blocker_average /= blocker_count;
				float penumbra = (-z_norm + blocker_average) / (1.0 - blocker_average);
				uv_size *= penumbra;

				shadow = half(0.0);

				SPEC_CONSTANT_LOOP_ANNOTATION
				for (uint i = 0; i < sc_penumbra_shadow_samples(); i++) {
					vec2 suv = shadow_uv + (disk_rotation * scene_data_block.data.penumbra_shadow_kernel[i].xy) * uv_size;
					suv = clamp(suv, spot_lights.data[idx].atlas_rect.xy, clamp_max);
					shadow += half(textureProj(sampler2DShadow(shadow_atlas, shadow_sampler), vec4(suv, splane.z, 1.0)));
				}

				shadow /= half(sc_penumbra_shadow_samples());
				shadow = mix(half(1.0), shadow, half(spot_lights.data[idx].shadow_opacity));

			} else {
				//no blockers found, so no shadow
				shadow = half(1.0);
			}
		} else {
			//hard shadow
			vec3 shadow_uv = vec3(splane.xy * spot_lights.data[idx].atlas_rect.zw + spot_lights.data[idx].atlas_rect.xy, splane.z);
			shadow = mix(half(1.0), sample_pcf_shadow(shadow_atlas, spot_lights.data[idx].soft_shadow_scale * scene_data_block.data.shadow_atlas_pixel_size, shadow_uv, taa_frame_count), half(spot_lights.data[idx].shadow_opacity));
		}
	}
#ifdef RT_POSITIONAL_SHADOWS
	if (rt_shadow && spot_attenuation > HALF_FLT_MIN && spot_lights.data[idx].shadow_opacity > 0.001) {
		half rt_value = half(textureLod(sampler2DArray(sscs_buffer, SAMPLER_LINEAR_CLAMP), vec3(screen_uv, float(spot_lights.data[idx].rt_shadow_index)), 0.0).r);
		shadow = mix(half(1.0), rt_value, half(spot_lights.data[idx].shadow_opacity));
	}
#endif
#ifndef USING_MOBILE_RENDERER
	if (sc_positional_contact_shadows() && spot_attenuation > HALF_FLT_MIN) {
		shadow = positional_contact_shadow(shadow, spot_lights.data[idx].sscs_index, half(spot_lights.data[idx].shadow_opacity), screen_uv);
	}
#endif
#endif // SHADOWS_DISABLED

	vec3 color = spot_lights.data[idx].color;

#ifdef LIGHT_TRANSMITTANCE_USED
	half transmittance_z = transmittance_depth;
	transmittance_color.a *= spot_attenuation;
#ifndef SHADOWS_DISABLED
	if (spot_lights.data[idx].shadow_opacity > 0.001) {
		vec3 trans_ray = normalize(vertex - vec3(normal) * spot_lights.data[idx].transmittance_bias - spot_lights.data[idx].position);
		vec3 trans_vertex = shadow_transmittance_point(vertex, vec3(normal), trans_ray, spot_lights.data[idx].transmittance_bias);
		vec4 splane = (spot_lights.data[idx].shadow_matrix * vec4(trans_vertex, 1.0));
		splane /= splane.w;

		vec3 shadow_uv = vec3(splane.xy * spot_lights.data[idx].atlas_rect.zw + spot_lights.data[idx].atlas_rect.xy, splane.z);
		float shadow_z = textureLod_linear_depth(shadow_atlas, shadow_uv.xy);

		// Reversed depth: 1 at the near plane the shadow was drawn with (RendererSceneCull), 0 at the range.
		float z_far = 1.0 / spot_lights.data[idx].inv_radius;
		float z_near = min(0.025, z_far);
		shadow_z = z_near * z_far / (z_near + shadow_z * (z_far - z_near));

		//distance to light plane
		float z = dot(spot_dir, trans_vertex - spot_lights.data[idx].position);
		transmittance_z = half(z - shadow_z);
	}
#endif // !SHADOWS_DISABLED
#endif // LIGHT_TRANSMITTANCE_USED

	if (sc_use_light_projector() && spot_lights.data[idx].projector_rect != vec4(0.0)) {
		vec4 splane = (spot_lights.data[idx].shadow_matrix * vec4(vertex, 1.0));
		splane /= splane.w;

		vec2 proj_uv = splane.xy * spot_lights.data[idx].projector_rect.zw;

		if (sc_projector_use_mipmaps()) {
			//ensure we have proper mipmaps
			vec4 splane_ddx = (spot_lights.data[idx].shadow_matrix * vec4(vertex + vertex_ddx, 1.0));
			splane_ddx /= splane_ddx.w;
			vec2 proj_uv_ddx = splane_ddx.xy * spot_lights.data[idx].projector_rect.zw - proj_uv;

			vec4 splane_ddy = (spot_lights.data[idx].shadow_matrix * vec4(vertex + vertex_ddy, 1.0));
			splane_ddy /= splane_ddy.w;
			vec2 proj_uv_ddy = splane_ddy.xy * spot_lights.data[idx].projector_rect.zw - proj_uv;

			vec4 proj = textureGrad(sampler2D(decal_atlas_srgb, light_projector_sampler), proj_uv + spot_lights.data[idx].projector_rect.xy, proj_uv_ddx, proj_uv_ddy);
			color *= proj.rgb * proj.a;
		} else {
			vec4 proj = textureLod(sampler2D(decal_atlas_srgb, light_projector_sampler), proj_uv + spot_lights.data[idx].projector_rect.xy, 0.0);
			color *= proj.rgb * proj.a;
		}
	}

	// Assigned on both paths, so the value is never carried from one light to the next (Mali spends registers on that).
	light_specular_alpha_widen = half(0.0);
	if (sc_light_extras()) {
		light_specular_alpha_widen = half(spot_lights.data[idx].specular_size / (2.0 * max(light_length, 0.001)));
		if (spot_lights.data[idx].flicker_pulse_frequency > 0.0) {
			color *= light_flicker_row(spot_lights.data[idx].flicker_pulse_frequency, spot_lights.data[idx].flicker_depth, spot_lights.data[idx].flicker_phase, light_flicker_row_time(screen_uv), scene_data_block.data.flicker_timing.y);
		}
	}
	light_compute(normal, hvec3(light_rel_vec_norm), eye_vec, size, hvec3(color), false, spot_attenuation * shadow, f0, roughness, metallic, half(spot_lights.data[idx].specular_amount), albedo, alpha, screen_uv, energy_compensation,
#ifdef LIGHT_BACKLIGHT_USED
			backlight,
#endif
#ifdef LIGHT_TRANSMITTANCE_USED
			transmittance_color,
			transmittance_depth,
			transmittance_boost,
			transmittance_z,
#endif
#ifdef LIGHT_RIM_USED
			rim * spot_attenuation, rim_tint,
#endif
#ifdef LIGHT_CLEARCOAT_USED
			clearcoat, clearcoat_roughness, vertex_normal,
#endif
#ifdef LIGHT_ANISOTROPY_USED
			binormal, tangent, anisotropy,
#endif

			diffuse_light, specular_light);
}

// The mean of a value over the 2x2 pixels that are shaded together.
float quad_average(float p_value) {
	vec2 side = 0.5 - vec2(ivec2(gl_FragCoord.xy) & 1);
	p_value += dFdxFine(p_value) * side.x;
	return p_value + dFdyFine(p_value) * side.y;
}

// How many samples look for an area light's blockers: the count RendererSceneRenderRD made the kernel's zw for.
uint area_blocker_samples() {
	return sc_penumbra_shadow_samples() < 8 ? sc_penumbra_shadow_samples() : max(sc_penumbra_shadow_samples(), 12U);
}

// How far out a blocker still counts in an area light's search, in widths of its own penumbra.
#define AREA_BLOCKER_REACH 4.0

// implementation of area lights with Linearly Transformed Cosines (LTC): https://eheitzresearch.wordpress.com/415-2/
void light_process_area(uint idx, vec3 vertex, hvec3 eye_vec, hvec3 normal, vec3 vertex_ddx, vec3 vertex_ddy, hvec3 f0, half roughness, half metallic, float taa_frame_count, hvec3 albedo, inout half alpha, vec2 screen_uv, hvec3 energy_compensation,
#ifdef LIGHT_BACKLIGHT_USED
		hvec3 backlight,
#endif
#ifdef LIGHT_TRANSMITTANCE_USED
		hvec4 transmittance_color,
		half transmittance_depth,
		half transmittance_boost,
#endif
#ifdef LIGHT_RIM_USED
		half rim, half rim_tint,
#endif
#ifdef LIGHT_CLEARCOAT_USED
		half clearcoat, half clearcoat_roughness, hvec3 vertex_normal,
#endif
#ifdef LIGHT_ANISOTROPY_USED
		hvec3 binormal, hvec3 tangent, half anisotropy,
#endif
		inout hvec3 diffuse_light, inout hvec3 specular_light) {
	half EPSILON = half(1e-7);
	hvec3 area_width = hvec3(area_lights.data[idx].area_width);
	hvec3 area_height = hvec3(area_lights.data[idx].area_height);

	if (dot(area_width, area_width) < EPSILON || dot(area_height, area_height) < EPSILON) { // area is 0
		return;
	}

	if (dot(area_lights.data[idx].direction, vertex - area_lights.data[idx].position) <= 0) {
		return; // vertex is behind light
	}

	half a_len = length(area_width);
	half b_len = length(area_height);
	half a_half_len = a_len / half(2.0);
	half b_half_len = b_len / half(2.0);
	hvec3 light_center = hvec3(area_lights.data[idx].position);
	hvec3 light_to_vert = hvec3(vertex) - light_center;
	hvec3 area_a_dir = normalize(area_width);
	hvec3 area_b_dir = normalize(area_height);
	hvec3 area_direction = hvec3(area_lights.data[idx].direction);
	hvec3 pos_local_to_light = hvec3(dot(light_to_vert, area_a_dir), dot(light_to_vert, area_b_dir), dot(light_to_vert, -area_direction));

	hvec3 closest_point_local_to_light = hvec3(clamp(pos_local_to_light.x, -a_half_len, a_half_len), clamp(pos_local_to_light.y, -b_half_len, b_half_len), 0);
	half dist = saturateHalf(length(closest_point_local_to_light - pos_local_to_light));

	half light_length = max(half(0.0), dist);
	half light_attenuation_raw = saturateHalf(get_omni_attenuation(light_length, area_lights.data[idx].inv_radius, area_lights.data[idx].attenuation));
	half light_attenuation_ltc = saturateHalf(light_attenuation_raw * light_length * light_length); // solid angle already decreases by inverse square, so attenuation power is 2.0 by default -> subtract 2.0
	half shadow = half(1.0);

#ifndef SHADOWS_DISABLED
	// Area light shadow.
	if (light_attenuation_raw > HALF_FLT_MIN && area_lights.data[idx].shadow_opacity > 0.001) {
		// there is a shadowmap
		vec2 texel_size = scene_data_block.data.shadow_atlas_pixel_size;
		vec4 base_uv_rect = area_lights.data[idx].atlas_rect;
		base_uv_rect.xy += texel_size;
		base_uv_rect.zw -= texel_size * 2.0;

		vec3 local_vert = (area_lights.data[idx].shadow_matrix * vec4(vertex, 1.0)).xyz;

		float shadow_len = length(local_vert); //need to remember shadow len from here
		vec3 shadow_dir = normalize(local_vert);

		vec3 local_normal = normalize(mat3(area_lights.data[idx].shadow_matrix) * vec3(normal));
		vec3 normal_bias = local_normal * area_lights.data[idx].shadow_normal_bias * (1.0 - abs(dot(local_normal, shadow_dir)));

		float inv_center_range = area_lights.data[idx].cone_attenuation;

		if (sc_use_light_soft_shadows() && area_lights.data[idx].soft_shadow_size > 0.0) {
			//soft shadow

			//find blocker

			float blocker_count = 0.0;
			float blocker_average = 0.0;

			mat2 disk_rotation;
			{
				// A quarter turn between the four pixels of a quad, whose results are averaged below: together they sample
				// four times as densely.
				ivec2 pixel = ivec2(gl_FragCoord.xy);
				float r = (quick_hash(vec2(pixel >> 1) + vec2(taa_frame_count * 5.588238)) + 0.25 * float((pixel.x & 1) + 2 * (pixel.y & 1))) * 2.0 * M_PI;
				float sr = sin(r);
				float cr = cos(r);
				disk_rotation = mat2(vec2(cr, -sr), vec2(sr, cr));
			}

			vec3 basis_normal = shadow_dir;
			vec3 v0 = abs(basis_normal.z) < 0.999 ? vec3(0.0, 0.0, 1.0) : vec3(0.0, 1.0, 0.0);
			vec3 tangent = normalize(cross(v0, basis_normal));
			vec3 bitangent = normalize(cross(tangent, basis_normal));
			float z_norm = 1.0 - shadow_len * inv_center_range;

			// The receiver's plane, in the shadow's space.
			vec3 receiver_plane = mat3(area_lights.data[idx].shadow_matrix) * cross(vertex_ddx, vertex_ddy);

			tangent *= area_lights.data[idx].soft_shadow_size * area_lights.data[idx].soft_shadow_scale;
			bitangent *= area_lights.data[idx].soft_shadow_size * area_lights.data[idx].soft_shadow_scale;

			SPEC_CONSTANT_LOOP_ANNOTATION
			for (uint i = 0; i < area_blocker_samples(); i++) {
				// Much closer together towards the middle (zw): the disk is the light's size, and what is near the receiver
				// only matters in a small part of it, which evenly spread samples find in some pixels and miss in others.
				vec2 disk = disk_rotation * scene_data_block.data.penumbra_shadow_kernel[i].zw;

				vec3 offset = tangent * disk.x + bitangent * disk.y;
				vec3 pos = normalize(local_vert + offset);
				float receiver = receiver_plane_distance(receiver_plane, local_vert, shadow_len, pos);
				// The bias the filter below has too: without it the receiver counts as its own blocker.
				float receiver_z = 1.0 - (receiver - area_lights.data[idx].shadow_bias) * inv_center_range;

				vec4 uv_rect = base_uv_rect;

				pos.z = 1.0 + abs(pos.z);
				pos.xy /= pos.z;

				pos.xy = pos.xy * 0.5 + 0.5;
				pos.xy = uv_rect.xy + pos.xy * uv_rect.zw;

				float d = textureLod_linear_depth(shadow_atlas, pos.xy);
				if (d > receiver_z) {
					// How wide this blocker's penumbra is here. A blocker farther out than that hides nothing of the light from
					// this point. One a little outside still counts, so that every pixel finds the penumbra's outer edge.
					float blocker_penumbra = max(d - z_norm, 0.0) / max(1.0 - d, 0.0001);
					float weight = clamp(AREA_BLOCKER_REACH - length(disk) / max(blocker_penumbra, 0.0001), 0.0, 1.0);
					blocker_average += d * weight;
					blocker_count += weight;
				}
			}

			blocker_average = quad_average(blocker_average);
			blocker_count = quad_average(blocker_count);
			float disk_pixels = 0.0;

			if (blocker_count > 0.0001) {
				//blockers found, do soft shadow
				blocker_average /= blocker_count;
				float penumbra = (-z_norm + blocker_average) / (1.0 - blocker_average);
				disk_pixels = penumbra * length(tangent) / max(max(length(vertex_ddx), length(vertex_ddy)), 0.000001);
				tangent *= penumbra;
				bitangent *= penumbra;

				shadow = half(0.0);

				SPEC_CONSTANT_LOOP_ANNOTATION
				for (uint i = 0; i < sc_penumbra_shadow_samples(); i++) {
					vec2 disk = disk_rotation * scene_data_block.data.penumbra_shadow_kernel[i].xy;
					vec3 offset = tangent * disk.x + bitangent * disk.y;
					vec3 pos = normalize(local_vert + offset);
					float receiver = receiver_plane_distance(receiver_plane, local_vert, shadow_len, pos);
					float receiver_z = 1.0 - (receiver - area_lights.data[idx].shadow_bias) * inv_center_range;
					pos = normalize(pos + normal_bias);

					vec4 uv_rect = base_uv_rect;

					pos.z = 1.0 + abs(pos.z);
					pos.xy /= pos.z;

					pos.xy = pos.xy * 0.5 + 0.5;
					pos.xy = uv_rect.xy + pos.xy * uv_rect.zw;
					shadow += half(textureProj(sampler2DShadow(shadow_atlas, shadow_sampler), vec4(pos.xy, receiver_z, 1.0)));
				}

				shadow /= half(sc_penumbra_shadow_samples());
				shadow = mix(half(1.0), shadow, half(area_lights.data[idx].shadow_opacity));

			} else {
				//no blockers found, so no shadow
				shadow = half(1.0);
			}

			// Averaged only where the penumbra is wide on the screen, so that a sharp contact keeps its full resolution.
			shadow = half(mix(float(shadow), quad_average(float(shadow)), clamp(quad_average(disk_pixels) * 0.125 - 0.5, 0.0, 1.0)));
		} else {
			vec4 uv_rect = base_uv_rect;

			vec3 shadow_sample = normalize(shadow_dir + normal_bias);

			shadow_sample.z = 1.0 + abs(shadow_sample.z);
			vec2 pos = shadow_sample.xy / shadow_sample.z;
			float depth = shadow_len - area_lights.data[idx].shadow_bias;
			depth *= inv_center_range;
			depth = 1.0 - depth;
			shadow = mix(half(1.0), sample_omni_pcf_shadow(shadow_atlas, area_lights.data[idx].soft_shadow_scale / shadow_sample.z, pos, uv_rect, vec2(0), depth, taa_frame_count), half(area_lights.data[idx].shadow_opacity));
		}
	}
#endif
#if !defined(USING_MOBILE_RENDERER) && !defined(SHADOWS_DISABLED)
	if (sc_positional_contact_shadows() && light_attenuation_raw > HALF_FLT_MIN) {
		shadow = positional_contact_shadow(shadow, area_lights.data[idx].sscs_index, half(area_lights.data[idx].shadow_opacity), screen_uv);
	}
#endif
	light_attenuation_ltc = light_attenuation_ltc * shadow;
	half light_attenuation = light_attenuation_raw * shadow;
	hvec3 color = hvec3(area_lights.data[idx].color);
	float max_mipmap = area_lights.data[idx].cone_angle;

	vec3 points[4];
	hvec3 h_area_width = area_width / half(2.0);
	hvec3 h_area_height = area_height / half(2.0);
	points[0] = area_lights.data[idx].position - h_area_width - h_area_height - vertex;
	points[1] = area_lights.data[idx].position + h_area_width - h_area_height - vertex;
	points[2] = area_lights.data[idx].position + h_area_width + h_area_height - vertex;
	points[3] = area_lights.data[idx].position - h_area_width + h_area_height - vertex;

	float ltc_diffuse = 0.0;
	vec3 ltc_diffuse_tex_color = vec3(1.0);
	float ltc_specular = 0.0;
	vec3 ltc_specular_tex_color = vec3(1.0);
	vec2 ltc_fresnel = vec2(0.0);
	hvec3 fresnel_color = hvec3(0.0);
	ltc_evaluate(vec3(normal), vec3(eye_vec), mat3(1), points, area_lights.data[idx].projector_rect, max_mipmap, area_light_atlas, SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP, ltc_diffuse, ltc_diffuse_tex_color);

#if !defined(SPECULAR_DISABLED) || (defined(LIGHT_CODE_USED) && defined(AREA_LIGHT_CODE_USED))
	ltc_evaluate_specular(vec3(normal), vec3(eye_vec), roughness, points, area_lights.data[idx].projector_rect, max_mipmap, area_light_atlas, SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP, SAMPLER_LINEAR_CLAMP, ltc_lut1, ltc_lut2, ltc_specular, ltc_fresnel, ltc_specular_tex_color);
	half f90 = clamp(dot(f0, hvec3(50.0 * 0.33)), metallic, half(1.0));
	fresnel_color = f0 * max(half(ltc_fresnel.x), half(0.0)) + (f90 - f0) * max(half(ltc_fresnel.y), half(0.0));
#ifdef LIGHT_IRIDESCENCE_USED
	fresnel_color = mix(fresnel_color, iridescence_fresnel * max(half(ltc_fresnel.x), half(0.0)), iridescence_amount);
#endif
#endif

#if defined(LIGHT_CODE_USED) && defined(AREA_LIGHT_CODE_USED)
	// Light is written by the user shader.
	mat4 inv_view_matrix = transpose(mat4(scene_data_block.data.inv_view_matrix[0],
			scene_data_block.data.inv_view_matrix[1],
			scene_data_block.data.inv_view_matrix[2],
			vec4(0.0, 0.0, 0.0, 1.0)));
	mat4 read_view_matrix = transpose(mat4(scene_data_block.data.view_matrix[0],
			scene_data_block.data.view_matrix[1],
			scene_data_block.data.view_matrix[2],
			vec4(0.0, 0.0, 0.0, 1.0)));

#ifdef USING_MOBILE_RENDERER
	uint instance_index = draw_call.instance_index;
#else
	uint instance_index = instance_index_interp;
#endif

	mat4 read_model_matrix = transpose(mat4(instances.data[instance_index].transform[0],
			instances.data[instance_index].transform[1],
			instances.data[instance_index].transform[2],
			vec4(0.0, 0.0, 0.0, 1.0)));

#undef projection_matrix
#define projection_matrix scene_data_block.data.projection_matrix
#undef inv_projection_matrix
#define inv_projection_matrix scene_data_block.data.inv_projection_matrix

	vec2 read_viewport_size = scene_data_block.data.viewport_size;

#ifdef LIGHT_BACKLIGHT_USED
	vec3 backlight_highp = vec3(backlight);
#endif
	float roughness_highp = float(roughness);
	float metallic_highp = float(metallic);
	vec3 albedo_highp = vec3(albedo);
	float alpha_highp = float(alpha);
	vec3 normal_highp = vec3(normal);
	vec3 light_highp = (light_center - vertex) / light_length;
	vec3 view_highp = vec3(eye_vec);
	float specular_amount_highp = float(area_lights.data[idx].specular_amount);
	vec3 light_color_highp = vec3(color);
	float attenuation_highp = float(light_attenuation_ltc);
	vec3 diffuse_light_highp = vec3(diffuse_light);
	vec3 specular_light_highp = vec3(specular_light);
	bool is_directional = false;
	float specular_alpha_widening = 0.0;
	bool is_area = true;
	vec3 area_diffuse = ltc_diffuse * ltc_diffuse_tex_color;
	vec3 area_specular = ltc_specular * vec3(fresnel_color) * ltc_specular_tex_color;
	// The rectangle's vector irradiance over the whole sphere, which the normal does not clip (a fiber is lit from
	// behind too): Lambert's formula with Hill's edge integral, as in ltc_evaluate(). The compiler drops it when
	// the shader does not read it.
	vec3 area_n0 = normalize(points[0]);
	vec3 area_n1 = normalize(points[1]);
	vec3 area_n2 = normalize(points[2]);
	vec3 area_n3 = normalize(points[3]);
	vec3 area_vector = (integrate_edge_hill(area_n0, area_n1) + integrate_edge_hill(area_n1, area_n2) + integrate_edge_hill(area_n2, area_n3) + integrate_edge_hill(area_n3, area_n0)) / (2.0 * M_PI);
	area_vector *= dot(area_vector, light_highp) < 0.0 ? -1.0 : 1.0;
	area_vector *= min(1.0, 1.0 / max(length(area_vector), 1e-6));
	vec3 area_color = area_lights.data[idx].projector_rect != vec4(0.0) ? fetch_ltc_filtered_texture_with_form_factor(area_lights.data[idx].projector_rect, points, max_mipmap, area_light_atlas, SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP) : vec3(1.0);

#CODE : LIGHT

	alpha = half(alpha_highp);
	diffuse_light = hvec3(diffuse_light_highp);
	specular_light = hvec3(specular_light_highp);

#else
	half specular_amount = half(area_lights.data[idx].specular_amount);
	half area = a_len * b_len;
#ifdef LIGHT_CLEARCOAT_LAYER_USED
	hvec3 cc_attenuation = hvec3(1.0); // What the base gets and gives through the coat.
#else
	half cc_attenuation = half(1.0);
#endif

#if defined(LIGHT_TRANSMITTANCE_USED) || defined(LIGHT_BACKLIGHT_USED) || defined(LIGHT_RIM_USED) || defined(DIFFUSE_TOON)
	hvec3 isotropic_light_color = hvec3(1.0); // independent of normal
	if (area_lights.data[idx].projector_rect != vec4(0.0)) {
		half lod = dist / sqrt(area);
		lod = log(half(2048.0) * lod) / log(half(3.0));

		hvec2 uv = (closest_point_local_to_light.xy + hvec2(a_half_len, b_half_len)) / hvec2(a_len, b_len);
		isotropic_light_color = hvec3(fetch_ltc_lod(vec2(hvec2(1.0) - uv), area_lights.data[idx].projector_rect, float(lod), max_mipmap, area_light_atlas, SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP));
	}
#endif
#ifdef LIGHT_TRANSMITTANCE_USED
	{
		half transmittance_z = transmittance_depth;
		transmittance_color.a *= light_attenuation_raw; // not including shadows or ltc falloff
#ifndef SHADOWS_DISABLED
		if (area_lights.data[idx].shadow_opacity > 0.001) {
			// Redo shadowmapping, but shrink the model a bit to avoid artifacts.
			vec2 texel_size = scene_data_block.data.shadow_atlas_pixel_size;
			vec4 uv_rect = area_lights.data[idx].atlas_rect;
			uv_rect.xy += texel_size;
			uv_rect.zw -= texel_size * 2.0;
			vec3 trans_vertex = (area_lights.data[idx].shadow_matrix * vec4(vertex, 1.0)).xyz;
			vec3 trans_normal = mat3(area_lights.data[idx].shadow_matrix) * vec3(normal);
			vec3 local_vert = shadow_transmittance_point(trans_vertex, trans_normal, normalize(trans_vertex - trans_normal * area_lights.data[idx].transmittance_bias), area_lights.data[idx].transmittance_bias);

			float shadow_len = length(local_vert); //need to remember shadow len from here
			vec3 shadow_sample = normalize(local_vert);

			shadow_sample.z = 1.0 + abs(shadow_sample.z);
			vec2 pos = shadow_sample.xy / shadow_sample.z;
			float inv_center_range = area_lights.data[idx].cone_attenuation;
			float depth = shadow_len * inv_center_range;
			depth = 1.0 - depth;

			pos = pos * 0.5 + 0.5;
			pos = uv_rect.xy + pos * uv_rect.zw;
			float shadow_z = textureLod_linear_depth(shadow_atlas, pos);
			transmittance_z = half((depth - shadow_z) / inv_center_range);
		}
#endif
		// The facing term is that of the direction the light comes from, -1 from straight behind, as the other lights'
		// NdotL. ltc_diffuse is clipped at the surface's horizon, so it is 0 there and never negative, and nothing came
		// through without a transmittance boost. The direction is the rectangle's vector irradiance over the whole
		// sphere (Lambert's formula with Hill's edge integral, as in ltc_evaluate()), turned towards the light.
		vec3 trans_n0 = normalize(points[0]);
		vec3 trans_n1 = normalize(points[1]);
		vec3 trans_n2 = normalize(points[2]);
		vec3 trans_n3 = normalize(points[3]);
		vec3 trans_to_light = integrate_edge_hill(trans_n0, trans_n1) + integrate_edge_hill(trans_n1, trans_n2) + integrate_edge_hill(trans_n2, trans_n3) + integrate_edge_hill(trans_n3, trans_n0);
		trans_to_light *= dot(trans_to_light, points[0] + points[2]) < 0.0 ? -1.0 : 1.0;
		half trans_NdotL = half(dot(vec3(normal), trans_to_light / max(length(trans_to_light), 1e-6)));
		// transmission can't use ltc_diffuse_tex_color, because for backface pixels texture would have to be sampled for opposite normal direction.
#ifdef SSS_MODE_SKIN
		diffuse_light += SSS_skin(trans_NdotL, transmittance_depth, transmittance_z, transmittance_boost, transmittance_color, color * isotropic_light_color * area);
#else
		diffuse_light += SSS(trans_NdotL, transmittance_depth, transmittance_z, transmittance_boost, transmittance_color, color * isotropic_light_color * area);
#endif
	}
#endif //LIGHT_TRANSMITTANCE_USED

#if defined(LIGHT_BACKLIGHT_USED) || defined(LIGHT_RIM_USED) || defined(DIFFUSE_TOON) || defined(SPECULAR_TOON)
	float solid_angle = quad_solid_angle(points);
#endif

#if defined(LIGHT_CLEARCOAT_USED)
	vec3 cc_specular_tex_color = vec3(1.0);
	float cc_specular_ltc = 0.0;
	vec2 cc_fresnel;
	ltc_evaluate_specular(vec3(vertex_normal), vec3(eye_vec), sqrt(mix(0.001, 0.1, float(clearcoat_roughness))), points, area_lights.data[idx].projector_rect, max_mipmap, area_light_atlas, SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP, SAMPLER_LINEAR_CLAMP, ltc_lut1, ltc_lut2, cc_specular_ltc, cc_fresnel, cc_specular_tex_color);
	half Fr = (half(0.04) * max(half(cc_fresnel.x), half(0.0)) + half(1.0 - 0.04) * max(half(cc_fresnel.y), half(0.0))) * clearcoat;
#ifdef LIGHT_CLEARCOAT_LAYER_USED
	{
		// No path per direction for an area: the way out is the view's, the way in that of light from all around.
		half cc_out = clamp(dot(vertex_normal, eye_vec), half(1e-4), half(1.0));
		cc_attenuation = cc_layer_entry(cc_out, clearcoat) * CC_LAYER_DIFFUSE_ENTRY(clearcoat) *
				cc_layer_tint(cc_layer_path(cc_out) + CC_LAYER_DIFFUSE_PATH, clearcoat);
	}
#else
	cc_attenuation = half(1.0) - Fr;
#endif
	specular_light += half(cc_specular_ltc) * hvec3(cc_specular_tex_color) * Fr * color * light_attenuation_ltc * specular_amount;
#ifdef LIGHT_SHEEN_USED
	sheen_coat_light += half(cc_specular_ltc) * hvec3(cc_specular_tex_color) * Fr * color * light_attenuation_ltc * specular_amount;
#endif
#endif // LIGHT_CLEARCOAT_USED

#ifdef LIGHT_SHEEN_USED
	// No transformed cosine table for this lobe: the area's irradiance, as for ambient light.
	sheen_light += sheen_reflectance * sheen_view_albedo * half(ltc_diffuse) * hvec3(ltc_diffuse_tex_color) * color * light_attenuation_ltc * cc_attenuation * specular_amount;
#endif // LIGHT_SHEEN_USED

	if (metallic < half(1.0)) {
#if defined(DIFFUSE_TOON)
		float backface_ltc_diffuse = 0.0;
		vec3 backface_ltc_tex_color_discard = vec3(1.0);
		ltc_evaluate(vec3(-normal), vec3(eye_vec), mat3(1), points, vec4(0.0), max_mipmap, area_light_atlas, SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP, backface_ltc_diffuse, backface_ltc_tex_color_discard);
		half NdotL = half((ltc_diffuse - backface_ltc_diffuse) / (max(solid_angle, 0.001) / M_PI));
		half diffuse_brdf_NL = smoothstep(-roughness, max(roughness, half(0.01)), NdotL) * half(1.0 / M_PI);
		diffuse_light += diffuse_brdf_NL * isotropic_light_color * color * area * light_attenuation * cc_attenuation;
#else
#ifdef DIFFUSE_OREN_NAYAR
		// An area light's integral is Lambert's: scaled by what the model reflects of light from all around.
		diffuse_light += half(ltc_diffuse) * hvec3(ltc_diffuse_tex_color) * color * light_attenuation_ltc * cc_attenuation * eon_ambient_albedo(albedo, max(dot(normal, eye_vec), half(1e-4)), roughness);
#else
		diffuse_light += half(ltc_diffuse) * hvec3(ltc_diffuse_tex_color) * color * light_attenuation_ltc * cc_attenuation;
#endif // DIFFUSE_OREN_NAYAR
#endif // DIFFUSE_TOON

#if defined(LIGHT_BACKLIGHT_USED)
		// backlight can't use ltc_diffuse_tex_color, because for backface pixels texture would have to sampled for opposite normal direction.
		diffuse_light += color * max(half(solid_angle / M_PI) - half(ltc_diffuse), half(0.0)) * backlight * isotropic_light_color * light_attenuation_ltc;
#endif
	}

#if defined(LIGHT_RIM_USED) // same as for point lights
	half cNdotV = max(dot(normal, eye_vec), half(1e-4));
	half rim_light = pow(max(half(1e-4), half(1.0) - cNdotV), max(half(0.0), (half(1.0) - roughness) * half(16.0)));
	diffuse_light += rim_light * rim * mix(hvec3(1.0), albedo, rim_tint) * isotropic_light_color * color * half(solid_angle) * light_attenuation_ltc;
#endif

#if defined(SPECULAR_TOON)
	// If ltc_specular turns out to be not similar enough to RdotV, since its based on GGX, toon shading would need its own lookup-table.
	half mid = half(1.0) - roughness;
	mid *= mid;

	half RdotV = half(ltc_specular / (max(solid_angle, 0.001) / (M_PI)));
	half intensity = smoothstep(mid - roughness * half(0.5), mid + roughness * half(0.5), RdotV) * mid; // should we use specular tex color here?? or diffuse? or white?
	diffuse_light += intensity * hvec3(ltc_specular_tex_color) * color * area * light_attenuation * specular_amount; // write to diffuse_light, as in toon shading you generally want no reflection
#elif defined(SPECULAR_DISABLED)
	// do nothing
#else
	hvec3 spec = half(ltc_specular) * hvec3(ltc_specular_tex_color) * color * fresnel_color;
	specular_light += spec * specular_amount * light_attenuation_ltc * cc_attenuation;
#endif // SPECULAR_TOON

#endif // LIGHT_CODE_USED
}

void reflection_process(uint ref_index, vec3 vertex, hvec3 ref_vec, hvec3 normal, half roughness, hvec3 ambient_light,
#ifdef LIGHT_CLEARCOAT_USED
		hvec3 cc_ref_vec, half cc_roughness, inout hvec4 cc_reflection_accum,
#endif
		inout hvec4 ambient_accum, inout hvec4 reflection_accum) {
	vec3 box_extents = reflections.data[ref_index].box_extents;
	vec3 local_pos = (reflections.data[ref_index].local_matrix * vec4(vertex, 1.0)).xyz;

	if (any(greaterThan(abs(local_pos), box_extents))) { //out of the reflection box
		return;
	}

	half blend = half(1.0);
	if (reflections.data[ref_index].blend_distance != 0.0) {
		vec3 axis_blend_distance = min(vec3(reflections.data[ref_index].blend_distance), box_extents);
		vec3 blend_axes_highp = abs(local_pos) - box_extents + axis_blend_distance;
		hvec3 blend_axes = hvec3(blend_axes_highp / axis_blend_distance);
		blend_axes = clamp(half(1.0) - blend_axes, hvec3(0.0), hvec3(1.0));
		blend = pow(blend_axes.x * blend_axes.y * blend_axes.z, half(2.0));
	}

	vec2 border_size = scene_data_block.data.reflection_atlas_border_size;
	if (reflections.data[ref_index].intensity > 0.0 && reflection_accum.a < half(1.0)) { // compute reflection

		vec3 local_ref_vec = (reflections.data[ref_index].local_matrix * vec4(ref_vec, 0.0)).xyz;

		if (reflections.data[ref_index].box_project) { //box project

			vec3 nrdir = normalize(local_ref_vec);
			vec3 rbmax = (box_extents - local_pos) / nrdir;
			vec3 rbmin = (-box_extents - local_pos) / nrdir;

			vec3 rbminmax = mix(rbmin, rbmax, greaterThan(nrdir, vec3(0.0, 0.0, 0.0)));

			float fa = min(min(rbminmax.x, rbminmax.y), rbminmax.z);
			vec3 posonbox = local_pos + nrdir * fa;
			local_ref_vec = posonbox - reflections.data[ref_index].box_offset;
		}

		hvec4 reflection;
		half reflection_blend = max(half(0.0), blend - reflection_accum.a);

		float roughness_lod = sqrt(roughness) * MAX_ROUGHNESS_LOD;
		vec2 reflection_uv = vec3_to_oct_with_border(local_ref_vec, border_size);
		reflection.rgb = hvec3(textureLod(sampler2DArray(reflection_atlas, DEFAULT_SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP), vec3(reflection_uv, reflections.data[ref_index].index), roughness_lod).rgb) * REFLECTION_MULTIPLIER;
		reflection.rgb *= half(reflections.data[ref_index].exposure_normalization);
		reflection.a = reflection_blend * half(reflections.data[ref_index].intensity);

		reflection.rgb *= reflection.a;

		reflection_accum += reflection;
	}

#ifdef LIGHT_CLEARCOAT_USED
	if (reflections.data[ref_index].intensity > 0.0 && cc_reflection_accum.a < half(1.0)) { // compute clearcoat reflection
		vec3 local_cc_ref_vec = (reflections.data[ref_index].local_matrix * vec4(cc_ref_vec, 0.0)).xyz;

		if (reflections.data[ref_index].box_project) { // Box project.

			vec3 nrdir = normalize(local_cc_ref_vec);
			vec3 rbmax = (box_extents - local_pos) / nrdir;
			vec3 rbmin = (-box_extents - local_pos) / nrdir;

			vec3 rbminmax = mix(rbmin, rbmax, greaterThan(nrdir, vec3(0.0, 0.0, 0.0)));

			float fa = min(min(rbminmax.x, rbminmax.y), rbminmax.z);
			vec3 posonbox = local_pos + nrdir * fa;
			local_cc_ref_vec = posonbox - reflections.data[ref_index].box_offset;
		}

		hvec4 cc_reflection;
		half cc_reflection_blend = max(half(0.0), blend - cc_reflection_accum.a);

		float cc_roughness_lod = sqrt(cc_roughness) * MAX_ROUGHNESS_LOD;
		vec2 cc_reflection_uv = vec3_to_oct_with_border(local_cc_ref_vec, border_size);
		cc_reflection.rgb = hvec3(textureLod(sampler2DArray(reflection_atlas, DEFAULT_SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP), vec3(cc_reflection_uv, reflections.data[ref_index].index), cc_roughness_lod).rgb) * REFLECTION_MULTIPLIER;
		cc_reflection.rgb *= half(reflections.data[ref_index].exposure_normalization);
		cc_reflection.a = cc_reflection_blend * half(reflections.data[ref_index].intensity);

		cc_reflection.rgb *= cc_reflection.a;

		cc_reflection_accum += cc_reflection;
	}
#endif // LIGHT_CLEARCOAT_USED

	if (ambient_accum.a >= half(1.0)) {
		return;
	}

	switch (reflections.data[ref_index].ambient_mode) {
		case REFLECTION_AMBIENT_DISABLED: {
			//do nothing
		} break;
		case REFLECTION_AMBIENT_ENVIRONMENT: {
			vec3 local_amb_vec = (reflections.data[ref_index].local_matrix * vec4(normal, 0.0)).xyz;
			hvec4 ambient_out;
			half ambient_blend = max(half(0.0), blend - ambient_accum.a);

			float roughness_lod = MAX_ROUGHNESS_LOD;
			vec2 ambient_uv = vec3_to_oct_with_border(local_amb_vec, border_size);
			ambient_out.rgb = hvec3(textureLod(sampler2DArray(reflection_atlas, DEFAULT_SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP), vec3(ambient_uv, reflections.data[ref_index].index), roughness_lod).rgb) * REFLECTION_MULTIPLIER;
			ambient_out.rgb *= half(reflections.data[ref_index].exposure_normalization);
			ambient_out.a = ambient_blend * half(reflections.data[ref_index].intensity);
			ambient_out.rgb *= ambient_out.a;
			ambient_accum += ambient_out;
		} break;
		case REFLECTION_AMBIENT_COLOR: {
			hvec4 ambient_out;
			half ambient_blend = max(half(0.0), blend - ambient_accum.a);

			ambient_out.rgb = hvec3(reflections.data[ref_index].ambient);
			ambient_out.a = ambient_blend * half(reflections.data[ref_index].intensity);
			ambient_out.rgb *= ambient_out.a;
			ambient_accum += ambient_out;
		} break;
	}
}

half blur_shadow(half shadow) {
	return shadow;
#if 0
	//disabling for now, will investigate later
	float interp_shadow = shadow;
	if (gl_HelperInvocation) {
		interp_shadow = -4.0; // technically anything below -4 will do but just to make sure
	}

	uvec2 fc2 = uvec2(gl_FragCoord.xy);
	interp_shadow -= dFdx(interp_shadow) * (float(fc2.x & 1) - 0.5);
	interp_shadow -= dFdy(interp_shadow) * (float(fc2.y & 1) - 0.5);

	if (interp_shadow >= 0.0) {
		shadow = interp_shadow;
	}
	return shadow;
#endif
}

/* Micro shadows */

// Directional-light self-shadowing implied by a material's baked detail (Environment.micro_shadows_*), as HDRP's Micro
// Shadows: the AO texel is read as the opening of a visibility cone around the (normal-mapped) normal, and light
// arriving below that cone's rim is shadowed. Formula from "The Technical Art of Uncharted 4" (Brinck and Maximov,
// SIGGRAPH 2016), as HDRP's ComputeMicroShadowing(): aperture = 2 * AO^2, shadow = saturate(N.L + aperture - 1),
// faded by the opacity. HDRP skips surfaces that face away from the light (N.L < 0); they get no direct light anyway.
float micro_shadow(float ao, float NdotL, float opacity) {
	if (NdotL < 0.0) {
		return 1.0;
	}
	float aperture = 2.0 * ao * ao;
	return mix(1.0, clamp(NdotL + aperture - 1.0, 0.0, 1.0), opacity);
}
