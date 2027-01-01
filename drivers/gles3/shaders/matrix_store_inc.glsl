// NVIDIA's GLSL compiler (620.73, desktop GL and GLSL ES alike) can lose writes to a matrix that is stored whole: in
// `mat4 m = TRANSFORM; m[3].x += 1.0; TRANSFORM = m;` the add may disappear, depending on the rest of the shader. So every
// whole matrix store goes through here, one column at a time: the material's, which the shader compiler wraps (particle,
// spatial, canvas item, sky and fog shaders), and the particle shader's own (tasks 1000, 1023, 1030). Compilers inline it, to the
// same moves. A material function's `out` or `inout` matrix parameter is stored through it too, before the function
// returns, since GLSL copies it back to the caller by itself (task 1033).
mat2 godot_matrix_store(mat2 p_from) {
	mat2 to;
	to[0] = p_from[0];
	to[1] = p_from[1];
	return to;
}
mat3 godot_matrix_store(mat3 p_from) {
	mat3 to;
	to[0] = p_from[0];
	to[1] = p_from[1];
	to[2] = p_from[2];
	return to;
}
mat4 godot_matrix_store(mat4 p_from) {
	mat4 to;
	to[0] = p_from[0];
	to[1] = p_from[1];
	to[2] = p_from[2];
	to[3] = p_from[3];
	return to;
}
