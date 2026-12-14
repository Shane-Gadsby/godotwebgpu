// A static picture of hard bands for a border image of 200 x 160 px cut at 40 px: red corners, green top and bottom edges, blue left and
// right edges, a yellow middle. A piece drawn scaled must show its own band to its edge: a fringe of the next band is the filter blending
// across the cut.
shader_type canvas_item;

void fragment() {
	vec2 p = UV * vec2(200.0, 160.0);
	bool edge_x = p.x < 40.0 || p.x >= 160.0;
	bool edge_y = p.y < 40.0 || p.y >= 120.0;
	vec3 col = vec3(1.0, 0.9, 0.2);
	if (edge_x && edge_y) {
		col = vec3(0.9, 0.1, 0.1);
	} else if (edge_y) {
		col = vec3(0.1, 0.7, 0.2);
	} else if (edge_x) {
		col = vec3(0.1, 0.3, 0.9);
	}
	COLOR = vec4(col, 1.0);
}
