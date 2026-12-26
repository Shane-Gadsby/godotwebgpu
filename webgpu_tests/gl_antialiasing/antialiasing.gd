extends SceneTree
# Thin bars over a dark gradient, in a SubViewport with FXAA and debanding off and on (board task 895). Writes one
# PNG a mode into the first argument; with a second argument (the same pictures from forward_plus) checks them.

const SIZE := Vector2i(640, 360)
# Rows below the geometry, where only the horizontal gradient is.
const GRADIENT := Rect2i(0, 260, 640, 90)

const MODES := {
	"off": {},
	"fxaa": {"fxaa": true},
	"deband": {"deband": true},
	"both": {"fxaa": true, "deband": true},
	"off_again": {},
	# The environment's adjustments, so that the post pass tonemaps.
	"post_off": {"adjust": true},
	"post_both": {"adjust": true, "fxaa": true, "deband": true},
	"glow_off": {"glow": true},
	"glow_both": {"glow": true, "fxaa": true, "deband": true},
	"msaa_both": {"msaa": true, "fxaa": true, "deband": true},
	"scaled_both": {"scale": 0.5, "fxaa": true, "deband": true},
	"hdr_off": {"hdr": true},
	"hdr_deband": {"hdr": true, "deband": true},
}

var viewport: SubViewport
var environment: Environment
var out := ""
var reference := ""
var images := {}
var failed := false

func _initialize() -> void:
	var args := OS.get_cmdline_user_args()
	out = args[0]
	reference = args[1] if args.size() > 1 else ""
	_build()
	_run.call_deferred()

func _build() -> void:
	viewport = SubViewport.new()
	viewport.size = SIZE
	viewport.own_world_3d = true
	viewport.render_target_update_mode = SubViewport.UPDATE_ALWAYS
	root.add_child(viewport)
	environment = Environment.new()
	environment.background_mode = Environment.BG_COLOR
	environment.background_color = Color.BLACK
	environment.ambient_light_source = Environment.AMBIENT_SOURCE_DISABLED
	environment.reflected_light_source = Environment.REFLECTION_SOURCE_DISABLED
	var world := WorldEnvironment.new()
	world.environment = environment
	viewport.add_child(world)
	var camera := Camera3D.new()
	camera.projection = Camera3D.PROJECTION_ORTHOGONAL
	camera.size = 9.0
	camera.position.z = 5.0
	viewport.add_child(camera)
	# The dark gradient: an unshaded wall behind the bars, the same sRGB values in every renderer (ALBEDO is sRGB in
	# Compatibility and linear in the others).
	var gradient := Shader.new()
	gradient.code = """shader_type spatial;
render_mode unshaded;
void fragment() {
	float srgb = mix(0.2, 0.3, SCREEN_UV.x);
	ALBEDO = vec3(OUTPUT_IS_SRGB ? srgb : pow((srgb + 0.055) / 1.055, 2.4));
}
"""
	var wall_material := ShaderMaterial.new()
	wall_material.shader = gradient
	var wall := MeshInstance3D.new()
	var quad := QuadMesh.new()
	quad.size = Vector2(18.0, 10.0)
	wall.mesh = quad
	wall.material_override = wall_material
	wall.position.z = -1.0
	viewport.add_child(wall)
	var white := StandardMaterial3D.new()
	white.shading_mode = BaseMaterial3D.SHADING_MODE_UNSHADED
	white.albedo_color = Color(0.8, 0.8, 0.8)
	var angles := [3.0, 11.0, 27.0, 45.0, 72.0, 87.0]
	for i in angles.size():
		var bar := MeshInstance3D.new()
		var box := BoxMesh.new()
		box.size = Vector3(2.4, 0.04, 0.04)
		bar.mesh = box
		bar.material_override = white
		bar.position = Vector3(-6.0 + i * 2.4, 1.6, 0.0)
		bar.rotation_degrees.z = angles[i]
		viewport.add_child(bar)

func _run() -> void:
	for mode in MODES:
		var settings: Dictionary = MODES[mode]
		viewport.screen_space_aa = Viewport.SCREEN_SPACE_AA_FXAA if settings.get("fxaa", false) else Viewport.SCREEN_SPACE_AA_DISABLED
		viewport.use_debanding = settings.get("deband", false)
		viewport.msaa_3d = Viewport.MSAA_4X if settings.get("msaa", false) else Viewport.MSAA_DISABLED
		viewport.scaling_3d_scale = settings.get("scale", 1.0)
		viewport.use_hdr_2d = settings.get("hdr", false)
		environment.adjustment_enabled = settings.get("adjust", false)
		environment.glow_enabled = settings.get("glow", false)
		for i in 8:
			await process_frame
		var image := viewport.get_texture().get_image()
		if viewport.use_hdr_2d:
			image.convert(Image.FORMAT_RGBAH)
			image.linear_to_srgb()
		image.convert(Image.FORMAT_RGB8)
		image.save_png(out.path_join(mode + ".png"))
		images[mode] = image
	if reference != "":
		_check()
		print("gl_antialiasing: %s" % ("FAILED" if failed else "passed"))
	quit(1 if failed else 0)

func _expect(ok: bool, text: String) -> void:
	print("%s %s" % ["ok  " if ok else "FAIL", text])
	failed = failed or not ok

func _value(image: Image, x: int, y: int) -> float:
	return image.get_pixel(x, y).g * 255.0

# The mean of each column of the gradient, in 8-bit steps.
func _columns(image: Image) -> PackedFloat32Array:
	var columns := PackedFloat32Array()
	for x in GRADIENT.size.x:
		var sum := 0.0
		for y in range(GRADIENT.position.y, GRADIENT.end.y):
			sum += _value(image, x, y)
		columns.append(sum / GRADIENT.size.y)
	return columns

# How many different levels the gradient shows, to a fifth of an 8-bit step.
func _levels(image: Image) -> int:
	var seen := {}
	for value in _columns(image):
		seen[roundi(value * 5.0)] = true
	return seen.size()

func _difference(a: PackedFloat32Array, b: PackedFloat32Array) -> float:
	var sum := 0.0
	for i in a.size():
		sum += absf(a[i] - b[i])
	return sum / a.size()

# Mean difference over the pixels of p_mask, in 8-bit steps.
func _masked(a: Image, b: Image, mask: Array[Vector2i]) -> float:
	var sum := 0.0
	for p in mask:
		sum += absf(_value(a, p.x, p.y) - _value(b, p.x, p.y))
	return sum / maxi(mask.size(), 1)

func _changed(a: Image, b: Image, area: Rect2i) -> int:
	var count := 0
	for y in range(area.position.y, area.end.y):
		for x in range(area.position.x, area.end.x):
			if absf(_value(a, x, y) - _value(b, x, y)) > 8.0:
				count += 1
	return count

func _ref(mode: String) -> Image:
	var image := Image.load_from_file(reference.path_join(mode + ".png"))
	image.convert(Image.FORMAT_RGB8)
	return image

func _check() -> void:
	var all := Rect2i(Vector2i.ZERO, SIZE)
	var geometry := Rect2i(0, 0, SIZE.x, GRADIENT.position.y)
	# The pixels Forward+'s FXAA changes: the edges.
	var fp_off := _ref("off")
	var fp_fxaa := _ref("fxaa")
	var edges: Array[Vector2i] = []
	for y in geometry.size.y:
		for x in SIZE.x:
			if absf(_value(fp_off, x, y) - _value(fp_fxaa, x, y)) > 8.0:
				edges.append(Vector2i(x, y))
	_expect(edges.size() > 200, "Forward+ FXAA changes %d edge pixels" % edges.size())

	var before := _masked(images["off"], fp_fxaa, edges)
	var after := _masked(images["fxaa"], fp_fxaa, edges)
	_expect(after < before * 0.35, "edge pixels against Forward+ FXAA: off %.1f, FXAA %.1f of 255" % [before, after])
	for mode in ["both", "post_both", "glow_both"]:
		var value := _masked(images[mode], fp_fxaa, edges)
		_expect(value < before * 0.5, "edge pixels against Forward+ FXAA, %s: %.1f" % [mode, value])
	_expect(_changed(images["off"], images["fxaa"], GRADIENT) == 0, "FXAA leaves the gradient alone")

	var off_levels := _levels(images["off"])
	# Not glow: its frame is drawn at a quarter of the range into 10 bits, so the gradient reaches the post pass in
	# 8-bit steps already, which no dither there can undo.
	for mode in ["deband", "both", "post_both", "msaa_both", "scaled_both"]:
		var levels := _levels(images[mode])
		_expect(levels > off_levels * 2, "gradient levels: off %d, %s %d" % [off_levels, mode, levels])
	var fp_columns := _columns(_ref("deband"))
	var off_error := _difference(_columns(images["off"]), fp_columns)
	var error := _difference(_columns(images["deband"]), fp_columns)
	_expect(error < off_error and error < 0.35, "gradient against Forward+ debanding: off %.3f, debanded %.3f of 255" % [off_error, error])
	# The dither is half a step either way, so no pixel moves by more than one.
	var worst := 0.0
	for y in SIZE.y:
		for x in SIZE.x:
			worst = maxf(worst, absf(_value(images["off"], x, y) - _value(images["deband"], x, y)))
	_expect(worst <= 1.01, "debanding moves a pixel by at most one step (%.0f)" % worst)
	_expect(_changed(images["off"], images["off_again"], all) == 0 and images["off"].get_data() == images["off_again"].get_data(), "both off again is the first picture")
	_expect(images["hdr_off"].get_data() == images["hdr_deband"].get_data(), "an HDR 2D viewport is not dithered")
