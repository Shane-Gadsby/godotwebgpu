# Meshes with blend shapes, some of them skinned, whose every weight and pose is known and can be rebuilt on the CPU.
# The page's query (or the Q environment variable natively) picks what is drawn (see ../run.mjs):
#   mode=count&n=4&shapes=8&moving=1   4 instances with 8 active shapes, weights changing every frame; with moving=0 the
#                                      same weights are set again every frame. skin=1 adds a skeleton, posed once.
#   mode=shot&case=norm                a still pose; with bake=1 the same pose as static meshes computed here in GDScript.
# rings= and segments= set the vertex count of a mesh.
extends Node

var query := {}
var mode := "count"
var case_name := "norm"
var bake := false
var rings := 16
var segments := 16
var shape_count := 8
var moving := true
var skin := false
var frame := 0
# Native timing (count mode): frames left out, then frames measured.
const WARMUP := 120
const FRAMES := 600
var sum := {"frame": 0.0, "cpu": 0.0, "gpu": 0.0}
var last_usec := 0
var instances: Array[MeshInstance3D] = []
var skeletons: Array[RID] = []
var keep := []
var given_shapes := []


func _ready() -> void:
	var search := str(JavaScriptBridge.eval("location.search")) if OS.has_feature("web") else OS.get_environment("Q")
	for part in search.trim_prefix("?").split("&", false):
		query[part.get_slice("=", 0)] = part.get_slice("=", 1)
	mode = query.get("mode", mode)
	case_name = query.get("case", case_name)
	bake = query.get("bake", "0") == "1"
	rings = int(query.get("rings", str(rings)))
	segments = int(query.get("segments", str(segments)))
	moving = query.get("moving", "1") == "1"
	skin = query.get("skin", "0") == "1"
	if mode == "shot":
		skin = case_name in ["skin", "skin8", "update_bones"]
		# 300 of these 400 are active, past what the skinning shader takes in uniforms (256).
		shape_count = 400 if case_name == "many" else 8
	shape_count = int(query.get("shapes", str(shape_count)))
	if mode == "readback":
		_readback()
	elif case_name == "canvas":
		_build_canvas()
	else:
		_build_3d(int(query.get("n", "4" if mode == "count" else "6")))


# The weight of a shape in the final pose. One is negative, and every fourth is zero while there are others.
func _weight(i: int) -> float:
	if case_name == "zero" or (mode == "shot" and shape_count > 1 and i % 4 == 3):
		return 0.0
	var w := 1.6 / shape_count * (1.0 + 0.5 * sin(i * 2.1))
	return -w if i == 2 else w


func _relative() -> bool:
	return case_name == "rel"


func _set_weights(scale: float, only := -1) -> void:
	for instance in instances:
		for i in shape_count:
			if only < 0 or i == only:
				instance.set_blend_shape_value(i, _weight(i) * scale)


func _measure() -> void:
	var now := Time.get_ticks_usec()
	var rid := get_viewport().get_viewport_rid()
	if frame == 1:
		DisplayServer.window_set_vsync_mode(DisplayServer.VSYNC_DISABLED)
		RenderingServer.viewport_set_measure_render_time(rid, true)
	if frame > WARMUP:
		sum.frame += (now - last_usec) / 1000.0
		sum.cpu += RenderingServer.viewport_get_measured_render_time_cpu(rid) + RenderingServer.get_frame_setup_time_cpu()
		sum.gpu += RenderingServer.viewport_get_measured_render_time_gpu(rid)
	last_usec = now
	if frame == WARMUP + FRAMES:
		for key in sum:
			sum[key] /= FRAMES
		print("Device: ", RenderingServer.get_video_adapter_name())
		print("BENCH ", JSON.stringify(sum))
		get_tree().quit()


func _process(_delta: float) -> void:
	frame += 1
	if mode == "count" and not OS.has_feature("web"):
		_measure()
	if mode == "count":
		for i in shape_count:
			var w := _weight(i) * (0.6 + 0.4 * sin(frame * 0.07 + i) if moving else 1.0)
			for instance in instances:
				instance.set_blend_shape_value(i, w)
	elif case_name == "update" and not bake and frame == 4:
		# Only one weight differs from the first pose, then only that one is set.
		_set_weights(1.0, 1)
	elif case_name == "update_bones" and not bake and frame == 4:
		for i in skeletons.size():
			_pose(i, 1.0)
	if frame == 10:
		if OS.has_feature("web"):
			JavaScriptBridge.eval("window.__ready = true")
		elif mode == "shot":
			get_viewport().get_texture().get_image().save_png(OS.get_environment("SHOT"))
			get_tree().quit()


# How far the shapes read back from the GPU are from the ones given: the mesh resource asks the renderer for them.
func _readback() -> void:
	var worst := 0.0
	var vertices := 0
	for name in ["norm", "notangent", "plain"]:
		case_name = name
		var mesh := _tube(false, [])
		var got := mesh.surface_get_blend_shape_arrays(0)
		if got.size() != shape_count:
			worst = INF
			continue
		for i in shape_count:
			var positions: PackedVector3Array = got[i][Mesh.ARRAY_VERTEX]
			var expected: Array = given_shapes[i]
			if positions.size() != expected[Mesh.ARRAY_VERTEX].size():
				worst = INF
				continue
			vertices += positions.size()
			for v in positions.size():
				worst = maxf(worst, positions[v].distance_to(expected[Mesh.ARRAY_VERTEX][v]))
				if name != "plain":
					worst = maxf(worst, got[i][Mesh.ARRAY_NORMAL][v].distance_to(expected[Mesh.ARRAY_NORMAL][v]))
				if name == "norm":
					for k in 4:
						worst = maxf(worst, absf(got[i][Mesh.ARRAY_TANGENT][v * 4 + k] - expected[Mesh.ARRAY_TANGENT][v * 4 + k]))
	var result := "%f %d" % [worst, vertices]
	print("READBACK ", result)
	if OS.has_feature("web"):
		JavaScriptBridge.eval("window.__readback = '%s'" % result)


# The four bones that the vertices use, as transforms from the rest pose.
func _bone_transforms(i: int, phase: float) -> Array[Transform3D]:
	var out: Array[Transform3D] = []
	var parent := Transform3D()
	for k in 4:
		var angle := 0.45 * sin(phase + k * 1.3 + i * 0.7)
		var pivot := Vector3(0, -1.0 + 0.5 * k, 0)
		var axis := Vector3(0, 0, 1) if k % 2 == 0 else Vector3(1, 0, 0)
		var local := Transform3D(Basis(axis, angle) * Basis(Vector3.UP, angle * 0.8), pivot) * Transform3D(Basis(), -pivot)
		parent = parent * local
		out.append(parent)
	return out


func _pose(i: int, phase: float) -> void:
	var t := _bone_transforms(i, phase)
	for k in 4:
		RenderingServer.skeleton_bone_set_transform(skeletons[i], k, t[k])


# A tube. Without `pose` it carries the blend shapes (and, with `skin`, the bone weights); with `baked` it is the mesh the
# skinning pass should produce for the final weights, bent by `pose` if there is one.
func _tube(baked: bool, pose: Array[Transform3D]) -> ArrayMesh:
	var eight := case_name == "skin8"
	var has_normals := case_name != "plain"
	var tangents := has_normals and case_name != "notangent"
	var positions := PackedVector3Array()
	var normals := PackedVector3Array()
	var tangent_data := PackedFloat32Array()
	var uvs := PackedVector2Array()
	var bones := PackedInt32Array()
	var weights := PackedFloat32Array()
	var indices := PackedInt32Array()
	var shape_positions: Array[PackedVector3Array] = []
	var shape_normals: Array[PackedVector3Array] = []
	var shape_tangents: Array[PackedFloat32Array] = []
	for i in shape_count:
		shape_positions.append(PackedVector3Array())
		shape_normals.append(PackedVector3Array())
		shape_tangents.append(PackedFloat32Array())
	var base_weight := 1.0
	if not _relative():
		for i in shape_count:
			base_weight -= _weight(i)
	for r in rings + 1:
		var y := -1.0 + 2.0 * r / rings
		var t := clampf((y + 1.0) / 0.5 - 0.5, 0.0, 3.0)
		var b0 := mini(int(t), 2)
		var f := t - b0
		for s in segments + 1:
			var a := TAU * s / segments
			var normal := Vector3(cos(a), 0, sin(a))
			var tangent := Vector3(-sin(a), 0, cos(a))
			var sign_w := -1.0 if s % 8 < 4 else 1.0
			var base := normal * 0.28 + Vector3(0, y, 0)
			var p := base * base_weight
			var vn := normal * base_weight
			var vt := tangent * base_weight
			for i in shape_count:
				var delta := normal * 0.25 * sin(PI * r / rings * (1 + i % 3)) * maxf(cos(a - i * 1.7), 0.0)
				var turn := Basis(Vector3(cos(i), 0.0, sin(i)), 0.5 + 0.2 * (i % 3))
				var target := delta if _relative() else base + delta
				var sn := turn * normal
				var st := turn * tangent
				if baked:
					var w := _weight(i)
					p += target * w
					vn += sn * w
					vt += st * w
				else:
					shape_positions[i].append(target)
					shape_normals[i].append(sn)
					shape_tangents[i].append_array([st.x, st.y, st.z, sign_w])
			if baked:
				vn = vn.normalized()
				vt = vt.normalized()
				if not pose.is_empty():
					p = (pose[b0] * p) * (1.0 - f) + (pose[b0 + 1] * p) * f
					vn = ((pose[b0].basis * vn) * (1.0 - f) + (pose[b0 + 1].basis * vn) * f).normalized()
					vt = ((pose[b0].basis * vt) * (1.0 - f) + (pose[b0 + 1].basis * vt) * f).normalized()
			else:
				p = base
				vn = normal
				vt = tangent
			positions.append(p)
			normals.append(vn)
			tangent_data.append_array([vt.x, vt.y, vt.z, sign_w])
			uvs.append(Vector2(4.0 * s / segments, 6.0 * r / rings))
			if eight:
				# Half of each weight in the second set, in the other order.
				bones.append_array([b0, b0 + 1, b0, b0, b0 + 1, b0, b0, b0])
				weights.append_array([(1.0 - f) / 2, f / 2, 0, 0, f / 2, (1.0 - f) / 2, 0, 0])
			else:
				bones.append_array([b0, b0 + 1, b0, b0])
				weights.append_array([1.0 - f, f, 0, 0])
	for r in rings:
		for s in segments:
			var v := r * (segments + 1) + s
			indices.append_array([v, v + 1, v + segments + 1, v + 1, v + segments + 2, v + segments + 1])
	var arrays := []
	arrays.resize(Mesh.ARRAY_MAX)
	arrays[Mesh.ARRAY_VERTEX] = positions
	if has_normals:
		arrays[Mesh.ARRAY_NORMAL] = normals
	if tangents:
		arrays[Mesh.ARRAY_TANGENT] = tangent_data
	arrays[Mesh.ARRAY_TEX_UV] = uvs
	arrays[Mesh.ARRAY_INDEX] = indices
	var mesh := ArrayMesh.new()
	var shapes := []
	var flags := 0
	if not baked:
		if skin:
			arrays[Mesh.ARRAY_BONES] = bones
			arrays[Mesh.ARRAY_WEIGHTS] = weights
			if eight:
				flags = Mesh.ARRAY_FLAG_USE_8_BONE_WEIGHTS
		mesh.blend_shape_mode = Mesh.BLEND_SHAPE_MODE_RELATIVE if _relative() else Mesh.BLEND_SHAPE_MODE_NORMALIZED
		for i in shape_count:
			mesh.add_blend_shape("shape%d" % i)
			var shape := []
			shape.resize(Mesh.ARRAY_MAX)
			shape[Mesh.ARRAY_VERTEX] = shape_positions[i]
			if has_normals:
				shape[Mesh.ARRAY_NORMAL] = shape_normals[i]
			if tangents:
				shape[Mesh.ARRAY_TANGENT] = shape_tangents[i]
			shapes.append(shape)
	given_shapes = shapes
	mesh.add_surface_from_arrays(Mesh.PRIMITIVE_TRIANGLES, arrays, shapes, {}, flags)
	return mesh


func _material() -> StandardMaterial3D:
	var material := StandardMaterial3D.new()
	material.albedo_color = Color(0.8, 0.6, 0.4)
	material.roughness = 0.4
	if case_name == "plain":
		var image := Image.create_empty(8, 8, false, Image.FORMAT_RGB8)
		for y in 8:
			for x in 8:
				image.set_pixel(x, y, Color.WHITE if (x + y) % 2 == 0 else Color(0.4, 0.5, 0.8))
		material.shading_mode = BaseMaterial3D.SHADING_MODE_UNSHADED
		material.albedo_texture = ImageTexture.create_from_image(image)
		material.cull_mode = BaseMaterial3D.CULL_DISABLED
	elif case_name != "notangent":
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
	var columns := ceili(sqrt(n * 16.0 / 9.0))
	var rows := ceili(float(n) / columns)
	var camera := Camera3D.new()
	camera.projection = Camera3D.PROJECTION_ORTHOGONAL
	camera.size = maxf(rows * 2.4, columns * 2.0 * 9.0 / 16.0)
	camera.position = Vector3(0, 0, 20)
	add_child(camera)
	var sun := DirectionalLight3D.new()
	sun.rotation = Vector3(-0.6, 0.7, 0)
	add_child(sun)
	var material := _material()
	var shared: ArrayMesh = null if bake else _tube(false, [])
	for i in n:
		var instance := MeshInstance3D.new()
		instance.material_override = material
		instance.position = Vector3((i % columns - (columns - 1) * 0.5) * 2.0, (i / columns - (rows - 1) * 0.5) * -2.4, 0)
		if skin and not bake:
			var skeleton := RenderingServer.skeleton_create()
			RenderingServer.skeleton_allocate_data(skeleton, 4)
			skeletons.append(skeleton)
			_pose(i, 0.0 if case_name == "update_bones" else 1.0)
		var pose: Array[Transform3D] = []
		if skin and bake:
			pose = _bone_transforms(i, 1.0)
		instance.mesh = _tube(true, pose) if bake else shared
		if not bake:
			instance.custom_aabb = AABB(Vector3(-2, -2, -2), Vector3(4, 4, 4))
		add_child(instance)
		if not bake:
			instances.append(instance)
			if skin:
				RenderingServer.instance_attach_skeleton(instance.get_instance(), skeletons[i])
	if mode == "shot" and not bake:
		_set_weights(1.0)
		if case_name == "update":
			_set_weights(0.2, 1)


# A 2D mesh with a blend shape. A canvas item's weights cannot be set, so the shape must leave no trace.
func _build_canvas() -> void:
	for i in 6:
		var positions := PackedVector2Array()
		var colors := PackedColorArray()
		var indices := PackedInt32Array()
		var moved := PackedVector2Array()
		for r in 9:
			for s in 3:
				var p := Vector2((s - 1) * (14.0 + i), -60.0 + 15.0 * r)
				positions.append(p)
				moved.append(p * 1.7 + Vector2(30, 0))
				colors.append(Color(s * 0.5, r / 8.0, 0.6))
		for r in 8:
			for s in 2:
				var v := r * 3 + s
				indices.append_array([v, v + 1, v + 3, v + 1, v + 4, v + 3])
		var arrays := []
		arrays.resize(Mesh.ARRAY_MAX)
		arrays[Mesh.ARRAY_VERTEX] = positions
		arrays[Mesh.ARRAY_COLOR] = colors
		arrays[Mesh.ARRAY_INDEX] = indices
		var mesh := ArrayMesh.new()
		var shapes := []
		if not bake:
			mesh.add_blend_shape("wide")
			var shape := []
			shape.resize(Mesh.ARRAY_MAX)
			shape[Mesh.ARRAY_VERTEX] = moved
			shapes.append(shape)
		mesh.add_surface_from_arrays(Mesh.PRIMITIVE_TRIANGLES, arrays, shapes)
		keep.append(mesh)
		var instance := MeshInstance2D.new()
		instance.mesh = mesh
		instance.position = Vector2(60 + i * 100, 180)
		add_child(instance)
