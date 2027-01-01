## Two readers of the sky in Forward+ and Forward Mobile (tasks 946 and 950). Draws each variant into a 960x540
## viewport and saves the pictures to the folder after "--".
## - Fog aerial perspective as the radiance cubemap's only reader must show the sky in the camera's direction, as it
##   does when the reflections read the cubemap too (946).
## - With a second folder (the same pictures drawn by Forward+), a reflection probe under a sky brighter than 1 must
##   come out as it does there (950: Forward Mobile clipped the probe's faces at 1, which drew them grey).
extends Node

const SIZE := Vector2i(960, 540)
const PATCH := 8 # Half size of a sampled square, in pixels.
const FOG_TOLERANCE := 3.0 # Allowed difference in 8-bit steps: the two pictures have the same fog.
const TOLERANCE := 14.0 # Forward Mobile against Forward+.

var _viewport: SubViewport
var _world_environment: WorldEnvironment
var _camera: Camera3D
var _spheres := {}
var _images := {}
var _failures := 0


func _ready() -> void:
	_build()
	var args := OS.get_cmdline_user_args()
	# No folder in a web export: read the printed numbers there.
	var out: String = args[0] if not args.is_empty() else "user://"
	# In this order: the second one must not find its camera's transform left over from the first.
	await _draw("fog_readers_start", out, _fog_environment(true), 0.0, false)
	await _draw("fog_only", out, _fog_environment(false), 100.0, false)
	await _draw("fog_readers", out, _fog_environment(true), 100.0, false)
	await _draw("sky", out, _sky_environment(), 0.0, false)
	await _draw("probe", out, _sky_environment(), 0.0, true)
	_viewport.use_hdr_2d = true
	await _draw("probe_hdr_2d", out, _sky_environment(), 0.0, true)

	var fog_patches := {"left": Vector2i(240, 270), "middle": Vector2i(480, 270), "right": Vector2i(720, 270)}
	_compare("fog aerial perspective alone as with reflections from the sky", _images["fog_only"], _images["fog_readers"], fog_patches, FOG_TOLERANCE)
	var patches := {}
	for name in _spheres:
		var center: Vector3 = _spheres[name].position
		patches[name] = Vector2i(_camera_at(0.0).unproject_position(center + Vector3(0, 0, 1.1)))
		patches[name + "_top"] = Vector2i(_camera.unproject_position(center + Vector3(0, 0.75, 0.8)))
	for variant in ["sky", "probe", "probe_hdr_2d"]:
		var line := "%s patches:" % variant
		for patch in patches:
			var mean := _mean(_images[variant], patches[patch])
			line += " %s %d,%d,%d" % [patch, mean.x, mean.y, mean.z]
		print(line)
	if args.size() > 1:
		for variant in ["sky", "probe", "probe_hdr_2d"]:
			var reference := Image.load_from_file(args[1].path_join(variant + ".png"))
			_compare("%s as in Forward+" % variant, _images[variant], reference, patches, TOLERANCE)
	print("rd_sky_readers: %s" % ("PASS" if _failures == 0 else "FAIL (%d)" % _failures))
	get_tree().quit(1 if _failures > 0 else 0)


func _camera_at(p_yaw: float) -> Camera3D:
	_camera.transform = Transform3D(Basis(Vector3.UP, deg_to_rad(p_yaw)), Vector3.ZERO).translated_local(Vector3(0, 0, 7))
	return _camera


func _draw(p_name: String, p_out: String, p_environment: Environment, p_yaw: float, p_probe: bool) -> void:
	_camera_at(p_yaw)
	_world_environment.environment = p_environment
	# The fog variants are a wall in front of the camera alone, the others the spheres alone.
	var fog := p_environment.fog_enabled
	(_viewport.get_node("Wall") as MeshInstance3D).visible = fog
	for name in _spheres:
		_spheres[name].visible = not fog
	var probe: ReflectionProbe = null
	if p_probe:
		probe = ReflectionProbe.new()
		probe.size = Vector3(40, 30, 40)
		# The capture sees the sky and the panel behind the camera.
		probe.cull_mask = 2
		_viewport.add_child(probe)
	# The radiance cubemaps may take a frame for each mipmap, a probe six more.
	for i in 30:
		await RenderingServer.frame_post_draw
	var image := _viewport.get_texture().get_image()
	# On the web a readback arrives later and the call gives the last one that did: ask again, so it is this picture.
	if OS.has_feature("web"):
		for i in 30:
			await RenderingServer.frame_post_draw
		image = _viewport.get_texture().get_image()
		while image == null or image.is_empty():
			await RenderingServer.frame_post_draw
			image = _viewport.get_texture().get_image()
	image.convert(Image.FORMAT_RGB8)
	image.save_png(p_out.path_join(p_name + ".png"))
	_images[p_name] = image
	if probe:
		probe.free()


func _sky_environment() -> Environment:
	var sky_shader := Shader.new()
	# source_color uniforms above 1: linear values between 1 and 2, but for the blue.
	sky_shader.code = """shader_type sky;
uniform vec3 one : source_color;
uniform vec3 two : source_color;
void sky() { COLOR = mix(one, two, smoothstep(-0.4, 0.4, EYEDIR.x)); }"""
	var sky_material := ShaderMaterial.new()
	sky_material.shader = sky_shader
	sky_material.set_shader_parameter("one", Color(1.3, 1.1, 0.7))
	sky_material.set_shader_parameter("two", Color(0.6, 1.0, 1.3))
	var environment := Environment.new()
	environment.background_mode = Environment.BG_SKY
	environment.sky = Sky.new()
	environment.sky.sky_material = sky_material
	return environment


func _fog_environment(p_reflections: bool) -> Environment:
	var environment := _sky_environment()
	environment.ambient_light_source = Environment.AMBIENT_SOURCE_COLOR
	environment.reflected_light_source = Environment.REFLECTION_SOURCE_SKY if p_reflections else Environment.REFLECTION_SOURCE_DISABLED
	environment.fog_enabled = true
	environment.fog_density = 2.0
	environment.fog_sky_affect = 0.0
	environment.fog_aerial_perspective = 1.0
	environment.tonemap_exposure = 0.4
	return environment


func _build() -> void:
	_viewport = SubViewport.new()
	_viewport.size = SIZE
	_viewport.render_target_update_mode = SubViewport.UPDATE_ALWAYS
	add_child(_viewport)
	_world_environment = WorldEnvironment.new()
	_viewport.add_child(_world_environment)
	_camera = Camera3D.new()
	_camera.fov = 50
	_viewport.add_child(_camera)
	_camera.make_current()

	# Unshaded, so that the fog alone decides what differs between the fog variants.
	var black := StandardMaterial3D.new()
	black.shading_mode = BaseMaterial3D.SHADING_MODE_UNSHADED
	black.albedo_color = Color.BLACK
	var wall := MeshInstance3D.new()
	wall.name = "Wall"
	wall.mesh = QuadMesh.new()
	wall.mesh.size = Vector2(8, 4)
	wall.material_override = black
	wall.transform = _camera_at(100.0).transform.translated_local(Vector3(0, 0, -5))
	_viewport.add_child(wall)

	# A mirror, a rough metal and a matte surface lit by the sky or the probe alone.
	var specs := {"mirror": [-2.6, 1.0, 0.0], "rough": [0.0, 1.0, 0.6], "matte": [2.6, 0.0, 1.0]}
	for name in specs:
		var spec: Array = specs[name]
		var material := StandardMaterial3D.new()
		material.albedo_color = Color(0.3, 0.3, 0.3)
		material.metallic = spec[1]
		material.roughness = spec[2]
		if name == "matte":
			material.albedo_color = Color(0.6, 0.6, 0.6)
			material.metallic_specular = 0.0
		var sphere := MeshInstance3D.new()
		sphere.mesh = SphereMesh.new()
		sphere.mesh.radius = 1.1
		sphere.mesh.height = 2.2
		sphere.material_override = material
		sphere.position = Vector3(spec[0], 0, 0)
		_viewport.add_child(sphere)
		_spheres[name] = sphere

	# Behind the camera, seen only in the probe's capture: brighter than 1, in the mirror's middle.
	var material := StandardMaterial3D.new()
	material.shading_mode = BaseMaterial3D.SHADING_MODE_UNSHADED
	material.albedo_color = Color(1.3, 0.5, 1.1)
	var panel := MeshInstance3D.new()
	panel.mesh = BoxMesh.new()
	panel.mesh.size = Vector3(8, 4, 0.2)
	panel.material_override = material
	panel.position = Vector3(0, 0, 11)
	panel.layers = 2
	_viewport.add_child(panel)
	_camera.cull_mask = 1


func _mean(p_image: Image, p_at: Vector2i) -> Vector3:
	var sum := Vector3.ZERO
	for y in range(-PATCH, PATCH):
		for x in range(-PATCH, PATCH):
			var color := p_image.get_pixelv(p_at + Vector2i(x, y))
			sum += Vector3(color.r, color.g, color.b)
	return sum * (255.0 / (4 * PATCH * PATCH))


func _compare(p_what: String, p_ours: Image, p_theirs: Image, p_patches: Dictionary, p_tolerance: float) -> void:
	var line := "%s:" % p_what
	var worst := 0.0
	for patch in p_patches:
		var ours := _mean(p_ours, p_patches[patch])
		var theirs := _mean(p_theirs, p_patches[patch])
		var difference := (ours - theirs).abs()
		worst = maxf(worst, maxf(difference.x, maxf(difference.y, difference.z)))
		line += " %s %d,%d,%d/%d,%d,%d" % [patch, ours.x, ours.y, ours.z, theirs.x, theirs.y, theirs.z]
	print(line)
	print("%s %s (%.1f)" % ["ok  " if worst <= p_tolerance else "FAIL", p_what, worst])
	if worst > p_tolerance:
		_failures += 1
