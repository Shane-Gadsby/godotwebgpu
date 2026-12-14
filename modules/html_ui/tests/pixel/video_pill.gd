# The volume pill of <video controls> over time (task 298): the pointer goes onto the volume control, off it, onto the slider where a press keeps
# it open, and away. Records with the movie writer; video_pill.mjs is the same walk in Chrome.
#   xvfb-run -a godot --path modules/html_ui/tests/pixel --rendering-driver vulkan --resolution 400x300 --write-movie out.avi --fixed-fps 30 -s res://video_pill.gd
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
	root.add_child(view)
	view.position = Vector2.ZERO
	view.size = Vector2(400, 300)
	var path := "res://fixtures/video_controls.html"
	view.call("load_html_string", FileAccess.get_file_as_string(path), path)
	view.call("update_now")
	await _seconds(1.0)
	_move(Vector2(60, 100))
	await _seconds(0.8)
	_move(Vector2(210, 142)) # onto the mute button: the pill opens after 200 ms
	await _seconds(1.4)
	_move(Vector2(60, 100)) # off it: it closes at once
	await _seconds(1.2)
	_move(Vector2(210, 142))
	await _seconds(1.0)
	_move(Vector2(160, 142)) # onto the slider
	await _seconds(0.3)
	_button(true) # a press keeps it open
	_move(Vector2(160, 40))
	await _seconds(0.3)
	_button(false)
	await _seconds(2.0) # still open with the pointer far away
	_move(Vector2(360, 250))
	await _seconds(0.3)
	_move(Vector2(60, 100))
	_button(true) # a press elsewhere lets it go
	_button(false)
	await _seconds(1.2)
	quit()
