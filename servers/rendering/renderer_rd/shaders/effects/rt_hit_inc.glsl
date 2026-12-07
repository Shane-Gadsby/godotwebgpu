// Native Vulkan ray tracing: the colour of a surface a reflection or global illumination ray hits where the last frame's
// picture does not show it (behind the camera, off screen, or hidden behind something nearer). Set 1 of those passes.
//
// The surface is shaded from what RaytracingScene's hit table knows about it: the geometric normal of the triangle hit
// (read through the structure's own copy of the positions and indices, by device address), the material's albedo colour
// times its albedo texture's average, and its emission. Light: the environment's ambient light (the sky's radiance at
// its roughest level when the ambient light comes from the sky), up to four directional lights and a few omni and spot
// lights (the nearest and brightest around the camera, chosen each frame), each with a shadow ray where the pass's quality
// asks for one (RT_HIT_SHADOWS_*). Specular, metallic and textures' detail are not there: it is a stand in for a surface
// the camera cannot see, close to it in brightness and colour, not the surface as the scene shader would draw it.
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

struct RTHitEntry {
	vec4 albedo; // Linear.
	vec4 emission; // Linear, times its energy.
	uvec4 geometry; // xy: device address of the positions, zw: of the indices (0 when not indexed).
	uvec4 info; // x: RT_HIT_FLAG_*, y: slot of the albedo texture's average colour (0: white).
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
	vec4 color; // rgb: colour times energy as the scene shader receives it (pi included), a: unused.
};

struct RTHitPositional {
	vec4 position; // xyz: world space, w: 1 / range.
	vec4 color; // rgb: colour times energy as the scene shader receives it (pi included), a: the attenuation exponent.
	vec4 direction; // Spot lights: xyz the way the light shines, w the cosine of its angle. Omni lights: w is -2.
	vec4 misc; // x: the spot attenuation exponent (1 / spot_attenuation), y: the folded shadow caster mask (as a float).
};

layout(set = 1, binding = 2, std140) uniform RTHitLighting {
	vec4 ambient_color; // rgb: the environment's ambient light colour times its energy, a: how much the sky replaces it (0: no sky).
	vec4 sky; // x: the background energy multiplier, y: IBL exposure normalisation, z: radiance border size, w: its roughest level.
	vec4 sky_rotation_0; // World space direction to the radiance map's, three rows.
	vec4 sky_rotation_1;
	vec4 sky_rotation_2;
	vec4 misc; // x: what emission is scaled by (the camera's emissive exposure normalisation).
	uvec4 counts; // x: directional lights, y: 1 when off screen shading is on, z: omni and spot lights, w: RT_HIT_SHADOWS_*.
	RTHitLight lights[RT_HIT_MAX_LIGHTS];
	RTHitPositional positional[RT_HIT_MAX_POSITIONAL];
}
rt_hit_lighting;

#ifdef USE_RADIANCE_OCTMAP_ARRAY
layout(set = 1, binding = 3) uniform sampler2DArray rt_hit_sky;
#else
layout(set = 1, binding = 3) uniform sampler2D rt_hit_sky;
#endif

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

bool rt_hit_shading_enabled() {
	return rt_hit_lighting.counts.y != 0u;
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

// The world space normal of the triangle hit, facing back along the ray (every surface is traced two sided).
vec3 rt_hit_normal(RTHitEntry p_entry, uint p_primitive, mat4x3 p_object_to_world, vec3 p_ray_direction) {
	vec3 p0 = p_object_to_world * vec4(rt_hit_position(p_entry, rt_hit_index(p_entry, p_primitive * 3u + 0u)), 1.0);
	vec3 p1 = p_object_to_world * vec4(rt_hit_position(p_entry, rt_hit_index(p_entry, p_primitive * 3u + 1u)), 1.0);
	vec3 p2 = p_object_to_world * vec4(rt_hit_position(p_entry, rt_hit_index(p_entry, p_primitive * 3u + 2u)), 1.0);
	vec3 n = cross(p1 - p0, p2 - p0);
	float len = length(n);
	n = len > 0.0 ? n / len : -p_ray_direction;
	return dot(n, p_ray_direction) > 0.0 ? -n : n;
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

// The outgoing light of the surface at p_hit_world, as the last frame's colour buffer would hold it. p_entry is the hit
// table entry (the instance's shader binding table offset). r_shared_visibility carries each directional light's
// visibility from one hit of a pixel to the next under RT_HIT_SHADOWS_SHARED: start it at vec4(-1.0), not traced yet.
vec3 rt_hit_shade(uint p_entry, uint p_primitive, mat4x3 p_object_to_world, vec3 p_hit_world, vec3 p_ray_direction, float p_bias, inout vec4 r_shared_visibility) {
	RTHitEntry entry = rt_hit_table.data[p_entry];
	if (entry.geometry.x == 0u && entry.geometry.y == 0u) {
		return vec3(0.0);
	}
	vec3 n = rt_hit_normal(entry, p_primitive, p_object_to_world, p_ray_direction);
	vec3 albedo = entry.albedo.rgb * rt_hit_textures.data[entry.info.y].rgb;

	vec3 light = rt_hit_ambient(n);
	vec3 origin = p_hit_world + n * p_bias;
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
		float attenuation = rt_hit_omni_attenuation(distance, inv_range, rt_hit_lighting.positional[i].color.a);
		vec4 spot = rt_hit_lighting.positional[i].direction;
		if (spot.w > -1.5) {
			// The scene shader's spot cone.
			float scos = max(dot(-l, spot.xyz), spot.w);
			float rim = max(1e-4, (1.0 - scos) / max(1e-4, 1.0 - spot.w));
			attenuation *= 1.0 - pow(rim, rt_hit_lighting.positional[i].misc.x);
		}
		if (attenuation <= 0.0) {
			continue;
		}
		uint shadow_mask = uint(rt_hit_lighting.positional[i].misc.y);
		if (shadow_mask != 0u && (shadows & RT_HIT_SHADOWS_POSITIONAL) != 0u && !rt_hit_unshadowed(origin, l, max(distance - p_bias, 0.001), shadow_mask)) {
			continue;
		}
		light += rt_hit_lighting.positional[i].color.rgb * (n_dot_l * attenuation * (1.0 / 3.14159265359));
	}
	return albedo * light + entry.emission.rgb * rt_hit_lighting.misc.x;
}
