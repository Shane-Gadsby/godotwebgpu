extends SceneTree

# Bakes materials that nothing has drawn yet with RenderingServer.bake_render_uv2(), then draws each for a few
# frames and bakes it again: both bakes must give the same images. See run.sh.

const SIZE := Vector2i(128, 64)
const NAMES := ["albedo", "normal", "orm", "emission"]

var failures := 0


func _initialize() -> void:
	_run.call_deferred()


func _run() -> void:
	var plane := PlaneMesh.new()
	plane.add_uv2 = true
	var standard := StandardMaterial3D.new()
	standard.albedo_color = Color(0.8, 0.6, 0.4)
	standard.albedo_texture = _gradient()
	standard.roughness = 0.3
	standard.metallic = 0.7
	standard.emission_enabled = true
	standard.emission = Color(0.9, 0.5, 0.2)
	plane.material = standard
	await _case("standard", plane, [])

	var shader := Shader.new()
	shader.code = """
shader_type spatial;
uniform sampler2D gradient : source_color;
uniform vec4 glow : source_color;
void fragment() {
	ALBEDO = texture(gradient, UV).rgb;
	EMISSION = glow.rgb;
}
"""
	var custom := ShaderMaterial.new()
	custom.shader = shader
	custom.set_shader_parameter("gradient", _gradient())
	custom.set_shader_parameter("glow", Color(0.2, 0.6, 0.9))
	var bare := PlaneMesh.new()
	bare.add_uv2 = true
	await _case("shader_override", bare, [custom])

	# Several surfaces.
	var box := BoxMesh.new()
	box.add_uv2 = true
	var painted := StandardMaterial3D.new()
	painted.albedo_color = Color(0.2, 0.7, 0.9)
	painted.roughness = 0.9
	box.material = painted
	await _case("box", box, [])

	print("done %s, %d failures" % [RenderingServer.get_current_rendering_method(), failures])
	quit()


func _case(case: String, mesh: Mesh, overrides: Array) -> void:
	var rids := overrides.map(func(m: Material) -> RID: return m.get_rid())
	# Before any frame has seen the material.
	var fresh := RenderingServer.bake_render_uv2(mesh.get_rid(), rids, SIZE)

	var instance := MeshInstance3D.new()
	instance.mesh = mesh
	if not overrides.is_empty():
		instance.material_override = overrides[0]
	root.add_child(instance)
	var camera := Camera3D.new()
	camera.position = Vector3(0, 2, 2)
	root.add_child(camera)
	camera.look_at(Vector3.ZERO)
	for i in 5:
		await process_frame
	var drawn := RenderingServer.bake_render_uv2(mesh.get_rid(), rids, SIZE)
	instance.free()
	camera.free()

	if fresh.size() != NAMES.size() or drawn.size() != NAMES.size():
		_fail("%s: %d and %d images" % [case, fresh.size(), drawn.size()])
		return
	for i in NAMES.size():
		var a: Image = fresh[i]
		var b: Image = drawn[i]
		if a == null or b == null or a.is_empty() or b.is_empty():
			_fail("%s: no %s image" % [case, NAMES[i]])
		elif a.get_data() != b.get_data():
			_fail("%s: %s differs before and after drawing" % [case, NAMES[i]])
	# Guards against two bakes that are equally empty.
	var albedo: Image = fresh[0]
	if albedo != null and not albedo.is_empty():
		var covered := false
		for y in SIZE.y:
			for x in SIZE.x:
				var c := albedo.get_pixel(x, y)
				covered = covered or (c.a > 0.5 and c.r + c.g + c.b > 0.1)
		if not covered:
			_fail("%s: the albedo image is empty" % case)


func _fail(message: String) -> void:
	failures += 1
	print("FAIL: ", message)


func _gradient() -> ImageTexture:
	var image := Image.create_empty(64, 64, false, Image.FORMAT_RGBA8)
	for y in 64:
		for x in 64:
			image.set_pixel(x, y, Color(x / 63.0, y / 63.0, 1.0 - x / 126.0))
	return ImageTexture.create_from_image(image)
