extends SceneTree

# Light hair is lit by the light scattered in it (dual scattering, task 1119), dark hair hardly. The scalp ribbons
# are drawn in a blond set by shader parameter, lit from behind, and compared with the same shader with the
# global multiple scattering taken out (what came through other hairs is then lost, as before the model had it):
# deep in the hair the model is over 3 times as bright and its color fuller. Ava's own black hair changes by less
# than 2% of the picture's mean.
#
#   godot --path <project> --rendering-driver vulkan -s hair_colour_check.gd [-- <picture prefix>]

const SIZE := Vector2i(640, 800)
const BLOND := Color(0.6, 0.4, 0.2) # Linear.
const THROUGH := "vec3 through = 0.7 * pow("
const LIT := "SPECULAR_LIGHT += lit * LIGHT_COLOR * ATTENUATION * hair_light;"
# White where the light reaches a fibre through 4 to 10 hairs: deep in the hair, but not cut off from the light.
const DEEP := "SPECULAR_LIGHT += vec3(step(4.0, crossed) * step(crossed, 10.0));"

var failures := 0
var vp: SubViewport


func _report(ok: bool, what: String) -> void:
	print(("PASS " if ok else "FAIL ") + what)
	if not ok:
		failures += 1


func _initialize() -> void:
	run.call_deferred()


func _shot(name: String) -> Image:
	for i in 16:
		await process_frame
	await RenderingServer.frame_post_draw
	var image := vp.get_texture().get_image()
	var args := OS.get_cmdline_user_args()
	if args.size() > 0:
		image.save_png(args[0] + "_" + name + ".png")
	return image


# The pixels of a picture that are all hair and white in it.
func _white(image: Image) -> Array[Vector2i]:
	var white: Array[Vector2i] = []
	for y in range(0, SIZE.y, 2):
		for x in range(0, SIZE.x, 2):
			var c := image.get_pixel(x, y)
			if c.a > 0.95 and c.g > 0.8:
				white.append(Vector2i(x, y))
	return white


func _mean(image: Image, pixels: Array[Vector2i]) -> Color:
	var sum := Color(0, 0, 0)
	for p in pixels:
		sum += image.get_pixelv(p).srgb_to_linear()
	return sum / maxi(pixels.size(), 1)


func _chroma(c: Color) -> float:
	return (maxf(c.r, maxf(c.g, c.b)) - minf(c.r, minf(c.g, c.b))) / maxf(c.get_luminance(), 1e-6)


func run() -> void:
	vp = SubViewport.new()
	vp.size = SIZE
	vp.own_world_3d = true
	vp.transparent_bg = true
	vp.msaa_3d = Viewport.MSAA_4X
	vp.render_target_update_mode = SubViewport.UPDATE_ALWAYS
	root.add_child(vp)
	var env := Environment.new()
	env.background_mode = Environment.BG_COLOR
	env.background_color = Color.BLACK
	env.ambient_light_source = Environment.AMBIENT_SOURCE_DISABLED
	env.reflected_light_source = Environment.REFLECTION_SOURCE_DISABLED
	var we := WorldEnvironment.new()
	we.environment = env
	vp.add_child(we)
	var key := DirectionalLight3D.new()
	key.light_energy = 2.2
	vp.add_child(key)
	var ava: Node3D = (load("res://Ava/head.dna") as PackedScene).instantiate()
	vp.add_child(ava)
	for s in ava.find_children("*", "MetaHumanHairSimulator", true, false):
		s.active = false
	# The ribbons, also where the scene was imported with the strand pass.
	for strands: Node3D in ava.find_children("*", "MetaHumanStrandHair", true, false):
		strands.visible = false
	var cam := Camera3D.new()
	cam.fov = 24
	vp.add_child(cam)
	cam.look_at_from_position(Vector3(0.0, 1.63, 1.1), Vector3(0, 1.6, 0.0))
	for i in 10:
		await process_frame
	# The scalp strands alone, as the hair covers them.
	var materials: Array[ShaderMaterial] = []
	for mi: MeshInstance3D in ava.find_children("*", "MeshInstance3D", true, false):
		if mi.name == &"hair_strands":
			mi.visibility_range_end = 0.0
			var m := mi.get_active_material(0) as ShaderMaterial
			if m:
				materials.append(m)
		else:
			mi.visible = false
	_report(materials.size() == 1, "found the scalp strands")
	var model: Array[Shader] = []
	var without: Array[Shader] = []
	var count: Array[Shader] = []
	for m in materials:
		model.append(m.shader)
		var shows := Shader.new()
		shows.code = m.shader.code.replace(LIT, DEEP)
		count.append(shows)
		_report(m.shader.code.contains(THROUGH), "the scalp strands' shader has the light that comes through other hairs")
		var other := Shader.new()
		other.code = m.shader.code.replace(THROUGH, "vec3 through = 0.0 * pow(")
		without.append(other)

	for color_name: String in ["black", "blond"]:
		if color_name == "blond":
			for m in materials:
				for parameter: String in ["hair_color", "root_color", "tip_color", "variation_a", "variation_b"]:
					m.set_shader_parameter(parameter, BLOND.linear_to_srgb())
				m.set_shader_parameter("white_amount", 0.0)
				m.set_shader_parameter("use_ramp_map", false)
		# From behind, a little above.
		key.look_at_from_position(Vector3.ZERO, Vector3(0.3, -0.35, 1).normalized())
		for i in materials.size():
			materials[i].shader = count[i]
		var deep := _white(await _shot(color_name + "_count"))
		for i in materials.size():
			materials[i].shader = without[i]
		var before := await _shot(color_name + "_without")
		for i in materials.size():
			materials[i].shader = model[i]
		var after := await _shot(color_name)
		_report(deep.size() > 500, "%d pixels of %s hair with 4 to 10 hairs towards the light" % [deep.size(), color_name])
		var was := _mean(before, deep)
		var now := _mean(after, deep)
		if color_name == "blond":
			_report(now.get_luminance() > 3.0 * was.get_luminance(), "lit from behind, deep in blond hair it is %.4f linear against %.4f without the scattered light (over 3 times)" % [now.get_luminance(), was.get_luminance()])
			_report(_chroma(now) > _chroma(was) * 1.05, "and its chroma %.2f against %.2f (fuller)" % [_chroma(now), _chroma(was)])
		else:
			var moved := 0.0
			var sum := 0.0
			for y in SIZE.y:
				for x in SIZE.x:
					var a := after.get_pixel(x, y)
					var b := before.get_pixel(x, y)
					moved += absf(a.r - b.r) + absf(a.g - b.g) + absf(a.b - b.b)
					sum += b.r + b.g + b.b
			_report(moved < 0.02 * sum, "black hair lit from behind changes by %.2f%% of the picture's mean (under 2%%)" % (100.0 * moved / maxf(sum, 1e-6)))
	print("DONE failures=%d" % failures)
	quit(1 if failures > 0 else 0)
