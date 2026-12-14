# Look hand-off shots: renders look/game_ui.html at 800x600 in a real window (Vulkan Forward+, Xvfb) in three states of its glow
# button (the class `hot` makes -godot-shader-params animate from strength 0 to 1.15 over 0.4 s): before, 0.2 s into the
# transition, and after. Results: results/look/ours_{rest,mid,hot}.png.
#   xvfb-run -a godot --path modules/html_ui/tests/pixel --rendering-driver vulkan --resolution 800x600 -s res://look.gd
extends SceneTree

const SIZE := Vector2i(800, 600)

func _initialize() -> void:
	_run()

func _shot(name: String) -> void:
	await RenderingServer.frame_post_draw
	var img := root.get_texture().get_image()
	img.convert(Image.FORMAT_RGBA8)
	DirAccess.make_dir_recursive_absolute(ProjectSettings.globalize_path("res://results/look"))
	img.save_png("res://results/look/ours_%s.png" % name)
	print("  ours_%s: %dx%d" % [name, img.get_width(), img.get_height()])

func _run() -> void:
	root.size = SIZE
	root.content_scale_mode = Window.CONTENT_SCALE_MODE_DISABLED
	var view: Control = ClassDB.instantiate("HtmlView")
	view.set("content_minimum_size", false)
	root.add_child(view)
	view.position = Vector2.ZERO
	view.size = Vector2(SIZE)
	var args := OS.get_cmdline_user_args()
	var path := "res://look/%s.html" % (args[0] if args.size() > 0 else "game_ui")
	view.call("load_html_string", FileAccess.get_file_as_string(path), path)
	view.call("update_now")
	for k in 6:
		await process_frame
	await _shot("rest")
	var btn: RefCounted = view.call("get_element_by_id", "btn")
	btn.call("add_class", "hot")
	await create_timer(0.2).timeout
	await _shot("mid")
	await create_timer(0.6).timeout
	await _shot("hot")
	quit()
