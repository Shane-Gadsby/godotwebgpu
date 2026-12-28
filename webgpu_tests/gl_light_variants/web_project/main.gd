extends Node3D
# Where a light first reaches objects (task 847, ../web.sh). Six materials whose shaders differ, no light on them; an omni
# and a spot light hang in view out of reach. After 4 s the omni comes down on the objects (?lights=1: on one of them),
# two seconds later the spot. window.benchEvent holds the times (performance.now()).

var cam: Camera3D
var frame := 0
var omni: OmniLight3D
var spot: SpotLight3D
var reach := 1
var t := 0.0
var step := 0

func _ready() -> void:
	reach = int(str(JavaScriptBridge.eval("new URLSearchParams(location.search).get('lights') || '6'", true)))
	cam = Camera3D.new()
	cam.position = Vector3(0, 10, 0)
	cam.rotation_degrees = Vector3(-90, 0, 0)
	add_child(cam)
	var env := WorldEnvironment.new()
	env.environment = Environment.new()
	env.environment.ambient_light_source = Environment.AMBIENT_SOURCE_COLOR
	env.environment.ambient_light_color = Color(0.3, 0.3, 0.35)
	add_child(env)
	var sun := DirectionalLight3D.new()
	sun.rotation_degrees = Vector3(-60, 30, 0)
	sun.light_energy = 0.5
	add_child(sun)
	var ball := SphereMesh.new()
	for i in 6:
		var m := StandardMaterial3D.new()
		m.albedo_color = Color.from_hsv(i / 6.0, 0.6, 0.8)
		match i:
			1: m.vertex_color_use_as_albedo = true
			2:
				m.emission_enabled = true
				m.emission = Color(0.1, 0.1, 0.1)
			3: m.rim_enabled = true
			4: m.clearcoat_enabled = true
			5: m.anisotropy_enabled = true
		var node := MeshInstance3D.new()
		node.mesh = ball
		node.material_override = m
		node.position = Vector3((i - 2.5) * 2.0, 0.5, 0)
		add_child(node)
	omni = OmniLight3D.new()
	omni.omni_range = 1.0
	omni.light_energy = 3.0
	omni.position = Vector3(-5, 5, 0)
	add_child(omni)
	spot = SpotLight3D.new()
	spot.spot_range = 1.0
	spot.light_energy = 3.0
	spot.rotation_degrees = Vector3(-90, 0, 0)
	spot.position = Vector3(5, 5, 0)
	add_child(spot)

func _event(name: String) -> void:
	JavaScriptBridge.eval("(window.benchEvent = window.benchEvent || {}).%s = performance.now()" % name, true)

func _process(delta: float) -> void:
	frame += 1
	cam.position.x = 0.0005 if frame % 2 else 0.0
	if frame < 30:
		return
	t += delta
	if step == 0 and t > 4.0:
		step = 1
		_event("omni")
		omni.omni_range = 2.0 if reach == 1 else 9.0
		omni.position = Vector3(-5, 1.5, 0) if reach == 1 else Vector3(0, 3, 0)
	elif step == 1 and t > 6.0:
		step = 2
		_event("spot")
		spot.spot_range = 3.0 if reach == 1 else 12.0
		spot.spot_angle = 45.0 if reach == 1 else 70.0
		spot.position = Vector3(5, 2.0, 0) if reach == 1 else Vector3(0, 4.5, 0)
	elif step == 2 and t > 8.0:
		step = 3
		_event("end")
