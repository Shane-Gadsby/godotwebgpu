extends Node

# Asks for each kind of asynchronous readback while the screen is still in low processor mode (board task 975). The
# callback must arrive within a few main loop iterations, and nothing may be drawn once it has. See run.sh.

# Main loop iterations a callback may take. Without the fix it never comes: nothing changes, so nothing submits.
const LIMIT := 60
const STILL := 30

var failures := 0
var results := []


func _ready() -> void:
	_run.call_deferred()


func _run() -> void:
	var method := RenderingServer.get_current_rendering_method()
	# Null in Compatibility, which has only the RenderingServer calls.
	var rd := RenderingServer.get_rendering_device()
	var bytes := PackedByteArray()
	bytes.resize(64)
	bytes.fill(7)
	var buffer := RID()
	var texture := RID()
	if rd:
		buffer = rd.storage_buffer_create(bytes.size(), bytes)
	var format := RDTextureFormat.new()
	format.width = 4
	format.height = 4
	format.format = RenderingDevice.DATA_FORMAT_R8G8B8A8_UNORM
	format.usage_bits = RenderingDevice.TEXTURE_USAGE_CAN_COPY_FROM_BIT | RenderingDevice.TEXTURE_USAGE_SAMPLING_BIT
	if rd:
		texture = rd.texture_create(format, RDTextureView.new(), [bytes])
	var texture_2d := ImageTexture.create_from_image(Image.create_from_data(4, 4, false, Image.FORMAT_RGBA8, bytes))
	var plane := PlaneMesh.new()
	plane.add_uv2 = true
	plane.material = StandardMaterial3D.new()

	if rd:
		await _case("buffer_get_data_async", func(done: Callable) -> void:
			rd.buffer_get_data_async(buffer, func(data: PackedByteArray) -> void: done.call(data == bytes)))
		await _case("texture_get_data_async", func(done: Callable) -> void:
			rd.texture_get_data_async(texture, 0, func(data: PackedByteArray) -> void: done.call(data == bytes)))
	if rd:
		await _clear_cases(rd)
	await _mesh_cases()
	await _case("texture_2d_get_async", func(done: Callable) -> void:
		RenderingServer.texture_2d_get_async(texture_2d.get_rid(), func(image: Image) -> void:
			done.call(image != null and image.get_data() == bytes)))
	await _case("bake_render_uv2_async", func(done: Callable) -> void:
		RenderingServer.bake_render_uv2_async(plane.get_rid(), [], Vector2i(32, 32), func(images: Array) -> void:
			done.call(images.size() == 4 and images[0] != null)))

	if rd:
		rd.free_rid(buffer)
		rd.free_rid(texture)
	print("done %s, %d failures" % [method, failures])
	get_tree().quit()


# texture_clear() of a texture that cannot be a render attachment, which WebGPU does by copying from a buffer of the
# color (board task 1152). Widths that are no multiple of 256 bytes, more colors than the driver keeps buffers for,
# and the first one again at the end.
func _clear_cases(rd: RenderingDevice) -> void:
	for target: Array in [[RenderingDevice.DATA_FORMAT_R8_UNORM, 1], [RenderingDevice.DATA_FORMAT_R8G8B8A8_UNORM, 4]]:
		var format := RDTextureFormat.new()
		format.width = 100
		format.height = 60
		format.format = target[0]
		format.usage_bits = RenderingDevice.TEXTURE_USAGE_STORAGE_BIT | RenderingDevice.TEXTURE_USAGE_CAN_COPY_FROM_BIT | RenderingDevice.TEXTURE_USAGE_CAN_COPY_TO_BIT
		var texture := rd.texture_create(format, RDTextureView.new())
		var colors := [Color(1, 0, 0, 0), Color(0.2, 0.4, 0.6, 0.8), Color(0.4, 0.2, 1, 1), Color(0.6, 0.8, 0.2, 0.4), Color(0.8, 0.6, 0.4, 0.2), Color(0.2, 1, 0.8, 0.6), Color(1, 0, 0, 0)]
		for i in colors.size():
			var color: Color = colors[i]
			var texel := PackedByteArray([color.r8, color.g8, color.b8, color.a8]).slice(0, target[1])
			var wanted := PackedByteArray()
			for pixel in format.width * format.height:
				wanted.append_array(texel)
			await _case("texture_clear %d bytes a texel, color %d" % [target[1], i], func(done: Callable) -> void:
				rd.texture_clear(texture, color, 0, 1, 0, 1)
				rd.texture_get_data_async(texture, 0, func(data: PackedByteArray) -> void: done.call(data == wanted)))
		rd.free_rid(texture)


# A mesh built at run time gives its arrays and its collision shape at once (board task 1157). On the web they are
# read back from the GPU, so for the first frames the engine answers from the arrays the mesh was made from, and lets
# them go after that.
func _mesh_cases() -> void:
	var vertices := PackedVector3Array([Vector3(0, 0, 0), Vector3(1, 0, 0), Vector3(0, 0, 1), Vector3(1, 0, 1)])
	var arrays := []
	arrays.resize(Mesh.ARRAY_MAX)
	arrays[Mesh.ARRAY_VERTEX] = vertices
	arrays[Mesh.ARRAY_INDEX] = PackedInt32Array([0, 1, 2, 2, 1, 3])
	var from_arrays := ArrayMesh.new()
	from_arrays.add_surface_from_arrays(Mesh.PRIMITIVE_TRIANGLES, arrays)
	from_arrays.add_surface_from_arrays(Mesh.PRIMITIVE_TRIANGLES, arrays)
	var tool := SurfaceTool.new()
	tool.begin(Mesh.PRIMITIVE_TRIANGLES)
	for i in [0, 1, 2, 2, 1, 3]:
		tool.add_vertex(vertices[i])
	var committed := tool.commit()
	var old := ArrayMesh.new()
	old.add_surface_from_arrays(Mesh.PRIMITIVE_TRIANGLES, arrays)

	for target: Array in [["ArrayMesh", from_arrays, 4], ["SurfaceTool", committed, 2]]:
		var shape: ConcavePolygonShape3D = (target[1] as ArrayMesh).create_trimesh_shape()
		_check("create_trimesh_shape at once, %s" % target[0], shape != null and shape.get_faces().size() == target[2] * 3)
	var got := from_arrays.surface_get_arrays(1)
	_check("surface_get_arrays at once", not got.is_empty() and got[Mesh.ARRAY_VERTEX] == vertices and got[Mesh.ARRAY_INDEX] == arrays[Mesh.ARRAY_INDEX])
	# A changed surface is read from the GPU again, never answered from what it was made from.
	var moved := PackedVector3Array([Vector3(0, 5, 0)]).to_byte_array()
	from_arrays.surface_update_vertex_region(0, 0, moved)
	got = from_arrays.surface_get_arrays(0)
	_check("surface_get_arrays after an update", got.is_empty() or got[Mesh.ARRAY_VERTEX][0] == Vector3(0, 5, 0))

	if OS.has_feature("web"):
		for i in 4:
			RenderingServer.force_draw()
			await get_tree().process_frame
		# Let go: the first read of an old mesh is a read back from the GPU, which has not arrived yet.
		_check("arrays are let go after the first frames", old.surface_get_arrays(0).is_empty())


func _check(case: String, ok: bool) -> void:
	print("%s %s" % ["ok" if ok else "FAIL", case])
	if not ok:
		failures += 1


func _still(iterations: int) -> int:
	var drawn := Engine.get_frames_drawn()
	for i in iterations:
		await get_tree().process_frame
	return Engine.get_frames_drawn() - drawn


func _case(case: String, request: Callable) -> void:
	# Let whatever came before finish drawing.
	var tries := 0
	while await _still(STILL) != 0 and tries < 20:
		tries += 1
	results.clear()
	var drawn := Engine.get_frames_drawn()
	var usec := Time.get_ticks_usec()
	request.call(func(ok: bool) -> void:
		results.append([ok, Time.get_ticks_usec(), Engine.get_frames_drawn()]))
	var iterations := 0
	while results.is_empty() and iterations < LIMIT:
		await get_tree().process_frame
		iterations += 1
	if results.is_empty():
		failures += 1
		print("FAIL %s: no callback in %d iterations, %.0f ms, %d frames drawn" %
				[case, iterations, (Time.get_ticks_usec() - usec) / 1000.0, Engine.get_frames_drawn() - drawn])
		# Draw until it comes, so it does not count for the next case.
		for i in 10:
			RenderingServer.force_draw()
			await get_tree().process_frame
		return
	var ok: bool = results[0][0]
	print("%s %s: %d iterations, %.1f ms, %d frames drawn" %
			["ok" if ok else "FAIL", case, iterations, (results[0][1] - usec) / 1000.0, results[0][2] - drawn])
	if not ok:
		failures += 1
	var idle := await _still(STILL * 2)
	if idle > 1 or results.size() != 1:
		failures += 1
		print("FAIL %s: %d frames drawn in %d iterations after it, %d callbacks" % [case, idle, STILL * 2, results.size()])
