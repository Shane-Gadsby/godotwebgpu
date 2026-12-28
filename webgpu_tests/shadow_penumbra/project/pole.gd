extends Node3D
# Contact hardening of the sun's shadow (task 1131): a pole on a plane under a sun of a given angular size. A camera
# looks straight down at a point of the shadow, 0.1, 1 and 3 m from the pole's foot, and measures the 10% to 90% width
# of both edges of the shadow there. The expected width is that of a straight edge under a round light: a disc of
# radius r = way along the light from the edge to the floor times tan(size) blurs it over 1.37 r. The ray traced
# shadow of the same light takes size as that same half angle.
# --filter=4 and up (Soft High) traces more finely (task 1172), which the penumbra at 3 m shows; --preset=1 takes that
# quality from the cinematic preset's top tier instead.
# Args after --: --variant=cascade|clipmap|rt --size=2 --filter=2 [--preset=1] [--ground=0] [--shots=dir]

const ELEVATION := 40.0
const RADIUS := 0.15 # Of the pole: wide enough to keep an umbra at 3 m under a 2 degree sun.
const HALF_WIDTH := 0.4 # Meters of floor the camera covers to each side.
const CAMERA_HEIGHT := 1.2
const STATIONS := [0.25, 1.0, 3.0] # From the pole's axis, the first 0.1 m from its foot.
const CASCADE_TEXEL := 0.006 # Meters, the first cascade's here (100 m of shadow, 4 splits of a 4096 atlas).
const CLIPMAP_TEXEL := 0.0012 # The finest near level's.

var args := {}
var camera: Camera3D
var sun: DirectionalLight3D
var failures := 0

func arg(name: String, fallback: String) -> String:
	return args.get(name, fallback)

func material() -> StandardMaterial3D:
	var m := StandardMaterial3D.new()
	m.albedo_color = Color(0.7, 0.7, 0.7)
	m.roughness = 1.0
	m.metallic_specular = 0.0
	return m

func check(ok: bool, what: String) -> void:
	print("%s %s" % ["PASS" if ok else "FAIL", what])
	if not ok:
		failures += 1

func capture() -> Image:
	for i in 40:
		await get_tree().process_frame
	await RenderingServer.frame_post_draw
	return get_viewport().get_texture().get_image()

# Visibility across the shadow (0 dark, 1 lit), averaged over the rows within 1 cm of the station.
func profile(image: Image) -> PackedFloat32Array:
	var w := image.get_width()
	var h := image.get_height()
	var rows := int(0.01 / (2.0 * HALF_WIDTH / w))
	var result := PackedFloat32Array()
	for x in w:
		var sum := 0.0
		for y in range(h / 2 - rows, h / 2 + rows):
			sum += image.get_pixel(x, y).srgb_to_linear().g
		result.push_back(sum / (2.0 * rows))
	return result

func _ready() -> void:
	for a in OS.get_cmdline_user_args():
		if a.begins_with("--") and "=" in a:
			args[a.substr(2, a.find("=") - 2)] = a.substr(a.find("=") + 1)
	var variant := arg("variant", "cascade")
	var size := arg("size", "2").to_float()
	get_window().size = Vector2i(1280, 720)
	RenderingServer.directional_soft_shadow_filter_set_quality(arg("filter", "2").to_int())
	if arg("preset", "0") == "1":
		CinematicPreset.apply_viewport(get_viewport(), true)
		# Only its filter quality is wanted: no upscaler or debanding over the pixels measured.
		get_viewport().scaling_3d_mode = Viewport.SCALING_3D_MODE_BILINEAR
		get_viewport().use_debanding = false

	var env := Environment.new()
	env.background_mode = Environment.BG_COLOR
	env.ambient_light_source = Environment.AMBIENT_SOURCE_DISABLED
	var world := WorldEnvironment.new()
	world.environment = env
	add_child(world)
	camera = Camera3D.new()
	camera.fov = rad_to_deg(2.0 * atan(HALF_WIDTH / CAMERA_HEIGHT))
	camera.keep_aspect = Camera3D.KEEP_WIDTH
	camera.near = 0.05
	add_child(camera)
	var floor_mesh := PlaneMesh.new()
	floor_mesh.size = Vector2(200, 200)
	# Finely divided: the pancake clamps vertices nearer than the near plane, which shears a floor of two triangles.
	floor_mesh.subdivide_width = 199
	floor_mesh.subdivide_depth = 199
	var floor_instance := MeshInstance3D.new()
	floor_instance.mesh = floor_mesh
	floor_instance.material_override = material()
	if arg("ground", "1") == "0":
		floor_instance.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
	add_child(floor_instance)
	var pole_mesh := CylinderMesh.new()
	pole_mesh.height = 5.0
	pole_mesh.top_radius = RADIUS
	pole_mesh.bottom_radius = RADIUS
	var pole := MeshInstance3D.new()
	pole.mesh = pole_mesh
	pole.material_override = material()
	pole.position = Vector3(0, 2.5, 0)
	add_child(pole)
	sun = DirectionalLight3D.new()
	sun.rotation_degrees = Vector3(-ELEVATION, -90, 0) # Shadows fall towards +x.
	sun.shadow_enabled = true
	sun.light_angular_distance = size
	add_child(sun)
	if variant == "clipmap":
		if not RenderingServer.is_shadow_clipmap_supported():
			print("RESULT unsupported")
			get_tree().quit(2)
			return
		get_viewport().shadow_clipmap_quality = Viewport.SHADOW_CLIPMAP_QUALITY_HIGH
	elif variant == "rt":
		if not RenderingServer.is_raytracing_supported():
			print("RESULT unsupported")
			get_tree().quit(2)
			return
		get_viewport().raytracing_shadows = Viewport.RAYTRACING_QUALITY_ULTRA

	for station: float in STATIONS:
		# Image x runs along world z (across the shadow), image up is +x (along it).
		camera.look_at_from_position(Vector3(station, CAMERA_HEIGHT, 0), Vector3(station, 0, 0), Vector3.RIGHT)
		var image := await capture()
		var shots := arg("shots", "")
		if shots != "":
			image.save_png(shots.path_join("%s_%s_%d.png" % [variant, size, int(station * 100)]))
		var v := profile(image)
		var w := v.size()
		var lit := 0.0
		for x in range(w - 40, w):
			lit += v[x] + v[w - 1 - x]
		lit /= 80.0
		var smooth := PackedFloat32Array()
		for x in w:
			var sum := 0.0
			for k in range(-2, 3):
				sum += v[clampi(x + k, 0, w - 1)]
			smooth.push_back(sum / 5.0 / maxf(lit, 0.001))
		var penumbra := 0
		for x in w:
			if smooth[x] > 0.1 and smooth[x] < 0.9:
				penumbra += 1
		var pixel := 2.0 * HALF_WIDTH / w
		var width := penumbra * pixel / 2.0 # Two edges.
		var expected := 1.37 * station / cos(deg_to_rad(ELEVATION)) * tan(deg_to_rad(size))
		var center := 0.0
		for x in range(w / 2 - 20, w / 2 + 20):
			center += smooth[x]
		center /= 40.0
		print("POLE variant=%s size=%.1f station=%.2f expected=%.4f measured=%.4f lit=%.3f center=%.3f" % [variant, size, station, expected, width, lit, center])
		if variant == "rt":
			continue
		var what := "%s, sun %.1f deg, %.2f m from the axis: penumbra %.4f m, should be %.4f m" % [variant, size, station, width, expected]
		if station == STATIONS[0]:
			# At the contact the map's texels set the limit: under two of them is as sharp as it can be.
			var texels := 2.0 * (CASCADE_TEXEL if variant == "cascade" else CLIPMAP_TEXEL)
			check(width <= maxf(expected * 1.25, texels) and center < 0.1, what + " (or under %.3f m)" % texels)
		else:
			check(width >= expected * 0.75 and width <= expected * 1.25, what)
		# The finer trace keeps the widest penumbra within 5%, the cheaper one is 7% to 12% narrow there.
		if station == STATIONS[2] and (arg("filter", "2").to_int() >= 4 or arg("preset", "0") == "1"):
			check(absf(width - expected) <= expected * 0.05, "finer trace, " + what)
	get_tree().quit(1 if failures else 0)
