@group(1) @binding(92) var shadow_clipmap_depth_texture : texture_2d_array<f32>;
@group(0) @binding(6) var SAMPLER_NEAREST_REPEAT : sampler;

var<private> uv : vec3f;
var<private> o : vec4f;

fn frag_main()
{
    o = max(textureGather(0, shadow_clipmap_depth_texture, SAMPLER_NEAREST_REPEAT, uv.xy, i32(round(uv.z))), textureGather(0, shadow_clipmap_depth_texture, SAMPLER_NEAREST_REPEAT, (uv + vec3f(1.0f)).xy, i32(round((uv + vec3f(1.0f)).z))));
}

struct SPIRV_Cross_Input
{
    @location(0) uv : vec3f,
}

struct SPIRV_Cross_Output
{
    @location(0) o : vec4f,
}

@fragment
fn main(stage_input : SPIRV_Cross_Input) -> SPIRV_Cross_Output
{
    uv = stage_input.uv;
    frag_main();
    var stage_output : SPIRV_Cross_Output;
    stage_output.o = o;
    return stage_output;
}
