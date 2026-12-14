extends SceneTree
# A Forward+ scene shader variant fails to compile (upstream godotengine/godot#123884; run.sh picks which one through
# GODOT_SHADER_RD_FAIL_VARIANT). Draws a lit cube with TAA off, turns TAA on (motion vectors: Forward+ enables the
# advanced shader group mid-run, compiling it from placeholders), then off again, sampling the cube's centre before
# and after.

var frame := 0
var before := Color()
var after := Color()

func _initialize() -> void:
	var root3d := Node3D.new()
	var cam := Camera3D.new()
	cam.position = Vector3(0, 0, 3)
	root3d.add_child(cam)
	var sun := DirectionalLight3D.new()
	sun.rotation_degrees = Vector3(-45, 30, 0)
	root3d.add_child(sun)
	var mesh := MeshInstance3D.new()
	mesh.mesh = BoxMesh.new()
	var mat := StandardMaterial3D.new()
	mat.albedo_color = Color(1, 0.2, 0.1)
	mesh.material_override = mat
	mesh.rotation_degrees = Vector3(20, 30, 0)
	root3d.add_child(mesh)
	root.add_child(root3d)
	RenderingServer.set_default_clear_color(Color(0, 0, 0))

func _centre() -> Color:
	var img := root.get_texture().get_image()
	return img.get_pixel(img.get_width() / 2, img.get_height() / 2)

func _process(_delta: float) -> bool:
	frame += 1
	if frame == 20:
		before = _centre()
		root.use_taa = true
	elif frame == 50:
		root.use_taa = false
	elif frame == 80:
		after = _centre()
		print("RESULT before=%s after=%s" % [before, after])
		return true
	return false
