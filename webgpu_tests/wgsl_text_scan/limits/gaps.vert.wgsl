var<private> v : vec3f;
var<private> p : vec3f;
var<private> uv : vec2f;
var<private> idx : u32;
var<private> q : vec4f;
var<private> m : mat3x3f;
var<private> arr : array<vec2f, 2>;
var<private> dead : vec4f;
var<private> gl_Position : vec4f;

fn vert_main()
{
    v = p;
    uv = p.xy;
    idx = 3u;
    q = vec4f(1.0f);
    m = mat3x3f(vec3f(1.0f, 0.0f, 0.0f), vec3f(0.0f, 1.0f, 0.0f), vec3f(0.0f, 0.0f, 1.0f));
    arr[0] = p.xy;
    arr[1] = p.yz;
    dead = vec4f(2.0f);
    let _60 = vec4f(p, 1.0f);
    gl_Position = _60;
    let _65 = -gl_Position.y;
    gl_Position.y = _65;
}

struct SPIRV_Cross_Input
{
    @location(0) p : vec3f,
}

struct SPIRV_Cross_Output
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
    @builtin(position) @invariant gl_Position : vec4f,
}

@vertex
fn main(stage_input : SPIRV_Cross_Input) -> SPIRV_Cross_Output
{
    p = stage_input.p;
    vert_main();
    var stage_output : SPIRV_Cross_Output;
    stage_output.v = v;
    stage_output.uv = uv;
    stage_output.idx = idx;
    stage_output.q = q;
    stage_output.m_0 = m[0];
    stage_output.m_1 = m[1];
    stage_output.m_2 = m[2];
    stage_output.arr_0 = arr[0];
    stage_output.arr_1 = arr[1];
    stage_output.dead = dead;
    stage_output.gl_Position = gl_Position;
    return stage_output;
}
