extends SceneTree
# Cost of TileMapLayer.occlusion_merge on a large tile map with shadow casting lights: the occluder count, the time to
# build the occluders, the time of one edit, and the CPU and GPU time of a frame, unmerged and merged, interleaved over
# several rounds in one process. Prints "ROW ..." lines. Usage (see bench.sh):
#   godot --path <project> -s bench.gd -- map=<cave|city> rounds=<n> frames=<n> lights=<n>
# The project is meant to run in a quarter size window with a full size 2D viewport (project.godot written by bench.sh):
# a full size window under Xvfb makes the GPU time wrong (pb proc gpu-under-xvfb).

const T := 16
const MAP := 160 # Cells per side: 2560 px, bigger than the 1920 x 1080 view.

var map_kind := "cave"
var rounds := 3
var frames := 240
var lights := 6
var vp: RID


func _arg(name: String, fallback: String) -> String:
	for a in OS.get_cmdline_user_args():
		if a.begins_with(name + "="):
			return a.substr(name.length() + 1)
	return fallback


func _initialize() -> void:
	map_kind = _arg("map", "cave")
	rounds = int(_arg("rounds", "3"))
	frames = int(_arg("frames", "240"))
	lights = int(_arg("lights", "6"))
	_run.call_deferred()


func _solid(x: int, y: int, noise: FastNoiseLite) -> bool:
	if map_kind == "city":
		# Blocks of buildings 5 to 9 cells wide with streets between them, each block a solid mass.
		var bx := x % 12
		var by := y % 12
		return bx >= 2 and bx < 2 + 5 + (x / 12) % 4 and by >= 2 and by < 2 + 5 + (y / 12) % 4
	return noise.get_noise_2d(x, y) > 0.05


func _make_tile_set() -> TileSet:
	var image := Image.create(T, T, false, Image.FORMAT_RGBA8)
	image.fill(Color(0.35, 0.3, 0.25))
	var source := TileSetAtlasSource.new()
	source.texture = ImageTexture.create_from_image(image)
	source.texture_region_size = Vector2i(T, T)
	source.create_tile(Vector2i(0, 0))
	var tile_set := TileSet.new()
	tile_set.tile_size = Vector2i(T, T)
	tile_set.add_occlusion_layer()
	tile_set.add_source(source)
	var data := source.get_tile_data(Vector2i(0, 0), 0)
	data.add_occluder_polygon(0)
	var polygon := OccluderPolygon2D.new()
	polygon.polygon = PackedVector2Array([Vector2(-8, -8), Vector2(8, -8), Vector2(8, 8), Vector2(-8, 8)])
	data.set_occluder_polygon(0, 0, polygon)
	return tile_set


func _build_scene(merge: bool) -> Node2D:
	var root2d := Node2D.new()
	var modulate_node := CanvasModulate.new()
	modulate_node.color = Color(0.25, 0.25, 0.25)
	root2d.add_child(modulate_node)
	var floor_rect := ColorRect.new()
	floor_rect.size = Vector2(MAP * T, MAP * T)
	floor_rect.color = Color(0.6, 0.6, 0.6)
	root2d.add_child(floor_rect)

	var noise := FastNoiseLite.new()
	noise.frequency = 0.045
	noise.seed = 7
	var layer := TileMapLayer.new()
	layer.tile_set = _make_tile_set()
	layer.name = "Layer"
	if merge:
		layer.set("occlusion_merge", true)
	for y in MAP:
		for x in MAP:
			if _solid(x, y, noise):
				layer.set_cell(Vector2i(x, y), 0, Vector2i(0, 0))
	root2d.add_child(layer)

	var gradient := Gradient.new()
	gradient.set_color(0, Color.WHITE)
	gradient.set_color(1, Color.BLACK)
	var texture := GradientTexture2D.new()
	texture.gradient = gradient
	texture.fill = GradientTexture2D.FILL_RADIAL
	texture.fill_from = Vector2(0.5, 0.5)
	texture.fill_to = Vector2(1.0, 0.5)
	texture.width = 256
	texture.height = 256
	var rng := RandomNumberGenerator.new()
	rng.seed = 3
	for i in lights:
		var light := PointLight2D.new()
		light.texture = texture
		light.texture_scale = 5.0 # About 640 px across.
		light.energy = 1.2
		light.position = Vector2(rng.randf_range(300, 1700), rng.randf_range(200, 900))
		light.shadow_enabled = true
		light.shadow_filter = Light2D.SHADOW_FILTER_PCF5
		root2d.add_child(light)
	return root2d


func _measure(merge: bool) -> Dictionary:
	var node := _build_scene(merge)
	var t0 := Time.get_ticks_usec()
	get_root().add_child(node)
	await process_frame # The layer builds its occluders in its deferred update.
	var layer: TileMapLayer = node.get_node("Layer")
	layer.update_internals()
	var build_ms := (Time.get_ticks_usec() - t0) / 1000.0
	for i in 60:
		await process_frame
	var cpu := 0.0
	var gpu := 0.0
	for i in frames:
		await process_frame
		cpu += RenderingServer.viewport_get_measured_render_time_cpu(vp) + RenderingServer.get_frame_setup_time_cpu()
		gpu += RenderingServer.viewport_get_measured_render_time_gpu(vp)
	# One edit in the middle of the map: erase a cell, update.
	var cell := Vector2i(MAP / 2, MAP / 2)
	var edit_us := 0.0
	for i in 20:
		var t1 := Time.get_ticks_usec()
		layer.set_cell(cell, 0, Vector2i(0, 0) if i % 2 == 0 else Vector2i(-1, -1), 0 if i % 2 == 0 else -1)
		layer.update_internals()
		edit_us += Time.get_ticks_usec() - t1
		await process_frame
	var count := int(layer.call("get_occluder_count")) if layer.has_method("get_occluder_count") else -1
	node.queue_free()
	await process_frame
	return {"count": count, "build_ms": build_ms, "cpu_ms": cpu / frames, "gpu_ms": gpu / frames, "edit_ms": edit_us / 20000.0}


func _run() -> void:
	vp = get_root().get_viewport_rid()
	RenderingServer.viewport_set_measure_render_time(vp, true)
	print("INFO adapter=%s map=%s lights=%d frames=%d rounds=%d" % [RenderingServer.get_video_adapter_name(), map_kind, lights, frames, rounds])
	var has_merge := "occlusion_merge" in TileMapLayer.new()
	for r in rounds:
		for merge in ([false, true] if has_merge else [false]):
			var m := await _measure(merge)
			print("ROW map=%s round=%d merge=%s occluders=%d build_ms=%.1f cpu_ms=%.3f gpu_ms=%.3f edit_ms=%.2f" % [map_kind, r, merge, m.count, m.build_ms, m.cpu_ms, m.gpu_ms, m.edit_ms])
	quit()
