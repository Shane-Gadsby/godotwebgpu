# Pixel harness, Godot half: renders each fixture in an HtmlView in a real window (Vulkan, Forward+, under Xvfb) and saves the
# window's picture.
#
#   xvfb-run -a godot --path modules/html_ui/tests/pixel -s res://shot.gd -- [fixture ...] [--out <dir>] [--text-rendering auto|bitmap|msdf]
#
# Without fixture names every res://fixtures/*.html is rendered. Results go to <dir> (default <project>/results/godot) as <fixture>.png at
# 400x300, the size the Chrome shots are taken at. Exit code 0 when every fixture was saved.
extends SceneTree

const SIZE := Vector2i(400, 300)
const FIXTURES_DIR := "res://fixtures"

func _initialize() -> void:
	_run()

func _run() -> void:
	var names: PackedStringArray = []
	var out_dir := ProjectSettings.globalize_path("res://results/godot")
	var args := OS.get_cmdline_user_args()
	var i := 0
	while i < args.size():
		if args[i] == "--out" and i + 1 < args.size():
			i += 1
			out_dir = args[i]
		else:
			names.append(args[i].trim_suffix(".html"))
		i += 1
	if not ClassDB.class_exists("HtmlView"):
		printerr("shot: this build has no HtmlView class")
		quit(2)
		return
	if names.is_empty():
		for f in DirAccess.get_files_at(FIXTURES_DIR):
			if f.ends_with(".html"):
				names.append(f.get_basename())
		names.sort()
	DirAccess.make_dir_recursive_absolute(out_dir)
	var failed := 0
	for n in names:
		# A fixture named *_2x is the same page at twice the density: an 800x600 window whose canvas is scaled 2x, as Chrome's
		# deviceScaleFactor 2 shot is (the view still lays out in 400x300 CSS px, and SVG is rasterised at 2x).
		if n.ends_with("_2x"):
			root.size = SIZE * 2
			root.content_scale_mode = Window.CONTENT_SCALE_MODE_CANVAS_ITEMS
			root.content_scale_aspect = Window.CONTENT_SCALE_ASPECT_KEEP
			root.content_scale_size = SIZE
		else:
			root.size = SIZE
			root.content_scale_mode = Window.CONTENT_SCALE_MODE_DISABLED
		for k in 12: # the window takes a few frames to change size
			await process_frame
		var path := "%s/%s.html" % [FIXTURES_DIR, n]
		if not FileAccess.file_exists(path):
			printerr("shot: %s: no such fixture" % n)
			failed += 1
			continue
		var view: Control = ClassDB.instantiate("HtmlView")
		view.set("content_minimum_size", false)
		root.add_child(view)
		view.position = Vector2.ZERO
		view.size = Vector2(SIZE)
		view.call("load_html_string", FileAccess.get_file_as_string(path), path)
		view.call("update_now")
		if OS.get_environment("SHOT_DEBUG") != "":
			print("  scale ", (view as Control).get_screen_transform().get_scale(), " final ", root.get_final_transform().get_scale(), " win ", root.size)
		# Let the canvas items reach the screen: a few frames, then read the window back.
		for k in 4:
			await process_frame
		await RenderingServer.frame_post_draw
		var img := root.get_texture().get_image()
		if img == null or img.is_empty():
			printerr("shot: %s: no picture" % n)
			failed += 1
		else:
			img.convert(Image.FORMAT_RGBA8)
			img.save_png("%s/%s.png" % [out_dir, n])
			print("  %s: %dx%d" % [n, img.get_width(), img.get_height()])
		root.remove_child(view)
		view.free()
	print("shot: %d fixtures, %d failed -> %s" % [names.size(), failed, out_dir])
	quit(1 if failed else 0)
