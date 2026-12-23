# The GPU side of painting (tasks 715, 716, 717, 720): each fixture page in a view in a real window (Vulkan, Forward+, under Xvfb), the draw calls
# and the GPU time of its frames, and optionally its picture.
#
#   godot --path modules/html_ui/tests/gpu_paint -s res://gpu.gd -- [--scenes list_icons,shadows] [--warmup 40] [--frames 120] [--shots <dir>] [--move x,y,degrees,scale]
#
# Prints one line, `BENCH {"list_icons": {"draws": 70, "total_draws": 74, "gpu_ms": 0.31}, ...}`, for the queue's metrics (draws is the canvas draw calls of
# the viewport in a frame, total_draws those of every viewport, the layers' own included; gpu_ms the median of the viewport's measured GPU render time; passes the offscreen passes the page holds, a canvas group or a layer's viewport each, canvas_groups the groups, shader_clips and folded_filters the clips and colour filters drawn by the runs' shader instead of a group). run.sh is the check on the pictures and the counts.
extends SceneTree

const SIZE := Vector2i(800, 600)

func _initialize() -> void:
	_run()

func _median(values: Array) -> float:
	if values.is_empty():
		return 0.0
	values.sort()
	return values[values.size() / 2]

func _run() -> void:
	var scenes := PackedStringArray()
	var warmup := 40
	var frames := 120
	var shots := ""
	var move := PackedStringArray()
	var args := OS.get_cmdline_user_args()
	var i := 0
	while i < args.size():
		match args[i]:
			"--scenes":
				i += 1
				scenes = args[i].split(",", false)
			"--warmup":
				i += 1
				warmup = int(args[i])
			"--frames":
				i += 1
				frames = int(args[i])
			"--shots":
				i += 1
				shots = args[i]
			"--move":
				# "x,y,degrees,scale": the view is moved, turned and scaled after the page is drawn (a clip drawn by shader follows the view's transform)
				i += 1
				move = args[i].split(",")
		i += 1
	if scenes.is_empty():
		for f in DirAccess.get_files_at("res://fixtures"):
			if f.ends_with(".html"):
				scenes.append(f.get_basename())
		scenes.sort()
	if not ClassDB.class_exists("HtmlView"):
		printerr("gpu: this build has no HtmlView class")
		quit(2)
		return
	root.size = SIZE
	for k in 12:
		await process_frame
	var vp := root.get_viewport_rid()
	RenderingServer.viewport_set_measure_render_time(vp, true)
	if shots != "":
		DirAccess.make_dir_recursive_absolute(shots)
	var result := {}
	for name in scenes:
		var path := "res://fixtures/%s.html" % name
		var view: Control = ClassDB.instantiate("HtmlView")
		view.set("content_minimum_size", false)
		root.add_child(view)
		view.position = Vector2.ZERO
		view.size = Vector2(SIZE)
		view.call("load_html_string", FileAccess.get_file_as_string(path), path)
		for k in warmup:
			await process_frame
		if move.size() == 4:
			view.position = Vector2(float(move[0]), float(move[1]))
			view.rotation = deg_to_rad(float(move[2]))
			view.scale = Vector2.ONE * float(move[3])
			for k in 4:
				await process_frame
		var gpu := []
		var draws := []
		var total := []
		for k in frames:
			await process_frame
			await RenderingServer.frame_post_draw
			gpu.append(RenderingServer.viewport_get_measured_render_time_gpu(vp))
			draws.append(RenderingServer.viewport_get_render_info(vp, RenderingServer.VIEWPORT_RENDER_INFO_TYPE_CANVAS, RenderingServer.VIEWPORT_RENDER_INFO_DRAW_CALLS_IN_FRAME))
			total.append(RenderingServer.get_rendering_info(RenderingServer.RENDERING_INFO_TOTAL_DRAW_CALLS_IN_FRAME))
		var stats: Dictionary = view.call("get_paint_stats")
		result[name] = {"draws": _median(draws), "total_draws": _median(total), "gpu_ms": snappedf(_median(gpu), 0.0001), "passes": int(stats.get("offscreen_passes", -1)), "groups": int(stats.get("canvas_groups", -1)), "shader_clips": int(stats.get("shader_clips", 0)), "folded_filters": int(stats.get("folded_filters", 0))}
		if shots != "":
			var img := root.get_texture().get_image()
			img.convert(Image.FORMAT_RGBA8)
			img.save_png("%s/%s.png" % [shots, name])
		print("  %s: draws=%d total_draws=%d gpu_ms=%.4f offscreen_passes=%d canvas_groups=%d shader_clips=%d folded_filters=%d" % [name, int(result[name]["draws"]), int(result[name]["total_draws"]), result[name]["gpu_ms"], result[name]["passes"], result[name]["groups"], result[name]["shader_clips"], result[name]["folded_filters"]])
		root.remove_child(view)
		view.free()
		for k in 4:
			await process_frame
	print("BENCH ", JSON.stringify(result))
	quit(0)
