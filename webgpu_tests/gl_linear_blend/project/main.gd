extends Node3D

# Transparency, additive blending and highlights where the Compatibility renderer's post pass runs, against Forward+
# (board task 861). Forward+ draws first; the Compatibility run gets its folder as the second argument and is judged.
# The direct_* variants have no post effect: the stock renderer keeps sRGB blending there and they are not judged,
# with rendering/gl_compatibility/linear_blending they are (board task 1037).
# Arguments: <out dir> [reference dir [judge]]. With "judge" nothing is drawn: the pictures in <out dir> are judged
# (web.mjs takes them from a WebGL 2 export, which prints them to the console).

# Centers of the quads, in world units of the orthogonal camera.
const POINTS := {"white50": Vector2(-6, 3), "red25": Vector2(-4, 3), "add": Vector2(-2, 3), "add3": Vector2(0, 3),
	"e0.5": Vector2(-6, 1), "e1": Vector2(-4, 1), "e2": Vector2(-2, 1), "e4": Vector2(0, 1), "e8": Vector2(2, 1),
	"e16": Vector2(4, 1), "e64": Vector2(6, 1), "g.01": Vector2(-6, -1), "g.06": Vector2(-2, -1), "g.2": Vector2(2, -1),
	"g1": Vector2(6, -1), "screen_white": Vector2(-6, -3), "screen_red": Vector2(-4, -3), "screen_dim": Vector2(2, -3),
	"sphere": Vector2(5, -3), "mips": Vector2(-1, -3), "background": Vector2(-7.5, 2)}
# In steps of 8 bits. The frame's float format holds 6 bits of mantissa (5 in blue), and each blended layer rounds.
const TOLERANCE := 5

var reference := ""
var failures := 0
var out := ""
var env := Environment.new()
var linear_blending := bool(ProjectSettings.get_setting("rendering/gl_compatibility/linear_blending", false))
var world: WorldEnvironment

func mat(color: Color, mode := 0, emission := 0.0, ecolor := Color.WHITE, shaded := false) -> StandardMaterial3D:
	var m := StandardMaterial3D.new()
	m.albedo_color = color
	if not shaded:
		m.shading_mode = BaseMaterial3D.SHADING_MODE_UNSHADED
	if color.a < 1.0:
		m.transparency = BaseMaterial3D.TRANSPARENCY_ALPHA
	if mode == 1:
		m.transparency = BaseMaterial3D.TRANSPARENCY_ALPHA
		m.blend_mode = BaseMaterial3D.BLEND_MODE_ADD
	if emission > 0.0:
		m.emission_enabled = true
		m.emission = ecolor
		m.emission_energy_multiplier = emission
		m.shading_mode = BaseMaterial3D.SHADING_MODE_PER_PIXEL
	return m

func quad(x: float, y: float, z: float, w: float, h: float, m: Material) -> void:
	var mi := MeshInstance3D.new()
	var q := QuadMesh.new()
	q.size = Vector2(w, h)
	mi.mesh = q
	mi.material_override = m
	mi.position = Vector3(x, y, z)
	add_child(mi)

func _ready() -> void:
	var args := OS.get_cmdline_user_args()
	if OS.has_feature("web"):
		# The page's console takes the pictures.
		out = "user://"
	else:
		out = args[0]
	if args.size() > 1:
		reference = args[1]
	if args.size() > 2 and args[2] == "judge":
		var names := Array(DirAccess.get_files_at(out))
		for file: String in names:
			judge_shot(file.get_basename(), Image.load_from_file(out.path_join(file)))
		if names.size() < 20:
			failures += 1
			printerr("only %d pictures" % names.size())
		finish()
		return
	var cam := Camera3D.new()
	cam.projection = Camera3D.PROJECTION_ORTHOGONAL
	cam.size = 9.0
	cam.position = Vector3(0, 0, 10)
	add_child(cam)
	env.background_mode = Environment.BG_COLOR
	env.background_color = Color.BLACK
	env.ambient_light_source = Environment.AMBIENT_SOURCE_DISABLED
	world = WorldEnvironment.new()
	world.environment = env
	add_child(world)
	# Row 1: 50% white, 25% red over green, additive over grey, three additive layers.
	quad(-6, 3, 0, 1.6, 1.6, mat(Color(1, 1, 1, 0.5)))
	quad(-4, 3, -1, 1.6, 1.6, mat(Color(0, 1, 0)))
	quad(-4, 3, 0, 1.6, 1.6, mat(Color(1, 0, 0, 0.25)))
	quad(-2, 3, -1, 1.6, 1.6, mat(Color(0.3, 0.3, 0.3)))
	quad(-2, 3, 0, 1.6, 1.6, mat(Color(0.3, 0.3, 0.3, 1.0), 1))
	for i in 3:
		quad(0, 3, i * 0.1, 1.6, 1.6, mat(Color(0.2, 0.1, 0.05, 1.0), 1))
	# Row 2: emissive at rising energy (the highlights).
	var i := 0
	for e in [0.5, 1.0, 2.0, 4.0, 8.0, 16.0, 64.0]:
		quad(-6 + i * 2, 1, 0, 1.6, 1.6, mat(Color.BLACK, 0, e, Color(1.0, 0.5, 0.2)))
		i += 1
	# Row 3: dark greys.
	i = 0
	for g in [0.01, 0.03, 0.06, 0.1, 0.2, 0.5, 1.0]:
		quad(-6 + i * 2, -1, 0, 1.6, 1.6, mat(Color(g, g, g)))
		i += 1
	# Row 4: a screen texture read back, halved in linear terms by the material's own math.
	var sh := Shader.new()
	sh.code = "shader_type spatial; render_mode unshaded; uniform sampler2D s : hint_screen_texture, filter_nearest; void fragment() { ALBEDO = texture(s, SCREEN_UV + vec2(0.0, -0.22)).rgb; }"
	var sm := ShaderMaterial.new()
	sm.shader = sh
	for x in [-6, -4, 2]:
		quad(x, -3, 1, 1.6, 1.6, sm)
	# A lit sphere with a bright light.
	var light := OmniLight3D.new()
	light.position = Vector3(5, -2, 2)
	light.light_energy = 4.0
	add_child(light)
	var sp := MeshInstance3D.new()
	sp.mesh = SphereMesh.new()
	sp.material_override = mat(Color(0.8, 0.6, 0.4), 0, 0.0, Color.WHITE, true)
	sp.scale = Vector3.ONE * 1.6
	sp.position = Vector3(5, -3, 0)
	add_child(sp)
	await run()
	if OS.has_feature("web"):
		print("SHOTS_DONE")
		return
	finish()

func finish() -> void:
	if reference:
		print("gl_linear_blend (linear_blending %s): " % linear_blending, "FAILED, %d colors" % failures if failures else "passed")
	get_tree().quit(1 if failures else 0)

func shot(name: String) -> void:
	for i in 8:
		await get_tree().process_frame
	await RenderingServer.frame_post_draw
	var image := get_viewport().get_texture().get_image()
	if OS.has_feature("web"):
		print("SHOT %s %s" % [name, Marshalls.raw_to_base64(image.save_png_to_buffer())])
		return
	image.save_png(out.path_join(name + ".png"))
	if reference:
		judge_shot(name, image)

func pixel(image: Image, point: String) -> Color:
	return image.get_pixelv(Vector2i(Vector2(320, 180) + POINTS[point] * Vector2(40, -40)))

func judge_shot(name: String, image: Image) -> void:
	if name == "shafts":
		return
	if not name.begins_with("direct_") or linear_blending:
		judge(name, image)
	elif name == "direct_linear" and absi(pixel(image, "white50").r8 - 127) > 2:
		# The stock renderer: 50% white over black blends in sRGB.
		failures += 1
		printerr("direct_linear white50 without linear_blending: %d, not 127" % pixel(image, "white50").r8)

func judge(name: String, image: Image) -> void:
	var expected := Image.load_from_file(reference.path_join(name + ".png"))
	for point: String in POINTS:
		var a := pixel(expected, point)
		var b := pixel(image, point)
		var difference := int(round(255.0 * maxf(maxf(absf(a.r - b.r), absf(a.g - b.g)), absf(a.b - b.b))))
		if difference > TOLERANCE:
			failures += 1
			printerr("%s %s: Forward+ %s, Compatibility %s" % [name, point, a, b])

func run() -> void:
	env.tonemap_mode = Environment.TONE_MAPPER_LINEAR
	await shot("direct_linear")
	env.tonemap_mode = Environment.TONE_MAPPER_AGX
	await shot("direct_agx")
	env.tonemap_mode = Environment.TONE_MAPPER_LINEAR
	get_viewport().msaa_3d = Viewport.MSAA_4X
	await shot("direct_msaa")
	get_viewport().msaa_3d = Viewport.MSAA_DISABLED
	get_viewport().transparent_bg = true
	await shot("direct_transparent")
	get_viewport().transparent_bg = false
	# No Environment at all.
	world.environment = null
	await shot("direct_no_environment")
	world.environment = env
	env.adjustment_enabled = true
	await shot("post_linear")
	env.tonemap_mode = Environment.TONE_MAPPER_AGX
	await shot("post_agx")
	env.tonemap_mode = Environment.TONE_MAPPER_ACES
	env.tonemap_exposure = 1.5
	await shot("post_aces")
	env.tonemap_exposure = 1.0
	env.tonemap_mode = Environment.TONE_MAPPER_FILMIC
	env.glow_enabled = true
	await shot("post_glow")
	env.glow_enabled = false
	env.adjustment_enabled = false
	env.tonemap_mode = Environment.TONE_MAPPER_AGX
	get_viewport().scaling_3d_scale = 0.75
	await shot("scaled_agx")
	get_viewport().screen_space_aa = Viewport.SCREEN_SPACE_AA_FXAA
	await shot("scaled_fxaa")
	get_viewport().screen_space_aa = Viewport.SCREEN_SPACE_AA_DISABLED
	get_viewport().msaa_3d = Viewport.MSAA_4X
	await shot("scaled_msaa")
	get_viewport().msaa_3d = Viewport.MSAA_DISABLED
	get_viewport().scaling_3d_scale = 1.0
	env.adjustment_enabled = true
	env.tonemap_mode = Environment.TONE_MAPPER_LINEAR
	get_viewport().transparent_bg = true
	await shot("post_transparent")
	get_viewport().transparent_bg = false
	env.background_mode = Environment.BG_SKY
	var sky := Sky.new()
	sky.sky_material = ProceduralSkyMaterial.new()
	env.sky = sky
	env.tonemap_mode = Environment.TONE_MAPPER_AGX
	env.adjustment_enabled = false
	await shot("direct_sky")
	env.adjustment_enabled = true
	await shot("post_sky")
	# Sharpened upscale.
	get_viewport().scaling_3d_mode = Viewport.SCALING_3D_MODE_FSR
	get_viewport().scaling_3d_scale = 0.75
	await shot("fsr")
	get_viewport().scaling_3d_mode = Viewport.SCALING_3D_MODE_BILINEAR
	get_viewport().scaling_3d_scale = 1.0
	# Light shafts and camera grain and lens, over the sky.
	var sun := DirectionalLight3D.new()
	sun.light_energy = 1.0
	sun.rotation_degrees = Vector3(10, 175, 0)
	var cam := get_viewport().get_camera_3d()
	cam.projection = Camera3D.PROJECTION_PERSPECTIVE
	cam.fov = 50.0
	sun.light_cull_mask = 0
	add_child(sun)
	sun.light_shafts_enabled = true
	env.light_shafts_enabled = true
	env.light_shafts_threshold = 0.2
	await shot("shafts")
	sun.queue_free()
	env.light_shafts_enabled = false
	cam.projection = Camera3D.PROJECTION_ORTHOGONAL
	cam.size = 9.0
	var ca := CameraAttributesPractical.new()
	ca.vignetting_enabled = true
	ca.vignetting_strength = 1.0
	get_viewport().get_camera_3d().attributes = ca
	await shot("vignette")
	get_viewport().get_camera_3d().attributes = null
	# The 2D canvas as the background.
	var layer := CanvasLayer.new()
	layer.layer = -1
	var rect := ColorRect.new()
	rect.color = Color(0.25, 0.5, 0.75)
	rect.size = Vector2(640, 360)
	layer.add_child(rect)
	add_child(layer)
	env.background_mode = Environment.BG_CANVAS
	env.background_canvas_max_layer = -1
	env.tonemap_mode = Environment.TONE_MAPPER_LINEAR
	await shot("canvas_bg")
	env.adjustment_enabled = false
	await shot("direct_canvas_bg")
	env.background_mode = Environment.BG_KEEP
	await shot("direct_keep_bg")
	env.adjustment_enabled = true
	await shot("keep_bg")
	layer.queue_free()
	env.background_mode = Environment.BG_COLOR
	env.background_color = Color(0.2, 0.4, 0.6)
	await shot("post_color_bg")
	# The screen texture by mipmap level.
	var sh := Shader.new()
	sh.code = "shader_type spatial; render_mode unshaded; uniform sampler2D s : hint_screen_texture, filter_linear_mipmap; void fragment() { ALBEDO = textureLod(s, SCREEN_UV, 6.0).rgb; }"
	var sm := ShaderMaterial.new()
	sm.shader = sh
	quad(-1, -3, 2, 3.0, 1.6, sm)
	await shot("screen_mips")
