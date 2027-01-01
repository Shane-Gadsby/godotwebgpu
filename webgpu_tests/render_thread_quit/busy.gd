extends SceneTree

# Quits in the opening frames with work still going on (board task 1204). CASE:
#   tasks: more low priority WorkerThreadPool tasks queued than the pool runs at once.
#   load:  in the middle of a threaded load with sub threads.
#   shaders: a few hundred new shaders just drawn, so their pipelines are still being compiled (needs a window).
var frames := 0
var case := OS.get_environment("CASE")


func _initialize() -> void:
	if case == "tasks":
		for i in 400:
			WorkerThreadPool.add_task(OS.delay_msec.bind(5), false)
	elif case == "load":
		# A scene of its own with many meshes and materials to read back, so the load takes a while.
		var scene := Node3D.new()
		for i in 1500:
			var mesh := MeshInstance3D.new()
			var sphere := SphereMesh.new()
			sphere.material = StandardMaterial3D.new()
			mesh.mesh = sphere
			scene.add_child(mesh)
			mesh.owner = scene
		var packed := PackedScene.new()
		packed.pack(scene)
		ResourceSaver.save(packed, "res://big.tscn")
		scene.free()
		packed = null
		ResourceLoader.load_threaded_request("res://big.tscn", "", true)
	elif case == "shaders":
		var camera := Camera3D.new()
		camera.position = Vector3(0, 0, 14)
		root.add_child(camera)
		var box := BoxMesh.new()
		for i in 200:
			var shader := Shader.new()
			shader.code = "shader_type spatial;\nvoid fragment() { float a = %d.0 * 0.001; for (int i = 0; i < 4; i++) { a += sin(a * float(i) + UV.x); } ALBEDO = vec3(a, UV); }\n" % i
			var material := ShaderMaterial.new()
			material.shader = shader
			var mesh := MeshInstance3D.new()
			mesh.mesh = box
			mesh.material_override = material
			mesh.position = Vector3(i % 15 - 7, i / 15 - 7, 0)
			root.add_child(mesh)


func _process(_delta: float) -> bool:
	frames += 1
	if frames < 3:
		return false
	if case == "load":
		print("load status at quit: ", ResourceLoader.load_threaded_get_status("res://big.tscn"))
	print("QUITTING")
	return true
