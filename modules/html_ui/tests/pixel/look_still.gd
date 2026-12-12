# Look hand-off still: renders look/<page>.html at 800x600 in a real window (Vulkan Forward+, Xvfb) once settled.
# Result: results/look/<page>_ours.png. Chrome's half is `node look_chrome.mjs <page>`.
#   xvfb-run -a godot --path modules/html_ui/tests/pixel --rendering-driver vulkan --resolution 800x600 -s res://look_still.gd -- counter_styles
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
	var name: String = args[0] if args.size() > 0 else "counter_styles"
	var path := "res://look/%s.html" % name
	view.call("load_html_string", FileAccess.get_file_as_string(path), path)
	view.call("update_now")
	for k in 8:
		await process_frame
	await RenderingServer.frame_post_draw
	var img := root.get_texture().get_image()
	img.convert(Image.FORMAT_RGBA8)
	DirAccess.make_dir_recursive_absolute(ProjectSettings.globalize_path("res://results/look"))
	img.save_png("res://results/look/%s_ours.png" % name)
	print("  %s_ours: %dx%d" % [name, img.get_width(), img.get_height()])
	quit()
