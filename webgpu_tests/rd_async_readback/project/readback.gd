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
