# Card-flip grid benchmark for 3D transforms: 24 cards (6 x 4) that flip, as an HtmlView draws them, on whatever renderer the
# project runs (Vulkan Forward+ on the card under Xvfb by run.sh).
#
#   --modes=flip3d,flip3d_static,flat2d,idle   which pages (default all)   --frames=N  --warmup=N
#
# flip3d         every card is a preserve-3d card (front and back face, backface-visibility: hidden) turning on a CSS animation
# flip3d_static  the same cards held at 35 degrees: the cost of drawing the planes with nothing restyled
# flat2d         the same grid with a 2D turn (scaleX) animation: what a page without 3D pays for the same motion
# idle           the same cards, not moving
# Prints one `RESULT {json}` line per mode: medians over the recorded frames of update_ms (frame start to frame_pre_draw: style,
# layout, display list, canvas items), render_cpu_ms, render_gpu_ms (the viewport's measured times), canvas draw calls and items.
extends Node

const COLS := 6
const ROWS := 4
const CARD_W := 130
const CARD_H := 100

var cfg := {"frames": 240, "warmup": 60, "modes": ["flip3d", "flip3d_static", "flat2d", "idle"]}
var vp_rid: RID
var stamp_frame := 0
var stamp_pre := 0

func _ready() -> void:
	for a in OS.get_cmdline_user_args():
		var s := String(a).trim_prefix("--")
		var kv := s.split("=", true, 1)
		if kv.size() == 2:
			if kv[0] == "modes":
				cfg["modes"] = String(kv[1]).split(",")
			else:
				cfg[kv[0]] = int(kv[1])
	vp_rid = get_viewport().get_viewport_rid()
	RenderingServer.viewport_set_measure_render_time(vp_rid, true)
	RenderingServer.frame_pre_draw.connect(func(): stamp_pre = Time.get_ticks_usec())
	_run.call_deferred()

func _page(mode: String) -> String:
	var css := """
	body{margin:0;background:#1d2128}
	.slot{position:absolute;width:%dpx;height:%dpx;perspective:520px}
	.card{position:relative;width:100%%;height:100%%;transform-style:preserve-3d}
	.f,.b{position:absolute;inset:0;backface-visibility:hidden;border-radius:8px;box-sizing:border-box}
	.f{background:linear-gradient(135deg,#d6453d,#f2a33a);border:4px solid #7a1f1a}
	.b{background:linear-gradient(135deg,#2f6fd0,#35c0b0);border:4px solid #123a7a;transform:rotateY(180deg)}
	.f i,.b i{position:absolute;left:10px;top:10px;width:18px;height:36px;background:#fff;opacity:.9}
	.f s,.b s{position:absolute;left:10px;right:10px;bottom:10px;height:10px;background:#fff;opacity:.6}
	@keyframes flip{from{transform:rotateY(0deg)}to{transform:rotateY(360deg)}}
	@keyframes turn{from{transform:scaleX(1)}50%%{transform:scaleX(-1)}to{transform:scaleX(1)}}
	""" % [CARD_W, CARD_H]
	var cards := ""
	for r in ROWS:
		for c in COLS:
			var i := r * COLS + c
			var pos := "left:%dpx;top:%dpx;" % [20 + c * (CARD_W + 20), 20 + r * (CARD_H + 20)]
			var anim := ""
			match mode:
				"flip3d":
					anim = "animation:flip 4s linear infinite;animation-delay:-%.2fs;" % (i * 0.17)
				"flip3d_static":
					anim = "transform:rotateY(35deg);"
				"flat2d":
					anim = "animation:turn 4s linear infinite;animation-delay:-%.2fs;" % (i * 0.17)
			cards += "<div class=slot style='%s'><div class=card style='%s'><div class=f><i></i><s></s></div><div class=b><i></i><s></s></div></div></div>" % [pos, anim]
	return "<html><head><style>%s</style></head><body>%s</body></html>" % [css, cards]

func _median(a: Array) -> float:
	if a.is_empty():
		return 0.0
	var b := a.duplicate()
	b.sort()
	return float(b[b.size() / 2])

func _run_mode(mode: String) -> Dictionary:
	var view: Control = ClassDB.instantiate("HtmlView")
	view.set("content_minimum_size", false)
	add_child(view)
	view.position = Vector2.ZERO
	view.size = Vector2(1920, 1080)
	view.call("load_html_string", _page(mode))
	for i in int(cfg["warmup"]):
		await get_tree().process_frame
	# The planes' viewports are render targets of their own, so the main viewport's times miss them: measure each, and add them up.
	var vps: Array = view.call("get_paint_stats").viewports
	for v in vps:
		RenderingServer.viewport_set_measure_render_time(v, true)
	var rec := {"update": [], "cpu": [], "gpu": [], "draws": [], "frame": [], "sub_cpu": [], "sub_gpu": []}
	var t_prev := Time.get_ticks_usec()
	for i in int(cfg["frames"]):
		var t0 := Time.get_ticks_usec()
		await get_tree().process_frame
		await RenderingServer.frame_post_draw
		rec["update"].append(float(stamp_pre - t0) / 1000.0)
		rec["cpu"].append(RenderingServer.viewport_get_measured_render_time_cpu(vp_rid))
		rec["gpu"].append(RenderingServer.viewport_get_measured_render_time_gpu(vp_rid))
		var sub_cpu := 0.0
		var sub_gpu := 0.0
		var now_vps: Array = view.call("get_paint_stats").viewports
		for v in now_vps:
			if not vps.has(v):
				RenderingServer.viewport_set_measure_render_time(v, true)
				vps.append(v)
			sub_cpu += RenderingServer.viewport_get_measured_render_time_cpu(v)
			sub_gpu += RenderingServer.viewport_get_measured_render_time_gpu(v)
		rec["sub_cpu"].append(sub_cpu)
		rec["sub_gpu"].append(sub_gpu)
		rec["draws"].append(RenderingServer.get_rendering_info(RenderingServer.RENDERING_INFO_TOTAL_DRAW_CALLS_IN_FRAME))
		rec["frame"].append(float(Time.get_ticks_usec() - t_prev) / 1000.0)
		t_prev = Time.get_ticks_usec()
	var out := {
		"mode": mode,
		"update_ms": snapped(_median(rec["update"]), 0.001),
		"render_cpu_ms": snapped(_median(rec["cpu"]), 0.001),
		"render_gpu_ms": snapped(_median(rec["gpu"]), 0.001),
		"planes_cpu_ms": snapped(_median(rec["sub_cpu"]), 0.001),
		"planes_gpu_ms": snapped(_median(rec["sub_gpu"]), 0.001),
		"planes": (view.call("get_paint_stats").viewports as Array).size(),
		"draw_calls": _median(rec["draws"]),
		"frame_ms": snapped(_median(rec["frame"]), 0.001),
		"items": view.call("get_paint_stats").items,
	}
	view.queue_free()
	await get_tree().process_frame
	await get_tree().process_frame
	return out

func _run() -> void:
	for i in 5:
		await get_tree().process_frame
	print("RESULT_META ", JSON.stringify({"renderer": RenderingServer.get_current_rendering_method(), "driver": RenderingServer.get_current_rendering_driver_name(), "adapter": RenderingServer.get_video_adapter_name()}))
	for mode in cfg["modes"]:
		var r: Dictionary = await _run_mode(String(mode))
		print("RESULT ", JSON.stringify(r))
	get_tree().quit()
