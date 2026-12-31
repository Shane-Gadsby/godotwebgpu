var<private> c : vec4f;
var<private> v : vec3f;
var<private> uv : vec2f;
var<private> q : vec4f;
var<private> idx : u32;
var<private> m : mat3x3f;
var<private> arr : array<vec2f, 2>;
var<private> gl_FrontFacing : bool;
var<private> dead : vec4f;

fn frag_main()
{
    c = ((vec4f(v, uv.x) + q) + vec4f(f32(idx))) + vec4f(m[1], arr[1].x);
    if (!gl_FrontFacing)
    {
        c = -c;
    }
}

struct SPIRV_Cross_Input
{
    @location(0) v : vec3f,
    @location(3) uv : vec2f,
    @location(10) @interpolate(flat) idx : u32,
    @location(15) q : vec4f,
    @location(16) m_0 : vec3f,
    @location(17) m_1 : vec3f,
    @location(18) m_2 : vec3f,
    @location(19) arr_0 : vec2f,
    @location(20) arr_1 : vec2f,
    @location(21) dead : vec4f,
    @builtin(front_facing) gl_FrontFacing : bool,
}

struct SPIRV_Cross_Output
{
    @location(0) c : vec4f,
}

@fragment
fn main(stage_input : SPIRV_Cross_Input) -> SPIRV_Cross_Output
{
    v = stage_input.v;
    uv = stage_input.uv;
    idx = stage_input.idx;
    q = stage_input.q;
    m[0] = stage_input.m_0;
    m[1] = stage_input.m_1;
    m[2] = stage_input.m_2;
    arr[0] = stage_input.arr_0;
    arr[1] = stage_input.arr_1;
    dead = stage_input.dead;
    gl_FrontFacing = stage_input.gl_FrontFacing;
    frag_main();
    var stage_output : SPIRV_Cross_Output;
    stage_output.c = c;
    return stage_output;
}
