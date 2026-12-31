#version 450
layout(location=0) in vec3 v; layout(location=3) in vec2 uv; layout(location=10) in flat uint idx; layout(location=15) in vec4 q; layout(location=16) in mat3 m; layout(location=19) in vec2 arr[2]; layout(location=21) in vec4 dead;
layout(location=0) out vec4 c;
void main(){ c=vec4(v,uv.x)+q+vec4(float(idx))+vec4(m[1],arr[1].x); if(!gl_FrontFacing) c=-c;}
