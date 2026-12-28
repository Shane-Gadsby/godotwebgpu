# White furnace test (task 1101): spheres under a uniform white sky of radiance 0.5. A surface that neither loses nor
# invents energy reads exactly 0.5 everywhere, printed as 1.000. Only the sky lights the scene.
#
# Read at three places of each sphere: the centre, a ring near the rim, and the whole disc.
#
# With rendering/shading/diffuse_energy_preservation on, every white row is 1.000 +/- 0.01, and every grey row is
# black + albedo * (1 - black) +/- 1%, where black is the row of the same kind with no diffuse (its specular alone).
# With it off, the uncoated dielectric rows must read above 1.02 somewhere, so that the test can fail.
#
# The eon_ rows use DIFFUSE_OREN_NAYAR (task 1110). White must read 1.000 as above. Grey is judged at the centre against
# the model's own directional albedo (Portsmouth, Kutz and Hill, JCGT 2025, equations 12 and 20), which a renderer
# that ignored the mode would miss by about 0.04. A last picture, lit only from the camera, checks that a rough sphere's
# rim is brighter against its centre with the model than with Lambert.
#
# Prints RESULT lines, one PASS or FAIL per row and "DONE failures=N". After "--", a folder gets a picture.
extends Node3D

const COLUMNS := 11
const RADIUS := 0.3
const SPACING := 0.7
const GREY := 0.5
# BaseMaterial3D.DIFFUSE_OREN_NAYAR, by number so that an editor without it runs and fails rather than not parse.
const EON := 4
const TOLERANCE := 0.01
const MEASURES := ["centre", "rim", "mean"]

# Name, metallic, albedo, clear coat, what the row is judged as and the diffuse mode (Burley unless given).
var rows := [
	["metal_white", 1.0, Color(1, 1, 1), false, "white"],
	["metal_white_coat", 1.0, Color(1, 1, 1), true, "white"],
	["gold", 1.0, Color(1.0, 0.71, 0.29), false, "white"],
	["gold_coat", 1.0, Color(1.0, 0.71, 0.29), true, "white"],
	["white", 0.0, Color(1, 1, 1), false, "white"],
	["white_coat", 0.0, Color(1, 1, 1), true, "white"],
	["grey", 0.0, Color(GREY, GREY, GREY), false, "grey"],
	["grey_coat", 0.0, Color(GREY, GREY, GREY), true, "grey"],
	["black", 0.0, Color(0, 0, 0), false, "black"],
	["black_coat", 0.0, Color(0, 0, 0), true, "black"],
	["eon_white", 0.0, Color(1, 1, 1), false, "white", EON],
	["eon_white_coat", 0.0, Color(1, 1, 1), true, "white", EON],
	["eon_grey", 0.0, Color(GREY, GREY, GREY), false, "eon_grey", EON],
	["eon_grey_coat", 0.0, Color(GREY, GREY, GREY), true, "eon_grey", EON],
]

var camera := Camera3D.new()
# An unshaded sphere of the grey rows' albedo, to the left of the rows.
var swatch_at := Vector3(-(COLUMNS + 1) * 0.5 * SPACING, 0, 0)
var failures := 0


func _ready() -> void:
	var env := Environment.new()
	env.background_mode = Environment.BG_COLOR
	env.background_color = Color(1, 1, 1)
	env.background_energy_multiplier = 0.5
	env.ambient_light_source = Environment.AMBIENT_SOURCE_BG
	env.reflected_light_source = Environment.REFLECTION_SOURCE_BG
	env.tonemap_mode = Environment.TONE_MAPPER_LINEAR
	var world := WorldEnvironment.new()
	world.environment = env
	add_child(world)
	get_viewport().use_hdr_2d = true
	camera.projection = Camera3D.PROJECTION_ORTHOGONAL
	camera.size = rows.size() * 0.8 + 0.1
	camera.position = Vector3(0, 0, 10)
	add_child(camera)
	camera.make_current()
	for r in rows.size():
		for c in COLUMNS:
			add_child(_sphere(r, c))
	var swatch := _sphere(0, 0)
	var unshaded := StandardMaterial3D.new()
	unshaded.shading_mode = BaseMaterial3D.SHADING_MODE_UNSHADED
	unshaded.albedo_color = Color(GREY, GREY, GREY)
	swatch.material_override = unshaded
	swatch.position = swatch_at
	add_child(swatch)
	_run.call_deferred()


func _position(r: int, c: int) -> Vector3:
	return Vector3((c - (COLUMNS - 1) * 0.5) * SPACING, ((rows.size() - 1) * 0.5 - r) * 0.8, 0)


func _sphere(r: int, c: int) -> MeshInstance3D:
	var material := StandardMaterial3D.new()
	material.metallic = rows[r][1]
	material.albedo_color = rows[r][2]
	material.roughness = c / float(COLUMNS - 1)
	if rows[r][3]:
		material.clearcoat_enabled = true
		material.clearcoat = 1.0
		material.clearcoat_roughness = 0.1
	if rows[r].size() > 5:
		material.diffuse_mode = rows[r][5] as BaseMaterial3D.DiffuseMode
	var mesh := SphereMesh.new()
	mesh.radius = RADIUS
	mesh.height = RADIUS * 2.0
	mesh.radial_segments = 96
	mesh.rings = 48
	mesh.material = material
	var instance := MeshInstance3D.new()
	instance.mesh = mesh
	instance.position = _position(r, c)
	return instance


# On the web a readback is empty until it has arrived.
func _grab() -> Image:
	for i in 600:
		await RenderingServer.frame_post_draw
		var image := get_viewport().get_texture().get_image()
		if image != null and not image.is_empty():
			return image
	return null


func _measure(image: Image, at: Vector3, red_only := false) -> Array:
	var per_unit := image.get_height() / camera.size
	var cx := image.get_width() * 0.5 + at.x * per_unit
	var cy := image.get_height() * 0.5 - at.y * per_unit
	var radius := RADIUS * per_unit
	var sums := [0.0, 0.0, 0.0]
	var counts := [0, 0, 0]
	for y in range(int(cy - radius), int(cy + radius) + 1):
		for x in range(int(cx - radius), int(cx + radius) + 1):
			var d := Vector2(x + 0.5 - cx, y + 0.5 - cy).length() / radius
			if d > 0.97:
				continue
			var pixel := image.get_pixel(x, y)
			# Gold's red is 1, so its red channel is a white metal's.
			var value := (pixel.r if red_only else (pixel.r + pixel.g + pixel.b) / 3.0) / 0.5
			sums[2] += value
			counts[2] += 1
			if d < 0.2:
				sums[0] += value
				counts[0] += 1
			elif d > 0.85 and d < 0.95:
				sums[1] += value
				counts[1] += 1
	return [sums[0] / counts[0], sums[1] / counts[1], sums[2] / counts[2]]


func _check(ok: bool, what: String) -> void:
	print(("PASS " if ok else "FAIL ") + what)
	if not ok:
		failures += 1


# EON's directional albedo divided by the albedo, seen almost along the normal as a sphere's centre is.
func _eon_factor(albedo: float, roughness: float) -> float:
	var mu := 0.99
	var c1 := 0.5 - 2.0 / (3.0 * PI)
	var m := 1.0 - mu
	var g := m * (0.0571085289 + m * (0.491881867 + m * (-0.332181442 + m * 0.0714429953)))
	var single := (1.0 + roughness * g) / (1.0 + c1 * roughness)
	var average := (1.0 + (2.0 / 3.0 - 28.0 / (15.0 * PI)) * roughness) / (1.0 + c1 * roughness)
	return single + albedo * average / (1.0 - albedo * (1.0 - average)) * (1.0 - single)


# A rough white sphere lit from the camera alone, rim against centre.
func _limb() -> void:
	for child in get_children():
		if child is MeshInstance3D:
			remove_child(child)
			child.queue_free()
	var env: Environment = get_child(0).environment
	env.ambient_light_source = Environment.AMBIENT_SOURCE_DISABLED
	env.reflected_light_source = Environment.REFLECTION_SOURCE_DISABLED
	env.background_color = Color.BLACK
	var light := DirectionalLight3D.new()
	add_child(light)
	var ratios := []
	for i in 2:
		var sphere := _sphere(0, 0)
		var material := StandardMaterial3D.new()
		material.albedo_color = Color(GREY, GREY, GREY)
		material.metallic_specular = 0.0
		material.diffuse_mode = BaseMaterial3D.DIFFUSE_LAMBERT if i == 0 else EON as BaseMaterial3D.DiffuseMode
		sphere.mesh.material = material
		sphere.position = Vector3(-1.0 + i * 2.0, 0, 0)
		sphere.scale = Vector3.ONE * 2.0
		add_child(sphere)
	camera.size = 4.0
	# On the web a readback may still hold the frame before: wait for one with the black background and the spheres.
	var image: Image
	for i in 600:
		image = await _grab()
		image.convert(Image.FORMAT_RGBAF)
		var u := image.get_height() / camera.size
		if image.get_pixel(2, 2).r < 0.01 and image.get_pixel(int(image.get_width() * 0.5 - u), image.get_height() >> 1).r > 0.01:
			break
	for i in 2:
		var per_unit := image.get_height() / camera.size
		var cx := image.get_width() * 0.5 + (-1.0 + i * 2.0) * per_unit
		var cy := image.get_height() * 0.5
		var centre := image.get_pixel(int(cx), int(cy)).r
		var rim := image.get_pixel(int(cx + RADIUS * 2.0 * 0.9 * per_unit), int(cy)).r
		ratios.append(rim / centre)
	_check(ratios[1] > ratios[0] * 1.5, "a rough sphere lit from the front: rim over centre %.3f with Oren-Nayar, %.3f with Lambert" % [ratios[1], ratios[0]])


func _run() -> void:
	for i in 30:
		await RenderingServer.frame_post_draw
	var preserving: bool = ProjectSettings.get_setting("rendering/shading/diffuse_energy_preservation")
	var image := await _grab()
	if image == null:
		print("FAIL no picture\nDONE failures=1")
		return
	image.convert(Image.FORMAT_RGBAF)
	print("ADAPTER %s, %s, preservation %s, format %d" % [RenderingServer.get_video_adapter_name(), RenderingServer.get_current_rendering_method(), preserving, get_viewport().get_texture().get_image().get_format()])
	# WebGL 2 reads the picture back in 8 bits, too coarse for a grey row to 1%.
	var grey_tolerance := 0.04 if OS.has_feature("web") and RenderingServer.get_current_rendering_method() == "gl_compatibility" else TOLERANCE
	var values := {}
	for r in rows.size():
		var name: String = rows[r][0]
		values[name] = []
		for c in COLUMNS:
			values[name].append(_measure(image, _position(r, c), name.begins_with("gold")))
		for m in 3:
			var line := "RESULT %-17s %-6s " % [name, MEASURES[m]]
			for c in COLUMNS:
				line += "%6.3f" % values[name][c][m]
			print(line)

	# The albedo as this renderer reads it (Compatibility converts from sRGB with an approximation).
	var albedo: float = _measure(image, swatch_at)[0] * 0.5
	print("ALBEDO %.4f" % albedo)
	for row in rows:
		var name: String = row[0]
		var kind: String = row[4]
		if kind == "black":
			continue
		var black := "black_coat" if row[3] else "black"
		var low := INF
		var high := -INF
		for c in COLUMNS:
			for m in 3:
				var expected := 1.0
				if kind == "grey":
					expected = values[black][c][m] + albedo * (1.0 - values[black][c][m])
				var ratio: float = values[name][c][m] / expected
				low = minf(low, ratio)
				high = maxf(high, ratio)
		if kind == "eon_grey":
			low = INF
			high = -INF
			for c in COLUMNS:
				var expected: float = values[black][c][0] + albedo * _eon_factor(albedo, c / float(COLUMNS - 1)) * (1.0 - values[black][c][0])
				low = minf(low, values[name][c][0] / expected)
				high = maxf(high, values[name][c][0] / expected)
		var span := "%s reads %.3f to %.3f of what it should" % [name, low, high]
		# Off, only the uncoated dielectric gains light: a coat's matched interface leaves the base almost no specular.
		if not preserving and row[1] == 0.0 and not row[3]:
			_check(high > 1.02, span + ", above 1.02 with the setting off")
		elif preserving or row[1] == 1.0:
			var tolerance: float = TOLERANCE if kind == "white" else grey_tolerance
			_check(absf(low - 1.0) <= tolerance and absf(high - 1.0) <= tolerance, span)

	var args := OS.get_cmdline_user_args()
	if args.size() > 0:
		get_viewport().use_hdr_2d = false
		await RenderingServer.frame_post_draw
		await RenderingServer.frame_post_draw
		(await _grab()).save_png(args[0].path_join("furnace.png"))
		get_viewport().use_hdr_2d = true
		await RenderingServer.frame_post_draw
	await _limb()
	print("DONE failures=%d" % failures)
	if not OS.has_feature("web"):
		get_tree().quit(failures)
