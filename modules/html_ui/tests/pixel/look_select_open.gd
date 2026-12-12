# Look hand-off still: look/<page>.html at 800x600 in a real window (Vulkan Forward+, Xvfb), the picker of #s1 opened by a click and the
# pointer over #c1, as look_select_open.mjs does it in Chrome. results/look/<page>_ours.png
#   xvfb-run -a godot --path modules/html_ui/tests/pixel --rendering-driver vulkan --resolution 800x600 -s res://look_select_open.gd -- select_base_default
extends SceneTree

const SIZE := Vector2i(800, 600)

func _initialize() -> void:
	_run()

func _centre(view: Control, id: String) -> Vector2:
	var r: Rect2 = view.call("query_selector", "#" + id).get_bounding_rect()
	return r.get_center()

func _mouse(pos: Vector2, pressed: bool, click: bool) -> void:
	if click:
		var e := InputEventMouseButton.new()
		e.button_index = MOUSE_BUTTON_LEFT
		e.position = pos
		e.global_position = pos
		e.pressed = pressed
		e.button_mask = MOUSE_BUTTON_MASK_LEFT if pressed else 0
		Input.parse_input_event(e)
	else:
		var m := InputEventMouseMotion.new()
		m.position = pos
		m.global_position = pos
		Input.parse_input_event(m)

func _run() -> void:
	root.size = SIZE
	root.content_scale_mode = Window.CONTENT_SCALE_MODE_DISABLED
	var view: Control = ClassDB.instantiate("HtmlView")
	view.set("content_minimum_size", false)
	root.add_child(view)
	view.position = Vector2.ZERO
	view.size = Vector2(SIZE)
	var args := OS.get_cmdline_user_args()
	var name: String = args[0] if args.size() > 0 else "select_base_default"
	var path := "res://look/%s.html" % name
	view.call("load_html_string", FileAccess.get_file_as_string(path), path)
	view.call("update_now")
	for k in 4:
		await process_frame
	view.call("update_now")
	var at := _centre(view, "s1")
	_mouse(at, true, true)
	_mouse(at, false, true)
	for k in 4:
		await process_frame
	view.call("update_now")
	_mouse(_centre(view, "c1"), false, false)
	for k in 6:
		await process_frame
	view.call("update_now")
	await RenderingServer.frame_post_draw
	var img := root.get_texture().get_image()
	img.convert(Image.FORMAT_RGBA8)
	DirAccess.make_dir_recursive_absolute(ProjectSettings.globalize_path("res://results/look"))
	img.save_png("res://results/look/%s_ours.png" % name)
	print("  ours: %s %dx%d" % [name, img.get_width(), img.get_height()])
	quit()
