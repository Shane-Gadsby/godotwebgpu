extends SceneTree

# Bakes each case with RenderingServer.bake_render_uv2() on the running renderer and saves the four images as
# <dir>/<case>_<image>.bin. See run.sh.

const SIZE := Vector2i(128, 64) # Not square, so a swapped width and height shows.
const NAMES := ["albedo", "normal", "orm", "emission"]

var out_dir: String


func _initialize() -> void:
	out_dir = OS.get_cmdline_user_args()[0]
	_run.call_deferred()


func _run() -> void:
	# A plane whose UV and UV2 both cover the texture: the gradient shows a flip in either direction.
	var plane := PlaneMesh.new()
	plane.size = Vector2(2, 2)
	plane.add_uv2 = true

	var standard := StandardMaterial3D.new()
	standard.albedo_color = Color(0.8, 0.6, 0.4)
	standard.albedo_texture = _gradient()
	standard.roughness = 0.3
	standard.metallic = 0.7
	standard.emission_enabled = true
	standard.emission = Color(0.9, 0.5, 0.2)
	# Energy 1: Compatibility takes the product of colour and energy as an sRGB value, so only here do the two agree
	# (see the class reference of bake_render_uv2).
	standard.emission_energy_multiplier = 1.0
	standard.normal_enabled = true
	standard.normal_texture = _flat(Color(0.8, 0.6, 1.0))
	standard.ao_enabled = true
	standard.ao_texture = _flat(Color(0.5, 0.5, 0.5))
	plane.material = standard
	await _bake("standard", plane, [])

	var shader := Shader.new()
	shader.code = """
shader_type spatial;
// source_color values mean the same in both renderers.
uniform sampler2D gradient : source_color;
uniform vec4 glow : source_color;
void fragment() {
	ALBEDO = texture(gradient, UV).rgb;
	ROUGHNESS = UV2.x;
	METALLIC = UV2.y;
	SSS_STRENGTH = 0.4;
	EMISSION = glow.rgb;
	NORMAL = normalize(NORMAL + vec3(0.3, 0.0, 0.0));
	ALPHA = UV.x;
	ALPHA_SCISSOR_THRESHOLD = 0.5;
}
"""
	var custom := ShaderMaterial.new()
	custom.shader = shader
	custom.set_shader_parameter("gradient", _gradient())
	custom.set_shader_parameter("glow", Color(0.2, 0.6, 0.9))
	# The override wins over the mesh's own material.
	await _bake("shader_override", plane, [custom])

	# Several surfaces (a box's faces each have their own place in UV2), with the material on the mesh.
	var box := BoxMesh.new()
	box.add_uv2 = true
	var painted := StandardMaterial3D.new()
	painted.albedo_color = Color(0.2, 0.7, 0.9)
	painted.roughness = 0.9
	painted.emission_enabled = true
	painted.emission = Color(0.1, 0.8, 0.3)
	box.material = painted
	await _bake("box", box, [])

	print("done ", RenderingServer.get_current_rendering_method())
	quit()


func _bake(case: String, mesh: Mesh, overrides: Array) -> void:
	# Forward+ can bake only a material it has already drawn (its uniforms are not there before), so the mesh is on
	# screen for a few frames first. An override goes on the instance, so that it is drawn too.
	var instance := MeshInstance3D.new()
	instance.mesh = mesh
	if not overrides.is_empty():
		instance.material_override = overrides[0]
	root.add_child(instance)
	var camera := Camera3D.new()
	camera.position = Vector3(0, 2, 2)
	root.add_child(camera)
	camera.look_at(Vector3.ZERO)
	for i in 10:
		await process_frame
	var images := RenderingServer.bake_render_uv2(mesh.get_rid(), overrides.map(func(m: Material) -> RID: return m.get_rid()), SIZE)
	if images.size() != NAMES.size():
		print("bake %s returned %d images" % [case, images.size()])
		return
	instance.free()
	camera.free()
	for i in images.size():
		var image: Image = images[i]
		if image == null or image.is_empty():
			print("bake %s: no %s image" % [case, NAMES[i]])
			continue
		image.convert(Image.FORMAT_RGBAF)
		var file := FileAccess.open(out_dir.path_join("%s_%s.bin" % [case, NAMES[i]]), FileAccess.WRITE)
		file.store_32(image.get_width())
		file.store_32(image.get_height())
		file.store_buffer(image.get_data())


func _gradient() -> ImageTexture:
	var image := Image.create_empty(64, 64, false, Image.FORMAT_RGBA8)
	for y in 64:
		for x in 64:
			image.set_pixel(x, y, Color(x / 63.0, y / 63.0, 1.0 - x / 126.0))
	return ImageTexture.create_from_image(image)


func _flat(colour: Color) -> ImageTexture:
	var image := Image.create_empty(4, 4, false, Image.FORMAT_RGBA8)
	image.fill(colour)
	return ImageTexture.create_from_image(image)
