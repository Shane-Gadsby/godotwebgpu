# Look hand-off, Godot half of the vertical form controls look (task 360): look/forms_vertical.html at 800x600 in a real window (Vulkan Forward+, Xvfb) with a
# selection in a vertical field and textarea, the caret, and long text scrolled to its end. results/look/forms_vertical_ours.png and _ours_edit.png (after typing).
#   xvfb-run -a godot --path modules/html_ui/tests/pixel --rendering-driver vulkan --resolution 800x600 -s res://look_vertical_forms.gd
extends SceneTree

const SIZE := Vector2i(800, 600)

func _initialize() -> void:
	_run()

func _shot(name: String) -> void:
	for k in 8:
		await process_frame
	await RenderingServer.frame_post_draw
	var img := root.get_texture().get_image()
	img.convert(Image.FORMAT_RGBA8)
	img.save_png("res://results/look/%s.png" % name)
	print("  ours: %s %dx%d" % [name, img.get_width(), img.get_height()])

func _key(code: int, unicode: int = 0) -> void:
	for pressed in [true, false]:
		var ev := InputEventKey.new()
		ev.keycode = code
		ev.physical_keycode = code
		ev.unicode = unicode
		ev.pressed = pressed
		root.push_input(ev)
		await process_frame

func _type(text: String) -> void:
	for c in text:
		await _key(OS.find_keycode_from_string(c.to_upper()), c.unicode_at(0))

func _run() -> void:
	root.size = SIZE
	root.content_scale_mode = Window.CONTENT_SCALE_MODE_DISABLED
	var view: Control = ClassDB.instantiate("HtmlView")
	view.set("content_minimum_size", false)
	root.add_child(view)
	view.position = Vector2.ZERO
	view.size = Vector2(SIZE)
	var path := "res://look/forms_vertical.html"
	view.call("load_html_string", FileAccess.get_file_as_string(path), path)
	for k in 6:
		await process_frame
	view.call("update_now")
	DirAccess.make_dir_recursive_absolute(ProjectSettings.globalize_path("res://results/look"))
	# One shot for each state: the field focused, its selection or caret set.
	var states := [["a1", 2, 9], ["a2", 9, 9], ["a3", 20, 50], ["c1", 0, 0], ["b1", 2, 9], ["b3", 20, 50], ["d1", 0, 0]]
	for st in states:
		var e: Object = view.call("get_element_by_id", st[0])
		e.call("focus")
		e.call("set_selection_range", st[1], st[2])
		for k in 4:
			await process_frame
		view.call("update_now")
		await _shot("forms_vertical_ours_" + st[0])
	# Typing replaces the selection in the textarea.
	var t: Object = view.call("get_element_by_id", "a3")
	t.call("focus")
	t.call("set_selection_range", 20, 50)
	await _type("xy")
	view.call("update_now")
	await _shot("forms_vertical_ours_a3_typed")
	quit()
