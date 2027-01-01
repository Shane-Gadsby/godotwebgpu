extends SceneTree
# A detailed scene in a SubViewport at full, 0.77 and 0.5 3D resolution, with the bilinear and FSR scaling modes (board
# task 896). Writes one PNG a mode into the first argument; with a second argument (the same pictures from forward_plus)
# checks them. Unshaded and untextured, so both renderers draw the same scene: Forward+ also biases mipmaps by the scale.

const SIZE := Vector2i(640, 360)

# Mode -> scaling mode, scale, FSR sharpness, FXAA.
const BILINEAR := Viewport.SCALING_3D_MODE_BILINEAR
const FSR := Viewport.SCALING_3D_MODE_FSR
const FSR2 := Viewport.SCALING_3D_MODE_FSR2
const MODES := {
	"native": [BILINEAR, 1.0, 0.2, false],
	"native_fsr": [FSR, 1.0, 0.2, false],
	"bilinear_50": [BILINEAR, 0.5, 0.2, false],
	# Bilinear takes no notice of the sharpness.
	"bilinear_50_sharpness_0": [BILINEAR, 0.5, 0.0, false],
	"fsr_50": [FSR, 0.5, 0.2, false],
	"fsr_50_sharpest": [FSR, 0.5, 0.0, false],
	"fsr_50_soft": [FSR, 0.5, 2.0, false],
	"bilinear_77": [BILINEAR, 0.77, 0.2, false],
	"fsr_77": [FSR, 0.77, 0.2, false],
	"bilinear_50_fxaa": [BILINEAR, 0.5, 0.2, true],
	"fsr_50_fxaa": [FSR, 0.5, 0.2, true],
	"fsr2_50": [FSR2, 0.5, 0.2, false],
	"bilinear_50_again": [BILINEAR, 0.5, 0.2, false],
}

var viewport: SubViewport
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

func _unshaded(p_color: String) -> ShaderMaterial:
	var shader := Shader.new()
	shader.code = """shader_type spatial;
render_mode unshaded;
vec3 encode(vec3 srgb) {
	return OUTPUT_IS_SRGB ? srgb : mix(pow((srgb + 0.055) / 1.055, vec3(2.4)), srgb / 12.92, lessThan(srgb, vec3(0.04045)));
}
void fragment() {
	ALBEDO = encode(%s);
}
""" % p_color
	var material := ShaderMaterial.new()
	material.shader = shader
	return material

func _add(p_mesh: Mesh, p_material: Material, p_at: Vector3, p_roll := 0.0) -> void:
	var instance := MeshInstance3D.new()
	instance.mesh = p_mesh
	instance.material_override = p_material
	instance.position = p_at
	instance.rotation.z = deg_to_rad(p_roll)
	viewport.add_child(instance)

func _build() -> void:
	viewport = SubViewport.new()
	viewport.size = SIZE
	viewport.own_world_3d = true
	viewport.render_target_update_mode = SubViewport.UPDATE_ALWAYS
	root.add_child(viewport)
	var environment := Environment.new()
	environment.background_mode = Environment.BG_COLOR
	environment.background_color = Color(0.1, 0.11, 0.14)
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

	# Tiles of different colors and sizes: flat areas with edges between them.
	var box := BoxMesh.new()
	box.size = Vector3(0.34, 0.34, 0.1)
	for x in 12:
		for y in 9:
			var color := Color.from_hsv(fposmod(x * 0.19 + y * 0.31, 1.0), 0.55, 0.35 + 0.55 * fposmod(x * 0.43 + y * 0.17, 1.0))
			_add(box, _unshaded("vec3(%f, %f, %f)" % [color.r, color.g, color.b]), Vector3(-7.4 + x * 0.42, -1.8 + y * 0.42, 0.0), 8.0 * ((x + y) % 4))
	# Soft, mid-frequency detail: what sharpening brings back.
	var quad := QuadMesh.new()
	quad.size = Vector2(4.4, 4.4)
	_add(quad, _unshaded("vec3(0.45 + 0.3 * sin(length(UV - 0.5) * 190.0) + 0.1 * sin(UV.x * 90.0) * sin(UV.y * 90.0))"), Vector3(-0.1, 0.0, 0.0))
	# Thin bars at several angles.
	var bar := BoxMesh.new()
	bar.size = Vector3(2.6, 0.035, 0.035)
	var white := _unshaded("vec3(0.85)")
	var angles := [3.0, 11.0, 27.0, 45.0, 72.0, 87.0]
	for i in angles.size():
		_add(bar, white, Vector3(3.8 + (i % 2) * 2.7, 2.6 - (i / 2) * 2.6, 0.0), angles[i])

func _run() -> void:
	for mode in MODES:
		var settings: Array = MODES[mode]
		viewport.scaling_3d_mode = settings[0]
		viewport.scaling_3d_scale = settings[1]
		viewport.fsr_sharpness = settings[2]
		viewport.screen_space_aa = Viewport.SCREEN_SPACE_AA_FXAA if settings[3] else Viewport.SCREEN_SPACE_AA_DISABLED
		for i in 8:
			await process_frame
		var image := viewport.get_texture().get_image()
		image.convert(Image.FORMAT_RGB8)
		image.save_png(out.path_join(mode + ".png"))
		images[mode] = image
	if reference != "":
		_check()
		print("gl_upscale: %s" % ("FAILED" if failed else "passed"))
	quit(1 if failed else 0)

func _expect(ok: bool, text: String) -> void:
	print("%s %s" % ["ok  " if ok else "FAIL", text])
	failed = failed or not ok

# Mean difference over every channel, in 8-bit steps.
func _difference(a: Image, b: Image) -> float:
	var x := a.get_data()
	var y := b.get_data()
	var sum := 0
	for i in x.size():
		sum += absi(x[i] - y[i])
	return float(sum) / x.size()

# Mean absolute Laplacian of the green channel: how much fine contrast the picture holds.
func _detail(image: Image) -> float:
	var data := image.get_data()
	var sum := 0
	for y in range(1, SIZE.y - 1):
		for x in range(1, SIZE.x - 1):
			var i := (y * SIZE.x + x) * 3 + 1
			sum += absi(4 * data[i] - data[i - 3] - data[i + 3] - data[i - SIZE.x * 3] - data[i + SIZE.x * 3])
	return float(sum) / ((SIZE.x - 2) * (SIZE.y - 2))

func _ref(mode: String) -> Image:
	var image := Image.load_from_file(reference.path_join(mode + ".png"))
	image.convert(Image.FORMAT_RGB8)
	return image

func _same(a: String, b: String) -> bool:
	return images[a].get_data() == images[b].get_data()

func _check() -> void:
	for mode in images:
		print("     %s: detail %.2f (Forward+ %.2f), against Forward+ %.2f, against Forward+ native %.2f" % [mode, _detail(images[mode]),
				_detail(_ref(mode)), _difference(images[mode], _ref(mode)), _difference(images[mode], _ref("native"))])
	_expect(_difference(images["native"], _ref("native")) < 1.0, "full resolution is Forward+'s picture")
	_expect(_same("native", "native_fsr"), "FSR at full resolution changes nothing")
	_expect(_same("bilinear_50", "bilinear_50_sharpness_0"), "bilinear takes no sharpness")
	_expect(_same("bilinear_50", "bilinear_50_again"), "bilinear again after FSR is the first picture")
	for scale in ["50", "77"]:
		var reference_fsr := _ref("fsr_" + scale)
		var soft := _difference(images["bilinear_" + scale], reference_fsr)
		var sharp := _difference(images["fsr_" + scale], reference_fsr)
		_expect(sharp < soft * 0.9, "at 0.%s against Forward+ FSR 1: bilinear %.2f, FSR %.2f of 255" % [scale, soft, sharp])
		var more := _detail(images["fsr_" + scale]) / _detail(images["bilinear_" + scale])
		_expect(more > 1.15, "at 0.%s FSR holds %.2f times the fine contrast of bilinear" % [scale, more])
	var steps := [_detail(images["bilinear_50"]), _detail(images["fsr_50_soft"]), _detail(images["fsr_50"]), _detail(images["fsr_50_sharpest"])]
	_expect(steps[0] < steps[1] and steps[1] < steps[2] and steps[2] < steps[3], "detail by sharpness (bilinear, 2.0, 0.2, 0.0): %.2f %.2f %.2f %.2f" % steps)
	var fxaa_reference := _ref("fsr_50_fxaa")
	var fxaa_soft := _difference(images["bilinear_50_fxaa"], fxaa_reference)
	var fxaa_sharp := _difference(images["fsr_50_fxaa"], fxaa_reference)
	_expect(fxaa_sharp < fxaa_soft * 0.93, "with FXAA at 0.50 against Forward+: bilinear %.2f, FSR %.2f of 255" % [fxaa_soft, fxaa_sharp])
	_expect(_same("fsr_50", "fsr2_50"), "FSR 2 gives the same sharpened bilinear")
