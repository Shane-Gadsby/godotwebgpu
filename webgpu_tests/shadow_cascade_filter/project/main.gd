extends Node3D
# A sun over a long ground plane with posts in every split, task 862. On the web, window.__config (JSON: splits, blend, quality) sets
# the sun up and "APPLIED <json>" is printed once it has been drawn. Natively, the user arguments are the same three, then
# "turn" for a camera that pans, for --write-movie and pictures.

var sun: DirectionalLight3D
var camera: Camera3D
var applied := ""
var waited := 0
var turning := false
var time := 0.0


func _ready() -> void:
	var env := WorldEnvironment.new()
	env.environment = Environment.new()
	env.environment.background_mode = Environment.BG_COLOR
	env.environment.background_color = Color(0, 0, 0)
	env.environment.ambient_light_source = Environment.AMBIENT_SOURCE_COLOR
	env.environment.ambient_light_color = Color(0.2, 0.22, 0.28)
	add_child(env)

	sun = DirectionalLight3D.new()
	sun.rotation_degrees = Vector3(-35, 40, 0)
	sun.shadow_enabled = true
	sun.directional_shadow_max_distance = 80.0
	add_child(sun)

	camera = Camera3D.new()
	camera.position = Vector3(0, 6, 8)
	camera.rotation_degrees = Vector3(-18, 0, 0)
	camera.far = 300.0
	add_child(camera)

	var ground := MeshInstance3D.new()
	var plane := PlaneMesh.new()
	plane.size = Vector2(400, 400)
	ground.mesh = plane
	add_child(ground)
	var post := BoxMesh.new()
	post.size = Vector3(0.6, 3, 0.6)
	var rail := BoxMesh.new()
	rail.size = Vector3(0.25, 0.25, 110)
	for x in range(-6, 7):
		for z in range(0, 16):
			var box := MeshInstance3D.new()
			box.mesh = post
			box.position = Vector3(x * 5.0 + (z % 2) * 2.0, 1.5, 2.0 - z * 6.0)
			add_child(box)
	for x in [-9.0, -3.0, 3.0, 9.0]:
		var bar := MeshInstance3D.new()
		bar.mesh = rail
		bar.position = Vector3(x, 2.2, -47)
		add_child(bar)

	var args := OS.get_cmdline_user_args()
	if args.size() >= 3:
		configure(int(args[0]), int(args[1]) != 0, int(args[2]))
		turning = args.has("turn")


func configure(splits: int, blend: bool, quality: int) -> void:
	sun.directional_shadow_mode = DirectionalLight3D.SHADOW_PARALLEL_4_SPLITS if splits == 4 else (
			DirectionalLight3D.SHADOW_PARALLEL_2_SPLITS if splits == 2 else DirectionalLight3D.SHADOW_ORTHOGONAL)
	sun.directional_shadow_blend_splits = blend
	RenderingServer.directional_soft_shadow_filter_set_quality(quality)


func _process(delta: float) -> void:
	if turning:
		time += delta
		camera.rotation_degrees.y = sin(time * 0.8) * 30.0
	if not OS.has_feature("web"):
		return
	var wanted := str(JavaScriptBridge.eval("window.__config || ''", true))
	if wanted == "":
		return
	if wanted != applied:
		applied = wanted
		waited = 0
		var c: Dictionary = JSON.parse_string(wanted)
		configure(int(c.splits), bool(c.blend), int(c.quality))
	waited += 1
	if waited == 40:
		print("APPLIED ", applied)
