## Draws spheres under a sky brighter than 1 with each setting in VARIANTS into a 960x540 viewport and saves the
## pictures to the folder after "--". With a second folder (the same pictures drawn by Forward+), it checks that the
## Compatibility renderer's reflections, sky ambient, aerial perspective and reflection probe come out as bright.
extends Node

const SIZE := Vector2i(960, 540)
const PATCH := 8 # Half size of a sampled square, in pixels.
# Allowed difference from Forward+, in 8-bit steps. The two filter the radiance differently and blend the sky's two
# colors in different spaces; with tone-mapped radiance it was 50 to 130.
const TOLERANCE := 38.0
# The rough sphere's: up to 34 with the old roughness to mipmap mapping, 23 now (task 889).
const ROUGH_TOLERANCE := 27.0

# name -> Environment properties on top of the base; "probe" adds a ReflectionProbe around the spheres.
const VARIANTS := {
	"e1": {},
	"e2": {"tonemap_exposure": 2.0},
	"aces_e1": {"tonemap_mode": Environment.TONE_MAPPER_ACES},
	"aces_e2": {"tonemap_mode": Environment.TONE_MAPPER_ACES, "tonemap_exposure": 2.0},
	# Aerial perspective shows the sky's own brightness, which clips at exposure 1 in every renderer.
	"fog_e025": {"fog_enabled": true, "fog_aerial_perspective": 1.0, "tonemap_exposure": 0.25},
	"fog_e05": {"fog_enabled": true, "fog_aerial_perspective": 1.0, "tonemap_exposure": 0.5},
	"probe_e1": {"probe": true},
	"probe_e2": {"probe": true, "tonemap_exposure": 2.0},
	"probe_aces": {"probe": true, "tonemap_mode": Environment.TONE_MAPPER_ACES, "tonemap_exposure": 2.0},
	# A plain background, which the probe's faces are cleared to.
	"probe_color": {"probe": true, "background_mode": Environment.BG_COLOR, "background_color": Color(0.9, 0.7, 0.5)},
	# A glow too weak to see, which moves the tone curve to the post pass: the probe must not change with it.
	"probe_glow": {"probe": true, "glow_enabled": true, "glow_intensity": 0.0, "glow_strength": 0.0, "glow_bloom": 0.0},
}

var _viewport: SubViewport
var _world_environment: WorldEnvironment
var _camera: Camera3D
var _spheres := {}
var _images := {}
var _failures := 0


func _ready() -> void:
	_build()
	var args := OS.get_cmdline_user_args()
	var out: String = args[0] if not args.is_empty() else "user://"
	for variant in VARIANTS:
		_world_environment.environment = _environment(VARIANTS[variant])
		var probe: ReflectionProbe = null
		if VARIANTS[variant].get("probe", false):
			probe = ReflectionProbe.new()
			probe.size = Vector3(40, 30, 40)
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
		print("gl_radiance: %s" % ("PASS" if _failures == 0 else "FAIL (%d)" % _failures))
	get_tree().quit(1 if _failures > 0 else 0)


func _environment(p_settings: Dictionary) -> Environment:
	var sky_shader := Shader.new()
	# source_color uniforms above 1, so that the colors mean the same in every renderer.
	sky_shader.code = """shader_type sky;
uniform vec3 up : source_color;
uniform vec3 down : source_color;
void sky() { COLOR = mix(down, up, smoothstep(-0.4, 0.4, EYEDIR.y)); }"""
	var sky_material := ShaderMaterial.new()
	sky_material.shader = sky_shader
	sky_material.set_shader_parameter("up", Color(1.6, 1.8, 2.2))
	sky_material.set_shader_parameter("down", Color(1.5, 1.0, 0.6))
	var environment := Environment.new()
	environment.background_mode = Environment.BG_SKY
	environment.sky = Sky.new()
	environment.sky.sky_material = sky_material
	environment.fog_density = 0.06
	environment.fog_sky_affect = 0.0
	for property in p_settings:
		if property != "probe":
			environment.set(property, p_settings[property])
	return environment


func _build() -> void:
	_viewport = SubViewport.new()
	_viewport.size = SIZE
	_viewport.render_target_update_mode = SubViewport.UPDATE_ALWAYS
	add_child(_viewport)
	_world_environment = WorldEnvironment.new()
	_viewport.add_child(_world_environment)
	_camera = Camera3D.new()
	_camera.position = Vector3(0, 0, 7)
	_camera.fov = 50
	_viewport.add_child(_camera)
	_camera.make_current()

	# Dark, so that the screen does not clip: a mirror, a rough metal and a matte surface lit by the sky alone.
	var specs := {"mirror": [-2.6, 1.0, 0.0, 0.07], "rough": [0.0, 1.0, 0.6, 0.07], "matte": [2.6, 0.0, 1.0, 0.07]}
	for name in specs:
		var spec: Array = specs[name]
		var material := StandardMaterial3D.new()
		material.albedo_color = Color(spec[3], spec[3], spec[3]).linear_to_srgb()
		material.metallic = spec[1]
		material.roughness = spec[2]
		if name == "matte":
			material.metallic_specular = 0.0
		var sphere := MeshInstance3D.new()
		sphere.mesh = SphereMesh.new()
		sphere.mesh.radius = 1.1
		sphere.mesh.height = 2.2
		sphere.material_override = material
		sphere.position = Vector3(spec[0], 0, 0)
		_viewport.add_child(sphere)
		_spheres[name] = sphere

	# Behind the camera, seen only in a probe's capture: brighter than 1, in the mirror's middle.
	var material := StandardMaterial3D.new()
	material.shading_mode = BaseMaterial3D.SHADING_MODE_UNSHADED
	material.albedo_color = Color(2.0, 0.5, 1.6)
	var panel := MeshInstance3D.new()
	panel.mesh = BoxMesh.new()
	panel.mesh.size = Vector3(30, 12, 0.2)
	panel.material_override = material
	panel.position = Vector3(0, 0, 11)
	_viewport.add_child(panel)


func _patches() -> Dictionary:
	var patches := {"sky": Vector2i(480, 30)}
	for name in _spheres:
		var center: Vector3 = _spheres[name].position
		patches[name] = Vector2i(_camera.unproject_position(center + Vector3(0, 0, 1.1)))
		patches[name + "_top"] = Vector2i(_camera.unproject_position(center + Vector3(0, 0.75, 0.8)))
	return patches


func _mean(p_image: Image, p_at: Vector2i) -> Vector3:
	var sum := Vector3.ZERO
	for y in range(-PATCH, PATCH):
		for x in range(-PATCH, PATCH):
			var color := p_image.get_pixelv(p_at + Vector2i(x, y))
			sum += Vector3(color.r, color.g, color.b)
	return sum * (255.0 / (4 * PATCH * PATCH))


func _largest(p_vector: Vector3) -> float:
	return maxf(absf(p_vector.x), maxf(absf(p_vector.y), absf(p_vector.z)))


func _expect(p_ok: bool, p_what: String, p_value: float) -> void:
	print("%s %s (%.1f)" % ["ok  " if p_ok else "FAIL", p_what, p_value])
	if not p_ok:
		_failures += 1


func _check(p_reference: String) -> void:
	var patches := _patches()
	for variant in VARIANTS:
		var reference := Image.load_from_file(p_reference.path_join(variant + ".png"))
		var line := "%s:" % variant
		var worst := 0.0
		var worst_patch := ""
		var rough := 0.0
		for patch in patches:
			var ours := _mean(_images[variant], patches[patch])
			var theirs := _mean(reference, patches[patch])
			line += " %s %d,%d,%d/%d,%d,%d" % [patch, ours.x, ours.y, ours.z, theirs.x, theirs.y, theirs.z]
			if _largest(ours - theirs) > worst:
				worst = _largest(ours - theirs)
				worst_patch = patch
			if patch.begins_with("rough"):
				rough = maxf(rough, _largest(ours - theirs))
		print(line)
		_expect(worst <= TOLERANCE, "%s as in Forward+, worst at %s" % [variant, worst_patch], worst)
		_expect(rough <= ROUGH_TOLERANCE, "%s rough sphere as in Forward+" % variant, rough)
	var changed := 0.0
	for patch in patches:
		changed = maxf(changed, _largest(_mean(_images["probe_glow"], patches[patch]) - _mean(_images["probe_e1"], patches[patch])))
	_expect(changed <= 2.0, "the probe does not change with glow on", changed)
	_expect(_largest(_mean(_images["probe_e1"], patches["mirror"]) - _mean(_images["e1"], patches["mirror"])) > 20.0,
			"the probe shows in the mirror", _largest(_mean(_images["probe_e1"], patches["mirror"]) - _mean(_images["e1"], patches["mirror"])))
