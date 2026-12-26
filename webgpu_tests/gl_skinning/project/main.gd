# Skinned characters driven straight through the RenderingServer, so every pose is known and can be rebuilt on the CPU.
# The page's query picks what is drawn (see ../run.mjs):
#   mode=count&n=20        20 characters, every skeleton posed anew each frame.
#   mode=shot&case=w4      a still pose; with bake=1 the same pose as static meshes skinned here in GDScript.
# rings= and segments= set the vertex count of a character.
extends Node

const BONE_COUNTS := [4, 90, 4, 200] # Skeletons of several sizes, so most do not start at the top of the shared texture.
const BLEND := 0.7

var query := {}
var mode := "count"
var case_name := "w4"
var bake := false
var rings := 16
var segments := 16
var skeletons: Array[RID] = []
var counts: Array[int] = []
var frame := 0
var meshes := {}


func _ready() -> void:
	var search := str(JavaScriptBridge.eval("location.search")) if OS.has_feature("web") else ""
	for part in search.trim_prefix("?").split("&", false):
		query[part.get_slice("=", 0)] = part.get_slice("=", 1)
	mode = query.get("mode", mode)
	case_name = query.get("case", case_name)
	bake = query.get("bake", "0") == "1"
	rings = int(query.get("rings", str(rings)))
	segments = int(query.get("segments", str(segments)))
	var n := int(query.get("n", "20" if mode == "count" else "12"))
	if case_name == "canvas":
		_build_canvas(n)
	else:
		_build_3d(n)


func _process(_delta: float) -> void:
	frame += 1
	if mode == "count":
		for i in skeletons.size():
			_pose(i, frame * 0.05)
	if frame == 10 and OS.has_feature("web"):
		JavaScriptBridge.eval("window.__ready = true")


func _angles(i: int, phase: float) -> Array[float]:
	var a: Array[float] = []
	for k in 4:
		a.append(0.45 * sin(phase + k * 1.3 + i * 0.7))
	return a


# The four bones that the vertices use, as transforms from the rest pose.
func _bone_transforms(i: int, phase: float) -> Array[Transform3D]:
	var out: Array[Transform3D] = []
	var parent := Transform3D()
	var angles := _angles(i, phase)
	for k in 4:
		var pivot := Vector3(0, -1.0 + 0.5 * k, 0)
		var axis := Vector3(0, 0, 1) if k % 2 == 0 else Vector3(1, 0, 0)
		var local := Transform3D(Basis(axis, angles[k]) * Basis(Vector3.UP, angles[k] * 0.8), pivot) * Transform3D(Basis(), -pivot)
		parent = parent * local
		out.append(parent)
	return out


func _bone_transforms_2d(i: int, phase: float) -> Array[Transform2D]:
	var out: Array[Transform2D] = []
	var parent := Transform2D()
	var angles := _angles(i, phase)
	for k in 4:
		var pivot := Vector2(0, -60.0 + 30.0 * k)
		parent = parent * Transform2D(angles[k], pivot) * Transform2D(0.0, -pivot)
		out.append(parent)
	return out


func _pose(i: int, phase: float) -> void:
	var first: int = counts[i] - 4
	if case_name == "canvas":
		var t2 := _bone_transforms_2d(i, phase)
		for k in 4:
			RenderingServer.skeleton_bone_set_transform_2d(skeletons[i], first + k, t2[k])
		return
	var t := _bone_transforms(i, phase)
	for k in 4:
		RenderingServer.skeleton_bone_set_transform(skeletons[i], first + k, t[k])


# Skeletons with holes between them, one of them resized after its first use.
func _make_skeletons(n: int, two_d: bool) -> void:
	var dummies: Array[RID] = []
	for i in 16:
		var d := RenderingServer.skeleton_create()
		RenderingServer.skeleton_allocate_data(d, 7 + (i % 5) * 40, two_d)
		dummies.append(d)
	for i in range(0, 16, 2):
		RenderingServer.free_rid(dummies[i])
	for i in n:
		var s := RenderingServer.skeleton_create()
		counts.append(BONE_COUNTS[i % BONE_COUNTS.size()])
		RenderingServer.skeleton_allocate_data(s, 4 if i % 3 == 0 else counts[i], two_d)
		RenderingServer.skeleton_allocate_data(s, counts[i], two_d)
		skeletons.append(s)
		_pose(i, 1.0)


func _tube(first_bone: int, pose: Array[Transform3D], blend: float) -> ArrayMesh:
	var eight := case_name == "w8"
	var tangents := case_name != "notangent"
	var positions := PackedVector3Array()
	var normals := PackedVector3Array()
	var tangent_data := PackedFloat32Array()
	var uvs := PackedVector2Array()
	var bones := PackedInt32Array()
	var weights := PackedFloat32Array()
	var indices := PackedInt32Array()
	var deltas := PackedVector3Array()
	for r in rings + 1:
		var y := -1.0 + 2.0 * r / rings
		var t := clampf((y + 1.0) / 0.5 - 0.5, 0.0, 3.0)
		var b0 := mini(int(t), 2)
		var f := t - b0
		for s in segments + 1:
			var a := TAU * s / segments
			var normal := Vector3(cos(a), 0, sin(a))
			var tangent := Vector3(-sin(a), 0, cos(a))
			var delta := normal * 0.15 * sin(PI * r / rings)
			var p := normal * 0.28 + Vector3(0, y, 0) + delta * blend
			var vn := normal
			var vt := tangent
			if not pose.is_empty():
				var m0 := pose[b0].basis
				var m1 := pose[b0 + 1].basis
				p = (pose[b0] * p) * (1.0 - f) + (pose[b0 + 1] * p) * f
				vn = ((m0 * normal) * (1.0 - f) + (m1 * normal) * f).normalized()
				vt = ((m0 * tangent) * (1.0 - f) + (m1 * tangent) * f).normalized()
			positions.append(p)
			normals.append(vn)
			tangent_data.append_array([vt.x, vt.y, vt.z, -1.0 if s % 8 < 4 else 1.0])
			uvs.append(Vector2(4.0 * s / segments, 6.0 * r / rings))
			deltas.append(delta)
			var i0 := first_bone + b0
			if eight:
				# Half of each weight in the second set, in the other order.
				bones.append_array([i0, i0 + 1, i0, i0, i0 + 1, i0, i0, i0])
				weights.append_array([(1.0 - f) / 2, f / 2, 0, 0, f / 2, (1.0 - f) / 2, 0, 0])
			else:
				bones.append_array([i0, i0 + 1, i0, i0])
				weights.append_array([1.0 - f, f, 0, 0])
	for r in rings:
		for s in segments:
			var v := r * (segments + 1) + s
			indices.append_array([v, v + 1, v + segments + 1, v + 1, v + segments + 2, v + segments + 1])
	var arrays := []
	arrays.resize(Mesh.ARRAY_MAX)
	arrays[Mesh.ARRAY_VERTEX] = positions
	arrays[Mesh.ARRAY_NORMAL] = normals
	if tangents:
		arrays[Mesh.ARRAY_TANGENT] = tangent_data
	arrays[Mesh.ARRAY_TEX_UV] = uvs
	arrays[Mesh.ARRAY_INDEX] = indices
	var flags := 0
	if pose.is_empty():
		arrays[Mesh.ARRAY_BONES] = bones
		arrays[Mesh.ARRAY_WEIGHTS] = weights
		if eight:
			flags = Mesh.ARRAY_FLAG_USE_8_BONE_WEIGHTS
	var mesh := ArrayMesh.new()
	var shapes := []
	if pose.is_empty() and case_name.begins_with("blend"):
		mesh.add_blend_shape("bulge")
		mesh.add_blend_shape("bulge_again")
		var shape := []
		shape.resize(Mesh.ARRAY_MAX)
		shape[Mesh.ARRAY_NORMAL] = normals
		shape[Mesh.ARRAY_TANGENT] = tangent_data
		shapes = [shape, shape]
		mesh.blend_shape_mode = Mesh.BLEND_SHAPE_MODE_NORMALIZED
		var target := PackedVector3Array()
		for i in positions.size():
			target.append(positions[i] + deltas[i])
		shape[Mesh.ARRAY_VERTEX] = target
	mesh.add_surface_from_arrays(Mesh.PRIMITIVE_TRIANGLES, arrays, shapes, {}, flags)
	return mesh


func _material() -> StandardMaterial3D:
	var material := StandardMaterial3D.new()
	material.albedo_color = Color(0.8, 0.6, 0.4)
	material.roughness = 0.4
	if case_name != "w4_plain" and case_name != "notangent":
		var image := Image.create_empty(32, 32, false, Image.FORMAT_RGB8)
		for y in 32:
			for x in 32:
				var d := Vector2((x % 16) - 7.5, (y % 16) - 7.5) / 8.0
				d = d.limit_length(0.8)
				image.set_pixel(x, y, Color(0.5 + d.x * 0.5, 0.5 + d.y * 0.5, 0.5 + 0.5 * sqrt(1.0 - d.length_squared())))
		material.normal_enabled = true
		material.normal_texture = ImageTexture.create_from_image(image)
	return material


func _build_3d(n: int) -> void:
	var world := Node3D.new()
	add_child(world)
	var columns := ceili(sqrt(n * 16.0 / 9.0))
	var rows := ceili(float(n) / columns)
	var camera := Camera3D.new()
	camera.projection = Camera3D.PROJECTION_ORTHOGONAL
	camera.size = maxf(rows * 2.4, columns * 2.0 * 9.0 / 16.0)
	camera.position = Vector3(0, 0, 20)
	world.add_child(camera)
	var sun := DirectionalLight3D.new()
	sun.rotation = Vector3(-0.6, 0.7, 0)
	world.add_child(sun)
	_make_skeletons(n, false)
	var material := _material()
	for i in n:
		var instance := MeshInstance3D.new()
		instance.material_override = material
		instance.position = Vector3((i % columns - (columns - 1) * 0.5) * 2.0, (i / columns - (rows - 1) * 0.5) * -2.4, 0)
		var first: int = counts[i] - 4
		var blend := BLEND if case_name.begins_with("blend") else 0.0
		if bake:
			var pose: Array[Transform3D] = _bone_transforms(i, 1.0)
			if case_name == "blend_only":
				pose.fill(Transform3D())
			instance.mesh = _tube(first, pose, blend)
		else:
			if not meshes.has(first):
				meshes[first] = _tube(first, [], 0.0)
			instance.mesh = meshes[first]
			instance.custom_aabb = AABB(Vector3(-2, -2, -2), Vector3(4, 4, 4))
		world.add_child(instance)
		if not bake:
			if case_name != "blend_only":
				RenderingServer.instance_attach_skeleton(instance.get_instance(), skeletons[i])
			if case_name.begins_with("blend"):
				# Two shapes, so there is a pass through the blend shape buffers before the last one.
				instance.set_blend_shape_value(0, BLEND / 2)
				instance.set_blend_shape_value(1, BLEND / 2)


func _strip(first_bone: int, pose: Array[Transform2D]) -> ArrayMesh:
	var positions := PackedVector2Array()
	var colors := PackedColorArray()
	var bones := PackedInt32Array()
	var weights := PackedFloat32Array()
	var indices := PackedInt32Array()
	for r in rings + 1:
		var y := -60.0 + 120.0 * r / rings
		var t := clampf((y + 60.0) / 30.0 - 0.5, 0.0, 3.0)
		var b0 := mini(int(t), 2)
		var f := t - b0
		for s in 3:
			var p := Vector2((s - 1) * 14.0, y)
			if not pose.is_empty():
				p = (pose[b0] * p) * (1.0 - f) + (pose[b0 + 1] * p) * f
			positions.append(p)
			colors.append(Color(s * 0.5, float(r) / rings, 0.6))
			var i0 := first_bone + b0
			bones.append_array([i0, i0 + 1, i0, i0])
			weights.append_array([1.0 - f, f, 0, 0])
	for r in rings:
		for s in 2:
			var v := r * 3 + s
			indices.append_array([v, v + 1, v + 3, v + 1, v + 4, v + 3])
	var arrays := []
	arrays.resize(Mesh.ARRAY_MAX)
	arrays[Mesh.ARRAY_VERTEX] = positions
	arrays[Mesh.ARRAY_COLOR] = colors
	arrays[Mesh.ARRAY_INDEX] = indices
	if pose.is_empty():
		arrays[Mesh.ARRAY_BONES] = bones
		arrays[Mesh.ARRAY_WEIGHTS] = weights
	var mesh := ArrayMesh.new()
	mesh.add_surface_from_arrays(Mesh.PRIMITIVE_TRIANGLES, arrays)
	return mesh


func _build_canvas(n: int) -> void:
	_make_skeletons(n, true)
	var parent := Node2D.new()
	add_child(parent)
	for i in n:
		var item := RenderingServer.canvas_item_create()
		RenderingServer.canvas_item_set_parent(item, parent.get_canvas_item())
		var at := Transform2D(0.0, Vector2(60 + (i % 6) * 100, 90 + (i / 6) * 170))
		RenderingServer.canvas_item_set_transform(item, at)
		var first: int = counts[i] - 4
		var mesh: ArrayMesh
		if bake:
			mesh = _strip(first, _bone_transforms_2d(i, 1.0))
		else:
			if not meshes.has(first):
				meshes[first] = _strip(first, [])
			mesh = meshes[first]
			RenderingServer.skeleton_set_base_transform_2d(skeletons[i], at)
			RenderingServer.canvas_item_attach_skeleton(item, skeletons[i])
		meshes["keep%d" % i] = mesh
		RenderingServer.canvas_item_add_mesh(item, mesh.get_rid())
