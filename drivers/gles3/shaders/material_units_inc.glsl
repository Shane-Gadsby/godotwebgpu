// A shader stage is given at most MAX_TEXTURE_UNITS textures (Config::texture_sample_budget: 15 in WebGL 2 on Windows). The renderer's own
// textures have units above the materials' (see Config::renderer_texture_unit_end), so units never collide, but a program
// whose material and renderer textures add up to more would not link. MATERIAL_TEXTURE_UNITS (only defined for materials
// which could get there) is the material's own textures, with the screen, depth and global uniform textures its code reads.
// Shadow maps come first (the rasterizer lights no more of them in the base pass than fit), then each feature this program
// has, in this order, for as long as it fits. What does not fit is left out of the program.
#ifdef MATERIAL_TEXTURE_UNITS

#if defined(BASE_SHADOW_SUN) || (defined(USE_ADDITIVE_LIGHTING) && !defined(MODE_UNSHADED))
#define UNITS_SHADOW 1 // The sun's shadow, or the map of an additive pass.
#else
#define UNITS_SHADOW 0
#endif
#ifdef BASE_OMNI_SHADOWS_1
#define UNITS_OMNI_1 1
#else
#define UNITS_OMNI_1 0
#endif
#ifdef BASE_OMNI_SHADOWS_2
#define UNITS_OMNI_2 2
#else
#define UNITS_OMNI_2 0
#endif
#ifdef BASE_OMNI_SHADOWS_4
#define UNITS_OMNI_4 4
#else
#define UNITS_OMNI_4 0
#endif
#ifdef BASE_OMNI_SHADOWS_8
#define UNITS_OMNI_8 8
#else
#define UNITS_OMNI_8 0
#endif
#ifdef BASE_SPOT_SHADOWS_1
#define UNITS_SPOT_1 1
#else
#define UNITS_SPOT_1 0
#endif
#ifdef BASE_SPOT_SHADOWS_2
#define UNITS_SPOT_2 2
#else
#define UNITS_SPOT_2 0
#endif
#ifdef BASE_SPOT_SHADOWS_4
#define UNITS_SPOT_4 4
#else
#define UNITS_SPOT_4 0
#endif
#ifdef BASE_SPOT_SHADOWS_8
#define UNITS_SPOT_8 8
#else
#define UNITS_SPOT_8 0
#endif
#define UNITS_0 (MATERIAL_TEXTURE_UNITS + UNITS_SHADOW + UNITS_OMNI_1 + UNITS_OMNI_2 + UNITS_OMNI_4 + UNITS_OMNI_8 + UNITS_SPOT_1 + UNITS_SPOT_2 + UNITS_SPOT_4 + UNITS_SPOT_8)

// The sky's radiance.
#if defined(USE_RADIANCE_MAP) && UNITS_0 < MAX_TEXTURE_UNITS
#define UNITS_1 (UNITS_0 + 1)
#else
#undef USE_RADIANCE_MAP
#define UNITS_1 UNITS_0
#endif

// Lightmaps and their shadowmasks.
#if defined(USE_LIGHTMAP) && !defined(DISABLE_LIGHTMAP) && UNITS_1 + 2 <= MAX_TEXTURE_UNITS
#define UNITS_2 (UNITS_1 + 2)
#else
#ifdef USE_LIGHTMAP
#define DISABLE_LIGHTMAP
#endif
#define UNITS_2 UNITS_1
#endif

// Reflection probes: one texture for the first, or for all of them from the atlas.
#if !defined(DISABLE_REFLECTION_PROBE) && UNITS_2 < MAX_TEXTURE_UNITS
#define UNITS_3 (UNITS_2 + 1)
#else
#ifndef DISABLE_REFLECTION_PROBE
#define DISABLE_REFLECTION_PROBE
#endif
#define UNITS_3 UNITS_2
#endif

// The second probe.
#if defined(SECOND_REFLECTION_PROBE) && !defined(DISABLE_REFLECTION_PROBE) && !defined(REFLECTION_PROBE_ARRAY) && UNITS_3 < MAX_TEXTURE_UNITS
#define UNITS_4 (UNITS_3 + 1)
#else
#ifndef REFLECTION_PROBE_ARRAY
#undef SECOND_REFLECTION_PROBE
#endif
#define UNITS_4 UNITS_3
#endif

// Area light tables.
#if !defined(DISABLE_LIGHT_AREA) && UNITS_4 + 2 <= MAX_TEXTURE_UNITS
#define UNITS_5 (UNITS_4 + 2)
#else
#ifndef DISABLE_LIGHT_AREA
#define DISABLE_LIGHT_AREA
#endif
#define UNITS_5 UNITS_4
#endif

// Ambient occlusion.
#if defined(USE_SSAO) && UNITS_5 < MAX_TEXTURE_UNITS
#define UNITS_6 (UNITS_5 + 1)
#else
#undef USE_SSAO
#define UNITS_6 UNITS_5
#endif

// Volumetric fog.
#if defined(USE_VOLUMETRIC_FOG) && UNITS_6 < MAX_TEXTURE_UNITS
#define UNITS_7 (UNITS_6 + 1)
#else
#undef USE_VOLUMETRIC_FOG
#define UNITS_7 UNITS_6
#endif

// Decals and light projectors, which share the decal atlas.
#if UNITS_7 >= MAX_TEXTURE_UNITS
#undef USE_DECALS
#undef USE_DECAL_MIPMAPS
#undef USE_LIGHT_PROJECTOR
#endif

#endif // MATERIAL_TEXTURE_UNITS
