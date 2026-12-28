extends SceneTree

# The fork's LIGHT_AREA_VECTOR and LIGHT_AREA_COLOR light() built-ins: an area light behind a quad facing the
# camera reaches its light() with a vector that points away from the normal and is not clipped to nothing.
# Run with each --rendering-method; prints "DONE failures=0".

func _initialize() -> void:
	run()

func run() -> void:
	var vp := SubViewport.new()
	vp.size = Vector2i(64, 64)
	vp.own_world_3d = true
	vp.render_target_update_mode = SubViewport.UPDATE_ALWAYS
	root.add_child(vp)
	var cam := Camera3D.new()
	vp.add_child(cam)
	cam.position = Vector3(0, 0, 1)
	var env := Environment.new()
	env.background_mode = Environment.BG_COLOR
	env.background_color = Color.BLACK
	env.ambient_light_source = Environment.AMBIENT_SOURCE_DISABLED
	cam.environment = env
	var quad := MeshInstance3D.new()
	quad.mesh = QuadMesh.new()
	var shader := Shader.new()
	shader.code = """shader_type spatial;
render_mode cull_disabled;
void light() {
	SPECULAR_LIGHT += vec3(length(LIGHT_AREA_VECTOR), max(dot(NORMAL, normalize(LIGHT_AREA_VECTOR + vec3(1e-6))) * -1.0, 0.0), LIGHT_AREA_COLOR.b * float(LIGHT_IS_AREA) * 0.3);
}
"""
	var material := ShaderMaterial.new()
	material.shader = shader
	quad.material_override = material
	vp.add_child(quad)
	var light := AreaLight3D.new()
	light.area_size = Vector2(1, 1)
	light.area_range = 5.0
	vp.add_child(light)
	light.look_at_from_position(Vector3(0, 0, -0.5), Vector3.ZERO)
	for i in 6:
		await process_frame
	await RenderingServer.frame_post_draw
	var c := vp.get_texture().get_image().get_pixel(32, 32)
	print(RenderingServer.get_current_rendering_method(), " behind: ", c)
	var ok := c.r > 0.1 and c.g > 0.1 and c.b > 0.1
	print("%s an area light behind gives light() its unclipped vector and its color (%s)" % ["PASS" if ok else "FAIL", c])
	print("DONE failures=%d" % (0 if ok else 1))
	quit()
