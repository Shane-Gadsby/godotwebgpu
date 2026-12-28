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
# The irid_ rows (tasks 1111) have a thin film (KHR_materials_iridescence), the last one with its thickness running from
# 0 to 1000 nm: never more than arrives, or with the setting off no more than the same base without a film. Then a film's
# colour at three thicknesses against the formula in the glTF specification, under the sky and under one sun, and last
# tinted glass by thickness (KHR_materials_volume's Beer-Lambert law) over a white background.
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

# Name, metallic, albedo, clear coat, film thickness in nm (negative: running across the columns).
var irid_rows := [
	["irid_metal", 1.0, Color(1, 1, 1), false, 400.0],
	["irid_gold", 1.0, Color(1.0, 0.71, 0.29), false, 400.0],
	["irid_white", 0.0, Color(1, 1, 1), false, 400.0],
	["irid_white_coat", 0.0, Color(1, 1, 1), true, 400.0],
	["irid_white_film", 0.0, Color(1, 1, 1), false, -1.0],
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


# A film over a white base never reflects more than arrives. With energy preservation off the uncoated white base gains
# light by itself (the white row), so there the film is judged against that base without a film.
func _irid_table(preserving: bool) -> void:
	_clear_fixture()
	var env: Environment = get_child(0).environment
	env.ambient_light_source = Environment.AMBIENT_SOURCE_BG
	env.reflected_light_source = Environment.REFLECTION_SOURCE_BG
	env.background_color = Color(1, 1, 1)
	var all := rows
	camera.size = all.size() * 0.8 + 0.1
	var readings := {}
	for film in [false, true]:
		var shown := []
		for r in irid_rows:
			shown.append([r[0], r[1], r[2], r[3], "irid"])
		rows = shown
		var spheres := []
		for r in rows.size():
			for c in COLUMNS:
				var sphere := _sphere(r, c)
				if film:
					var thickness: float = irid_rows[r][4]
					_film(sphere.mesh.material, thickness if thickness >= 0.0 else c * 100.0)
				spheres.append(sphere)
				add_child(sphere)
		var image := await _picture()
		for r in rows.size():
			var columns := []
			for c in COLUMNS:
				columns.append(_measure(image, _position(r, c), rows[r][0].contains("gold")))
			readings[[rows[r][0], film]] = columns
			if film:
				for m in 3:
					var line := "RESULT %-17s %-6s " % [rows[r][0], MEASURES[m]]
					for c in COLUMNS:
						line += "%6.3f" % columns[c][m]
					print(line)
		for sphere: MeshInstance3D in spheres:
			remove_child(sphere)
			sphere.queue_free()
	rows = all
	var tolerance := TOLERANCE if not OS.has_feature("web") or RenderingServer.get_current_rendering_method() != "gl_compatibility" else 0.02
	for row in irid_rows:
		var high := -INF
		var low := INF
		var excess := -INF
		var changed := 0.0
		for c in COLUMNS:
			for m in 3:
				var value: float = readings[[row[0], true]][c][m]
				var plain: float = readings[[row[0], false]][c][m]
				high = maxf(high, value)
				low = minf(low, value)
				excess = maxf(excess, value - maxf(plain, 1.0))
				changed = maxf(changed, absf(value - plain))
		var span := "%s reads %.3f to %.3f" % [row[0], low, high]
		var limit_ok := excess <= tolerance if not preserving else high <= 1.0 + tolerance
		# A white metal reflects everything with or without a film, and gold's red channel is one.
		var does_something: bool = changed > 0.02 or row[1] == 1.0
		_check(limit_ok and low > 0.55 and does_something, span + ": never more than arrives, and the film shows")


func _film(material: StandardMaterial3D, thickness: float, ior := 1.3) -> void:
	# By name, so that an editor without iridescence runs and fails rather than not parse.
	material.set("iridescence_enabled", true)
	material.set("iridescence_ior", ior)
	material.set("iridescence_thickness_min", thickness)
	material.set("iridescence_thickness_max", thickness)


# The specification's iridescent_fresnel() (KHR_materials_iridescence, after Belcour and Barla 2017), in air.
func _film_fresnel(film_ior: float, thickness: float, base_f0: Vector3, cos1: float) -> Vector3:
	var cos2 := sqrt(1.0 - (1.0 - cos1 * cos1) / (film_ior * film_ior))
	var r0 := pow((film_ior - 1.0) / (film_ior + 1.0), 2.0)
	var r12 := r0 + (1.0 - r0) * pow(1.0 - cos1, 5.0)
	var opd := 2.0 * film_ior * thickness * cos2
	var result := Vector3.ZERO
	var xyz := Vector3.ZERO
	var terms := []
	var phi := Vector3.ZERO
	var rs := Vector3.ZERO
	var r123 := Vector3.ZERO
	for i in 3:
		var root := sqrt(clampf(base_f0[i], 0.0, 0.999) + 0.0001)
		var base_ior := (1.0 + root) / (1.0 - root)
		var r1 := pow((base_ior - film_ior) / (base_ior + film_ior), 2.0)
		var r23 := r1 + (1.0 - r1) * pow(1.0 - cos2, 5.0)
		phi[i] = PI + (PI if base_ior < film_ior else 0.0)
		var r123_sq := clampf(r12 * r23, 1e-5, 0.9999)
		r123[i] = sqrt(r123_sq)
		rs[i] = pow(1.0 - r12, 2.0) * r23 / (1.0 - r123_sq)
	result = Vector3(r12, r12, r12) + rs
	var cm := rs - Vector3.ONE * (1.0 - r12)
	for m in range(1, 3):
		cm *= r123
		result += cm * _film_sensitivity(m * opd, m * phi) * 2.0
	return result.clamp(Vector3.ZERO, Vector3.ONE)


func _film_sensitivity(opd: float, shift: Vector3) -> Vector3:
	var phase := 2.0 * PI * opd * 1.0e-9
	var val := [5.4856e-13, 4.4201e-13, 5.2481e-13]
	var pos := [1.6810e+06, 1.7953e+06, 2.2084e+06]
	var variance := [4.3278e+09, 9.3046e+09, 6.6121e+09]
	var xyz := [0.0, 0.0, 0.0]
	for i in 3:
		xyz[i] = val[i] * sqrt(2.0 * PI * variance[i]) * cos(pos[i] * phase + shift[i]) * exp(-phase * phase * variance[i])
	xyz[0] += 9.7470e-14 * sqrt(2.0 * PI * 4.5282e+09) * cos(2.2399e+06 * phase + shift.x) * exp(-4.5282e+09 * phase * phase)
	for i in 3:
		xyz[i] /= 1.0685e-7
	return Vector3(
			3.2404542 * xyz[0] - 1.5371385 * xyz[1] - 0.4985314 * xyz[2],
			-0.9692660 * xyz[0] + 1.8760108 * xyz[1] + 0.0415560 * xyz[2],
			0.0556434 * xyz[0] - 0.2040259 * xyz[1] + 1.0572252 * xyz[2])


# Smooth black dielectrics and a gold one with a film, against the formula: under the white sky alone, a mirror returns
# the film's reflectance itself.
func _film_colours() -> void:
	_clear_fixture()
	var env: Environment = get_child(0).environment
	env.ambient_light_source = Environment.AMBIENT_SOURCE_BG
	env.reflected_light_source = Environment.REFLECTION_SOURCE_BG
	env.background_color = Color(1, 1, 1)
	var gold := Color(1.0, 0.71, 0.29)
	var spheres := [[200.0, false], [400.0, false], [600.0, false], [400.0, true]]
	for i in spheres.size():
		var sphere := _sphere(0, 0)
		var material := StandardMaterial3D.new()
		material.albedo_color = gold if spheres[i][1] else Color.BLACK
		material.metallic = 1.0 if spheres[i][1] else 0.0
		material.roughness = 0.0
		_film(material, spheres[i][0])
		sphere.mesh.material = material
		sphere.mesh.radial_segments = 256
		sphere.mesh.rings = 128
		sphere.position = Vector3(-2.7 + i * 1.8, 0, 0)
		sphere.scale = Vector3.ONE * 2.6
		add_child(sphere)
	camera.size = 4.5
	var image := await _picture()
	var per_unit := image.get_height() / camera.size
	var radius: float = RADIUS * 2.6
	var tolerance := 0.04 if OS.has_feature("web") and RenderingServer.get_current_rendering_method() == "gl_compatibility" else 0.02
	for i in spheres.size():
		var f0 := Vector3(0.04, 0.04, 0.04)
		if spheres[i][1]:
			f0 = Vector3(_linear(gold.r), _linear(gold.g), _linear(gold.b))
		var worst := 0.0
		var got := []
		for at: float in [0.0, 0.6]:
			var x := int(image.get_width() * 0.5 + (-2.7 + i * 1.8 + at * radius) * per_unit)
			var y := image.get_height() >> 1
			var nx := ((x + 0.5 - image.get_width() * 0.5) / per_unit - (-2.7 + i * 1.8)) / radius
			var expected := _film_fresnel(1.3, spheres[i][0], f0, sqrt(1.0 - nx * nx))
			var pixel := image.get_pixel(x, y)
			var value := Vector3(pixel.r, pixel.g, pixel.b) / 0.5
			got.append("(%.3f %.3f %.3f)/(%.3f %.3f %.3f)" % [value.x, value.y, value.z, expected.x, expected.y, expected.z])
			worst = maxf(worst, (value - expected).abs()[(value - expected).abs().max_axis_index()])
		_check(worst <= tolerance, "a film of %d nm%s under the sky against the formula: %.3f off at most %s" % [int(spheres[i][0]), " on gold" if spheres[i][1] else "", worst, ", ".join(got)])


# The same film under one sun: the highlight's colour is the film's too, not Schlick's white one.
func _film_sun() -> void:
	_clear_fixture()
	var env: Environment = get_child(0).environment
	env.ambient_light_source = Environment.AMBIENT_SOURCE_DISABLED
	env.reflected_light_source = Environment.REFLECTION_SOURCE_DISABLED
	env.background_color = Color.BLACK
	var light := DirectionalLight3D.new()
	light.rotation = Vector3(0, deg_to_rad(40.0), 0)
	add_child(light)
	camera.size = 4.0
	for thickness: float in [200.0, 400.0, 600.0]:
		var sphere := _sphere(0, 0)
		var material := StandardMaterial3D.new()
		material.albedo_color = Color.BLACK
		material.roughness = 0.4
		_film(material, thickness)
		sphere.mesh.material = material
		sphere.mesh.radial_segments = 256
		sphere.mesh.rings = 128
		sphere.position = Vector3.ZERO
		sphere.scale = Vector3.ONE * 4.0
		add_child(sphere)
		var image := await _picture()
		# Halfway between the view and the sun, where the highlight peaks.
		var nx := sin(deg_to_rad(20.0))
		var x := int(image.get_width() * 0.5 + nx * RADIUS * 4.0 * image.get_height() / camera.size)
		var pixel := image.get_pixel(x, image.get_height() >> 1)
		var expected := _film_fresnel(1.3, thickness, Vector3(0.04, 0.04, 0.04), cos(deg_to_rad(20.0)))
		var got := Vector3(pixel.r, pixel.g, pixel.b)
		var ratio := got / maxf(got[got.max_axis_index()], 1e-4)
		var wanted := expected / maxf(expected[expected.max_axis_index()], 1e-4)
		var off := (ratio - wanted).abs()
		_check(off[off.max_axis_index()] <= 0.05 and got[got.max_axis_index()] > 0.01, "a sun's highlight on a film of %d nm, colour (%.3f %.3f %.3f) for (%.3f %.3f %.3f)" % [int(thickness), ratio.x, ratio.y, ratio.z, wanted.x, wanted.y, wanted.z])
		remove_child(sphere)
		sphere.queue_free()


# Clear glass panes of three thicknesses over the white background: what comes through is colour ^ (thickness / distance).
func _volume() -> void:
	_clear_fixture()
	var env: Environment = get_child(0).environment
	env.ambient_light_source = Environment.AMBIENT_SOURCE_DISABLED
	env.reflected_light_source = Environment.REFLECTION_SOURCE_DISABLED
	env.background_color = Color(1, 1, 1)
	var color := Color(0.9, 0.6, 0.3)
	var thicknesses := [0.25, 0.5, 1.0]
	for i in 3:
		var pane := MeshInstance3D.new()
		pane.mesh = QuadMesh.new()
		var material := StandardMaterial3D.new()
		material.albedo_color = Color(0, 0, 0, 0)
		material.metallic_specular = 0.0
		material.roughness = 0.0
		material.refraction_enabled = true
		material.refraction_scale = 0.0
		material.set("refraction_thickness", thicknesses[i])
		material.set("refraction_attenuation_color", color)
		material.set("refraction_attenuation_distance", 0.5)
		pane.mesh.material = material
		pane.position = Vector3(-1.2 + i * 1.2, 0, 0)
		add_child(pane)
	camera.size = 3.0
	var image := await _picture()
	var tolerance := 0.04 if OS.has_feature("web") else 0.02
	for i in 3:
		var pixel := image.get_pixel(int(image.get_width() * 0.5 + (-1.2 + i * 1.2) * image.get_height() / camera.size), image.get_height() >> 1)
		var value := Vector3(pixel.r, pixel.g, pixel.b) / 0.5
		var expected := Vector3(_linear(color.r), _linear(color.g), _linear(color.b))
		for j in 3:
			expected[j] = pow(expected[j], thicknesses[i] / 0.5)
		var off := (value - expected).abs()
		_check(off[off.max_axis_index()] <= tolerance, "glass %.2f thick, attenuation distance 0.5: (%.3f %.3f %.3f) for (%.3f %.3f %.3f)" % [thicknesses[i], value.x, value.y, value.z, expected.x, expected.y, expected.z])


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
	await _irid_table(preserving)
	await _film_colours()
	await _film_sun()
	await _volume()
	print("DONE failures=%d" % failures)
	if not OS.has_feature("web"):
		get_tree().quit(failures)
