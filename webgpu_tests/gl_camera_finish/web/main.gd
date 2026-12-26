## Page query ?mode=<key of MODES>: a lit scene with camera finish settings, for count.mjs and timing.
extends Node3D

const FRAMES := 60

# Mode -> noise reduction strength (0 off), sharpening radius (0 off), zebras.
const MODES := {
	"off": [0.0, 0.0, false],
	"nr1": [1.0, 0.0, false],
	"nr4": [4.0, 0.0, false],
	"sharp05": [0.0, 0.5, false],
	"sharp1": [0.0, 1.0, false],
	"sharp2": [0.0, 2.0, false],
	"both": [1.0, 1.0, false],
	"all": [1.0, 1.0, true],
	"zebras": [0.0, 0.0, true],
}

var _frame := 0


func _ready() -> void:
	var mode := "both"
	if OS.has_feature("web"):
		var query = JavaScriptBridge.eval("new URLSearchParams(window.location.search).get('mode')")
		if query != null:
			mode = String(query)
	var environment := Environment.new()
	environment.background_mode = Environment.BG_COLOR
	environment.background_color = Color(0.3, 0.4, 0.6)
	environment.ambient_light_source = Environment.AMBIENT_SOURCE_COLOR
	environment.ambient_light_color = Color(0.7, 0.75, 0.8)
	var world := WorldEnvironment.new()
	world.environment = environment
	add_child(world)
	var camera := Camera3D.new()
	camera.position = Vector3(0, 6, 10)
	camera.rotation_degrees = Vector3(-30, 0, 0)
	var settings: Array = MODES[mode]
	if settings[0] > 0.0 or settings[1] > 0.0:
		var attributes := CameraAttributesPractical.new()
		attributes.noise_reduction_enabled = settings[0] > 0.0
		attributes.noise_reduction_strength = maxf(settings[0], 0.01)
		attributes.sharpening_enabled = settings[1] > 0.0
		attributes.sharpening_radius = maxf(settings[1], 0.01)
		camera.attributes = attributes
	camera.monitoring_visible_in_output = true
	camera.monitoring_zebras_enabled = settings[2]
	add_child(camera)
	var sun := DirectionalLight3D.new()
	sun.rotation_degrees = Vector3(-50, 30, 0)
	add_child(sun)
	_box(Vector3(0, -0.25, 0), Vector3(30, 0.5, 30), Color(0.8, 0.8, 0.8))
	for x in range(-7, 8):
		for z in range(-7, 5):
			var height := 0.3 + fposmod(x * 0.37 + z * 0.61, 1.0) * 1.2
			_box(Vector3(x * 1.1, height * 0.5, z * 1.1), Vector3(0.7, height, 0.7), Color.from_hsv(fposmod(x * 0.13 + z * 0.07, 1.0), 0.3, 0.9))


func _box(p_at: Vector3, p_size: Vector3, p_color: Color) -> void:
	var instance := MeshInstance3D.new()
	var mesh := BoxMesh.new()
	mesh.size = p_size
	var material := StandardMaterial3D.new()
	material.albedo_color = p_color
	mesh.material = material
	instance.mesh = mesh
	instance.position = p_at
	add_child(instance)


func _process(_delta: float) -> void:
	_frame += 1
	if _frame == FRAMES and OS.has_feature("web"):
		JavaScriptBridge.eval("window.glState = 'ready'")
