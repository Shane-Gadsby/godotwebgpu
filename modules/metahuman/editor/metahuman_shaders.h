/**************************************************************************/
/*  metahuman_shaders.h                                                   */
/**************************************************************************/
/*                         This file is part of:                          */
/*                             GODOT ENGINE                               */
/*                        https://godotengine.org                         */
/**************************************************************************/
/* Copyright (c) 2014-present Godot Engine contributors (see AUTHORS.md). */
/* Copyright (c) 2007-2014 Juan Linietsky, Ariel Manzur.                  */
/*                                                                        */
/* Permission is hereby granted, free of charge, to any person obtaining  */
/* a copy of this software and associated documentation files (the        */
/* "Software"), to deal in the Software without restriction, including    */
/* without limitation the rights to use, copy, modify, merge, publish,    */
/* distribute, sublicense, and/or sell copies of the Software, and to     */
/* permit persons to whom the Software is furnished to do so, subject to  */
/* the following conditions:                                              */
/*                                                                        */
/* The above copyright notice and this permission notice shall be         */
/* included in all copies or substantial portions of the Software.        */
/*                                                                        */
/* THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND,        */
/* EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF     */
/* MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. */
/* IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY   */
/* CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT,   */
/* TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE      */
/* SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.                 */
/**************************************************************************/

#pragma once

// Shaders for the MetaHuman materials. They are kept to a few samples each: the target is 90 fps
// on an M1 or a mid-range laptop in a WebGPU export (webgpu_notes/TASKS.md §2.33). Normal maps
// arrive in OpenGL convention: the importer sets `normal_map_invert_y` on Unreal's textures.

namespace MetaHumanShaders {

// Head and body skin. SRMF: R specular (Unreal's scale), G roughness, B metallic (always 0 on skin), A peach fuzz (unused).
inline constexpr const char *SKIN = R"(shader_type spatial;
render_mode blend_mix, depth_draw_opaque, cull_back, diffuse_burley, specular_schlick_ggx, sss_mode_skin, sss_world_radius;

uniform sampler2D base_color_map : source_color, filter_linear_mipmap_anisotropic, repeat_enable;
uniform sampler2D normal_map : hint_normal, filter_linear_mipmap_anisotropic, repeat_enable;
uniform sampler2D srmf_map : hint_default_white, filter_linear_mipmap, repeat_enable;
uniform sampler2D scatter_map : hint_default_white, filter_linear_mipmap, repeat_enable;
uniform sampler2D detail_normal_map : hint_normal, filter_linear_mipmap_anisotropic, repeat_enable;
// Repeats of the pore map per UV unit. The importer sets it from the mesh's UV density so one repeat
// covers the same skin area on every mesh (the body's UVs are ~3.4x coarser than the face's).
uniform float detail_normal_tiling = 32.0;
uniform float detail_normal_strength : hint_range(0.0, 1.0) = 0.5;
// View depth (m) over which the pore detail fades out. Unreal drops it past the face's LOD 0; the
// importer sets these from the mesh's LOD 0 range.
uniform float detail_fade_begin = 0.75;
uniform float detail_fade_end = 1.5;
uniform float specular_scale : hint_range(0.0, 2.0) = 1.0;
uniform float roughness_scale : hint_range(0.0, 2.0) = 1.0;
// The two specular lobes of Unreal's MetaHuman skin profile (SSP_skin_unified): the map's roughness times
// each of these, mixed half and half.
uniform vec2 specular_lobe_roughness = vec2(0.8, 1.1);
uniform float specular_lobe_mix : hint_range(0.0, 1.0) = 0.5;
// How far skin spreads light, in metres (sss_world_radius): the same millimetres at every distance. The
// Scatter map (0.6 to 0.7 on a face) says how much of it each part of the skin gets.
uniform float subsurface_radius : hint_range(0.0, 0.05, 0.0001) = 0.016;
// Transmission: how red light through thin skin is, how much of it, and the depth (m) it fades over (a 4 mm
// ear glows, a 3 cm nose hardly does). The amount is near that of Unreal's MetaHuman profile.
uniform vec3 transmittance_color : source_color = vec3(1.0, 0.22, 0.12);
uniform float transmittance_amount : hint_range(0.0, 1.0) = 0.6;
uniform float transmittance_depth : hint_range(0.001, 0.2, 0.001) = 0.05;
// The ambient and specular occlusion baked into the face's vertex colors at import (Unreal's "Material AO
// Power"), what it never falls below (the inside of the lips shows when the jaw opens), and how much of it
// direct light takes too.
uniform float occlusion_power : hint_range(0.0, 4.0) = 1.0;
uniform float occlusion_floor : hint_range(0.0, 1.0) = 0.2;
uniform float occlusion_light_affect : hint_range(0.0, 1.0) = 0.1;

void fragment() {
	vec4 srmf = texture(srmf_map, UV);
	ALBEDO = texture(base_color_map, UV).rgb;
	// Whiteout blend of the tiling pore normal over the baked one, in tangent space. Both maps are
	// RG-compressed (blue samples as 0), so z is rebuilt from xy.
	vec2 base_xy = texture(normal_map, UV).rg * 2.0 - 1.0;
	vec2 detail_xy = texture(detail_normal_map, UV * detail_normal_tiling).rg * 2.0 - 1.0;
	detail_xy *= detail_normal_strength * (1.0 - smoothstep(detail_fade_begin, detail_fade_end, -VERTEX.z));
	float base_z = sqrt(max(0.0, 1.0 - dot(base_xy, base_xy)));
	float detail_z = sqrt(max(0.0, 1.0 - dot(detail_xy, detail_xy)));
	vec3 n = normalize(vec3(base_xy + detail_xy, base_z * detail_z));
	NORMAL_MAP = n * 0.5 + 0.5;
	// COLOR.r is the occlusion, COLOR.gb the bend of the unoccluded direction (0 for a mesh with no vertex
	// colors, which read as white). The bent normal takes the pores and wrinkles along, and with AO it makes
	// Forward+ occlude reflections too.
	// Clamped: interpolation takes a fully occluded vertex a hair below 0, and pow() of that is NaN.
	AO = mix(occlusion_floor, 1.0, pow(clamp(COLOR.r, 0.0, 1.0), occlusion_power));
	AO_LIGHT_AFFECT = occlusion_light_affect;
	vec2 bend = (COLOR.gb * 2.0 - 1.0) * (1.0 - COLOR.a);
	BENT_NORMAL_MAP = normalize(vec3(n.xy + bend, n.z)) * 0.5 + 0.5;
	ROUGHNESS = clamp(srmf.g * roughness_scale, 0.0, 1.0);
	// Unreal's F0 is 0.08 times its specular, Godot's 0.16 times SPECULAR squared.
	SPECULAR = clamp(sqrt(0.5 * srmf.r) * specular_scale, 0.0, 1.0);
	SPECULAR_LOBES = vec3(specular_lobe_roughness, specular_lobe_mix);
	METALLIC = 0.0;
	float scatter = texture(scatter_map, UV).r;
	SSS_STRENGTH = scatter * subsurface_radius;
	// Light through thin parts (ears, nostrils, fingers) from shadowed lights behind them.
	SSS_TRANSMITTANCE_COLOR = vec4(transmittance_color, transmittance_amount * scatter);
	SSS_TRANSMITTANCE_DEPTH = transmittance_depth;
}
)";

// The wrinkle and blood flow additions to SKIN, for the face's LOD 0 when the region masks are there (see
// `metahuman/materials/wrinkle_masks`). The maps are Unreal's deltas, grey for no change: a wrinkle map adds
// (value - grey) x 4 to the tangent normal, a blood flow map (value - grey) x 0.5 to the sRGB base colour,
// each by how much its regions' masks and weights say. MetaHumanRig writes the weights per character.
inline constexpr const char *SKIN_WRINKLE_UNIFORMS = R"(// The ten region masks (slices 0 to 9 of Unreal's T_head_wm_msk_Array) in an atlas of 4 x 3 tiles. One plain
// texture, not a texture array, because an array cannot be saved by a headless import.
uniform sampler2D wrinkle_masks : filter_linear_mipmap, repeat_disable;
uniform sampler2D wrinkle_normal_1 : filter_linear_mipmap_anisotropic;
uniform sampler2D wrinkle_normal_2 : filter_linear_mipmap_anisotropic;
uniform sampler2D wrinkle_normal_3 : filter_linear_mipmap_anisotropic;
uniform sampler2D wrinkle_color_1 : filter_linear_mipmap_anisotropic;
uniform sampler2D wrinkle_color_2 : filter_linear_mipmap_anisotropic;
uniform sampler2D wrinkle_color_3 : filter_linear_mipmap_anisotropic;
// One weight per mask channel: slots 0-3 and 4 (the lips) are map 1, 5-7 map 2, 8-10 (the lips again) map 3.
instance uniform vec4 wrinkle_0;
instance uniform vec4 wrinkle_1;
instance uniform vec4 wrinkle_2;
instance uniform vec4 wrinkle_3;
instance uniform vec4 wrinkle_4;
instance uniform vec4 wrinkle_5;
instance uniform vec4 wrinkle_6;
instance uniform vec4 wrinkle_7;
instance uniform vec4 wrinkle_8;
instance uniform vec4 wrinkle_9;
instance uniform vec4 wrinkle_10;

)";

// Goes before the pore blend, which it feeds: `base_xy` and `base_z` are the baked normal.
inline constexpr const char *SKIN_WRINKLE_FRAGMENT = R"(	{
		vec4 weights[11] = { wrinkle_0, wrinkle_1, wrinkle_2, wrinkle_3, wrinkle_4, wrinkle_5, wrinkle_6, wrinkle_7,
			wrinkle_8, wrinkle_9, wrinkle_10 };
		const int slices[11] = { 0, 1, 2, 3, 9, 4, 5, 6, 7, 8, 9 };
		const int maps[11] = { 0, 0, 0, 0, 0, 1, 1, 1, 2, 2, 2 };
		// Taken here: the samples below are only made where a weight is set, so an idle face pays nothing.
		vec2 ddx = dFdx(UV);
		vec2 ddy = dFdy(UV);
		vec2 tile = clamp(UV, vec2(0.002), vec2(0.998));
		vec3 amount = vec3(0.0);
		for (int i = 0; i < 11; i++) {
			if (dot(weights[i], vec4(1.0)) > 0.0) {
				amount[maps[i]] += dot(weights[i], textureGrad(wrinkle_masks,
						(tile + vec2(float(slices[i] % 4), float(slices[i] / 4))) * vec2(0.25, 1.0 / 3.0),
						ddx * vec2(0.25, 1.0 / 3.0), ddy * vec2(0.25, 1.0 / 3.0)));
			}
		}
		if (amount.x + amount.y + amount.z > 0.0) {
			const float GREY = 127.0 / 255.0;
			vec3 bend = (textureGrad(wrinkle_normal_1, UV, ddx, ddy).rgb - GREY) * amount.x +
					(textureGrad(wrinkle_normal_2, UV, ddx, ddy).rgb - GREY) * amount.y +
					(textureGrad(wrinkle_normal_3, UV, ddx, ddy).rgb - GREY) * amount.z;
			vec3 blood = (textureGrad(wrinkle_color_1, UV, ddx, ddy).rgb - GREY) * amount.x +
					(textureGrad(wrinkle_color_2, UV, ddx, ddy).rgb - GREY) * amount.y +
					(textureGrad(wrinkle_color_3, UV, ddx, ddy).rgb - GREY) * amount.z;
			// The deltas are in DirectX tangent space, green down.
			vec3 bent = normalize(vec3(base_xy, base_z) + bend * vec3(4.0, -4.0, 4.0));
			base_xy = bent.xy;
			base_z = bent.z;
			vec3 srgb = pow(ALBEDO, vec3(1.0 / 2.2)) + blood * 0.5;
			ALBEDO = pow(clamp(srgb, vec3(0.0), vec3(1.0)), vec3(2.2));
		}
	}
)";

// The line of SKIN that SKIN_WRINKLE_FRAGMENT goes before.
inline constexpr const char *SKIN_DETAIL_Z_LINE = "	float detail_z = ";

// The region pores for SKIN, on the head when Unreal's pore maps are there (see `metahuman/materials/region_pores`),
// after its Scalable Normals material: which of four pore maps each part of the face shows, at what size. The
// neutral map replaces the export's own micro normal in `detail_normal_map`. The head's UVs are the same for
// every MetaHuman, so the masks fit any of them; the body's are not, and it keeps the single pore map.
inline constexpr const char *SKIN_PORE_UNIFORMS = R"(// Unreal's T_Pores_PoreMask: R neutral pores, G vertical (the lips and nose bridge), B horizontal (the upper
// lids and nose bridge), 1 - A the nose's. Lips are what is vertical but not horizontal.
uniform sampler2D pore_type_mask : filter_linear_mipmap, repeat_disable;
uniform sampler2D pore_vertical_map : filter_linear_mipmap_anisotropic, repeat_enable;
uniform sampler2D pore_nose_map : filter_linear_mipmap_anisotropic, repeat_enable;
uniform sampler2D pore_horizontal_map : filter_linear_mipmap_anisotropic, repeat_enable;
// Each map's repeats against the neutral map's (`detail_normal_tiling`) and its strength against
// `detail_normal_strength`, in the order vertical, nose, horizontal. Unreal's defaults.
uniform vec3 pore_tiling = vec3(2.0, 2.0, 3.0);
uniform vec3 pore_strength = vec3(1.0, 1.0, 1.5);
// What the lips multiply the map's roughness and specular by.
uniform float lip_roughness_scale : hint_range(0.0, 2.0) = 1.0;
uniform float lip_specular_scale : hint_range(0.0, 2.0) = 1.0;

)";

// Takes the place of SKIN_DETAIL_LINE. One read of the mask and one of the neutral map everywhere, and one
// more where another pore map applies (two on the nose bridge).
inline constexpr const char *SKIN_PORE_FRAGMENT = R"(	vec4 pore_types = texture(pore_type_mask, UV);
	vec3 pore_weights = vec3(pore_types.g * pore_types.a, 1.0 - pore_types.a, pore_types.b * pore_types.a) * pore_strength;
	float lip = clamp((pore_types.g - pore_types.b) * 2.0, 0.0, 1.0);
	vec2 pore_uv = UV * detail_normal_tiling;
	vec2 pore_ddx = dFdx(pore_uv);
	vec2 pore_ddy = dFdy(pore_uv);
	vec2 detail_xy = (texture(detail_normal_map, pore_uv).rg * 2.0 - 1.0) * pore_types.r * pore_types.a;
	if (pore_weights.x > 0.004) {
		detail_xy += (textureGrad(pore_vertical_map, pore_uv * pore_tiling.x, pore_ddx * pore_tiling.x, pore_ddy * pore_tiling.x).rg * 2.0 - 1.0) * pore_weights.x;
	}
	if (pore_weights.y > 0.004) {
		detail_xy += (textureGrad(pore_nose_map, pore_uv * pore_tiling.y, pore_ddx * pore_tiling.y, pore_ddy * pore_tiling.y).rg * 2.0 - 1.0) * pore_weights.y;
	}
	if (pore_weights.z > 0.004) {
		detail_xy += (textureGrad(pore_horizontal_map, pore_uv * pore_tiling.z, pore_ddx * pore_tiling.z, pore_ddy * pore_tiling.z).rg * 2.0 - 1.0) * pore_weights.z;
	}
)";

// Goes before SKIN_METALLIC_LINE, after ROUGHNESS and SPECULAR are set.
inline constexpr const char *SKIN_LIP_FRAGMENT = R"(	ROUGHNESS = clamp(ROUGHNESS * mix(1.0, lip_roughness_scale, lip), 0.0, 1.0);
	SPECULAR = clamp(SPECULAR * mix(1.0, lip_specular_scale, lip), 0.0, 1.0);
)";

// The lines of SKIN the region pore code replaces and goes before.
inline constexpr const char *SKIN_DETAIL_LINE = "	vec2 detail_xy = texture(detail_normal_map, UV * detail_normal_tiling).rg * 2.0 - 1.0;\n";
inline constexpr const char *SKIN_METALLIC_LINE = "	METALLIC = 0.0;\n";

// Hair darkens the skin near it (metahuman/hair/skin_occlusion): the hairs crossed from the skin along its bent
// normal, in a grid of every groom but without the head, whose own occlusion is baked into COLOR.r. The
// uniforms go with HAIR_GRID, the lines before SKIN_METALLIC_LINE.
inline constexpr const char *SKIN_HAIR_OCCLUSION_UNIFORMS = R"(// What is left of the light is exp(-this x the number of hairs).
uniform float hair_occlusion_density : hint_range(0.0, 10.0) = 3.0;
// How much of that direct light takes too; ambient light takes it all.
uniform float hair_occlusion_light : hint_range(0.0, 1.0) = 0.7;

)";

inline constexpr const char *SKIN_HAIR_OCCLUSION_FRAGMENT = R"(	{
		//HAIR_GRID_FRAGMENT
		vec3 up = normalize(view_to_grid * (NORMAL + TANGENT * bend.x + BINORMAL * bend.y));
		float unhidden = exp(-hair_occlusion_density * hairs_crossed(grid_point, up, 8.0 / max(hair_occlusion_density, 0.01)));
		// AO and AO_LIGHT_AFFECT hold both this and the baked occlusion: direct light keeps the product of
		// what it kept of each.
		float direct = mix(1.0, AO, AO_LIGHT_AFFECT) * mix(1.0, unhidden, hair_occlusion_light);
		AO *= unhidden;
		AO_LIGHT_AFFECT = clamp((1.0 - direct) / max(1.0 - AO, 1e-4), 0.0, 1.0);
	}
)";

// The same for the eye shell, which is unlit: the hair above deepens its shadow.
inline constexpr const char *EYE_HAIR_OCCLUSION_FRAGMENT = R"(	{
		//HAIR_GRID_FRAGMENT
		vec3 up = normalize(view_to_grid * NORMAL);
		float unhidden = exp(-hair_occlusion_density * hairs_crossed(grid_point, up, 8.0 / max(hair_occlusion_density, 0.01)));
		ALPHA = 1.0 - (1.0 - ALPHA) * mix(1.0, unhidden, hair_occlusion_light);
	}
)";

// The scalp under the hair (metahuman/hair/scalp_mask): where strands grow, the head's skin is darker and less
// glossy. The mask is baked from the grooms' roots into the head's UVs; black (no effect) on every other mesh.
inline constexpr const char *SKIN_SCALP_UNIFORMS = R"(// R the scalp's roots, G the brows', 1 where they grow as thickly as most do.
uniform sampler2D scalp_mask : hint_default_black, filter_linear_mipmap, repeat_disable;
// What the skin's color is multiplied by under dense hair: the importer gives the square root of the hair's
// color, about what light that went through hair and back keeps.
uniform vec3 scalp_tint : source_color = vec3(0.45, 0.35, 0.28);
uniform float scalp_darkening : hint_range(0.0, 1.0) = 0.7;
// How much of that the skin under the brows gets: their strands are drawn over it and thin, and at full strength
// each brow read as a painted block.
uniform float scalp_brow_share : hint_range(0.0, 1.0) = 0.2;

)";

inline constexpr const char *SKIN_SCALP_FRAGMENT = R"(	{
		vec2 roots = texture(scalp_mask, UV).rg;
		float covered = max(roots.r, roots.g * scalp_brow_share) * scalp_darkening;
		ALBEDO *= mix(vec3(1.0), scalp_tint, covered);
		ROUGHNESS = mix(ROUGHNESS, max(ROUGHNESS, 0.7), covered);
		SPECULAR *= 1.0 - 0.5 * covered;
	}
)";

// Writing SSS_STRENGTH at all turns on Forward+'s screen-space scattering pass for the material, and
// writing the transmittance costs a shadow map read a light, so the importer drops these lines when
// subsurface scattering is off.
inline constexpr const char *SKIN_SSS_LINES =
		"	float scatter = texture(scatter_map, UV).r;\n"
		"	SSS_STRENGTH = scatter * subsurface_radius;\n"
		"	// Light through thin parts (ears, nostrils, fingers) from shadowed lights behind them.\n"
		"	SSS_TRANSMITTANCE_COLOR = vec4(transmittance_color, transmittance_amount * scatter);\n"
		"	SSS_TRANSMITTANCE_DEPTH = transmittance_depth;\n";

// The line of TEETH the importer drops, like SKIN_SSS_LINES, when subsurface scattering is off.
inline constexpr const char *TEETH_SSS_LINE = "	SSS_STRENGTH = subsurface_radius;\n";

// Eyeball, after Unreal's MetaHuman eye (M_eye_eyeball_unified and the Eye shading model): the cornea is
// the clear coat on the smooth vertex normal; the iris lies flat under it, looked up along the refracted view
// ray, with a soft dark limbal ring. Direct light on the iris takes a normal dished about the eye's axis and a
// caustic, the light the cornea gathers and moves across the iris. Godot has no eye shading model, so light() does that, and
// repeats the built-in clear coat, Burley and GGX terms of scene_forward_lights_inc.glsl for the rest of the
// eyeball: keep them in step. COLOR.r is what the lids and socket leave open and COLOR.gb the eye's axis in
// tangent space, both baked at import.
//
// The caustic is our own fit to a forward ray trace (Arvo, "Backward Ray Tracing", SIGGRAPH 1986 course, for
// the method) of a parallel beam through a spherical cap onto a flat iris: Snell's law at ior 1.41, Fresnel's
// equations for what gets in, divided by the head-on transmission. Corneal radius 7.7 mm and the iris 3.6 mm under
// the top of the cornea are a schematic eye's (Gullstrand, appendix to Helmholtz's Physiological Optics, 1909),
// the limbus radius of 5.85 mm the usual corneal diameter. In iris radii, with q the squared distance from the axis, c the cosine of the
// light from the axis and u the iris point dotted with the light direction, the irradiance for a beam of 1 is
//   E = 0.400 + 0.903 c - 0.808 q^2 + u (0.679 q - 0.521) - 1.473 q c u^2
// against the trace (0 to 75 degrees): iris mean within 5%, RMS 0.12. The caustic is E over the c a flat iris
// would get, and follows cornea_ior by (1 - 1/ior), so an ior of 1 has none.
//
// The white scatters light: SSS_STRENGTH on the sclera, none on the iris, rising across the limbus, so the iris stays
// sharp. It takes the skin's scattering mode, so the lid's skin and the white bleed into each other at the lid
// margin (the screen-space pass mixes only pixels of one mode); the kernel's per-channel shape is therefore the
// skin's (Jimenez et al., "Separable Subsurface Scattering", Computer Graphics Forum 34(6), 2015), red reaching
// furthest, which suits a sclera that passes red far better than blue (Vogel et al., "Optical properties of human
// sclera", Lasers Surg Med 11(4), 1991). The radius is where the kernel ends, well past where most light lands: at
// the default (medium) quality red spreads with an RMS of 0.135 times the radius per axis (worked out from the
// kernel in subsurface_scattering.glsl). The front of the sclera is about half a millimeter thick (0.53 mm at the
// limbus, 0.39 mm at the equator: Olsen et al., "Human sclera: thickness and surface area", Am J Ophthalmol 125(2),
// 1998) over the dark choroid, so light cannot travel far sideways in it: 1.5 mm is a tail of three thicknesses and
// a red RMS of 0.2 mm. No published sclera radius for this kind of kernel was found; between 1.5 and 6 mm the value
// was chosen by eye, the wider ones showing the kernel's taps as steps along the lids in a close-up.
inline constexpr const char *EYE = R"(shader_type spatial;
render_mode blend_mix, depth_draw_opaque, cull_back, diffuse_burley, specular_schlick_ggx, sss_mode_skin, sss_world_radius;

uniform sampler2D sclera_color_map : source_color, filter_linear_mipmap_anisotropic;
uniform sampler2D iris_color_map : source_color, filter_linear_mipmap_anisotropic, repeat_disable;
uniform sampler2D sclera_normal_map : hint_normal, filter_linear_mipmap;
uniform sampler2D iris_normal_map : hint_normal, filter_linear_mipmap, repeat_disable;
uniform sampler2D veins_map : source_color, hint_default_white, filter_linear_mipmap;
uniform float veins_strength : hint_range(0.0, 1.0) = 0.6;
// Unreal flattens the sclera normal (FlattenNormal); at full strength the white reads as crumpled foil.
uniform float sclera_normal_strength : hint_range(0.0, 1.0) = 0.3;
uniform float cornea_roughness : hint_range(0.0, 1.0) = 0.25;
uniform vec2 iris_center = vec2(0.5, 0.5);
uniform float iris_uv_radius = 0.15;
// Half the width of the blend from iris to sclera, and of the dark ring inside the iris, in UV units.
uniform float limbus_width = 0.018;
uniform float limbus_darkness : hint_range(0.0, 1.0) = 0.42;
// The cornea's edge over the white, bluish where it starts to clear.
uniform vec3 limbus_tint : source_color = vec3(0.93, 0.95, 1.0);
uniform float cornea_ior : hint_range(1.0, 2.0) = 1.41;
// How far the iris lies under the top of the cornea, in meters, and the UV units in a meter of eyeball.
uniform float iris_depth : hint_range(0.0, 0.005, 0.0001) = 0.0025;
uniform float uv_per_meter = 27.5;
// How much the iris normal leans to the pupil at the iris's edge.
uniform float iris_dish : hint_range(0.0, 1.0) = 0.25;
uniform float caustic_strength : hint_range(0.0, 2.0) = 1.0;
// The openness (COLOR.r) from which reflections fade in, and at which they are whole.
uniform float open_start : hint_range(0.0, 1.0) = 0.1;
uniform float open_end : hint_range(0.0, 1.0) = 0.65;
uniform float occluded_cornea : hint_range(0.0, 1.0) = 0.15;
// How far the white spreads light, in meters (sss_world_radius).
uniform float subsurface_radius : hint_range(0.0, 0.01, 0.0001) = 0.0015;

varying vec3 v_cornea_normal;
varying vec3 v_iris_normal;
// How far the direct light is the iris's, and the openness.
varying vec2 v_eye;
// The caustic: the eye's axis, the iris point from the axis in iris radii, and the fit's terms that are the
// same for every light (with its strength in w).
varying vec3 v_eye_axis;
varying vec3 v_iris_point;
varying vec4 v_caustic;

void fragment() {
	// The eye's axis, out through the pupil: it turns with the eyeball as the tangent frame does.
	vec2 axis_xy = COLOR.gb * 2.0 - 1.0;
	vec3 axis = normalize(TANGENT * axis_xy.x + BINORMAL * axis_xy.y + NORMAL * sqrt(max(1.0 - dot(axis_xy, axis_xy), 0.0)));
	// The view ray bends at the cornea (Snell) and runs on to the flat iris under it.
	vec2 d0 = UV - iris_center;
	float r0 = length(d0);
	float dome = max(1.0 - r0 * r0 / (iris_uv_radius * iris_uv_radius), 0.0);
	vec3 ray = refract(-VIEW, NORMAL, 1.0 / cornea_ior);
	vec3 lateral = ray - axis * dot(ray, axis);
	// BINORMAL points against UV.y on the eyeball.
	vec2 refraction = vec2(dot(lateral, TANGENT), -dot(lateral, BINORMAL)) / max(-dot(ray, axis), 0.35);
	vec2 d = d0 + refraction * (iris_depth * uv_per_meter * dome);
	float r = length(d) / iris_uv_radius;
	vec2 iris_uv = d / (2.0 * iris_uv_radius) + vec2(0.5);

	float softness = limbus_width / iris_uv_radius;
	float iris = 1.0 - smoothstep(1.0 - softness, 1.0 + softness, r0 / iris_uv_radius);
	float ring = smoothstep(0.66, 0.66 + 1.7 * softness, r);
	float limbus = 1.0 - smoothstep(1.0, 1.0 + 3.0 * softness, r0 / iris_uv_radius);
	vec3 sclera = texture(sclera_color_map, UV).rgb * mix(vec3(1.0), texture(veins_map, UV).rgb, veins_strength);
	sclera *= mix(vec3(1.0), limbus_tint, limbus);
	vec3 iris_color = texture(iris_color_map, iris_uv).rgb * (1.0 - ring * limbus_darkness);
	ALBEDO = mix(sclera, iris_color, iris);
	SSS_STRENGTH = subsurface_radius * (1.0 - limbus);
	vec3 sclera_normal = mix(vec3(0.5, 0.5, 1.0), texture(sclera_normal_map, UV).rgb, sclera_normal_strength);
	vec3 iris_normal = texture(iris_normal_map, iris_uv).rgb;
	NORMAL_MAP = mix(sclera_normal, iris_normal, iris);
	ROUGHNESS = mix(0.45, 0.6, iris);
	// Reflections stop where the lids hide them, or the cornea mirrors the whole sky.
	float open = smoothstep(open_start, open_end, COLOR.r);
	SPECULAR = 0.3 * open;
	CLEARCOAT = mix(occluded_cornea, 1.0, open);
	CLEARCOAT_ROUGHNESS = cornea_roughness;

	// Direct light takes the iris's side of the eye only well inside its edge: blended out to the white, the
	// caustic lights the white's color and rings the iris.
	float iris_lit = 1.0 - smoothstep(1.0 - 2.0 * softness, 1.0, r0 / iris_uv_radius);
	v_eye = vec2(iris_lit, open);
	v_cornea_normal = NORMAL;
	// Direct light: the iris's own detail on its flat plane, leaning in to the pupil.
	vec3 along_u = normalize(TANGENT - axis * dot(TANGENT, axis));
	vec3 along_v = normalize(BINORMAL - axis * dot(BINORMAL, axis));
	vec2 detail = iris_normal.xy * 2.0 - 1.0;
	detail -= vec2(d.x, -d.y) / iris_uv_radius * iris_dish;
	v_iris_normal = normalize(axis + along_u * detail.x + along_v * detail.y);
	v_eye_axis = axis;
	v_iris_point = (along_u * d.x - along_v * d.y) / iris_uv_radius;
	float q = r * r;
	v_caustic = vec4(0.400 - 0.808 * q * q, 0.679 * q - 0.521, -1.473 * q, caustic_strength * (1.0 - 1.0 / cornea_ior) / (1.0 - 1.0 / 1.41));
}

void light() {
	float n_dot_l = max(dot(NORMAL, LIGHT), 0.0);
	float n_dot_v = max(dot(NORMAL, VIEW), 1e-4);
	float coat = mix(occluded_cornea, 1.0, v_eye.y);
	float iris_n_l = max(dot(v_iris_normal, LIGHT), 0.0);
	// The caustic (see above). Below c = 0.25 the division stops, so it stays bounded at grazing light.
	float c = max(dot(v_eye_axis, LIGHT), 0.0);
	float u = dot(v_iris_point, LIGHT);
	float e = v_caustic.x + c * (0.903 + v_caustic.z * u * u) + u * v_caustic.y;
	float caustic = max(1.0 + v_caustic.w * (max(e, 0.0) / max(c, 0.25) - 1.0), 0.0);
	float coat_alpha = mix(0.001, 0.1, cornea_roughness);
	if (LIGHT_IS_AREA) {
		// The cornea mirrors the light as a disc of its solid angle: light() is not given its corners.
		float coat_n_v = max(dot(v_cornea_normal, VIEW), 0.0);
		float coat_fresnel = mix(0.04, 1.0, pow(1.0 - coat_n_v, 5.0)) * coat;
		float radius = sqrt(LIGHT_AREA_DIFFUSE_MULTIPLIER.g / max(n_dot_l, 0.1));
		float off = acos(clamp(dot(reflect(-VIEW, v_cornea_normal), LIGHT), -1.0, 1.0));
		float edge = 2.0 * coat_alpha;
		SPECULAR_LIGHT += (1.0 - smoothstep(radius - edge, radius + edge, off)) * coat_fresnel * LIGHT_COLOR * ATTENUATION * SPECULAR_AMOUNT;
		SPECULAR_LIGHT += LIGHT_AREA_SPECULAR_MULTIPLIER * LIGHT_COLOR * ATTENUATION * SPECULAR_AMOUNT * (1.0 - coat_fresnel);
		DIFFUSE_LIGHT += LIGHT_AREA_DIFFUSE_MULTIPLIER * LIGHT_COLOR * ATTENUATION * (1.0 - coat_fresnel) * mix(1.0, caustic, v_eye.x);
	} else {
		vec3 h = normalize(VIEW + LIGHT);
		float l_dot_h = clamp(dot(LIGHT, h), 0.0, 1.0);
		// The clear coat, on the smooth cornea.
		float coat_n_h = clamp(dot(v_cornea_normal, h), 0.0, 1.0);
		float coat_fresnel = mix(0.04, 1.0, pow(1.0 - l_dot_h, 5.0)) * coat;
		float k = coat_alpha / (1.0 - coat_n_h * coat_n_h + coat_n_h * coat_n_h * coat_alpha * coat_alpha);
		float coat_brdf = k * k / PI * min(0.25 / (l_dot_h * l_dot_h + 1e-4), 65504.0) * coat_fresnel;
		SPECULAR_LIGHT += coat_brdf * max(dot(v_cornea_normal, LIGHT), 0.0) * LIGHT_COLOR * ATTENUATION * SPECULAR_AMOUNT;
		// Burley diffuse; on the iris from its own normal, with the caustic.
		float fd90 = 2.0 * l_dot_h * l_dot_h * ROUGHNESS - 0.5;
		float fd_v = 1.0 + fd90 * pow(1.0 - n_dot_v, 5.0);
		float sclera = fd_v * (1.0 + fd90 * pow(1.0 - n_dot_l, 5.0)) * n_dot_l;
		float iris = fd_v * (1.0 + fd90 * pow(1.0 - iris_n_l, 5.0)) * iris_n_l * caustic;
		DIFFUSE_LIGHT += LIGHT_COLOR * (mix(sclera, iris, v_eye.x) / PI) * ATTENUATION * (1.0 - coat_fresnel);
		// The matte surface's own highlight, which the clear coat all but takes away where the eye is open.
		float dielectric = 0.16 * 0.09 * v_eye.y * v_eye.y;
		float under_coat = clamp(dielectric * (dielectric * (0.941892 - 0.263008 * dielectric) + 0.346479) - 0.0285998, 0.0, 1.0);
		float f0 = mix(dielectric, under_coat, coat);
		float alpha = ROUGHNESS * ROUGHNESS;
		float n_h = clamp(dot(NORMAL, h), 0.0, 1.0);
		float kd = alpha / (1.0 - n_h * n_h + n_h * n_h * alpha * alpha);
		float visibility = 0.5 / mix(2.0 * n_dot_l * n_dot_v, n_dot_l + n_dot_v, alpha);
		float fresnel = f0 + (clamp(f0 * 49.5, 0.0, 1.0) - f0) * pow(1.0 - l_dot_h, 5.0);
		SPECULAR_LIGHT += kd * kd / PI * visibility * fresnel * n_dot_l * LIGHT_COLOR * ATTENUATION * SPECULAR_AMOUNT * (1.0 - coat_fresnel);
	}
}
)";

// The line of EYE the importer drops, like SKIN_SSS_LINES, when the white is not to scatter.
inline constexpr const char *EYE_SSS_LINE = "	SSS_STRENGTH = subsurface_radius * (1.0 - limbus);\n";

// The eye shell, Unreal's eye occlusion mesh: a soft unlit shadow where the lids meet the eyeball,
// which a shadow map cannot resolve. UV.y runs from the upper lid (0) to the lower lid (1).
inline constexpr const char *EYE_OCCLUSION = R"(shader_type spatial;
render_mode blend_mix, depth_draw_never, cull_back, unshaded, shadows_disabled;

uniform vec3 shadow_color : source_color = vec3(0.035, 0.012, 0.008);
// Where in UV.y the shadow fades out below the upper lid and builds up towards the lower one. The lid
// margins are near 0.25 and 0.75; the mesh continues under the lids and over the lower lid's rim.
uniform float top_start : hint_range(0.0, 1.0) = 0.22;
uniform float top_end : hint_range(0.0, 1.0) = 0.55;
uniform float bottom_start : hint_range(0.0, 1.0) = 0.62;
uniform float bottom_end : hint_range(0.0, 1.0) = 0.8;
uniform float opacity : hint_range(0.0, 1.0) = 0.8;

void fragment() {
	float top = 1.0 - smoothstep(top_start, top_end, UV.y);
	// Faded out again over the lower lid's skin, or it draws a dark line there.
	float bottom = smoothstep(bottom_start, bottom_end, UV.y) * (1.0 - smoothstep(bottom_end, 0.95, UV.y));
	ALBEDO = shadow_color;
	ALPHA = max(top, 0.45 * bottom) * opacity;
}
)";

// The lacrimal edge (the tear line): a wet layer that only adds a specular reflection.
inline constexpr const char *WET = R"(shader_type spatial;
render_mode blend_premul_alpha, depth_draw_never, cull_back, specular_schlick_ggx, shadows_disabled;

uniform float roughness : hint_range(0.0, 1.0) = 0.2;
uniform float specular : hint_range(0.0, 1.0) = 0.25;

void fragment() {
	ALBEDO = vec3(0.0);
	ALPHA = 0.0;
	ROUGHNESS = roughness;
	// COLOR.r is what the lids and socket leave open, as on the eyeball.
	SPECULAR = specular * smoothstep(0.1, 0.65, COLOR.r);
}
)";

// Teeth, gums and tongue, one mesh and one material. Teeth mask 001 tells them apart: red covers the
// teeth, alpha the tongue, and blue is the tongue's papillae; the rest is gum and mouth lining.
inline constexpr const char *TEETH = R"(shader_type spatial;
render_mode blend_mix, depth_draw_opaque, cull_back, diffuse_burley, specular_schlick_ggx, sss_world_radius;

uniform sampler2D base_color_map : source_color, filter_linear_mipmap_anisotropic;
uniform sampler2D normal_map : hint_normal, filter_linear_mipmap;
uniform sampler2D mouth_mask_map : hint_default_transparent, filter_linear_mipmap;
// Teeth mask 002, red: depth into the mouth, 1 at the front teeth, 0 down the throat.
uniform sampler2D mouth_depth_map : hint_default_white, filter_linear_mipmap;
uniform float enamel_roughness : hint_range(0.0, 1.0) = 0.25;
uniform float enamel_specular : hint_range(0.0, 1.0) = 0.35;
// How much of the baked shade of the lips and cheeks (COLOR.r) is applied.
uniform float lip_shade : hint_range(0.0, 1.0) = 1.0;
uniform float gum_roughness : hint_range(0.0, 1.0) = 0.25;
uniform float tongue_roughness : hint_range(0.0, 1.0) = 0.45;
uniform float mouth_darkening : hint_range(0.0, 1.0) = 0.85;
// The radius light scatters under the enamel and gums, in metres.
uniform float subsurface_radius : hint_range(0.0, 0.01, 0.0001) = 0.002;

void fragment() {
	float depth = texture(mouth_depth_map, UV).r;
	// The inside of the mouth gets little light; no shadow map resolves that at mouth scale.
	float occlusion = mix(1.0 - mouth_darkening, 1.0, depth * depth);
	vec4 mask = texture(mouth_mask_map, UV);
	// The lips and cheeks shade the teeth towards the corners and under their edges (COLOR.r, baked).
	float shade = mix(1.0, COLOR.r, lip_shade);
	occlusion *= shade;
	ALBEDO = texture(base_color_map, UV).rgb * occlusion;
	NORMAL_MAP = texture(normal_map, UV).rgb;
	SSS_STRENGTH = subsurface_radius;
	ROUGHNESS = mix(mix(gum_roughness, enamel_roughness, mask.r), tongue_roughness + 0.1 * mask.b, mask.a);
	SPECULAR = enamel_specular * occlusion;
	AO = occlusion;
}
)";

// The DNA's eyelash cards. Exports carry no lash texture, so strands are drawn procedurally across
// the card's U and thinned toward its tip along V. They are blended, not alpha-cut: strands a pixel
// or two wide alias badly without MSAA, and the cards are few and small.
inline constexpr const char *EYELASHES = R"(shader_type spatial;
render_mode blend_mix, depth_draw_never, cull_disabled, diffuse_burley, specular_schlick_ggx;

uniform vec3 lash_color : source_color = vec3(0.012, 0.009, 0.008);
uniform float strand_count = 140.0;
uniform float strand_width : hint_range(0.05, 1.0) = 0.45;
uniform float opacity : hint_range(0.0, 1.0) = 0.9;
uniform bool tip_along_v_increasing = true;

void fragment() {
	float along = tip_along_v_increasing ? UV.y : 1.0 - UV.y;
	float cell = fract(UV.x * strand_count);
	float width = strand_width * (1.0 - 0.8 * along);
	// Antialias the strand edge over one pixel's worth of U.
	float aa = max(fwidth(UV.x * strand_count), 1e-4);
	float strand = 1.0 - smoothstep(width * 0.5 - aa, width * 0.5 + aa, abs(cell - 0.5));
	ALBEDO = lash_color;
	ROUGHNESS = 0.45;
	SPECULAR = 0.35;
	ALPHA = strand * opacity * (1.0 - 0.5 * along);
}
)";

// Unreal's default MetaHuman garment material (M_fabric_simpler) as the instances of the default
// shirt and shorts set it up: a knit detail normal over the garment's own, the heathered color,
// roughness from the AO map's green channel, specular that follows the knit's height, and "fuzz",
// which lifts the base color where the cloth turns away from the camera.
inline constexpr const char *CLOTH = R"(shader_type spatial;
render_mode blend_mix, depth_draw_opaque, cull_back, diffuse_lambert, specular_schlick_ggx;

uniform vec3 fabric_color : source_color = vec3(0.79);
uniform vec3 stitch_color : source_color = vec3(0.79);
// Red: occlusion. Green: roughness (white in the default garment).
uniform sampler2D ambient_occlusion_map : hint_default_white, filter_linear_mipmap_anisotropic;
uniform sampler2D stitch_mask_map : hint_default_black, filter_linear_mipmap;
uniform sampler2D normal_map : hint_normal, filter_linear_mipmap_anisotropic;
uniform sampler2D micro_normal_map : hint_normal, filter_linear_mipmap_anisotropic, repeat_enable;
uniform sampler2D micro_height_map : hint_default_black, filter_linear_mipmap_anisotropic, repeat_enable;
// The exporter's "macro_variation" map: the color texture of the yarn (heather), tiled with the knit.
uniform sampler2D heather_map : hint_default_white, filter_linear_mipmap_anisotropic, repeat_enable;
// Zero without a map. Unreal's default shirt blends it to a faint 0.07.
uniform float heather_strength : hint_range(0.0, 1.0) = 0.0;
uniform float micro_scale = 80.0;
uniform float normal_strength = 1.0;
uniform float micro_normal_strength = 1.0;
uniform float roughness : hint_range(0.0, 1.0) = 1.0;
uniform float fuzz_amount : hint_range(0.0, 1.0) = 1.0;
uniform float fuzz_power = 1.8;
uniform float fuzz_exponent = 0.6;

void fragment() {
	vec2 detail_uv = UV * micro_scale;
	vec2 ao = texture(ambient_occlusion_map, UV).rg;
	float stitches = texture(stitch_mask_map, UV).r;
	// The yarn's color relative to its own average (the smallest mip), so the fabric color holds.
	float yarn = (texture(heather_map, detail_uv).r + 0.0001) / (textureLod(heather_map, vec2(0.5), 16.0).r + 0.0001);
	vec3 color = mix(fabric_color * mix(1.0, yarn, heather_strength), stitch_color, stitches);

	// Compressed normal maps sample blue as 0, so z is rebuilt from x and y. The knit is laid over
	// the garment's normal with reoriented normal mapping, as Unreal does.
	vec2 base_xy = (texture(normal_map, UV).rg * 2.0 - 1.0) * normal_strength;
	vec2 micro_xy = (texture(micro_normal_map, detail_uv).rg * 2.0 - 1.0) * micro_normal_strength;
	vec3 t = vec3(base_xy, sqrt(max(1.0 - dot(base_xy, base_xy), 0.0)) + 1.0);
	vec3 u = vec3(-micro_xy, sqrt(max(1.0 - dot(micro_xy, micro_xy), 0.0)));
	vec3 n = normalize(t * (dot(t, u) / max(t.z, 0.001)) - u);
	NORMAL_MAP = n * 0.5 + 0.5;

	vec3 bent = normalize(TANGENT * n.x + BINORMAL * n.y + NORMAL * n.z);
	float grazing = 0.04 + 0.96 * pow(1.0 - clamp(dot(bent, VIEW), 0.0, 1.0), fuzz_power);
	ALBEDO = mix(color, pow(color, vec3(fuzz_exponent)), fuzz_amount * grazing);

	ROUGHNESS = clamp(roughness * ao.g, 0.3, 1.0);
	// Unreal's specular 0.25 to 0.5 by the knit's height (F0 0.02 to 0.04), on Godot's scale.
	SPECULAR = mix(0.354, 0.5, texture(micro_height_map, detail_uv).r);
	AO = ao.r;
}
)";

// A hair fibre shading model (R, TT, TRT and multiple scattering), written from the published papers:
//   Marschner et al., "Light Scattering from Human Hair Fibers", SIGGRAPH 2003 (the factored model,
//     its equations and the lobe shifts and widths of table 1),
//   d'Eon et al., "An Energy-Conserving Hair Reflectance Model", EGSR 2011 (background; we use a plain
//     Gaussian for M_p),
//   Karis, "Physically Based Hair Shading in Unreal", SIGGRAPH 2016 course notes (the closed form
//     azimuthal terms and the multiple scattering approximation).
// Reading a groom's density grid (MetaHumanHairDensity): fibre area per unit volume (1/m), so its integral along
// a ray is the number of hairs the ray crosses. The grid is in the skeleton's rest space and rigid with the
// head; MetaHumanHairShadow gives each mesh the matrix that takes a posed point back there. Takes the place
// of //HAIR_GRID.
inline constexpr const char *HAIR_GRID = R"(
uniform sampler3D hair_density : filter_linear, repeat_disable, hint_default_black;
uniform vec3 hair_grid_origin;
uniform vec3 hair_grid_extent;
instance uniform vec4 hair_head_x = vec4(1.0, 0.0, 0.0, 0.0);
instance uniform vec4 hair_head_y = vec4(0.0, 1.0, 0.0, 0.0);
instance uniform vec4 hair_head_z = vec4(0.0, 0.0, 1.0, 0.0);

// Hairs crossed from a point (relative to the grid's corner) along a direction: ten steps from 3 mm out, the
// first 4 mm long and each 1.3 times the one before (17 cm in all), stopping once there are `enough`.
float hairs_crossed(vec3 from, vec3 direction, float enough) {
	float count = 0.0;
	float step_length = 0.004;
	float t = 0.003;
	for (int i = 0; i < 10; i++) {
		vec3 local = from + direction * (t + 0.5 * step_length);
		if (all(greaterThan(local, vec3(0.0))) && all(lessThan(local, hair_grid_extent))) {
			count += textureLod(hair_density, local / hair_grid_extent, 0.0).r * step_length;
			if (count > enough) {
				break;
			}
		}
		t += step_length;
		step_length *= 1.3;
	}
	return count;
}
)";

// This fragment's point and the way from view directions into the grid's space. Needs HAIR_GRID, goes in
// fragment() (as //HAIR_GRID_FRAGMENT), and declares grid_point and view_to_grid.
inline constexpr const char *HAIR_GRID_FRAGMENT = R"(	mat3 grid_to_model = inverse(mat3(MODEL_MATRIX));
	vec4 grid_posed = vec4(grid_to_model * ((INV_VIEW_MATRIX * vec4(VERTEX, 1.0)).xyz - MODEL_MATRIX[3].xyz), 1.0);
	vec3 grid_point = vec3(dot(hair_head_x, grid_posed), dot(hair_head_y, grid_posed), dot(hair_head_z, grid_posed)) - hair_grid_origin;
	mat3 view_to_grid = transpose(mat3(hair_head_x.xyz, hair_head_y.xyz, hair_head_z.xyz)) * (grid_to_model * mat3(INV_VIEW_MATRIX));
)";

// The strand and shell shaders take it where they say //HAIR_BSDF.
// Strands cast no shadow (cost), so the light lost inside the hair comes from two baked terms: hair_light,
// how deep the point lies under the outer hair, and hair_outward, which turns it away from lights behind.
inline constexpr const char *HAIR_BSDF = R"(
uniform float roughness : hint_range(0.0, 1.0) = 0.4;
// Strength of the first highlight and of the ambient reflection, set by eye: the groom shadows itself far
// more than our two baked terms take away.
uniform float specular : hint_range(0.0, 1.0) = 0.5;
uniform float scatter : hint_range(0.0, 1.0) = 0.35; // Strength of the multiple scattering term.

varying vec3 hair_base;
varying vec3 hair_tangent; // Root to tip, as Marschner's u.
varying vec3 hair_outward;
varying float hair_light;
#ifdef HAIR_DENSITY_SHADOW
//HAIR_GRID
// The light left after the hairs it crosses is exp(-this x their number) (Lokovic and Veach, Deep Shadow Maps,
// 2000: what gets through many thin occluders falls off exponentially).
uniform float self_shadow_density : hint_range(0.0, 4.0) = 1.0;
varying vec3 hair_grid_point;
// The view to grid matrix as its first two columns: it only turns and scales evenly, so the third follows. The web
// has room for 28 vectors of varyings, the engine's own included, and these shaders use them all. For the same
// reason hair_light carries here the share of direct light a surface standing in for many strands gives back.
varying vec3 hair_grid_x;
varying vec3 hair_grid_y;

// Hairs between this fragment and the light.
float hair_count_towards_light(vec3 light) {
	vec3 in_grid = mat3(hair_grid_x, hair_grid_y, cross(hair_grid_x, hair_grid_y) * inversesqrt(dot(hair_grid_x, hair_grid_x))) * light;
	return hairs_crossed(hair_grid_point, normalize(in_grid), 8.0 / max(self_shadow_density, 0.01));
}
#endif

// Marschner's M_p: a normalised Gaussian of the half angle about the lobe's shift.
float longitudinal(float theta_h, float shift, float width) {
	float x = (theta_h - shift) / width;
	return exp(-0.5 * x * x) / (width * sqrt(2.0 * PI));
}

// Schlick's Fresnel for an index of refraction of 1.55.
float fresnel(float cosine) {
	const float f0 = 0.04652;
	float m = 1.0 - clamp(cosine, 0.0, 1.0);
	return f0 + (1.0 - f0) * m * m * m * m * m;
}

void light() {
	vec3 u = hair_tangent;
	float sin_i = clamp(dot(u, LIGHT), -1.0, 1.0);
	float sin_r = clamp(dot(u, VIEW), -1.0, 1.0);
	float theta_i = asin(sin_i);
	float theta_r = asin(sin_r);
	float theta_h = 0.5 * (theta_i + theta_r);
	float cos_d = max(cos(0.5 * (theta_r - theta_i)), 0.1);
	// The relative azimuth, from both directions projected on the normal plane.
	vec3 across_i = LIGHT - sin_i * u;
	vec3 across_r = VIEW - sin_r * u;
	float cos_phi = clamp(dot(across_i, across_r) / sqrt(max(dot(across_i, across_i) * dot(across_r, across_r), 1e-6)), -1.0, 1.0);
	float cos_half_phi = sqrt(0.5 + 0.5 * cos_phi);

	// Marschner table 1: R shifts 5 to 10 degrees to the root and is 5 to 10 wide; TT shifts by minus
	// half of that and is half as wide; TRT by minus three halves and is twice as wide.
	float shift = radians(-7.5);
	float width = radians(mix(5.0, 10.0, clamp(roughness, 0.0, 1.0)));
	float m_r = longitudinal(theta_h, shift, width);
	float m_tt = longitudinal(theta_h, -0.5 * shift, 0.5 * width);
	float m_trt = longitudinal(theta_h, -1.5 * shift, 2.0 * width);

	vec3 color = max(hair_base, vec3(1e-5));

	// R (Karis, slide 20).
	float n_r = 0.25 * cos_half_phi * fresnel(sqrt(clamp(0.5 + 0.5 * dot(LIGHT, VIEW), 0.0, 1.0)));

	// TT (Karis, slides 25 to 29).
	float eta_prime = 1.19 / cos_d + 0.36 * cos_d;
	float a = 1.0 / eta_prime;
	float h_tt = (1.0 + a * (0.6 - 0.8 * cos_phi)) * cos_half_phi;
	float f_tt = fresnel(cos_d * sqrt(clamp(1.0 - h_tt * h_tt, 0.0, 1.0)));
	vec3 t_tt = pow(color, vec3(sqrt(clamp(1.0 - h_tt * h_tt * a * a, 0.0, 1.0)) / (2.0 * cos_d)));
	vec3 n_tt = (1.0 - f_tt) * (1.0 - f_tt) * exp(-3.65 * cos_phi - 3.98) * t_tt;

	// TRT (Karis, slide 32).
	const float h_trt = 0.8660254;
	float f_trt = fresnel(cos_d * sqrt(1.0 - h_trt * h_trt));
	vec3 n_trt = (1.0 - f_trt) * (1.0 - f_trt) * f_trt * exp(17.0 * cos_phi - 16.78) * pow(color, vec3(0.8 / cos_d));

	// Marschner's equations 1 and 8: the lobes over cos^2 theta_d, under the light's cos theta_i.
	float projected = cos(theta_i) / (cos_d * cos_d);
	vec3 r = vec3(m_r * n_r * projected * clamp(SPECULAR_AMOUNT, 0.0, 1.0) * specular * 0.8);
	vec3 tt = m_tt * n_tt * projected;
	vec3 trt = m_trt * n_trt * projected;

#ifdef HAIR_DENSITY_SHADOW
	float shadow = exp(-self_shadow_density * hair_count_towards_light(LIGHT));
#else
	float shadow = hair_light;
#endif
	// Multiple scattering (Karis, slide 39): a normal made up from the view and the strand, and the
	// colour saturating as less light gets through.
	vec3 n = VIEW - u * sin_r;
	n *= inversesqrt(max(dot(n, n), 1e-8));
	float luma = max(dot(color, vec3(0.2126, 0.7152, 0.0722)), 1e-5);
	vec3 multiple = sqrt(color) * max(dot(n, LIGHT) + 1.0, 0.0) / (4.0 * PI) *
			pow(color / luma, vec3(1.0 - clamp(shadow, 0.0, 0.999))) * scatter;

#ifdef HAIR_DENSITY_SHADOW
	// The grid holds the groom and the head, so it says what each light loses on the way, TT included.
	SPECULAR_LIGHT += (r + trt + multiple + tt) * LIGHT_COLOR * ATTENUATION * shadow * hair_light;
#else
	// Our own stand-in for the groom shadowing itself: a light behind the head reaches the strands
	// facing away from it only through the hair. TT is that light, so it is left alone.
	float facing = mix(0.2, 1.0, smoothstep(-0.6, 0.6, dot(hair_outward, LIGHT)));
	SPECULAR_LIGHT += ((r + trt + multiple) * facing + tt) * LIGHT_COLOR * ATTENUATION * hair_light;
#endif
}
)";

// Groom strands as camera-facing ribbons; see MetaHumanHair::build_strands() for the vertex layout. Each
// ribbon is at least min_pixel_width wide, and its coverage is the true width over the drawn width.
// The importer builds its variants by putting #define lines in front of the render modes:
//   (none)        blended: brows, lashes, fuzz and short face grooms; Godot's standard lighting.
//   HAIR_SCALP    the hair model, opaque; with HAIR_HASHED hashed alpha (for TAA), else solid.
inline constexpr const char *HAIR_STRANDS = R"(
#ifndef HAIR_SCALP
render_mode blend_mix, depth_draw_never, cull_disabled, diffuse_lambert_wrap, specular_schlick_ggx;
#else
render_mode blend_mix, depth_draw_opaque, cull_disabled, diffuse_lambert_wrap, specular_schlick_ggx;
#endif

uniform float max_width = 0.0001;
uniform float width_scale = 1.0;
uniform float root_scale = 1.0;
uniform float tip_scale = 0.5;
uniform float min_pixel_width = 1.0;
uniform vec3 hair_color : source_color = vec3(0.02, 0.015, 0.01);
uniform vec3 root_color : source_color = vec3(0.02, 0.015, 0.01);
uniform vec3 tip_color : source_color = vec3(0.02, 0.015, 0.01);
// The two ends of the manifest's variation ramp, picked per strand, as colours around hair_color.
uniform vec3 variation_a : source_color = vec3(0.02, 0.015, 0.01);
uniform vec3 variation_b : source_color = vec3(0.02, 0.015, 0.01);
// Ramps with stops between their ends: row 0 root to tip, row 1 variation, linear colour.
uniform sampler2D ramp_map : filter_linear, repeat_disable;
uniform bool use_ramp_map = false;
// MetaHuman greys hair by giving this share of the strands the white colour.
uniform float white_amount : hint_range(0.0, 1.0) = 0.0;
uniform vec3 white_color : source_color = vec3(0.5, 0.48, 0.45);
uniform float use_groom_color = 0.0;
uniform float opacity : hint_range(0.0, 1.0) = 1.0;
// Coverage of a sub-pixel strand is width / pixel; raised to this power. 1 is physically right, but
// one blended pass of strands that thin reads far lighter than the groom does with temporal
// accumulation, so brows and lashes default to 0.5.
uniform float coverage_exponent : hint_range(0.1, 1.0) = 0.6;
// Brows and lashes lie within a fraction of a millimeter of the skin; pulled this far toward the
// camera they stop depth-fighting it (seen as stipple at portrait distance).
uniform float depth_offset = 0.0005;
// Strands in the shadow map are drawn this much wider than they are, standing in for the clumped
// strands a decimated groom leaves out.
uniform float shadow_width_scale = 2.0;
uniform float root_darkening : hint_range(0.0, 1.0) = 1.0;
#ifdef HAIR_DENSITY_SHADOW
// How far out of the hair the scene's shadow maps are looked up, so that the shell casting the hair's shadow
// (which every strand lies inside) doesn't black the strands out: the grid does the hair's own shadow.
uniform float shadow_receive_offset : hint_range(0.0, 0.1, 0.001) = 0.01;
#endif

// How much deeper the hair's own shadow is than the baked depth gives.
uniform float self_shadow : hint_range(0.5, 4.0) = 2.0;
varying float v_coverage;
varying float v_t;
varying float v_seed;
varying float v_depth_light;
varying vec3 v_groom_color;
varying vec3 v_outward;

#ifdef HAIR_SCALP
// Thinning with distance, after the stochastic simplification of R. Cook, J. Halstead, M. Planck and D. Ryu,
// "Stochastic simplification of aggregate detail", ACM Transactions on Graphics 26(3), SIGGRAPH 2007:
// elements are left out in a fixed random order, the ones that stay are scaled up by the share left out to
// keep the covered area, and each one shrinks away instead of vanishing. From thin_begin to thin_end this set
// goes down to the thin_keep of its strands that make up the next, further set, which then takes over unseen.
// Distances are as the visibility ranges are authored; CUSTOM1.x is the strand's place in the order.
uniform float thin_begin = 0.0;
uniform float thin_end = 0.0;
uniform float thin_keep = 1.0;
uniform vec3 thin_center = vec3(0.0);
// From MetaHumanRig: xyz how far the head has carried thin_center from rest (skeleton space), w the factor
// its ranges are divided by (the screen's size).
instance uniform vec4 thin_view = vec4(0.0, 0.0, 0.0, 1.0);
const float THIN_SHRINK = 0.05;

//HAIR_BSDF
#else
uniform float roughness : hint_range(0.0, 1.0) = 0.4;
uniform float specular : hint_range(0.0, 1.0) = 0.3;
// 1 lights the strand by the mesh's normal (the skin's, on fuzz) instead of the ribbon's.
uniform float surface_light : hint_range(0.0, 1.0) = 0.0;
#endif

// Hair simulation (MetaHumanHairSimulator): per guide point, how far it moved from where skinning
// puts it, in skeleton space; CUSTOM0 = (guide a, guide b, weight of a, position along the guide).
uniform sampler2D guide_offsets : hint_default_black, filter_nearest, repeat_disable;
uniform int guide_point_count = 0;

vec3 guide_offset(float p_guide, float p_t) {
	float x = clamp(p_t, 0.0, 1.0) * float(guide_point_count - 1);
	int i = int(floor(x));
	int j = min(i + 1, guide_point_count - 1);
	vec3 a = texelFetch(guide_offsets, ivec2(i, int(p_guide)), 0).xyz;
	vec3 b = texelFetch(guide_offsets, ivec2(j, int(p_guide)), 0).xyz;
	return mix(a, b, x - float(i));
}

vec3 simulated_offset(vec4 p_binding) {
	if (guide_point_count < 2) {
		return vec3(0.0);
	}
	return mix(guide_offset(p_binding.y, p_binding.w), guide_offset(p_binding.x, p_binding.w), p_binding.z);
}

void vertex() {
	VERTEX += simulated_offset(CUSTOM0);
	// The mesh's normal is the way out of the hair at this point (not the ribbon's facing).
	v_outward = NORMAL;
	// Worked in world space (camera facing, pixel width), applied in model space: VERTEX here is the
	// skinned point, relative to the skeleton.
	mat3 to_world = mat3(MODEL_MATRIX);
	vec3 world = (MODEL_MATRIX * vec4(VERTEX, 1.0)).xyz;
	vec3 t = normalize(to_world * TANGENT);
	// In a shadow pass the "camera" is the light's, often orthographic: face its view axis, and keep the
	// true width (the pixel clamp below is for the screen; there it would make giant shadow casters).
	vec3 to_camera = IN_SHADOW_PASS ? normalize(INV_VIEW_MATRIX[2].xyz) : normalize(CAMERA_POSITION_WORLD - world);
	vec3 side = cross(t, to_camera);
	float side_length = length(side);
	side = side_length > 1e-5 ? side / side_length : normalize(cross(t, vec3(0.0, 1.0, 0.0)));
	float width = UV2.x * max_width * width_scale * mix(root_scale, tip_scale, UV.y);
	// What is left of a strand the thinning is taking out: 0 collapses it to nothing.
	float presence = 1.0;
#ifdef HAIR_SCALP
	// Not in a shadow pass, whose camera is the light's: the ribbons cast only for the strand pass
	// (MetaHumanStrandHair), and then as the whole set.
	if (thin_end > thin_begin && !IN_SHADOW_PASS) {
		float set_distance = distance(CAMERA_POSITION_WORLD, (MODEL_MATRIX * vec4(thin_center + thin_view.xyz, 1.0)).xyz) * thin_view.w;
		float thinned = clamp((set_distance - thin_begin) / (thin_end - thin_begin), 0.0, 1.0);
		float limit = mix(1.0 + THIN_SHRINK, thin_keep, thinned);
		presence = CUSTOM1.x < thin_keep ? 1.0 : clamp((limit - CUSTOM1.x) / THIN_SHRINK, 0.0, 1.0);
		// thin_keep 0 is the handover to the shell, which covers for the strands that go.
		width /= thin_keep > 0.0 ? mix(1.0, thin_keep, thinned) : 1.0;
	}
#endif
	float depth = max(distance(CAMERA_POSITION_WORLD, world), 1e-3);
	// abs(): the projection's Y can be flipped, making [1][1] negative.
	float pixel = depth * 2.0 / (abs(PROJECTION_MATRIX[1][1]) * VIEWPORT_SIZE.y);
	float drawn = IN_SHADOW_PASS ? width * shadow_width_scale : max(width, pixel * min_pixel_width);
	v_coverage = clamp(width / drawn, 0.0, 1.0);
	mat3 to_model = inverse(to_world);
	VERTEX += to_model * (side * (UV.x - 0.5) * drawn * presence + to_camera * depth_offset);
	vec3 n = normalize(cross(side, t));
	n = dot(n, to_camera) < 0.0 ? -n : n;
	NORMAL = normalize(to_model * n);
	TANGENT = normalize(to_model * t);
	BINORMAL = normalize(to_model * side);
	v_t = UV.y;
	v_seed = UV2.y;
	v_depth_light = COLOR.a;
	v_groom_color = COLOR.rgb;
}

vec3 strand_color(float p_t, float p_seed) {
	vec3 base = mix(root_color, tip_color, p_t);
	vec3 variation = mix(variation_a, variation_b, p_seed);
	if (use_ramp_map) {
		base = textureLod(ramp_map, vec2(p_t * (63.0 / 64.0) + 0.5 / 64.0, 0.25), 0.0).rgb;
		variation = textureLod(ramp_map, vec2(p_seed * (63.0 / 64.0) + 0.5 / 64.0, 0.75), 0.0).rgb;
	}
	base = max(base + variation - hair_color, vec3(0.0));
	// A second random per strand, so greying does not follow the variation ramp.
	if (fract(p_seed * 617.0 + 0.37) < white_amount) {
		base = white_color;
	}
	return mix(base, v_groom_color, use_groom_color);
}

void fragment() {
	vec3 base = strand_color(v_t, v_seed);
	// Strands near the scalp sit under the rest of the hair and get less light.
	float root_light = mix(root_darkening, 1.0, smoothstep(0.0, 0.35, v_t));
#ifdef HAIR_SCALP
	hair_base = base;
	hair_tangent = normalize(TANGENT);
	hair_outward = normalize((VIEW_MATRIX * (MODEL_MATRIX * vec4(v_outward, 0.0))).xyz);
	hair_light = pow(v_depth_light, self_shadow) * root_light;
	// Ambient light sees the square root of the colour, as the multiple scattering term does.
	ALBEDO = sqrt(base) * scatter;
	AO = hair_light;
	ROUGHNESS = roughness;
	SPECULAR = specular * 0.4 * v_depth_light;
#ifdef HAIR_DENSITY_SHADOW
	//HAIR_GRID_FRAGMENT
	hair_grid_point = grid_point;
	hair_grid_x = view_to_grid[0];
	hair_grid_y = view_to_grid[1];
	hair_light = 1.0;
	LIGHT_VERTEX = VERTEX + hair_outward * shadow_receive_offset;
#endif
#else
	if (surface_light > 0.0) {
		NORMAL = normalize(mix(NORMAL, normalize((VIEW_MATRIX * (MODEL_MATRIX * vec4(v_outward, 0.0))).xyz), surface_light));
	}
	ALBEDO = base * root_light;
	AO = root_light;
	ROUGHNESS = max(roughness, 0.5);
	SPECULAR = specular;
#endif
	ANISOTROPY = 0.6;
#ifndef HAIR_SCALP
	// clamp() before pow(): grooms taper to a width of exactly 0 at the tip (Ava's eyelashes do), so
	// v_coverage is 0 at those vertices and interpolates to about -1e-9 at some pixels beside them.
	// pow() of a negative is undefined; NVIDIA computes NaN, and one NaN pixel turns into a black
	// hexagon the size of the DOF blur (webgpu_notes/TASKS.md §3).
	ALPHA = pow(clamp(v_coverage, 0.0, 1.0), coverage_exponent) * opacity * (1.0 - 0.6 * smoothstep(0.7, 1.0, v_t));
#elif defined(HAIR_HASHED)
	ALPHA = pow(clamp(v_coverage, 0.0, 1.0), coverage_exponent);
	ALPHA_HASH_SCALE = 1.0;
#endif
}
)";

// shadow_offset of the shadows-only hair shell (below), in meters. webgpu_tests/shadow_penumbra reads it.
inline constexpr float HAIR_SHADOW_OFFSET = 0.03f;

// A groom baked to one opaque mesh (MetaHumanHair::build_shell): TANGENT follows the strands, lit by the
// same hair model as the strands; a fine noise across the flow draws strands.
inline constexpr const char *HAIR_SHELL = R"(
render_mode blend_mix, depth_draw_opaque, cull_disabled, diffuse_lambert_wrap, specular_schlick_ggx;

uniform vec3 hair_color : source_color = vec3(0.02, 0.015, 0.01);
uniform float white_amount : hint_range(0.0, 1.0) = 0.0;
uniform vec3 white_color : source_color = vec3(0.5, 0.48, 0.45);
uniform float use_groom_color = 0.0;
uniform float strand_frequency = 350.0;
uniform float strand_contrast : hint_range(0.0, 1.0) = 0.2;
// The light the shell gives back against the strands' average: they shade each other, a surface does not.
uniform float shell_light : hint_range(0.0, 1.0) = 0.4;
// Where the shell takes over from the strands it appears lock by lock, between these distances (measured as
// the strand thinning in HAIR_STRANDS measures them; the same stochastic coverage, here by discarding). Cut
// out rather than faded, so that it stays in the depth prepass.
uniform float appear_begin = 0.0;
uniform float appear_end = 0.0;
uniform vec3 thin_center = vec3(0.0);
instance uniform vec4 thin_view = vec4(0.0, 0.0, 0.0, 1.0);
#ifdef HAIR_DENSITY_SHADOW
// The same for direct light, over what the grid lets through to the shell.
uniform float shell_direct_light : hint_range(0.0, 2.0) = 0.7;
#endif

// No varyings of its own: the shell and the ribbons are at WebGPU's limit with the hair's shadows.
varying vec3 v_position;
varying vec3 v_binormal;
varying vec3 v_groom_color;
//HAIR_BSDF
float hash(float p) {
	return fract(sin(p * 12.9898) * 43758.5453);
}

float strand_noise(float x) {
	float i = floor(x);
	return mix(hash(i), hash(i + 1.0), smoothstep(0.0, 1.0, fract(x)));
}

// An even number from 0 to 1 per clump.
float lock_hash(vec3 p) {
	vec3 cell = mod(floor(p), 289.0);
	return fract(sin(dot(cell, vec3(12.9898, 78.233, 37.719))) * 43758.5453);
}

// Hair simulation (MetaHumanHairSimulator): per guide point, how far it moved from where skinning
// puts it, in skeleton space; CUSTOM0 = (guide a, guide b, weight of a, position along the guide).
uniform sampler2D guide_offsets : hint_default_black, filter_nearest, repeat_disable;
uniform int guide_point_count = 0;

vec3 guide_offset(float p_guide, float p_t) {
	float x = clamp(p_t, 0.0, 1.0) * float(guide_point_count - 1);
	int i = int(floor(x));
	int j = min(i + 1, guide_point_count - 1);
	vec3 a = texelFetch(guide_offsets, ivec2(i, int(p_guide)), 0).xyz;
	vec3 b = texelFetch(guide_offsets, ivec2(j, int(p_guide)), 0).xyz;
	return mix(a, b, x - float(i));
}

vec3 simulated_offset(vec4 p_binding) {
	if (guide_point_count < 2) {
		return vec3(0.0);
	}
	return mix(guide_offset(p_binding.y, p_binding.w), guide_offset(p_binding.x, p_binding.w), p_binding.z);
}

// Meters away from the light that the shell is drawn in shadow passes. The importer sets it on the
// shadows-only copy that casts the strands' shadow: the closed volume lies right on the skin at the roots,
// and without this it shades the face wherever the light's depth bias is small (a short shadow distance).
uniform float shadow_offset = 0.0;

void vertex() {
	VERTEX += simulated_offset(CUSTOM0);
	v_position = VERTEX;
	v_binormal = cross(NORMAL, TANGENT.xyz);
	v_groom_color = COLOR.rgb;
	if (IN_SHADOW_PASS && shadow_offset > 0.0) {
		// The sun's shadow camera is orthographic: every ray runs along its view axis.
		vec3 world = (MODEL_MATRIX * vec4(VERTEX, 1.0)).xyz;
		vec3 to_light = PROJECTION_MATRIX[3][3] > 0.5 ? INV_VIEW_MATRIX[2].xyz : CAMERA_POSITION_WORLD - world;
		VERTEX -= inverse(mat3(MODEL_MATRIX)) * normalize(to_light) * shadow_offset;
	}
}

void fragment() {
	// Never in a shadow: the shadows are those of the whole shell.
	if (appear_end > appear_begin && !IN_SHADOW_PASS) {
		float set_distance = distance(CAMERA_POSITION_WORLD, (MODEL_MATRIX * vec4(thin_center + thin_view.xyz, 1.0)).xyz) * thin_view.w;
		float appear = clamp((set_distance - appear_begin) / (appear_end - appear_begin), 0.0, 1.0);
		// Clumps about 8 mm across and three times as long, hanging as hair does.
		if (appear < 1.0 && lock_hash((v_position - thin_view.xyz) * vec3(125.0, 40.0, 125.0)) >= appear) {
			discard;
		}
	}
	// The across-the-strands coordinate is taken per fragment: per vertex it changes by many strands
	// across a triangle and interpolates into a maze.
	// Not normalize(): a vertex whose TANGENT runs along its NORMAL has no binormal, and normalize() of a
	// zero vector is NaN, which an opaque pass writes straight into the color buffer.
	float across = dot(v_position, v_binormal * inversesqrt(max(dot(v_binormal, v_binormal), 1e-20))) * strand_frequency;
	// Fade the fine strands out where they get finer than a pixel or two; they alias into a maze.
	float fine_detail = clamp(1.5 - fwidth(across), 0.0, 1.0);
	float fine = mix(0.5, strand_noise(across), fine_detail);
	float coarse = strand_noise(across * 0.17 + 31.0);
	float strands = mix(fine, coarse, 0.4);
	vec3 base = mix(mix(hair_color, white_color, white_amount), v_groom_color, use_groom_color);
	hair_base = base * (1.0 - strand_contrast + strand_contrast * 2.0 * strands);
	// The back face, seen through a gap at the hairline, is lit like the front one.
	vec3 outward = FRONT_FACING ? NORMAL : -NORMAL;
	NORMAL = outward;
	hair_outward = outward;
	hair_tangent = normalize(TANGENT);
	// The noise stays out of the light's direction: on a lumpy surface it drew zigzags.
	hair_light = shell_light * (0.85 + 0.3 * coarse);
	ALBEDO = sqrt(hair_base) * scatter;
	AO = hair_light;
#ifdef HAIR_DENSITY_SHADOW
	//HAIR_GRID_FRAGMENT
	// The shell lies a little inside the hair's outline: count from just outside it.
	hair_grid_point = grid_point + view_to_grid * outward * 0.006;
	hair_grid_x = view_to_grid[0];
	hair_grid_y = view_to_grid[1];
	hair_light = shell_direct_light * (0.85 + 0.3 * coarse);
#endif
	// A surface gathers into one patch what thousands of strands spread out.
	ROUGHNESS = max(roughness, 0.55);
	SPECULAR = specular * 0.2;
}
)";

} // namespace MetaHumanShaders
