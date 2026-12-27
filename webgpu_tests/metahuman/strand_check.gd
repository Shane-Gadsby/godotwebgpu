extends SceneTree
# The strand hair pass (metahuman/hair/strand_pass) against the ribbons it replaces, on the scene run.sh
# imported with the option on:
#   - hair pixels where the ribbons had them (the two masks overlap);
#   - an outline that fades over more than a pixel, where the ribbons' solid edge does not.
# Prints PASS/FAIL lines and DONE. Pictures go to res://strand_shots/.

const SIZE := Vector2i(512, 512)
# Changes a pixel by more than this, against the picture without hair, counts as hair.
const HAIR := 0.03

var failures := 0
var viewport: SubViewport
var environment: Environment

func check(ok: bool, what: String) -> void:
	if not ok:
		failures += 1
	print(("PASS " if ok else "FAIL ") + what)

func shot(background: Color) -> Image:
	environment.background_color = background
	for i in 3:
		await process_frame
	await RenderingServer.frame_post_draw
	var image := viewport.get_texture().get_image()
	image.convert(Image.FORMAT_RGBF)
	return image

# Pixels of p_image unlike p_base.
func mask(p_image: Image, p_base: Image) -> PackedByteArray:
	var out := PackedByteArray()
	out.resize(SIZE.x * SIZE.y)
	var a := p_image.get_data().to_float32_array()
	var b := p_base.get_data().to_float32_array()
	for i in out.size():
		var d := maxf(absf(a[i * 3] - b[i * 3]), maxf(absf(a[i * 3 + 1] - b[i * 3 + 1]), absf(a[i * 3 + 2] - b[i * 3 + 2])))
		out[i] = 1 if d > HAIR else 0
	return out

# p_mask grown by p_radius pixels.
func grown(p_mask: PackedByteArray, radius: int) -> PackedByteArray:
	var out := p_mask.duplicate()
	for y in SIZE.y:
		for x in SIZE.x:
			if p_mask[y * SIZE.x + x]:
				for dy in range(maxi(y - radius, 0), mini(y + radius + 1, SIZE.y)):
					for dx in range(maxi(x - radius, 0), mini(x + radius + 1, SIZE.x)):
						out[dy * SIZE.x + dx] = 1
	return out

# How many pixels the outline against the background takes to go from covered to clear: partly covered
# pixels for each pixel of the half-covered edge. Coverage comes from the same picture over black and
# over white.
func outline_width(on_black: Image, on_white: Image, empty_black: Image, empty_white: Image) -> float:
	var black := on_black.get_data().to_float32_array()
	var white := on_white.get_data().to_float32_array()
	var no_black := empty_black.get_data().to_float32_array()
	var no_white := empty_white.get_data().to_float32_array()
	var alpha := PackedFloat32Array()
	var open := PackedByteArray()
	alpha.resize(SIZE.x * SIZE.y)
	open.resize(SIZE.x * SIZE.y)
	for i in alpha.size():
		var span := no_white[i * 3 + 1] - no_black[i * 3 + 1]
		# Open pixels: background when there is no hair.
		open[i] = 1 if span > 0.5 else 0
		alpha[i] = 1.0 - clampf((white[i * 3 + 1] - black[i * 3 + 1]) / span, 0.0, 1.0) if open[i] else 0.0
	var partly := 0
	var edge := 0
	for y in range(1, SIZE.y - 1):
		for x in range(1, SIZE.x - 1):
			var i := y * SIZE.x + x
			if not open[i]:
				continue
			var a := alpha[i]
			if a > 0.05 and a < 0.95:
				partly += 1
			if a >= 0.5 and (alpha[i - 1] < 0.5 and open[i - 1] or alpha[i + 1] < 0.5 and open[i + 1] or alpha[i - SIZE.x] < 0.5 and open[i - SIZE.x] or alpha[i + SIZE.x] < 0.5 and open[i + SIZE.x]):
				edge += 1
	print("strand_check: %d partly covered, %d edge pixels" % [partly, edge])
	return float(partly) / maxf(edge, 1.0)

func _initialize() -> void:
	run.call_deferred()

func run() -> void:
	viewport = SubViewport.new()
	viewport.size = SIZE
	viewport.own_world_3d = true
	viewport.render_target_update_mode = SubViewport.UPDATE_ALWAYS
	root.add_child(viewport)
	environment = Environment.new()
	environment.background_mode = Environment.BG_COLOR
	environment.ambient_light_source = Environment.AMBIENT_SOURCE_COLOR
	environment.ambient_light_color = Color(0.5, 0.5, 0.5)
	environment.tonemap_mode = Environment.TONE_MAPPER_LINEAR
	# The background changes between shots: it must not light the hair.
	environment.reflected_light_source = Environment.REFLECTION_SOURCE_DISABLED
	var world := WorldEnvironment.new()
	world.environment = environment
	viewport.add_child(world)
	var light := DirectionalLight3D.new()
	light.rotation_degrees = Vector3(-30, 30, 0)
	viewport.add_child(light)
	var character: Node3D = (load("res://MH/head.dna") as PackedScene).instantiate()
	viewport.add_child(character)
	var strands := character.find_children("*_strand_pass", "MetaHumanStrandHair", true, false)
	check(strands.size() == 1, "the imported scene has a strand pass node (%d)" % strands.size())
	if strands.is_empty():
		finish()
		return
	var hair: MetaHumanStrandHair = strands[0]
	var data := hair.strand_data
	check(data.get_strand_count() > 1000, "the groom's strands are in the resource (%d strands, %d points)" % [data.get_strand_count(), data.get_point_count()])
	var center: Vector3 = hair.get_strand_transform() * data.get_aabb().get_center()
	var camera := Camera3D.new()
	camera.fov = 30
	camera.near = 0.05
	viewport.add_child(camera)
	camera.look_at_from_position(center + Vector3(0.45, 0.05, 0.85), center + Vector3(0, -0.02, 0))
	camera.make_current()

	var ribbon_nodes: Array[Node] = []
	for path in hair.fallback_meshes:
		ribbon_nodes.append(hair.get_node(path))
	var grey := Color(0.5, 0.5, 0.5)

	# No hair at all.
	hair.visible = false
	await process_frame
	await process_frame
	var shown := {}
	for node in ribbon_nodes:
		shown[node] = node.visible
		node.visible = false
	var bald := await shot(grey)
	var bald_black := await shot(Color.BLACK)
	var bald_white := await shot(Color.WHITE)
	for node in ribbon_nodes:
		node.visible = shown[node]

	var ribbons := await shot(grey)
	var ribbons_black := await shot(Color.BLACK)
	var ribbons_white := await shot(Color.WHITE)

	hair.visible = true
	var strand_shot := await shot(grey)
	var strands_black := await shot(Color.BLACK)
	var strands_white := await shot(Color.WHITE)
	check(hair.is_strand_pass_active(), "the strand pass is active")

	DirAccess.make_dir_recursive_absolute("res://strand_shots")
	bald.save_png("res://strand_shots/bald.png")
	ribbons.save_png("res://strand_shots/ribbons.png")
	strand_shot.save_png("res://strand_shots/strands.png")

	var ribbon_mask := mask(ribbons, bald)
	var strand_mask := mask(strand_shot, bald)
	# Ribbons are drawn at least a pixel or two wider than the strands they stand for, so a ribbon pixel
	# counts as covered with strand hair within 2 px of it.
	var near_strands := grown(strand_mask, 2)
	var both := 0
	var near := 0
	var ribbon_count := 0
	var strand_count := 0
	for i in ribbon_mask.size():
		ribbon_count += ribbon_mask[i]
		strand_count += strand_mask[i]
		both += ribbon_mask[i] & strand_mask[i]
		near += ribbon_mask[i] & near_strands[i]
	var covered := float(near) / maxf(ribbon_count, 1)
	var precision := float(both) / maxf(strand_count, 1)
	check(covered > 0.85 and precision > 0.85, "strands cover the pixels the ribbons did (%.3f of %d ribbon pixels within 2 px, %.3f exactly; %.3f of %d strand pixels are on ribbons)" % [covered, ribbon_count, float(both) / maxf(ribbon_count, 1), precision, strand_count])

	var ribbon_edge := outline_width(ribbons_black, ribbons_white, bald_black, bald_white)
	var strand_edge := outline_width(strands_black, strands_white, bald_black, bald_white)
	check(strand_edge > 1.0 and ribbon_edge < 1.0, "the strands' outline is wider than one pixel (%.2f; ribbons %.2f)" % [strand_edge, ribbon_edge])
	finish()

func finish() -> void:
	print("DONE failures=%d" % failures)
	quit(1 if failures else 0)
