extends Node3D
# Alpha hash under temporal antialiasing (board task 1071): a still, half covering quad. Arguments after "--": --out DIR.
# Arm "none" (no temporal method): two frames must be identical. Arm "taa": once settled, the picture must be far less
# grainy than the raw hash, which it is only if the threshold changes from frame to frame.
# Prints "METRIC <arm> mean <m> std <s> changed <pixels that differ between two frames>".

var out_dir := "/tmp"


func _ready() -> void:
	var args := OS.get_cmdline_user_args()
	for i in args.size() - 1:
		if args[i] == "--out":
			out_dir = args[i + 1]
	DirAccess.make_dir_recursive_absolute(out_dir)

	var camera := Camera3D.new()
	camera.position = Vector3(0, 0, 2)
	add_child(camera)

	var quad := MeshInstance3D.new()
	var mesh := QuadMesh.new()
	mesh.size = Vector2(4, 3)
	var mat := StandardMaterial3D.new()
	mat.shading_mode = BaseMaterial3D.SHADING_MODE_UNSHADED
	mat.transparency = BaseMaterial3D.TRANSPARENCY_ALPHA_HASH
	mat.albedo_color = Color(1, 1, 1, 0.5)
	mesh.material = mat
	quad.mesh = mesh
	add_child(quad)

	for arm in ["none", "taa"]:
		get_viewport().use_taa = arm == "taa"
		for f in 60:
			await RenderingServer.frame_post_draw
		var a := get_viewport().get_texture().get_image()
		await RenderingServer.frame_post_draw
		var b := get_viewport().get_texture().get_image()
		a.save_png(out_dir.path_join("%s.png" % arm))
		_report(arm, a, b)
	print("AH_DONE")
	get_tree().quit()


func _report(arm: String, a: Image, b: Image) -> void:
	var sum := 0.0
	var sum_sq := 0.0
	var changed := 0
	var n := 0
	for y in range(a.get_height() / 4, a.get_height() * 3 / 4):
		for x in range(a.get_width() / 4, a.get_width() * 3 / 4):
			var v := a.get_pixel(x, y).srgb_to_linear().r
			sum += v
			sum_sq += v * v
			changed += 1 if a.get_pixel(x, y) != b.get_pixel(x, y) else 0
			n += 1
	var mean := sum / n
	print("METRIC %s mean %.4f std %.4f changed %d of %d" % [arm, mean, sqrt(max(sum_sq / n - mean * mean, 0.0)), changed, n])
