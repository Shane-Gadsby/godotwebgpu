extends SceneTree
# Draws a small 3D scene for a few frames and quits. The arm (argument "plain" or "features") says whether the
# scene turns on the atmosphere, volumetric clouds, GTAO (the project setting) and film grain (a camera effect).

func _initialize() -> void:
	var arm := "plain"
	for a in OS.get_cmdline_user_args():
		arm = a
	var root := get_root()
	var camera := Camera3D.new()
	camera.position = Vector3(0, 2, 6)
	root.add_child(camera)
	var sun := DirectionalLight3D.new()
	sun.rotation_degrees = Vector3(-40, 30, 0)
	root.add_child(sun)
	var mesh := MeshInstance3D.new()
	mesh.mesh = BoxMesh.new()
	root.add_child(mesh)
	var env := Environment.new()
	env.background_mode = Environment.BG_SKY
	env.sky = Sky.new()
	env.sky.sky_material = ProceduralSkyMaterial.new()
	if arm == "features":
		env.atmosphere_enabled = true
		env.volumetric_clouds_enabled = true
		env.ssao_enabled = true
		var attributes := CameraAttributesPractical.new()
		attributes.grain_enabled = true
		camera.attributes = attributes
	var world := WorldEnvironment.new()
	world.environment = env
	root.add_child(world)
	camera.make_current()

var frames := 0

func _process(_delta: float) -> bool:
	frames += 1
	if frames == 30:
		print("DONE ", frames)
		return true
	return false
