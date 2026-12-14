extends Node

# resources_check.gd for a web export: reads the window back (asynchronously on the web: retry until the picture arrives) and
# prints one console line per check.

const SIZE := Vector2i(400, 300)

func _near(a: Color, b: Color, tol:=0.06) -> bool:
	return absf(a.r - b.r) <= tol and absf(a.g - b.g) <= tol and absf(a.b - b.b) <= tol

func _ready() -> void:
	var view: Control = ClassDB.instantiate("HtmlView")
	view.set("content_minimum_size", false)
	add_child(view)
	view.position = Vector2.ZERO
	view.size = Vector2(SIZE)
	var path := "res://resources.html"
	view.call("load_html_string", FileAccess.get_file_as_string(path), path)
	view.call("update_now")
	print("WEBCHECK method=", RenderingServer.get_current_rendering_method(), " driver=",
			RenderingServer.get_current_rendering_driver_name())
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
	var page := Color("#c9d3e0")
	var checks := [
		["stylebox fill", Vector2i(70, 50), Color(0.8, 0.2, 0.1)],
		["stylebox border", Vector2i(22, 50), Color(1, 1, 1)],
		["beside the box", Vector2i(10, 50), page],
		["material swaps green to blue", Vector2i(250, 50), Color(0, 0, 1)],
		["material layer stays in its box", Vector2i(190, 50), page],
		["material with mix_amount 0 from CSS", Vector2i(250, 150), Color(0, 1, 0)],
		["plain box", Vector2i(70, 150), Color(0, 1, 0)],
	]
	var passed := 0
	for c in checks:
		var got := img.get_pixelv(c[1])
		var ok := _near(got, c[2])
		passed += 1 if ok else 0
		print("WEBCHECK ", "ok   " if ok else "FAIL ", c[0], ": got ", got.to_html(false), " want ",
				(c[2] as Color).to_html(false))
	print("WEBCHECK result ", passed, "/", checks.size())
