// Native Vulkan ray tracing: the colour of a surface a reflection or global illumination ray hits where the last frame's
// picture does not show it (behind the camera, off screen, or hidden behind something nearer). Set 1 of those passes.
//
// The surface is shaded from what RaytracingScene's hit table knows about it: the geometric normal of the triangle hit
// (read through the structure's own copy of the positions and indices, by device address), the material's albedo colour
// times its albedo texture (its average, or where the pass asks for detail, the texture itself at the hit's UV, read from
// a small copy at a mip the ray's footprint picks), its roughness, metallic and specular, and its emission. Light: the
// environment's ambient light (the sky's radiance at its roughest level when the ambient light comes from the sky) as far
// as it reaches the surface, which one ray of the hit's own decides (a wall in a room has no sky over it), where that ray
// meets a surface instead, the light that surface bounces back (its direct light, emission and, for a metal, the sky it
// reflects: one bounce), up to
// four directional lights and a few omni and spot lights (the nearest and brightest around the camera, chosen each frame),
// each with a shadow ray where the pass's quality asks for one (RT_HIT_SHADOWS_*), and where the pass asks for specular,
// each light's GGX highlight and the environment's reflection (the sky at the material's roughness, as the scene shader's
// ambient specular, with an analytic split sum). Normal maps, roughness and metallic textures, clearcoat and the like are
// not there: it is a stand in for a surface the camera cannot see, close to it in brightness, colour and highlights, not
// the surface as the scene shader would draw it.
//
// An instance's entry in the hit table is its shader binding table offset (which ray queries never use otherwise), so
// opaque and alpha tested instances both have one while the custom index stays the alpha test's entry.
//
// Needs rt_common_inc.glsl, GL_EXT_ray_query and a tlas named `tlas` in the including shader. With rt_alpha_inc.glsl
// included before it, the shadow rays test alpha too.

#extension GL_EXT_buffer_reference : require
#extension GL_EXT_buffer_reference_uvec2 : require

#include "../oct_inc.glsl"

layout(buffer_reference, std430, buffer_reference_align = 4) restrict readonly buffer RTHitWords {
	uint data[];
};

layout(buffer_reference, std430, buffer_reference_align = 4) restrict readonly buffer RTHitFloats {
	float data[];
};

#define RT_HIT_FLAG_INDEXED 1u
#define RT_HIT_FLAG_INDEX_16 2u
#define RT_HIT_FLAG_COMPRESSED 4u
#define RT_HIT_FLAG_UV_COMPRESSED 8u // The UVs are two unorm16 values, not two floats.
#define RT_HIT_FLAG_DEFORMED 16u // A skinned or blend shaped surface: it moves through the world, so the cache leaves it out.

struct RTHitEntry {
	vec4 albedo; // rgb: linear albedo, a: roughness.
	vec4 emission; // rgb: linear, times its energy, a: metallic.
	uvec4 geometry; // xy: device address of the positions, zw: of the indices (0 when not indexed).
	// x: RT_HIT_FLAG_*, y: slot of the albedo texture's average colour (0: white), z: its layer of rt_hit_detail (0: none),
	// w: specular (float bits).
	uvec4 info;
	// xy: device address of the copy of the attribute buffer (0: none), z: its record size in uints, w: the first UV's
	// offset in a record, in uints.
	uvec4 uv_layout;
	vec4 uv_transform; // UV = raw * xy + zw (the compressed UVs' decoding and the material's UV scale and offset together).
};

layout(set = 1, binding = 0, std430) restrict readonly buffer RTHitTable {
	RTHitEntry data[];
}
rt_hit_table;

layout(set = 1, binding = 1, std430) restrict readonly buffer RTHitTextures {
	vec4 data[];
}
rt_hit_textures;

#define RT_HIT_MAX_LIGHTS 4
#define RT_HIT_MAX_POSITIONAL 8

// counts.w: which shadow rays an off screen hit casts.
#define RT_HIT_SHADOWS_DIRECTIONAL 1u // One per directional light with shadows.
#define RT_HIT_SHADOWS_POSITIONAL 2u // One per omni or spot light with shadows that reaches the hit.
// The directional lights' rays are cast once per pixel: the first of its hits that faces a light casts that light's ray,
// the pixel's other hits reuse the answer.
#define RT_HIT_SHADOWS_SHARED 4u

struct RTHitLight {
	vec4 direction; // xyz: towards the light, w: the light's folded shadow caster mask (as a float).
	vec4 color; // rgb: colour times energy as the scene shader receives it (pi included), a: its specular amount.
};

struct RTHitPositional {
	vec4 position; // xyz: world space, w: 1 / range.
	vec4 color; // rgb: colour times energy as the scene shader receives it (pi included), a: the attenuation exponent.
	vec4 direction; // Spot lights: xyz the way the light shines, w the cosine of its angle. Omni lights: w is -2.
	vec4 misc; // x: the spot attenuation exponent (1 / spot_attenuation), y: the folded shadow caster mask (as a float), z: the
	// light's specular amount, as the scene shader gets it.
};

// counts.y: what off screen shading does in this pass.
#define RT_HIT_ENABLED 1u
#define RT_HIT_SPECULAR 2u // The lights' highlights and the environment's reflection.
#define RT_HIT_DETAIL 4u // The albedo texture at the hit's UV instead of its average.
#define RT_HIT_SKY_OCCLUSION 8u // The ambient light and the environment's reflection only where a ray from the hit leaves the scene.
#define RT_HIT_SECOND 16u // Where that ray meets a surface instead, the light that surface bounces back.
#define RT_HIT_CACHE 32u // Off screen hits are lit from the world space radiance cache where it has their surface.
#define RT_HIT_CACHE_SHARP 64u // The lights on a hit are still worked out for it, and only the other surfaces' light is cached.
#define RT_HIT_CACHE_DEBUG 128u // The GI pass shows the cache at the surfaces the camera sees.

layout(set = 1, binding = 2, std140) uniform RTHitLighting {
	vec4 ambient_color; // rgb: the environment's ambient light colour times its energy, a: how much the sky replaces it (0: no sky).
	vec4 sky; // x: the background energy multiplier, y: IBL exposure normalisation, z: radiance border size, w: its roughest level.
	vec4 sky_rotation_0; // World space direction to the radiance map's, three rows.
	vec4 sky_rotation_1;
	vec4 sky_rotation_2;
	vec4 misc; // x: what emission is scaled by (the camera's emissive exposure normalisation).
	vec4 reflection; // rgb: the environment's reflection colour (a == 2), a: 0 no reflection, 1 the sky's, 2 a colour.
	uvec4 counts; // x: directional lights, y: RT_HIT_ENABLED and the rest, z: omni and spot lights, w: RT_HIT_SHADOWS_*.
	uvec4 cache; // x: the frame, y: the cache's slot mask, z: how many cells an update takes at most.
	RTHitLight lights[RT_HIT_MAX_LIGHTS];
	RTHitPositional positional[RT_HIT_MAX_POSITIONAL];
}
rt_hit_lighting;

#ifdef USE_RADIANCE_OCTMAP_ARRAY
layout(set = 1, binding = 3) uniform sampler2DArray rt_hit_sky;
#else
layout(set = 1, binding = 3) uniform sampler2D rt_hit_sky;
#endif

// A small copy of each albedo texture with its mips (RaytracingScene's hit detail), one layer each, rgb stored as the
// square root of the linear colour.
layout(set = 1, binding = 4) uniform sampler2DArray rt_hit_detail;
#define RT_HIT_DETAIL_SIZE 128.0

#include "rt_world_cache_inc.glsl"

#ifndef RT_HIT_NO_SCREEN
// Where the last frame's picture shows p_hit_world: its colour there in r_color, and how far to trust it (1 well inside
// the picture, fading to 0 at its edge; 0 where it is off screen, hidden behind something nearer now, or there is no last
// frame). Needs depth_buffer and last_frame_color.
float rt_last_frame_lookup(vec3 p_hit_world, float p_depth_tolerance, bool p_last_frame_valid, out vec3 r_color) {
	r_color = vec3(0.0);
	vec3 hit_view = (rt_scene.world_to_view * vec4(p_hit_world, 1.0)).xyz;

	// Where the camera sees the hit point now.
	vec4 hit_clip = rt_scene.projection * vec4(hit_view, 1.0);
	if (hit_clip.w <= 0.0) {
		return 0.0;
	}
	vec2 hit_uv = (hit_clip.xy / hit_clip.w) * 0.5 + 0.5;
	if (any(lessThan(hit_uv, vec2(0.0))) || any(greaterThanEqual(hit_uv, vec2(1.0)))) {
		return 0.0;
	}
	float stored_depth = texelFetch(depth_buffer, ivec2(hit_uv * rt_scene.size.xy), 0).x;
	if (stored_depth <= 0.0) {
		return 0.0;
	}
	float hit_view_depth = -hit_view.z;
	if (abs(rt_view_depth(rt_view_position(hit_uv, stored_depth)) - hit_view_depth) > p_depth_tolerance * hit_view_depth + 0.05) {
		return 0.0; // Something else is in front of it on screen: the last frame did not show this surface.
	}
	if (!p_last_frame_valid) {
		return 0.0;
	}

	// The same point in the last frame's picture.
	vec4 prev_clip = rt_scene.prev_world_to_clip * vec4(p_hit_world, 1.0);
	if (prev_clip.w <= 0.0) {
		return 0.0;
	}
	vec2 prev_uv = (prev_clip.xy / prev_clip.w) * 0.5 + 0.5;
	if (any(lessThan(prev_uv, vec2(0.0))) || any(greaterThanEqual(prev_uv, vec2(1.0)))) {
		return 0.0;
	}
	vec2 edge = min(prev_uv, 1.0 - prev_uv);
	r_color = textureLod(last_frame_color, prev_uv, 0.0).rgb;
	return smoothstep(0.0, 0.08, min(edge.x, edge.y));
}
#endif // RT_HIT_NO_SCREEN

bool rt_hit_shading_enabled() {
	return (rt_hit_lighting.counts.y & RT_HIT_ENABLED) != 0u;
}

vec3 rt_hit_position(RTHitEntry p_entry, uint p_vertex) {
	if ((p_entry.info.x & RT_HIT_FLAG_COMPRESSED) != 0u) {
		RTHitWords words = RTHitWords(p_entry.geometry.xy);
		uint xy = words.data[p_vertex * 2u];
		uint zw = words.data[p_vertex * 2u + 1u];
		return vec3(unpackUnorm2x16(xy), unpackUnorm2x16(zw).x);
	}
	RTHitFloats floats = RTHitFloats(p_entry.geometry.xy);
	uint at = p_vertex * 3u;
	return vec3(floats.data[at], floats.data[at + 1u], floats.data[at + 2u]);
}

uint rt_hit_index(RTHitEntry p_entry, uint p_index) {
	if ((p_entry.info.x & RT_HIT_FLAG_INDEXED) == 0u) {
		return p_index;
	}
	RTHitWords words = RTHitWords(p_entry.geometry.zw);
	if ((p_entry.info.x & RT_HIT_FLAG_INDEX_16) != 0u) {
		uint word = words.data[p_index >> 1u];
		return (p_index & 1u) != 0u ? (word >> 16u) : (word & 0xFFFFu);
	}
	return words.data[p_index];
}

vec2 rt_hit_uv(RTHitEntry p_entry, uint p_vertex) {
	RTHitWords words = RTHitWords(p_entry.uv_layout.xy);
	uint at = p_vertex * p_entry.uv_layout.z + p_entry.uv_layout.w;
	vec2 raw;
	if ((p_entry.info.x & RT_HIT_FLAG_UV_COMPRESSED) != 0u) {
		raw = unpackUnorm2x16(words.data[at]);
	} else {
		raw = vec2(uintBitsToFloat(words.data[at]), uintBitsToFloat(words.data[at + 1u]));
	}
	return raw * p_entry.uv_transform.xy + p_entry.uv_transform.zw;
}

// The albedo texture at the hit point: its UV from the triangle's corners, at the mip where one texel is about as wide as
// p_cone_width (the ray's footprint there, in metres). p_corners: the triangle's world space corners.
vec3 rt_hit_detail_color(RTHitEntry p_entry, uvec3 p_vertices, vec3 p_weights, vec3 p_corners[3], float p_cone_width) {
	vec2 uv0 = rt_hit_uv(p_entry, p_vertices.x);
	vec2 uv1 = rt_hit_uv(p_entry, p_vertices.y);
	vec2 uv2 = rt_hit_uv(p_entry, p_vertices.z);
	vec2 uv = uv0 * p_weights.x + uv1 * p_weights.y + uv2 * p_weights.z;
	vec2 e1 = uv1 - uv0;
	vec2 e2 = uv2 - uv0;
	float uv_area = abs(e1.x * e2.y - e1.y * e2.x);
	float world_area = length(cross(p_corners[1] - p_corners[0], p_corners[2] - p_corners[0]));
	// Texels of the copy per metre on this triangle, times the footprint.
	float texels = RT_HIT_DETAIL_SIZE * sqrt(uv_area / max(world_area, 1e-12)) * p_cone_width;
	float lod = log2(max(texels, 1e-6));
	vec3 stored = textureLod(rt_hit_detail, vec3(uv, float(p_entry.info.z)), lod).rgb;
	return stored * stored;
}

// An analytic stand in for the scene shader's prefiltered DFG lookup (Karis, "Physically Based Shading on Mobile"): the
// scale (x) of F0 and of f90 (y) in the split sum.
vec2 rt_hit_env_brdf(float p_roughness, float p_n_dot_v) {
	const vec4 c0 = vec4(-1.0, -0.0275, -0.572, 0.022);
	const vec4 c1 = vec4(1.0, 0.0425, 1.04, -0.04);
	vec4 r = p_roughness * c0 + c1;
	float a004 = min(r.x * r.x, exp2(-9.28 * p_n_dot_v)) * r.x + r.y;
	return vec2(-1.04, 1.04) * a004 + r.zw;
}

// The environment's reflection along p_direction at p_roughness, as the scene shader's indirect specular light before
// its BRDF.
vec3 rt_hit_reflection(vec3 p_direction, float p_roughness, float p_horizon) {
	if (rt_hit_lighting.reflection.a > 1.5) {
		return rt_hit_lighting.reflection.rgb;
	}
	if (rt_hit_lighting.reflection.a < 0.5) {
		return vec3(0.0);
	}
	vec3 dir = vec3(dot(rt_hit_lighting.sky_rotation_0.xyz, p_direction), dot(rt_hit_lighting.sky_rotation_1.xyz, p_direction), dot(rt_hit_lighting.sky_rotation_2.xyz, p_direction));
	vec2 border = vec2(rt_hit_lighting.sky.z, 1.0 - rt_hit_lighting.sky.z * 2.0);
	vec2 uv = vec3_to_oct_with_border(dir, border);
	float lod = sqrt(p_roughness) * rt_hit_lighting.sky.w;
#ifdef USE_RADIANCE_OCTMAP_ARRAY
	float layer = floor(lod);
	vec3 sky = mix(textureLod(rt_hit_sky, vec3(uv, layer), 0.0).rgb, textureLod(rt_hit_sky, vec3(uv, min(layer + 1.0, rt_hit_lighting.sky.w)), 0.0).rgb, lod - layer);
#else
	vec3 sky = textureLod(rt_hit_sky, uv, lod).rgb;
#endif
	return sky * (rt_hit_lighting.sky.y * rt_hit_lighting.sky.x * p_horizon * p_horizon);
}

// The scene shader's GGX highlight (D_GGX, V_GGX, Schlick's Fresnel towards its f90), times N.L.
vec3 rt_hit_specular_brdf(vec3 p_n, vec3 p_v, vec3 p_l, float p_n_dot_l, float p_alpha, vec3 p_f0, float p_f90) {
	vec3 h = normalize(p_v + p_l);
	float n_dot_h = clamp(dot(p_n, h), 0.0, 1.0);
	float n_dot_v = clamp(dot(p_n, p_v), 1e-4, 1.0);
	float l_dot_h = clamp(dot(p_l, h), 0.0, 1.0);
	float a = n_dot_h * p_alpha;
	float k = p_alpha / max(1.0 - n_dot_h * n_dot_h + a * a, 1e-7);
	float d = min(k * k * (1.0 / 3.14159265359), 65504.0);
	float vis = min(0.5 / mix(2.0 * p_n_dot_l * n_dot_v, p_n_dot_l + n_dot_v, p_alpha), 65504.0);
	float m = 1.0 - l_dot_h;
	float m2 = m * m;
	vec3 f = p_f0 + (p_f90 - p_f0) * (m2 * m2 * m);
	return f * (d * vis * p_n_dot_l);
}

vec3 rt_hit_ambient(vec3 p_normal) {
	vec3 ambient = rt_hit_lighting.ambient_color.rgb;
	if (rt_hit_lighting.ambient_color.a > 0.0) {
		vec3 dir = vec3(dot(rt_hit_lighting.sky_rotation_0.xyz, p_normal), dot(rt_hit_lighting.sky_rotation_1.xyz, p_normal), dot(rt_hit_lighting.sky_rotation_2.xyz, p_normal));
		vec2 border = vec2(rt_hit_lighting.sky.z, 1.0 - rt_hit_lighting.sky.z * 2.0);
		vec2 uv = vec3_to_oct_with_border(dir, border);
#ifdef USE_RADIANCE_OCTMAP_ARRAY
		vec3 sky = textureLod(rt_hit_sky, vec3(uv, rt_hit_lighting.sky.w), 0.0).rgb;
#else
		vec3 sky = textureLod(rt_hit_sky, uv, rt_hit_lighting.sky.w).rgb;
#endif
		sky *= rt_hit_lighting.sky.y;
		ambient = mix(ambient, sky * rt_hit_lighting.sky.x, rt_hit_lighting.ambient_color.a);
	}
	return ambient;
}

// Whether a shadow ray from p_origin along p_direction gets p_distance far without meeting anything in p_mask.
bool rt_hit_unshadowed(vec3 p_origin, vec3 p_direction, float p_distance, uint p_mask) {
	rayQueryEXT shadow_query;
	rayQueryInitializeEXT(shadow_query, tlas, gl_RayFlagsTerminateOnFirstHitEXT, p_mask, p_origin, 0.0, p_direction, p_distance);
#ifdef RT_ALPHA_TRACE
	RT_ALPHA_TRACE(shadow_query)
#else
	// Alpha tested casters are candidates this loop never confirms, so they cast nothing here.
	while (rayQueryProceedEXT(shadow_query)) {
	}
#endif
	return rayQueryGetIntersectionTypeEXT(shadow_query, true) == gl_RayQueryCommittedIntersectionNoneEXT;
}

// The scene shader's get_omni_attenuation().
float rt_hit_omni_attenuation(float p_distance, float p_inv_range, float p_decay) {
	float nd = p_distance * p_inv_range;
	nd *= nd;
	nd *= nd;
	nd = max(1.0 - nd, 0.0);
	nd *= nd;
	return nd * pow(max(p_distance, 0.0001), -p_decay);
}

// How much of omni or spot light i reaches p_position: its distance and cone falloff, without shadows.
float rt_hit_positional_attenuation(uint i, float p_distance, vec3 p_l) {
	float inv_range = rt_hit_lighting.positional[i].position.w;
	float attenuation = rt_hit_omni_attenuation(p_distance, inv_range, rt_hit_lighting.positional[i].color.a);
	vec4 spot = rt_hit_lighting.positional[i].direction;
	if (spot.w > -1.5) {
		// The scene shader's spot cone.
		float scos = max(dot(-p_l, spot.xyz), spot.w);
		float rim = max(1e-4, (1.0 - scos) / max(1e-4, 1.0 - spot.w));
		attenuation *= 1.0 - pow(rim, rt_hit_lighting.positional[i].misc.x);
	}
	return attenuation;
}

// The triangle of p_entry that a ray hit: its vertices, its corners in world space and its geometric normal, facing back
// along the ray (every surface is traced two sided).
void rt_hit_triangle(RTHitEntry p_entry, uint p_primitive, mat4x3 p_object_to_world, vec3 p_ray_direction, out uvec3 r_vertices, out vec3 r_corners[3], out vec3 r_normal) {
	r_vertices = uvec3(rt_hit_index(p_entry, p_primitive * 3u + 0u), rt_hit_index(p_entry, p_primitive * 3u + 1u), rt_hit_index(p_entry, p_primitive * 3u + 2u));
	r_corners[0] = p_object_to_world * vec4(rt_hit_position(p_entry, r_vertices.x), 1.0);
	r_corners[1] = p_object_to_world * vec4(rt_hit_position(p_entry, r_vertices.y), 1.0);
	r_corners[2] = p_object_to_world * vec4(rt_hit_position(p_entry, r_vertices.z), 1.0);
	vec3 n = cross(r_corners[1] - r_corners[0], r_corners[2] - r_corners[0]);
	float n_length = length(n);
	n = n_length > 0.0 ? n / n_length : -p_ray_direction;
	r_normal = dot(n, p_ray_direction) > 0.0 ? -n : n;
}

// The light arriving from the lights at p_position (p_origin: just off it) on a surface facing n, every light that casts
// shadows with a ray of its own, scaled so that times the albedo it is what the surface scatters.
vec3 rt_hit_direct_light(vec3 p_origin, vec3 p_position, vec3 n, float p_bias) {
	vec3 light = vec3(0.0);
	for (uint i = 0u; i < min(rt_hit_lighting.counts.x, uint(RT_HIT_MAX_LIGHTS)); i++) {
		vec3 l = rt_hit_lighting.lights[i].direction.xyz;
		float n_dot_l = dot(n, l);
		uint shadow_mask = uint(rt_hit_lighting.lights[i].direction.w);
		if (n_dot_l <= 0.0 || (shadow_mask != 0u && !rt_hit_unshadowed(p_origin, l, 10000.0, shadow_mask))) {
			continue;
		}
		light += rt_hit_lighting.lights[i].color.rgb * (n_dot_l * (1.0 / 3.14159265359));
	}
	for (uint i = 0u; i < min(rt_hit_lighting.counts.z, uint(RT_HIT_MAX_POSITIONAL)); i++) {
		vec3 to_light = rt_hit_lighting.positional[i].position.xyz - p_position;
		float distance = length(to_light);
		if (distance * rt_hit_lighting.positional[i].position.w >= 1.0 || distance <= 0.0) {
			continue;
		}
		vec3 l = to_light / distance;
		float n_dot_l = dot(n, l);
		if (n_dot_l <= 0.0) {
			continue;
		}
		float attenuation = rt_hit_positional_attenuation(i, distance, l);
		uint shadow_mask = uint(rt_hit_lighting.positional[i].misc.y);
		if (attenuation <= 0.0 || (shadow_mask != 0u && !rt_hit_unshadowed(p_origin, l, max(distance - p_bias, 0.001), shadow_mask))) {
			continue;
		}
		light += rt_hit_lighting.positional[i].color.rgb * (n_dot_l * attenuation * (1.0 / 3.14159265359));
	}
	return light;
}

// What the surface a hit's own ray met sends back along it: its emission, the direct light it scatters and, for a metal,
// the sky it reflects. Every light that casts shadows gets a ray of its own here, at every quality, there is no ambient
// light, and the sky only where a ray along the mirrored direction leaves the scene: anything else would light the inside
// of a room. A smooth metal sends the direct light one way, not back along this ray, so it scatters a share that grows
// with its roughness. The last frame's picture is not used, so this cannot feed back.
vec3 rt_hit_bounce(uint p_entry, uint p_primitive, mat4x3 p_object_to_world, vec3 p_hit_world, vec3 p_ray_direction, float p_bias, float p_sky_distance, uint p_sky_mask) {
	RTHitEntry entry = rt_hit_table.data[p_entry];
	if (entry.geometry.x == 0u && entry.geometry.y == 0u) {
		return vec3(0.0);
	}
	uvec3 vertices;
	vec3 corners[3];
	vec3 n;
	rt_hit_triangle(entry, p_primitive, p_object_to_world, p_ray_direction, vertices, corners, n);
	vec3 albedo = entry.albedo.rgb * rt_hit_textures.data[entry.info.y].rgb;
	float roughness = clamp(entry.albedo.a, 0.0, 1.0);
	float metallic = clamp(entry.emission.a, 0.0, 1.0);
	vec3 origin = p_hit_world + n * p_bias;

	vec3 light = rt_hit_direct_light(origin, p_hit_world, n, p_bias);
	vec3 sent = albedo * light * (1.0 - metallic * (1.0 - roughness)) + entry.emission.rgb * rt_hit_lighting.misc.x;

	if (metallic > 0.0) {
		vec3 ref_vec = normalize(mix(reflect(p_ray_direction, n), n, roughness * roughness));
		if (rt_hit_unshadowed(origin, ref_vec, p_sky_distance, p_sky_mask)) {
			vec2 env = rt_hit_env_brdf(roughness, clamp(dot(n, -p_ray_direction), 1e-4, 1.0));
			float horizon = min(1.0 + dot(ref_vec, n), 1.0);
			vec3 f0 = albedo * metallic;
			sent += rt_hit_reflection(ref_vec, roughness, horizon) * (f0 * env.x + metallic * env.y);
		}
	}
	return sent;
}

// What a hit of a cache update's ray sends back: from its own cell where that has a value, else its emission and direct
// light (rt_hit_bounce()), with its cell marked wanted. Metals and deforming surfaces are never cached.
vec3 rt_hit_cached_radiance(uint p_entry, uint p_primitive, mat4x3 p_object_to_world, vec3 p_hit_world, vec3 p_ray_direction, float p_bias, float p_sky_distance, uint p_sky_mask) {
	RTHitEntry entry = rt_hit_table.data[p_entry];
	if (entry.geometry.x == 0u && entry.geometry.y == 0u) {
		return vec3(0.0);
	}
	float metallic = clamp(entry.emission.a, 0.0, 1.0);
	if (metallic < 0.5 && (entry.info.x & RT_HIT_FLAG_DEFORMED) == 0u) {
		uvec3 vertices;
		vec3 corners[3];
		vec3 n;
		rt_hit_triangle(entry, p_primitive, p_object_to_world, p_ray_direction, vertices, corners, n);
		vec3 albedo = entry.albedo.rgb * rt_hit_textures.data[entry.info.y].rgb * (1.0 - metallic);
		vec3 emission = entry.emission.rgb * rt_hit_lighting.misc.x;
		vec3 direct;
		vec3 indirect;
		if (rt_cache_request(p_hit_world, n, albedo, emission, direct, indirect)) {
			return albedo * (direct + indirect) + emission;
		}
	}
	return rt_hit_bounce(p_entry, p_primitive, p_object_to_world, p_hit_world, p_ray_direction, p_bias, p_sky_distance, p_sky_mask);
}

// What a hit still needs from the environment, which costs a ray of the hit's own (and, where that meets a surface, the
// rays of rt_hit_bounce()).
struct RTHitEnvironment {
	vec3 origin; // Where the hit's ray starts: the hit, off its surface.
	vec3 normal;
	float bias;
	vec3 diffuse; // What the light arriving at the surface is scaled by (0 and 0 below: nothing to fetch).
	vec3 specular; // The environment's reflection, there only if the ray leaves the scene.
};

// The environment's share of a hit: rgb as rt_hit_shade() would have added it. The environment lights the surface only
// where it can be seen from it. One cosine weighted ray around the normal: if it leaves the scene the environment in that
// direction lights the hit, else what it meets there does (one bounce, no further). Over the pixels, samples and frames the
// denoiser blends, that is the share of the sky the surface sees and the light its surroundings bounce onto it. The
// reflection of the environment is there only where the sky is. p_sky_random: two numbers in [0, 1); p_sky_distance and
// p_sky_mask: the ray goes this far, in these instances.
vec3 rt_hit_environment(RTHitEnvironment p_env, vec2 p_sky_random, float p_sky_distance, uint p_sky_mask) {
	uint options = rt_hit_lighting.counts.y;
	if ((options & RT_HIT_SKY_OCCLUSION) == 0u) {
		return p_env.diffuse * rt_hit_ambient(p_env.normal) + p_env.specular;
	}
	vec3 direction = rt_basis(p_env.normal) * rt_cosine_hemisphere(p_sky_random);
	rayQueryEXT sky_query;
	// The nearest surface is only needed to shade it.
	uint sky_flags = (options & RT_HIT_SECOND) != 0u ? gl_RayFlagsNoneEXT : gl_RayFlagsTerminateOnFirstHitEXT;
	rayQueryInitializeEXT(sky_query, tlas, sky_flags, p_sky_mask, p_env.origin, 0.0, direction, p_sky_distance);
#ifdef RT_ALPHA_TRACE
	RT_ALPHA_TRACE(sky_query)
#else
	while (rayQueryProceedEXT(sky_query)) {
	}
#endif
	if (rayQueryGetIntersectionTypeEXT(sky_query, true) == gl_RayQueryCommittedIntersectionNoneEXT) {
		return p_env.diffuse * rt_hit_ambient(direction) + p_env.specular;
	}
	if ((options & RT_HIT_SECOND) == 0u || p_env.diffuse == vec3(0.0)) {
		return vec3(0.0);
	}
	float t = rayQueryGetIntersectionTEXT(sky_query, true);
	return p_env.diffuse * rt_hit_bounce(rayQueryGetIntersectionInstanceShaderBindingTableRecordOffsetEXT(sky_query, true), rayQueryGetIntersectionPrimitiveIndexEXT(sky_query, true), rayQueryGetIntersectionObjectToWorldEXT(sky_query, true), p_env.origin + direction * t, direction, p_env.bias + t * 0.001, p_sky_distance, p_sky_mask);
}

// The outgoing light of the surface at p_hit_world towards the ray's origin, as the last frame's colour buffer would hold
// it for a camera there. p_entry is the hit table entry (the instance's shader binding table offset), p_barycentric the
// hit's barycentric coordinates (of vertices 1 and 2), p_cone_width the ray's footprint at the hit in metres (for the
// texture's mip). r_shared_visibility carries each directional light's visibility from one hit of a pixel to the next
// under RT_HIT_SHADOWS_SHARED: start it at vec4(-1.0), not traced yet. p_sky_distance and p_sky_mask: as far as the pass's
// own rays go, in their instances. The environment's light is not in the result: r_env says what rt_hit_environment() adds.
vec3 rt_hit_shade_direct(uint p_entry, uint p_primitive, vec2 p_barycentric, mat4x3 p_object_to_world, vec3 p_hit_world, vec3 p_ray_direction, float p_bias, float p_cone_width, inout vec4 r_shared_visibility, out RTHitEnvironment r_env) {
	r_env = RTHitEnvironment(vec3(0.0), vec3(0.0), 0.0, vec3(0.0), vec3(0.0));
	RTHitEntry entry = rt_hit_table.data[p_entry];
	if (entry.geometry.x == 0u && entry.geometry.y == 0u) {
		return vec3(0.0);
	}
	uvec3 vertices;
	vec3 corners[3];
	vec3 n;
	rt_hit_triangle(entry, p_primitive, p_object_to_world, p_ray_direction, vertices, corners, n);

	uint options = rt_hit_lighting.counts.y;
	vec3 albedo = entry.albedo.rgb;
	if ((options & RT_HIT_DETAIL) != 0u && entry.info.z != 0u && (entry.uv_layout.x != 0u || entry.uv_layout.y != 0u)) {
		vec3 weights = vec3(1.0 - p_barycentric.x - p_barycentric.y, p_barycentric.x, p_barycentric.y);
		albedo *= rt_hit_detail_color(entry, vertices, weights, corners, p_cone_width);
	} else {
		albedo *= rt_hit_textures.data[entry.info.y].rgb;
	}

	// The material's specular response, as the scene shader works it out (F0(), f90 from f0, metallic).
	bool specular = (options & RT_HIT_SPECULAR) != 0u;
	float roughness = clamp(entry.albedo.a, 0.0, 1.0);
	float metallic = specular ? clamp(entry.emission.a, 0.0, 1.0) : 0.0;
	float material_specular = uintBitsToFloat(entry.info.w);
	vec3 f0 = mix(vec3(0.16 * material_specular * material_specular), albedo, metallic);
	float f90 = clamp(dot(f0, vec3(50.0 * 0.33)), metallic, 1.0);
	// The lights' GGX lobe; a floor keeps a mirror's highlight from being a single fp16 overflow.
	float alpha_ggx = max(roughness * roughness, 0.002);
	vec3 v = -p_ray_direction;
	vec3 specular_light = vec3(0.0);
	if (specular) {
		vec3 ref_vec = reflect(p_ray_direction, n);
		ref_vec = normalize(mix(ref_vec, n, roughness * roughness));
		float horizon = min(1.0 + dot(ref_vec, n), 1.0);
		vec2 env = rt_hit_env_brdf(roughness, clamp(dot(n, v), 1e-4, 1.0));
		specular_light = rt_hit_reflection(ref_vec, roughness, horizon) * (f0 * env.x + f90 * env.y);
	}

	vec3 origin = p_hit_world + n * p_bias;
	r_env = RTHitEnvironment(origin, n, p_bias, albedo * (1.0 - metallic), specular_light);
	specular_light = vec3(0.0);

	// The world space radiance cache: the light the other surfaces and the sky send here, and, unless the pass wants them
	// sharp (a reflection), the lights too, with no ray of this hit's own. Metals and deforming surfaces go without.
	vec3 cached_indirect = vec3(0.0);
	if ((options & RT_HIT_CACHE) != 0u && clamp(entry.emission.a, 0.0, 1.0) < 0.5 && (entry.info.x & RT_HIT_FLAG_DEFORMED) == 0u) {
		vec3 emission = entry.emission.rgb * rt_hit_lighting.misc.x;
		vec3 cached_direct;
		vec3 indirect;
		if (rt_cache_request(p_hit_world, n, entry.albedo.rgb * rt_hit_textures.data[entry.info.y].rgb * (1.0 - metallic), emission, cached_direct, indirect)) {
			if ((options & RT_HIT_CACHE_SHARP) == 0u) {
				r_env = RTHitEnvironment(vec3(0.0), vec3(0.0), 0.0, vec3(0.0), vec3(0.0));
				return albedo * (1.0 - metallic) * (cached_direct + indirect) + emission;
			}
			// Only the reflection of the environment still needs the hit's ray.
			cached_indirect = albedo * (1.0 - metallic) * indirect;
			r_env.diffuse = vec3(0.0);
		}
	}
	vec3 light = vec3(0.0);
	uint shadows = rt_hit_lighting.counts.w;
	for (uint i = 0u; i < min(rt_hit_lighting.counts.x, uint(RT_HIT_MAX_LIGHTS)); i++) {
		vec3 l = rt_hit_lighting.lights[i].direction.xyz;
		float n_dot_l = dot(n, l);
		if (n_dot_l <= 0.0) {
			continue;
		}
		uint shadow_mask = uint(rt_hit_lighting.lights[i].direction.w);
		float visibility = 1.0;
		if (shadow_mask != 0u && (shadows & RT_HIT_SHADOWS_DIRECTIONAL) != 0u) {
			if ((shadows & RT_HIT_SHADOWS_SHARED) != 0u && r_shared_visibility[i] >= 0.0) {
				visibility = r_shared_visibility[i];
			} else {
				visibility = rt_hit_unshadowed(origin, l, 10000.0, shadow_mask) ? 1.0 : 0.0;
				r_shared_visibility[i] = visibility;
			}
		}
		light += rt_hit_lighting.lights[i].color.rgb * (n_dot_l * visibility * (1.0 / 3.14159265359));
		if (specular && visibility > 0.0) {
			specular_light += rt_hit_lighting.lights[i].color.rgb * rt_hit_specular_brdf(n, v, l, n_dot_l, alpha_ggx, f0, f90) * (visibility * rt_hit_lighting.lights[i].color.a);
		}
	}

	for (uint i = 0u; i < min(rt_hit_lighting.counts.z, uint(RT_HIT_MAX_POSITIONAL)); i++) {
		vec3 to_light = rt_hit_lighting.positional[i].position.xyz - p_hit_world;
		float distance = length(to_light);
		float inv_range = rt_hit_lighting.positional[i].position.w;
		if (distance * inv_range >= 1.0 || distance <= 0.0) {
			continue;
		}
		vec3 l = to_light / distance;
		float n_dot_l = dot(n, l);
		if (n_dot_l <= 0.0) {
			continue;
		}
		float attenuation = rt_hit_positional_attenuation(i, distance, l);
		if (attenuation <= 0.0) {
			continue;
		}
		uint shadow_mask = uint(rt_hit_lighting.positional[i].misc.y);
		if (shadow_mask != 0u && (shadows & RT_HIT_SHADOWS_POSITIONAL) != 0u && !rt_hit_unshadowed(origin, l, max(distance - p_bias, 0.001), shadow_mask)) {
			continue;
		}
		light += rt_hit_lighting.positional[i].color.rgb * (n_dot_l * attenuation * (1.0 / 3.14159265359));
		if (specular) {
			specular_light += rt_hit_lighting.positional[i].color.rgb * rt_hit_specular_brdf(n, v, l, n_dot_l, alpha_ggx, f0, f90) * (attenuation * rt_hit_lighting.positional[i].misc.z);
		}
	}
	return albedo * light * (1.0 - metallic) + cached_indirect + specular_light + entry.emission.rgb * rt_hit_lighting.misc.x;
}

// The hit with its environment ray cast here: what a pass with one hit a pixel uses.
vec3 rt_hit_shade(uint p_entry, uint p_primitive, vec2 p_barycentric, mat4x3 p_object_to_world, vec3 p_hit_world, vec3 p_ray_direction, float p_bias, float p_cone_width, vec2 p_sky_random, float p_sky_distance, uint p_sky_mask, inout vec4 r_shared_visibility) {
	RTHitEnvironment env;
	vec3 color = rt_hit_shade_direct(p_entry, p_primitive, p_barycentric, p_object_to_world, p_hit_world, p_ray_direction, p_bias, p_cone_width, r_shared_visibility, env);
	if (any(greaterThan(env.diffuse + env.specular, vec3(0.0)))) {
		color += rt_hit_environment(env, p_sky_random, p_sky_distance, p_sky_mask);
	}
	return color;
}
