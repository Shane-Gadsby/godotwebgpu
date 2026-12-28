// The EnvironmentEffects uniform buffer: parameters of the Environment's tonemap-pass features that do not fit the pass's
// push constant. Define ENVIRONMENT_EFFECTS_SET and ENVIRONMENT_EFFECTS_BINDING before including. The layout (std140,
// 496 bytes) must match RendererEnvironmentStorage::EnvironmentEffectsUBO (servers/rendering/storage/environment_storage.h).
//
// Each group owns one header word, whose bits say which of its features run, and a region:
// - header.x, tonemap_custom[3], tonemap_custom_grade, tonemap_custom_sweeteners: the Custom tonemapper's curve and its
//   ACEScg grade (tonemap_custom_inc.glsl).
// - scene_grading[15]: the scene grade (scene_grading_inc.glsl), read only by pipelines with it switched on.
// - header.yzw, reserved[10]: free, for later Environment post parameters.
// The renderers bind an all-zero buffer when nothing in it is used.

layout(set = ENVIRONMENT_EFFECTS_SET, binding = ENVIRONMENT_EFFECTS_BINDING, std140) uniform EnvironmentEffects {
	uvec4 header;
	vec4 tonemap_custom[3];
	vec4 tonemap_custom_grade; // Saturation before and after the curve, blue correction, unused.
	vec4 tonemap_custom_sweeteners; // ACEScg working space, reference glow, red modifier (0 or 1).
	vec4 reserved[10];
	vec4 scene_grading[15];
}
environment_effects;
