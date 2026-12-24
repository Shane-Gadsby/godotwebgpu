# A look at HtmlElement.on_draw() (task 641): a dashboard card with a sparkline, a radial meter and a minimap, each drawn in its element with
# CanvasItem's calls, in the page's own order and clips. Two pictures, before and after the data changed and queue_draw() was called.
#   xvfb-run -a godot --path modules/html_ui/tests/pixel --rendering-driver vulkan -s res://look_on_draw.gd -- <out dir>
extends SceneTree

const SIZE := Vector2i(640, 360)
const HTML := """<body style="margin:0;background:#0e1420;font:600 14px/1.2 sans-serif;color:#dfe7f5">
<div style="position:absolute;left:20px;top:20px;width:600px;height:320px;border-radius:18px;background:#18212f;overflow:hidden">
  <div style="margin:14px 18px;font-size:16px">Run statistics</div>
  <div id="spark" style="position:absolute;left:18px;top:52px;width:360px;height:150px;border-radius:12px;background:#1d2838"></div>
  <div id="meter" style="position:absolute;left:410px;top:44px;width:170px;height:170px"><div id="pct" style="position:absolute;left:0;top:62px;width:170px;text-align:center;font-size:30px"></div></div>
  <div id="map" style="position:absolute;left:18px;top:222px;width:160px;height:82px;border-radius:41px;overflow:hidden;background:#142033"></div>
  <div style="position:absolute;left:200px;top:236px;width:380px;color:#8fa1bd;font-weight:400">The graph, the meter and the minimap are drawn with draw_polyline(), draw_arc() and draw_circle() inside their elements: the rounded clip of the minimap cuts its drawing and the percentage is an ordinary element over the meter.</div>
</div>
</body>"""
var data := [0.2, 0.35, 0.3, 0.5, 0.45, 0.62, 0.55, 0.7, 0.66, 0.8]
var fill := 0.62
var player := Vector2(60, 40)

func _initialize() -> void:
	_run()

func _shot(path: String) -> void:
	for k in 4:
		await process_frame
	await RenderingServer.frame_post_draw
	var img := root.get_texture().get_image()
	img.save_png(path)

func _run() -> void:
	var out := OS.get_cmdline_user_args()[0]
	DirAccess.make_dir_recursive_absolute(out)
	root.size = SIZE
	root.content_scale_mode = Window.CONTENT_SCALE_MODE_DISABLED
	RenderingServer.set_default_clear_color(Color("0e1420"))
	for k in 12:
		await process_frame
	var view: Control = ClassDB.instantiate("HtmlView")
	view.set("content_minimum_size", false)
	root.add_child(view)
	view.size = Vector2(SIZE)
	view.call("load_html_string", HTML, "res://fixtures/look_on_draw.html")
	view.call("update_now")
	var el := func(id: String) -> Object: return view.call("get_element_by_id", id)
	el.call("spark").call("on_draw", func(d: Object) -> void:
		var s: Vector2 = d.call("get_size")
		for i in 4:
			var y := 14.0 + (s.y - 28.0) * i / 3.0
			d.call("draw_dashed_line", Vector2(14, y), Vector2(s.x - 14, y), Color(1, 1, 1, 0.12), 1.0, 4.0)
		var pts := PackedVector2Array()
		for i in data.size():
			pts.append(Vector2(14 + (s.x - 28) * i / (data.size() - 1.0), s.y - 14 - (s.y - 28) * data[i]))
		var area := PackedVector2Array(pts)
		area.append(Vector2(pts[-1].x, s.y - 14))
		area.append(Vector2(pts[0].x, s.y - 14))
		d.call("draw_colored_polygon", area, Color(0.25, 0.6, 1.0, 0.18))
		d.call("draw_polyline", pts, Color(0.35, 0.7, 1.0), 3.0, true)
		d.call("draw_circle", pts[-1], 5.0, Color.WHITE, true, -1.0, true))
	el.call("meter").call("on_draw", func(d: Object) -> void:
		var c: Vector2 = d.call("get_size") / 2.0
		d.call("draw_arc", c, 68.0, 0.0, TAU, 64, Color(1, 1, 1, 0.1), 12.0, true)
		d.call("draw_arc", c, 68.0, -PI / 2, -PI / 2 + TAU * fill, 64, Color(1.0, 0.62, 0.2), 12.0, true))
	el.call("map").call("on_draw", func(d: Object) -> void:
		for i in 8:
			d.call("draw_line", Vector2(i * 24, 0), Vector2(i * 24 - 40, 82), Color(1, 1, 1, 0.07), 1.0)
		d.call("draw_rect", Rect2(-10, 52, 180, 14), Color(0.3, 0.4, 0.55, 0.5))
		d.call("draw_circle", player, 9.0, Color(1, 0.4, 0.4, 0.35), true, -1.0, true)
		d.call("draw_circle", player, 4.0, Color(1, 0.4, 0.4), true, -1.0, true))
	el.call("pct").set("text_content", "62%")
	await _shot(out + "/look_on_draw_1.png")
	data = [0.4, 0.3, 0.45, 0.4, 0.6, 0.5, 0.35, 0.55, 0.75, 0.7]
	fill = 0.88
	player = Vector2(120, 30)
	el.call("pct").set("text_content", "88%")
	for id in ["spark", "meter", "map"]:
		el.call(id).call("queue_draw")
	await _shot(out + "/look_on_draw_2.png")
	quit()
