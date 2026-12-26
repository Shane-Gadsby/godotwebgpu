extends Node3D
## Two scenes, for the Compatibility renderer's per object light and probe lists (task 849).
##
## `-- check` (or `?check=1`): lights and a probe move, appear, disappear and change their masks, with one view and then
## two views that order the lights differently; the colour of each tile is read back after every step. Prints
## "[LIGHTLISTS] PASS" or one FAIL line per wrong tile.
##
## Otherwise: 500 boxes, 8 omni lights (2 with shadows), a shadowed sun and 2 reflection probes in front of a still camera,
## for the counts and the timing. `move=1` moves one light every frame.

const TILES := [-4.0, 0.0, 4.0]

var _move := false
var _mover: OmniLight3D
var _awake: Node2D
var _frames := 0
var _failures := 0
var _views: Array[Viewport] = []


func _arg(name: String) -> bool:
	if OS.has_feature("web"):
		return String(JavaScriptBridge.eval("location.search")).contains(name + "=1")
	return name in OS.get_cmdline_user_args()


func _ready() -> void:
	if _arg("check"):
		_check()
	else:
		_build_room()


func _environment(ambient: float) -> void:
	var env := Environment.new()
	env.background_mode = Environment.BG_COLOR
	env.background_color = Color.BLACK
	env.ambient_light_source = Environment.AMBIENT_SOURCE_COLOR
	env.ambient_light_color = Color(ambient, ambient, ambient)
	env.reflected_light_source = Environment.REFLECTION_SOURCE_DISABLED
	var we := WorldEnvironment.new()
	we.environment = env
	add_child(we)


func _omni(pos: Vector3, color: Color, reach: float) -> OmniLight3D:
	var light := OmniLight3D.new()
	light.position = pos
	light.light_color = color
	light.omni_range = reach
	add_child(light)
	return light


func _probe(pos: Vector3, size: Vector3, color: Color) -> ReflectionProbe:
	var probe := ReflectionProbe.new()
	probe.position = pos
	probe.size = size
	probe.interior = true
	probe.ambient_mode = ReflectionProbe.AMBIENT_COLOR
	probe.ambient_color = color
	probe.intensity = 1.0
	probe.blend_distance = 0.1
	add_child(probe)
	return probe


func _box(pos: Vector3, size: Vector3, mat: Material) -> MeshInstance3D:
	var mi := MeshInstance3D.new()
	var box := BoxMesh.new()
	box.size = size
	box.material = mat
	mi.mesh = box
	mi.position = pos
	add_child(mi)
	return mi


func _build_room() -> void:
	_move = _arg("move")
	_environment(0.15)

	# Outside the view and moved every frame, so that a still scene is drawn every frame and not skipped as unchanged.
	_awake = Node2D.new()
	var square := ColorRect.new()
	square.size = Vector2(4, 4)
	_awake.add_child(square)
	add_child(_awake)

	var cam := Camera3D.new()
	cam.position = Vector3(0, 9, 14)
	cam.rotation_degrees = Vector3(-33, 0, 0)
	add_child(cam)

	var mat := StandardMaterial3D.new()
	mat.albedo_color = Color(0.8, 0.8, 0.75)
	for i in 500:
		_box(Vector3((i % 25) * 0.7 - 8.4, 0, (i / 25) * 0.7 - 7.0), Vector3(0.45, 0.3, 0.45), mat)

	for i in 8:
		var light := _omni(Vector3((i % 4) * 4.0 - 6.0, 1.5, (i / 4) * 6.0 - 3.0), Color.from_hsv(i / 8.0, 0.6, 1.0), 6.0)
		light.shadow_enabled = i < 2
		if i == 5:
			_mover = light

	var sun := DirectionalLight3D.new()
	sun.rotation_degrees = Vector3(-50, 30, 0)
	sun.shadow_enabled = true
	sun.light_energy = 0.3
	add_child(sun)

	_probe(Vector3(-4.5, 1, 0), Vector3(10, 6, 16), Color(0.2, 0.1, 0.1))
	_probe(Vector3(4.5, 1, 0), Vector3(10, 6, 16), Color(0.1, 0.1, 0.2))


func _process(_delta: float) -> void:
	_frames += 1
	if _awake:
		_awake.position = Vector2(-100, -100 - (_frames % 2))
	if _move and _mover:
		_mover.position.x = -2.0 + sin(_frames * 0.05)
	if _frames == 60 and not _arg("check"):
		print("[LIGHTLISTS] ready")


func _wait(frames: int) -> void:
	for i in frames:
		await RenderingServer.frame_post_draw


# `want` is, per tile, "r", "g", "b" or "-" (dark).
func _expect(step: String, want: String) -> void:
	await _wait(4)
	for view in _views:
		var img := view.get_texture().get_image()
		var cam := view.get_camera_3d()
		for i in TILES.size():
			var at := Vector2i(cam.unproject_position(Vector3(TILES[i], 0.1, 0)))
			var c := img.get_pixelv(at)
			var got := "?"
			if maxf(c.r, maxf(c.g, c.b)) < 0.04:
				got = "-"
			elif c.r > 0.15 and c.g < 0.06 and c.b < 0.06:
				got = "r"
			elif c.g > 0.15 and c.r < 0.06 and c.b < 0.06:
				got = "g"
			elif c.b > 0.15 and c.r < 0.06 and c.g < 0.06:
				got = "b"
			if got != want[i]:
				_failures += 1
				print("[LIGHTLISTS] FAIL %s, %s view, tile %d: want %s, got %s %s" % [step, "first" if view == _views[0] else "second", i, want[i], got, c])


func _camera(x: float) -> Camera3D:
	var cam := Camera3D.new()
	cam.projection = Camera3D.PROJECTION_ORTHOGONAL
	cam.size = 8.0
	cam.position = Vector3(x, 5, 0)
	cam.rotation_degrees = Vector3(-90, 0, 0)
	return cam


func _check() -> void:
	_environment(0.0)
	var cam := _camera(-3.0)
	add_child(cam)
	cam.make_current()
	_views = [get_viewport()]

	var mat := StandardMaterial3D.new()
	mat.albedo_color = Color.WHITE
	var tiles: Array[MeshInstance3D] = []
	for x: float in TILES:
		tiles.append(_box(Vector3(x, 0, 0), Vector3(1.5, 0.2, 1.5), mat))
	await _wait(10)

	for round_index in 2:
		var tag := "one view" if round_index == 0 else "two views"
		if round_index == 1:
			# A second view of the same world, on the other side, so the two sort the lights differently every frame.
			var sub := SubViewport.new()
			sub.size = Vector2i(320, 180)
			sub.render_target_update_mode = SubViewport.UPDATE_ALWAYS
			sub.world_3d = get_viewport().find_world_3d()
			var other := _camera(3.0)
			sub.add_child(other)
			add_child(sub)
			other.make_current()
			_views.append(sub)

		var red := _omni(Vector3(TILES[0], 1, 0), Color.RED, 1.6)
		var blue := _omni(Vector3(TILES[1], 1, 0), Color.BLUE, 1.6)
		await _expect(tag + ": two lights", "rb-")
		# The camera passes from one side to the other: the lights swap places in the light buffer, with nothing moving
		# between a light and a tile.
		cam.position.x = 3.0
		await _expect(tag + ": camera moved", "rb-")
		cam.position.x = -3.0
		await _expect(tag + ": camera back", "rb-")
		red.position.x = TILES[2]
		await _expect(tag + ": light moved", "-br")
		red.position.x = TILES[0]
		await _expect(tag + ": light moved back", "rb-")
		red.visible = false
		await _expect(tag + ": light hidden", "-b-")
		# The only light in view moves: the buffer's lights and their order stay as they were, only the pairs change.
		blue.position.x = TILES[2]
		await _expect(tag + ": lone light moved", "--b")
		blue.position.x = TILES[1]
		await _expect(tag + ": lone light moved back", "-b-")
		red.visible = true
		await _expect(tag + ": light shown", "rb-")
		blue.free()
		await _expect(tag + ": light freed", "r--")
		var green := _omni(Vector3(TILES[1], 1, 0), Color.GREEN, 1.6)
		await _expect(tag + ": light added", "rg-")
		red.shadow_enabled = true
		await _expect(tag + ": shadow on", "rg-")
		green.shadow_enabled = true
		await _expect(tag + ": both shadows", "rg-")
		cam.position.x = 3.0
		await _expect(tag + ": camera moved, shadows", "rg-")
		cam.position.x = -3.0
		red.shadow_enabled = false
		await _expect(tag + ": shadow off", "rg-")
		red.light_cull_mask = 2
		await _expect(tag + ": light mask", "-g-")
		tiles[0].layers = 3
		await _expect(tag + ": tile layer", "rg-")
		tiles[0].layers = 1
		red.light_cull_mask = 0xfffff
		await _expect(tag + ": mask restored", "rg-")
		red.free()
		green.free()
		await _expect(tag + ": no lights", "---")

		var probe := _probe(Vector3(TILES[2], 0.5, 0), Vector3(2, 2, 2), Color.BLUE)
		await _wait(30)
		await _expect(tag + ": probe added", "--b")
		cam.position.x = 3.0
		await _expect(tag + ": camera moved, probe", "--b")
		cam.position.x = -3.0
		probe.reflection_mask = 2
		await _wait(30)
		await _expect(tag + ": probe mask", "---")
		tiles[2].layers = 3
		await _wait(4)
		await _expect(tag + ": tile layer in probe mask", "--b")
		tiles[2].layers = 1
		await _expect(tag + ": tile layer out of probe mask", "---")
		probe.reflection_mask = 0xfffff
		await _wait(30)
		await _expect(tag + ": probe mask restored", "--b")
		probe.position.x = TILES[0]
		await _wait(30)
		await _expect(tag + ": probe moved", "b--")
		probe.free()
		await _expect(tag + ": probe freed", "---")

	print("[LIGHTLISTS] PASS" if _failures == 0 else "[LIGHTLISTS] %d wrong tiles" % _failures)
	get_tree().quit(0 if _failures == 0 else 1)
