extends SceneTree

# The head's normals follow the posed face (ARRAY_FLAG_RECOMPUTE_SKINNED_NORMALS). For each expression the head's
# normals are rendered as colors and compared with a static mesh of the same posed vertices carrying that surface's own
# normals: pixels more than 30 degrees apart are wrong. A copy of the head without the flag must be wrong on many more,
# or the check could not see the fault.
#
#   godot --path <project> --rendering-driver vulkan -s normals_check.gd

const POSES := {
	"jawOpen": ["jawOpen"],
	"smile": ["mouthCornerPullL", "mouthCornerPullR"],
	"blink": ["eyeBlinkL", "eyeBlinkR"],
}

var failures := 0
var material := ShaderMaterial.new()


func check(ok: bool, what: String) -> void:
	print(("PASS " if ok else "FAIL ") + what)
	if not ok:
		failures += 1


# The head's surface posed on the CPU, with the area weighted normals of its triangles.
func posed_surface(arrays: Array, pose: Array[Transform3D]) -> Dictionary:
	var rest: PackedVector3Array = arrays[Mesh.ARRAY_VERTEX]
	var bones: PackedInt32Array = arrays[Mesh.ARRAY_BONES]
	var weights: PackedFloat32Array = arrays[Mesh.ARRAY_WEIGHTS]
	var normals: PackedVector3Array = arrays[Mesh.ARRAY_NORMAL]
	var indices: PackedInt32Array = arrays[Mesh.ARRAY_INDEX]
	var influences := bones.size() / rest.size()
	var first := {}
	var welded := PackedInt32Array()
	welded.resize(rest.size())
	var posed := PackedVector3Array()
	posed.resize(rest.size())
	var skinned := PackedVector3Array()
	skinned.resize(rest.size())
	for i in rest.size():
		welded[i] = first.get_or_add(rest[i], i)
		var position := Vector3()
		var normal := Vector3()
		for k in influences:
			var weight := weights[i * influences + k]
			if weight > 0.0:
				var bone: Transform3D = pose[bones[i * influences + k]]
				position += (bone * rest[i]) * weight
				normal += (bone.basis * normals[i]) * weight
		posed[i] = position
		skinned[i] = normal.normalized()
	var sums := PackedVector3Array()
	sums.resize(rest.size())
	for f in range(0, indices.size(), 3):
		var cross := (posed[indices[f + 2]] - posed[indices[f]]).cross(posed[indices[f + 1]] - posed[indices[f]])
		for k in 3:
			sums[welded[indices[f + k]]] += cross
	var surface := PackedVector3Array()
	surface.resize(rest.size())
	var wrong := 0
	for i in rest.size():
		# Not normalized(): millimeter triangles fall under its threshold.
		var sum := sums[welded[i]]
		surface[i] = sum / sum.length() if sum.length() > 0.0 else skinned[i]
		if skinned[i].dot(surface[i]) < cos(deg_to_rad(30.0)):
			wrong += 1
	var out := []
	out.resize(Mesh.ARRAY_MAX)
	out[Mesh.ARRAY_VERTEX] = posed
	out[Mesh.ARRAY_NORMAL] = surface
	out[Mesh.ARRAY_INDEX] = indices
	return { "arrays": out, "vertices_wrong_skinned": wrong }


func render(node: MeshInstance3D) -> Image:
	node.visible = true
	for i in 4:
		await process_frame
	await RenderingServer.frame_post_draw
	var image := root.get_texture().get_image()
	node.visible = false
	return image


func wrong_pixels(got: Image, want: Image) -> int:
	var count := 0
	for y in got.get_height():
		for x in got.get_width():
			var a := got.get_pixel(x, y)
			var b := want.get_pixel(x, y)
			# The background is black, which no normal encodes to.
			if a.r + a.g + a.b < 0.1 or b.r + b.g + b.b < 0.1:
				continue
			var n := Vector3(a.r, a.g, a.b) * 2.0 - Vector3.ONE
			var m := Vector3(b.r, b.g, b.b) * 2.0 - Vector3.ONE
			if n.normalized().dot(m.normalized()) < cos(deg_to_rad(30.0)):
				count += 1
	return count


func _initialize() -> void:
	run.call_deferred()


func run() -> void:
	var env := Environment.new()
	env.background_mode = Environment.BG_COLOR
	env.background_color = Color.BLACK
	var we := WorldEnvironment.new()
	we.environment = env
	root.add_child(we)
	var shader := Shader.new()
	shader.code = """shader_type spatial;
render_mode unshaded, fog_disabled;
void fragment() {
	ALBEDO = pow(normalize((INV_VIEW_MATRIX * vec4(NORMAL, 0.0)).xyz) * 0.5 + 0.5, vec3(2.2));
}"""
	material.shader = shader

	var ava: Node3D = (load("res://Ava/head.dna") as PackedScene).instantiate()
	root.add_child(ava)
	for mesh: MeshInstance3D in ava.find_children("*", "MeshInstance3D", true, false):
		mesh.visible = false
	var skeleton: Skeleton3D = ava.find_child("Skeleton3D", true, false)
	var rig: MetaHumanRig = skeleton.find_child("MetaHumanRig", true, false)
	rig.set_face_lod(0)
	var head: MeshInstance3D = skeleton.find_child("head_lod0", false, false)
	head.visibility_range_begin = 0.0
	head.visibility_range_end = 0.0
	head.material_override = material

	var arrays := head.mesh.surface_get_arrays(0)
	var unflagged := ArrayMesh.new()
	unflagged.add_surface_from_arrays(Mesh.PRIMITIVE_TRIANGLES, arrays, [], {}, Mesh.ARRAY_FLAG_USE_8_BONE_WEIGHTS)
	var plain := head.duplicate() as MeshInstance3D
	plain.mesh = unflagged
	skeleton.add_child(plain)

	var camera := Camera3D.new()
	camera.fov = 14
	root.add_child(camera)
	root.size = Vector2i(900, 900)
	var box := head.global_transform * head.mesh.get_aabb()
	var face := box.get_center() + Vector3(0, -0.02, 0)
	camera.look_at_from_position(face + Vector3(0.08, 0.0, 0.9), face)

	var pose: Array[Transform3D] = []
	var reading := [false]
	rig.modification_processed.connect(func():
		if reading[0]:
			reading[0] = false
			for i in skeleton.get_bone_count():
				pose.append(skeleton.get_bone_global_pose(i) * skeleton.get_bone_global_rest(i).affine_inverse()))

	for name: String in POSES:
		rig.reset_controls()
		for control: String in POSES[name]:
			rig.set_control("CTRL_expressions." + control, 1.0)
		for i in 3:
			await process_frame
		pose.clear()
		reading[0] = true
		rig.set_control("CTRL_expressions." + POSES[name][0], 1.0)
		for i in 3:
			await process_frame
		if pose.is_empty():
			check(false, name + ": the rig never posed the skeleton")
			continue
		var reference := posed_surface(arrays, pose)
		var mesh := ArrayMesh.new()
		mesh.add_surface_from_arrays(Mesh.PRIMITIVE_TRIANGLES, reference.arrays)
		var still := MeshInstance3D.new()
		still.mesh = mesh
		still.material_override = material
		still.visible = false
		skeleton.add_child(still)
		still.transform = head.transform
		var want := await render(still)
		var after := wrong_pixels(await render(head), want)
		var before := wrong_pixels(await render(plain), want)
		still.free()
		check(before > 300 and after * 4 < before, "%s: pixels with normals over 30 degrees off, %d skinned, %d recomputed (vertices over 30 degrees when skinned: %d)" % [name, before, after, reference.vertices_wrong_skinned])
	print("DONE failures=", failures)
	quit(1 if failures else 0)
