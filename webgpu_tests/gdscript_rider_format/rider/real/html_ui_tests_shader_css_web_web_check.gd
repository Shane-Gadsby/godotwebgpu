extends Node

# Shaders in CSS on the web: renders each fixture in an HtmlView and compares the points web_points.json lists (flat colours of the
# native goldens, make_web_points.py) with the window's picture, read back asynchronously (retry until it arrives). One console line per
# fixture and `WEBCHECK result passed/total`, which ../../pixel/resources_web/web_run.mjs waits for.

const SIZE := Vector2i(400, 300)

func _near(a: Color, b: Color, tol: float) -> bool:
	return absf(a.r - b.r) <= tol and absf(a.g - b.g) <= tol and absf(a.b - b.b) <= tol

func _ready() -> void:
	var points: Dictionary = JSON.parse_string(FileAccess.get_file_as_string("res://web_points.json"))
	print("WEBCHECK method=", RenderingServer.get_current_rendering_method(), " driver=",
			RenderingServer.get_current_rendering_driver_name())
	var passed := 0
	var total := 0
	for n in points.keys():
		total += 1
		var view: Control = ClassDB.instantiate("HtmlView")
		view.set("content_minimum_size", false)
		add_child(view)
		view.position = Vector2.ZERO
		view.size = Vector2(SIZE)
		var path := "res://fixtures/%s.html" % n
		view.call("load_html_string", FileAccess.get_file_as_string(path), path)
		view.call("update_now")
		var meta = view.call("query_selector", 'meta[name="godot-state"]')
		for k in 20:
			await get_tree().process_frame
		var img: Image = null
		for attempt in 60:
			await RenderingServer.frame_post_draw
			img = get_viewport().get_texture().get_image()
			if img != null and not img.is_empty():
				break
			for k in 5:
				await get_tree().process_frame
		if img == null or img.is_empty():
			print("WEBCHECK no picture")
			return
		img.convert(Image.FORMAT_RGBA8)
		var good := 0
		var list: Array = points[n]
		for p in list:
			var want := Color8(int(p[2]), int(p[3]), int(p[4]))
			if _near(img.get_pixel(int(p[0]), int(p[1])), want, 0.08):
				good += 1
		var ok := good * 10 >= list.size() * 9 and list.size() >= 4
		passed += 1 if ok else 0
		print("WEBCHECK ", "ok   " if ok else "FAIL ", n, ": ", good, "/", list.size(), " points")
		remove_child(view)
		view.free()
		for k in 5:
			await get_tree().process_frame
	print("WEBCHECK result ", passed, "/", total)
