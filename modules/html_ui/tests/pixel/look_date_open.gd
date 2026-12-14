# Look hand-off still: a date, month or time input's picker opened by a click on its indicator, in a real window (Vulkan Forward+, Xvfb).
#   xvfb-run -a godot --path modules/html_ui/tests/pixel --rendering-driver vulkan --resolution 800x600 -s res://look_date_open.gd -- date_popup
# Reads look/<page>.html, clicks the right end of #d, saves results/look/<page>_ours.png.
extends SceneTree

const SIZE := Vector2i(800, 600)

func _initialize() -> void:
	_run()

func _mouse(pos: Vector2, pressed: bool) -> void:
	var e := InputEventMouseButton.new()
	e.button_index = MOUSE_BUTTON_LEFT
	e.position = pos
	e.global_position = pos
	e.pressed = pressed
	e.button_mask = MOUSE_BUTTON_MASK_LEFT if pressed else 0
	Input.parse_input_event(e)

func _run() -> void:
	root.size = SIZE
	root.content_scale_mode = Window.CONTENT_SCALE_MODE_DISABLED
	var view: Control = ClassDB.instantiate("HtmlView")
	view.set("content_minimum_size", false)
	root.add_child(view)
	view.position = Vector2.ZERO
	view.size = Vector2(SIZE)
	var args := OS.get_cmdline_user_args()
	var name: String = args[0] if args.size() > 0 else "date_popup"
	var path := "res://look/%s.html" % name
	view.call("load_html_string", FileAccess.get_file_as_string(path), path)
	view.call("update_now")
	for k in 4:
		await process_frame
	view.call("update_now")
	var r: Rect2 = view.call("query_selector", "#d").get_bounding_rect()
	var at := Vector2(r.end.x - 12.0, r.position.y + r.size.y / 2.0)
	_mouse(at, true)
	_mouse(at, false)
	for k in 8:
		await process_frame
	view.call("update_now")
	await RenderingServer.frame_post_draw
	var img := root.get_texture().get_image()
	img.convert(Image.FORMAT_RGBA8)
	DirAccess.make_dir_recursive_absolute(ProjectSettings.globalize_path("res://results/look"))
	img.save_png("res://results/look/%s_ours.png" % name)
	quit()
