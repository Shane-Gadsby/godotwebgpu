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
# The sheen_ rows (task 1103) have SHEEN_ROUGHNESS running across a base of roughness 1: a white sheen over white must
# read 1.000, one over black (alone and under a coat) no more than 1.000, and visibly something. A last check lights a
# sheen sphere with a directional light alone and compares pixels with the lobe's formula (the specification of glTF's
# KHR_materials_sheen) at three sheen roughnesses.
#
# The _layer rows (task 1104) are a coat with a thickness: never above 1. Then a tinted coat against Beer-Lambert's
# law, a rough coat over a mirror, and a coat normal map over a flat square.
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
	["sheen_white", 0.0, Color(1, 1, 1), false, "sheen_white", null, Color(1, 1, 1)],
	["sheen_white_coat", 0.0, Color(1, 1, 1), true, "sheen_white", null, Color(1, 1, 1)],
	["sheen_gold", 1.0, Color(1.0, 0.71, 0.29), false, "sheen_white", null, Color(1, 1, 1)],
	["sheen_black", 0.0, Color(0, 0, 0), false, "sheen_black", null, Color(1, 1, 1)],
	["sheen_black_coat", 0.0, Color(0, 0, 0), true, "sheen_black", null, Color(1, 1, 1)],
]

# The same columns for a coat with a thickness, drawn after the rows above (with them the spheres would be too small).
var layer_rows := [
	["metal_layer", 1.0, Color(1, 1, 1), true, "layer"],
	["white_layer", 0.0, Color(1, 1, 1), true, "layer"],
	["eon_white_layer", 0.0, Color(1, 1, 1), true, "layer", EON],
	["sheen_white_layer", 0.0, Color(1, 1, 1), true, "layer", null, Color(1, 1, 1)],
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
	if rows[r][4] == "layer":
		material.set("clearcoat_thickness", 1.0)
	if rows[r].size() > 5 and rows[r][5] != null:
		material.diffuse_mode = rows[r][5] as BaseMaterial3D.DiffuseMode
	if rows[r].size() > 6:
		material.roughness = 1.0
		# By name, so that an editor without sheen runs and fails rather than not parse.
		material.set("sheen_enabled", true)
		material.set("sheen_color", rows[r][6])
		material.set("sheen_roughness", c / float(COLUMNS - 1))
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


func _check_sheen_row(columns: Array, name: String, kind: String, preserving: bool) -> void:
	var low := INF
	var high := -INF
	for c in COLUMNS:
		for m in 3:
			low = minf(low, columns[c][m])
			high = maxf(high, columns[c][m])
	var span := "%s reads %.3f to %.3f" % [name, low, high]
	var tolerance := TOLERANCE if not OS.has_feature("web") or RenderingServer.get_current_rendering_method() != "gl_compatibility" else 0.02
	if kind == "sheen_black":
		# The lobe alone: never more than arrives, and there.
		_check(high <= 1.0 + tolerance and high > 0.2, span + ", at most 1 and more than 0.2 somewhere")
	elif preserving or name == "sheen_gold":
		# Gold's red channel (read for gold rows) is a white metal's.
		_check(absf(low - 1.0) <= tolerance and absf(high - 1.0) <= tolerance, span + " of 1")


func _layer_table(preserving: bool) -> void:
	# The fixtures before left a black background: white again.
	_clear_fixture()
	var env: Environment = get_child(0).environment
	env.ambient_light_source = Environment.AMBIENT_SOURCE_BG
	env.reflected_light_source = Environment.REFLECTION_SOURCE_BG
	env.background_color = Color(1, 1, 1)
	var all := rows
	rows = layer_rows
	camera.size = all.size() * 0.8 + 0.1
	for r in rows.size():
		for c in COLUMNS:
			add_child(_sphere(r, c))
	var image := await _picture()
	for r in rows.size():
		var columns := []
		for c in COLUMNS:
			columns.append(_measure(image, _position(r, c)))
		for m in 3:
			var line := "RESULT %-17s %-6s " % [rows[r][0], MEASURES[m]]
			for c in COLUMNS:
				line += "%6.3f" % columns[c][m]
			print(line)
		_check_layer_row(columns, rows[r][0], rows[r][1], preserving)
	rows = all


# The layered coat loses light inside itself (nothing reflects back down), so these rows are judged by the limit.
func _check_layer_row(columns: Array, name: String, metallic: float, preserving: bool) -> void:
	var low := INF
	var high := -INF
	for c in COLUMNS:
		for m in 3:
			low = minf(low, columns[c][m])
			high = maxf(high, columns[c][m])
	var tolerance := TOLERANCE if not OS.has_feature("web") or RenderingServer.get_current_rendering_method() != "gl_compatibility" else 0.02
	if preserving or metallic == 1.0:
		_check(high <= 1.0 + tolerance and low > 0.75 and low < 0.98, "%s reads %.3f to %.3f: between 0.75 and 1, losing some inside the coat" % [name, low, high])


func _clear_fixture() -> void:
	for child in get_children():
		if child is MeshInstance3D or child is DirectionalLight3D:
			remove_child(child)
			child.queue_free()


func _layer_material(metallic: float, albedo: Color, roughness: float, thickness: float) -> StandardMaterial3D:
	var material := StandardMaterial3D.new()
	material.metallic = metallic
	material.albedo_color = albedo
	material.roughness = roughness
	material.clearcoat_enabled = true
	material.clearcoat = 1.0
	material.clearcoat_roughness = 0.1
	# By name, so that an editor without the layer runs and fails rather than not parse.
	material.set("clearcoat_thickness", thickness)
	return material


func _picture() -> Image:
	var image: Image
	for i in 30:
		image = await _grab()
	image.convert(Image.FORMAT_RGBAF)
	return image


func _linear(value: float) -> float:
	return pow((value + 0.055) / 1.055, 2.4)


# The tint of the coat: under light from all around, green over red of a white base is tint ^ (half the path), and the
# path is longer toward the rim.
func _coat_tint() -> void:
	_clear_fixture()
	var env: Environment = get_child(0).environment
	env.ambient_light_source = Environment.AMBIENT_SOURCE_BG
	env.reflected_light_source = Environment.REFLECTION_SOURCE_DISABLED
	env.background_color = Color(1, 1, 1)
	var sphere := _sphere(0, 0)
	var material := _layer_material(0.0, Color(1, 1, 1), 1.0, 1.0)
	material.set("clearcoat_tint", Color(1.0, 0.735, 0.735))
	sphere.mesh.material = material
	sphere.mesh.radial_segments = 256
	sphere.mesh.rings = 128
	sphere.position = Vector3.ZERO
	sphere.scale = Vector3.ONE * 4.0
	add_child(sphere)
	camera.size = 3.0
	var image := await _picture()
	var tint := _linear(0.735)
	var got := []
	var worst := 0.0
	for x: float in [0.0, 0.7, 0.93]:
		var pixel := image.get_pixel(int(image.get_width() * 0.5 + x * RADIUS * 4.0 * image.get_height() / camera.size), image.get_height() >> 1)
		var mu := sqrt(1.0 - x * x)
		var path := 1.0 / sqrt(1.0 - (1.0 - mu * mu) / 2.25)
		var expected := pow(tint, 0.5 * (path + 1.146))
		var ratio := pixel.g / maxf(pixel.r, 1e-4)
		got.append("%.3f/%.3f" % [ratio, expected])
		worst = maxf(worst, absf(ratio - expected))
	var tolerance := 0.03 if OS.has_feature("web") else 0.015
	_check(worst <= tolerance, "a tinted coat over white, green over red from the centre to the rim: %s" % ", ".join(got))


# A rough coat widens what is under it, and a coat normal map tilts the coat alone. One sun 40 degrees to the right.
func _coat_shape() -> void:
	_clear_fixture()
	var env: Environment = get_child(0).environment
	env.ambient_light_source = Environment.AMBIENT_SOURCE_DISABLED
	env.reflected_light_source = Environment.REFLECTION_SOURCE_DISABLED
	env.background_color = Color.BLACK
	var light := DirectionalLight3D.new()
	light.rotation = Vector3(0, deg_to_rad(40.0), 0)
	add_child(light)
	camera.size = 4.0
	# A mirror metal under a coat: 26 degrees round the sphere, the mirror's highlight (20 degrees) is out of sight
	# without the coat's widening.
	var values := []
	for thickness: float in [0.0, 1.0]:
		var sphere := _sphere(0, 0)
		var material := _layer_material(1.0, Color(1, 1, 1), 0.0, thickness)
		material.clearcoat_roughness = 1.0
		sphere.mesh.material = material
		sphere.mesh.radial_segments = 256
		sphere.mesh.rings = 128
		sphere.position = Vector3.ZERO
		sphere.scale = Vector3.ONE * 4.0
		add_child(sphere)
		var image := await _picture()
		values.append(image.get_pixel(int(image.get_width() * 0.5 + sin(deg_to_rad(28.0)) * RADIUS * 4.0 * image.get_height() / camera.size), image.get_height() >> 1).r)
		remove_child(sphere)
		sphere.queue_free()
	_check(values[1] > values[0] * 2.0 and values[1] > 0.05, "a rough coat over a mirror, 8 degrees off the highlight: %.4f with the layer, %.4f without" % [values[1], values[0]])
	# A flat black square facing the camera: only a coat tilted 20 degrees to the right sends the sun to the eye.
	values = []
	var tilted := Image.create_empty(4, 4, false, Image.FORMAT_RGB8)
	tilted.fill(Color(0.5 + 0.5 * sin(deg_to_rad(20.0)), 0.5, 1.0))
	for mapped in [false, true]:
		var square := MeshInstance3D.new()
		square.mesh = QuadMesh.new()
		square.mesh.size = Vector2(2, 2)
		var material := _layer_material(0.0, Color.BLACK, 0.5, 0.0)
		material.metallic_specular = 0.0
		if mapped:
			material.set("clearcoat_normal_enabled", true)
			material.set("clearcoat_normal_texture", ImageTexture.create_from_image(tilted))
		square.mesh.material = material
		add_child(square)
		var image := await _picture()
		values.append(image.get_pixel(image.get_width() >> 1, image.get_height() >> 1).r)
		remove_child(square)
		square.queue_free()
	_check(values[1] > values[0] * 10.0 and values[1] > 0.1, "a coat normal map over a flat base: %.4f with it, %.4f without" % [values[1], values[0]])


# The sheen lobe for a view along +Z: D of Estevez and Kulla, V of Neubelt and Pettineo, times N.L, times pi as the
# renderer's light colours are.
func _lobe(n: Vector3, l: Vector3, roughness: float) -> float:
	var v := Vector3(0, 0, 1)
	var h := (l + v).normalized()
	var alpha := roughness * roughness
	var ndl := maxf(n.dot(l), 0.0)
	var ndv := n.dot(v)
	var sin2h := maxf(1.0 - n.dot(h) * n.dot(h), 1e-6)
	var d := (2.0 + 1.0 / alpha) * pow(sin2h, 0.5 / alpha) / (2.0 * PI)
	return PI * d * ndl / (4.0 * maxf(ndl + ndv - ndl * ndv, 1e-4))


# Black spheres with a sheen, lit by one directional light and nothing else, against the formula.
func _sheen_lobe() -> void:
	for child in get_children():
		if child is MeshInstance3D or child is DirectionalLight3D:
			remove_child(child)
			child.queue_free()
	var light := DirectionalLight3D.new()
	# From the right and in front, so that the sheen's bright side is on screen.
	light.rotation = Vector3(0, deg_to_rad(60.0), 0)
	add_child(light)
	var to_light: Vector3 = light.global_transform.basis.z
	var roughnesses := [0.3, 0.5, 0.8]
	for i in 3:
		var sphere := _sphere(0, 0)
		var material := StandardMaterial3D.new()
		material.albedo_color = Color.BLACK
		material.metallic_specular = 0.0
		material.set("sheen_enabled", true)
		material.set("sheen_color", Color(1, 1, 1))
		material.set("sheen_roughness", roughnesses[i])
		sphere.mesh.material = material
		sphere.mesh.radial_segments = 256
		sphere.mesh.rings = 128
		sphere.position = Vector3(-2.4 + i * 2.4, 0, 0)
		sphere.scale = Vector3.ONE * 3.5
		add_child(sphere)
	camera.size = 4.5
	var image: Image
	for i in 30:
		image = await _grab()
	image.convert(Image.FORMAT_RGBAF)
	var per_unit := image.get_height() / camera.size
	var radius: float = RADIUS * 3.5
	for i in 3:
		var centre_x := -2.4 + i * 2.4
		var worst := 1.0
		var got := []
		for at: Vector2 in [Vector2(0.3, 0.0), Vector2(0.6, 0.0), Vector2(0.8, 0.0), Vector2(0.9, 0.0), Vector2(0.5, 0.5)]:
			var x := int(image.get_width() * 0.5 + (centre_x + at.x * radius) * per_unit)
			var y := int(image.get_height() * 0.5 - at.y * radius * per_unit)
			# The normal at the pixel's centre.
			var nx := ((x + 0.5 - image.get_width() * 0.5) / per_unit - centre_x) / radius
			var ny := -((y + 0.5 - image.get_height() * 0.5) / per_unit) / radius
			var n := Vector3(nx, ny, sqrt(1.0 - nx * nx - ny * ny))
			var expected := _lobe(n, to_light, roughnesses[i])
			var value := image.get_pixel(x, y).r
			got.append("%.4f/%.4f" % [value, expected])
			# Where the lobe is faint, judged by the difference.
			var ratio := value / expected if expected > 0.05 else 1.0 + value - expected
			if absf(ratio - 1.0) > absf(worst - 1.0):
				worst = ratio
		_check(absf(worst - 1.0) <= 0.03, "sheen lobe at roughness %.1f: worst %.3f of the formula (%s)" % [roughnesses[i], worst, ", ".join(got)])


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
			values[name].append(_measure(image, _position(r, c), name.contains("gold")))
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
		if kind.begins_with("sheen"):
			_check_sheen_row(values[name], name, kind, preserving)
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
	await _sheen_lobe()
	await _coat_tint()
	await _coat_shape()
	await _layer_table(preserving)
	print("DONE failures=%d" % failures)
	if not OS.has_feature("web"):
		get_tree().quit(failures)
