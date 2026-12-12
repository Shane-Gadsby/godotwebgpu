# <video controls> in its states, as a real window draws them (Vulkan Forward+, Xvfb): results/video/<state>_ours.png at 400x300, and with
# --movie a pointer-driven walk through the controls for the engine's movie writer (add --write-movie out.avi --fixed-fps 30).
#   xvfb-run -a godot --path modules/html_ui/tests/pixel --rendering-driver vulkan --resolution 400x300 -s res://video_states.gd
#   video_states.mjs makes the same shots in Chrome (<state>_chrome.png).
extends SceneTree

const SIZE := Vector2i(400, 300)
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

func _click(p: Vector2) -> void:
	_move(p)
	await _frames(3)
	_button(true)
	await _frames(3)
	_button(false)
	await _frames(3)

func _frames(n: int) -> void:
	for i in n:
		await process_frame

func _seconds(s: float) -> void:
	await _frames(int(s * 30.0))

func _shot(name: String) -> void:
	await _frames(4)
	await RenderingServer.frame_post_draw
	var img := root.get_texture().get_image()
	img.convert(Image.FORMAT_RGBA8)
	img.save_png("res://results/video/%s_ours.png" % name)
	print("  ours: %s" % name)

func _run() -> void:
	root.size = SIZE
	root.content_scale_mode = Window.CONTENT_SCALE_MODE_DISABLED
	view = ClassDB.instantiate("HtmlView")
	view.set("content_minimum_size", false)
	root.add_child(view)
	view.position = Vector2.ZERO
	view.size = Vector2(SIZE)
	var movie := "--movie" in OS.get_cmdline_user_args()
	var path := "res://fixtures/video_controls.html"
	view.call("load_html_string", FileAccess.get_file_as_string(path), path)
	view.call("update_now")
	DirAccess.make_dir_recursive_absolute(ProjectSettings.globalize_path("res://results/video"))
	await _frames(20)
	if movie:
		await _movie()
		quit()
		return
	await _shot("rest")
	_move(Vector2(34, 142))
	await _frames(12)
	await _shot("hover_play")
	_move(Vector2(210, 142))
	await _frames(20)
	await _shot("hover_volume")
	_move(Vector2(100, 168))
	await _frames(12)
	await _shot("hover_timeline")
	await _click(Vector2(100, 168))
	await _frames(5)
	await _shot("scrubbed")
	await _click(Vector2(34, 142))
	await _seconds(1.2)
	await _shot("playing")
	await _seconds(3.0)
	await _shot("playing_hidden")
	_move(Vector2(60, 100))
	await _frames(10)
	await _click(Vector2(210, 142))
	_move(Vector2(60, 100))
	await _frames(25)
	await _shot("muted")
	quit()

func _movie() -> void:
	# The pointer comes in, hovers the buttons, scrubs, plays, mutes and unmutes.
	_move(Vector2(60, 100))
	await _seconds(0.8)
	_move(Vector2(34, 142))
	await _seconds(0.7)
	await _click(Vector2(34, 142))
	await _seconds(1.5)
	_move(Vector2(100, 168))
	await _seconds(0.5)
	_move(Vector2(100, 168))
	_button(true)
	for x in range(100, 260, 8):
		_move(Vector2(x, 168))
		await _frames(2)
	_button(false)
	await _seconds(0.8)
	_move(Vector2(210, 142))
	await _seconds(0.8)
	_move(Vector2(160, 142))
	_button(true)
	await _frames(2)
	for x in range(160, 134, -4):
		_move(Vector2(x, 142))
		await _frames(2)
	_button(false)
	await _seconds(0.8)
	await _click(Vector2(212, 142))
	await _seconds(0.8)
	await _click(Vector2(212, 142))
	await _seconds(0.6)
	await _click(Vector2(34, 142))
	await _seconds(1.0)
	_move(Vector2(380, 280))
	await _seconds(3.5)
	_move(Vector2(100, 90))
	await _seconds(1.0)
