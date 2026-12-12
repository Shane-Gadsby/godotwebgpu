# Look hand-off shot of any page in look/: renders look/<page>.html at 800x600 in a real window (Vulkan Forward+, Xvfb) and saves
# results/look/<page>_ours.png (look_chrome.mjs <page> makes <page>_chrome.png, the same page in Chrome).
#   xvfb-run -a godot --path modules/html_ui/tests/pixel --rendering-driver vulkan --resolution 800x600 -s res://look_page.gd -- <page> [--text-rendering msdf|bitmap]
extends SceneTree

const SIZE := Vector2i(800, 600)

func _initialize() -> void:
	_run()

func _run() -> void:
	root.size = SIZE
	root.content_scale_mode = Window.CONTENT_SCALE_MODE_DISABLED
	var view: Control = ClassDB.instantiate("HtmlView")
	view.set("content_minimum_size", false)
	root.add_child(view)
	view.position = Vector2.ZERO
	view.size = Vector2(SIZE)
	var args := OS.get_cmdline_user_args()
	var page := args[0] if args.size() > 0 else "vert_menu"
	var i := 1
	while i < args.size():
		if args[i] == "--text-rendering" and i + 1 < args.size():
			i += 1
			view.set("text_rendering", {"auto": 0, "bitmap": 1, "msdf": 2}.get(args[i], 0))
		i += 1
	var path := "res://look/%s.html" % page
	view.call("load_html_string", FileAccess.get_file_as_string(path), path)
	view.call("update_now")
	for k in 8:
		await process_frame
	await RenderingServer.frame_post_draw
	var img := root.get_texture().get_image()
	img.convert(Image.FORMAT_RGBA8)
	DirAccess.make_dir_recursive_absolute(ProjectSettings.globalize_path("res://results/look"))
	img.save_png("res://results/look/%s_ours.png" % page)
	print("  ours: %s %dx%d" % [page, img.get_width(), img.get_height()])
	quit()
