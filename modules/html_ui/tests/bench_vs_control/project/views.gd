extends Control
# Many views at once (bench.gd adds this node for "--mode=views"): N copies of one small card, each an HtmlView of its own or
# a Control tree, idle, with one card rewritten per frame, and with every card rewritten. One process measures one
# implementation at every count, so the cost of the empty scene (count 0) is taken out in the same process.
#   --impl=html|control  --counts=0,1,10,50,200  --frames=600  --warmup=60
# Prints "BENCH_RESULT {...}" (on the web also window.BENCH_RESULT): views.n<count>.<state>.{update_us, render_cpu_us, draws}
# (states: idle, one, all, and idle2, idle again after the busy ones),
# views.n<count>.{ready_ms, rss_kb, malloc_kb}, and per_view.<state>_us = (update_us at the largest count - at 0) / that count.
# update_us is SceneTree.process_frame to RenderingServer.frame_pre_draw: the main thread's work before it draws. It is a mean
# without the slowest tenth, so work done only every few frames still counts.
# Before measuring, one card is updated twice and read back: a release export skips a call to a method that does not exist
# without a word, so a run whose update changes nothing prints BENCH_FAILED and no result.

const Base := preload("res://screens/base.gd")
const CARD := Vector2(96, 108)
const COLUMNS := 20
const CSS := "* { box-sizing: border-box; } body { margin: 0; font-size: 13px; color: #e8ecf4; } .card { position: absolute; left: 2px; top: 2px; width: 92px; height: 104px; background: #1d2330; border: 1px solid #333c52; border-radius: 8px; } .card > * { position: absolute; left: 7px; width: 76px; height: 18px; line-height: 18px; white-space: nowrap; overflow: hidden; } .name { top: 7px; } .bar { top: 31px; background: #2b3243; } .bar div { width: 60px; height: 18px; background: #d03a3a; } .value { top: 55px; color: #8a93a8; } button { top: 75px; height: 22px; margin: 0; padding: 0; font-size: 13px; color: #e8ecf4; background: #2b3243; border: 1px solid #333c52; border-radius: 6px; }"

var cfg := {"impl": "html", "counts": "0,1,10,50,200", "frames": "600", "warmup": "60"}
var stamp_start := 0
var stamp_pre := 0
var vp_rid: RID

func setup(p_args: Dictionary) -> void:
	for k in cfg:
		if p_args.has(k):
			cfg[k] = String(p_args[k])

func _ready() -> void:
	vp_rid = get_viewport().get_viewport_rid()
	RenderingServer.viewport_set_measure_render_time(vp_rid, true)
	get_tree().process_frame.connect(func(): stamp_start = Time.get_ticks_usec())
	RenderingServer.frame_pre_draw.connect(func(): stamp_pre = Time.get_ticks_usec())
	_run.call_deferred()

func _frames(p_n: int) -> void:
	for i in p_n:
		await get_tree().process_frame

func _rss_kb() -> float:
	var f := FileAccess.open("/proc/self/status", FileAccess.READ)
	while f and not f.eof_reached():
		var l := f.get_line()
		if l.begins_with("VmRSS"):
			return l.split(":")[1].to_float()
	return 0.0

func _trimmed_mean(p_values: PackedFloat64Array) -> float:
	p_values.sort()
	var n := maxi(1, int(p_values.size() * 0.9))
	var total := 0.0
	for i in n:
		total += p_values[i]
	return total / n

# One card: {"set": Callable(int), "read": Callable() -> [value text, fill width]}.
func _control_card(p_parent: Control, p_theme: Theme, p_i: int) -> Dictionary:
	var root := Panel.new()
	root.theme = p_theme
	root.position = Vector2(2, 2)
	root.size = Vector2(92, 104)
	var holder := Control.new()
	holder.position = Vector2(p_i % COLUMNS, p_i / COLUMNS) * CARD
	holder.size = CARD
	holder.add_child(root)
	var title := Label.new()
	title.text = "Unit %d" % p_i
	var bar := ColorRect.new()
	bar.color = Base.SLOT
	var fill := ColorRect.new()
	fill.color = Base.HP
	fill.size = Vector2(60, 18)
	bar.add_child(fill)
	var value := Label.new()
	value.text = "HP 100"
	value.add_theme_color_override("font_color", Base.MUTED)
	var button := Button.new()
	button.text = "Use"
	for c in [[title, 7, 18], [bar, 31, 18], [value, 55, 18], [button, 75, 22]]:
		var node: Control = c[0]
		if node is Label:
			node.clip_text = true
		root.add_child(node)
		node.position = Vector2(7, c[1])
		node.size = Vector2(76, c[2])
	p_parent.add_child(holder)
	return {"set": func(p_frame: int):
		value.text = "HP %d" % (p_frame % 100)
		fill.size.x = 1 + p_frame % 75,
		"read": func() -> Array: return [value.text, fill.size.x]}

func _html_card(p_parent: Control, p_i: int) -> Dictionary:
	var view := HtmlView.new()
	view.position = Vector2(p_i % COLUMNS, p_i / COLUMNS) * CARD
	view.size = CARD
	view.content_minimum_size = false
	p_parent.add_child(view)
	view.add_stylesheet_string(CSS)
	view.load_html_string("<div class=\"card\"><div class=\"name\">Unit %d</div><div class=\"bar\"><div id=\"fill\"></div></div><div class=\"value\" id=\"value\">HP 100</div><button>Use</button></div>" % p_i)
	var value := view.get_element_by_id("value")
	var fill := view.get_element_by_id("fill")
	return {"set": func(p_frame: int):
		value.text_content = "HP %d" % (p_frame % 100)
		fill.set_style("width", "%dpx" % (1 + p_frame % 75)),
		"read": func() -> Array: return [value.text_content, fill.get_style("width")]}

func _make_theme() -> Theme:
	var t: Theme = Base.new().make_theme()
	t.default_font_size = 13
	t.set_stylebox("normal", "Button", Base.flat(Base.SLOT, 6, Base.BORDER, 1))
	return t

func _measure(p_cards: Array, p_updating: int) -> Dictionary:
	var update := PackedFloat64Array()
	var rcpu := 0.0
	var draws := 0.0
	var warmup := int(cfg.warmup)
	var frames := int(cfg.frames)
	for i in warmup + frames + 1:
		await get_tree().process_frame
		# stamp_pre and stamp_start: stamp_start was just rewritten for this frame, stamp_pre is the previous frame's.
		if i > warmup:
			update.append(stamp_pre - previous_start)
			rcpu += (RenderingServer.viewport_get_measured_render_time_cpu(vp_rid) + RenderingServer.get_frame_setup_time_cpu()) * 1000.0
			draws += Performance.get_monitor(Performance.RENDER_TOTAL_DRAW_CALLS_IN_FRAME)
		previous_start = stamp_start
		for c in mini(p_updating, p_cards.size()):
			p_cards[c].set.call(i)
	return {"update_us": _trimmed_mean(update), "render_cpu_us": rcpu / update.size(), "draws": draws / update.size()}

var previous_start := 0

func _fail(p_why: String) -> void:
	printerr("BENCH_FAILED ", p_why)
	if OS.has_feature("web"):
		JavaScriptBridge.eval("window.BENCH_RESULT = " + JSON.stringify(JSON.stringify({"failed": p_why})) + "; window.BENCH_DONE = true;")
	get_tree().quit(1)

func _run() -> void:
	var theme_ := _make_theme()
	var counts: Array = []
	for c in String(cfg.counts).split(","):
		counts.append(int(c))
	# Warm fonts, shaders and pipelines before the first measured count.
	var warm := Control.new()
	add_child(warm)
	var first := _html_card(warm, 0) if cfg.impl == "html" else _control_card(warm, theme_, 0)
	for i in 10:
		await _frames(1)
		first.set.call(i)
	first.set.call(1)
	var read_1: Variant = first.read.call()
	first.set.call(2)
	var read_2: Variant = first.read.call()
	if not (read_1 is Array and read_2 is Array and read_1.size() == 2 and read_2.size() == 2 and read_1[0] != read_2[0] and read_1[1] != read_2[1]):
		_fail("an update did not change both the text and the bar width (%s, then %s)" % [read_1, read_2])
		return
	warm.queue_free()
	await _frames(5)
	var views := {}
	for n in counts:
		var holder := Control.new()
		holder.size = Base.SIZE
		add_child(holder)
		var rss0 := _rss_kb()
		var heap0 := HtmlView.get_malloc_memory_usage()
		var t0 := Time.get_ticks_usec()
		var cards: Array = []
		for i in n:
			cards.append(_html_card(holder, i) if cfg.impl == "html" else _control_card(holder, theme_, i))
		await RenderingServer.frame_pre_draw
		var out := {"ready_ms": (Time.get_ticks_usec() - t0) / 1000.0}
		await _frames(30)
		out["rss_kb"] = _rss_kb() - rss0
		if heap0 >= 0:
			out["malloc_kb"] = (HtmlView.get_malloc_memory_usage() - heap0) / 1024.0
		out["idle"] = await _measure(cards, 0)
		out["one"] = await _measure(cards, 1)
		out["all"] = await _measure(cards, n)
		# Idle once more, after the two busy states: a first-measured state also pays for whatever is still settling after creation
		# (on the web that was twice the render CPU of the same idle views later, task 922).
		out["idle2"] = await _measure(cards, 0)
		views["n%d" % n] = out
		printerr("bench: ", cfg.impl, " ", n, " views done")
		holder.queue_free()
		await _frames(5)
	var per_view := {}
	var most: int = counts.max()
	if most > 0 and views.has("n0"):
		for state in ["idle", "one", "all", "idle2"]:
			per_view[state + "_us"] = (views["n%d" % most][state].update_us - views.n0[state].update_us) / most
	var meta := {"impl": cfg.impl, "renderer": RenderingServer.get_current_rendering_method(), "adapter": RenderingServer.get_video_adapter_name(), "debug": OS.is_debug_build()}
	var text := JSON.stringify({"meta": meta, "per_view": per_view, "views": views})
	print("BENCH_RESULT ", text)
	if OS.has_feature("web"):
		JavaScriptBridge.eval("window.BENCH_RESULT = " + JSON.stringify(text) + "; window.BENCH_DONE = true;")
	else:
		get_tree().quit()
