# HtmlElement.on_draw() on a real window (task 641): what a script draws inside an element is part of the page. It sits over the element's
# background, under what has a later z-index and under the element's children, inside a rounded overflow clip, an opacity and a transform
# around it, and queue_redraw() changes it. Run (the renderer is the method name of --rendering-method; on_draw_run.sh does all three):
#
#   xvfb-run -a godot --path modules/html_ui/tests/pixel --rendering-driver vulkan -s res://on_draw_check.gd [-- <out dir>]
extends SceneTree

const SIZE := Vector2i(400, 300)
const HTML := """<body style="margin:0;background:#fff">
<div id="a" style="position:absolute;left:10px;top:10px;width:100px;height:100px;background:#ddd"></div>
<div id="over" style="position:absolute;left:70px;top:10px;width:50px;height:40px;background:#00f;z-index:2"></div>
<div id="clip" style="position:absolute;left:150px;top:10px;width:120px;height:120px;overflow:hidden;border-radius:60px"><div id="g" style="width:120px;height:120px"></div></div>
<div id="half" style="position:absolute;left:290px;top:10px;width:100px;height:100px;opacity:0.5"></div>
<div id="rot" style="position:absolute;left:10px;top:150px;width:100px;height:100px;transform:rotate(45deg)"></div>
<div id="kids" style="position:absolute;left:150px;top:150px;width:100px;height:100px"><div style="margin:10px;width:30px;height:30px;background:#f0f"></div></div>
<div id="own" style="position:absolute;left:150px;top:262px;width:100px;height:30px;border-radius:15px;overflow:hidden"></div>
<div id="shapes" style="position:absolute;left:290px;top:150px;width:100px;height:100px"></div>
</body>"""
var failures := 0
var out_dir := ""

func _initialize() -> void:
	_run()

func _check(ok: bool, what: String) -> void:
	print("%s: %s" % ["ok  " if ok else "FAIL", what])
	if not ok:
		failures += 1

func _near(img: Image, x: int, y: int, want: Color, tol := 0.06) -> bool:
	var c := img.get_pixel(x, y)
	return absf(c.r - want.r) <= tol and absf(c.g - want.g) <= tol and absf(c.b - want.b) <= tol

func _shot(name: String) -> Image:
	for k in 4:
		await process_frame
	await RenderingServer.frame_post_draw
	var img := root.get_texture().get_image()
	img.convert(Image.FORMAT_RGBA8)
	if out_dir != "":
		img.save_png("%s/%s.png" % [out_dir, name])
	return img

func _run() -> void:
	var args := OS.get_cmdline_user_args()
	if args.size() > 0:
		out_dir = args[0]
		DirAccess.make_dir_recursive_absolute(out_dir)
	root.size = SIZE
	root.content_scale_mode = Window.CONTENT_SCALE_MODE_DISABLED
	RenderingServer.set_default_clear_color(Color.WHITE)
	for k in 12:
		await process_frame
	var view: Control = ClassDB.instantiate("HtmlView")
	view.set("fit_content", false)
	root.add_child(view)
	view.size = Vector2(SIZE)
	view.call("load_html_string", HTML, "res://fixtures/on_draw.html")
	view.call("update_now")
	var state := {"color": Color.RED, "calls": 0}
	var el := func(id: String) -> Object: return view.call("get_element_by_id", id)
	# a: a red square in the middle of a grey box, which a later z-index covers in part.
	el.call("a").call("on_draw", func(d: Object) -> void:
		state["calls"] += 1
		d.call("draw_rect", Rect2(20, 20, 60, 60), state["color"]))
	el.call("g").call("on_draw", func(d: Object) -> void:
		d.call("draw_rect", Rect2(Vector2.ZERO, d.call("get_size")), Color(0, 0.6, 0)))
	el.call("half").call("on_draw", func(d: Object) -> void:
		d.call("draw_rect", Rect2(Vector2.ZERO, d.call("get_size")), Color.BLACK))
	el.call("rot").call("on_draw", func(d: Object) -> void:
		d.call("draw_rect", Rect2(Vector2.ZERO, d.call("get_size")), Color(0, 0, 1)))
	el.call("kids").call("on_draw", func(d: Object) -> void:
		d.call("draw_rect", Rect2(Vector2.ZERO, d.call("get_size")), Color(1, 0.5, 0)))
	el.call("shapes").call("on_draw", func(d: Object) -> void:
		d.call("draw_circle", Vector2(30, 30), 20.0, Color(0.5, 0, 0.5))
		d.call("draw_line", Vector2(0, 90), Vector2(100, 90), Color(0, 0.5, 0.5), 8.0)
		d.call("draw_set_transform", Vector2(60, 60), 0.0, Vector2(1, 1))
		d.call("draw_rect", Rect2(0, 0, 20, 20), Color(0.8, 0.8, 0)))
	el.call("own").call("on_draw", func(d: Object) -> void:
		d.call("draw_rect", Rect2(-20, -20, 200, 100), Color(0.5, 0.2, 0.8)))
	var img := await _shot("on_draw")
	_check(_near(img, 60, 60, Color.RED), "the drawing is over the element's background (red square in the grey box)")
	_check(_near(img, 12, 12, Color(0.867, 0.867, 0.867)), "the background shows where nothing is drawn")
	_check(_near(img, 80, 30, Color(0, 0, 1)), "an element with a later z-index covers the drawing")
	_check(_near(img, 210, 70, Color(0, 0.6, 0)), "a rounded overflow: hidden shows the drawing in its middle")
	_check(_near(img, 153, 13, Color.WHITE), "and cuts it at the rounded corner")
	_check(_near(img, 340, 60, Color(0.5, 0.5, 0.5), 0.1), "an opacity of the element fades the drawing with it")
	_check(_near(img, 60, 200, Color(0, 0, 1)), "a rotated element rotates its drawing (centre)")
	_check(_near(img, 12, 152, Color.WHITE), "and the unrotated corner is empty")
	_check(_near(img, 200, 200, Color(1, 0.5, 0), 0.08) and _near(img, 240, 240, Color(1, 0.5, 0), 0.08), "the drawing fills the box")
	_check(_near(img, 175, 175, Color(1, 0, 1)), "the children of the element are over its drawing")
	_check(_near(img, 320, 180, Color(0.5, 0, 0.5)), "draw_circle")
	_check(_near(img, 340, 240, Color(0, 0.5, 0.5)), "draw_line")
	_check(_near(img, 360, 220, Color(0.8, 0.8, 0)) and _near(img, 345, 205, Color.WHITE), "draw_set_transform moves what is drawn after it, from the element's corner")
	_check(_near(img, 200, 277, Color(0.5, 0.2, 0.8)), "an element that clips (overflow: hidden) shows its drawing inside its box")
	_check(_near(img, 152, 264, Color.WHITE) and _near(img, 145, 277, Color.WHITE) and _near(img, 255, 277, Color.WHITE), "and cuts it at its own rounded corners and edges")
	# queue_redraw: the same callback draws what the script state is now, and only that element is drawn again.
	var calls: int = state["calls"]
	state["color"] = Color(0, 0.8, 0)
	el.call("a").call("queue_redraw")
	var img2 := await _shot("on_draw_again")
	_check(_near(img2, 60, 60, Color(0, 0.8, 0)), "queue_redraw: the new colour is on the screen")
	_check(state["calls"] == calls + 1, "queue_redraw calls the callback once more (%d -> %d)" % [calls, state["calls"]])
	_check(_near(img2, 210, 70, Color(0, 0.6, 0)) and _near(img2, 60, 200, Color(0, 0, 1)), "the other elements are as they were")
	# Taking the drawing away.
	el.call("a").call("on_draw", Callable())
	var img3 := await _shot("on_draw_off")
	_check(_near(img3, 60, 60, Color(0.867, 0.867, 0.867)), "an empty Callable takes the drawing away")
	print("on_draw_check: %d failures" % failures)
	quit(1 if failures > 0 else 0)
