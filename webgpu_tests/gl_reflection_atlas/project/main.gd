## Up to 16 closed rooms in a grid, each with its own wall colour, a mirror-like ball and a reflection probe, seen from
## the front. The ball's sides reflect the walls, so it has to be the colour of its own room.
##
## `-- <probes> <mode> [picture.png]` (on the web `?probes=4&mode=once`). Modes:
##   once    every probe captures once
##   mixed   every second probe captures every frame, between the steps of the others
##   full    the atlas has room for fewer probes than there are (the harness sets reflection_count)
## Prints `RATLAS probes=.. mem=..` (texture memory added by the probes, in bytes), a PASS/FAIL line per ball and
## `RATLAS done, N failed`.
extends Node3D

const CELL := 4.0
const WALL := 0.1

var probe_count := 1
var mode := "once"
var picture := ""
var failed := 0


func _ready() -> void:
	var args := OS.get_cmdline_user_args()
	if OS.has_feature("web"):
		args = [
			str(JavaScriptBridge.eval("new URLSearchParams(location.search).get('probes') ?? '1'")),
			str(JavaScriptBridge.eval("new URLSearchParams(location.search).get('mode') ?? 'once'")),
		]
	if args.size() > 0:
		probe_count = int(args[0])
	if args.size() > 1:
		mode = args[1]
	if args.size() > 2:
		picture = args[2]
	_run.call_deferred()


func _colour(i: int) -> Color:
	# Neighbouring rooms get hues far apart.
	return Color.from_hsv(fmod(i * 5.0 / 16.0, 1.0), 0.9, 0.8 if i % 2 == 0 else 0.6)


func _origin(i: int) -> Vector3:
	return Vector3((i % 4 - 1.5) * CELL, (1.5 - i / 4) * CELL, 0)


func _box(size: Vector3, pos: Vector3, material: Material) -> void:
	var mesh := BoxMesh.new()
	mesh.size = size
	mesh.material = material
	var node := MeshInstance3D.new()
	node.mesh = mesh
	node.position = pos
	add_child(node)


func _room(i: int) -> void:
	var paint := StandardMaterial3D.new()
	paint.shading_mode = BaseMaterial3D.SHADING_MODE_UNSHADED
	paint.albedo_color = _colour(i)
	var at := _origin(i)
	var half := CELL / 2 - WALL / 2
	_box(Vector3(WALL, CELL, CELL), at + Vector3(-half, 0, 0), paint)
	_box(Vector3(WALL, CELL, CELL), at + Vector3(half, 0, 0), paint)
	_box(Vector3(CELL, WALL, CELL), at + Vector3(0, -half, 0), paint)
	_box(Vector3(CELL, WALL, CELL), at + Vector3(0, half, 0), paint)
	_box(Vector3(CELL, CELL, WALL), at + Vector3(0, 0, -half), paint)

	var mirror := StandardMaterial3D.new()
	mirror.metallic = 1.0
	mirror.roughness = 0.2
	var sphere := SphereMesh.new()
	sphere.radius = 1.0
	sphere.height = 2.0
	sphere.material = mirror
	var ball := MeshInstance3D.new()
	ball.mesh = sphere
	ball.position = at
	add_child(ball)


func _probe(i: int) -> void:
	var probe := ReflectionProbe.new()
	probe.position = _origin(i)
	probe.size = Vector3(CELL, CELL, CELL) - Vector3.ONE * 0.02
	probe.interior = true
	probe.blend_distance = 0.0
	probe.ambient_mode = ReflectionProbe.AMBIENT_DISABLED
	if mode == "mixed" and i % 2 == 1:
		probe.update_mode = ReflectionProbe.UPDATE_ALWAYS
	add_child(probe)


func _wait(frames: int) -> void:
	for i in frames:
		await get_tree().process_frame
	await RenderingServer.frame_post_draw


func _check(label: String, ok: bool, detail: String) -> void:
	if not ok:
		failed += 1
	print("RATLAS %s %s: %s" % ["PASS" if ok else "FAIL", label, detail])


func _run() -> void:
	var env := Environment.new()
	env.background_mode = Environment.BG_COLOR
	env.background_color = Color.BLACK
	# Some ambient light: without it no reflections are drawn either. Metal takes no diffuse light from it.
	env.ambient_light_source = Environment.AMBIENT_SOURCE_COLOR
	env.ambient_light_color = Color.WHITE
	env.ambient_light_energy = 0.3
	var world := WorldEnvironment.new()
	world.environment = env
	add_child(world)
	var camera := Camera3D.new()
	camera.projection = Camera3D.PROJECTION_ORTHOGONAL
	camera.size = CELL * 4
	camera.position = Vector3(0, 0, 20)
	add_child(camera)
	# All the rooms and balls are there whatever the probe count, so only the probes add memory.
	for i in 16:
		_room(i)
	await _wait(10)
	var before := RenderingServer.get_rendering_info(RenderingServer.RENDERING_INFO_TEXTURE_MEM_USED)
	for i in probe_count:
		_probe(i)
	# One probe that captures once is worked on at a time: its faces (six frames on the web) and then a level per frame.
	await _wait(20 + 16 * probe_count)
	var mem := RenderingServer.get_rendering_info(RenderingServer.RENDERING_INFO_TEXTURE_MEM_USED) - before
	print("RATLAS probes=%d mode=%s mem=%d" % [probe_count, mode, mem])

	var image := get_viewport().get_texture().get_image()
	if picture != "":
		image.save_png(picture)
	var scale := image.get_width() / (CELL * 4)
	var lit := 0
	for i in probe_count:
		var centre := camera.unproject_position(_origin(i))
		var seen := image.get_pixelv(Vector2i(centre + Vector2(-0.707 * scale, 0)))
		var want := _colour(i)
		# The reflection is dimmer than the wall (metal of 1.0, no tone curve), so hues are compared.
		var hue := absf(seen.h - want.h)
		hue = minf(hue, 1.0 - hue)
		if seen.v > 0.2:
			lit += 1
		elif mode == "full":
			continue # No place in the atlas for this one.
		_check("ball %d" % i, seen.v > 0.2 and hue < 0.05, "%s for %s" % [seen.to_html(false), want.to_html(false)])
	if mode == "full":
		# The harness gives the atlas one place.
		_check("full atlas", lit == 1, "%d of %d probes reflect" % [lit, probe_count])
	print("RATLAS done, %d failed" % failed)
	get_tree().quit(1 if failed else 0)
