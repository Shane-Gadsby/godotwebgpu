extends Control
# Control vs HtmlView benchmark harness. For each screen it builds the Control version and the HtmlView version in turn,
# several rounds each (the order flips every round, so a drifting machine hits both alike), and records per frame:
#   frame_ms     time between the starts of two frames (what a player sees; GPU or present bound when uncapped)
#   update_ms    start of the frame to RenderingServer.frame_pre_draw: scripts, input, containers, notifications, HtmlView
#                style/layout/paint recording, canvas item updates: the main thread's work before it draws
#   script_ms    the screen's own per-frame code (setting texts, widths, values, input injection)
#   draw_ms      pre_draw to post_draw: recording and submitting the frame, and presenting it
#   render_cpu_ms / render_gpu_ms   the viewport's measured render times (RenderingServer.viewport_get_measured_render_time_*)
#   draw_calls / canvas_objects     the viewport's canvas draw calls and drawn objects (instances) in the frame
#   sheets/style/layout/display_list/paint _ms   HtmlView.get_update_stats() (HtmlView only), from frames after the timed ones
# and once per build: load_build_ms (the code that builds it), load_first_frame_ms (until the first frame is drawn),
# memory, nodes, canvas items; then the input latency of a scripted click. Results go out as JSON ("BENCH_RESULT ...").
# Arguments after "--": --frames=N --warmup=N --rounds=N --clicks=N --only=a,b --impls=control,html --shots=<dir> (a PNG of each
# screen after its warm-up frames, to compare the two versions by eye; web: the same arguments in the URL query).
# --ballast=N draws, every second frame, a 1920x1080 viewport of its own whose shader loops N times a pixel: a UI alone leaves the
# card at low clocks, where the GPU times and their ratio are not those of a game. The end of the ballast's work can fall into the
# measured viewport's time (about 0.2 ms, more than the UI), so render_gpu_ms then counts only the frames without it.

const Base := preload("res://screens/base.gd")
const SCREENS := {
	"main_menu": preload("res://screens/main_menu.gd"),
	"hud": preload("res://screens/hud.gd"),
	"inventory": preload("res://screens/inventory.gd"),
	"list": preload("res://screens/list.gd"),
	"list_cv": preload("res://screens/list_cv.gd"),
	"settings": preload("res://screens/settings.gd"),
	"transitions": preload("res://screens/transitions.gd"),
	"tooltips": preload("res://screens/tooltips.gd"),
	"dialogue": preload("res://screens/dialogue.gd"),
	"deep_nesting": preload("res://screens/deep_nesting.gd"),
}

var cfg := {"frames": 240, "warmup": 40, "rounds": 3, "clicks": 20, "only": [], "impls": ["control", "html"], "shots": ""}
var vp_rid: RID
var ballast: SubViewport
var stamp_pre := 0
var stamp_post := 0
var click_stamp := -1

func _args() -> Dictionary:
	var out := {}
	var raw: Array = []
	if OS.has_feature("web"):
		var q: String = str(JavaScriptBridge.eval("window.location.search"))
		raw = q.trim_prefix("?").split("&")
	else:
		raw = OS.get_cmdline_user_args()
	for a in raw:
		var s := String(a).trim_prefix("--")
		var kv := s.split("=", true, 1)
		if kv.size() == 2:
			# A URL query arrives percent-encoded ("0%2C200" for "0,200").
			out[kv[0].uri_decode()] = kv[1].uri_decode()
	return out

func _ready() -> void:
	var a := _args()
	if a.get("mode", "") == "views": # many HtmlViews in one scene: views.gd
		var views: Control = load("res://views.gd").new()
		views.setup(a)
		add_child(views)
		return
	for k in ["frames", "warmup", "rounds", "clicks"]:
		if a.has(k):
			cfg[k] = int(a[k])
	if a.has("ballast"):
		_add_ballast(int(a["ballast"]))
	if a.has("shots"):
		cfg["shots"] = String(a["shots"])
	if a.has("only"):
		cfg["only"] = String(a["only"]).split(",")
	if a.has("impls"):
		cfg["impls"] = String(a["impls"]).split(",")
	Base.vp = get_viewport()
	vp_rid = get_viewport().get_viewport_rid()
	RenderingServer.viewport_set_measure_render_time(vp_rid, true)
	RenderingServer.frame_pre_draw.connect(func(): stamp_pre = Time.get_ticks_usec())
	RenderingServer.frame_post_draw.connect(func(): stamp_post = Time.get_ticks_usec())
	_run.call_deferred()

func _add_ballast(p_loops: int) -> void:
	if p_loops <= 0:
		return
	ballast = SubViewport.new()
	ballast.size = Base.SIZE
	ballast.render_target_update_mode = SubViewport.UPDATE_DISABLED
	get_tree().process_frame.connect(_ballast_frame)
	ballast.disable_3d = true
	var shader := Shader.new()
	shader.code = """shader_type canvas_item;
uniform int loops;
void fragment() {
	float v = UV.x + TIME;
	for (int i = 0; i < loops; i++) {
		v = fract(sin(v * 12.9898 + UV.y) * 43758.5453);
	}
	COLOR = vec4(vec3(v), 1.0);
}"""
	var mat := ShaderMaterial.new()
	mat.shader = shader
	mat.set_shader_parameter("loops", p_loops)
	var rect := ColorRect.new()
	rect.size = Base.SIZE
	rect.material = mat
	ballast.add_child(rect)
	add_child(ballast)
	RenderingServer.viewport_set_measure_render_time(ballast.get_viewport_rid(), true)

func _ballast_frame() -> void:
	if Engine.get_process_frames() % 2 == 0:
		ballast.render_target_update_mode = SubViewport.UPDATE_ONCE

func _frames(p_n: int) -> void:
	for i in p_n:
		await get_tree().process_frame

func _run() -> void:
	await _frames(3)
	await _warm_up()
	var result := {
		"meta": {
			"engine": Engine.get_version_info().get("string", ""),
			"os": OS.get_name(),
			"web": OS.has_feature("web"),
			"renderer": RenderingServer.get_current_rendering_method(),
			"driver": RenderingServer.get_current_rendering_driver_name(),
			"adapter": RenderingServer.get_video_adapter_name(),
			"window": [DisplayServer.window_get_size().x, DisplayServer.window_get_size().y],
			"viewport": [Base.SIZE.x, Base.SIZE.y],
			"frames": cfg.frames, "warmup": cfg.warmup, "rounds": cfg.rounds, "clicks": cfg.clicks,
			"memory_tracked": Performance.get_monitor(Performance.MEMORY_STATIC) > 0,
			"malloc_memory_tracked": HtmlView._get_malloc_memory_usage() >= 0,
		},
		"screens": {},
	}
	for name in SCREENS:
		if not cfg.only.is_empty() and not cfg.only.has(name):
			continue
		var runs := {}
		for impl in cfg.impls:
			runs[impl] = []
		for r in cfg.rounds:
			var order: Array = cfg.impls.duplicate()
			if r % 2 == 1:
				order.reverse()
			for impl in order:
				runs[impl].append(await _run_one(name, impl))
		var s := {}
		for impl in cfg.impls:
			s[impl] = _aggregate(runs[impl])
		result.screens[name] = s
		printerr("bench: ", name, " done")
	var text := JSON.stringify(result)
	print("BENCH_RESULT ", text)
	if OS.has_feature("web"):
		JavaScriptBridge.eval("window.BENCH_RESULT = " + JSON.stringify(text) + "; window.BENCH_DONE = true;")
	else:
		get_tree().quit()

# One throwaway of each kind, so fonts, shaders and pipelines are warm before the first measured build.
func _warm_up() -> void:
	for name in SCREENS:
		for impl in ["control", "html"]:
			var holder := Control.new()
			holder.size = Base.SIZE
			add_child(holder)
			var scr = SCREENS[name].new()
			scr.holder = holder
			if impl == "control":
				scr.build_control(holder)
			else:
				scr.build_html(holder)
			await _frames(2)
			holder.queue_free()
			await _frames(2)
		if name == "list":
			break # The two big builds of the first screens warm what matters; the 5,000 rows are not worth it twice.

func _count_canvas_items(p_node: Node) -> int:
	var n := 0
	if p_node is CanvasItem and (p_node as CanvasItem).visible:
		n = 1
	for c in p_node.get_children():
		n += _count_canvas_items(c)
	return n

func _count_elements(p_el: HtmlElement) -> int:
	var n := 1
	for c in p_el.get_children():
		n += _count_elements(c)
	return n

func _vram() -> int:
	return int(RenderingServer.get_rendering_info(RenderingServer.RENDERING_INFO_VIDEO_MEM_USED))

func _run_one(p_name: String, p_impl: String) -> Dictionary:
	var holder := Control.new()
	holder.size = Base.SIZE
	add_child(holder)
	var scr = SCREENS[p_name].new()
	scr.holder = holder
	scr.clicked.connect(func(): click_stamp = Time.get_ticks_usec())
	await _frames(8)
	var mem0 := int(Performance.get_monitor(Performance.MEMORY_STATIC))
	var heap0 := HtmlView._get_malloc_memory_usage()
	var vram0 := _vram()
	var nodes0 := int(Performance.get_monitor(Performance.OBJECT_NODE_COUNT))
	var t0 := Time.get_ticks_usec()
	if p_impl == "control":
		scr.build_control(holder)
	else:
		scr.build_html(holder)
	var t_build := Time.get_ticks_usec() - t0
	await RenderingServer.frame_post_draw
	var t_first := Time.get_ticks_usec() - t0
	var t_ready := stamp_pre - t0 # Until the frame was ready to draw: build, style, layout, canvas items, without the present.
	await _frames(5)
	var mem1 := int(Performance.get_monitor(Performance.MEMORY_STATIC))
	var heap1 := HtmlView._get_malloc_memory_usage()
	var out := {
		"load_build_ms": t_build / 1000.0,
		"load_first_frame_ms": t_first / 1000.0,
		"load_ready_ms": t_ready / 1000.0,
		"video_memory_kb": (_vram() - vram0) / 1024.0,
		"nodes": int(Performance.get_monitor(Performance.OBJECT_NODE_COUNT)) - nodes0,
	}
	if mem0 > 0 or mem1 > 0:
		out["memory_static_kb"] = (mem1 - mem0) / 1024.0
	if heap0 >= 0 and heap1 >= 0:
		out["memory_malloc_kb"] = (heap1 - heap0) / 1024.0
	if p_impl == "html":
		out["elements"] = _count_elements(scr.view.get_document_element())
		out["canvas_items"] = scr.view.get_paint_stats().items
	else:
		out["canvas_items"] = _count_canvas_items(holder)
	out["frame"] = await _measure_frames(scr, p_impl)
	if cfg.shots != "":
		var img := get_viewport().get_texture().get_image()
		img.save_png("%s/%s_%s.png" % [cfg.shots, p_name, p_impl])
	out["click"] = await _measure_clicks(scr, p_impl)
	out["extra"] = scr.extra_stats(p_impl)
	holder.queue_free()
	await _frames(3)
	return out

func _measure_frames(p_scr, p_impl: String) -> Dictionary:
	var rec := {}
	var timed: int = cfg.warmup + cfg.frames
	# The HtmlView's own numbers come from frames after the timed ones: reading them each frame made the HtmlView's next update
	# slower (about 17 us on the main menu, board task 1008), and Control has nothing like them. Both sides run these frames.
	var total: int = timed + maxi(cfg.frames / 4, 30)
	var start_prev := 0
	var update_prev := 0 # where update_ms starts: after the harness's own reads below
	var script_prev := 0
	var last_serial := 0
	var prev_delta := 0.016
	for i in total + 1:
		await get_tree().process_frame
		var now := Time.get_ticks_usec()
		if i > cfg.warmup and i <= timed and start_prev > 0:
			# Frame i-1 is complete: its stamps are the latest ones.
			_add(rec, "frame_ms", (now - start_prev) / 1000.0)
			_add(rec, "update_ms", (stamp_pre - update_prev) / 1000.0)
			_add(rec, "draw_ms", (stamp_post - stamp_pre) / 1000.0)
			_add(rec, "script_ms", script_prev / 1000.0)
			_add(rec, "process_ms", Performance.get_monitor(Performance.TIME_PROCESS) * 1000.0)
			_add(rec, "render_cpu_ms", RenderingServer.viewport_get_measured_render_time_cpu(vp_rid))
			var gpu := RenderingServer.viewport_get_measured_render_time_gpu(vp_rid)
			if ballast:
				_add(rec, "gpu_phase_%d" % (Engine.get_process_frames() % 2), gpu)
				var cost := RenderingServer.viewport_get_measured_render_time_gpu(ballast.get_viewport_rid())
				if cost > 0.0:
					_add(rec, "ballast_gpu_ms", cost)
			else:
				_add(rec, "render_gpu_ms", gpu)
			_add(rec, "draw_calls", RenderingServer.viewport_get_render_info(vp_rid, RenderingServer.VIEWPORT_RENDER_INFO_TYPE_CANVAS, RenderingServer.VIEWPORT_RENDER_INFO_DRAW_CALLS_IN_FRAME))
			_add(rec, "canvas_objects", RenderingServer.viewport_get_render_info(vp_rid, RenderingServer.VIEWPORT_RENDER_INFO_TYPE_CANVAS, RenderingServer.VIEWPORT_RENDER_INFO_OBJECTS_IN_FRAME))
		elif i > timed + 1 and p_scr.view:
			var d: Dictionary = p_scr.view.get_update_stats()
			var serial: int = p_scr.view.get_paint_stats().updates
			var fresh := serial != last_serial # A frame whose update did not run keeps the last timings: count it as 0.
			last_serial = serial
			for k in ["sheets", "style", "layout", "display_list", "paint"]:
				_add(rec, k + "_ms", (d[k] / 1000.0) if fresh else 0.0)
			_add(rec, "html_updates", 1 if fresh else 0)
		elif i == timed + 1 and p_scr.view:
			last_serial = p_scr.view.get_paint_stats().updates
		prev_delta = get_process_delta_time()
		start_prev = now
		# update_ms starts here, after the bookkeeping above (frame_ms still counts from the frame's start).
		update_prev = Time.get_ticks_usec()
		var s0 := update_prev
		if i < total:
			p_scr.step(p_impl, i, prev_delta)
		script_prev = Time.get_ticks_usec() - s0
	var out := {}
	for k in rec:
		out[k] = _stats(rec[k])
	if ballast:
		# The times come back some frames later, always as many: one of the two phases is the one without the ballast, the cheaper one.
		out["render_gpu_ms"] = out["gpu_phase_0"] if out["gpu_phase_0"].median <= out["gpu_phase_1"].median else out["gpu_phase_1"]
	return out

# The scripted click: the pointer arrives one frame before, then a press and a release in one frame (a Button and an HTML
# click both fire on release). handler_ms: until the screen's handler ran. visible_ms: until the frame that shows the change
# has been drawn.
func _measure_clicks(p_scr, p_impl: String) -> Dictionary:
	var handler: Array = []
	var visible: Array = []
	var misses := 0
	for k in cfg.clicks if p_scr.has_click_target(p_impl) else 0:
		await _frames(3)
		var pos: Vector2 = p_scr.click_position(p_impl)
		Base.inject_motion(pos)
		await get_tree().process_frame
		click_stamp = -1
		var t0 := Time.get_ticks_usec()
		for pressed in [true, false]:
			var e := InputEventMouseButton.new()
			e.position = pos
			e.global_position = pos
			e.button_index = MOUSE_BUTTON_LEFT
			e.pressed = pressed
			e.button_mask = MOUSE_BUTTON_MASK_LEFT if pressed else 0
			get_viewport().push_input(e, true)
		await RenderingServer.frame_post_draw
		var t1 := Time.get_ticks_usec()
		if click_stamp < 0:
			misses += 1
			continue
		if k >= 2: # The first two warm the handler and the new text.
			handler.append((click_stamp - t0) / 1000.0)
			visible.append((t1 - t0) / 1000.0)
	return {"handler_ms": _stats(handler), "visible_ms": _stats(visible), "misses": misses}

func _add(p_rec: Dictionary, p_key: String, p_value: float) -> void:
	if not p_rec.has(p_key):
		p_rec[p_key] = []
	p_rec[p_key].append(p_value)

static func _stats(p_values: Array) -> Dictionary:
	if p_values.is_empty():
		return {"n": 0, "median": 0.0, "mean": 0.0, "p99": 0.0, "low1": 0.0, "min": 0.0, "max": 0.0}
	var v := p_values.duplicate()
	v.sort()
	var n := v.size()
	var sum := 0.0
	for x in v:
		sum += x
	var worst := maxi(1, n / 100)
	var low := 0.0
	for k in worst:
		low += v[n - 1 - k]
	return {
		"n": n,
		"median": v[n / 2],
		"mean": sum / n,
		"p99": v[mini(n - 1, int(n * 0.99))],
		"low1": low / worst, # Mean of the slowest 1% of the values (the "1% low" in frame time; fps = 1000 / this).
		"min": v[0],
		"max": v[n - 1],
	}

# Rounds of one implementation of one screen: per-round medians go out so the runner can show the spread, and the
# pooled statistics of every frame of every round.
func _aggregate(p_rounds: Array) -> Dictionary:
	var out := {"rounds": p_rounds.size()}
	var scalars := ["load_build_ms", "load_ready_ms", "load_first_frame_ms", "memory_malloc_kb", "memory_static_kb", "video_memory_kb", "nodes", "elements", "canvas_items"]
	for k in scalars:
		var vals := []
		for r in p_rounds:
			if r.has(k):
				vals.append(r[k])
		if not vals.is_empty():
			out[k] = _stats(vals)
	# Per-frame metrics: median of the round medians, spread of them, the worst p99 and the mean of the 1% lows.
	var frame := {}
	for k in p_rounds[0].frame:
		var meds := []
		var p99s := []
		var lows := []
		var means := []
		for r in p_rounds:
			if r.frame.has(k):
				meds.append(r.frame[k].median)
				p99s.append(r.frame[k].p99)
				lows.append(r.frame[k].low1)
				means.append(r.frame[k].mean)
		frame[k] = {"median": _stats(meds).median, "round_medians": meds, "mean": _stats(means).median, "p99": _stats(p99s).median, "low1": _stats(lows).median}
	out["frame"] = frame
	var click := {}
	for k in ["handler_ms", "visible_ms"]:
		var meds := []
		for r in p_rounds:
			if r.click[k].n > 0:
				meds.append(r.click[k].median)
		click[k] = {"round_medians": meds}
		if not meds.is_empty(): # No median at all, not 0 ms, for a version with no click target.
			click[k]["median"] = _stats(meds).median
	var misses := 0
	for r in p_rounds:
		misses += r.click.misses
	click["misses"] = misses
	out["click"] = click
	if p_rounds[0].has("extra"):
		out["extra"] = p_rounds[0].extra
	return out
