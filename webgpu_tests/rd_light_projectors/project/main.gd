## Spot and omni light projectors with the light's shadows off (task 963), in Forward+ and Forward Mobile. Draws each
## variant into a 960x540 viewport and saves the pictures to the folder after "--".
## - A projector with shadows off, with shadows faded out by distance, and on a light that was never shadowed (an empty
##   light slot) must draw as it does with shadows on. Unfixed, the shadow matrix it reads is only set for shadows.
## - A mirrored light (negative scale) mirrors its projector.
## - With a second folder (the same pictures drawn by Forward+), Forward Mobile must match it.
extends Node

const SIZE := Vector2i(960, 540)
const PATCH := 6 # Half size of a sampled square, in pixels.
const TOLERANCE := 6.0 # The same light with and without shadows, in 8-bit steps.
const MOBILE_TOLERANCE := 14.0 # Forward Mobile against Forward+.
# On the wall, 0.7 units up, down, left and right of the light's axis.
const PATCHES := {"top_left": Vector2i(399, 189), "top_right": Vector2i(561, 189), "bottom_left": Vector2i(399, 351), "bottom_right": Vector2i(561, 351)}
const MIRRORED := {"top_left": "top_right", "top_right": "top_left", "bottom_left": "bottom_right", "bottom_right": "bottom_left"}

var _viewport: SubViewport
var _images := {}
var _failures := 0


func _ready() -> void:
	_build()
	var args := OS.get_cmdline_user_args()
	# No folder in a web export: read the printed numbers there.
	var out: String = args[0] if not args.is_empty() else "user://"
	for kind in ["spot", "omni"]:
		# Shadows off first, while the light slot has never held a shadow matrix.
		await _draw(kind + "_off", out, kind, false)
		await _draw(kind + "_plain", out, kind, false, false, false)
		await _draw(kind + "_mirrored_off", out, kind, false, false, true, true)
		await _draw(kind + "_mirrored_on", out, kind, true, false, true, true)
		# After the mirrored light, so that a slot keeping its matrix shows.
		await _draw(kind + "_faded", out, kind, true, true)
		await _draw(kind + "_on", out, kind, true)
	for kind in ["spot", "omni"]:
		_compare(kind + " projector, shadows off as on", kind + "_off", kind + "_on")
		_compare(kind + " projector, shadows faded by distance as on", kind + "_faded", kind + "_on")
		_compare(kind + " mirrored projector, shadows off as on", kind + "_mirrored_off", kind + "_mirrored_on")
		_compare(kind + " mirrored projector is mirrored", kind + "_mirrored_on", kind + "_on", MIRRORED)
		_check_colored(kind)
		if args.size() > 1:
			for variant in ["off", "plain", "on", "faded", "mirrored_off", "mirrored_on"]:
				var name: String = kind + "_" + variant
				var reference := Image.load_from_file(args[1].path_join(name + ".png"))
				reference.convert(Image.FORMAT_RGB8)
				_images["forward_plus_" + name] = reference
				_compare(name + " as in Forward+", name, "forward_plus_" + name, {}, MOBILE_TOLERANCE)
	print("LIGHT_PROJECTORS: %s (%d failures)" % ["PASS" if _failures == 0 else "FAIL", _failures])
	get_tree().quit(0 if _failures == 0 else 1)


func _build() -> void:
	_viewport = SubViewport.new()
	_viewport.size = SIZE
	_viewport.own_world_3d = true
	_viewport.render_target_update_mode = SubViewport.UPDATE_ALWAYS
	add_child(_viewport)

	var environment := Environment.new()
	environment.background_mode = Environment.BG_COLOR
	environment.background_color = Color.BLACK
	environment.ambient_light_source = Environment.AMBIENT_SOURCE_DISABLED
	var world_environment := WorldEnvironment.new()
	world_environment.environment = environment
	_viewport.add_child(world_environment)

	var camera := Camera3D.new()
	camera.position = Vector3(0, 0, 5)
	camera.fov = 50.0
	_viewport.add_child(camera)

	var wall := MeshInstance3D.new()
	var mesh := QuadMesh.new()
	mesh.size = Vector2(12, 8)
	wall.mesh = mesh
	var material := StandardMaterial3D.new()
	material.roughness = 1.0
	material.metallic_specular = 0.0
	wall.material_override = material
	_viewport.add_child(wall)


## Eight by four cells of different colours: no two quadrants and no mirror images of a spot or an omni look alike.
func _projector() -> Texture2D:
	var image := Image.create(512, 256, false, Image.FORMAT_RGBA8)
	for y in 4:
		for x in 8:
			var color := Color.from_hsv(fposmod(x * 0.13 + y * 0.31, 1.0), 0.8, 1.0)
			image.fill_rect(Rect2i(x * 64, y * 64, 64, 64), color)
	# Big cells for the spot, which shows the whole picture.
	image.fill_rect(Rect2i(0, 0, 192, 96), Color(1, 0.2, 0.2))
	image.generate_mipmaps()
	return ImageTexture.create_from_image(image)


func _draw(p_name: String, p_out: String, p_kind: String, p_shadows: bool, p_faded := false, p_projector := true, p_mirrored := false) -> void:
	var light: Light3D
	if p_kind == "spot":
		var spot := SpotLight3D.new()
		spot.spot_range = 10.0
		spot.spot_angle = 35.0
		light = spot
	else:
		var omni := OmniLight3D.new()
		omni.omni_range = 10.0
		light = omni
	light.light_energy = 4.0
	light.light_specular = 0.0
	light.shadow_enabled = p_shadows
	if p_projector:
		light.light_projector = _projector()
	if p_faded:
		light.distance_fade_enabled = true
		light.distance_fade_begin = 100.0
		light.distance_fade_shadow = 1.0
		light.distance_fade_length = 0.1
	var basis := Basis.from_scale(Vector3(-1, 1, 1)) if p_mirrored else Basis()
	light.transform = Transform3D(basis, Vector3(0, 0, 2))
	_viewport.add_child(light)
	# The decal atlas and the shadow map each need a frame or two.
	for i in 10:
		await RenderingServer.frame_post_draw
	var image := _viewport.get_texture().get_image()
	# On the web a readback arrives later and the call gives the last one that did: ask again, so it is this picture.
	if OS.has_feature("web"):
		for i in 30:
			await RenderingServer.frame_post_draw
		image = _viewport.get_texture().get_image()
		while image == null or image.is_empty():
			await RenderingServer.frame_post_draw
			image = _viewport.get_texture().get_image()
	image.convert(Image.FORMAT_RGB8)
	image.save_png(p_out.path_join(p_name + ".png"))
	_images[p_name] = image
	light.free()


func _sample(p_image: Image, p_at: Vector2i) -> Color:
	var sum := Color(0, 0, 0)
	var count := 0
	for y in range(p_at.y - PATCH, p_at.y + PATCH):
		for x in range(p_at.x - PATCH, p_at.x + PATCH):
			sum += p_image.get_pixel(x, y)
			count += 1
	return sum / count


func _difference(p_a: Color, p_b: Color) -> float:
	return maxf(maxf(absf(p_a.r - p_b.r), absf(p_a.g - p_b.g)), absf(p_a.b - p_b.b)) * 255.0


func _compare(p_name: String, p_image: String, p_reference: String, p_patch_map := {}, p_tolerance := TOLERANCE) -> void:
	var worst := 0.0
	var numbers := []
	for patch in PATCHES:
		var got := _sample(_images[p_image], PATCHES[patch])
		var want := _sample(_images[p_reference], PATCHES[p_patch_map.get(patch, patch)])
		worst = maxf(worst, _difference(got, want))
		numbers.append("%s %s/%s" % [patch, got.to_html(false), want.to_html(false)])
	var passed := worst <= p_tolerance
	_failures += 0 if passed else 1
	print("%s %s: %.0f (%s)" % ["ok  " if passed else "FAIL", p_name, worst, ", ".join(numbers)])


## The reference picture must show a projector at all, or the comparisons prove nothing.
func _check_colored(p_kind: String) -> void:
	var least := 255.0
	for patch in PATCHES:
		least = minf(least, _difference(_sample(_images[p_kind + "_on"], PATCHES[patch]), _sample(_images[p_kind + "_plain"], PATCHES[patch])))
	var passed := least > 40.0
	_failures += 0 if passed else 1
	print("%s %s projector colors the wall: %.0f" % ["ok  " if passed else "FAIL", p_kind, least])
