## Cuts from a bright wall to a dark one and back under CameraAttributes auto exposure, and saves frames at set times
## after each cut to the folder after "--". With a second folder (the same frames drawn by Forward+), it checks that
## the Compatibility renderer adapts as Forward+ does. Run with --fixed-fps 60, so that both adapt by the same steps.
## In a web export, the query ?variant=<name>&phase=<frames after the cut> draws one and holds it.
extends Node

const SIZE := Vector2i(960, 540) # 540 is not a multiple of 8, so that the metering's edge blocks are partial.
const PATCH := 6 # Half size of a sampled square, in pixels.
const TOLERANCE := 4.0 # Allowed difference from Forward+, in 8-bit steps.
const GLOW_TOLERANCE := 7.0 # The two renderers' glow chains differ a little where the halo is strongest.
const SETTLE := 30 # Frames of the bright wall before the cut.
const DARK := [1, 10, 30, 90, 240] # Frames after the cut to the dark wall.
const BRIGHT := [1, 30] # Frames after the cut back.

# name -> settings on top of the plain ones.
const VARIANTS := {
	"off": {"auto": false},
	"plain": {},
	"tonemap_exposure": {"exposure": 2.0},
	"log_average": {"log": true},
	"limits": {"min_sensitivity": 100.0, "max_sensitivity": 800.0},
	"glow": {"glow": true},
	"msaa_scaled": {"msaa": true, "scale": 0.75},
}

var _viewport: SubViewport
var _world_environment: WorldEnvironment
var _wall: Array[StandardMaterial3D] = [] # One of each brightness; _level() sets them.
var _failures := 0


func _ready() -> void:
	_build()
	var args := OS.get_cmdline_user_args()
	var variants := VARIANTS.keys()
	var web_phase := -1
	if OS.has_feature("web"):
		var query = JavaScriptBridge.eval("new URLSearchParams(window.location.search).get('variant')")
		variants = [String(query) if query != null else "plain"]
		var phase = JavaScriptBridge.eval("new URLSearchParams(window.location.search).get('phase')")
		web_phase = String(phase).to_int() if phase != null else 90
	var out: String = args[0] if not args.is_empty() else "user://"
	var images := {}
	for variant: String in variants:
		_setup(VARIANTS[variant])
		_level(1.0)
		await _frames(SETTLE)
		if web_phase >= 0:
			_level(0.05)
			await _frames(web_phase)
			# Nothing draws from here, so that the screen shows that frame.
			_viewport.render_target_update_mode = SubViewport.UPDATE_DISABLED
			await _frames(3)
			JavaScriptBridge.eval("window.glState = 'ready'")
			return
		images["%s_settled" % variant] = _grab()
		for cut: Array in [["dark", 0.05, DARK], ["bright", 1.0, BRIGHT]]:
			_level(cut[1])
			var drawn := 0
			for at: int in cut[2]:
				await _frames(at - drawn)
				drawn = at
				images["%s_%s%03d" % [variant, cut[0], at]] = _grab()
	for image_name: String in images:
		(images[image_name] as Image).save_png(out.path_join(image_name + ".png"))
	if args.size() > 1:
		_check(args[1], images)
		print("gl_auto_exposure: %s" % ("PASS" if _failures == 0 else "FAIL (%d)" % _failures))
	get_tree().quit(1 if _failures > 0 else 0)


func _frames(p_count: int) -> void:
	for i in p_count:
		await RenderingServer.frame_post_draw


func _grab() -> Image:
	var image := _viewport.get_texture().get_image()
	image.convert(Image.FORMAT_RGB8)
	return image


func _setup(p_settings: Dictionary) -> void:
	var environment := Environment.new()
	environment.background_mode = Environment.BG_COLOR
	environment.background_color = Color.BLACK
	environment.ambient_light_source = Environment.AMBIENT_SOURCE_DISABLED
	environment.reflected_light_source = Environment.REFLECTION_SOURCE_DISABLED
	environment.tonemap_exposure = p_settings.get("exposure", 1.0)
	if p_settings.get("glow", false):
		environment.glow_enabled = true
		environment.glow_hdr_threshold = 0.6
	_world_environment.environment = environment
	var attributes := CameraAttributesPractical.new()
	attributes.auto_exposure_enabled = p_settings.get("auto", true)
	attributes.auto_exposure_speed = 2.0
	attributes.auto_exposure_min_sensitivity = p_settings.get("min_sensitivity", 0.0)
	attributes.auto_exposure_max_sensitivity = p_settings.get("max_sensitivity", 64000.0)
	attributes.auto_exposure_metering_log_average = p_settings.get("log", false)
	_world_environment.camera_attributes = attributes
	_viewport.msaa_3d = Viewport.MSAA_2X if p_settings.get("msaa", false) else Viewport.MSAA_DISABLED
	_viewport.scaling_3d_scale = p_settings.get("scale", 1.0)


func _build() -> void:
	_viewport = SubViewport.new()
	_viewport.size = SIZE
	_viewport.render_target_update_mode = SubViewport.UPDATE_ALWAYS
	add_child(_viewport)
	if OS.has_feature("web"):
		var screen := TextureRect.new()
		screen.texture = _viewport.get_texture()
		add_child(screen)
	_world_environment = WorldEnvironment.new()
	_viewport.add_child(_world_environment)
	var camera := Camera3D.new()
	camera.position = Vector3(0, 0, 5)
	camera.fov = 60
	_viewport.add_child(camera)
	camera.make_current()
	# Stripes of 3 and 1 times the level in the left half, to give the average something uneven, a plain right half, and a
	# black margin around them. Standard materials' emission is alike in every renderer, which shader math is not.
	for energy: float in [3.0, 1.0, 0.5]:
		var material := StandardMaterial3D.new()
		material.albedo_color = Color.BLACK
		material.metallic_specular = 0.0
		material.emission_enabled = true
		material.emission = Color(1.0, 0.8, 0.6).linear_to_srgb()
		material.set_meta("energy", energy)
		_wall.push_back(material)
	for i in 9:
		_quad(Vector2(-2.25, 2.5 - (i + 0.5) * 5.0 / 9.0), Vector2(4.5, 5.0 / 9.0), _wall[i % 2])
	_quad(Vector2(2.25, 0.0), Vector2(4.5, 5.0), _wall[2])


func _quad(p_at: Vector2, p_size: Vector2, p_material: Material) -> void:
	var quad := MeshInstance3D.new()
	quad.mesh = QuadMesh.new()
	quad.mesh.size = p_size
	quad.position = Vector3(p_at.x, p_at.y, 0)
	quad.material_override = p_material
	_viewport.add_child(quad)


func _level(p_level: float) -> void:
	for material in _wall:
		material.emission_energy_multiplier = p_level * material.get_meta("energy")


func _check(p_reference: String, p_images: Dictionary) -> void:
	# Two stripes of the left half, the right half and the margin.
	var patches := {"bright_stripe": Vector2(0.25, 0.5), "dim_stripe": Vector2(0.25, 0.45), "right": Vector2(0.72, 0.5), "margin": Vector2(0.02, 0.5)}
	for image_name: String in p_images:
		var image: Image = p_images[image_name]
		var reference := Image.load_from_file(p_reference.path_join(image_name + ".png"))
		var line := ""
		var worst := 0.0
		for patch: String in patches:
			var at := Vector2i(patches[patch] * Vector2(image.get_size()))
			var got := _mean(image, at)
			var want := _mean(reference, at)
			worst = maxf(worst, maxf(absf(got.x - want.x), maxf(absf(got.y - want.y), absf(got.z - want.z))))
			line += " %s %d/%d" % [patch, roundi(got.x), roundi(want.x)]
		var ok := worst <= (GLOW_TOLERANCE if image_name.begins_with("glow") else TOLERANCE)
		print("%s %s:%s (worst %.1f)" % ["ok  " if ok else "FAIL", image_name, line, worst])
		if not ok:
			_failures += 1


func _mean(p_image: Image, p_at: Vector2i) -> Vector3:
	var sum := Vector3.ZERO
	for y in range(-PATCH, PATCH):
		for x in range(-PATCH, PATCH):
			var color := p_image.get_pixelv(p_at + Vector2i(x, y))
			sum += Vector3(color.r, color.g, color.b)
	return sum * (255.0 / (4 * PATCH * PATCH))
