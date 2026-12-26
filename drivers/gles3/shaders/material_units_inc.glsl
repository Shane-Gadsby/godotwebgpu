// A material with many textures reaches the renderer's own units, counted down from the last one (the "texunit:-N" notes):
// what reads a unit the material takes is left out of its shader, rather than reading the material's texture as something
// else, or the draw failing. Only WebGL 2 and other devices with few units (16) compile anything out.
#ifdef MATERIAL_TEXTURE_UNITS
#if MATERIAL_TEXTURE_UNITS > MAX_TEXTURE_UNITS - 12 // Decals and light projectors.
#undef USE_DECALS
#undef USE_DECAL_MIPMAPS
#undef USE_LIGHT_PROJECTOR
#endif
#if MATERIAL_TEXTURE_UNITS > MAX_TEXTURE_UNITS - 11 // Area light tables.
#define DISABLE_LIGHT_AREA
#endif
#if MATERIAL_TEXTURE_UNITS > MAX_TEXTURE_UNITS - 9 // The second reflection probe.
#undef SECOND_REFLECTION_PROBE
#endif
#if MATERIAL_TEXTURE_UNITS > MAX_TEXTURE_UNITS - 8 // Reflection probes.
#define DISABLE_REFLECTION_PROBE
#endif
#if MATERIAL_TEXTURE_UNITS > MAX_TEXTURE_UNITS - 7 // Ambient occlusion.
#undef USE_SSAO
#endif
#if MATERIAL_TEXTURE_UNITS > MAX_TEXTURE_UNITS - 5 // Lightmaps and their shadowmasks.
#define DISABLE_LIGHTMAP
#endif
#if MATERIAL_TEXTURE_UNITS > MAX_TEXTURE_UNITS - 2 // The sky's radiance.
#undef USE_RADIANCE_MAP
#endif
#endif
