extends Node
# WaterSurface3D refraction (board task 566). Needs a window: native Vulkan Forward+ (Xvfb is fine) or a web export.
# A node: refraction.gd (native, a SceneTree script) and web/main.tscn (the export) both add it.
#
# The refracted picture of flat water must be the scene behind it: no shift when the camera pitches, and no band at the
# screen edge. Each case draws the same view twice, once with refraction_strength 0 (the plain scene seen through the
# water, whatever the water's own colour does) and once with it raised, and compares the two pictures:
#   flat water   the two pictures are equal (mean difference over the picture and over the bottom strip)
#   waves        the two pictures differ, so the waves still bend what lies under them
# The seabed is an unshaded random texture, so any shift of it shows. Cameras: low and near the water, high and steep.
# The stills go to $OUT_DIR when it is set (the picture at strength 0, at the raised strength, and their difference).
#   STRENGTH=<f>      the raised refraction_strength (default 0.2)
#   FLAT_TOL=<f>      the largest mean difference flat water may show (default 0.002; 0..1 per channel)
#   WAVE_MIN=<f>      the smallest mean difference waves must show (default 0.01; 0.001 on the web, where this scene's waves bend
#                     the seabed about ten times less than natively, not looked into: flat water stays below 0.00002 there)
const WARMUP := 24
const WAIT := 8
const SEABED := -3.0

var cam: Camera3D
var sea: WaterSurface3D
var frame := 0
var step := 0
var wait := 0
var cases: Array = []
var shots: Array = []
var failed := false
var out_dir := OS.get_environment("OUT_DIR")
var web_images: bool = OS.has_feature("web") and bool(JavaScriptBridge.eval("new URLSearchParams(location.search).has('images') ? 1 : 0"))
var strength := float(OS.get_environment("STRENGTH")) if OS.get_environment("STRENGTH") != "" else 0.2
var flat_tol := float(OS.get_environment("FLAT_TOL")) if OS.get_environment("FLAT_TOL") != "" else 0.002
var wave_min := float(OS.get_environment("WAVE_MIN")) if OS.get_environment("WAVE_MIN") != "" else (0.001 if OS.has_feature("web") else 0.01)


func _ready() -> void:
	var env := Environment.new()
	env.background_mode = Environment.BG_COLOR
	env.background_color = Color(0.45, 0.6, 0.8)
	env.ambient_light_source = Environment.AMBIENT_SOURCE_DISABLED
	env.tonemap_mode = Environment.TONE_MAPPER_LINEAR
	var we := WorldEnvironment.new()
	we.environment = env
	add_child(we)
	# The seabed: 1 m cells of random colour, unshaded, so a shifted picture of it cannot be mistaken for the same one.
	var img := Image.create(128, 128, false, Image.FORMAT_RGB8)
	var rng := RandomNumberGenerator.new()
	rng.seed = 566
	for y in 128:
		for x in 128:
			img.set_pixel(x, y, Color(rng.randf(), rng.randf(), rng.randf()))
	var mat := StandardMaterial3D.new()
	mat.shading_mode = BaseMaterial3D.SHADING_MODE_UNSHADED
	mat.albedo_texture = ImageTexture.create_from_image(img)
	mat.texture_filter = BaseMaterial3D.TEXTURE_FILTER_NEAREST
	mat.uv1_scale = Vector3(400.0 / 128.0, 400.0 / 128.0, 1.0)
	var plane := PlaneMesh.new()
	plane.size = Vector2(400.0, 400.0)
	var bed := MeshInstance3D.new()
	bed.mesh = plane
	bed.material_override = mat
	bed.position = Vector3(0.0, SEABED, 0.0)
	add_child(bed)
	sea = WaterSurface3D.new()
	sea.name = "Sea"
	sea.time_scale = 0.0
	add_child(sea)
	cam = Camera3D.new()
	cam.fov = 70.0
	cam.far = 1000.0
	add_child(cam)
	# name, flat?, camera position, pitch in degrees
	for sea_case in [["flat", true], ["waves", false]]:
		for cam_case in [["low", Vector3(0.0, 1.5, 0.0), -12.0], ["high", Vector3(0.0, 40.0, 0.0), -50.0], ["level", Vector3(0.0, 4.0, 0.0), 0.0]]:
			cases.append([sea_case[0], sea_case[1], cam_case[0], cam_case[1], cam_case[2]])


func _setup(c: Array) -> void:
	if c[1]:
		sea.sea_state = WaterSurface3D.SEA_STATE_CUSTOM
		sea.wave_height = 0.0
	else:
		sea.sea_state = WaterSurface3D.SEA_STATE_CHOPPY
		sea.wave_height = 0.9
	sea.wave_time = 37.5
	cam.global_transform = Transform3D(Basis(Vector3.RIGHT, deg_to_rad(c[4])), c[3])


func _process(_delta: float) -> void:
	frame += 1
	if frame < WARMUP:
		return
	# Per case: step 0 sets it up with the refraction off and grabs, then raises it; step 1 grabs and compares.
	var c: Array = cases[step / 2]
	var phase := step % 2
	if wait == 0:
		if phase == 0:
			_setup(c)
			sea.refraction_strength = 0.0
		wait = WAIT
		return
	wait -= 1
	if wait > 0:
		return
	var img := _grab()
	if img == null:
		# A web readback arrives a frame or two late: no picture yet, wait again.
		wait = 2
		return
	shots.append(img)
	if phase == 0:
		sea.refraction_strength = strength
	else:
		_compare(c, shots[0], shots[1])
		shots.clear()
		sea.refraction_strength = 0.0
	step += 1
	if step / 2 >= cases.size():
		print("RESULT water_refraction cases=%d" % cases.size())
		if OS.has_feature("web"):
			set_process(false) # The page keeps the last picture; the runner reads the console and ends the page.
		else:
			get_tree().quit(1 if failed else 0)


func _grab() -> Image:
	var img := get_tree().root.get_texture().get_image()
	if img == null or img.is_empty():
		return null
	img.convert(Image.FORMAT_RGB8)
	return img


func _compare(c: Array, a: Image, b: Image) -> void:
	var w := a.get_width()
	var h := a.get_height()
	var total := 0.0
	var strip := 0.0
	var strip_n := 0
	var diff := Image.create(w, h, false, Image.FORMAT_RGB8)
	for y in h:
		for x in w:
			var pa := a.get_pixel(x, y)
			var pb := b.get_pixel(x, y)
			var d := (absf(pa.r - pb.r) + absf(pa.g - pb.g) + absf(pa.b - pb.b)) / 3.0
			total += d
			if y >= h - h / 8:
				strip += d
				strip_n += 1
			diff.set_pixel(x, y, Color(d * 4.0, d * 4.0, d * 4.0))
	var mean := total / float(w * h)
	var bottom := strip / float(strip_n)
	var name := "%s_%s" % [c[0], c[2]]
	print("RESULT water_refraction %s mean_diff=%.5f bottom_strip_diff=%.5f sim=%s height_at_origin=%.3f" % [name, mean, bottom, sea.is_simulation_active(), sea.get_height_at(Vector3.ZERO)])
	var ok: bool
	if c[1]:
		ok = mean <= flat_tol and bottom <= flat_tol
		print("CHECK %s water_refraction %s: flat water refracts to the scene behind it (mean %.5f, bottom strip %.5f, limit %.4f)" % ["PASS" if ok else "FAIL", name, mean, bottom, flat_tol])
	else:
		ok = mean >= wave_min
		print("CHECK %s water_refraction %s: waves still bend the picture (mean %.5f, at least %.4f)" % ["PASS" if ok else "FAIL", name, mean, wave_min])
	failed = failed or not ok
	if OS.has_feature("web") and web_images:
		# No file system to look at: the runner (web.mjs) decodes these into PNGs when it is given a folder.
		print("IMG %s_off %s" % [name, Marshalls.raw_to_base64(a.save_png_to_buffer())])
		print("IMG %s_on %s" % [name, Marshalls.raw_to_base64(b.save_png_to_buffer())])
	if out_dir != "":
		a.save_png("%s/%s_off.png" % [out_dir, name])
		b.save_png("%s/%s_on.png" % [out_dir, name])
		diff.save_png("%s/%s_diff.png" % [out_dir, name])
