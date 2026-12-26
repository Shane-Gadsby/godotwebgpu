extends Node

# Bakes materials that nothing has drawn yet, then draws each for a few frames and bakes it again: both bakes must
# give the same images. Uses RenderingServer.bake_render_uv2_async() (the only one that works on the web) and, natively,
# checks bake_render_uv2() gives the same bytes. See run.sh.

const SIZE := Vector2i(128, 64)
const NAMES := ["albedo", "normal", "orm", "emission"]

var failures := 0
var web := OS.has_feature("web")


func _ready() -> void:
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

	if RenderingServer.has_method("bake_render_uv2_async"):
		await _bad_arguments(plane)
	else:
		_fail("no RenderingServer.bake_render_uv2_async()")

	print("debug=%s" % OS.is_debug_build())
	print("done %s, %d failures" % [RenderingServer.get_current_rendering_method(), failures])
	get_tree().quit()


# A bake that fails still calls its callback, once, with no images. Prints two expected errors.
func _bad_arguments(mesh: Mesh) -> void:
	var images: Array = await _bake(mesh.get_rid(), [], Vector2i(0, 8))
	if not images.is_empty():
		_fail("bad size: %d images" % images.size())


# The images of one bake: from bake_render_uv2_async() where there is one.
func _bake(mesh: RID, rids: Array, size: Vector2i) -> Array:
	if not RenderingServer.has_method("bake_render_uv2_async"):
		return RenderingServer.bake_render_uv2(mesh, rids, size)
	var results := []
	RenderingServer.call("bake_render_uv2_async", mesh, rids, size, func(images: Array) -> void: results.append(images))
	if not results.is_empty():
		_fail("the callback ran inside bake_render_uv2_async()")
	for i in 300:
		if not results.is_empty():
			break
		await get_tree().process_frame
	# A second call would land within these.
	for i in 5:
		await get_tree().process_frame
	if results.size() != 1:
		_fail("the callback ran %d times" % results.size())
		return []
	return results[0]


func _case(case: String, mesh: Mesh, overrides: Array) -> void:
	var rids := overrides.map(func(m: Material) -> RID: return m.get_rid())
	# Before any frame has seen the material.
	var fresh: Array = await _bake(mesh.get_rid(), rids, SIZE)
	var sync_images := RenderingServer.bake_render_uv2(mesh.get_rid(), rids, SIZE)

	var instance := MeshInstance3D.new()
	instance.mesh = mesh
	if not overrides.is_empty():
		instance.material_override = overrides[0]
	add_child(instance)
	var camera := Camera3D.new()
	camera.position = Vector3(0, 2, 2)
	add_child(camera)
	camera.look_at(Vector3.ZERO)
	for i in 5:
		await get_tree().process_frame
	var drawn: Array = await _bake(mesh.get_rid(), rids, SIZE)
	instance.free()
	camera.free()

	# On the web the synchronous call cannot wait for the GPU: four null images (and one warning).
	if sync_images.size() != NAMES.size():
		_fail("%s: bake_render_uv2() gave %d images" % [case, sync_images.size()])
	else:
		for i in NAMES.size():
			var s: Image = sync_images[i]
			var f: Image = fresh[i] if i < fresh.size() else null
			if web:
				if s != null and not s.is_empty():
					_fail("%s: bake_render_uv2() returned a %s image on the web" % [case, NAMES[i]])
			elif s == null or f == null or s.get_data() != f.get_data():
				_fail("%s: %s differs between bake_render_uv2() and the async bake" % [case, NAMES[i]])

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
