# Look hand-off, Godot half of the find in forms look (task 368): look/find_forms[_styled].html at 800x600 in a real window (Vulkan Forward+, Xvfb), the
# search "needle" made with HtmlView.find_text(), then find_next() twice more. results/look/<page>_ours.png (the first match current), _ours_2
# and _ours_4, the same states look_find_forms_chrome.mjs makes in Chrome.
#   xvfb-run -a godot --path modules/html_ui/tests/pixel --rendering-driver vulkan --resolution 800x600 -s res://look_find_forms.gd -- [page] [query]
extends SceneTree

const SIZE := Vector2i(800, 600)

func _initialize() -> void:
	_run()

func _shot(name: String) -> void:
	for k in 6:
		await process_frame
	await RenderingServer.frame_post_draw
	var img := root.get_texture().get_image()
	img.convert(Image.FORMAT_RGBA8)
	img.save_png("res://results/look/%s.png" % name)
	print("  ours: %s %dx%d" % [name, img.get_width(), img.get_height()])

func _run() -> void:
	root.size = SIZE
	root.content_scale_mode = Window.CONTENT_SCALE_MODE_DISABLED
	var view: Control = ClassDB.instantiate("HtmlView")
	view.set("content_minimum_size", false)
	root.add_child(view)
	view.position = Vector2.ZERO
	view.size = Vector2(SIZE)
	var args := OS.get_cmdline_user_args()
	var page := args[0] if args.size() > 0 else "find_forms"
	var query := args[1] if args.size() > 1 else "needle"
	var path := "res://look/%s.html" % page
	view.call("load_html_string", FileAccess.get_file_as_string(path), path)
	view.call("update_now")
	DirAccess.make_dir_recursive_absolute(ProjectSettings.globalize_path("res://results/look"))
	var count: int = view.call("find_text", query)
	print("  matches: %d" % count)
	await _shot(page + "_ours")
	view.call("find_next")
	await _shot(page + "_ours_2")
	view.call("find_next")
	view.call("find_next")
	await _shot(page + "_ours_4")
	quit()
