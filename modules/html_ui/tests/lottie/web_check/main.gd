extends Node

# Prints LOTTIEWEB lines for run.mjs: the file loaded (frame count, size), the clock moves, an event fires.

var ended := 0
var loops := 0

func _ready() -> void:
	var view := HtmlView.new()
	view.size = Vector2(400, 300)
	add_child(view)
	view.load_html_string("<body style='margin:0;background:#fff'><lottie id=a src='res://circle.json' autoplay loop style='width:200px;margin:20px'></lottie></body>")
	var a: HtmlElement = view.get_element_by_id("a")
	a.add_event_listener("loop", func(_e): loops += 1)
	print("LOTTIEWEB loaded frames=%d rate=%.1f duration=%.2f" % [a.get_frame_count(), a.get_frame_rate(), a.get_duration() / 1000.0])
	await get_tree().create_timer(0.7).timeout
	var f1 := a.get_current_frame()
	await get_tree().create_timer(0.7).timeout
	var f2 := a.get_current_frame()
	print("LOTTIEWEB frames %.0f %.0f playing=%s" % [f1, f2, str(not a.is_paused())])
	await get_tree().create_timer(1.6).timeout
	print("LOTTIEWEB loops=%d" % loops)
	# What a new frame costs in this runtime: seek, update the page, draw (200 px box, the 100 px composition at 2x).
	a.pause()
	var t0 := Time.get_ticks_usec()
	for i in 200:
		a.set_current_frame(float((i * 7 + 3) % 60))
	print("LOTTIEWEB perf %.0f us per new frame at 200 px" % ((Time.get_ticks_usec() - t0) / 200.0))
	print("LOTTIEWEB done")
