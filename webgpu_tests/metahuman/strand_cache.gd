extends Node3D
# Task 1199. What the strand pass keeps on the card: one copy of each groom for every viewport, kept while a strand
# hair is in the tree, the room of a freed groom given to the next without disturbing the others, and all of it gone
# with the last. Run by strand_cache.sh. Prints a line a check and quits 1 when one fails.

const ACROSS := 180
const POINTS := 6
# Pictures no further apart than this, by difference(), show the same thing.
const SAME := 0.5

var failed := 0
var hairs: Node3D

func _ready() -> void:
	var env := Environment.new()
	env.background_mode = Environment.BG_COLOR
	env.background_color = Color(0.5, 0.55, 0.6)
	env.ambient_light_source = Environment.AMBIENT_SOURCE_COLOR
	env.ambient_light_color = Color(0.6, 0.6, 0.6)
	var we := WorldEnvironment.new()
	we.environment = env
	add_child(we)
	var sun := DirectionalLight3D.new()
	sun.rotation_degrees = Vector3(-60, 20, 0)
	sun.shadow_enabled = true
	add_child(sun)
	var floor_mesh := MeshInstance3D.new()
	var plane := PlaneMesh.new()
	floor_mesh.mesh = plane
	floor_mesh.position.y = -0.15
	add_child(floor_mesh)
	var cam := Camera3D.new()
	cam.fov = 40
	add_child(cam)
	cam.look_at_from_position(Vector3(0, 0.15, 0.7), Vector3.ZERO)
	hairs = Node3D.new()
	add_child(hairs)
	# What the renderer keeps after a second viewport has been is there before anything is counted.
	var warm := add_view()
	await frames(10)
	warm.queue_free()
	await frames(10)
	var empty := buffers()

	var a := add_hair(groom(Color(0.8, 0.1, 0.1)), -0.2)
	var only_a := await shot()
	var one := buffers()
	var b := add_hair(groom(Color(0.1, 0.1, 0.8)), 0.2)
	var both := await shot()
	var two := buffers()
	var groom_bytes := ACROSS * ACROSS * POINTS * 24
	check(one - empty > groom_bytes, "the first groom is on the card (%d bytes for %d)" % [one - empty, groom_bytes])
	check(two - one > groom_bytes / 2, "the second groom joins it (%d bytes)" % (two - one))
	check(differ(only_a, both), "the second groom is drawn")
	check(!differ(crop(only_a, 0), crop(both, 0)), "the first groom looks as it did before the second joined")

	# A second viewport on the same world has its own screen buffers, but not its own grooms. No sun shadow while
	# counting: its buffer is each viewport's own, the size of a cascade, and would hide the grooms.
	sun.shadow_enabled = false
	await frames(10)
	var alone := buffers()
	var view := add_view()
	await frames(10)
	var shared := buffers() - alone
	check(shared < groom_bytes, "a second viewport copies no groom (%d bytes more)" % shared)
	view.queue_free()
	sun.shadow_enabled = true
	await frames(10)
	two = buffers()

	# A hidden head keeps its place.
	b.visible = false
	await frames(10)
	b.visible = true
	check(!differ(await shot(), both), "a groom shown again looks the same")

	# The first head is freed and nothing else holds its groom, while the second goes on drawing from the buffer.
	a.queue_free()
	await frames(10)
	var after_free := await shot()
	check(!differ(crop(after_free, 1), crop(both, 1)), "the groom left is untouched by the other's going")
	check(differ(crop(after_free, 0), crop(both, 0)), "the freed head is gone")
	var c := add_hair(groom(Color(0.8, 0.1, 0.1)), -0.2)
	check(!differ(await shot(), both), "a new groom in the freed room looks as the first did")
	check(buffers() <= two + 65536, "and takes no more memory (%d bytes over)" % (buffers() - two))

	# The last strand hair leaves: nothing stays.
	b.queue_free()
	c.queue_free()
	await frames(10)
	check(buffers() <= empty + groom_bytes / 8, "the last strand hair takes the buffers with it (%d bytes left)" % (buffers() - empty))

	# Quit with a head in the tree: the shutdown frees the same, and strand_cache.sh reads the log for leaks.
	add_hair(groom(Color(0.1, 0.6, 0.1)), 0.0)
	await frames(10)
	print("STRANDCACHE done, %d failed" % failed)
	get_tree().quit(1 if failed else 0)

func add_view() -> SubViewport:
	var view := SubViewport.new()
	view.size = Vector2i(64, 64)
	view.render_target_update_mode = SubViewport.UPDATE_ALWAYS
	add_child(view)
	var camera := Camera3D.new()
	view.add_child(camera)
	camera.look_at_from_position(Vector3(0, 0.15, 0.7), Vector3.ZERO)
	camera.current = true
	return view

func check(ok: bool, what: String) -> void:
	print("STRANDCACHE %s: %s" % ["ok" if ok else "FAIL", what])
	if not ok:
		failed += 1

func frames(n: int) -> void:
	for i in n:
		await get_tree().process_frame

func shot() -> Image:
	await frames(10)
	await RenderingServer.frame_post_draw
	return get_viewport().get_texture().get_image()

# The left (0) or right (1) half of the picture.
func crop(image: Image, side: int) -> Image:
	var w := image.get_width() / 2
	return image.get_region(Rect2i(side * (image.get_width() - w), 0, w, image.get_height()))

# The mean difference of two pictures averaged over 8 by 8 pixel blocks, 8 bit steps: the pass dithers by a strand's
# number among all drawn, so a head's pixels move a little as others come and go, and its shape and colour do not.
func difference(x: Image, y: Image) -> float:
	var small := []
	for image: Image in [x.duplicate(), y.duplicate()]:
		image.convert(Image.FORMAT_RGB8)
		image.resize(image.get_width() / 8, image.get_height() / 8, Image.INTERPOLATE_BILINEAR)
		small.append(image.get_data())
	var sum := 0
	for i in small[0].size():
		sum += absi(small[0][i] - small[1][i])
	return float(sum) / small[0].size()

func differ(x: Image, y: Image) -> bool:
	var d := difference(x, y)
	print("STRANDCACHE difference %.3f" % d)
	return d > SAME

func buffers() -> int:
	return RenderingServer.get_rendering_device().get_memory_usage(RenderingDevice.MEMORY_BUFFERS)

func add_hair(data: Resource, x: float) -> Node3D:
	var hair = ClassDB.instantiate("MetaHumanStrandHair")
	hair.strand_data = data
	hair.position = Vector3(x, 0, 0)
	hairs.add_child(hair)
	return hair

# A tuft of ACROSS by ACROSS upright strands, 12 cm across and 16 cm tall.
func groom(color: Color) -> Resource:
	var points := PackedFloat32Array()
	var attributes := PackedInt32Array()
	for y in ACROSS:
		for x in ACROSS:
			for i in POINTS:
				var t := float(i) / (POINTS - 1)
				points.append_array([(x / float(ACROSS) - 0.5) * 0.12, t * 0.16 - 0.08, (y / float(ACROSS) - 0.5) * 0.12, 0.0001])
				var word := int(t * 4095.0) | (((x * 7 + y * 13) % 1024) << 12)
				if i == POINTS - 1:
					word -= 2147483648
				attributes.append(word)
	var data = ClassDB.instantiate("MetaHumanStrandData")
	data.points = points
	data.attributes = attributes
	for property in ["root_color", "tip_color", "variation_a", "variation_b", "hair_color"]:
		data.set(property, color)
	var density = ClassDB.instantiate("MetaHumanHairDensity")
	density.size = Vector3i(8, 8, 8)
	density.origin = Vector3(-0.07, -0.09, -0.07)
	density.extent = Vector3(0.14, 0.18, 0.14)
	var voxels := PackedByteArray()
	voxels.resize(8 * 8 * 8 * 2)
	data.density = density
	density.data = voxels
	return data
