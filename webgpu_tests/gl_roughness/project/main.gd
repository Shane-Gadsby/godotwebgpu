## Draws a row of metal spheres, roughness 0 to 1, under a checkered sky at each radiance size, with and without a
## reflection probe, and saves the pictures to the folder after "--". With a second folder (the same pictures drawn by
## Forward+), it checks that the Compatibility renderer blurs each sphere's reflection as much as Forward+ does.
extends Node

const SIZE := Vector2i(960, 540)
const ROUGHNESS: Array[float] = [0.0, 0.2, 0.4, 0.6, 0.8, 1.0]
# Allowed differences from Forward+, in 8-bit steps: the spread is the sharpness of the reflected checker, the mean its
# brightness. The renderers filter differently and their environment BRDFs differ (rough metal is about 12 steps darker).
const SPREAD_TOLERANCE := 10.0
const MEAN_TOLERANCE := 18.0

const RADIANCE := {32: Sky.RADIANCE_SIZE_32, 64: Sky.RADIANCE_SIZE_64, 128: Sky.RADIANCE_SIZE_128,
		256: Sky.RADIANCE_SIZE_256, 512: Sky.RADIANCE_SIZE_512}

var _viewport: SubViewport
var _world_environment: WorldEnvironment
var _camera: Camera3D
var _spheres: Array[MeshInstance3D] = []
var _images := {}
var _failures := 0
var _variants := {} # name -> [radiance size, probe]


func _ready() -> void:
	_build()
	for size in RADIANCE:
		_variants["sky%d" % size] = [size, false]
		_variants["probe%d" % size] = [size, true]
	var args := OS.get_cmdline_user_args()
	var out: String = args[0] if not args.is_empty() else "user://"
	for variant: String in _variants:
		var size: int = _variants[variant][0]
		_world_environment.environment = _environment(RADIANCE[size])
		var probe: ReflectionProbe = null
		if _variants[variant][1]:
			probe = ReflectionProbe.new()
			probe.size = Vector3(40, 30, 40)
			# The capture sees the sky alone.
			probe.cull_mask = 1
			_viewport.add_child(probe)
		# The radiance cubemaps may take a frame for each mipmap, a probe six more.
		for i in 30:
			await RenderingServer.frame_post_draw
		var image := _viewport.get_texture().get_image()
		image.convert(Image.FORMAT_RGB8)
		image.save_png(out.path_join(variant + ".png"))
		_images[variant] = image
		if probe:
			probe.free()
	if args.size() > 1:
		_check(args[1])
		print("gl_roughness: %s" % ("PASS" if _failures == 0 else "FAIL (%d)" % _failures))
	get_tree().quit(1 if _failures > 0 else 0)


func _environment(p_radiance: Sky.RadianceSize) -> Environment:
	var sky_shader := Shader.new()
	# A checker, so that a wider filter shows as less contrast.
	sky_shader.code = """shader_type sky;
uniform vec3 light : source_color;
uniform vec3 dark : source_color;
void sky() {
	float a = atan(EYEDIR.x, EYEDIR.z) / PI * 4.0;
	float b = asin(clamp(EYEDIR.y, -1.0, 1.0)) / PI * 4.0;
	COLOR = mix(dark, light, mod(floor(a) + floor(b), 2.0));
}"""
	var sky_material := ShaderMaterial.new()
	sky_material.shader = sky_shader
	sky_material.set_shader_parameter("light", Color(1.3, 1.2, 1.1))
	sky_material.set_shader_parameter("dark", Color(0.1, 0.15, 0.25))
	var environment := Environment.new()
	environment.background_mode = Environment.BG_SKY
	environment.sky = Sky.new()
	environment.sky.radiance_size = p_radiance
	environment.sky.sky_material = sky_material
	return environment


func _build() -> void:
	_viewport = SubViewport.new()
	_viewport.size = SIZE
	_viewport.render_target_update_mode = SubViewport.UPDATE_ALWAYS
	add_child(_viewport)
	_world_environment = WorldEnvironment.new()
	_viewport.add_child(_world_environment)
	_camera = Camera3D.new()
	_camera.position = Vector3(0, 0, 18)
	_camera.fov = 22
	_viewport.add_child(_camera)
	_camera.make_current()

	var mesh := SphereMesh.new()
	mesh.radius = 0.9
	mesh.height = 1.8
	mesh.radial_segments = 128
	mesh.rings = 64
	for i in ROUGHNESS.size():
		var material := StandardMaterial3D.new()
		material.albedo_color = Color(0.6, 0.6, 0.6)
		material.metallic = 1.0
		material.roughness = ROUGHNESS[i]
		var sphere := MeshInstance3D.new()
		sphere.mesh = mesh
		sphere.material_override = material
		sphere.layers = 2
		sphere.position = Vector3((i - (ROUGHNESS.size() - 1) / 2.0) * 2.0, 0, 0)
		_viewport.add_child(sphere)
		_spheres.append(sphere)


## The mean and the spread (standard deviation) of the brightness over the middle of a sphere, in 8-bit steps.
func _measure(p_image: Image, p_sphere: MeshInstance3D) -> Vector2:
	var center := _camera.unproject_position(p_sphere.position)
	var radius := 0.75 * (_camera.unproject_position(p_sphere.position + Vector3(0.9, 0, 0)).x - center.x)
	var sum := 0.0
	var squares := 0.0
	var count := 0
	for y in range(int(center.y - radius), int(center.y + radius) + 1):
		for x in range(int(center.x - radius), int(center.x + radius) + 1):
			if Vector2(x, y).distance_to(center) > radius:
				continue
			var value := p_image.get_pixel(x, y).get_luminance() * 255.0
			sum += value
			squares += value * value
			count += 1
	var mean := sum / count
	return Vector2(mean, sqrt(maxf(squares / count - mean * mean, 0.0)))


func _check(p_reference: String) -> void:
	for variant: String in _variants:
		var reference := Image.load_from_file(p_reference.path_join(variant + ".png"))
		var line := "%-9s" % variant
		for i in _spheres.size():
			var ours := _measure(_images[variant], _spheres[i])
			var theirs := _measure(reference, _spheres[i])
			line += " r%.1f %3.0f/%3.0f s%2.0f/%2.0f" % [ROUGHNESS[i], ours.x, theirs.x, ours.y, theirs.y]
		print(line)
		var spread := Vector2(0, 0)
		var mean := Vector2(0, 0)
		for i in _spheres.size():
			var ours := _measure(_images[variant], _spheres[i])
			var theirs := _measure(reference, _spheres[i])
			# A mirror's sharpness is the radiance map's size, not the mapping.
			if ROUGHNESS[i] > 0.0 and absf(ours.y - theirs.y) > spread.x:
				spread = Vector2(absf(ours.y - theirs.y), ROUGHNESS[i])
			if absf(ours.x - theirs.x) > mean.x:
				mean = Vector2(absf(ours.x - theirs.x), ROUGHNESS[i])
		_expect(spread.x <= SPREAD_TOLERANCE, "%s as sharp as in Forward+, worst at roughness %.1f" % [variant, spread.y], spread.x)
		_expect(mean.x <= MEAN_TOLERANCE, "%s as bright as in Forward+, worst at roughness %.1f" % [variant, mean.y], mean.x)


func _expect(p_ok: bool, p_what: String, p_value: float) -> void:
	print("%s %s (%.1f)" % ["ok  " if p_ok else "FAIL", p_what, p_value])
	if not p_ok:
		_failures += 1
