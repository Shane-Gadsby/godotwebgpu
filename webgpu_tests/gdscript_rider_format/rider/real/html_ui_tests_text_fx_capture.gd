# Text effects harness, Godot half: renders each res://fixtures/<name>.html in an HtmlView in a real window (Vulkan, Forward+, under
# Xvfb) at the times the fixture names, with a manual clock so every frame is the same on every run, and saves the window's picture.
#
#   xvfb-run -a godot --path modules/html_ui/tests/text_fx -s res://capture.gd -- [fixture ...] [--out <dir>]
#
# A fixture says when to take its pictures with <meta name="textfx-shots" content="0 0.9 2.2 9"> (seconds since the page loaded), and
# may ask for <meta name="textfx-reduced"> (prefers-reduced-motion: reduce). Results are <out>/<fixture>_<milliseconds>.png at 400x240.
extends SceneTree

const SIZE := Vector2i(400, 240)
const STEP := 1.0 / 60.0

func _initialize() -> void:
	_run()

func _meta(source: String, name: String) -> String:
	var re := RegEx.create_from_string("<meta name=\"%s\"(?: content=\"([^\"]*)\")?" % name)
	var m := re.search(source)
	if m == null:
		return "<none>"
	return m.get_string(1)

func _run() -> void:
	root.size = SIZE
	root.content_scale_mode = Window.CONTENT_SCALE_MODE_DISABLED
	var out_dir := ProjectSettings.globalize_path("res://results")
	var names: PackedStringArray = []
	var args := OS.get_cmdline_user_args()
	var i := 0
	while i < args.size():
		if args[i] == "--out":
			i += 1
			out_dir = args[i]
		else:
			names.append(args[i])
		i += 1
	if names.is_empty():
		for f in DirAccess.get_files_at("res://fixtures"):
			if f.ends_with(".html"):
				names.append(f.get_basename())
	DirAccess.make_dir_recursive_absolute(out_dir)
	if not ClassDB.class_exists("HtmlView"):
		printerr("capture: this build has no HtmlView class")
		quit(2)
		return
	for name in names:
		var path := "res://fixtures/%s.html" % name
		var source := FileAccess.get_file_as_string(path)
		var view: Control = ClassDB.instantiate("HtmlView")
		view.set("content_minimum_size", false)
		view.call("set_manual_clock", true)
		if _meta(source, "textfx-reduced") != "<none>":
			view.set("reduced_motion", 2)
		root.add_child(view)
		view.position = Vector2.ZERO
		view.size = Vector2(SIZE)
		view.call("load_html_string", source, path)
		view.call("update_now")
		var shots := _meta(source, "textfx-shots").split(" ", false)
		var elapsed := 0.0
		for s in shots:
			var at := float(s)
			while elapsed + STEP * 0.5 < at:
				view.call("process_frame_for_test", STEP)
				elapsed += STEP
			if at > 0.0:
				view.call("process_frame_for_test",
						0.0)  # the picture at time 0 is the page as it loaded: no frame has run
			for k in 3:
				await process_frame
			await RenderingServer.frame_post_draw
			var img := root.get_texture().get_image()
			img.convert(Image.FORMAT_RGBA8)
			var file := "%s/%s_%04d.png" % [out_dir, name, int(round(at * 100.0))]
			img.save_png(file)
			print("  %s_%04d: %dx%d" % [name, int(round(at * 100.0)), img.get_width(), img.get_height()])
		root.remove_child(view)
		view.free()
	quit(0)
