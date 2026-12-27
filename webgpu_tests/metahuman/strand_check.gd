extends SceneTree
# The strand hair pass (metahuman/hair/strand_pass) against the ribbons it replaces, on the scene run.sh
# imported with the option on:
#   - hair pixels where the ribbons had them (the two masks overlap);
#   - an outline that fades over more than a pixel, where the ribbons' solid edge does not;
#   - its place inside the frame: a transparent quad behind the hair is hidden by it and one in front tints it;
#   - no trail behind a moving head under TAA;
#   - strands that sway with MetaHumanHairSimulator's guides, where the groom has them;
#   - the scene's shadows: a caster in front of a directional or spot light darkens the hair;
#   - the scene's fog (depth and volumetric) and the sky's ambient light reach the hair.
# Prints PASS/FAIL lines and DONE. Pictures go to res://strand_shots/.

const SIZE := Vector2i(512, 512)
# Changes a pixel by more than this, against the picture without hair, counts as hair.
const HAIR := 0.03

var failures := 0
var viewport: SubViewport
var environment: Environment
# The hair's coverage against the background, from the last outline_width() call.
var coverage := PackedFloat32Array()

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
	coverage = alpha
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

	# Solid hair against the background, and clear background: coverage is the strands' from the last call.
	var solid := PackedInt32Array()
	var clear := PackedInt32Array()
	for i in coverage.size():
		if coverage[i] > 0.8:
			solid.append(i)
		elif strand_mask[i] == 0 and ribbon_mask[i] == 0:
			clear.append(i)
	check(solid.size() > 200, "there are solid hair pixels against the background (%d)" % solid.size())
	await check_order(camera, center, solid, clear, grey)
	await check_taa(character, strand_mask, grey)
	await check_simulation(hair, grey)
	await check_shadows(center, solid, grey)
	await check_environment(solid, grey)
	finish()

# The mean of one channel of p_image over p_pixels.
func mean(p_image: Image, p_pixels: PackedInt32Array, channel: int) -> float:
	var data := p_image.get_data().to_float32_array()
	var sum := 0.0
	for i in p_pixels:
		sum += data[i * 3 + channel]
	return sum / maxf(p_pixels.size(), 1)

func green_quad(at: Vector3, towards: Vector3, side: float, alpha: float) -> MeshInstance3D:
	var quad := MeshInstance3D.new()
	var mesh := QuadMesh.new()
	mesh.size = Vector2(side, side)
	var material := StandardMaterial3D.new()
	material.shading_mode = BaseMaterial3D.SHADING_MODE_UNSHADED
	material.transparency = BaseMaterial3D.TRANSPARENCY_ALPHA
	material.albedo_color = Color(0, 1, 0, alpha)
	mesh.material = material
	quad.mesh = mesh
	viewport.add_child(quad)
	quad.look_at_from_position(at, towards, Vector3.UP, true)
	return quad

func check_order(camera: Camera3D, center: Vector3, solid: PackedInt32Array, clear: PackedInt32Array, grey: Color) -> void:
	var from := camera.global_position
	var plain := await shot(grey)
	var behind := green_quad(center + (center - from).normalized() * 0.4, from, 3.0, 1.0)
	var with_behind := await shot(grey)
	behind.queue_free()
	var front := green_quad(from.lerp(center, 0.3), from, 1.0, 0.5)
	var with_front := await shot(grey)
	front.queue_free()
	with_behind.save_png("res://strand_shots/quad_behind.png")
	with_front.save_png("res://strand_shots/quad_front.png")

	# A fully green quad behind shows on the clear background and not through the solid hair.
	var through := mean(with_behind, solid, 1) - mean(plain, solid, 1)
	var around := mean(with_behind, clear, 1) - mean(plain, clear, 1)
	check(through < 0.1 and around > 0.3, "hair hides a transparent quad behind it (green +%.3f on the hair, +%.3f beside it)" % [through, around])
	# A half transparent one in front tints the hair as much as anything else.
	var on_hair := mean(with_front, solid, 1) - mean(plain, solid, 1)
	check(on_hair > 0.25, "a transparent quad in front of the hair covers it (green +%.3f on the hair)" % on_hair)

func check_taa(character: Node3D, hair_mask: PackedByteArray, grey: Color) -> void:
	viewport.use_taa = true
	# The guides lag behind a moving head, which is sway and not a trail.
	var simulators := character.find_children("*", "MetaHumanHairSimulator", true, false)
	for simulator in simulators:
		simulator.simulating = false
	var home := character.position
	const STEP := Vector3(0.006, 0, 0)
	for i in 40:
		await process_frame
	var still := await shot(grey)
	character.position = home - STEP * 20
	for i in 40:
		await process_frame
	for i in 20:
		character.position += STEP
		await process_frame
	await RenderingServer.frame_post_draw
	var moving := viewport.get_texture().get_image()
	moving.convert(Image.FORMAT_RGBF)
	viewport.use_taa = false
	for simulator in simulators:
		simulator.simulating = true
	moving.save_png("res://strand_shots/taa_moving.png")
	still.save_png("res://strand_shots/taa_still.png")
	# On the hair's pixels (hair_mask is this camera's). With the hair's motion vectors about 6% of them
	# differ visibly from a still head's, without them about 15%.
	var changed := 0
	var total := 0
	var a := still.get_data().to_float32_array()
	var b := moving.get_data().to_float32_array()
	for i in hair_mask.size():
		if hair_mask[i]:
			var d := maxf(absf(a[i * 3] - b[i * 3]), maxf(absf(a[i * 3 + 1] - b[i * 3 + 1]), absf(a[i * 3 + 2] - b[i * 3 + 2])))
			changed += 1 if d > 0.06 else 0
			total += 1
	var share := float(changed) / maxf(total, 1)
	check(share < 0.1, "a head moving under TAA looks as a still one does, without a trail (%.3f of %d hair pixels differ)" % [share, total])

func check_simulation(hair: MetaHumanStrandHair, grey: Color) -> void:
	var simulator := hair.get_node_or_null(hair.simulator_path) as MetaHumanHairSimulator
	if not simulator or hair.strand_data.guide_bindings.is_empty():
		print("SKIP the groom is not simulated, so no strands sway")
		return
	# The ribbons only cast shadows now: wind changes the picture through the strands alone, or through
	# their shadow, which is off here.
	var sun: DirectionalLight3D = viewport.find_children("*", "DirectionalLight3D", false, false)[0]
	sun.shadow_enabled = false
	for i in 60:
		await process_frame
	var before := await shot(grey)
	hair.visible = false
	var bald := await shot(grey)
	hair.visible = true
	var calm := mask(before, bald)
	simulator.wind = Vector3(8, 0, 0)
	for i in 90:
		await process_frame
	var after := await shot(grey)
	simulator.wind = Vector3.ZERO
	after.save_png("res://strand_shots/wind.png")
	var moved := mask(after, before)
	var count := 0
	var hair_pixels := 0
	for i in moved.size():
		count += moved[i]
		hair_pixels += calm[i]
	check(count > hair_pixels / 20, "wind on the simulator moves the strands (%d pixels of %d changed)" % [count, hair_pixels])

func check_environment(solid: PackedInt32Array, grey: Color) -> void:
	for light in viewport.find_children("*", "Light3D", false, false):
		light.visible = false
	environment.ambient_light_color = Color(0.5, 0.5, 0.5)

	# Black hair in red fog is red only by the fog.
	environment.fog_light_color = Color(1, 0, 0)
	environment.fog_density = 1.0
	var clear_red := mean(await shot(grey), solid, 0)
	environment.fog_enabled = true
	var fogged := await shot(grey)
	environment.fog_enabled = false
	fogged.save_png("res://strand_shots/fog.png")
	var red := mean(fogged, solid, 0) - clear_red
	check(red > 0.2, "depth fog covers the hair (red +%.3f)" % red)

	environment.volumetric_fog_density = 0.5
	environment.volumetric_fog_albedo = Color.BLACK
	environment.volumetric_fog_emission = Color(1, 0, 0)
	environment.volumetric_fog_temporal_reprojection_enabled = false
	environment.volumetric_fog_enabled = true
	var thick := await shot(grey)
	environment.volumetric_fog_enabled = false
	thick.save_png("res://strand_shots/volumetric_fog.png")
	red = mean(thick, solid, 0) - clear_red
	check(red > 0.1, "volumetric fog covers the hair (red +%.3f)" % red)

	var sky_material := ProceduralSkyMaterial.new()
	for property in ["sky_top_color", "sky_horizon_color", "ground_bottom_color", "ground_horizon_color"]:
		sky_material.set(property, Color(0, 1, 0))
	environment.sky = Sky.new()
	environment.sky.sky_material = sky_material
	environment.ambient_light_source = Environment.AMBIENT_SOURCE_SKY
	environment.ambient_light_sky_contribution = 0.0
	var without := await shot(grey)
	environment.ambient_light_sky_contribution = 1.0
	for i in 20:
		await process_frame
	var with_sky := await shot(grey)
	with_sky.save_png("res://strand_shots/sky.png")
	var green := mean(with_sky, solid, 1) - mean(with_sky, solid, 0)
	var before := mean(without, solid, 1) - mean(without, solid, 0)
	check(green > before + 0.01, "a green sky's ambient light tints the hair (green over red %.3f, %.3f without the sky)" % [green, before])

func check_shadows(center: Vector3, solid: PackedInt32Array, grey: Color) -> void:
	var sun: DirectionalLight3D = viewport.find_children("*", "DirectionalLight3D", false, false)[0]
	viewport.positional_shadow_atlas_size = 2048
	environment.ambient_light_color = Color.BLACK
	var spot := SpotLight3D.new()
	spot.spot_range = 3.0
	spot.spot_angle = 30.0
	spot.light_energy = 4.0
	viewport.add_child(spot)
	for light: Light3D in [sun, spot]:
		sun.visible = light == sun
		spot.visible = light == spot
		light.shadow_enabled = true
		var towards := Vector3(0.3, 0.7, 0.65).normalized()
		if light == spot:
			spot.look_at_from_position(center + towards * 1.2, center)
		else:
			sun.look_at_from_position(center + towards, center)
		var lit := await shot(grey)
		var caster := MeshInstance3D.new()
		var box := BoxMesh.new()
		box.size = Vector3(0.6, 0.02, 0.6)
		caster.mesh = box
		caster.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_SHADOWS_ONLY
		viewport.add_child(caster)
		caster.look_at_from_position(center + towards * 0.45, center)
		caster.rotate_object_local(Vector3.RIGHT, PI / 2)
		var shaded := await shot(grey)
		caster.queue_free()
		var name := "spot" if light == spot else "sun"
		lit.save_png("res://strand_shots/%s_lit.png" % name)
		shaded.save_png("res://strand_shots/%s_shaded.png" % name)
		var before := mean(lit, solid, 1)
		var after := mean(shaded, solid, 1)
		check(before > 0.02 and after < before * 0.6, "a caster in front of the %s light darkens the hair (%.3f to %.3f)" % [name, before, after])

func finish() -> void:
	print("DONE failures=%d" % failures)
	quit(1 if failures else 0)
