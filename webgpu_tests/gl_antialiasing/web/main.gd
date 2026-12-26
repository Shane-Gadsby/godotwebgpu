## Page query ?mode=<key of MODES> (natively: -- <mode> [png]): boxes and thin bars over a dark gradient sky, with FXAA and debanding off and on, for
## count.mjs and timing.
extends Node3D

const FRAMES := 60

# Mode -> FXAA, debanding, adjustments (which make the post pass tonemap).
const MODES := {
	"off": [false, false, false],
	"fxaa": [true, false, false],
	"deband": [false, true, false],
	"both": [true, true, false],
	"post_off": [false, false, true],
	"post_fxaa": [true, false, true],
	"post_both": [true, true, true],
}

var _frame := 0


func _ready() -> void:
	var mode := "off"
	if OS.has_feature("web"):
		var query = JavaScriptBridge.eval("new URLSearchParams(window.location.search).get('mode')")
		if query != null:
			mode = String(query)
	elif not OS.get_cmdline_user_args().is_empty():
		mode = OS.get_cmdline_user_args()[0]
	var settings: Array = MODES[mode]
	get_viewport().screen_space_aa = Viewport.SCREEN_SPACE_AA_FXAA if settings[0] else Viewport.SCREEN_SPACE_AA_DISABLED
	get_viewport().use_debanding = settings[1]
	var sky_material := ProceduralSkyMaterial.new()
	sky_material.use_debanding = false
	sky_material.sky_top_color = Color(0.01, 0.01, 0.03)
	sky_material.sky_horizon_color = Color(0.13, 0.11, 0.14)
	sky_material.ground_horizon_color = Color(0.13, 0.11, 0.14)
	sky_material.sun_angle_max = 0.0
	var environment := Environment.new()
	environment.background_mode = Environment.BG_SKY
	environment.sky = Sky.new()
	environment.sky.sky_material = sky_material
	environment.ambient_light_source = Environment.AMBIENT_SOURCE_COLOR
	environment.ambient_light_color = Color(0.7, 0.75, 0.8)
	environment.reflected_light_source = Environment.REFLECTION_SOURCE_DISABLED
	environment.adjustment_enabled = settings[2]
	var world := WorldEnvironment.new()
	world.environment = environment
	add_child(world)
	var camera := Camera3D.new()
	camera.position = Vector3(0, 5, 11)
	camera.rotation_degrees = Vector3(-14, 0, 0)
	add_child(camera)
	var sun := DirectionalLight3D.new()
	sun.rotation_degrees = Vector3(-50, 30, 0)
	add_child(sun)
	_box(Vector3(0, -0.25, 0), Vector3(30, 0.5, 30), Color(0.8, 0.8, 0.8))
	for x in range(-7, 8):
		for z in range(-7, 5):
			var height := 0.3 + fposmod(x * 0.37 + z * 0.61, 1.0) * 1.2
			_box(Vector3(x * 1.1, height * 0.5, z * 1.1), Vector3(0.7, height, 0.7), Color.from_hsv(fposmod(x * 0.13 + z * 0.07, 1.0), 0.3, 0.9))
	# Thin geometry against the sky: poles and slanted wires.
	for i in range(-6, 7):
		_box(Vector3(i * 1.3, 3.0, -8.0), Vector3(0.03, 6.0, 0.03), Color(0.9, 0.9, 0.9))
		var wire := _box(Vector3(i * 1.3, 4.0, -8.0), Vector3(1.6, 0.02, 0.02), Color(0.9, 0.9, 0.9))
		wire.rotation_degrees.z = 4.0 + 6.0 * absf(i)


func _box(p_at: Vector3, p_size: Vector3, p_color: Color) -> MeshInstance3D:
	var instance := MeshInstance3D.new()
	var mesh := BoxMesh.new()
	mesh.size = p_size
	var material := StandardMaterial3D.new()
	material.albedo_color = p_color
	mesh.material = material
	instance.mesh = mesh
	instance.position = p_at
	add_child(instance)
	return instance


func _process(_delta: float) -> void:
	_frame += 1
	if _frame != FRAMES:
		return
	if OS.has_feature("web"):
		JavaScriptBridge.eval("window.glState = 'ready'")
	elif OS.get_cmdline_user_args().size() > 1:
		# A picture for comparing by eye: -- <mode> <png>
		get_viewport().get_texture().get_image().save_png(OS.get_cmdline_user_args()[1])
		get_tree().quit()
