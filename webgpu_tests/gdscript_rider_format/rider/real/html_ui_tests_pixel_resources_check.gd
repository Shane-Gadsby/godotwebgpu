# Pixel check of -godot-stylebox and -godot-material on the renderer this run uses (Godot only: Chrome has no such properties).
#
#   xvfb-run -a godot --path modules/html_ui/tests/pixel --rendering-method forward_plus|mobile|gl_compatibility -s res://resources_check.gd
#
# Renders resources.html in a real window, reads the window back and tests a few pixels: the StyleBox's fill and border, a material
# that swaps the colour channels of a green box (blue), the same material with its parameter set from CSS to leave the colour alone, and
# a plain green box. Prints one line per check, then `resources_check: <renderer> <passed>/<total>`; exit status 1 when one fails.
extends SceneTree

const SIZE := Vector2i(400, 300)

func _initialize() -> void:
	_run()

func _near(a: Color, b: Color, tol:=0.06) -> bool:
	return absf(a.r - b.r) <= tol and absf(a.g - b.g) <= tol and absf(a.b - b.b) <= tol

func _run() -> void:
	if not ClassDB.class_exists("HtmlView"):
		printerr("resources_check: this build has no HtmlView class")
		quit(2)
		return
	root.size = SIZE
	for k in 12:
		await process_frame
	var view: Control = ClassDB.instantiate("HtmlView")
	view.set("content_minimum_size", false)
	root.add_child(view)
	view.position = Vector2.ZERO
	view.size = Vector2(SIZE)
	var path := "res://resources.html"
	view.call("load_html_string", FileAccess.get_file_as_string(path), path)
	view.call("update_now")
	for k in 6:
		await process_frame
	await RenderingServer.frame_post_draw
	var img := root.get_texture().get_image()
	if img == null or img.is_empty():
		printerr("resources_check: no picture")
		quit(1)
		return
	img.convert(Image.FORMAT_RGBA8)
	var out_dir := OS.get_environment("RESOURCES_CHECK_OUT")
	if out_dir != "":
		img.save_png("%s/%s.png" % [out_dir, RenderingServer.get_current_rendering_method()])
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
		print("  %s %s: got %s want %s" % ["ok  " if ok else "FAIL", c[0], got.to_html(false),
			(c[2] as Color).to_html(false)])
	print("resources_check: %s %d/%d" % [RenderingServer.get_current_rendering_method(), passed, checks.size()])
	quit(0 if passed == checks.size() else 1)
