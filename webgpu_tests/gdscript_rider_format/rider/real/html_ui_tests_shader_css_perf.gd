# Shaders in CSS: what 100 shaded elements cost. A window on Xvfb (Vulkan), one HtmlView with N boxes in each mode, then per frame:
#   - the CPU time of HtmlView's update (style, layout, display list, painter) for frames where a uniform changes;
#   - the painter's created/freed canvas items on those frames (0 and 0: nothing is recorded again);
#   - the frame time of the whole window.
#
#   xvfb-run -a godot --path modules/html_ui/tests/shader_css --rendering-driver vulkan -s res://perf.gd -- [--count 100] [--frames 240]
#
# Modes: plain (a gradient background, the control), plain_anim (the control with the same 100 style changes a frame and no shader), builtin (the same with filter: hue-rotate(), animated), same (shader backgrounds with one shared set of uniforms, static), anim (every element's
# --shader-progress changes every frame), filter (shader filters, uniforms animated), time (TIME in the shader, nothing changes in CSS).
extends SceneTree

var count := 100
var frames := 240

func _initialize() -> void:
	_run()

func _html(mode: String) -> String:
	var rows := ""
	for i in count:
		var style := "display:inline-block;width:36px;height:24px;margin:1px;vertical-align:top;"
		match mode:
			"plain":
				style += "background:linear-gradient(#36c,#c63)"
			"plain_anim":
				style += "background:linear-gradient(#36c,#c63);--x:0"
			"same":
				style += "background-image:shader(url(res://shaders/plasma.gdshader));--shader-phase:1"
			"anim":
				style += "background-image:shader(url(res://shaders/plasma.gdshader));--shader-phase:%d" % i
			"time":
				style += "background-image:shader(url(res://shaders/plasma.gdshader));--shader-speed:2"
			"builtin":
				style += "background:#369;filter:hue-rotate(%ddeg)" % i
			"filter":
				style += "background:#369;filter:shader(url(res://shaders/wave.gdshader));--shader-phase:%d;-godot-material-margin:2px" % i
		rows += "<div id=e%d style='%s'></div>" % [i, style]
	return "<body style='margin:0;background:#222'>%s</body>" % rows

func _run() -> void:
	var args := OS.get_cmdline_user_args()
	for i in args.size():
		if args[i] == "--count" and i + 1 < args.size():
			count = int(args[i + 1])
		if args[i] == "--frames" and i + 1 < args.size():
			frames = int(args[i + 1])
	root.size = Vector2i(800, 600)
	for k in 10:
		await process_frame
	print("perf: %d elements, %d frames, adapter %s" % [count, frames, RenderingServer.get_video_adapter_name()])
	for mode in ["plain", "plain_anim", "same", "anim", "time", "builtin", "filter"]:
		var view: Control = ClassDB.instantiate("HtmlView")
		view.set("content_minimum_size", false)
		root.add_child(view)
		view.size = Vector2(800, 600)
		view.call("load_html_string", _html(mode), "res://perf.html")
		view.call("update_now")
		for k in 20:
			await process_frame
		var els := []
		if mode == "anim" or mode == "filter" or mode == "plain_anim" or mode == "builtin":
			for i in count:
				els.append(view.call("get_element_by_id", "e%d" % i))
		var cpu := 0.0
		var last_update := -1
		var replays := 0
		var t_style := 0
		var t_layout := 0
		var t_list := 0
		var t_paint := 0
		var created := 0
		var freed := 0
		var t0 := Time.get_ticks_usec()
		for f in frames:
			var c0 := Time.get_ticks_usec()
			if mode == "anim":
				for i in count:
					els[i].call("set_style", "--shader-phase", str((i + f) * 0.05))
			elif mode == "plain_anim":
				for i in count:
					els[i].call("set_style", "--x", str((i + f) * 0.05))
			elif mode == "builtin":
				for i in count:
					els[i].call("set_style", "filter", "hue-rotate(%ddeg)" % (i + f))
			elif mode == "filter":
				for i in count:
					els[i].call("set_style", "--shader-phase", str((i + f) * 0.05))
			view.call("update_now")
			cpu += Time.get_ticks_usec() - c0
			var st: Dictionary = view.call("get_paint_stats")
			if int(st.get("updates", 0)) != last_update:  # the stats are the last replay's: count each replay once
				last_update = int(st.get("updates", 0))
				created += int(st.get("created", 0))
				freed += int(st.get("freed", 0))
				var tm: Dictionary = view.call("get_update_timings")
				t_style += int(tm.get("style", 0))
				t_layout += int(tm.get("layout", 0))
				t_list += int(tm.get("display_list", 0))
				t_paint += int(tm.get("paint", 0))
				replays += 1
			await process_frame
		var total := (Time.get_ticks_usec() - t0) / 1000.0
		var n := maxf(replays, 1.0) * 1000.0
		print(
				"  %-10s update %.3f ms/frame (style %.3f, layout %.3f, display list %.3f, painter %.3f ms over %d replays), frame %.3f ms, items created %d freed %d" % [
					mode, cpu / frames / 1000.0, t_style / n, t_layout / n, t_list / n, t_paint / n, replays,
					total / frames, created, freed])
		root.remove_child(view)
		view.free()
		for k in 5:
			await process_frame
	quit(0)
