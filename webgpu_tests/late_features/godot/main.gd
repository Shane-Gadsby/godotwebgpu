extends Node3D
# A floor seen from above, lit by weak ambient light only. Each step shows or hides one thing the colour pass compiles its code out for
# while the scene has none. On the web the page moves on with the space bar; a native run is given a folder after "--" and moves on alone.
const STEPS := ["base", "omni", "spot_in_hold", "spot_after_hold", "decal", "probe", "fog", "end"]
var step := 0
var frames := 0
var out_dir := ""
var env := Environment.new()
var omni := OmniLight3D.new()
var spot := SpotLight3D.new()
var decal := Decal.new()
var probe := ReflectionProbe.new()


func _ready() -> void:
	Engine.max_fps = 60
	var args := OS.get_cmdline_user_args()
	if args.size() > 0:
		out_dir = args[0]
	env.background_mode = Environment.BG_COLOR
	env.background_color = Color.BLACK
	env.ambient_light_source = Environment.AMBIENT_SOURCE_COLOR
	env.ambient_light_color = Color.WHITE
	env.ambient_light_energy = 0.1
	env.reflected_light_source = Environment.REFLECTION_SOURCE_DISABLED
	env.fog_light_color = Color(0.0, 0.0, 1.0)
	env.fog_density = 0.15
	var world := WorldEnvironment.new()
	world.environment = env
	add_child(world)
	var camera := Camera3D.new()
	camera.projection = Camera3D.PROJECTION_ORTHOGONAL
	camera.size = 9.0
	camera.position = Vector3(0, 10, 0)
	camera.rotation_degrees.x = -90
	add_child(camera)
	_plane(Vector2(16, 9), Vector3.ZERO, Color(0.8, 0.8, 0.8), 0.0, 1.0)
	_plane(Vector2(3, 3), Vector3(6, 0.01, 0), Color.WHITE, 1.0, 0.0)
	var ceiling := _plane(Vector2(60, 60), Vector3(0, 14, 0), Color.BLACK, 0.0, 1.0)
	var red: StandardMaterial3D = ceiling.material_override
	red.emission_enabled = true
	red.emission = Color.RED
	red.cull_mode = BaseMaterial3D.CULL_DISABLED
	omni.position = Vector3(-6, 1, 0)
	omni.light_energy = 4.0
	omni.omni_range = 2.0
	spot.position = Vector3(-2, 2, 0)
	spot.rotation_degrees.x = -90
	spot.light_energy = 8.0
	spot.spot_range = 4.0
	spot.spot_angle = 30.0
	decal.position = Vector3(2, 0, 0)
	decal.size = Vector3(2, 2, 2)
	var image := Image.create(8, 8, false, Image.FORMAT_RGBA8)
	image.fill(Color(0.0, 1.0, 0.0))
	decal.texture_albedo = ImageTexture.create_from_image(image)
	probe.position = Vector3(6, 1, 0)
	probe.size = Vector3(4, 4, 4)
	probe.max_distance = 50.0
	for thing: Node3D in [omni, spot, decal, probe]:
		thing.visible = false
		add_child(thing)
	print("STEP base")


func _plane(size: Vector2, at: Vector3, color: Color, metallic: float, roughness: float) -> MeshInstance3D:
	var mesh := PlaneMesh.new()
	mesh.size = size
	var material := StandardMaterial3D.new()
	material.albedo_color = color
	material.metallic = metallic
	material.roughness = roughness
	var node := MeshInstance3D.new()
	node.mesh = mesh
	node.material_override = material
	node.position = at
	add_child(node)
	return node


func _process(_delta: float) -> void:
	if out_dir == "" or step >= STEPS.size() - 1:
		return
	frames += 1
	# The step inside the hold must be over before the hold is.
	if frames == (60 if STEPS[step] == "spot_in_hold" else 150):
		get_viewport().get_texture().get_image().save_png(out_dir.path_join(STEPS[step] + ".png"))
		_next()
		if step == STEPS.size() - 1:
			get_tree().quit()


func _unhandled_key_input(event: InputEvent) -> void:
	if event.is_pressed() and not event.is_echo():
		_next()


func _next() -> void:
	step += 1
	frames = 0
	match STEPS[step]:
		"omni":
			omni.visible = true
		"spot_in_hold":
			omni.visible = false
			spot.visible = true
		"decal":
			spot.visible = false
			decal.visible = true
		"probe":
			decal.visible = false
			probe.visible = true
		"fog":
			probe.visible = false
			env.fog_enabled = true
	print("STEP ", STEPS[step])
