extends SceneTree
# The imported eyeball alone, seen down its axis (task 1083). With the light 60 degrees to one side, the iris is
# brighter on the other side (the caustic); the limbal ring darkens the iris's edge; a cornea over a deeper iris
# moves the pupil toward an oblique camera; and the eye's light() draws the white, and an area light's catch light,
# as the built-in lighting does. Run under Xvfb (shaders do not compile headless).

const SIZE := 512
# The iris's edge with the limbal ring against without it.
const LIMBUS_RATIO := 0.75
# Width of the orthographic view, in meters. The iris is about 11 mm across.
const VIEW_M := 0.03

var failures := 0
var viewport: SubViewport
var camera: Camera3D
var instance: MeshInstance3D
var light: Light3D
var center := Vector3()
var iris_px := 0.0

func check(ok: bool, what: String) -> void:
	print(("PASS " if ok else "FAIL ") + what)
	if not ok:
		failures += 1

func _initialize() -> void:
	_run()

func render(material: Material, unshaded := false) -> Image:
	instance.material_override = material
	viewport.debug_draw = Viewport.DEBUG_DRAW_UNSHADED if unshaded else Viewport.DEBUG_DRAW_DISABLED
	for i in 8:
		await process_frame
	await RenderingServer.frame_post_draw
	return viewport.get_texture().get_image()

# Median luminance of the iris or white at r (in iris radii) within 40 degrees of the screen direction dir.
func ring(image: Image, r: float, dir: Vector2) -> float:
	var values := []
	for i in range(-20, 21):
		var p := Vector2(SIZE, SIZE) * 0.5 + dir.rotated(deg_to_rad(i * 2.0)) * r * iris_px
		values.append(image.get_pixelv(Vector2i(p)).srgb_to_linear().get_luminance())
	values.sort()
	return values[values.size() / 2]

# Screen x of the pupil: the centroid of the darkest pixels near the middle.
func pupil_x(image: Image) -> float:
	var total := 0.0
	var weight := 0.0
	var reach := int(iris_px * 0.8)
	for y in range(SIZE / 2 - reach, SIZE / 2 + reach):
		for x in range(SIZE / 2 - reach, SIZE / 2 + reach):
			if image.get_pixel(x, y).srgb_to_linear().get_luminance() < 0.006:
				total += x
				weight += 1.0
	return total / weight if weight > 0.0 else -1.0

func peak(image: Image) -> float:
	var best := 0.0
	for y in range(0, SIZE, 2):
		for x in range(0, SIZE, 2):
			best = maxf(best, image.get_pixel(x, y).get_luminance())
	return best

# Pixels over a quarter of the catch light's peak by those over three quarters, the catch light being what
# p_with has over p_without.
func catch_spread(p_with: Image, p_without: Image) -> float:
	var values: Array[float] = []
	for y in SIZE:
		for x in SIZE:
			values.append(p_with.get_pixel(x, y).srgb_to_linear().get_luminance() - p_without.get_pixel(x, y).srgb_to_linear().get_luminance())
	var best: float = values.max()
	var wide := values.filter(func(v: float) -> bool: return v > best * 0.25).size()
	var core := values.filter(func(v: float) -> bool: return v > best * 0.75).size()
	return float(wide) / maxf(core, 1.0)

func without_light_function(material: ShaderMaterial) -> ShaderMaterial:
	var code := material.shader.code
	var at := code.find("void light()")
	if at < 0:
		return material
	var plain := material.duplicate() as ShaderMaterial
	plain.shader = Shader.new()
	plain.shader.code = code.substr(0, at)
	return plain

func solid(color: Color) -> ImageTexture:
	var image := Image.create(4, 4, false, Image.FORMAT_RGBA8)
	image.fill(color)
	return ImageTexture.create_from_image(image)

# The largest difference over the white, well outside the iris and clear of the silhouette.
func sclera_difference(a: Image, b: Image) -> float:
	var worst := 0.0
	for y in range(0, SIZE, 3):
		for x in range(0, SIZE, 3):
			var from_center := Vector2(x, y).distance_to(Vector2(SIZE, SIZE) * 0.5) / iris_px
			if from_center < 1.7 or from_center > 2.1:
				continue
			var p := a.get_pixel(x, y)
			var q := b.get_pixel(x, y)
			worst = maxf(worst, maxf(absf(p.r - q.r), maxf(absf(p.g - q.g), absf(p.b - q.b))))
	return worst

func set_light(new_light: Light3D, at: Vector3) -> void:
	if light:
		light.free()
	light = new_light
	viewport.add_child(light)
	light.look_at_from_position(center + at, center, Vector3.UP)

# The column around x, row by row: the light with the card there over the light without it, so that the sclera's
# own colour and shading cancel.
func edge_profile(shadowed: Image, open: Image, x: int) -> Array:
	var rows := []
	for y in range(SIZE / 2 - 40, SIZE / 2 + 41):
		var sum := 0.0
		for dx in range(-8, 9):
			sum += shadowed.get_pixel(x + dx, y).srgb_to_linear().get_luminance() / maxf(open.get_pixel(x + dx, y).srgb_to_linear().get_luminance(), 0.001)
		rows.append(sum / 17.0)
	return rows

# The rows where the light goes from 5% to 95% of the way across the shadow's edge.
func edge_width(rows: Array) -> int:
	# Above the edge is in shadow (the first rows), below it lit (the last).
	var low: float = rows.slice(0, 10).reduce(func(a, b): return a + b) / 10.0
	var high: float = rows.slice(-10).reduce(func(a, b): return a + b) / 10.0
	var width := 0
	for value: float in rows:
		if value > low + 0.05 * (high - low) and value < high - 0.05 * (high - low):
			width += 1
	return width

# The spread of the iris's texels: the deviation over the mean, between 0.3 and 0.7 of its radius.
func iris_contrast(image: Image) -> float:
	var values := []
	var reach := int(iris_px * 0.7) + 1
	for y in range(SIZE / 2 - reach, SIZE / 2 + reach):
		for x in range(SIZE / 2 - reach, SIZE / 2 + reach):
			var r := Vector2(x + 0.5, y + 0.5).distance_to(Vector2(SIZE, SIZE) * 0.5) / iris_px
			if r > 0.3 and r < 0.7:
				values.append(image.get_pixel(x, y).srgb_to_linear().get_luminance())
	var mean: float = values.reduce(func(a, b): return a + b) / values.size()
	var variance: float = values.reduce(func(a, b): return a + (b - mean) * (b - mean), 0.0) / values.size()
	return sqrt(variance) / mean

# The white scatters light and the iris does not (task 1117): a hard shadow edge across the white, seen at 0.5 m,
# spreads over more pixels than without scattering, and the iris keeps its contrast.
func check_scatter(material: ShaderMaterial, radius_m: float) -> void:
	if RenderingServer.get_current_rendering_method() != "forward_plus":
		print("SKIP eye scattering: needs Forward+")
		return
	var still := material.duplicate() as ShaderMaterial
	still.set_shader_parameter("subsurface_radius", 0.0)

	var sun := DirectionalLight3D.new()
	sun.light_specular = 0.0
	sun.light_energy = 2.0
	set_light(sun, Vector3(0, 0, 0.3))
	var front := await render(material)
	var sharp := iris_contrast(await render(still))
	var soft := iris_contrast(front)
	print("INFO iris contrast %.4f, without scattering %.4f" % [soft, sharp])
	check(absf(soft / sharp - 1.0) < 0.05, "the iris stays sharp (%.3f of its contrast)" % (soft / sharp))

	# A card above the eye that only casts a shadow, its lower edge level with the eye's middle.
	RenderingServer.directional_soft_shadow_filter_set_quality(RenderingServer.SHADOW_QUALITY_HARD)
	sun.shadow_enabled = true
	sun.directional_shadow_mode = DirectionalLight3D.SHADOW_ORTHOGONAL
	sun.directional_shadow_max_distance = 0.6
	sun.shadow_bias = 0.02
	sun.shadow_normal_bias = 0.2
	var card := MeshInstance3D.new()
	card.mesh = QuadMesh.new()
	card.mesh.size = Vector2(0.05, 0.03)
	card.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_SHADOWS_ONLY
	viewport.add_child(card)
	card.position = center + Vector3(0, 0.015, 0.02)
	camera.projection = Camera3D.PROJECTION_PERSPECTIVE
	camera.fov = rad_to_deg(2.0 * atan(0.5 * VIEW_M / 0.5))
	camera.look_at_from_position(center + Vector3(0, 0, 0.5), center, Vector3.UP)
	# The white, 1.6 iris radii to the side.
	var x := int(SIZE * 0.5 + 1.6 * radius_m / VIEW_M * SIZE)
	var widths := []
	for tried: ShaderMaterial in [material, still]:
		card.visible = false
		var open := await render(tried)
		card.visible = true
		var rows := edge_profile(await render(tried), open, x)
		print("INFO edge profile ", rows.slice(30, 51).map(func(v): return snappedf(v, 0.01)))
		widths.append(edge_width(rows))
	var spread: int = widths[0]
	var hard: int = widths[1]
	print("INFO shadow edge on the white, 5%% to 95%%: %d px, without scattering %d px (%.3f mm a pixel)" % [spread, hard, VIEW_M * 1000.0 / SIZE])
	check(spread >= 4 and spread >= hard + 2, "the white scatters light: the lid's shadow edge is soft (%d px against %d)" % [spread, hard])
	card.free()

# The eye's light() where a dot product of unit vectors rounds over 1 (task 1176): pow() of a negative is NaN, and
# the scatter pass spread one such pixel into a black rectangle. The rounding is forced, by normals a little over
# unit length, and the scene colour must still hold no NaN: an area light seen by the cornea, and a sun behind the
# camera seen by the iris.
func check_finite(material: ShaderMaterial) -> void:
	var code := material.shader.code
	var forced := code.replace("v_cornea_normal = NORMAL;", "v_cornea_normal = VIEW * 1.001;")
	forced = forced.replace("v_iris_normal = normalize(", "v_iris_normal = VIEW * 1.001 + 0.0 * normalize(")
	check(forced.count("VIEW * 1.001") == 2, "the eye shader has the two normals the check forces")
	var over := material.duplicate() as ShaderMaterial
	over.shader = Shader.new()
	over.shader.code = forced
	var probe: CompositorEffect = load("res://nan_probe.gd").new()
	var compositor := Compositor.new()
	compositor.compositor_effects = [probe]
	camera.compositor = compositor
	var area := AreaLight3D.new()
	area.area_size = Vector2(0.3, 0.3)
	area.area_range = 3.0
	for new_light: Light3D in [area, DirectionalLight3D.new()]:
		var what := "an area light" if new_light is AreaLight3D else "a sun"
		set_light(new_light, Vector3(0, 0, 0.4))
		await render(over)
		check(probe.count == 0, "no NaN from the eye's light() under %s, with its normals over unit length (%d pixels)" % [what, probe.count])
	camera.compositor = null

func _run() -> void:
	var scene: Node = (load("res://MH/head.dna") as PackedScene).instantiate()
	var eye: MeshInstance3D = scene.find_child("eyeLeft_lod0", true, false)
	var material := eye.mesh.surface_get_material(0) as ShaderMaterial
	var arrays := eye.mesh.surface_get_arrays(0)
	var vertices: PackedVector3Array = arrays[Mesh.ARRAY_VERTEX]
	var uvs: PackedVector2Array = arrays[Mesh.ARRAY_TEX_UV]
	var apex := 0
	for v in vertices.size():
		if uvs[v].distance_squared_to(Vector2(0.5, 0.5)) < uvs[apex].distance_squared_to(Vector2(0.5, 0.5)):
			apex = v
	center = vertices[apex]
	# The iris radius in meters, from a vertex at its UV edge.
	var edge := apex
	for v in vertices.size():
		if absf(uvs[v].distance_to(Vector2(0.5, 0.5)) - 0.15) < absf(uvs[edge].distance_to(Vector2(0.5, 0.5)) - 0.15):
			edge = v
	var radius_m := Vector2(vertices[edge].x - center.x, vertices[edge].y - center.y).length() * 0.15 / uvs[edge].distance_to(Vector2(0.5, 0.5))
	iris_px = radius_m / VIEW_M * SIZE

	viewport = SubViewport.new()
	viewport.size = Vector2i(SIZE, SIZE)
	viewport.own_world_3d = true
	viewport.render_target_update_mode = SubViewport.UPDATE_ALWAYS
	root.add_child(viewport)
	var env := Environment.new()
	env.background_mode = Environment.BG_COLOR
	env.background_color = Color.BLACK
	env.ambient_light_source = Environment.AMBIENT_SOURCE_DISABLED
	env.reflected_light_source = Environment.REFLECTION_SOURCE_DISABLED
	var world := WorldEnvironment.new()
	world.environment = env
	viewport.add_child(world)
	camera = Camera3D.new()
	camera.projection = Camera3D.PROJECTION_ORTHOGONAL
	camera.size = VIEW_M
	camera.near = 0.01
	viewport.add_child(camera)
	camera.look_at_from_position(center + Vector3(0, 0, 0.1), center, Vector3.UP)
	instance = MeshInstance3D.new()
	instance.mesh = eye.mesh
	viewport.add_child(instance)

	# The caustic alone: a plain iris with no dish, no detail normal and no highlight, so only it can tell the
	# sides apart under a light from the right.
	var sun := DirectionalLight3D.new()
	sun.light_specular = 0.0
	set_light(sun, Vector3(sin(deg_to_rad(60.0)), 0.0, cos(deg_to_rad(60.0))) * 0.3)
	var plain_iris := material.duplicate() as ShaderMaterial
	plain_iris.set_shader_parameter("iris_color_map", solid(Color(0.5, 0.5, 0.5)))
	plain_iris.set_shader_parameter("iris_normal_map", solid(Color(0.5, 0.5, 1.0)))
	plain_iris.set_shader_parameter("iris_dish", 0.0)
	var sides := []
	for strength in [0.0, 1.0]:
		plain_iris.set_shader_parameter("caustic_strength", strength)
		var lit := await render(plain_iris)
		var away := ring(lit, 0.5, Vector2.LEFT)
		var toward := ring(lit, 0.5, Vector2.RIGHT)
		print("INFO iris lit from the right, caustic %.0f: away %.4f, toward %.4f, ratio %.2f" % [strength, away, toward, away / toward])
		sides.append(away / toward)
	check(absf(sides[0] - 1.0) < 0.05, "with no caustic both sides of the iris are lit alike (%.2f)" % sides[0])
	check(sides[1] > sides[0] * 1.2, "the caustic: the iris is brighter away from the light (%.2f)" % sides[1])

	# The albedo at 0.86 of the iris's radius, with the limbal ring and without it: the texture's own shade cancels.
	var ringed := await render(material, true)
	var clear := material.duplicate() as ShaderMaterial
	clear.set_shader_parameter("limbus_darkness", 0.0)
	var bare := await render(clear, true)
	var dark := ring(ringed, 0.86, Vector2.LEFT) + ring(ringed, 0.86, Vector2.RIGHT)
	var plain_rim := ring(bare, 0.86, Vector2.LEFT) + ring(bare, 0.86, Vector2.RIGHT)
	print("INFO iris albedo at 0.86 R: %.4f, without the ring %.4f, ratio %.2f" % [dark * 0.5, plain_rim * 0.5, dark / plain_rim])
	check(dark < plain_rim * LIMBUS_RATIO, "the limbal ring darkens the iris's edge (%.2f)" % (dark / plain_rim))

	# Seen from 30 degrees to the right, an iris under the cornea shows nearer the right than a painted one.
	camera.look_at_from_position(center + Vector3(sin(deg_to_rad(30.0)), 0.0, cos(deg_to_rad(30.0))) * 0.1, center, Vector3.UP)
	var deep := pupil_x(await render(material, true))
	var painted := material.duplicate() as ShaderMaterial
	painted.set_shader_parameter("iris_depth", 0.0)
	var flat := pupil_x(await render(painted, true))
	print("INFO pupil at 30 degrees: %.1f px, with no depth %.1f px" % [deep, flat])
	check(flat > 0.0 and deep > flat + 2.0, "the refracted pupil sits under the cornea (%.1f px)" % (deep - flat))
	camera.look_at_from_position(center + Vector3(0, 0, 0.1), center, Vector3.UP)

	# The white, lit by light() and by the built-in lighting.
	var plain := without_light_function(material)
	set_light(DirectionalLight3D.new(), Vector3(0.15, 0.1, 0.2))
	var off := sclera_difference(await render(material), await render(plain))
	check(off < 2.5 / 255.0, "light() draws the white as the built-in lighting under a sun (%.1f/255)" % (off * 255.0))
	var omni := OmniLight3D.new()
	omni.omni_range = 2.0
	set_light(omni, Vector3(-0.1, 0.1, 0.15))
	off = sclera_difference(await render(material), await render(plain))
	check(off < 2.5 / 255.0, "light() draws the white as the built-in lighting under a lamp (%.1f/255)" % (off * 255.0))
	var area := AreaLight3D.new()
	area.area_size = Vector2(0.3, 0.3)
	area.area_range = 3.0
	area.light_energy = 0.3
	set_light(area, Vector3(0.2, 0.2, 0.4))
	var ours := peak(await render(material))
	var theirs := peak(await render(plain))
	print("INFO area light catch light: %.3f, built-in %.3f" % [ours, theirs])
	check(ours > theirs * 0.7 and ours < theirs * 1.4, "an area light still has its catch light (%.2f of built-in)" % (ours / maxf(theirs, 0.001)))
	# The catch light alone, and its edge: a crisp disc has as many pixels over a quarter of its peak as over three.
	var glint := await render(material)
	area.light_specular = 0.0
	var dull := await render(material)
	area.light_specular = 1.0
	var spread := catch_spread(glint, dull)
	check(spread > 1.8, "an area light's catch light has a soft edge (over a quarter of the peak / over three quarters: %.2f)" % spread)

	area.light_energy = 0.0
	await check_finite(material)
	await check_scatter(material, radius_m)

	scene.free()
	print("DONE failures=%d" % failures)
	quit()
