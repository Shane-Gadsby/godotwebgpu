extends SceneTree
# The strand hair pass (metahuman/hair/strand_pass) against the ribbons it replaces, on the scene run.sh
# imported with the option on:
#   - hair pixels where the ribbons had them (the two masks overlap);
#   - an outline that fades over more than a pixel, where the ribbons' solid edge does not;
#   - its place inside the frame: a transparent quad behind the hair is hidden by it and one in front tints it;
#   - no trail behind a moving head under TAA;
#   - strands that sway with MetaHumanHairSimulator's guides, where the groom has them;
#   - the scene's shadows: a caster in front of a directional or spot light darkens the hair;
#   - the scene's fog (depth and volumetric) and the sky's ambient light reach the hair;
#   - an area light lights the strands about as brightly as it lights the ribbons;
#   - inside a reflection probe the ambient light is the probe's, not the sky's;
#   - brows, lashes and the other face grooms go through the pass too, cover what their ribbons covered and
#     follow the face (a blink), and rendering/hair/strand_face_hair turns them back into ribbons.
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
	# The face grooms are checked on their own (check_face()); until then they stay ribbons.
	var face: Array[Node] = []
	var strands: Array[Node] = []
	for node in character.find_children("*_strand_pass", "MetaHumanStrandHair", true, false):
		if node.face_hair:
			face.append(node)
			node.visible = false
		else:
			strands.append(node)
	check(strands.size() == 1, "the imported scene has a strand pass node for the scalp (%d)" % strands.size())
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
	await check_area_light(hair, center, solid, grey)
	await check_probes(camera, center, solid, grey)
	await check_switch(hair, camera, center, ribbon_nodes, grey)
	await check_quality(hair, camera, center, ribbon_nodes, grey)
	await check_sun_shadow(hair, camera, center, ribbon_nodes)
	await check_face(character, hair, face, camera, grey)
	await check_crowd(camera, center, grey)
	finish()

# rendering/hair/strand_quality: the reduced tier (half resolution, two slices) covers what the full one does
# and keeps behind an opaque edge in front of the head; the ribbons tier draws ribbons.
# The sun's shadow of the hair on a wall behind the head: from the strands, or from the casters.
func check_sun_shadow(hair: MetaHumanStrandHair, camera: Camera3D, center: Vector3, ribbon_nodes: Array[Node]) -> void:
	darkness()
	var sun: DirectionalLight3D = viewport.find_children("*", "DirectionalLight3D", false, false)[0]
	sun.visible = true
	sun.shadow_enabled = true
	sun.directional_shadow_max_distance = 3.0
	sun.rotation_degrees = Vector3(-30, 40, 0)
	environment.ambient_light_source = Environment.AMBIENT_SOURCE_COLOR
	environment.ambient_light_color = Color(0.3, 0.3, 0.3)
	camera.fov = 40
	camera.cull_mask = 0xFFFFF
	camera.look_at_from_position(center + Vector3(0, 0, 1.0), center)
	var wall := MeshInstance3D.new()
	var quad := QuadMesh.new()
	quad.size = Vector2(1.2, 1.2)
	var material := StandardMaterial3D.new()
	material.albedo_color = Color(0.8, 0.0, 0.0)
	quad.material = material
	wall.mesh = quad
	viewport.add_child(wall)
	wall.global_position = center + Vector3(0, 0, -0.25)
	var background := Color(0, 0, 1)
	sun.shadow_enabled = false
	var lit := await shot(background)
	lit.save_png("res://strand_shots/sun_lit.png")
	# Strands also cover parts of wall pixels beside the head: those without width are compared without them.
	var width: float = hair.strand_data.width_scale
	hair.strand_data.width_scale = 0.0
	var lit_thin := await shot(background)
	hair.strand_data.width_scale = width
	sun.shadow_enabled = true
	var on_wall := PackedInt32Array()
	for y in lit.get_height():
		for x in lit.get_width():
			var c := lit.get_pixel(x, y)
			if c.r > 0.5 and c.g < 0.2 and c.b < 0.2:
				on_wall.append(y * lit.get_width() + x)
	# How much of the wall is shaded, in brightness times pixels.
	var shade := func(base: Image, image: Image) -> float:
		return (brightness(base, on_wall) - brightness(image, on_wall)) * on_wall.size()
	var amounts := {}
	for strands in [false, true]:
		ProjectSettings.set_setting("rendering/hair/strand_shadows", strands)
		var image := await shot(background)
		image.save_png("res://strand_shots/sun_%s.png" % ("strands" if strands else "casters"))
		amounts[strands] = shade.call(lit, image)
		# Strands without width cast nothing; the casters do not care.
		hair.strand_data.width_scale = 0.0
		var thin := await shot(background)
		thin.save_png("res://strand_shots/sun_thin_%s.png" % ("strands" if strands else "casters"))
		amounts["thin " + str(strands)] = shade.call(lit_thin, thin)
		hair.strand_data.width_scale = width
	# With neither casting, what is left is the head's and the body's own shadow.
	var none: float = amounts["thin true"]
	var by_casters: float = amounts[false] - none
	var by_strands: float = amounts[true] - none
	print("strand_check: shade on the wall %s; the hair's: casters %.1f, strands %.1f" % [amounts, by_casters, by_strands])
	check(by_casters > 200.0 and by_strands > 0.4 * by_casters and by_strands < 1.6 * by_casters, "the strands shade the wall under the sun about as the casters did (%.2f times)" % (by_strands / maxf(by_casters, 0.001)))
	check(amounts["thin false"] - none > 0.8 * by_casters and amounts["thin false"] - none < 1.2 * by_casters, "strands of no width leave the casters' shadow only with rendering/hair/strand_shadows off (%.0f against %.0f)" % [amounts["thin false"], none])
	ProjectSettings.set_setting("rendering/hair/strand_shadows", true)
	wall.queue_free()
	sun.shadow_enabled = false
	sun.directional_shadow_max_distance = 100.0
	await process_frame


func check_quality(hair: MetaHumanStrandHair, camera: Camera3D, center: Vector3, ribbon_nodes: Array[Node], grey: Color) -> void:
	darkness()
	var sun: DirectionalLight3D = viewport.find_children("*", "DirectionalLight3D", false, false)[0]
	sun.visible = true
	sun.shadow_enabled = false
	sun.rotation_degrees = Vector3(-30, 30, 0)
	environment.ambient_light_source = Environment.AMBIENT_SOURCE_COLOR
	environment.ambient_light_color = Color(0.5, 0.5, 0.5)
	camera.fov = 30
	camera.cull_mask = 0xFFFFF
	camera.look_at_from_position(center + Vector3(0.45, 0.05, 0.85), center + Vector3(0, -0.02, 0))
	hair.visible = false
	await process_frame
	await process_frame
	var shown := {}
	for node in ribbon_nodes:
		shown[node] = node.visible
		node.visible = false
	var bald := await shot(grey)
	# An opaque wall in front of the right half of the picture, nearer than the head.
	var wall := MeshInstance3D.new()
	var quad := QuadMesh.new()
	quad.size = Vector2(0.4, 0.8)
	var material := StandardMaterial3D.new()
	material.shading_mode = BaseMaterial3D.SHADING_MODE_UNSHADED
	material.albedo_color = Color(0, 0.6, 0)
	quad.material = material
	wall.mesh = quad
	viewport.add_child(wall)
	var towards := camera.global_position - center
	wall.global_transform = Transform3D(camera.global_basis, center + towards * 0.5 + camera.global_basis.x * 0.2)
	var walled_bald := await shot(grey)
	wall.visible = false
	for node in ribbon_nodes:
		node.visible = shown[node]
	hair.visible = true
	var full := await shot(grey)
	ProjectSettings.set_setting("rendering/hair/strand_quality", 1)
	var reduced := await shot(grey)
	check(hair.is_strand_pass_active(), "the reduced tier draws strands")
	reduced.save_png("res://strand_shots/reduced.png")
	full.save_png("res://strand_shots/full.png")
	var full_mask := mask(full, bald)
	var reduced_mask := mask(reduced, bald)
	var near_reduced := grown(reduced_mask, 3)
	var near_full := grown(full_mask, 3)
	var full_count := 0
	var reduced_count := 0
	var covered := 0
	var within := 0
	var differ := 0
	for i in full_mask.size():
		full_count += full_mask[i]
		reduced_count += reduced_mask[i]
		covered += full_mask[i] & near_reduced[i]
		within += reduced_mask[i] & near_full[i]
		differ += full_mask[i] ^ reduced_mask[i]
	check(covered > full_count * 0.95 and within > reduced_count * 0.95 and differ > 0, "the reduced tier covers what the full one does, more coarsely (%d and %d pixels of %d and %d; %d differ)" % [covered, within, full_count, reduced_count, differ])
	wall.visible = true
	var walled := await shot(grey)
	walled.save_png("res://strand_shots/reduced_walled.png")
	# Where the wall is, it is all that shows.
	var over_wall := 0
	var wall_pixels := 0
	var data := walled.get_data().to_float32_array()
	var empty := walled_bald.get_data().to_float32_array()
	for i in SIZE.x * SIZE.y:
		if empty[i * 3 + 1] > 0.25 and empty[i * 3] < 0.05 and empty[i * 3 + 2] < 0.05:
			wall_pixels += 1
			if absf(data[i * 3 + 1] - empty[i * 3 + 1]) > HAIR or data[i * 3] > 0.05:
				over_wall += 1
	check(wall_pixels > 5000 and over_wall == 0, "the reduced tier's hair stays behind the wall in front of the head (%d of %d wall pixels touched)" % [over_wall, wall_pixels])
	wall.queue_free()
	ProjectSettings.set_setting("rendering/hair/strand_quality", 0)
	await shot(grey)
	check(not hair.is_strand_pass_active(), "the ribbons tier draws ribbons")
	ProjectSettings.set_setting("rendering/hair/strand_quality", 2)
	await shot(grey)
	check(hair.is_strand_pass_active(), "and the full tier strands again")

# Where p_image's pixels unlike p_base are, on average.
func centroid(p_mask: PackedByteArray) -> Vector2:
	var sum := Vector2()
	var count := 0
	for i in p_mask.size():
		if p_mask[i]:
			sum += Vector2(i % SIZE.x, i / SIZE.x)
			count += 1
	return sum / maxf(count, 1)

# The face grooms (p_face): their ribbons against their strands, open eyed and in a blink.
# Twelve heads hold more guide rows than a texture may have (8192): all the hair must still be drawn.
func check_crowd(camera: Camera3D, center: Vector3, grey: Color) -> void:
	darkness()
	environment.ambient_light_source = Environment.AMBIENT_SOURCE_COLOR
	environment.ambient_light_color = Color(0.8, 0.8, 0.8)
	camera.fov = 30
	camera.look_at_from_position(center + Vector3(0, 0, 0.9), center)
	var alone := await shot(grey)
	var dark := PackedInt32Array()
	for y in alone.get_height():
		for x in alone.get_width():
			if alone.get_pixel(x, y).get_luminance() < 0.05:
				dark.append(y * alone.get_width() + x)
	var others: Array[Node3D] = []
	for i in 11:
		var other: Node3D = (load("res://MH/head.dna") as PackedScene).instantiate()
		viewport.add_child(other)
		other.position = Vector3(-1.0 + 0.4 * (i % 6), 0, -1.5 - 1.0 * (i / 6))
		others.append(other)
	for i in 30:
		await process_frame
	var crowd := await shot(grey)
	crowd.save_png("res://strand_shots/crowd.png")
	var kept := 0
	for i in dark:
		kept += int(crowd.get_pixel(i % crowd.get_width(), i / crowd.get_width()).get_luminance() < 0.1)
	check(dark.size() > 2000 and kept > 0.95 * dark.size(), "with eleven more heads behind, the near head keeps its hair (%d of %d dark pixels)" % [kept, dark.size()])
	for other in others:
		other.queue_free()
	await process_frame

# The widest strand is at least the groom asset's Hair Width, which an export's manifest carries in centimetres.
func check_hair_width(groom: String, data: MetaHumanStrandData) -> void:
	var manifest: Variant = JSON.parse_string(FileAccess.get_file_as_string("res://MH/CharacterAssemblyManifest.json"))
	if not manifest is Dictionary:
		return
	for component: Dictionary in manifest.get("components", []):
		var asked: float = component.get("groom", {}).get("width", 0.0) * 0.01
		if component.get("name", "") != groom or asked <= 0.0:
			continue
		var points := data.points
		var widest := 0.0
		for i in points.size() / 4:
			widest = maxf(widest, points[i * 4 + 3])
		check(widest > asked * 0.99, "%s's widest strand is the groom's Hair Width (%.0f um of %.0f)" % [groom, widest * 1e6, asked * 1e6])

func check_face(character: Node3D, scalp: MetaHumanStrandHair, p_face: Array[Node], camera: Camera3D, grey: Color) -> void:
	darkness()
	var sun: DirectionalLight3D = viewport.find_children("*", "DirectionalLight3D", false, false)[0]
	sun.visible = true
	sun.shadow_enabled = false
	environment.ambient_light_source = Environment.AMBIENT_SOURCE_COLOR
	environment.ambient_light_color = Color(0.5, 0.5, 0.5)
	var names: Array[String] = []
	var lashes: MetaHumanStrandHair = null
	var ribbon_meshes: Array[Node] = []
	for node: MetaHumanStrandHair in p_face:
		names.append(String(node.name))
		if "lash" in String(node.name).to_lower():
			lashes = node
		for path in node.fallback_meshes:
			ribbon_meshes.append(node.get_node(path))
		var data := node.strand_data
		check(data.skin_roots.size() > 0 and data.guide_bindings.size() == data.get_strand_count(), "%s is skinned by the face's bones (%d strands, %d clusters)" % [node.name, data.get_strand_count(), data.skin_roots.size()])
		check_hair_width(String(node.name).trim_suffix("_strand_pass"), data)
	check(p_face.size() >= 2 and lashes != null, "brows and lashes go through the pass (%s)" % ", ".join(names))
	if lashes == null:
		return
	# The scalp hair out of the way.
	var scalp_meshes: Array[Node] = []
	for path in scalp.fallback_meshes:
		scalp_meshes.append(scalp.get_node(path))
	scalp.visible = false
	var scalp_shown := {}
	for node in scalp_meshes:
		scalp_shown[node] = node.visible
		node.visible = false
	var center: Vector3 = lashes.get_strand_transform() * lashes.strand_data.get_aabb().get_center()
	sun.look_at_from_position(center + Vector3(0.2, 0.3, 1.0), center)
	camera.fov = 14
	camera.cull_mask = 0xFFFFF
	camera.look_at_from_position(center + Vector3(0, 0, 0.7), center)
	var rig: MetaHumanRig = character.find_child("MetaHumanRig", true, false)

	var masks := {}
	for pose in ["open", "blink"]:
		rig.set_control("CTRL_expressions.eyeBlinkL", 1.0 if pose == "blink" else 0.0)
		rig.set_control("CTRL_expressions.eyeBlinkR", 1.0 if pose == "blink" else 0.0)
		for node in p_face:
			node.visible = false
		# The pass puts the ribbons back at the next frame.
		await process_frame
		await process_frame
		var shown := {}
		for node in ribbon_meshes:
			shown[node] = node.visible
			node.visible = false
		var bald := await shot(grey)
		for node in ribbon_meshes:
			node.visible = shown[node]
		var ribbons := await shot(grey)
		for node in p_face:
			node.visible = true
		var strands := await shot(grey)
		check(lashes.is_strand_pass_active(), "%s: the lashes are drawn by the pass" % pose)
		ribbons.save_png("res://strand_shots/face_%s_ribbons.png" % pose)
		strands.save_png("res://strand_shots/face_%s_strands.png" % pose)
		var ribbon_mask := mask(ribbons, bald)
		var strand_mask := mask(strands, bald)
		var near_ribbons := grown(ribbon_mask, 2)
		var on := 0
		var count := 0
		var ribbon_count := 0
		for i in strand_mask.size():
			count += strand_mask[i]
			ribbon_count += ribbon_mask[i]
			on += strand_mask[i] & near_ribbons[i]
		check(count > ribbon_count / 5 and on > count * 0.85, "%s: the face strands are where the ribbons were (%d of %d pixels, %d ribbon pixels)" % [pose, on, count, ribbon_count])
		masks[pose] = [ribbon_mask, strand_mask]
		if pose == "open":
			await check_lid_layers(camera, center, p_face, strand_mask)
	# The lids come down, and the lashes with them: as far for the strands as for the ribbons.
	var ribbon_shift := centroid(masks["blink"][0]) - centroid(masks["open"][0])
	var strand_shift := centroid(masks["blink"][1]) - centroid(masks["open"][1])
	check(ribbon_shift.length() > 2.0 and strand_shift.distance_to(ribbon_shift) < ribbon_shift.length() * 0.5, "a blink moves the strands as it moves the ribbons (%s against %s pixels)" % [strand_shift, ribbon_shift])
	rig.set_control("CTRL_expressions.eyeBlinkL", 0.0)
	rig.set_control("CTRL_expressions.eyeBlinkR", 0.0)

	ProjectSettings.set_setting("rendering/hair/strand_face_hair", false)
	await shot(grey)
	check(not lashes.is_strand_pass_active(), "with rendering/hair/strand_face_hair off the lashes are ribbons")
	ProjectSettings.set_setting("rendering/hair/strand_face_hair", true)
	await shot(grey)
	check(lashes.is_strand_pass_active(), "and back")

	# Everything together, for the eye.
	scalp.visible = true
	for node in scalp_meshes:
		node.visible = scalp_shown[node]
	camera.fov = 30
	camera.look_at_from_position(center + Vector3(0.25, 0.0, 0.85), center)
	(await shot(grey)).save_png("res://strand_shots/face_all_strands.png")
	for node in p_face:
		node.visible = false
	scalp.visible = false
	(await shot(grey)).save_png("res://strand_shots/face_all_ribbons.png")
	scalp.visible = true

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

# Transparent layers lie between the lashes and what they sit on (the eye's lid shadow and tear line), and are drawn
# after the hair: one in front of the surface must cover the lashes too. With the lashes' own depth written it failed
# behind them, and the unshaded eye showed through as bright specks. A green one stands a little behind the lashes.
func check_lid_layers(camera: Camera3D, center: Vector3, p_face: Array[Node], strand_mask: PackedByteArray) -> void:
	var from := camera.global_position
	# Wide enough that most of their pixels are more than half covered, which is where the pass writes depth.
	var widths := {}
	for node: MetaHumanStrandHair in p_face:
		widths[node] = node.strand_data.width_scale
		node.strand_data.width_scale = widths[node] * 12.0
	var quad := green_quad(center + (center - from).normalized() * 0.004, from, 0.2, 1.0)
	var strands := await shot(Color.BLACK)
	for node in p_face:
		node.visible = false
	var bald := await shot(Color.BLACK)
	for node in p_face:
		node.visible = true
	quad.queue_free()
	for node: MetaHumanStrandHair in p_face:
		node.strand_data.width_scale = widths[node]
	strands.save_png("res://strand_shots/lid_layers.png")
	var a := strands.get_data().to_float32_array()
	var b := bald.get_data().to_float32_array()
	var over := 0
	var missed := 0
	for i in strand_mask.size():
		if strand_mask[i] and b[i * 3 + 1] > 0.8 and b[i * 3] < 0.1:
			over += 1
			if a[i * 3 + 1] < b[i * 3 + 1] - 0.1:
				missed += 1
	check(over > 100 and missed < over / 50, "a transparent layer behind the lashes covers them too (%d of %d pixels not covered)" % [missed, over])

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

func brightness(p_image: Image, p_pixels: PackedInt32Array) -> float:
	return (mean(p_image, p_pixels, 0) + mean(p_image, p_pixels, 1) + mean(p_image, p_pixels, 2)) / 3.0

# Nothing lights the scene: no lights, fog or ambient light.
func darkness() -> void:
	for light in viewport.find_children("*", "Light3D", false, false):
		light.visible = false
	environment.fog_enabled = false
	environment.volumetric_fog_enabled = false
	environment.ambient_light_source = Environment.AMBIENT_SOURCE_COLOR
	environment.ambient_light_color = Color.BLACK

func check_area_light(hair: MetaHumanStrandHair, center: Vector3, solid: PackedInt32Array, grey: Color) -> void:
	darkness()
	var light := AreaLight3D.new()
	light.area_size = Vector2(0.6, 0.6)
	light.area_range = 4.0
	light.light_energy = 4.0
	viewport.add_child(light)
	light.look_at_from_position(center + Vector3(0.4, 0.5, 0.7), center)
	# For comparison: the same picture lit by a directional light from the same side.
	var sun: DirectionalLight3D = viewport.find_children("*", "DirectionalLight3D", false, false)[0]
	sun.look_at_from_position(center + Vector3(0.4, 0.5, 0.7), center)
	sun.shadow_enabled = false
	sun.visible = true
	light.visible = false
	var sun_strands := await shot(grey)
	hair.visible = false
	var sun_ribbons := await shot(grey)
	hair.visible = true
	print("strand_check: under a directional light the strands are %.2f times the ribbons" % [brightness(sun_strands, solid) / maxf(brightness(sun_ribbons, solid), 1e-5)])
	sun.visible = false
	light.visible = true
	for shadowed in [false, true]:
		light.shadow_enabled = shadowed
		var strand_image := await shot(grey)
		hair.visible = false
		var ribbon_image := await shot(grey)
		hair.visible = true
		var name := "area_shadowed" if shadowed else "area"
		strand_image.save_png("res://strand_shots/%s_strands.png" % name)
		ribbon_image.save_png("res://strand_shots/%s_ribbons.png" % name)
		var strand_light := brightness(strand_image, solid)
		var ribbon_light := brightness(ribbon_image, solid)
		var ratio := strand_light / maxf(ribbon_light, 1e-5)
		check(ribbon_light > 0.01 and ratio > 0.5 and ratio < 3.0, "an%s area light lights the strands about as it does the ribbons (%.4f against %.4f, %.2f times)" % [" (shadowed)" if shadowed else "", strand_light, ribbon_light, ratio])
	# A small area light is a point light: an omni light of the same energy in its place lights the same.
	light.shadow_enabled = false
	light.area_size = Vector2(0.02, 0.02)
	var small := brightness(await shot(grey), solid)
	var omni := OmniLight3D.new()
	omni.omni_range = light.area_range
	omni.omni_attenuation = light.area_attenuation
	omni.light_energy = light.light_energy
	viewport.add_child(omni)
	omni.global_position = light.global_position
	light.visible = false
	var from_omni := brightness(await shot(grey), solid)
	omni.queue_free()
	light.visible = true
	light.area_size = Vector2(0.6, 0.6)
	light.shadow_enabled = true
	var equal := small / maxf(from_omni, 1e-5)
	check(from_omni > 0.01 and equal > 0.85 and equal < 1.15, "a small area light lights the strands as an omni light does (%.4f against %.4f, %.2f times)" % [small, from_omni, equal])
	# The same for the ribbons, whose light() takes the area light's vector: from the front, and from behind the
	# head, where a light clipped by the ribbons' normals would give nothing.
	hair.visible = false
	for from in [Vector3(0.4, 0.5, 0.7), Vector3(-0.3, 0.6, -0.7)]:
		var side := "front" if from.z > 0.0 else "back"
		light.look_at_from_position(center + from, center)
		light.area_size = Vector2(0.02, 0.02)
		light.visible = true
		var area_image := await shot(grey)
		var lamp := OmniLight3D.new()
		lamp.omni_range = light.area_range
		lamp.omni_attenuation = light.area_attenuation
		lamp.light_energy = light.light_energy
		viewport.add_child(lamp)
		lamp.global_position = light.global_position
		light.visible = false
		var lamp_image := await shot(grey)
		lamp.visible = false
		var unlit := brightness(await shot(grey), solid)
		lamp.queue_free()
		area_image.save_png("res://strand_shots/ribbons_small_area_%s.png" % side)
		lamp_image.save_png("res://strand_shots/ribbons_omni_%s.png" % side)
		var by_area := brightness(area_image, solid) - unlit
		var by_lamp := brightness(lamp_image, solid) - unlit
		var share := by_area / maxf(by_lamp, 1e-5)
		check(by_lamp > 0.001 and share > 0.85 and share < 1.15, "a small area light in %s lights the ribbons as an omni light does (%.4f against %.4f, %.2f times)" % [side, by_area, by_lamp, share])
	light.look_at_from_position(center + Vector3(0.4, 0.5, 0.7), center)
	hair.visible = true
	light.visible = true
	light.area_size = Vector2(0.6, 0.6)
	light.shadow_enabled = true
	# A caster between it and the head, as for the other lights.
	var lit := await shot(grey)
	var caster := MeshInstance3D.new()
	var box := BoxMesh.new()
	box.size = Vector3(1.2, 0.02, 1.2)
	# An area light's shadow map is a paraboloid: large triangles would bend away from their place in it.
	box.subdivide_width = 32
	box.subdivide_depth = 32
	caster.mesh = box
	caster.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_SHADOWS_ONLY
	viewport.add_child(caster)
	caster.look_at_from_position(center + Vector3(0.4, 0.5, 0.7).normalized() * 0.4, center)
	caster.rotate_object_local(Vector3.RIGHT, PI / 2)
	var shaded := await shot(grey)
	caster.queue_free()
	shaded.save_png("res://strand_shots/area_shaded.png")
	check(brightness(shaded, solid) < brightness(lit, solid) * 0.6, "a caster in front of the area light darkens the hair (%.4f to %.4f)" % [brightness(lit, solid), brightness(shaded, solid)])
	light.queue_free()

func check_probes(camera: Camera3D, center: Vector3, solid: PackedInt32Array, grey: Color) -> void:
	darkness()
	# A green sky outdoors.
	environment.ambient_light_source = Environment.AMBIENT_SOURCE_SKY
	environment.ambient_light_sky_contribution = 1.0
	var probe := ReflectionProbe.new()
	probe.size = Vector3(4, 4, 4)
	probe.blend_distance = 0.0
	probe.interior = true
	probe.ambient_mode = ReflectionProbe.AMBIENT_COLOR
	probe.ambient_color = Color(1, 0, 0)
	viewport.add_child(probe)
	for mode in [ReflectionProbe.AMBIENT_COLOR, ReflectionProbe.AMBIENT_ENVIRONMENT]:
		var room: MeshInstance3D = null
		if mode == ReflectionProbe.AMBIENT_ENVIRONMENT:
			# Red walls that the probe captures and the camera does not see.
			room = MeshInstance3D.new()
			var walls := BoxMesh.new()
			walls.size = Vector3(3, 3, 3)
			var material := StandardMaterial3D.new()
			material.shading_mode = BaseMaterial3D.SHADING_MODE_UNSHADED
			material.cull_mode = BaseMaterial3D.CULL_DISABLED
			material.albedo_color = Color(1, 0, 0)
			walls.material = material
			room.mesh = walls
			room.layers = 2
			viewport.add_child(room)
			room.global_position = center
			camera.cull_mask = 0xFFFFF & ~2
		probe.ambient_mode = mode
		var images: Array[Image] = []
		for inside in [false, true]:
			# Outside: the head is beside the probe's box.
			probe.global_position = center + (Vector3.ZERO if inside else Vector3(10, 0, 0))
			if room:
				room.global_position = probe.global_position
			# Six faces, then the roughness mipmaps.
			for i in 30:
				await process_frame
			images.push_back(await shot(grey))
		var name := "color" if mode == ReflectionProbe.AMBIENT_COLOR else "captured"
		images[0].save_png("res://strand_shots/probe_%s_outside.png" % name)
		images[1].save_png("res://strand_shots/probe_%s_inside.png" % name)
		var outside := mean(images[0], solid, 0) - mean(images[0], solid, 1)
		var within := mean(images[1], solid, 0) - mean(images[1], solid, 1)
		check(outside < -0.005 and within > 0.005, "hair in a probe (%s ambient) takes its red light, outside it the green sky's (red over green %.4f inside, %.4f outside)" % [name, within, outside])
		if room:
			room.queue_free()
	probe.queue_free()

# Until the switch has chosen and its fade is over: by frames, as slow ones move the fade less than their time.
func settle(hair: MetaHumanStrandHair) -> void:
	for i in 3:
		await process_frame
	for i in 300:
		if hair.get_strand_fade() == 0.0 or hair.get_strand_fade() == 1.0:
			break
		await process_frame
	await process_frame

# Ribbons as the scene has them: drawn, and casting what they did.
func ribbons_restored(nodes: Array[Node], casts: Array) -> bool:
	for i in nodes.size():
		if not nodes[i].visible or nodes[i].cast_shadow != casts[i]:
			return false
	return true

# The share of p_pixels that show the background: what the hair does not cover.
func uncovered(p_image: Image, p_base: Image, p_pixels: PackedInt32Array) -> float:
	var shown := mask(p_image, p_base)
	var count := 0
	for i in p_pixels:
		count += 1 - shown[i]
	return float(count) / maxf(p_pixels.size(), 1)

# The difference between two pictures over p_pixels, averaged.
func difference(a: Image, b: Image, p_pixels: PackedInt32Array) -> float:
	var x := a.get_data().to_float32_array()
	var y := b.get_data().to_float32_array()
	var sum := 0.0
	for i in p_pixels:
		sum += absf(x[i * 3 + 1] - y[i * 3 + 1])
	return sum / maxf(p_pixels.size(), 1)

# Strands up close and ribbons far off, or the other way round, or never: rendering/hair/strand_switch.
func check_switch(hair: MetaHumanStrandHair, camera: Camera3D, center: Vector3, nodes: Array[Node], grey: Color) -> void:
	var near := camera.transform
	var far := near
	far.origin = center + (near.origin - center) * 4.0
	var casts := []
	hair.visible = false
	await process_frame
	await process_frame
	for node in nodes:
		casts.append(node.cast_shadow)
	check(ribbons_restored(nodes, casts), "a hidden strand node leaves the ribbons alone")
	hair.visible = true
	# Between the head's size at the near and at the far camera.
	ProjectSettings.set_setting("rendering/hair/strand_switch_screen_size", 0.2)
	for mode in 3:
		ProjectSettings.set_setting("rendering/hair/strand_switch", mode)
		var got := []
		for at in [near, far, near]:
			camera.transform = at
			await settle(hair)
			got.append(hair.is_strand_pass_active())
			if not hair.is_strand_pass_active() and not ribbons_restored(nodes, casts):
				got.append("ribbons not restored")
		var want: Array = [[true, true, true], [true, false, true], [false, true, false]][mode]
		check(got == want, "switch mode %d draws strands near, far and near again as %s (got %s)" % [mode, want, got])

	# The change itself, from strands to ribbons, held at steps of the fade.
	ProjectSettings.set_setting("rendering/hair/strand_switch", 1)
	camera.transform = near
	await settle(hair)
	Engine.time_scale = 0.0
	camera.transform = far
	# The pass puts the ribbons back as they were when its node is hidden: take them away after that.
	hair.visible = false
	await process_frame
	await process_frame
	for node in nodes:
		node.visible = false
	var bald := await shot(grey)
	for node in nodes:
		node.visible = true
	hair.visible = true
	# A node shown again starts at its choice: at the near camera, strands, then moved away with the fade held.
	camera.transform = near
	await process_frame
	await process_frame
	camera.transform = far
	var steps: Array[Image] = [await shot(grey)]
	var fades := [hair.get_strand_fade()]
	for level in [0.85, 0.7, 0.55, 0.45, 0.3, 0.15, 0.0]:
		for i in 600:
			if hair.get_strand_fade() <= level:
				break
			Engine.time_scale = 0.02
			await process_frame
			Engine.time_scale = 0.0
		steps.append(await shot(grey))
		fades.append(hair.get_strand_fade())
	Engine.time_scale = 1.0
	var covered_by := mask(steps[0], bald)
	var both := mask(steps[-1], bald)
	var hair_pixels := PackedInt32Array()
	for i in covered_by.size():
		if covered_by[i] and both[i]:
			hair_pixels.append(i)
	var total := 0.0
	var largest := 0.0
	var holes := []
	for i in steps.size():
		steps[i].save_png("res://strand_shots/switch_%d.png" % i)
		holes.append(uncovered(steps[i], bald, hair_pixels))
		if i:
			var step := difference(steps[i - 1], steps[i], hair_pixels)
			total += step
			largest = maxf(largest, step)
	print("strand_check: switch fades %s, uncovered %s" % [fades, holes])
	check(fades[0] == 1.0 and fades[-1] == 0.0 and largest < 0.4 * total, "the change to ribbons is spread over the fade (largest step %.4f of %.4f in all)" % [largest, total])
	check(holes.max() < maxf(holes[0], holes[-1]) + 0.05, "the head does not show through while it changes (%.3f at most; %.3f with strands, %.3f with ribbons)" % [holes.max(), holes[0], holes[-1]])

	# A second view of the same world, close up: it decides, as the largest head on any screen does.
	camera.transform = far
	await settle(hair)
	var second := SubViewport.new()
	second.size = SIZE
	second.world_3d = viewport.find_world_3d()
	second.render_target_update_mode = SubViewport.UPDATE_ALWAYS
	root.add_child(second)
	var close := Camera3D.new()
	close.fov = camera.fov
	close.near = 0.05
	second.add_child(close)
	close.transform = near
	close.make_current()
	await settle(hair)
	var both_active := hair.is_strand_pass_active()
	var drawn := second.get_texture().get_image()
	drawn.convert(Image.FORMAT_RGBF)
	drawn.save_png("res://strand_shots/switch_second.png")
	var main_drawn := await shot(grey)
	second.render_target_update_mode = SubViewport.UPDATE_DISABLED
	await settle(hair)
	check(both_active and not hair.is_strand_pass_active(), "a second view close to the head keeps the strands, and no longer once it stops drawing (%s, %s)" % [both_active, hair.is_strand_pass_active()])
	check(uncovered(main_drawn, bald, hair_pixels) < holes[-1] + 0.1, "the far view has the hair too while the close one decides (%.3f uncovered)" % uncovered(main_drawn, bald, hair_pixels))
	second.queue_free()

	# Strands off: the ribbons as the scene has them, near and far.
	ProjectSettings.set_setting("rendering/hair/strand_pass", false)
	var off := []
	for at in [near, far]:
		camera.transform = at
		await settle(hair)
		off.append(not hair.is_strand_pass_active() and ribbons_restored(nodes, casts))
	check(off == [true, true], "with strand hair off the ribbons are untouched at any distance (%s)" % [off])
	ProjectSettings.set_setting("rendering/hair/strand_pass", true)
	camera.transform = near
	await settle(hair)

func finish() -> void:
	print("DONE failures=%d" % failures)
	quit(1 if failures else 0)
