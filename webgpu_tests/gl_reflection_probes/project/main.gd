## Lights a sphere with overlapping reflection probes, each of which captures a room of one flat color, and saves a
## picture of each case to the folder after "--". With a second folder (the same pictures drawn by Forward+), it
## judges the Compatibility renderer against them, then checks what only the Compatibility renderer does: a probe
## takes over the slot of one that is out of view, and captures its faces over several frames.
extends Node

const SIZE := Vector2i(256, 256)
const PATCH := 4 # Half size of the sampled square, in pixels.
const TOLERANCE := 6.0 # Allowed difference from Forward+, in 8-bit steps.
const FRAMES := 45 # Enough for every probe of a case to be captured and filtered.

# name -> [center, size, color]. Forward+ and Mobile prefer the smaller probe, so D, C, B, A.
const ROOMS := {
	"A": [Vector3(0, 0, 0), Vector3(40, 20, 20), Color(0.8, 0.1, 0.1)],
	"B": [Vector3(-3, 0, 0), Vector3(14, 10, 10), Color(0.1, 0.8, 0.1)],
	"C": [Vector3(3, 0, 0), Vector3(8, 8, 8), Color(0.1, 0.1, 0.8)],
	"D": [Vector3(0, 0, 0), Vector3(5, 6, 6), Color(0.8, 0.8, 0.1)],
	"E": [Vector3(9, 0, 0), Vector3(7, 8, 8), Color(0.1, 0.8, 0.8)],
}

# name -> {"rooms": letters in creation order, "at": sphere position, options}.
const CASES := {
	"one": {"rooms": "A", "at": Vector3(0, 0, 0)},
	"one_blend": {"rooms": "C", "at": Vector3(6, 0, 0)},
	# Two probes: the smaller one's blend zone lets the larger one through.
	"two_blend": {"rooms": "AC", "at": Vector3(6, 0, 0)},
	"two_blend_reversed": {"rooms": "CA", "at": Vector3(6, 0, 0)},
	"two_intensity": {"rooms": "AC", "at": Vector3(3, 0, 0), "intensity": {"C": 0.5}},
	"two_exterior": {"rooms": "AC", "at": Vector3(6, 0, 0), "exterior": true},
	# More than two probes around the sphere: the two smallest must win, in any creation order.
	"three_inside_c": {"rooms": "ABC", "at": Vector3(3, 0, 0)},
	"three_blend_c": {"rooms": "ABC", "at": Vector3(6, 0, 0)},
	"four_inside_d": {"rooms": "ABCD", "at": Vector3(0.5, 0, 0)},
	"four_inside_d_reversed": {"rooms": "DCBA", "at": Vector3(0.5, 0, 0)},
	"four_blend_d": {"rooms": "ABCD", "at": Vector3(-2, 0, 0)},
	# The small C adds nothing here once E has blended: the big A, which fills the rest, is the second probe.
	"big_one_fills": {"rooms": "ACE", "at": Vector3(6.5, 0, 0)},
	# D covers a large sphere's center alone, but not its front, where Forward+ fills in with B: B has more weight of
	# its own at the center than the smaller C.
	"fill_in_front": {"rooms": "ABCD", "at": Vector3(0, 0, 0), "scale": 4.0},
	# The sphere moves after the probes were captured, with no change of which probes touch it.
	"four_moved": {"rooms": "ABCD", "at": Vector3(2, 0, 0), "move_to": Vector3(-2, 0, 0)},
	# Probe ambient light on a matte sphere.
	"ambient_color": {"rooms": "AC", "at": Vector3(6, 0, 0), "matte": true, "ambient": ReflectionProbe.AMBIENT_COLOR},
	"ambient_environment": {"rooms": "ABC", "at": Vector3(6, 0, 0), "matte": true, "ambient": ReflectionProbe.AMBIENT_ENVIRONMENT},
}

# Pictures judged over every pixel, drawn with "max_per_object" raised (a third folder after "--" is given then).
# "bays" rooms stand in a row under one wall, or around one sphere; "painted" rooms show a color ramp on each face.
# Painted rooms are judged against the two-probe cube maps, which the array of octahedral maps must reproduce. (Against
# Forward+ rough reflections are some 17 steps off with either.) Rooms with more than two probes over them are judged
# against Forward+.
const PICTURES := {
	"painted_mirror": {"bays": 1, "painted": true, "roughness": 0.0},
	"painted_rough": {"bays": 1, "painted": true, "roughness": 0.5},
	"painted_rough_always": {"bays": 1, "painted": true, "roughness": 0.5, "always": true},
	"painted_box_projected": {"bays": 1, "painted": true, "roughness": 0.0, "box": true},
	"many_wall": {"bays": 8, "painted": false, "roughness": 0.0},
	"many_sphere": {"bays": 8, "painted": false, "roughness": 0.0, "nested": true},
}
const PICTURE_MEAN := 1.5 # Mean difference of the pixels, in 8-bit steps.
const PICTURE_STRAY := 0.03 # Share of pixels that may be further off than 10 steps: the edges between painted faces.

var out_dir := ""
var reference_dir := ""
var cube_dir := "" # The pictures of the two-probe path, given when the array path is drawn.
var failures := 0


func _ready() -> void:
	var args := OS.get_cmdline_user_args()
	out_dir = args[0] if args.size() > 0 else "user://shots"
	reference_dir = args[1] if args.size() > 1 else ""
	cube_dir = args[2] if args.size() > 2 else ""
	DirAccess.make_dir_recursive_absolute(out_dir)
	_run.call_deferred()


func _run() -> void:
	for case_name in CASES:
		await _case(case_name, CASES[case_name])
	for picture_name in PICTURES:
		await _picture(picture_name, PICTURES[picture_name])
	if RenderingServer.get_current_rendering_method() == "gl_compatibility" and not reference_dir.is_empty():
		await _slot_reuse()
		await _spread_faces()
	print("FAILED: %d" % failures if failures else "PASSED")
	get_tree().quit(1 if failures else 0)


func _material(color: Color, matte: bool) -> StandardMaterial3D:
	var material := StandardMaterial3D.new()
	material.albedo_color = color
	material.metallic = 0.0 if matte else 1.0
	material.roughness = 1.0 if matte else 0.0
	return material


func _viewport() -> SubViewport:
	var viewport := SubViewport.new()
	viewport.size = SIZE
	viewport.own_world_3d = true
	viewport.render_target_update_mode = SubViewport.UPDATE_ALWAYS
	add_child(viewport)
	var environment := Environment.new()
	# A sky of one gray: a plain background color is not reflected by the Compatibility renderer. A material that
	# converts its colors, because the two renderers read a sky shader's COLOR differently.
	var sky_material := ProceduralSkyMaterial.new()
	for property in ["sky_top_color", "sky_horizon_color", "ground_bottom_color", "ground_horizon_color"]:
		sky_material.set(property, Color(0.5, 0.5, 0.5))
	environment.sky = Sky.new()
	environment.sky.sky_material = sky_material
	environment.background_mode = Environment.BG_SKY
	environment.ambient_light_source = Environment.AMBIENT_SOURCE_COLOR
	environment.ambient_light_color = Color(0.7, 0.7, 0.7)
	var world_environment := WorldEnvironment.new()
	world_environment.environment = environment
	viewport.add_child(world_environment)
	var camera := Camera3D.new()
	camera.name = "Camera"
	camera.projection = Camera3D.PROJECTION_ORTHOGONAL
	camera.size = 2.0
	camera.cull_mask = 1
	camera.position = Vector3(0, 0, 9)
	viewport.add_child(camera)
	return viewport


## A probe and the room only it captures: a box of one color on a render layer of its own.
func _room(viewport: SubViewport, layer: int, center: Vector3, size: Vector3, color: Color) -> ReflectionProbe:
	var box := MeshInstance3D.new()
	var mesh := BoxMesh.new()
	mesh.size = Vector3(60, 60, 60)
	box.mesh = mesh
	var material := StandardMaterial3D.new()
	material.shading_mode = BaseMaterial3D.SHADING_MODE_UNSHADED
	material.cull_mode = BaseMaterial3D.CULL_FRONT
	material.albedo_color = color
	box.material_override = material
	box.layers = 1 << layer
	box.position = center
	viewport.add_child(box)
	var probe := ReflectionProbe.new()
	probe.position = center
	probe.size = size
	probe.blend_distance = 2.0
	probe.interior = true
	probe.max_distance = 100.0
	probe.cull_mask = 1 << layer
	probe.reflection_mask = 1
	probe.ambient_mode = ReflectionProbe.AMBIENT_DISABLED
	viewport.add_child(probe)
	return probe


func _sphere(viewport: SubViewport, at: Vector3, matte: bool) -> MeshInstance3D:
	var sphere := MeshInstance3D.new()
	var mesh := SphereMesh.new()
	mesh.radius = 0.5
	mesh.height = 1.0
	sphere.mesh = mesh
	sphere.material_override = _material(Color.WHITE, matte)
	sphere.position = at
	viewport.add_child(sphere)
	return sphere


func _look_at(viewport: SubViewport, at: Vector3) -> void:
	viewport.get_node("Camera").position = Vector3(at.x, at.y, 9)


func _frames(count: int) -> void:
	for i in count:
		await get_tree().process_frame
	await RenderingServer.frame_post_draw


func _center(image: Image) -> Color:
	var sum := Color(0, 0, 0)
	var count := 0
	for y in range(SIZE.y / 2 - PATCH, SIZE.y / 2 + PATCH):
		for x in range(SIZE.x / 2 - PATCH, SIZE.x / 2 + PATCH):
			sum += image.get_pixel(x, y)
			count += 1
	return sum / count


func _bytes(color: Color) -> Vector3i:
	return Vector3i(color.r8, color.g8, color.b8)


func _check(passed: bool, what: String) -> void:
	print("%s %s" % ["ok  " if passed else "FAIL", what])
	if not passed:
		failures += 1


func _case(case_name: String, case: Dictionary) -> void:
	var viewport := _viewport()
	var layer := 1
	for letter in case.rooms:
		var room: Array = ROOMS[letter]
		var probe := _room(viewport, layer, room[0], room[1], room[2])
		probe.intensity = case.get("intensity", {}).get(letter, 1.0)
		probe.interior = not case.get("exterior", false)
		probe.ambient_mode = case.get("ambient", ReflectionProbe.AMBIENT_DISABLED)
		probe.ambient_color = room[2]
		layer += 1
	var sphere := _sphere(viewport, case.at, case.get("matte", false))
	sphere.scale = Vector3.ONE * case.get("scale", 1.0)
	_look_at(viewport, case.at)
	await _frames(FRAMES)
	if case.has("move_to"):
		sphere.position = case.move_to
		_look_at(viewport, case.move_to)
		await _frames(4)
	var image := viewport.get_texture().get_image()
	image.save_png(out_dir.path_join(case_name + ".png"))
	var color := _center(image)
	if not reference_dir.is_empty():
		var reference := _center(Image.load_from_file(reference_dir.path_join(case_name + ".png")))
		var difference := (_bytes(color) - _bytes(reference)).abs()
		_check(maxi(difference.x, maxi(difference.y, difference.z)) <= TOLERANCE,
				"%s: %s, Forward+ %s" % [case_name, _bytes(color), _bytes(reference)])
	else:
		print("%s: %s" % [case_name, _bytes(color)])
	viewport.queue_free()
	await _frames(2)


## A color ramp across each of a box mesh's six faces, so that a turned or mirrored map shows.
func _paint() -> Texture2D:
	var image := Image.create_empty(96, 64, false, Image.FORMAT_RGB8)
	for y in image.get_height():
		for x in image.get_width():
			var face := x / 32 + (y / 32) * 3
			image.set_pixel(x, y, Color((x % 32) / 31.0, (y % 32) / 31.0, face / 5.0))
	return ImageTexture.create_from_image(image)


func _picture(case_name: String, case: Dictionary) -> void:
	var bays: int = case.bays
	var viewport := _viewport()
	var camera: Camera3D = viewport.get_node("Camera")
	var nested: bool = case.get("nested", false)
	for i in bays:
		# Bays in a row, or rooms around one point that each cover it in part.
		var center := Vector3((i - (bays - 1) / 2.0) * 8.0, 0, 0)
		if nested:
			center = Vector3(cos(TAU * i / bays), sin(TAU * i / bays), 0) * 3.0
		var color := Color.from_hsv(float(i) / bays, 0.9, 0.8)
		var probe := _room(viewport, i + 1, center, Vector3(10, 10, 10), color)
		probe.blend_distance = 5.0 if nested else 1.0
		probe.box_projection = case.get("box", false)
		if case.get("always", false):
			probe.update_mode = ReflectionProbe.UPDATE_ALWAYS
		if case.painted:
			var paint := (viewport.get_child(viewport.get_child_count() - 2) as MeshInstance3D).material_override as StandardMaterial3D
			paint.albedo_color = Color.WHITE
			paint.albedo_texture = _paint()
	var object: MeshInstance3D
	if bays == 8 and not nested:
		object = MeshInstance3D.new()
		var quad := QuadMesh.new()
		quad.size = Vector2(64, 8)
		object.mesh = quad
		object.material_override = _material(Color.WHITE, false)
		viewport.add_child(object)
		camera.size = 64.0
	else:
		object = _sphere(viewport, Vector3.ZERO, false)
		camera.size = 1.1
	(object.material_override as StandardMaterial3D).roughness = case.roughness
	await _frames(FRAMES * 2)
	var image := viewport.get_texture().get_image()
	image.save_png(out_dir.path_join(case_name + ".png"))
	if not cube_dir.is_empty():
		var reference := Image.load_from_file((cube_dir if case.painted else reference_dir).path_join(case_name + ".png"))
		var sum := 0
		var stray := 0
		for y in SIZE.y:
			for x in SIZE.x:
				var difference := (_bytes(image.get_pixel(x, y)) - _bytes(reference.get_pixel(x, y))).abs()
				var steps := maxi(difference.x, maxi(difference.y, difference.z))
				sum += steps
				stray += int(steps > 10)
		var mean := float(sum) / (SIZE.x * SIZE.y)
		var share := float(stray) / (SIZE.x * SIZE.y)
		_check(mean <= PICTURE_MEAN and share <= PICTURE_STRAY, "%s: mean %.2f steps, %.1f%% over 10, from %s" % [
				case_name, mean, share * 100.0, "the cube maps" if case.painted else "Forward+"])
	viewport.queue_free()
	await _frames(2)


## With one atlas slot, a probe that comes into view takes the slot of the one that left it.
func _slot_reuse() -> void:
	ProjectSettings.set_setting("rendering/reflections/reflection_atlas/reflection_count", 1)
	var viewport := _viewport()
	_room(viewport, 1, Vector3.ZERO, Vector3(8, 8, 8), ROOMS.A[2])
	_room(viewport, 2, Vector3(200, 0, 0), Vector3(8, 8, 8), ROOMS.B[2])
	_sphere(viewport, Vector3.ZERO, false)
	_sphere(viewport, Vector3(200, 0, 0), false)
	var steps := [["first probe", Vector3.ZERO, 0], ["second probe", Vector3(200, 0, 0), 1], ["first probe again", Vector3.ZERO, 0]]
	for step in steps:
		_look_at(viewport, step[1])
		await _frames(FRAMES)
		var color := _center(viewport.get_texture().get_image())
		var reflects: bool = color.r > 0.6 and color.g < 0.3 if step[2] == 0 else color.g > 0.6 and color.r < 0.3
		_check(reflects, "one atlas slot, %s: %s" % [step[0], _bytes(color)])
	viewport.queue_free()
	ProjectSettings.set_setting("rendering/reflections/reflection_atlas/reflection_count", 64)
	await _frames(2)


## Frames from a probe's creation until it shows on the sphere, with the setting at `faces` faces a frame.
func _frames_until_reflected(faces: int) -> int:
	ProjectSettings.set_setting("rendering/gl_compatibility/reflection_probes/faces_per_frame", faces)
	await _frames(2)
	var viewport := _viewport()
	_sphere(viewport, Vector3.ZERO, false)
	await _frames(3)
	_room(viewport, 1, Vector3.ZERO, Vector3(8, 8, 8), ROOMS.A[2])
	var frames := 0
	while frames < FRAMES:
		await _frames(1)
		frames += 1
		var color := _center(viewport.get_texture().get_image())
		if color.r > 0.6:
			break
	viewport.queue_free()
	await _frames(2)
	return frames


func _spread_faces() -> void:
	var together := await _frames_until_reflected(6)
	var spread := await _frames_until_reflected(1)
	_check(together < FRAMES and spread < FRAMES and spread >= together + 5,
			"faces over frames: shows after %d frames with 6 faces a frame, after %d with 1" % [together, spread])
