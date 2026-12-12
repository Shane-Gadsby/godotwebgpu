# HtmlUITester.capture() in a window with a content scale and letterbox margins: the picture is of the view, whole pixels of it.
# Needs a window with a GPU, so under Xvfb (exit code: the number of failed checks):
#   xvfb-run -a godot --path modules/html_ui/tests/pixel --rendering-driver vulkan --resolution 800x600 -s res://capture_scaled.gd
extends SceneTree

var failures := 0

func check(ok: bool, what: String) -> void:
	if not ok:
		failures += 1
		print("  FAIL: ", what)

func _initialize() -> void:
	_run()

func _run() -> void:
	# A 400 x 300 canvas in an 800 x 600 window: every canvas pixel is four window pixels. (The letterbox arithmetic is checked without
	# a window, in the unit test of HtmlUITester.capture_pixel_rect: a window the X server resizes keeps a stale transform.)
	root.content_scale_size = Vector2i(400, 300)
	root.content_scale_mode = Window.CONTENT_SCALE_MODE_CANVAS_ITEMS
	root.content_scale_aspect = Window.CONTENT_SCALE_ASPECT_KEEP
	var view: Control = ClassDB.instantiate("HtmlView")
	view.set("content_minimum_size", false)
	root.add_child(view)
	view.position = Vector2(50, 40)
	view.size = Vector2(100, 60)
	view.call("load_html_string", "<html style='background:#ff0000'><body style='margin:0'><div id='a' style='position:absolute;left:10px;top:5px;width:40px;height:30px;background:#0000ff'></div></body></html>")
	view.call("update_now")
	for k in 10:
		await process_frame
	var t: Transform2D = root.get_final_transform()
	print("  window ", root.get_texture().get_size(), " canvas transform ", t)
	check(t.get_scale().x >= 1.5, "the window really is scaled (x scale %s)" % [t.get_scale()])
	var tester = ClassDB.instantiate("HtmlUITester").call("create", view)
	tester.set("print_failures", true)
	var whole_px: Rect2 = t * Rect2(50, 40, 100, 60)
	var img: Image = tester.call("capture")
	check(img != null and absf(img.get_width() - whole_px.size.x) <= 1.0 and absf(img.get_height() - whole_px.size.y) <= 1.0, "the whole view is %s pixels, got %s" % [whole_px.size, img.get_size() if img else null])
	# Where the blue box lies in that picture, given the viewport's transform; away from its edges, which round.
	var box_px: Rect2 = (t * Rect2(60, 45, 40, 30)).grow(-3)
	var origin := whole_px.position.floor()
	if img:
		var inside := (box_px.get_center() - origin).floor()
		check(img.get_pixelv(Vector2i(inside)).is_equal_approx(Color(0, 0, 1)), "the box is blue at %s in the picture" % [inside])
		var above := (Vector2(box_px.get_center().x, box_px.position.y - 8) - origin).floor()
		check(img.get_pixelv(Vector2i(above)).is_equal_approx(Color(1, 0, 0)), "and the page above it is red at %s" % [above])
		check(img.get_pixel(1, 1).is_equal_approx(Color(1, 0, 0)), "the picture's corner is the page's red, not the window's grey or the margin")
	var box: Image = tester.call("capture", "#a")
	var want := (t * Rect2(60, 45, 40, 30)).size
	check(box != null and absf(box.get_width() - want.x) <= 1.0 and absf(box.get_height() - want.y) <= 1.0, "the box is %s pixels, got %s" % [want, box.get_size() if box else null])
	if box:
		check(box.get_pixel(2, 2).is_equal_approx(Color(0, 0, 1)) and box.get_pixel(box.get_width() - 3, box.get_height() - 3).is_equal_approx(Color(0, 0, 1)), "and blue to its corners")
	print("capture_scaled: ", "ok" if failures == 0 else "%d failed" % failures)
	quit(failures)
