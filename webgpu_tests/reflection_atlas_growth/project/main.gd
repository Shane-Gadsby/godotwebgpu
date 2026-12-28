## Closed rooms in a grid, each with its own wall colour, a mirror-like ball and a reflection probe. The probes are
## added one at a time, so the reflection atlas grows under the ones already drawn (1, 2, 4, 8, 16 layers).
##
## Prints `RAGROW probes=.. mem=..` (texture memory added by the probes, in bytes) at 1, 3 and 9 probes, a FAIL line for
## every ball whose picture changed or went wrong, and `RAGROW done, N failed`. `-- [picture.png]` keeps the last frame.
extends Node3D

const CELL := 4.0
const WALL := 0.1
const PROBES := 9
# Most texture memory the probes may add, at the default size of 256: a layer of the array is 6 MiB, a slot's
# filtering texture 1.5 MiB, and the capture's cube and depth buffer a few MiB. Without growth 1 probe adds 390 MiB.
const LIMITS := { 1: 24 << 20, 3: 48 << 20, 9: 140 << 20 }

var failed := 0
var camera: Camera3D
var seen: Array[PackedByteArray] = []
var web := OS.has_feature("web")


func _ready() -> void:
	var args := OS.get_cmdline_user_args()
	if args.size() > 2 and args[1] == "mixed":
		_run_mixed.call_deferred(int(args[2]), args[0])
	else:
		_run.call_deferred()


func _colour(i: int) -> Color:
	return Color.from_hsv(fmod(i * 4.0 / 9.0, 1.0), 0.9, 0.8 if i % 2 == 0 else 0.6)


func _origin(i: int) -> Vector3:
	return Vector3((i % 3 - 1) * CELL, (1 - i / 3) * CELL, 0)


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


func _probe(i: int, always := false) -> void:
	var probe := ReflectionProbe.new()
	probe.position = _origin(i)
	probe.size = Vector3(CELL, CELL, CELL) - Vector3.ONE * 0.02
	probe.interior = true
	probe.blend_distance = 0.0
	probe.ambient_mode = ReflectionProbe.AMBIENT_DISABLED
	if always:
		probe.update_mode = ReflectionProbe.UPDATE_ALWAYS
	add_child(probe)


func _frames(count: int) -> void:
	for i in count:
		await get_tree().process_frame
	await RenderingServer.frame_post_draw


# On the web a read back arrives a few frames after it is asked for, and until then the image is empty.
func _image() -> Image:
	var image := get_viewport().get_texture().get_image()
	while web and (image == null or image.is_empty()):
		await _frames(1)
		image = get_viewport().get_texture().get_image()
	return image


func _ball(image: Image, i: int) -> Image:
	var scale := image.get_width() / (CELL * 3)
	var centre := camera.unproject_position(_origin(i))
	var half := int(scale * 0.95)
	return image.get_region(Rect2i(Vector2i(centre) - Vector2i(half, half), Vector2i(half, half) * 2))


func _fail(detail: String) -> void:
	failed += 1
	print("RAGROW FAIL %s" % detail)


# Every ball already drawn still looks exactly as it did.
func _unchanged(image: Image, when: String) -> void:
	for i in seen.size():
		if _ball(image, i).get_data() != seen[i]:
			_fail("ball %d changed %s" % [i, when])


func _scene() -> void:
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
	camera = Camera3D.new()
	camera.projection = Camera3D.PROJECTION_ORTHOGONAL
	camera.size = CELL * 3
	camera.position = Vector3(0, 0, 20)
	add_child(camera)
	# All the rooms and balls are there from the start, so only the probes add memory.
	for i in PROBES:
		_room(i)


# A probe that captures every frame, one that captures once, and a second every-frame one `delay` frames later, which
# grows the atlas from 2 layers to 4. With a short delay the once probe is half way through its filtering at that
# moment. The picture must be the same whatever the delay.
func _run_mixed(delay: int, picture: String) -> void:
	_scene()
	_probe(0, true)
	await _frames(20)
	_probe(1)
	await _frames(delay)
	_probe(2, true)
	await _frames(80)
	var image := await _image()
	image.save_png(picture)
	for i in 3:
		var at := image.get_pixelv(Vector2i(camera.unproject_position(_origin(i)) + Vector2(-0.707 * image.get_width() / (CELL * 3), 0)))
		var hue := absf(at.h - _colour(i).h)
		if at.v <= 0.2 or minf(hue, 1.0 - hue) >= 0.05:
			_fail("ball %d is %s, its room %s" % [i, at.to_html(false), _colour(i).to_html(false)])
	print("RAGROW done, %d failed" % failed)
	get_tree().quit(1 if failed else 0)


func _run() -> void:
	_scene()
	await _frames(10)
	var before := RenderingServer.get_rendering_info(RenderingServer.RENDERING_INFO_TEXTURE_MEM_USED)
	print("RAGROW renderer=%s adapter=%s" % [RenderingServer.get_current_rendering_method(), RenderingServer.get_video_adapter_name()])

	var image: Image
	for i in PROBES:
		_probe(i)
		# Look at every frame while the new probe is captured and filtered, the one after the array grew among them.
		for frame in 40:
			await _frames(1)
			if not web:
				_unchanged(get_viewport().get_texture().get_image(), "%d frames after probe %d was added" % [frame + 1, i])
		if web:
			get_viewport().get_texture().get_image()
			await _frames(6)
		image = await _image()
		_unchanged(image, "after probe %d was added" % i)
		var ball := _ball(image, i)
		seen.append(ball.get_data())
		# The reflection is dimmer than the wall (metal of 1.0, no tone curve), so hues are compared.
		var at := image.get_pixelv(Vector2i(camera.unproject_position(_origin(i)) + Vector2(-0.707 * image.get_width() / (CELL * 3), 0)))
		var want := _colour(i)
		var hue := absf(at.h - want.h)
		hue = minf(hue, 1.0 - hue)
		if at.v <= 0.2 or hue >= 0.05:
			_fail("ball %d is %s, its room %s" % [i, at.to_html(false), want.to_html(false)])
		var count := i + 1
		if LIMITS.has(count):
			var mem := RenderingServer.get_rendering_info(RenderingServer.RENDERING_INFO_TEXTURE_MEM_USED) - before
			print("RAGROW probes=%d mem=%d" % [count, mem])
			if mem > LIMITS[count]:
				_fail("%d probes added %d bytes, more than %d" % [count, mem, LIMITS[count]])

	var args := OS.get_cmdline_user_args()
	if args.size() > 0:
		image.save_png(args[0])
	print("RAGROW done, %d failed" % failed)
	get_tree().quit(1 if failed else 0)
