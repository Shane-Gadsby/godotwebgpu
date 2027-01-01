## Draws rows of spheres from mirror to fully rough (white metal, gold, a black dielectric) under a sky, with and without
## ambient light, in a reflection probe and under a directional light (also shadowed), and saves the pictures to the folder after "--".
## With a second folder (the same pictures drawn by Forward+), it checks that the specular light of the renderer that
## draws them (Compatibility or Forward Mobile) comes out alike.
extends Node

const SIZE := Vector2i(960, 480)
const PATCH := 3 # Half size of a sampled square, in pixels.
# Allowed difference from Forward+, in 8-bit steps.
const TOLERANCE := 8.0
# Forward+ reads a DFG table, the Compatibility and Mobile renderers an analytic fit of it, which is
# furthest off where only the reflectance of the surface shows: dielectrics and coloured metals.
const FIT_TOLERANCE := 14.0

# Drawn for a look, not judged, in the Compatibility renderer: how it and Forward+ filter the radiance map differs more
# than the tolerance where a sky has a horizon. Forward Mobile filters it as Forward+ does, so these are judged there.
const PICTURES_ONLY := ["gradient"]

const ROUGHNESSES := [0.0, 0.2, 0.4, 0.6, 0.8, 1.0]
# name -> [albedo, metallic], a row each from the top.
const ROWS := {
	"white": [Color(1, 1, 1), 1.0],
	"gold": [Color(1.0, 0.77, 0.34), 1.0],
	"dielectric": [Color(0, 0, 0), 0.0],
}

const SKY_CODE := """shader_type sky;
uniform vec3 up : source_color;
uniform vec3 down : source_color;
void sky() {
	COLOR = mix(down, up, smoothstep(-0.4, 0.4, EYEDIR.y));
}"""

# One colour in all directions, so that every mipmap of both renderers' radiance maps holds the same.
const EVEN := [Color(0.7, 0.7, 0.7), Color(0.7, 0.7, 0.7)]
const GRADIENT := [Color(0.8, 0.85, 1.0), Color(0.2, 0.15, 0.1)]

const NONE := {"ambient_light_source": Environment.AMBIENT_SOURCE_DISABLED}

# name -> the sky's colours, then Environment properties; "sun" adds a directional light, "probe" a reflection probe.
const CASES := {
	"sky": [EVEN, {}],
	"sky_no_ambient": [EVEN, NONE],
	"sky_black_ambient": [EVEN, {"ambient_light_source": Environment.AMBIENT_SOURCE_COLOR, "ambient_light_color": Color(0, 0, 0)}],
	"probe": [EVEN, {"probe": true}],
	"probe_no_ambient": [EVEN, {"probe": true, "ambient_light_source": Environment.AMBIENT_SOURCE_DISABLED}],
	"sun": [EVEN, {"sun": true, "background_mode": Environment.BG_COLOR, "reflected_light_source": Environment.REFLECTION_SOURCE_DISABLED,
			"ambient_light_source": Environment.AMBIENT_SOURCE_COLOR, "ambient_light_color": Color(0.5, 0.5, 0.5)}],
	# The second shadowed light is drawn by an additive pass, over the base pass which drew a faint first one.
	"sun_shadow": [EVEN, {"sun": true, "shadow": true, "background_mode": Environment.BG_COLOR, "reflected_light_source": Environment.REFLECTION_SOURCE_DISABLED,
			"ambient_light_source": Environment.AMBIENT_SOURCE_COLOR, "ambient_light_color": Color(0.5, 0.5, 0.5)}],
	"gradient": [GRADIENT, {}],
	"gradient_no_ambient": [GRADIENT, NONE],
}

var _viewport: SubViewport
var _world_environment: WorldEnvironment
var _camera: Camera3D
var _images := {}
var _failures := 0


func _ready() -> void:
	var args := OS.get_cmdline_user_args()
	var out: String = args[0] if not args.is_empty() else "user://"
	for case in CASES:
		_build(CASES[case][0], CASES[case][1])
		# The radiance cubemaps may take a frame for each mipmap, and the probe a frame for each side.
		for i in 40:
			await RenderingServer.frame_post_draw
		var image := _viewport.get_texture().get_image()
		image.convert(Image.FORMAT_RGB8)
		image.save_png(out.path_join(case + ".png"))
		_images[case] = image
		if case != CASES.keys()[-1]:
			_viewport.queue_free()
	if args.size() > 1:
		_check(args[1])
		print("gl_specular %s: %s" % [RenderingServer.get_current_rendering_method(), "PASS" if _failures == 0 else "FAIL (%d)" % _failures])
	get_tree().quit(1 if _failures > 0 else 0)


func _position(p_column: int, p_row: int) -> Vector3:
	return Vector3((p_column - 2.5) * 2.0, (1 - p_row) * 2.0, 0)


func _build(p_sky: Array, p_settings: Dictionary) -> void:
	_viewport = SubViewport.new()
	_viewport.size = SIZE
	_viewport.own_world_3d = true
	_viewport.render_target_update_mode = SubViewport.UPDATE_ALWAYS
	add_child(_viewport)

	var sky_shader := Shader.new()
	sky_shader.code = SKY_CODE
	var sky_material := ShaderMaterial.new()
	sky_material.shader = sky_shader
	sky_material.set_shader_parameter("up", p_sky[0])
	sky_material.set_shader_parameter("down", p_sky[1])
	var environment := Environment.new()
	environment.background_mode = Environment.BG_SKY
	environment.background_color = Color(0, 0, 0)
	environment.sky = Sky.new()
	environment.sky.sky_material = sky_material
	for property in p_settings:
		if property not in ["sun", "shadow", "probe"]:
			environment.set(property, p_settings[property])
	_world_environment = WorldEnvironment.new()
	_world_environment.environment = environment
	_viewport.add_child(_world_environment)

	_camera = Camera3D.new()
	_camera.projection = Camera3D.PROJECTION_ORTHOGONAL
	_camera.size = 6.0
	_camera.position = Vector3(0, 0, 10)
	_viewport.add_child(_camera)
	_camera.make_current()

	var row := 0
	for name in ROWS:
		for column in ROUGHNESSES.size():
			var material := StandardMaterial3D.new()
			material.albedo_color = ROWS[name][0]
			material.metallic = ROWS[name][1]
			material.roughness = ROUGHNESSES[column]
			var sphere := MeshInstance3D.new()
			sphere.mesh = SphereMesh.new()
			sphere.mesh.radius = 0.9
			sphere.mesh.height = 1.8
			sphere.material_override = material
			sphere.position = _position(column, row)
			_viewport.add_child(sphere)
		row += 1

	if p_settings.has("shadow"):
		var faint := DirectionalLight3D.new()
		faint.light_energy = 0.00001
		faint.shadow_enabled = true
		_viewport.add_child(faint)
	if p_settings.has("sun"):
		var sun := DirectionalLight3D.new()
		sun.rotation = Vector3(-0.3, 0.2, 0)
		sun.light_energy = 0.8
		sun.shadow_enabled = p_settings.has("shadow")
		_viewport.add_child(sun)
	if p_settings.has("probe"):
		var probe := ReflectionProbe.new()
		probe.size = Vector3(40, 40, 40)
		# The spheres are not in the capture: it holds the sky alone.
		probe.cull_mask = 0
		probe.update_mode = ReflectionProbe.UPDATE_ONCE
		_viewport.add_child(probe)


func _mean(p_image: Image, p_at: Vector2i) -> Vector3:
	var sum := Vector3.ZERO
	for y in range(-PATCH, PATCH):
		for x in range(-PATCH, PATCH):
			var color := p_image.get_pixelv(p_at + Vector2i(x, y))
			sum += Vector3(color.r, color.g, color.b)
	return sum * (255.0 / (4 * PATCH * PATCH))


func _largest(p_vector: Vector3) -> float:
	return maxf(absf(p_vector.x), maxf(absf(p_vector.y), absf(p_vector.z)))


func _expect(p_ok: bool, p_what: String) -> void:
	print("%s %s" % ["ok  " if p_ok else "FAIL", p_what])
	if not p_ok:
		_failures += 1


func _check(p_reference: String) -> void:
	for case in CASES:
		var reference := Image.load_from_file(p_reference.path_join(case + ".png"))
		var row := 0
		for name in ROWS:
			var tolerance := TOLERANCE if name == "white" else FIT_TOLERANCE
			var worst := 0.0
			var line := ""
			for column in ROUGHNESSES.size():
				# Facing the camera, and 60 degrees from it.
				for offset in [Vector3(0, 0, 0.9), Vector3(0, -0.78, 0.45)]:
					var at := Vector2i(_camera.unproject_position(_position(column, row) + offset))
					var ours := _mean(_images[case], at)
					var theirs := _mean(reference, at)
					worst = maxf(worst, _largest(ours - theirs))
					line += " %.0f/%.0f" % [ours.x, theirs.x]
			var what := "%s %s as in Forward+, worst %.1f; red here/Forward+:%s" % [case, name, worst, line]
			if case in PICTURES_ONLY and RenderingServer.get_current_rendering_method() != "mobile":
				print("     (not judged) " + what)
			else:
				_expect(worst <= tolerance, what)
			row += 1
