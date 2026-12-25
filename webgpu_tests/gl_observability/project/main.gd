# What the Compatibility renderer says about itself: compile counters, GPU time and the debug views (board task 840).
# The case is `-- --case=<name>` natively and `?case=<name>` in a browser. Every line starts with GLOBS.
extends Node3D

var camera: Camera3D
var floor_mesh: MeshInstance3D
var rect: ColorRect
var failed := 0


func _case() -> String:
	if OS.has_feature("web"):
		return str(JavaScriptBridge.eval("new URLSearchParams(location.search).get('case') || 'idle'"))
	for arg in OS.get_cmdline_user_args():
		if arg.begins_with("--case="):
			return arg.get_slice("=", 1)
	return "idle"


func _ready() -> void:
	camera = Camera3D.new()
	camera.position = Vector3(0, 2, 4)
	camera.rotation_degrees = Vector3(-25, 0, 0)
	add_child(camera)
	var light := DirectionalLight3D.new()
	light.rotation_degrees = Vector3(-60, 30, 0)
	light.shadow_enabled = true
	add_child(light)
	floor_mesh = MeshInstance3D.new()
	var plane := PlaneMesh.new()
	plane.size = Vector2(40, 40)
	floor_mesh.mesh = plane
	floor_mesh.material_override = StandardMaterial3D.new()
	add_child(floor_mesh)
	rect = ColorRect.new()
	rect.position = Vector2(480, 40)
	rect.size = Vector2(100, 100)
	rect.color = Color(0, 0, 1)
	add_child(rect)
	_run(_case())


func _frames(count: int) -> void:
	for i in count:
		await get_tree().process_frame


func _check(ok: bool, what: String) -> void:
	if not ok:
		failed += 1
	print("GLOBS %s %s" % ["PASS" if ok else "FAIL", what])


func _counters() -> Dictionary:
	var result := {}
	var names := ["canvas", "mesh", "surface", "draw", "specialization"]
	for i in names.size():
		result[names[i]] = RenderingServer.get_rendering_info(RenderingServer.RENDERING_INFO_PIPELINE_COMPILATIONS_CANVAS + i)
	return result


func _total(counters: Dictionary) -> int:
	return counters.values().reduce(func(a: int, b: int) -> int: return a + b, 0)


func _new_material(code: String) -> ShaderMaterial:
	var shader := Shader.new()
	shader.code = code
	var material := ShaderMaterial.new()
	material.shader = shader
	return material


func _run(which: String) -> void:
	await _frames(20)
	match which:
		"counters":
			await _counter_case()
		"gpu":
			await _gpu_case()
		"views":
			await _views_case()
		"redraw":
			await _redraw_case()
	print("GLOBS done %s, %d failed" % [which, failed])
	if not OS.has_feature("web"):
		get_tree().quit(1 if failed else 0)


func _counter_case() -> void:
	var before := _counters()
	print("GLOBS counters at start %s" % before)
	_check(before.canvas > 0, "canvas programs are counted")
	_check(_total(before) > before.canvas, "scene programs are counted")
	_check(Performance.get_monitor(Performance.PIPELINE_COMPILATIONS_CANVAS) == before.canvas, "the monitor reads the same")
	await _frames(20)
	var settled := _counters()
	await _frames(20)
	_check(_counters() == settled, "frames which compile nothing count nothing")
	before = settled
	floor_mesh.material_override = _new_material("shader_type spatial; void fragment() { ALBEDO = vec3(UV, 0.5); }")
	rect.material = _new_material("shader_type canvas_item; void fragment() { COLOR = vec4(UV, 0.5, 1.0); }")
	await _frames(30)
	var after := _counters()
	print("GLOBS counters after two new materials %s" % after)
	_check(after.canvas > before.canvas, "a new canvas material is counted as canvas")
	_check(after.draw + after.specialization + after.surface > before.draw + before.specialization + before.surface, "a new spatial material is counted")


func _gpu_time() -> float:
	var viewport := get_viewport().get_viewport_rid()
	var sum := 0.0
	var samples := 0
	for i in 60:
		await get_tree().process_frame
		var time := RenderingServer.viewport_get_measured_render_time_gpu(viewport)
		if time > 0.0:
			sum += time
			samples += 1
	return sum / samples if samples > 30 else 0.0


func _gpu_case() -> void:
	RenderingServer.viewport_set_measure_render_time(get_viewport().get_viewport_rid(), true)
	await _frames(20)
	var light_time: float = await _gpu_time()
	# The same picture, each pixel of the floor made to cost much more.
	floor_mesh.material_override = _new_material("shader_type spatial; void fragment() { float a = UV.x; for (int i = 0; i < 1500; i++) { a = sin(a) * 1.1 + UV.y; } ALBEDO = vec3(fract(a)); }")
	await _frames(40)
	var heavy_time: float = await _gpu_time()
	print("GLOBS gpu light %.3f ms heavy %.3f ms" % [light_time, heavy_time])
	_check(light_time > 0.0, "the viewport has a GPU time")
	_check(heavy_time > light_time * 2.0, "it grows with the work of the GPU")
	get_viewport().scaling_3d_dynamic = true
	await get_tree().create_timer(6.0).timeout
	var source := get_viewport().get_scaling_3d_dynamic_source()
	print("GLOBS dynamic source %d" % source)
	_check(source == Viewport.SCALING_3D_DYNAMIC_SOURCE_GPU_TIME, "dynamic resolution steers by GPU time")


func _shot() -> Image:
	await _frames(8)
	await RenderingServer.frame_post_draw
	return get_viewport().get_texture().get_image()


func _views_case() -> void:
	var viewport := get_viewport()
	var floor_point := Vector2i(160, 300)
	var normal: Image = await _shot()
	var color := normal.get_pixelv(floor_point)
	_check(absf(color.r - color.g) < 0.05, "without a view the floor is grey %s" % color)

	# As in the other renderers, the colour of a split shows where the light is shadowed: here behind a box.
	var box := MeshInstance3D.new()
	box.mesh = BoxMesh.new()
	box.position = Vector3(0, 0.5, 0)
	add_child(box)
	viewport.debug_draw = Viewport.DEBUG_DRAW_PSSM_SPLITS
	var splits: Image = await _shot()
	color = splits.get_pixel(286, 184)
	_check(color.r > color.g * 1.5 and color.r > color.b * 1.5, "PSSM splits colours the nearest split's shadow red %s" % color)
	color = splits.get_pixelv(floor_point)
	_check(absf(color.r - color.g) < 0.05, "and leaves the lit floor white %s" % color)

	viewport.debug_draw = Viewport.DEBUG_DRAW_DISABLED
	var decal := Decal.new()
	var image := Image.create(64, 64, false, Image.FORMAT_RGBA8)
	image.fill(Color(1, 0, 1))
	decal.texture_albedo = ImageTexture.create_from_image(image)
	decal.position = Vector3(8, 0, -8)
	add_child(decal)
	await _frames(8)
	viewport.debug_draw = Viewport.DEBUG_DRAW_DECAL_ATLAS
	var atlas: Image = await _shot()
	var magenta := 0
	for y in range(0, atlas.get_height() / 2, 2):
		for x in range(0, atlas.get_width() / 2, 2):
			var p := atlas.get_pixel(x, y)
			if p.r > 0.9 and p.g < 0.1 and p.b > 0.9:
				magenta += 1
	_check(magenta > 0, "the decal atlas view shows the decal's texture (%d samples)" % magenta)
	viewport.debug_draw = Viewport.DEBUG_DRAW_DISABLED


# Run with `--debug-canvas-item-redraw`.
func _redraw_case() -> void:
	await get_tree().create_timer(1.6).timeout
	var color := (await _shot()).get_pixel(530, 90)
	_check(color.b > 0.9 and color.r < 0.1, "a rect which has not been redrawn is blue %s" % color)
	rect.queue_redraw()
	await _frames(2)
	await RenderingServer.frame_post_draw
	color = get_viewport().get_texture().get_image().get_pixel(530, 90)
	_check(color.r > 0.2 and color.b < 0.9, "a redrawn item is tinted %s" % color)
	await get_tree().create_timer(1.6).timeout
	color = (await _shot()).get_pixel(530, 90)
	_check(color.b > 0.9 and color.r < 0.1, "and the tint fades away %s" % color)
