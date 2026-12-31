#version 450
layout(location=0) in vec3 p; layout(location=0) out vec3 v; layout(location=3) out vec2 uv; layout(location=10) out flat uint idx; layout(location=15) out vec4 q; layout(location=16) out mat3 m; layout(location=19) out vec2 arr[2]; layout(location=21) out vec4 dead;
invariant gl_Position;
void main(){ v=p; uv=p.xy; idx=3u; q=vec4(1); m=mat3(1); arr[0]=p.xy; arr[1]=p.yz; dead=vec4(2); gl_Position=vec4(p,1);}
