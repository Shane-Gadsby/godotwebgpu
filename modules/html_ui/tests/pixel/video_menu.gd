# The overflow menu of <video controls> opening and closing (task 311): it scales in from its bottom right corner and its entries come in one
# after another; the speed list has no animation. Records with the movie writer; video_menu.mjs is the same walk in Chrome.
#   xvfb-run -a godot --path modules/html_ui/tests/pixel --rendering-driver vulkan --resolution 400x300 --write-movie out.avi --fixed-fps 30 -s res://video_menu.gd
extends SceneTree

var view: Control
var mouse := Vector2(-10, -10)

func _initialize() -> void:
	_run()

func _move(p: Vector2) -> void:
	var ev := InputEventMouseMotion.new()
	ev.position = p
	ev.global_position = p
	ev.relative = p - mouse
	mouse = p
	Input.parse_input_event(ev)

func _button(pressed: bool) -> void:
	var ev := InputEventMouseButton.new()
	ev.button_index = MOUSE_BUTTON_LEFT
	ev.pressed = pressed
	ev.position = mouse
	ev.global_position = mouse
	ev.button_mask = MOUSE_BUTTON_MASK_LEFT if pressed else 0
	Input.parse_input_event(ev)

func _seconds(s: float) -> void:
	for i in int(s * 30.0):
		await process_frame

func _run() -> void:
	root.size = Vector2i(400, 300)
	root.content_scale_mode = Window.CONTENT_SCALE_MODE_DISABLED
	view = ClassDB.instantiate("HtmlView")
	view.set("content_minimum_size", false)
	view.set("picture_in_picture_enabled", true)
	root.add_child(view)
	view.position = Vector2.ZERO
	view.size = Vector2(400, 300)
	var path := "res://fixtures/video_menu_all.html"
	view.call("load_html_string", FileAccess.get_file_as_string(path), path)
	view.call("update_now")
	await _seconds(1.0)
	_move(Vector2(5, 5))
	await _seconds(0.6)
	_move(Vector2(276, 232)) # onto the overflow button
	await _seconds(0.3)
	_button(true)
	_button(false) # the menu opens
	await _seconds(1.6)
	_move(Vector2(5, 5))
	_button(true)
	_button(false) # a press elsewhere closes it at once
	await _seconds(0.8)
	_move(Vector2(276, 232))
	await _seconds(0.3)
	_button(true)
	_button(false) # and it plays again
	await _seconds(1.2)
	_move(Vector2(200, 182)) # Playback speed: the list has no animation
	await _seconds(0.3)
	_button(true)
	_button(false)
	await _seconds(1.5)
	_move(Vector2(5, 5))
	_button(true)
	_button(false)
	await _seconds(0.8)
	quit()
