extends SceneTree

# Brows, lashes and fuzz take shadows and are lit as part of the face (task 1065). Each kind is painted white
# so its light can be told from the skin's: what it adds to the picture is read with the key light on it,
# with a board between the two, and with the light's shadows off (the strands must not shade themselves).
# Then fuzz in its own colours: it must hardly change the face.
# strand_shadow_check.gd [-- <out_dir>] writes the frames there.

const SIZE := 900

var out_dir := ""
var ava: Node3D
var cam: Camera3D
var env: Environment
var key: DirectionalLight3D
var board: MeshInstance3D
var groups := {} # "brow", "lash" or "fuzz" to the strand instances of that kind.
var failures := 0

func check(ok: bool, what: String) -> void:
	print("PASS " if ok else "FAIL ", what)
	if not ok:
		failures += 1

func _initialize() -> void:
	run.call_deferred()

func run() -> void:
	var args := OS.get_cmdline_user_args()
	if args.size() > 0:
		out_dir = args[0]
		DirAccess.make_dir_recursive_absolute(out_dir)
	root.size = Vector2i(SIZE, SIZE)

	env = Environment.new()
	env.background_mode = Environment.BG_COLOR
	env.background_color = Color.BLACK
	env.ambient_light_source = Environment.AMBIENT_SOURCE_DISABLED
	env.reflected_light_source = Environment.REFLECTION_SOURCE_DISABLED
	var we := WorldEnvironment.new()
	we.environment = env
	root.add_child(we)

	key = DirectionalLight3D.new()
	key.rotation_degrees = Vector3(-20, 15, 0)
	key.light_energy = 2.0
	key.shadow_enabled = true
	key.directional_shadow_mode = DirectionalLight3D.SHADOW_ORTHOGONAL
	key.directional_shadow_max_distance = 4.0
	root.add_child(key)

	# Out of the camera's sight and only in the shadow map.
	board = MeshInstance3D.new()
	var quad := QuadMesh.new()
	quad.size = Vector2(3, 3)
	board.mesh = quad
	board.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_DOUBLE_SIDED
	board.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_SHADOWS_ONLY
	root.add_child(board)
	board.global_transform = Transform3D(key.global_basis, Vector3(0, 1.55, 0) + key.global_basis.z * 1.2)

	ava = (load("res://Ava/head.dna") as PackedScene).instantiate()
	root.add_child(ava)
	for simulator in ava.find_children("*", "MetaHumanHairSimulator", true, false):
		simulator.active = false
	for instance: MeshInstance3D in ava.find_children("*_strands*", "MeshInstance3D", true, false):
		var name := String(instance.name).to_lower()
		var kind := "brow" if name.contains("brow") else "lash" if name.contains("lash") else "fuzz" if name.contains("fuzz") else ""
		if kind != "":
			groups.get_or_add(kind, []).append(instance)
		else:
			instance.visible = false

	cam = Camera3D.new()
	cam.fov = 30
	root.add_child(cam)
	cam.look_at_from_position(Vector3(0.0, 1.62, 0.5), Vector3(0, 1.6, 0.0))

	for kind in ["brow", "lash", "fuzz"]:
		if not groups.has(kind):
			print("SKIP no ", kind, " strands in this import (fuzz needs metahuman/hair/fuzz = Strands)")
			continue
		await _light_check(kind)
	if groups.has("fuzz"):
		await _fuzz_check()
		await _outline_check()
	print("DONE failures=%d" % failures)
	quit(1 if failures > 0 else 0)

func _show(kinds: Array) -> void:
	for kind in groups:
		for instance in groups[kind]:
			instance.visible = kind in kinds

func _paint(kind: String, white: bool) -> void:
	for instance: MeshInstance3D in groups[kind]:
		var material: ShaderMaterial = null
		if white:
			material = instance.mesh.surface_get_material(0).duplicate()
			for parameter in ["hair_color", "root_color", "tip_color", "variation_a", "variation_b", "white_color"]:
				material.set_shader_parameter(parameter, Color.WHITE)
			material.set_shader_parameter("use_ramp_map", false)
			material.set_shader_parameter("use_groom_color", 0.0)
		instance.set_surface_override_material(0, material)

func _frame(name: String) -> Image:
	for i in 8:
		await process_frame
	await RenderingServer.frame_post_draw
	var image := root.get_texture().get_image()
	if out_dir != "":
		image.save_png(out_dir.path_join(name + ".png"))
	return image

# The light the strands of `kind` add, summed over `pixels`.
func _added(with: Image, without: Image, pixels: PackedInt32Array) -> float:
	var sum := 0.0
	for p in pixels:
		sum += with.get_pixel(p % SIZE, p / SIZE).get_luminance() - without.get_pixel(p % SIZE, p / SIZE).get_luminance()
	return sum / maxi(pixels.size(), 1)

func _light_check(kind: String) -> void:
	_paint(kind, true)
	var frames := {}
	for light in ["lit", "shade", "noshadow"]:
		board.visible = light == "shade"
		key.shadow_enabled = light != "noshadow"
		_show([])
		frames[light + "_bare"] = await _frame(kind + "_" + light + "_bare")
		_show([kind])
		frames[light] = await _frame(kind + "_" + light)
	key.shadow_enabled = true
	board.visible = false
	var pixels := PackedInt32Array()
	for y in SIZE:
		for x in SIZE:
			if frames["noshadow"].get_pixel(x, y).get_luminance() - frames["noshadow_bare"].get_pixel(x, y).get_luminance() > 0.03:
				pixels.push_back(y * SIZE + x)
	var unshadowed := _added(frames["noshadow"], frames["noshadow_bare"], pixels)
	var lit := _added(frames["lit"], frames["lit_bare"], pixels)
	var shade := _added(frames["shade"], frames["shade_bare"], pixels)
	print("INFO %s: %d pixels, adds %.4f without shadows, %.4f lit, %.4f behind the board" % [kind, pixels.size(), unshadowed, lit, shade])
	check(pixels.size() > 100, "%s strands show on the face" % kind)
	check(shade < 0.15 * unshadowed, "%s strands behind the board are dark: %.3f of their unshadowed light" % [kind, shade / maxf(unshadowed, 1e-6)])
	check(lit > 0.6 * unshadowed, "%s strands keep their light under their own face's shadows: %.3f" % [kind, lit / maxf(unshadowed, 1e-6)])
	_paint(kind, false)

# Fuzz in its own colours, on a lit face and on one in shade with some ambient light: how much it changes
# the picture, and how many pixels it turns into specks (1.5 times their neighbours' median).
func _fuzz_check() -> void:
	env.ambient_light_source = Environment.AMBIENT_SOURCE_COLOR
	env.ambient_light_color = Color(0.55, 0.58, 0.65)
	env.ambient_light_energy = 0.6
	cam.look_at_from_position(Vector3(0.3, 1.52, 0.4), Vector3(0.02, 1.53, 0.0))
	for light in ["lit", "shade"]:
		board.visible = light == "shade"
		_show([])
		var bare := await _frame("neck_" + light + "_bare")
		_show(["fuzz"])
		var fuzz := await _frame("neck_" + light + "_fuzz")
		var change := 0.0
		var skin := 0
		var specks := 0
		for y in range(2, SIZE - 2):
			for x in range(2, SIZE - 2):
				var before := bare.get_pixel(x, y).get_luminance()
				if before < 0.004:
					continue
				skin += 1
				var after := fuzz.get_pixel(x, y).get_luminance()
				change += absf(after - before)
				# Only where the fuzz brightened the pixel visibly: the median is dear.
				if after - before > 0.02:
					var around: Array[float] = []
					for dy in range(-2, 3):
						for dx in range(-2, 3):
							around.push_back(fuzz.get_pixel(x + dx, y + dy).get_luminance())
					around.sort()
					if after > 1.5 * around[12]:
						specks += 1
		var mean_change := change / maxi(skin, 1)
		print("INFO fuzz %s: changes %d skin pixels by %.5f on average, %d specks" % [light, skin, mean_change, specks])
		check(mean_change < (0.002 if light == "lit" else 0.001), "fuzz hardly changes the %s skin: %.5f" % [light, mean_change])
		check(specks <= skin / 20000, "fuzz leaves no specks on the %s skin: %d" % [light, specks])
	board.visible = false
	await _side_check()

# Lit from the side, the half of the chin turned from the light is as dark with fuzz as without: the fuzz is lit
# by the skin's diffuse model, not one that wraps light round to the far side (task 1120: pale specks there).
func _side_check() -> void:
	key.rotation_degrees = Vector3(-10, 100, 0)
	key.light_energy = 3.0
	env.ambient_light_energy = 0.35
	cam.look_at_from_position(Vector3(0.03, 1.54, 0.4), Vector3(0.03, 1.54, 0.05))
	_show([])
	var bare := await _frame("side_bare")
	_show(["fuzz"])
	var fuzz := await _frame("side_fuzz")
	var shaded := 0
	var pale := 0
	for y in SIZE:
		for x in SIZE:
			var before := bare.get_pixel(x, y).get_luminance()
			if before < 0.004 or before > 0.2:
				continue
			shaded += 1
			if fuzz.get_pixel(x, y).get_luminance() - before > 0.03:
				pale += 1
	print("INFO side: %d shaded pixels, fuzz turns %d pale" % [shaded, pale])
	check(shaded > 10000 and pale < shaded / 60, "fuzz leaves the skin turned from a side light dark: %d pale of %d" % [pale, shaded])

# Lit from behind at 0.35 m, the fuzz shows past the cheek's outline (task 1120): the three pixels outside the
# bare head's outline are brighter than the background with it, and are the background without it.
func _outline_check() -> void:
	board.visible = false
	for other: GeometryInstance3D in ava.find_children("hair_*", "MeshInstance3D", true, false):
		other.visible = false
	key.rotation_degrees = Vector3(-10, -150, 0)
	key.light_energy = 4.0
	env.ambient_light_energy = 0.3
	cam.look_at_from_position(Vector3(-0.055, 1.57, 0.39), Vector3(-0.055, 1.57, 0.04))
	# The head's outline, against a colour no skin has.
	env.background_color = Color.GREEN
	_show([])
	var keyed := await _frame("outline_key")
	var green := keyed.get_pixel(2, SIZE / 2)
	var band := PackedInt32Array()
	for y in range(SIZE * 3 / 10, SIZE * 7 / 10):
		for x in range(SIZE):
			if not keyed.get_pixel(x, y).is_equal_approx(green):
				# The first pixel of the head from the left: the three before it are outside.
				if x >= 3:
					band.append_array([y * SIZE + x - 1, y * SIZE + x - 2, y * SIZE + x - 3])
				break
	env.background_color = Color(0.1, 0.11, 0.13)
	var above := []
	for shown in [[], ["fuzz"]]:
		_show(shown)
		var frame := await _frame("outline_" + ("fuzz" if shown else "bare"))
		var background := frame.get_pixel(2, SIZE / 2).srgb_to_linear().get_luminance()
		var sum := 0.0
		for p in band:
			sum += frame.get_pixel(p % SIZE, p / SIZE).srgb_to_linear().get_luminance()
		above.append(sum / maxi(band.size(), 1) / background - 1.0)
	print("INFO outline: %d pixels, above the background by %.4f without fuzz, %.4f with it" % [band.size(), above[0], above[1]])
	check(band.size() > SIZE / 2 and above[1] >= 0.02 and above[0] < 0.005, "fuzz lit from behind shows past the cheek's outline (%.3f against %.3f)" % [above[1], above[0]])
