# HtmlUITester.capture() in a window with a content scale and letterbox margins: the picture is of the view, whole pixels of it.
# Needs a window with a GPU, so under Xvfb (exit code: the number of failed checks):
#   xvfb-run -a godot --path modules/html_ui/tests/pixel --rendering-driver vulkan --resolution 800x800 -s res://capture_scaled.gd
extends SceneTree

var failures := 0

func check(ok: bool, what: String) -> void:
	if not ok:
		failures += 1
		print("  FAIL: ", what)

func _initialize() -> void:
	_run()

func _run() -> void:
	# A 400 x 300 canvas on an 800 x 800 window, scaled 2x and centred down by 100 px (keep aspect).
	root.size = Vector2i(800, 800)
	root.content_scale_size = Vector2i(400, 300)
	root.content_scale_mode = Window.CONTENT_SCALE_MODE_CANVAS_ITEMS
	root.content_scale_aspect = Window.CONTENT_SCALE_ASPECT_KEEP
	var view: Control = ClassDB.instantiate("HtmlView")
	view.set("content_minimum_size", false)
	root.add_child(view)
	view.position = Vector2(50, 40)
	view.size = Vector2(100, 60)
	view.call("load_html_string", "<body style='margin:0;background:#ff0000'><div id='a' style='width:40px;height:30px;margin-left:10px;margin-top:5px;background:#0000ff'></div></body>")
	view.call("update_now")
	for k in 6:
		await process_frame
	var tester = ClassDB.instantiate("HtmlUITester").call("create", view)
	tester.set("print_failures", true)
	var img: Image = tester.call("capture")
	check(img != null and img.get_size() == Vector2i(200, 120), "the whole view is 200 x 120 pixels, got %s" % [img.get_size() if img else null])
	if img:
		check(img.get_pixel(5, 5).is_equal_approx(Color(1, 0, 0)), "the corner is the page's red")
		check(img.get_pixel(40, 30).is_equal_approx(Color(0, 0, 1)), "the box (10, 5) .. (50, 35) in the view is blue at (40, 30) in the picture")
		check(img.get_pixel(40, 5).is_equal_approx(Color(1, 0, 0)), "and above it red")
	var box: Image = tester.call("capture", "#a")
	check(box != null and box.get_size() == Vector2i(80, 60), "the box is 80 x 60 pixels, got %s" % [box.get_size() if box else null])
	if box:
		check(box.get_pixel(2, 2).is_equal_approx(Color(0, 0, 1)) and box.get_pixel(77, 57).is_equal_approx(Color(0, 0, 1)), "and blue to its corners")
	print("capture_scaled: ", "ok" if failures == 0 else "%d failed" % failures)
	quit(failures)
