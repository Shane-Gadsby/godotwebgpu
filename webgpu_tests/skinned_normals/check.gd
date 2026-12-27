extends SceneTree

# ARRAY_FLAG_RECOMPUTE_SKINNED_NORMALS on the GPU. A flat grid with a seam down its middle (two vertices at every
# position, as along a UV split) is bent by moving one bone sideways without turning it, the case the flag is for. The
# scene is rendered with its normals or tangents as colors and compared with a static mesh of the same posed positions
# whose normals are worked out here. A second mesh bends by a blend shape with no skeleton. Also run without the flag,
# which must fail to match: that is what proves the comparison can.
#
#   godot --path <this folder> --rendering-driver vulkan -s check.gd

const SIZE := 1.0
const LIFT := 0.6
# Normals tilted off the surface by this much in the rest pose, which the flag has to keep.
const AUTHORED_TILT := 0.3

var failures := 0
var camera: Camera3D
var materials := {}


func check(ok: bool, what: String) -> void:
	print(("PASS " if ok else "FAIL ") + what)
	if not ok:
		failures += 1


# The height of the bend along x, 0 to 1 across the middle third.
func ramp(x: float) -> float:
	return smoothstep(-0.2, 0.2, x)


# A grid of cells x cells quads in the XY plane facing +Z, split along x = 0.
func grid(cells: int) -> Dictionary:
	var positions := PackedVector3Array()
	var indices := PackedInt32Array()
	for half in 2:
		var first := positions.size()
		var columns := cells / 2 + 1
		for row in cells + 1:
			for column in columns:
				var x := -SIZE / 2 + SIZE * (column + half * cells / 2) / cells
				positions.push_back(Vector3(x, -SIZE / 2 + SIZE * row / cells, 0))
		for row in cells:
			for column in columns - 1:
				var a := first + row * columns + column
				var b := a + 1
				var c := a + columns
				var d := c + 1
				# Clockwise seen from +Z.
				indices.append_array([a, c, b, b, c, d])
	return { "positions": positions, "indices": indices }


func arrays_of(positions: PackedVector3Array, indices: PackedInt32Array, normals: PackedVector3Array, tangents: PackedVector3Array) -> Array:
	var out := []
	out.resize(Mesh.ARRAY_MAX)
	out[Mesh.ARRAY_VERTEX] = positions
	out[Mesh.ARRAY_NORMAL] = normals
	var packed := PackedFloat32Array()
	for t in tangents:
		packed.append_array([t.x, t.y, t.z, 1.0])
	out[Mesh.ARRAY_TANGENT] = packed
	var uvs := PackedVector2Array()
	for p in positions:
		uvs.push_back(Vector2(p.x, p.y))
	out[Mesh.ARRAY_TEX_UV] = uvs
	out[Mesh.ARRAY_INDEX] = indices
	return out


func geometric_normals(positions: PackedVector3Array, indices: PackedInt32Array) -> PackedVector3Array:
	var sums := {}
	for f in range(0, indices.size(), 3):
		var a := positions[indices[f]]
		var cross := (positions[indices[f + 2]] - a).cross(positions[indices[f + 1]] - a)
		for k in 3:
			var key := positions[indices[f + k]]
			sums[key] = sums.get(key, Vector3()) + cross
	var out := PackedVector3Array()
	for p in positions:
		out.push_back((sums[p] as Vector3).normalized())
	return out


func tilted(n: Vector3) -> Vector3:
	return n.rotated(Vector3.UP, AUTHORED_TILT)


# A column in the middle of the bend whose authored normals have nothing to do with the surface.
func unrelated(p: Vector3) -> bool:
	return absf(p.x) < 0.03


func material(show_tangent: bool) -> ShaderMaterial:
	if materials.has(show_tangent):
		return materials[show_tangent]
	var shader := Shader.new()
	shader.code = """shader_type spatial;
render_mode unshaded, cull_disabled, fog_disabled;
void fragment() {
	vec3 v = normalize((INV_VIEW_MATRIX * vec4(%s, 0.0)).xyz) * (FRONT_FACING ? 1.0 : -1.0);
	ALBEDO = pow(v * 0.5 + 0.5, vec3(2.2));
}""" % ("TANGENT" if show_tangent else "NORMAL")
	var mat := ShaderMaterial.new()
	mat.shader = shader
	materials[show_tangent] = mat
	return mat


# The bent grid as a skinned or blend shaped mesh, ready to render.
func deforming(cells: int, flag: int, blend: bool, eight: bool, stray: bool) -> MeshInstance3D:
	var g := grid(cells)
	var positions: PackedVector3Array = g.positions
	var indices: PackedInt32Array = g.indices
	var normals := PackedVector3Array()
	var tangents := PackedVector3Array()
	for p in positions:
		normals.push_back(Vector3.FORWARD if stray and unrelated(p) else tilted(Vector3.BACK))
		tangents.push_back(Vector3.RIGHT if stray and unrelated(p) else tilted(Vector3.RIGHT))
	var arrays := arrays_of(positions, indices, normals, tangents)
	var mesh := ArrayMesh.new()
	var node := MeshInstance3D.new()
	if blend:
		var moved := PackedVector3Array()
		for p in positions:
			moved.push_back(p + Vector3(0, 0, LIFT * ramp(p.x)))
		var shape := []
		shape.resize(Mesh.ARRAY_MAX)
		shape[Mesh.ARRAY_VERTEX] = moved
		shape[Mesh.ARRAY_NORMAL] = normals
		shape[Mesh.ARRAY_TANGENT] = arrays[Mesh.ARRAY_TANGENT]
		mesh.add_blend_shape("bend")
		mesh.blend_shape_mode = Mesh.BLEND_SHAPE_MODE_NORMALIZED
		mesh.add_surface_from_arrays(Mesh.PRIMITIVE_TRIANGLES, arrays, [shape], {}, flag)
		node.mesh = mesh
		return node
	var influences := 8 if eight else 4
	var bones := PackedInt32Array()
	var weights := PackedFloat32Array()
	for p in positions:
		var w := ramp(p.x)
		var vertex_bones := []
		var vertex_weights := []
		vertex_bones.resize(influences)
		vertex_bones.fill(0)
		vertex_weights.resize(influences)
		vertex_weights.fill(0.0)
		vertex_weights[0] = 1.0 - w
		# The moving bone sits in the second four when there are eight.
		var slot := 5 if eight else 1
		vertex_bones[slot] = 1
		vertex_weights[slot] = w
		bones.append_array(vertex_bones)
		weights.append_array(vertex_weights)
	arrays[Mesh.ARRAY_BONES] = bones
	arrays[Mesh.ARRAY_WEIGHTS] = weights
	mesh.add_surface_from_arrays(Mesh.PRIMITIVE_TRIANGLES, arrays, [], {}, flag | (Mesh.ARRAY_FLAG_USE_8_BONE_WEIGHTS if eight else 0))
	var skeleton := Skeleton3D.new()
	skeleton.add_bone("still")
	skeleton.add_bone("moving")
	node.mesh = mesh
	var skin := Skin.new()
	skin.add_bind(0, Transform3D())
	skin.add_bind(1, Transform3D())
	node.skin = skin
	skeleton.add_child(node)
	node.skeleton = NodePath("..")
	return node


# The same surface, standing still, with the normals the flag should give. p_bend scales the pose.
func reference(cells: int, bend: float, stray: bool) -> MeshInstance3D:
	var g := grid(cells)
	var rest: PackedVector3Array = g.positions
	var indices: PackedInt32Array = g.indices
	var posed := PackedVector3Array()
	for p in rest:
		posed.push_back(p + Vector3(0, 0, LIFT * ramp(p.x) * bend))
	var rest_surface := geometric_normals(rest, indices)
	var posed_surface := geometric_normals(posed, indices)
	var normals := PackedVector3Array()
	var tangents := PackedVector3Array()
	for i in rest.size():
		var turn := Quaternion(rest_surface[i], posed_surface[i])
		if stray and unrelated(rest[i]):
			# Authored in the rest pose, the triangles' own normal once those have turned.
			var normal: Vector3 = posed_surface[i] if bend > 0.0 else Vector3.FORWARD
			var tangent := turn * Vector3.RIGHT
			normals.push_back(normal)
			tangents.push_back(tangent - normal * tangent.dot(normal))
			continue
		normals.push_back(turn * tilted(Vector3.BACK))
		tangents.push_back(turn * tilted(Vector3.RIGHT))
	var mesh := ArrayMesh.new()
	mesh.add_surface_from_arrays(Mesh.PRIMITIVE_TRIANGLES, arrays_of(posed, indices, normals, tangents))
	var node := MeshInstance3D.new()
	node.mesh = mesh
	return node


func render(node: Node3D, show_tangent: bool) -> Image:
	var mesh_node: MeshInstance3D = node if node is MeshInstance3D else node.get_child(0)
	mesh_node.material_override = material(show_tangent)
	for i in 4:
		await process_frame
	await RenderingServer.frame_post_draw
	return root.get_texture().get_image()


# Pixels of the mesh that differ by more than a few degrees' worth of color.
func differing(a: Image, b: Image) -> int:
	var count := 0
	for y in a.get_height():
		for x in a.get_width():
			var p := a.get_pixel(x, y)
			var q := b.get_pixel(x, y)
			if maxf(maxf(absf(p.r - q.r), absf(p.g - q.g)), absf(p.b - q.b)) > 0.04:
				count += 1
	return count


func pose(node: Node3D, amount: float) -> void:
	if node is Skeleton3D:
		(node as Skeleton3D).set_bone_pose_position(1, Vector3(0, 0, LIFT * amount))
	else:
		(node as MeshInstance3D).set_blend_shape_value(0, amount)


func case_of(label: String, cells: int, blend: bool, eight: bool, flag: int, expect_match: bool, stray := false) -> void:
	var mesh_node := deforming(cells, flag, blend, eight, stray)
	var node: Node3D = mesh_node if blend else mesh_node.get_parent()
	for amount: float in [0.0, 1.0]:
		root.add_child(node)
		pose(node, amount)
		for show_tangent: bool in [false, true]:
			var what := "%s, %s, %s" % [label, "bent" if amount > 0 else "at rest", "tangents" if show_tangent else "normals"]
			var got := await render(node, show_tangent)
			root.remove_child(node)
			var want_node := reference(cells, amount, stray)
			root.add_child(want_node)
			var want := await render(want_node, show_tangent)
			root.remove_child(want_node)
			want_node.free()
			root.add_child(node)
			var wrong := differing(got, want)
			if expect_match:
				# Edges rasterize alike; a handful of pixels is rounding.
				check(wrong < 100, "%s: %d pixels differ" % [what, wrong])
			elif amount > 0.0:
				check(wrong > 2000, "%s: %d pixels differ without the flag" % [what, wrong])
		root.remove_child(node)
	node.free()


func _initialize() -> void:
	run.call_deferred()


func run() -> void:
	root.size = Vector2i(400, 400)
	var env := Environment.new()
	env.background_mode = Environment.BG_COLOR
	env.background_color = Color.BLACK
	var we := WorldEnvironment.new()
	we.environment = env
	root.add_child(we)
	camera = Camera3D.new()
	camera.projection = Camera3D.PROJECTION_ORTHOGONAL
	camera.size = SIZE * 1.1
	camera.position = Vector3(0, 0, 3)
	root.add_child(camera)
	print("adapter ", RenderingServer.get_video_adapter_name(), ", method ", RenderingServer.get_current_rendering_method())

	var flag: int = Mesh.ARRAY_FLAG_RECOMPUTE_SKINNED_NORMALS
	await case_of("skinned", 40, false, false, flag, true)
	await case_of("skinned, 8 weights", 40, false, true, flag, true)
	await case_of("blend shape", 40, true, false, flag, true)
	await case_of("over 65536 vertices", 300, false, false, flag, true)
	await case_of("normals unrelated to the surface", 40, false, false, flag, true, true)
	await case_of("control, no flag", 40, false, false, 0, false)
	print("DONE failures=", failures)
	quit(1 if failures else 0)
