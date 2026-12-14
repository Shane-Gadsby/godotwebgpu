extends SceneTree
## Screens opening and closing over one another, for the transition video: main menu, Settings and back, the game, the pause menu, Settings
## over it and back. Slow it down when viewing it (ffmpeg -vf setpts=4*PTS): a transition lasts a sixth of a second.
##   tests/video.sh <out.mp4> [style] tests/video_transition.gd

var demo: Control


func _initialize() -> void:
	_run.call_deferred()


func _wait(seconds: float) -> void:
	await create_timer(seconds).timeout


func _key(code: Key) -> void:
	for pressed in [true, false]:
		var e := InputEventKey.new()
		e.keycode = code
		e.physical_keycode = code
		e.pressed = pressed
		root.push_input(e)
	await _wait(0.9)


func _focus_top() -> void:
	var top: HtmlView = demo.stack.get_top()
	if top:
		top.grab_focus()


func _run() -> void:
	root.size = Vector2i(1280, 720)
	var style := OS.get_cmdline_user_args()[0] if OS.get_cmdline_user_args().size() > 0 else ""
	var kit: RefCounted = load("res://ui_kit/kit.gd").get_instance()
	kit.settings.delete_file()
	kit.input.delete_file()
	if not style.is_empty():
		kit.set_style(style)
	demo = load("res://demo/demo.tscn").instantiate()
	root.add_child(demo)
	await _wait(1.0)
	_focus_top()
	for round in 2:
		await _key(KEY_DOWN)
		await _key(KEY_DOWN)
		await _key(KEY_ENTER)  # Settings opens over the main menu
		_focus_top()
		await _wait(0.6)
		await _key(KEY_ESCAPE)  # and closes
		_focus_top()
		await _key(KEY_UP)
		await _key(KEY_UP)
		await _key(KEY_ENTER)  # Continue: the game starts
		await _wait(0.8)
		await _key(KEY_ESCAPE)  # pause opens over the game
		_focus_top()
		await _key(KEY_DOWN)
		await _key(KEY_ENTER)  # Settings over the pause menu
		_focus_top()
		await _wait(0.6)
		await _key(KEY_ESCAPE)
		_focus_top()
		await _key(KEY_ESCAPE)  # resume
		await _wait(0.6)
		demo._show_main_menu()
		await _wait(0.8)
		_focus_top()
	kit.settings.delete_file()
	kit.input.delete_file()
	quit()
